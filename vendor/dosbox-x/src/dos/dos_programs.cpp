/* Modified from DOSBox 0.74-3 for nBOX-X on 2026-12-19. */

/*
 *  Copyright (C) 2002-2010  The DOSBox Team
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
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

/* $Id: dos_programs.cpp,v 1.94 2009-06-12 20:10:09 c2woody Exp $ */

#include "dosbox.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <string>
#include <vector>
#include "programs.h"
#include "support.h"
#include "drives.h"
#include "cross.h"
#include "regs.h"
#include "callback.h"
#include "dos_system.h"
#include "dos_inc.h"
#include "bios.h"
#include "setup.h"
#include "control.h"
#include "shell.h"
#include "bios_disk.h"
#include <memory>
#include <algorithm>

static void ResolveImageName(std::string &path) {
	struct stat info;
	if (path.find(':') != std::string::npos || !stat(path.c_str(),&info)) return;
	const size_t start = path.rfind('/') + 1;
	const std::string directory = path.substr(0,start);
	const std::string name = path.substr(start);
	const std::string wrapped = name + ".tns";
	dir_information *dir = open_directory(start ? directory.c_str() : ".");
	if (!dir) return;
	char entry[CROSS_LEN], shortname[CROSS_LEN];
	bool is_dir;
	for (bool more = read_directory_first(dir,entry,shortname,is_dir); more;
	     more = read_directory_next(dir,entry,shortname,is_dir)) {
		if (is_dir) continue;
		if (!strcasecmp(entry,name.c_str())) {
			path = directory + entry;
			break;
		}
		if (!strcasecmp(entry,wrapped.c_str())) path = directory + entry;
	}
	close_directory(dir);
}
static bool ResolveDOSImage(std::string &path, bool &readonly) {
	char name[DOS_PATHLENGTH], host[CROSS_LEN];
	uint8_t drive;
	if (!DOS_MakeName(path.c_str(),name,&drive)) return false;
	auto *local = dynamic_cast<localDrive *>(Drives[drive]);
	if (!local || !local->GetSystemFilename(host,name)) return false;
	path = host;
	readonly |= local->readonly;
	return true;
}

static const char *ResolveDisk(std::string &path, bool &readonly) {
	ResolveImageName(path);
	struct stat info;
	if ((stat(path.c_str(),&info) && (!ResolveDOSImage(path,readonly) || stat(path.c_str(),&info))) || S_ISDIR(info.st_mode))
		return "Image not found.";
	for (auto *disk : imageDiskList)
		if (disk && !strcasecmp(disk->diskname.c_str(),path.c_str())) return "Image already mounted in BIOS.";
	for (auto *drive : Drives) {
		auto *fat = dynamic_cast<fatDrive *>(drive);
		if (fat && !strcasecmp(fat->loadedDisk->diskname.c_str(),path.c_str())) return "Image already mounted.";
	}
	return nullptr;
}

static bool MountedByDOS(imageDisk *disk) {
	for (auto *drive : Drives) {
		auto *fat = dynamic_cast<fatDrive *>(drive);
		if (fat && fat->loadedDisk == disk) return true;
	}
	return false;
}

class MOUNT : public Program {
public:
	explicit MOUNT(bool image) : image(image) {}
	void Run() override;
private:
	bool image;
};

void MOUNT::Run() {
	if (!cmd->GetCount()) {
		for (int i=0; i<DOS_DRIVES; ++i) {
			if (Drives[i]) WriteOut("%c: %s%s\n",'A'+i,Drives[i]->GetInfo(),Drives[i]->readonly ? " (read only)" : "");
		}
		return;
	}
	if (control->SecureMode()) {
		WriteOut("Mount commands disabled in secure mode.\n");
		return;
	}
	std::string letter, path, type, size, label, fs;
	const bool unmount = cmd->FindExist("-u",true);
	bool readonly = cmd->FindExist("-ro",true);
	cmd->FindString("-t",type,true);
	cmd->FindString("-size",size,true);
	cmd->FindString("-label",label,true);
	cmd->FindString("-fs",fs,true);
	cmd->FindCommand(1,letter);
	const bool raw = image && letter.size()==1 && letter[0]>='0' && letter[0]<'0'+MAX_DISK_IMAGES;
	if (letter.empty() || letter.size()>2 ||
	    (letter.size()==2 && letter[1]!=':') || (!raw && !isalpha((unsigned char)letter[0])) ||
	    (unmount ? cmd->GetCount()!=1 : cmd->GetCount()!=2 || !cmd->FindCommand(2,path) || path.empty()) ||
	    (!type.empty() && strcasecmp(type.c_str(),"floppy") && strcasecmp(type.c_str(),image ? "hdd" : "dir")) ||
	    (!fs.empty() && (!image || strcasecmp(fs.c_str(),raw ? "none" : "fat")))) {
		WriteOut(image ? "IMGMOUNT drive image [-t floppy|hdd] [-fs fat] [-size bps,spt,heads,cyl] [-ro]\n"
		                 "IMGMOUNT 0-5 image -fs none [-size bps,spt,heads,cyl] [-ro]\n" :
		                 "MOUNT drive folder [-t dir|floppy] [-size bps,spc,total,free] [-label name] [-ro]\n");
		WriteOut("Use -u drive to unmount.\n");
		return;
	}
	const int drive = raw ? letter[0]-'0' : toupper((unsigned char)letter[0])-'A';
	if (unmount) {
		if (raw) {
			if (!imageDiskList[drive]) WriteOut("BIOS drive not mounted.\n");
			else if (MountedByDOS(imageDiskList[drive])) WriteOut("Unmount the DOS drive first.\n");
			else SetBIOSDisk(drive,nullptr);
			return;
		}
		if (!Drives[drive]) WriteOut("Drive not mounted.\n");
		else if (DriveManager::InUse(drive) || DriveManager::UnmountDrive(drive)) WriteOut("Drive in use.\n");
		else if (drive == DOS_GetDefaultDrive()) DOS_SetDefaultDrive(ZDRIVE_NUM);
		return;
	}
	if (raw ? imageDiskList[drive]!=nullptr : Drives[drive]!=nullptr) {
		WriteOut("Drive already mounted.\n");
		return;
	}
	unsigned int bps=0, sectors=0, total=0, free=0;
	if (!size.empty() && (sscanf(size.c_str(),"%u,%u,%u,%u",&bps,&sectors,&total,&free)!=4 ||
	    !sectors || sectors>255 || !total || total>65535 || !bps || bps>65535 ||
	    (image ? bps!=512 || !free || total>255 || free>65535 : free>total))) {
		WriteOut("Invalid -size geometry.\n");
		return;
	}
	std::unique_ptr<DOS_Drive> disk;
	struct stat info;
	bool floppy = type.empty() ? drive<2 : !strcasecmp(type.c_str(),"floppy");
	if (image) {
		if (const char *error = ResolveDisk(path,readonly)) {
			WriteOut("%s\n",error);
			return;
		}
		if (raw) {
			if (floppy != (drive < 2)) {
				WriteOut("Use 0-1 for floppies, 2-5 for hard disks.\n");
				return;
			}
			std::unique_ptr<imageDisk> media(imageDisk::Open(path.c_str(),readonly,!floppy));
			if (!media) {
				WriteOut("Cannot open disk image.\n");
				return;
			}
			if (bps) media->Set_Geometry(total,free,sectors,bps);
			else if (media->hardDrive) media->Set_GeometryForHardDisk();
			if (!media->active || media->hardDrive == floppy) {
				WriteOut("Invalid disk image geometry.\n");
				return;
			}
			WriteOut("BIOS %d: %s%s\n",drive,path.c_str(),media->readOnly ? " (read only)" : "");
			SetBIOSDisk(drive,media.release());
			return;
		}
		auto *fat = new fatDrive(path.c_str(),bps,sectors,total,free,readonly);
		disk.reset(fat);
		if (!fat->created_successfully) {
			WriteOut("Cannot mount FAT image: %s\n",path.c_str());
			return;
		}
		floppy = !fat->loadedDisk->hardDrive;
	} else {
		std::replace(path.begin(),path.end(),'\\','/');
		if (path.back()!='/') path+='/';
		if (path.size()+DOS_PATHLENGTH+2>=CROSS_LEN || stat(path.c_str(),&info) || !S_ISDIR(info.st_mode)) {
			WriteOut("Invalid folder: %s\n",path.c_str());
			return;
		}
		if (size.empty()) {
			bps=512;
			sectors=floppy ? 1 : 127;
			total=floppy ? 2880 : 16383;
			free=floppy ? 2880 : 4031;
		}
		disk.reset(new localDrive(path.c_str(),bps,sectors,total,free,floppy ? 0xf0 : 0xf8));
		disk->readonly = readonly;
		if (label.empty()) label=std::string(1,'A'+drive)+(floppy ? "_FLOPPY" : "_DRIVE");
		disk->SetLabel(label.c_str(),false,false);
	}
	if (DriveManager::MountDrive(drive,disk.get(),floppy ? 0xf0 : 0xf8)) {
		WriteOut("Cannot mount drive.\n");
		return;
	}
	WriteOut("%c: %s%s\n",'A'+drive,disk->GetInfo(),disk->readonly ? " (read only)" : "");
	disk.release();
}

static void MOUNT_ProgramStart(Program **make) { *make=new MOUNT(false); }
static void IMGMOUNT_ProgramStart(Program **make) { *make=new MOUNT(true); }

class BOOT : public Program {
public:
	void Run() override {
		if (control->SecureMode()) {
			WriteOut("BOOT disabled in secure mode.\n");
			return;
		}
		std::string drive, path;
		const bool select = cmd->FindString("-l",drive,true);
		int slot = 0;
		std::unique_ptr<imageDisk> media;
		if (select && !cmd->GetCount() && (drive.size()==1 || (drive.size()==2 && drive[1]==':'))) {
			slot = toupper((unsigned char)drive[0])-'A';
		} else if (!select && cmd->GetCount()==1 && cmd->FindCommand(1,path) && !path.empty() && path[0]!='-') {
			bool readonly = false;
			if (const char *error = ResolveDisk(path,readonly)) {
				WriteOut("%s\n",error);
				return;
			}
			media.reset(imageDisk::Open(path.c_str(),readonly));
			if (!media) {
				WriteOut("Cannot open disk image.\n");
				return;
			}
			if (media->hardDrive) {
				slot = 2;
				media->Set_GeometryForHardDisk();
			}
			if (imageDiskList[slot]) {
				WriteOut("BIOS drive already mounted.\n");
				return;
			}
		} else slot = -1;
		if (slot < 0 || slot >= MAX_DISK_IMAGES) {
			WriteOut("BOOT image | BOOT -l A-F\n");
			return;
		}
		imageDisk *disk = media ? media.get() : imageDiskList[slot];
		BootSector boot;
		if (!disk || !disk->active || disk->Read_Sector(0,0,1,boot.data,sizeof boot.data) != Int13Status::NoError) {
			WriteOut("Cannot read boot sector on %c:.\n",'A'+slot);
			return;
		}
		if (slot >= 2 && (boot.data[510]!=0x55 || boot.data[511]!=0xaa)) {
			WriteOut("Missing hard disk boot signature.\n");
			return;
		}
		if (media) SetBIOSDisk(slot,media.release());
		boot.drive = slot < 2 ? slot : 0x80 + slot - 2;
		WriteOut("Booting from %c:...\n",'A'+slot);
		throw boot;
	}
};

static void BOOT_ProgramStart(Program **make) { *make=new BOOT; }

class MEM : public Program {
public:
	void Run(void) {
		/* Show conventional Memory */
		WriteOut("\n");

		uint16_t umb_start=dos_infoblock.GetStartOfUMBChain();
		uint8_t umb_flag=dos_infoblock.GetUMBChainState();
		uint8_t old_memstrat=DOS_GetMemAllocStrategy()&0xff;
		if (umb_start!=0xffff) {
			if ((umb_flag&1)==1) DOS_LinkUMBsToMemChain(0);
			DOS_SetMemAllocStrategy(0);
		}

		uint16_t seg,blocks;blocks=0xffff;
		DOS_AllocateMemory(&seg,&blocks);
		if ((machine==MCH_PCJR) && (real_readb(0x2000,0)==0x5a) && (real_readw(0x2000,1)==0) && (real_readw(0x2000,3)==0x7ffe)) {
			WriteOut(MSG_Get("PROGRAM_MEM_CONVEN"),0x7ffe*16/1024);
		} else WriteOut(MSG_Get("PROGRAM_MEM_CONVEN"),blocks*16/1024);

		if (umb_start!=0xffff) {
			DOS_LinkUMBsToMemChain(1);
			DOS_SetMemAllocStrategy(0x40);	// search in UMBs only

			uint16_t largest_block=0,total_blocks=0,block_count=0;
			for (;; block_count++) {
				blocks=0xffff;
				DOS_AllocateMemory(&seg,&blocks);
				if (blocks==0) break;
				total_blocks+=blocks;
				if (blocks>largest_block) largest_block=blocks;
				DOS_AllocateMemory(&seg,&blocks);
			}

			uint8_t current_umb_flag=dos_infoblock.GetUMBChainState();
			if ((current_umb_flag&1)!=(umb_flag&1)) DOS_LinkUMBsToMemChain(umb_flag);
			DOS_SetMemAllocStrategy(old_memstrat);	// restore strategy

			if (block_count>0) WriteOut(MSG_Get("PROGRAM_MEM_UPPER"),total_blocks*16/1024,block_count,largest_block*16/1024);
		}

		/* Test for and show free XMS */
		reg_ax=0x4300;CALLBACK_RunRealInt(0x2f);
		if (reg_al==0x80) {
			reg_ax=0x4310;CALLBACK_RunRealInt(0x2f);
			uint16_t xms_seg=SegValue(es);uint16_t xms_off=reg_bx;
			reg_ah=8;
			CALLBACK_RunRealFar(xms_seg,xms_off);
			if (!reg_bl) {
				WriteOut(MSG_Get("PROGRAM_MEM_EXTEND"),reg_dx);
			}
		}	
		/* Test for and show free EMS */
		uint16_t handle;
		char emm[9] = { 'E','M','M','X','X','X','X','0',0 };
		if (DOS_OpenFile(emm,0,&handle)) {
			DOS_CloseFile(handle);
			reg_ah=0x42;
			CALLBACK_RunRealInt(0x67);
			WriteOut(MSG_Get("PROGRAM_MEM_EXPAND"),reg_bx*16);
		}
	}
};


static void MEM_ProgramStart(Program * * make) {
	*make=new MEM;
}

// LOADFIX

class LOADFIX : public Program {
public:
	void Run(void);
};

void LOADFIX::Run(void) 
{
	uint16_t commandNr	= 1;
	uint16_t kb			= 64;
	if (cmd->FindCommand(commandNr,temp_line)) {
		if (temp_line[0]=='-') {
			char ch = temp_line[1];
			if ((toupper((unsigned char)ch)=='D') || (toupper((unsigned char)ch)=='F')) {
				// Deallocate all
				DOS_FreeProcessMemory(0x40);
				WriteOut(MSG_Get("PROGRAM_LOADFIX_DEALLOCALL"),kb);
				return;
			} else {
				// Set mem amount to allocate
				kb = atoi(temp_line.c_str()+1);
				if (kb==0) kb=64;
				commandNr++;
			}
		}
	}
	// Allocate Memory
	uint16_t segment;
	uint16_t blocks = kb*1024/16;
	if (DOS_AllocateMemory(&segment,&blocks)) {
		DOS_MCB mcb((uint16_t)(segment-1));
		mcb.SetPSPSeg(0x40);			// use fake segment
		WriteOut(MSG_Get("PROGRAM_LOADFIX_ALLOC"),kb);
		// Prepare commandline...
		if (cmd->FindCommand(commandNr++,temp_line)) {
			// get Filename
			char filename[128];
			safe_strncpy(filename,temp_line.c_str(),128);
			// Setup commandline
			char args[256];
			args[0] = 0;
			while (cmd->FindCommand(commandNr++,temp_line)) {
				if(sizeof(args)-strlen(args)-1 < temp_line.length()+1)
					break;
				strcat(args,temp_line.c_str());
				strcat(args," ");
			}			
			// Use shell to start program
			DOS_Shell shell;
			shell.Execute(filename,args);
			DOS_FreeMemory(segment);		
			WriteOut(MSG_Get("PROGRAM_LOADFIX_DEALLOC"),kb);
		}
	} else {
		WriteOut(MSG_Get("PROGRAM_LOADFIX_ERROR"),kb);	
	}
}

static void LOADFIX_ProgramStart(Program * * make) {
	*make=new LOADFIX;
}

// RESCAN

class RESCAN : public Program {
public:
	void Run(void);
};

void RESCAN::Run(void) 
{
	// Get current drive
	uint8_t drive = DOS_GetDefaultDrive();
	if (Drives[drive]) {
		Drives[drive]->EmptyCache();
		WriteOut(MSG_Get("PROGRAM_RESCAN_SUCCESS"));
	}
}

static void RESCAN_ProgramStart(Program * * make) {
	*make=new RESCAN;
}

class INTRO : public Program {
public:
	void Run(void) {
		/* Only run if called from the first shell (Xcom TFTD runs any intro file in the path) */
		if(DOS_PSP(dos.psp()).GetParent() != DOS_PSP(DOS_PSP(dos.psp()).GetParent()).GetParent()) return;
		WriteOut("MOUNT C .           Mount this folder as C:\n"
		         "IMGMOUNT A disk.img Mount a FAT image (.tns suffix optional)\n"
		         "BOOT -l C           Boot first BIOS hard disk\n"
		         "MOUNT -u A          Remove drive A:\n"
		         "RESCAN              Refresh the current folder\n"
		         "MEM                 Display available memory\n"
		         "HELP                List shell commands\n");
	}
};

static void INTRO_ProgramStart(Program * * make) {
	*make=new INTRO;
}

void DOS_SetupPrograms() {
	MSG_Add("PROGRAM_MEM_CONVEN","%10d Kb free conventional memory\n");
	MSG_Add("PROGRAM_MEM_EXTEND","%10d Kb free extended memory\n");
	MSG_Add("PROGRAM_MEM_EXPAND","%10d Kb free expanded memory\n");
	MSG_Add("PROGRAM_MEM_UPPER","%10d Kb free upper memory in %d blocks (largest UMB %d Kb)\n");

	MSG_Add("PROGRAM_LOADFIX_ALLOC","%d kb allocated.\n");
	MSG_Add("PROGRAM_LOADFIX_DEALLOC","%d kb freed.\n");
	MSG_Add("PROGRAM_LOADFIX_DEALLOCALL","Used memory freed.\n");
	MSG_Add("PROGRAM_LOADFIX_ERROR","Memory allocation error.\n");
	MSG_Add("PROGRAM_RESCAN_SUCCESS","Drive cache cleared.\n");
	PROGRAMS_MakeFile("MOUNT.COM",MOUNT_ProgramStart);
	PROGRAMS_MakeFile("MEM.COM",MEM_ProgramStart);
	PROGRAMS_MakeFile("LOADFIX.COM",LOADFIX_ProgramStart);
	PROGRAMS_MakeFile("RESCAN.COM",RESCAN_ProgramStart);
	PROGRAMS_MakeFile("INTRO.COM",INTRO_ProgramStart);
	PROGRAMS_MakeFile("IMGMOUNT.COM", IMGMOUNT_ProgramStart);
	PROGRAMS_MakeFile("BOOT.COM", BOOT_ProgramStart);
}
