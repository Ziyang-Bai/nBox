/* Modified for nBOX-X on 2026-12-19. */

/*
 *  Copyright (C) 2002-2021  The DOSBox Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include <climits>

#include "dosbox.h"
#include "callback.h"
#include "bios.h"
#include "bios_disk.h"
#include "timer.h"
#include "regs.h"
#include "mem.h"
#include "int13.h"

diskGeo DiskGeometryList[] = {
    /* KB   S  H  C type SS  root clus ID  fatsz */
    { 160,  8, 1, 40, 0, 512,  64, 1, 0xFE, 1},      // IBM PC double density 5.25" single-sided 160KB
    { 180,  9, 1, 40, 0, 512,  64, 1, 0xFC, 2},      // IBM PC double density 5.25" single-sided 180KB
    { 200, 10, 1, 40, 0, 512,  64, 2, 0xFC, 2},      // DEC Rainbow double density 5.25" single-sided 200KB (I think...)
    { 320,  8, 2, 40, 1, 512, 112, 2, 0xFF, 1},      // IBM PC double density 5.25" double-sided 320KB
    { 360,  9, 2, 40, 1, 512, 112, 2, 0xFD, 2},      // IBM PC double density 5.25" double-sided 360KB
    { 400, 10, 2, 40, 1, 512, 112, 2, 0xFD, 2},      // DEC Rainbow double density 5.25" double-sided 400KB (I think...)
    { 640,  8, 2, 80, 3, 512, 112, 2, 0xFB, 2},      // IBM PC double density 3.5" double-sided 640KB
    { 720,  9, 2, 80, 3, 512, 112, 2, 0xF9, 3},      // IBM PC double density 3.5" double-sided 720KB
    {1200, 15, 2, 80, 2, 512, 224, 1, 0xF9, 7},      // IBM PC double density 5.25" double-sided 1.2MB
    {1440, 18, 2, 80, 4, 512, 224, 1, 0xF0, 9},      // IBM PC high density 3.5" double-sided 1.44MB
    {1680, 21, 2, 80, 4, 512,  16, 4, 0xF0, 3},      // IBM PC high density 3.5" double-sided 1.68MB (DMF)
    {2880, 36, 2, 80, 6, 512, 240, 2, 0xF0, 9},      // IBM PC high density 3.5" double-sided 2.88MB
    {1520, 19, 2, 80, 2, 512, 224, 1, 0xF9, 10},      // IBM PC high density 5.25" double-sided 1.52MB (XDF)
    {1840, 23, 2, 80, 4, 512, 224, 1, 0xF0, 12},      // IBM PC high density 3.5" double-sided 1.84MB (XDF)

    {   0,  0, 0,  0, 0,    0,  0, 0,    0, 0}
};

Bitu diskparm0 = 0, diskparm1 = 0;
PhysPt floppyparm0 = 0;/* this is a physical memory address! */
uint16_t imgDTASeg;
RealPt imgDTAPtr;
DOS_DTA *imgDTA;
static bool swapping_requested;

void CMOS_SetRegister(Bitu regNr, uint8_t val); //For setting equipment word

/* 2 floppies and 2 harddrives, max */
bool imageDiskChange[MAX_DISK_IMAGES]={false};
imageDisk *imageDiskList[MAX_DISK_IMAGES]={NULL};
imageDisk *diskSwap[MAX_SWAPPABLE_DISKS]={NULL};
int32_t swapPosition;

imageDisk *GetINT13FloppyDrive(unsigned char drv) {
    if (drv >= 2)
        return NULL;
    return imageDiskList[drv];
}

imageDisk *GetINT13HardDrive(unsigned char drv) {
    if (drv < 0x80 || drv >= (0x80+MAX_DISK_IMAGES-2))
        return NULL;

    return imageDiskList[2 + drv - 0x80];
}

void SetBIOSDisk(unsigned slot, imageDisk *disk) {
    if (disk) {
        disk->Addref();
        disk->diskChangeFlag = true;
    }
    if (imageDiskList[slot]) imageDiskList[slot]->Release();
    imageDiskList[slot] = disk;
    imageDiskChange[slot] = true;
    if (slot < 2) updateFloppyDPT();
    else updateDPT();
}

void FreeBIOSDiskList() {
    for (int i=0;i < MAX_DISK_IMAGES;i++) {
        if (imageDiskList[i] != NULL) {
            imageDiskList[i]->Release();
            imageDiskList[i] = NULL;
        }
    }

    for (int j=0;j < MAX_SWAPPABLE_DISKS;j++) {
        if (diskSwap[j] != NULL) {
            diskSwap[j]->Release();
            diskSwap[j] = NULL;
        }
    }
}

//update BIOS disk parameter tables for first two hard drives
void updateDPT(void) {
    uint8_t hard_disks = 0;
    for (unsigned int i = 2; i < MAX_DISK_IMAGES; ++i)
        if (imageDiskList[i]) ++hard_disks;
    mem_writeb(BIOS_HARDDISK_COUNT,hard_disks);
    uint32_t tmpheads, tmpcyl, tmpsect, tmpsize;
    PhysPt dpphysaddr[2] = { CALLBACK_PhysPointer(diskparm0), CALLBACK_PhysPointer(diskparm1) };
    for (int i = 0; i < 2; i++) {
        tmpheads = 0; tmpcyl = 0; tmpsect = 0; tmpsize = 0;
        if (imageDiskList[i + 2] != NULL) {
            imageDiskList[i + 2]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);
        }
        phys_writew(dpphysaddr[i], (uint16_t)tmpcyl);
        phys_writeb(dpphysaddr[i] + 0x2, (uint8_t)tmpheads);
        phys_writew(dpphysaddr[i] + 0x3, 0);
        phys_writew(dpphysaddr[i] + 0x5, tmpcyl == 0 ? 0 : (uint16_t)-1);
        phys_writeb(dpphysaddr[i] + 0x7, 0);
        phys_writeb(dpphysaddr[i] + 0x8, tmpcyl == 0 ? 0 : (0xc0 | ((tmpheads > 8) << 3)));
        phys_writeb(dpphysaddr[i] + 0x9, 0);
        phys_writeb(dpphysaddr[i] + 0xa, 0);
        phys_writeb(dpphysaddr[i] + 0xb, 0);
        phys_writew(dpphysaddr[i] + 0xc, (uint16_t)tmpcyl);
        phys_writeb(dpphysaddr[i] + 0xe, (uint8_t)tmpsect);
    }
}

void updateFloppyDPT(void) {
    if (floppyparm0) {
        LOG(LOG_MISC,LOG_DEBUG)("Updating floppy DPT");
        for (unsigned int fi=0;fi < 2;fi++) {
            PhysPt tp = floppyparm0 + (fi * 11);

            if (imageDiskList[fi]) {
                uint32_t tmpheads, tmpcyl, tmpsect, tmpsize;
                imageDiskList[fi]->Get_Geometry(&tmpheads, &tmpcyl, &tmpsect, &tmpsize);

                /* taken from a QEMU VM */
                phys_writeb(tp+0,0xAF);
                phys_writeb(tp+1,0x02);
                phys_writeb(tp+2,0x25);

                /* sector size as a power of 2 from 128 onward */
                if (tmpsize == 128)
                    phys_writeb(tp+3,0);
                else if (tmpsize == 256)
                    phys_writeb(tp+3,1);
                else if (tmpsize == 512)
                    phys_writeb(tp+3,2);
                else if (tmpsize == 1024)
                    phys_writeb(tp+3,3);
                else if (tmpsize == 2048)
                    phys_writeb(tp+3,4);
                else
                    phys_writeb(tp+3,2);

                phys_writeb(tp+4,tmpsect);/*last sector on track*/
                phys_writeb(tp+5,0x1B);/*Gap length*/
                phys_writeb(tp+6,0xFF);/*Data transfer length max transfer when length not set*/
                phys_writeb(tp+7,0x6C);/*Gap length for format operation*/
                phys_writeb(tp+8,0xF6);/*Fill char for format operation*/
                phys_writeb(tp+9,0x0F);/*Head settle time in millseconds*/
                phys_writeb(tp+10,0x08);/*Motor on startup time in 1/8 second units*/
            }
            else if (fi == 0) {
                /* Present it as a 1.44MB drive */
                uint32_t tmpsect = 18, tmpsize = 512;

                /* taken from a QEMU VM */
                phys_writeb(tp+0,0xAF);
                phys_writeb(tp+1,0x02);
                phys_writeb(tp+2,0x25);

                /* sector size as a power of 2 from 128 onward */
                if (tmpsize == 128)
                    phys_writeb(tp+3,0);
                else if (tmpsize == 256)
                    phys_writeb(tp+3,1);
                else if (tmpsize == 512)
                    phys_writeb(tp+3,2);
                else if (tmpsize == 1024)
                    phys_writeb(tp+3,3);
                else if (tmpsize == 2048)
                    phys_writeb(tp+3,4);
                else
                    phys_writeb(tp+3,2);

                phys_writeb(tp+4,tmpsect);/*last sector on track*/
                phys_writeb(tp+5,0x1B);/*Gap length*/
                phys_writeb(tp+6,0xFF);/*Data transfer length max transfer when length not set (GUESS)*/
                phys_writeb(tp+7,0x6C);/*Gap length for format operation*/
                phys_writeb(tp+8,0xF6);/*Fill char for format operation*/
                phys_writeb(tp+9,0x0F);/*Head settle time in millseconds*/
                phys_writeb(tp+10,0x88);/*Motor on startup time in 1/8 second units*/
            }
            else {
                for (unsigned int i=0;i < 11;i++)
                    phys_writeb(tp+i,0);
            }
        }
    }
}

void incrementFDD(void) {
    uint16_t equipment=mem_readw(BIOS_CONFIGURATION);
    if(equipment&1) {
        Bitu numofdisks = (equipment>>6)&3;
        numofdisks++;
        if(numofdisks > 1) numofdisks=1;//max 2 floppies at the moment
        equipment&=~0x00C0;
        equipment|=(numofdisks<<6);
    } else equipment|=1;
    mem_writew(BIOS_CONFIGURATION,equipment);
    if(IS_EGAVGA_ARCH) equipment &= ~0x30; //EGA/VGA startup display mode differs in CMOS
    CMOS_SetRegister(0x14, (uint8_t)(equipment&0xff));
}

int swapInDisksSpecificDrive = -1;
// -1 = swap across A: and B: (DOSBox / DOSBox-X default behavior)
//  0 = swap across A: only
//  1 = swap across B: only

void swapInDisks(int drive) {
    bool allNull = true;
    int32_t diskcount = 0;
    Bits diskswapcount = 2;
    Bits diskswapdrive = 0;
    int32_t swapPos = swapPosition;
    int32_t i;

    /* Check to make sure that  there is at least one setup image */
    for(i=0;i<MAX_SWAPPABLE_DISKS;i++) {
        if(diskSwap[i]!=NULL) {
            allNull = false;
            break;
        }
    }

    /* No disks setup... fail */
    if (allNull) return;

    /* if a specific drive is to be swapped, then adjust to focus on it */
    if (swapInDisksSpecificDrive >= 0 && swapInDisksSpecificDrive <= 1 && (drive == -1 || drive == swapInDisksSpecificDrive)) {
        diskswapdrive = swapInDisksSpecificDrive;
        diskswapcount = 1;
    } else if (swapInDisksSpecificDrive != -1 || drive != -1) /* Swap A: and B: drives */
        return;

    /* If only one disk is loaded, this loop will load the same disk in dive A and drive B */
    while(diskcount < diskswapcount) {
        if(diskSwap[swapPos] != NULL) {
            LOG_MSG("Loaded drive %d disk %d from swaplist position %d - \"%s\"", (int)diskswapdrive, (int)diskcount, (int)swapPos, diskSwap[swapPos]->diskname.c_str());

            if (imageDiskList[diskswapdrive] != NULL)
                imageDiskList[diskswapdrive]->Release();

            imageDiskList[diskswapdrive] = diskSwap[swapPos];
            imageDiskList[diskswapdrive]->Addref();

            imageDiskChange[diskswapdrive] = true;

            diskcount++;
            diskswapdrive++;
        }

        swapPos++;
        if(swapPos>=MAX_SWAPPABLE_DISKS) swapPos=0;
    }
    swapping_requested = true;
    updateFloppyDPT();
}

bool getSwapRequest(void) {
    bool sreq=swapping_requested;
    swapping_requested = false;
    return sreq;
}

Int13Status imageDisk::Read_Sector(uint32_t head,uint32_t cylinder,uint32_t sector,void * data,unsigned int req_sector_size) {
    uint32_t sectnum;

    if (req_sector_size == 0)
        req_sector_size = sector_size;
    if (req_sector_size != sector_size)
        return Int13Status::SectorNotFound;

    if (sector == 0) {
        LOG_MSG("Attempted to read invalid sector 0.");
        return Int13Status::SectorNotFound;
    }

    sectnum = ( (cylinder * heads + head) * sectors ) + sector - 1L;

    return Read_AbsoluteSector(sectnum, data);
}

Int13Status imageDisk::Read_AbsoluteSector(uint32_t sectnum, void * data) {
    uint64_t bytenum;
    int got;

    bytenum = (uint64_t)sectnum * (uint64_t)sector_size;
    if ((bytenum + sector_size) > this->image_length) {
        LOG_MSG("Attempt to read invalid sector in Read_AbsoluteSector for sector %lu.\n", (unsigned long)sectnum);
        return Int13Status::SectorNotFound;
    }
    bytenum += image_base;
    if (bytenum > LONG_MAX || fseek(diskimg, (long)bytenum, SEEK_SET) != 0)
        return Int13Status::SeekFailed;

    got = (int)fread(data, 1, sector_size, diskimg);
    if ((unsigned int)got != sector_size) {
        LOG_MSG("fread() failed in Read_AbsoluteSector for sector %lu. Want=%u got=%d\n",
            (unsigned long)sectnum,sector_size,(unsigned int)got);
        return Int13Status::ControllerFailure;
    }

    return Int13Status::NoError;
}

Int13Status imageDisk::Write_Sector(uint32_t head,uint32_t cylinder,uint32_t sector,const void * data,unsigned int req_sector_size) {
    uint32_t sectnum;

    if (req_sector_size == 0)
        req_sector_size = sector_size;
    if (sector == 0 || req_sector_size != sector_size)
        return Int13Status::SectorNotFound;

    sectnum = ( (cylinder * heads + head) * sectors ) + sector - 1L;

    return Write_AbsoluteSector(sectnum, data);
}

Int13Status imageDisk::Write_AbsoluteSector(uint32_t sectnum, const void *data) {
    if (readOnly) return Int13Status::WriteProtected;

    uint64_t bytenum;

    bytenum = (uint64_t)sectnum * sector_size;
    if ((bytenum + sector_size) > this->image_length) {
        LOG_MSG("Attempt to write invalid sector %lu.\n", (unsigned long)sectnum);
        return Int13Status::SectorNotFound;
    }
    bytenum += image_base;
    if (bytenum > LONG_MAX || fseek(diskimg, (long)bytenum, SEEK_SET) != 0)
        return Int13Status::SeekFailed;

    size_t ret=fwrite(data, sector_size, 1, diskimg);

    return ((ret>0)?Int13Status::NoError:Int13Status::ControllerFailure);

}

void imageDisk::Set_Reserved_Cylinders(Bitu resCyl) {
    reserved_cylinders = resCyl;
}

uint32_t imageDisk::Get_Reserved_Cylinders() {
    return reserved_cylinders;
}

imageDisk::imageDisk(IMAGE_TYPE class_id) : class_id(class_id) {
}

imageDisk::imageDisk(FILE* diskimg, const char* diskName, uint32_t cylinders, uint32_t heads, uint32_t sectors, uint32_t sector_size, bool hardDrive)
{
    if (diskName) this->diskname = diskName;
    this->cylinders = cylinders;
    this->heads = heads;
    this->sectors = sectors;
    image_base = 0;
    if (image_length == 0) image_length = (uint64_t)cylinders * heads * sectors * sector_size;
    refcount = 0;
    this->sector_size = sector_size;
    this->diskSizeK = this->image_length / 1024;
    LBA = image_length / sector_size;
    reserved_cylinders = 0;
    this->diskimg = diskimg;
    class_id = ID_BASE;
    active = true;
    this->hardDrive = hardDrive;
    floppytype = 0;
}

void imageDisk::UpdateFloppyType(void) {
	uint8_t i=0;

	while (DiskGeometryList[i].ksize!=0x0) {
		if ((DiskGeometryList[i].ksize==diskSizeK) || (DiskGeometryList[i].ksize+1==diskSizeK)) {
			floppytype = i;
			LOG_MSG("Updating floppy type to %u BIOS type 0x%02x",floppytype,GetBiosType());
			break;
		}
		i++;
	}
}

imageDisk *imageDisk::Open(const char *path, bool readOnly, bool hardDisk) {
    FILE *file = fopen(path, readOnly ? "rb" : "rb+");
    if (!file && !readOnly) {
        file = fopen(path, "rb");
        readOnly = true;
    }
    if (!file) return nullptr;
    setbuf(file, nullptr);
    const long size = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    if (size < 512) {
        fclose(file);
        return nullptr;
    }
    rewind(file);
    auto *disk = new imageDisk(file, path, size, hardDisk || size > 2880 * 1024);
    disk->readOnly = readOnly;
    return disk;
}

imageDisk::imageDisk(FILE* imgFile, const char* imgName, uint64_t imgSize, bool isHardDisk) : diskSizeK(imgSize/1024), diskimg(imgFile), image_length(imgSize) {
    if (imgName != NULL)
        diskname = imgName;
    uint64_t imgSizeK = diskSizeK;
    active = false;
    hardDrive = isHardDisk;
    if(!isHardDisk) {
        uint8_t i=0;
        while (DiskGeometryList[i].ksize!=0x0) {
            if ((DiskGeometryList[i].ksize==imgSizeK) ||
                    (DiskGeometryList[i].ksize+1==imgSizeK)) {
                if (DiskGeometryList[i].ksize!=imgSizeK)
                    LOG_MSG("ImageLoader: image file with additional data, might not load!");
                active = true;
                floppytype = i;
                heads = DiskGeometryList[i].headscyl;
                cylinders = DiskGeometryList[i].cylcount;
                sectors = DiskGeometryList[i].secttrack;
                sector_size = DiskGeometryList[i].bytespersect;
                LOG_MSG("Identified '%s' as C/H/S %u/%u/%u %u bytes/sector",
                        imgName,cylinders,heads,sectors,sector_size);
                break;
            }
            // Supports cases where the size of a 1.2 Mbytes disk image file is 1.44 Mbytes.
            if(DiskGeometryList[i].ksize == 1200 && (imgSizeK > 1200 && imgSizeK <= 1440)) {
                char buff[0x20];
                if (fseek(imgFile,0,SEEK_SET) == 0 && ftell(imgFile) == 0 && fread(buff,sizeof(buff),1,imgFile) == 1) {
                    if(buff[0x18] == DiskGeometryList[i].secttrack) {
                        active = true;
                        floppytype = i;
                        heads = DiskGeometryList[i].headscyl;
                        cylinders = DiskGeometryList[i].cylcount;
                        sectors = DiskGeometryList[i].secttrack;
                        break;
                    }
                }
            }
            i++;
        }
    }
    else { /* hard disk */
        LBA = imgSize / sector_size;
        if (sectors == 0 || heads == 0 || cylinders == 0)
            active = false;
    }
}

imageDisk::~imageDisk()
{
    if(diskimg != NULL) {
        fclose(diskimg);
        diskimg=NULL;
    }
}

void imageDisk::Set_GeometryForHardDisk()
{
	sector_size = 512;
	partTable mbrData;
	for (int m = ((Read_AbsoluteSector(0, &mbrData) != Int13Status::NoError) ? 0 : 4); m--;)
	{
		if(!mbrData.pentry[m].partSize) continue;
        uint8_t bootbuffer[512];
        if (Read_AbsoluteSector(mbrData.pentry[m].absSectStart, bootbuffer) != Int13Status::NoError) continue;
        const uint32_t setSect = host_readw(bootbuffer + SecPerTrk);
        const uint32_t setHeads = host_readw(bootbuffer + NumHeads);
        if (!setSect || setSect > 63 || !setHeads || setHeads > 255) continue;
        const uint64_t end = (uint64_t)mbrData.pentry[m].absSectStart + mbrData.pentry[m].partSize;
        if (end > getLBA()) continue;
        const uint32_t setCyl = end / (setSect * setHeads);
        if (!setCyl) continue;
        Set_Geometry(setHeads, setCyl, setSect, 512);
        return;
	}
    Set_Geometry(16, getLBA() / (63 * 16), 63, 512);
}

void imageDisk::Set_Geometry(uint32_t setHeads, uint32_t setCyl, uint32_t setSect, uint32_t setSectSize) {

    uint64_t total_sectors = (uint64_t)setHeads * (uint64_t)setCyl * (uint64_t)setSect;
    sectors = 63; // Default to 63 sectors per track.
    heads = 16;   // Default to 16 heads.

    if (!setSectSize || (setSectSize & (setSectSize - 1)) != 0) {
        LOG_MSG("bios_disk: Invalid sector size %u, must be a power of 2.", setSectSize);
        active = false;
        return;
    }

    if(total_sectors == 0) {
        LOG_MSG("bios_disk: Invalid disk geometry C, H, S = %u, %u, %u", setCyl, setHeads, setSect);
        active = false;
        return;
    }
    else if (total_sectors > 1024ULL * 255ULL * 63ULL) {
        LOG_MSG("bios_disk: Disk geometry C, H, S = %u, %u, %u exceeds 8.4GB disk size, setting to max limits", setCyl, setHeads, setSect);
        cylinders = 1024;
        heads = 255;
        sectors = 63;
        sector_size = setSectSize;
        active = true;
        return;
    }

    // Use the provided geometry, if it is valid
    if(setCyl > 0 && setHeads > 0 && setSect > 0 && setCyl <= 1024 && setHeads <= 255 && setSect <= 63) {
        cylinders = setCyl;
        heads = setHeads;
        sectors = setSect;
        sector_size = setSectSize;
        active = true;
        return;
    }

    if(total_sectors < 17ULL * 1024 * 16)
        sectors = 17;
    else if(total_sectors < 32ULL * 1024 * 16)
        sectors = 32;
    else
        sectors = 63;

    while(heads < 255) {
        uint64_t test_cyl =
            total_sectors / ((uint64_t)heads * sectors);
        if(test_cyl <= 1024)
            break;
        heads <<= 1;
        if(heads > 255) {
            heads = 255;
            break;
        }
    }
    cylinders = (uint32_t)(total_sectors / ((uint32_t)heads * sectors));
    sector_size = setSectSize;
    active = true;
}

void imageDisk::Get_Geometry(uint32_t * getHeads, uint32_t *getCyl, uint32_t *getSect, uint32_t *getSectSize) {
    *getHeads = heads;
    *getCyl = cylinders;
    *getSect = sectors;
    *getSectSize = sector_size;
}

uint8_t imageDisk::GetBiosType(void) {
    if(!hardDrive) {
        return (uint8_t)DiskGeometryList[floppytype].biosval;
    } else return 0;
}

uint32_t imageDisk::getSectSize(void) {
    return sector_size;
}

void CALLBACK_DeAllocate(Bitu in);
 bool ROMBIOS_FreeMemory(Bitu phys);

void BIOS_UnsetupDisks(void) {
    BIOS_UnsetupINT13();
    if (diskparm0 != 0) {
        CALLBACK_DeAllocate(diskparm0);
        diskparm0 = 0;
    }
    if (diskparm1 != 0) {
        CALLBACK_DeAllocate(diskparm1);
        diskparm1 = 0;
    }
    if (floppyparm0) {
        ROMBIOS_FreeMemory(floppyparm0);
        floppyparm0 = 0;
    }
}

void BIOS_SetupDisks(void) {
    BIOS_SetupINT13();

    diskparm0 = CALLBACK_Allocate();
    CALLBACK_SetDescription(diskparm0,"BIOS Disk 0 parameter table");
    diskparm1 = CALLBACK_Allocate();
    CALLBACK_SetDescription(diskparm1,"BIOS Disk 1 parameter table");
    swapPosition = 0;

    RealSetVec(0x41,CALLBACK_RealPointer(diskparm0));
    RealSetVec(0x46,CALLBACK_RealPointer(diskparm1));

    updateDPT();

    imgDTASeg = 0;

    floppyparm0 = ROMBIOS_GetMemory(11*2/*two tables*/,"BIOS Floppy parameter tables",1,0);
    RealSetVec(0x1E,RealMake(floppyparm0 >> 4u,floppyparm0 & 0xFu));
    updateFloppyDPT();

    swapping_requested = false;
}

bool PartitionLoadMBR(std::vector<partTable::partentry_t> &parts,imageDisk *loadedDisk) {
	partTable smbr;

	parts.clear();

	if (loadedDisk->getSectSize() > sizeof(smbr)) return false;
	if (loadedDisk->Read_Sector(0,0,1,&smbr) != Int13Status::NoError) return false;
	if (smbr.magic1 != 0x55 || smbr.magic2 != 0xaa) return false; /* Must have signature */

	/* first copy the main partition table entries */
	for (size_t i=0;i < 4;i++)
		parts.push_back(smbr.pentry[i]);

	/* then, enumerate extended partitions and add the partitions within, doing it in a way that
	 * allows recursive extended partitions */
	{
		size_t i=0;

		do {
			if (parts[i].parttype == 0x05/*extended*/ || parts[i].parttype == 0x0F/*LBA extended*/) {
				unsigned long sect = parts[i].absSectStart;
				unsigned long send = sect + parts[i].partSize;

				/* partitions within an extended partition form a sort of linked list.
				 * first entry is the partition, sector start relative to parent partition.
				 * second entry points to next link in the list. */

				/* parts[i] is the parent partition in this loop.
				 * this loop will add to the parts vector, the parent
				 * loop will continue enumerating through the vector
				 * until all have processed. in this way, extended
				 * partitions will be expanded into the sub partitions
				 * until none is left to do. */

				/* FIXME: Extended partitions within extended partitions not yet tested,
				 *        MS-DOS FDISK.EXE won't generate that. */

				while (sect < send) {
					smbr.magic1 = smbr.magic2 = 0;
					loadedDisk->Read_AbsoluteSector(sect,&smbr);

					if (smbr.magic1 != 0x55 || smbr.magic2 != 0xAA)
						break;
					if (smbr.pentry[0].absSectStart == 0 || smbr.pentry[0].partSize == 0)
						break; // FIXME: Not sure what MS-DOS considers the end of the linked list

					const size_t idx = parts.size();

					/* Right, get this: absolute start sector in entry #0 is relative to this link in the linked list.
					 * The pointer to the next link in the linked list is relative to the parent partition. Blegh. */
					smbr.pentry[0].absSectStart += sect;
					if (smbr.pentry[1].absSectStart != 0)
						smbr.pentry[1].absSectStart += parts[i].absSectStart;

					/* if the partition extends past the parent, then stop */
					if ((smbr.pentry[0].absSectStart+smbr.pentry[0].partSize) > (parts[i].absSectStart+parts[i].partSize))
						break;

					parts.push_back(smbr.pentry[0]);

					/* Based on MS-DOS 5.0, the 2nd entry is a link to the next entry, but only if
					 * start sector is nonzero and type is 0x05/0x0F. I'm not certain if MS-DOS allows
					 * the linked list to go either direction, but for the sake of preventing infinite
					 * loops stop if the link points to a lower sector number. */
					if (idx < 256 && (smbr.pentry[1].parttype == 0x05 || smbr.pentry[1].parttype == 0x0F) &&
						smbr.pentry[1].absSectStart != 0 && smbr.pentry[1].absSectStart > sect) {
						sect = smbr.pentry[1].absSectStart;
					}
					else {
						break;
					}
				}
			}
			i++;
		} while (i < parts.size());
	}

	return true;
}

void LogPrintPartitionTable(const std::vector<partTable::partentry_t> &parts) {
	for (size_t i=0;i < parts.size();i++) {
		const partTable::partentry_t &part = parts[i];

		LOG(LOG_DOSMISC,LOG_DEBUG)("MBR #%u: bootflag=%u parttype=0x%02x beginchs=0x%02x%02x%02x endchs=0x%02x%02x%02x start=%llu size=%llu",
			(unsigned int)i,(part.bootflag&0x80)?1:0,part.parttype,
			part.beginchs[0],part.beginchs[1],part.beginchs[2],
			part.endchs[0],part.endchs[1],part.endchs[2],
			(unsigned long long)part.absSectStart,
			(unsigned long long)part.partSize);
	}
}
