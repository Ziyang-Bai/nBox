/* Modified for nBOX-X on 2026-12-18. */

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


#include <string.h>

#include "control.h"
#include "dosbox.h"
#include "callback.h"
#include "regs.h"
#include "mem.h"
#include "bios.h"
#include "dos_inc.h"
#include "support.h"
#include "drives.h" //Wildcmp
#include "dev_con.h"
DOS_Device * Devices[DOS_DEVICES] = {NULL};
extern unsigned int extdev_read_limit;
extern unsigned int extdev_write_limit;


bool DOS_ExtDevice::CheckSameDevice(uint16_t seg, uint16_t s_off, uint16_t i_off) {
	if(seg == ext.segment && s_off == ext.strategy && i_off == ext.interrupt) {
		return true;
	}
	return false;
}

/* This function is optimized for use with read/write and ioctl read/write commands for character devices */
uint16_t DOS_ExtDevice::CallRWIODeviceFunction(uint8_t command, uint8_t length, uint16_t seg, uint16_t offset, uint16_t size) {
	uint16_t oldbx = reg_bx;
	uint16_t oldds = SegValue(ds);
	uint16_t oldes = SegValue(es);

	real_writeb(dos.dcp, 0, length);
	real_writeb(dos.dcp, 1, 0);
	real_writeb(dos.dcp, 2, command);
	real_writew(dos.dcp, 3, 0);
	real_writed(dos.dcp, 5, 0);
	real_writed(dos.dcp, 9, 0);
	if (length >= 20) { // this code is used below for input/output status which does not use these fields
		real_writeb(dos.dcp, 13, 0);
		real_writew(dos.dcp, 14, offset);
		real_writew(dos.dcp, 16, seg);
		real_writew(dos.dcp, 18, size);
	}

	reg_bx = 0;
	SegSet16(ds, ext.segment);
	SegSet16(es, dos.dcp);
	CALLBACK_RunRealFar(ext.segment, ext.strategy);
	CALLBACK_RunRealFar(ext.segment, ext.interrupt);
	reg_bx = oldbx;
	SegSet16(es, oldes);
	SegSet16(ds, oldds);

	return real_readw(dos.dcp, 3);
}

bool DOS_ExtDevice::ReadFromControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) {
	if(ext.attribute & DeviceAttributeFlags::SupportsIoctl) {
		// IOCTL INPUT
		if((CallRWIODeviceFunction(DEVFUNC_IOCTL_READ, 26, (uint16_t)(bufptr >> 4), (uint16_t)(bufptr & 0x000f), size) & 0x8000) == 0) {
			*retcode = real_readw(dos.dcp, 18);
			return true;
		}
	}
	return false;
}

bool DOS_ExtDevice::WriteToControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) {
	if(ext.attribute & DeviceAttributeFlags::SupportsIoctl) {
		// IOCTL OUTPUT
		if((CallRWIODeviceFunction(DEVFUNC_IOCTL_WRITE, 26, (uint16_t)(bufptr >> 4), (uint16_t)(bufptr & 0x000f), size) & 0x8000) == 0) {
			*retcode = real_readw(dos.dcp, 18);
			return true;
		}
	}
	return false;
}

bool DOS_ExtDevice::Read(uint8_t * data,uint16_t * size) {
	PhysPt bufptr = (dos.dcp << 4) + 32;

	if (dos.dcp_size_seg <= 2) return false;

	unsigned int batch_size = (dos.dcp_size_seg - 2) << 4;
	unsigned int todo = *size;
	unsigned int done = 0;
	unsigned int rd;
	if (extdev_read_limit && batch_size > extdev_read_limit)
		batch_size = extdev_read_limit;
	const auto inproc = [bufptr, &todo, &done, &rd, &data, this](const unsigned int batch_size) {
		rd = 0;

		if (CallRWIODeviceFunction(DEVFUNC_READ, 26, dos.dcp + 2/*2 paras = 32 bytes*/, 0, batch_size) & 0x8000/*error*/)
			return;

		rd = real_readw(dos.dcp, 18);/*how much was read?*/
		if (rd > batch_size) {
			LOG(LOG_MISC,LOG_DEBUG)("Device driver read too much data!");
			rd = 0;
			return;
		}
		for (unsigned int c=0;c < rd;c++) data[c] = mem_readb(bufptr+c);
		todo -= rd;
		data += rd;
		done += rd;
	};

	while (todo >= batch_size) {
		inproc(batch_size);
		if (rd != batch_size) {
			*size = done;
			return false;
		}
	}

	if (todo != 0) {
		inproc(todo);
		if (rd != todo) {
			*size = done;
			return false;
		}
	}

	*size = done;
	return true;
}

bool DOS_ExtDevice::Write(const uint8_t * data,uint16_t * size) {
	PhysPt bufptr = (dos.dcp << 4) + 32;

	if (dos.dcp_size_seg <= 2) return false;

	unsigned int batch_size = (dos.dcp_size_seg - 2) << 4;
	unsigned int todo = *size;
	unsigned int done = 0;
	unsigned int wd;
	if (extdev_write_limit && batch_size > extdev_write_limit)
		batch_size = extdev_write_limit;
	const auto inproc = [bufptr, &todo, &done, &wd, &data, this](const unsigned int batch_size) {
		wd = 0;

		for (unsigned int c=0;c < batch_size;c++) mem_writeb(bufptr+c,data[c]);
		if (CallRWIODeviceFunction(DEVFUNC_WRITE, 26, dos.dcp + 2/*2 paras = 32 bytes*/, 0, batch_size) & 0x8000/*error*/)
			return;

		wd = real_readw(dos.dcp, 18);/*how much was written?*/
		if (wd > batch_size) {
			LOG(LOG_MISC,LOG_DEBUG)("Device driver wrote too much data!");
			wd = 0;
			return;
		}
		todo -= wd;
		data += wd;
		done += wd;
	};

	while (todo >= batch_size) {
		inproc(batch_size);
		if (wd != batch_size) {
			*size = done;
			return false;
		}
	}

	if (todo != 0) {
		inproc(todo);
		if (wd != todo) {
			*size = done;
			return false;
		}
	}

	*size = done;
	return true;

}

bool DOS_ExtDevice::Close() {
	return true;
}

bool DOS_ExtDevice::Seek(uint32_t * pos,uint32_t type) {
	(void)pos;//UNUSED
	(void)type;//UNUSED
	return true;
}

uint16_t DOS_ExtDevice::GetInformation(void) {
	uint16_t ret = DeviceInfoFlags::ExternalDevice;
	if (ext.attribute & DeviceAttributeFlags::CharacterDevice)   ret |= DeviceInfoFlags::Device;
	if (ext.attribute & DeviceAttributeFlags::SupportsIoctl)     ret |= DeviceInfoFlags::IoctlSupport;
	if (ext.attribute & DeviceAttributeFlags::SupportsRemovable) ret |= DeviceInfoFlags::OpenCloseSupport;
	ret |= ext.attribute & DeviceAttributeFlags::CoreDevicesMask;
	return ret;
}

uint8_t DOS_ExtDevice::GetStatus(bool input_flag) {
	uint16_t status;
	if(input_flag) {
		// INPUT STATUS
		status = CallRWIODeviceFunction(DEVFUNC_INPUT_STATUS, 13, 0, 0, 0);
	} else {
		// OUTPUT STATUS
		status = CallRWIODeviceFunction(DEVFUNC_OUTPUT_STATUS, 13, 0, 0, 0);
	}
	// check NO ERROR & BUSY
	if((status & 0x8200) == 0) {
		return 0xff;
	}
	return 0x00;
}

uint32_t DOS_CheckExtDevice(const char *name, bool already_flag) {
	uint32_t addr = dos_infoblock.GetStartOfDeviceChain();
	uint16_t seg, off;
	uint16_t next_seg, next_off;
	uint16_t no;
	char devname[8 + 1];

	seg = addr >> 16;
	off = addr & 0xffff;
	/* The chain lives in guest memory and ends only at FFFF:FFFF. A DOS program that overwrites a device header (or a chain that was
	 * never closed) must not hang the emulator: give up after more links than any real chain has. */
	unsigned int links = 0;
	while(1) {
		if(++links > 1024) return 0;
		no = real_readw(seg, off + 4);
		next_seg = real_readw(seg, off + 2);
		next_off = real_readw(seg, off);
		if(no & 0x8000) {
			for(no = 0 ; no < 8 ; no++) {
				if((devname[no] = real_readb(seg, off + 10 + no)) <= 0x20) {
					devname[no] = 0;
					break;
				}
			}
			devname[8] = 0;
			if(!strcmp(name, devname)) {
				if(already_flag) {
					for(no = 0 ; no < DOS_DEVICES ; no++) {
						if(Devices[no]) {
							if(Devices[no]->GetInformation() & DeviceInfoFlags::ExternalDevice) {
								if(((DOS_ExtDevice *)Devices[no])->CheckSameDevice(seg, real_readw(seg, off + 6), real_readw(seg, off + 8))) {
									return 0;
								}
							}
						}
					}
				}
				// Exclude the default CON and NUL
				if(real_readd(seg, off + 6) == 0 || real_readd(seg, off + 6) == 0xffffffff) {
					return 0;
				}
				return (uint32_t)seg << 16 | (uint32_t)off;
			}
		}
		if(next_seg == 0xffff && next_off == 0xffff) {
			break;
		}
		seg = next_seg;
		off = next_off;
	}
	return 0;
}

static void DOS_CheckOpenExtDevice(const char *name) {
	uint32_t addr;

	if((addr = DOS_CheckExtDevice(name, true)) != 0) {
		LOG(LOG_MISC,LOG_DEBUG)("Found external device driver '%s' (%x:%x), adding", name, addr >> 16, addr & 0xffff);
		DOS_ExtDevice *device = new DOS_ExtDevice(name, addr >> 16, addr & 0xffff);
		DOS_AddDevice(device);
	}
}

class device_NUL : public DOS_Device {
public:
	device_NUL() { SetName("NUL"); };
	bool Read(uint8_t * data,uint16_t * size) override {
        (void)data; // UNUSED
		*size = 0; //Return success and no data read.
//		LOG(LOG_IOCTL,LOG_NORMAL)("%s:READ",GetName());
		return true;
	}
	bool Write(const uint8_t * data,uint16_t * size) override {
        (void)data; // UNUSED
        (void)size; // UNUSED
//		LOG(LOG_IOCTL,LOG_NORMAL)("%s:WRITE",GetName());
		return true;
	}
	bool Seek(uint32_t * pos,uint32_t type) override {
        (void)type;
        (void)pos;
//		LOG(LOG_IOCTL,LOG_NORMAL)("%s:SEEK",GetName());
		return true;
	}
	bool Close() override { return true; }
	uint16_t GetInformation(void) override { return DeviceInfoFlags::Device | DeviceInfoFlags::Nul; }
	bool ReadFromControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) override { (void)bufptr; (void)size; (void)retcode; return false; }
	bool WriteToControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) override { (void)bufptr; (void)size; (void)retcode; return false; }
};

bool DOS_Device::Read(uint8_t * data,uint16_t * size) {
	return Devices[devnum]->Read(data,size);
}

bool DOS_Device::Write(const uint8_t * data,uint16_t * size) {
	return Devices[devnum]->Write(data,size);
}

bool DOS_Device::Seek(uint32_t * pos,uint32_t type) {
	return Devices[devnum]->Seek(pos,type);
}

bool DOS_Device::Close() {
	return Devices[devnum]->Close();
}

uint16_t DOS_Device::GetInformation(void) {
	return Devices[devnum]->GetInformation();
}

void DOS_Device::SetInformation(uint16_t info) {
	if(Devices[devnum]->IsName("CON") && !(Devices[devnum]->GetInformation() & DeviceInfoFlags::ExternalDevice)) {
		Devices[devnum]->SetInformation(info);
	}
}

bool DOS_Device::ReadFromControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) {
	return Devices[devnum]->ReadFromControlChannel(bufptr,size,retcode);
}

bool DOS_Device::WriteToControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) {
	return Devices[devnum]->WriteToControlChannel(bufptr,size,retcode);
}

uint8_t DOS_Device::GetStatus(bool input_flag) {
	uint16_t info = Devices[devnum]->GetInformation();
	if(info & DeviceInfoFlags::ExternalDevice) {
		return Devices[devnum]->GetStatus(input_flag);
	}
	return (info & DeviceInfoFlags::EofOnInput) ? 0x00 : 0xff;
}

DOS_File::DOS_File(const DOS_File& orig) : flags(orig.flags), open(orig.open), attr(orig.attr),
time(orig.time), date(orig.date), refCtr(orig.refCtr), hdrive(orig.hdrive) {
	if(orig.name) {
		name=new char [strlen(orig.name) + 1];strcpy(name,orig.name);
	}
}

DOS_File& DOS_File::operator= (const DOS_File& orig) {
    if (this != &orig) {
        flags = orig.flags;
        time = orig.time;
        date = orig.date;
        attr = orig.attr;
        refCtr = orig.refCtr;
        open = orig.open;
        hdrive = orig.hdrive;
        drive = orig.drive;
        newtime = orig.newtime;
        if (name) {
            delete[] name; name = nullptr;
        }
        if (orig.name) {
            name = new char[strlen(orig.name) + 1]; strcpy(name, orig.name);
        }
    }
    return *this;
}

uint8_t DOS_FindDevice(char const * name) {
	/* should only check for the names before the dot and spacepadded */
	char fullname[DOS_PATHLENGTH];uint8_t drive;
//	if(!name || !(*name)) return DOS_DEVICES; //important, but makename does it

	// NTS: If a program is trying to open paths like "@:\\WINBOOT.SYS" the most likely
	//      reason is that it's a Microsoft program like FORMAT.COM and it's reading
	//      locations in the DOS kernel that are supposed to hold the drive letter of
	//      the boot drive, but carry zero instead.
	//
	//      "@:" paths are a sign the program is possibly trying to read files from
	//      the boot device but is using nonstandard means to determine that i.e.
	//      not using INT 21h AX=3305h as documented for MS-DOS 4.0 or higher.
	//      Real MS-DOS probably does not accept "@:" drive paths and neither should
	//      we.
	//
	//      The other reason for this rejection is that the code that was here to
	//      convert "@:" to normal paths did not initialize local variable "drive"
	//      and Windows 95 FORMAT.COM requesting "@:\\WINBOOT.SYS" prior to this fix
	//      sometimes caused a segfault.
	if(*name == '@' && *(name + 1) == ':') {
		LOG_MSG("DOS_FindDevice(): Rejecting path '%s'. @: paths are not valid. It may be a sign the program is attempting to locate the boot drive in an undocumented manner not supported by this emulator",name);
		return DOS_DEVICES;
		//ime_flag = true;   // FIXME: <- Why?
	} else {
		if (!DOS_MakeName(name,fullname,&drive)) return DOS_DEVICES;
	}
	char* name_part = strrchr(fullname,'\\');
	if(name_part) {
		*name_part++ = 0;
		//Check validity of leading directory.
		if(!Drives[drive]->TestDir(fullname) && !strcasecmp(name_part, "NUL")) return DOS_DEVICES; //can be invalid
	} else name_part = fullname;

	char* dot = strrchr(name_part,'.');
	if(dot) *dot = 0; //no ext checking

	DOS_CheckOpenExtDevice(name_part);
	for(int index = DOS_DEVICES - 1 ; index >= 0 ; index--) {
		if(Devices[index]) {
			if(Devices[index]->GetInformation() & DeviceInfoFlags::ExternalDevice) {
				if(WildFileCmp(name_part, Devices[index]->name)) {
					if(DOS_CheckExtDevice(name_part, false) != 0) {
						return index;
					} else {
						LOG(LOG_MISC,LOG_DEBUG)("Remove external device driver '%s', no longer in the device chain",name);
						delete Devices[index];
						Devices[index] = nullptr;
						break;
					}
				}
			} else {
				break;
			}
		}
	}

	static char com[5] = { 'C','O','M','1',0 };
	static char lpt[5] = { 'L','P','T','1',0 };
	// AUX is alias for COM1 and PRN for LPT1
	// A bit of a hack. (but less than before).
	// no need for casecmp as makename returns uppercase
	if (strcmp(name_part, "AUX") == 0) name_part = com;
	if (strcmp(name_part, "PRN") == 0) name_part = lpt;

	/* loop through devices */
	for(uint8_t index = 0;index < DOS_DEVICES;index++) {
		if (Devices[index]) {
			if (WildFileCmp(name_part,Devices[index]->name)) return index;
		}
	}
	return DOS_DEVICES;
}

void DOS_AddDevice(DOS_Device * adddev) {
//Caller creates the device. We store a pointer to it
//TODO Give the Device a real handler in low memory that responds to calls
	if (adddev == NULL) E_Exit("DOS_AddDevice() with null ptr");
	for(Bitu i = 0; i < DOS_DEVICES; i++) {
		if (Devices[i] == NULL){
//			LOG_MSG("DOS_AddDevice() %s (%p)",adddev->name,(void*)adddev);
			Devices[i] = adddev;
			Devices[i]->SetDeviceNumber(i);
			return;
		}
	}
	E_Exit("DOS_AddDevice(): Too many devices added");
}

bool DOS_DeviceNameExists(const char* name) {
    for(uint8_t i = 0; i < DOS_DEVICES; i++) {
        if(Devices[i] && WildFileCmp(name, Devices[i]->name))
            return true;
    }
    return false;
}

static void DelDeviceUpdateFiles(const char * deviceName) {
	for (uint8_t handle = 0; handle < DOS_FILES; handle++) {
		DOS_File* file = Files[handle];
		if (file && !strcmp(file->name, deviceName)) {
//			LOG_MSG("Closing %s (%p)",file->name,(void*)file);
			/* DOS_CloseFile() takes care of bookkeeping, including updating
			 * Files. However, we cannot allow references to remain to the
			 * device that we are about to delete. So, we force the reference
			 * counter to be 1. If we do not, DOS_Device::Close() may be called
			 * by DOS_CloseFile() for a deleted device (and crash the process). */
			file->refCtr = 1;
			if (!DOS_CloseFile(handle, true))
				LOG_MSG("WARNING: DOS_CloseFile() failed to close %s",deviceName);
		}
	}
}

void DOS_DelDevice(DOS_Device * dev) {
// We will destroy the device if we find it in our list.
	if (dev == NULL) return E_Exit("DOS_DelDevice() with null ptr");

	/* We should match names, because neither files nor devices have a proper
	 * ID. The address of neither DOS_File nor DOS_Device objects is a proper
	 * ID, because the objects can be copied. Note that device names are
	 * unique, but that separate DOS_File objects can refer to the same device.
	 * - dbjh */
	DelDeviceUpdateFiles(dev->name);

	for (Bitu i = 0; i < DOS_DEVICES; i++) {
		if (Devices[i] != NULL) { /* This code sets Devices[i] to NULL after delete on device name match so don't assume it's non-NULL! */
			if (!strcmp(Devices[i]->name, dev->name)) {
//				LOG_MSG("DOS_DelDevice() %s (%p)",dev->name,(void*)dev);
				delete Devices[i];
				Devices[i] = nullptr;
				return;
			}
		}
	}

	/* hm. unfortunately, too much code in DOSBox assumes that we delete the object.
	 * prior to this fix, failure to delete caused a memory leak */
	LOG_MSG("WARNING: DOS_DelDevice() failed to match device object '%s' (%p). Deleting anyway",dev->name,(void*)dev);
	delete dev;
}

static device_CON *DOS_CON = nullptr;

void DOS_ShutdownDevices(void) {
	DOS_CON = nullptr;
	for (Bitu i=0;i < DOS_DEVICES;i++) {
		if (Devices[i] != NULL) {
//			LOG_MSG("DOS: Shutting down device %s (%p)\n",Devices[i]->name,(void*)Devices[i]);
			delete Devices[i];
			Devices[i] = NULL;
		}
	}

}

bool ANSI_SYS_installed() {
    if (DOS_CON != NULL)
        return DOS_CON->ANSI_SYS_installed();

    return false;
}

uint8_t DOS_GetAnsiAttr() {
    if (DOS_CON != NULL)
        return DOS_CON->GetAnsiAttr();
    return 0;
}

bool DOS_SetAnsiAttr(uint8_t attr) {
    if (DOS_CON != NULL) {
        DOS_CON->SetAnsiAttr(attr);
        return true;
    }
    return false;
}

void DOS_SetupDevices(void) {
	DOS_Device * newdev;
	DOS_CON=new device_CON(); newdev=DOS_CON;
	DOS_AddDevice(newdev);
	DOS_Device * newdev2;
	newdev2=new device_NUL();
	DOS_AddDevice(newdev2);
}
Bitu INT29_HANDLER(void) {
	if (DOS_CON != NULL) {
		unsigned char b = reg_al;
		uint16_t sz = 1;

		DOS_CON->Write(&b,&sz);
	}

	return CBRET_NONE;
}
