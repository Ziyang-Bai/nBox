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


#include "dosbox.h"
#include "dos_system.h"
#include "bios_disk.h"
#include "drives.h"
#include "setup.h"
#include "support.h"
#include "shell.h"
bool wild_match(const char *haystack, char *needle) {
	size_t max, i;
    for (; *needle != '\0'; ++needle) {
        switch (*needle) {
        case '?':
            if (*haystack == '\0')
                return false;
            ++haystack;
            break;
        case '*':
            if (needle[1] == '\0')
                return true;
            max = strlen(haystack);
            for (i = 0; i < max; i++)
                if (wild_match(haystack + i, needle + 1))
                    return true;
            return false;
        default:
            if (toupper(*haystack) != *needle)
                return false;
            ++haystack;
        }
    }
    return *haystack == '\0';
}

bool WildFileCmp(const char * file, const char * wild) 
{
	if (!file||!wild) return false;
	char file_name[9];
	char file_ext[4];
    char wild_name[10];
    char wild_ext[5];
	const char * find_ext;
	Bitu r;

    for (r=0;r<9;r++) {
        file_name[r]=0;
        wild_name[r]=0;
    }
    wild_name[9]=0;
    for (r=0;r<4;r++) {
        file_ext[r]=0;
        wild_ext[r]=0;
    }
    wild_ext[4]=0;

	find_ext=strrchr(file,'.');
	if (find_ext) {
		Bitu size=(Bitu)(find_ext-file);
		if (size>8) size=8;
		memcpy(file_name,file,size);
		find_ext++;
		memcpy(file_ext,find_ext,(strlen(find_ext)>3) ? 3 : strlen(find_ext)); 
	} else {
		memcpy(file_name,file,(strlen(file) > 8) ? 8 : strlen(file));
	}
	upcase(file_name);upcase(file_ext);
	find_ext=strrchr(wild,'.');
	if (find_ext) {
		Bitu size=(Bitu)(find_ext-wild);
		if (size>9) size=9;
		memcpy(wild_name,wild,size);
		find_ext++;
		memcpy(wild_ext,find_ext,(strlen(find_ext)>4) ? 4 : strlen(find_ext));
	} else {
		memcpy(wild_name,wild,(strlen(wild) > 9) ? 9 : strlen(wild));
	}
	upcase(wild_name);upcase(wild_ext);
	/* Names are right do some checking */
	if (uselfn&&strchr(wild_name, '*')) {
		if (strchr(wild,'.')) {
			if (!wild_match(file_name, wild_name)) return false;
			goto checkext;
		} else
			return wild_match(file, wild_name);
	} else {
		r=0;
		while (r<8) {
			if (wild_name[r]=='*') goto checkext;
			if (wild_name[r]!='?' && wild_name[r]!=file_name[r]) return false;
			r++;
		}
		if (wild_name[r]&&wild_name[r]!='*') return false;
	}
checkext:
	if (uselfn&&strchr(wild_ext, '*'))
		return wild_match(file_ext, wild_ext);
	else {
		r=0;
		while (r<3) {
			if (wild_ext[r]=='*') return true;
			if (wild_ext[r]!='?' && wild_ext[r]!=file_ext[r]) return false;
			r++;
		}
		if (wild_ext[r]&&wild_ext[r]!='*') return false;
		return true;
	}
}

void Set_Label(const char *input, char *output, bool) {
	safe_strncpy(output,input,12);
}

DOS_Drive::DOS_Drive() {
    nocachedir=false;
    readonly=false;
	curdir[0]=0;
	info[0]=0;
}

const char * DOS_Drive::GetInfo(void) {
	return info;
}
void DriveManager::CloseSearches(uint16_t psp)
{
    /* Release directory searches owned by the terminating process. */
    for(uint16_t i = 0; i < DOS_DRIVES; i++) {
        if(Drives[i])
            Drives[i]->CloseSearches(psp);
    }
}

char * DOS_Drive::GetBaseDir(void) {
	return info + 16;
}

bool DOS_Drive::WriteProtected() const {
	if (readonly) DOS_SetError(DOSERR_ACCESS_DENIED);
	return readonly;
}


bool DriveManager::InUse(int drive) {
	for (int i = 0; i < DOS_FILES; i++) {
		if (Files[i] && Files[i]->GetDrive() == drive) return true;
	}
	if (first_shell) {
		for (BatchFile *batch = static_cast<DOS_Shell *>(first_shell)->bf; batch; batch = batch->prev) {
			if (batch->filename.size() >= 2 && toupper(batch->filename[0]) == 'A' + drive) return true;
		}
	}
	return false;
}

int DriveManager::MountDrive(int drive, DOS_Drive *disk, uint8_t mediaid) {
	if (Drives[drive] && UnmountDrive(drive)) return 1;
	Drives[drive] = disk;
	mem_writeb(DOS_Get_DPB(drive)+dos.tables.mediaid_offset,mediaid);
	auto *fat = dynamic_cast<fatDrive *>(disk);
	if (!fat) return 0;
	disk->UpdateDPB(drive);
	imageDisk *image = fat->loadedDisk;
	int slot = drive;
	if (image->hardDrive) {
		slot = 2;
		while (slot < MAX_DISK_IMAGES && imageDiskList[slot]) ++slot;
	} else if (drive >= 2) return 0;
	if (slot < MAX_DISK_IMAGES && !imageDiskList[slot]) SetBIOSDisk(slot, image);
	return 0;
}

int DriveManager::UnmountDrive(int drive) {
	auto *fat = dynamic_cast<fatDrive *>(Drives[drive]);
	// A guest OS keeps the BIOS disks after the built-in DOS drives go away.
	if (fat && !dos_kernel_disabled) {
		for (int i=0; i<MAX_DISK_IMAGES; ++i)
			if (imageDiskList[i] == fat->loadedDisk) SetBIOSDisk(i, nullptr);
	}
	int result = Drives[drive]->UnMount();
	if (!result) {
		Drives[drive] = nullptr;
		if (!dos_kernel_disabled) mem_writeb(DOS_Get_DPB(drive)+dos.tables.mediaid_offset,0);
	}
	return result;
}

