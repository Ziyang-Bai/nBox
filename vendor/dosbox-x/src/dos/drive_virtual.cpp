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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "dosbox.h"
#include "dos_inc.h"
#include "drives.h"
#include "logging.h"
#include "support.h"
#include "regs.h"

struct VFILE_Block {
	const char *name;
	uint8_t *data;
	uint32_t size;
	VFILE_Block *next;
};

static VFILE_Block *first_file;

static const VFILE_Block *FindVirtualFile(const char *name) {
	for (auto *file=first_file; file; file=file->next)
		if (!strcasecmp(file->name,name)) return file;
	return nullptr;
}

void VFILE_Register(const char *name,uint8_t *data,uint32_t size) {
	first_file = new VFILE_Block{name,data,size,first_file};
}

void VFILE_Shutdown(void) {
	while (first_file != NULL) {
		VFILE_Block *n = first_file->next;
		delete first_file;
		first_file = n;
	}
}
class Virtual_File : public DOS_File {
public:
	Virtual_File(uint8_t * in_data,uint32_t in_size);
	bool Read(uint8_t * data,uint16_t * size) override;
	bool Write(const uint8_t * data,uint16_t * size) override;
	bool Seek(uint32_t * new_pos,uint32_t type) override;
	bool Close() override;
	uint16_t GetInformation(void) override;
private:
	uint32_t file_size;
    uint32_t file_pos = 0;
	uint8_t * file_data;
};

Virtual_File::Virtual_File(uint8_t* in_data, uint32_t in_size) : file_size(in_size), file_data(in_data) {
	date=DOS_PackDate(2002,10,1);
	time=DOS_PackTime(12,34,56);
	open=true;
}

bool Virtual_File::Read(uint8_t * data,uint16_t * size) {
	uint32_t left=file_size-file_pos;
	if (left<=*size) { 
		memcpy(data,&file_data[file_pos],left);
		*size=(uint16_t)left;
	} else {
		memcpy(data,&file_data[file_pos],*size);
	}
	file_pos+=*size;
	return true;
}

bool Virtual_File::Write(const uint8_t * data,uint16_t * size){
    (void)data;//UNUSED
    (void)size;//UNUSED
	/* Not really writable */
	return false;
}

bool Virtual_File::Seek(uint32_t * new_pos,uint32_t type){
	switch (type) {
	case DOS_SEEK_SET:
		if (*new_pos<=file_size) file_pos=*new_pos;
		else return false;
		break;
	case DOS_SEEK_CUR:
		if ((*new_pos+file_pos)<=file_size) file_pos=*new_pos+file_pos;
		else return false;
		break;
	case DOS_SEEK_END:
		if (*new_pos<=file_size) file_pos=file_size-*new_pos;
		else return false;
		break;
	}
	*new_pos=file_pos;
	return true;
}

bool Virtual_File::Close(){
	return true;
}


uint16_t Virtual_File::GetInformation(void) {
	return DeviceInfoFlags::NotWritten;  // read-only drive
}


Virtual_Drive::Virtual_Drive() {
	strcpy(info,"Internal Virtual Drive");
	readonly = true;
}

bool Virtual_Drive::FileOpen(DOS_File **file,const char *name,uint32_t flags) {
	if ((flags & 3) != OPEN_READ && WriteProtected()) return false;
	const auto *entry = FindVirtualFile(name);
	if (!entry) {
		DOS_SetError(DOSERR_FILE_NOT_FOUND);
		return false;
	}
	auto *vfile = new Virtual_File(entry->data,entry->size);
	vfile->SetName(entry->name);
	vfile->flags = flags;
	*file = vfile;
	return true;
}

bool Virtual_Drive::TestDir(const char *dir) {
	return !*dir;
}

bool Virtual_Drive::FileExists(const char *name) {
	return FindVirtualFile(name) != nullptr;
}

bool Virtual_Drive::FileStat(const char *name,FileStat_Block *status) {
	const auto *entry = FindVirtualFile(name);
	if (!entry) return false;
	status->attr = DOS_ATTR_READ_ONLY | DOS_ATTR_ARCHIVE;
	status->size = entry->size;
	status->date = DOS_PackDate(2002,10,1);
	status->time = DOS_PackTime(12,34,56);
	return true;
}

bool Virtual_Drive::GetFileAttr(const char *name,uint16_t *attr) {
	if (!FileExists(name)) return false;
	*attr = DOS_ATTR_READ_ONLY | DOS_ATTR_ARCHIVE;
	return true;
}

unsigned long Virtual_Drive::GetCompressedSize(char *name) {
	const auto *entry = FindVirtualFile(name);
	return entry ? entry->size : 0xffffffffUL;
}

bool Virtual_Drive::GetFileAttrEx(char *name,struct stat *status) {
	const auto *entry = FindVirtualFile(name);
	if (!entry) return false;
	*status = {};
	status->st_mode = S_IFREG | S_IRUSR;
	status->st_size = entry->size;
	return true;
}

bool Virtual_Drive::FindFirst(const char *dir,DOS_DTA &dta,bool fcb_findfirst) {
	if (*dir) {
		DOS_SetError(DOSERR_PATH_NOT_FOUND);
		return false;
	}
	dta.SetDirID(0);
	uint8_t attr;
	char pattern[DOS_NAMELENGTH_ASCII];
	dta.GetSearchParams(attr,pattern);
	if (attr == DOS_ATTR_VOLUME || ((attr & DOS_ATTR_VOLUME) && !fcb_findfirst && WildFileCmp(GetLabel(),pattern))) {
		dta.SetResult(GetLabel(),0,0,0,DOS_ATTR_VOLUME);
		return true;
	}
	return FindNext(dta);
}

bool Virtual_Drive::FindNext(DOS_DTA &dta) {
	char pattern[DOS_NAMELENGTH_ASCII];
	uint8_t attr;
	dta.GetSearchParams(attr,pattern);
	uint16_t start = dta.GetDirID(), index=0;
	for (auto *entry=first_file; entry && attr != DOS_ATTR_VOLUME; entry=entry->next) {
		if (index++ < start || !WildFileCmp(entry->name,pattern)) continue;
		dta.SetDirID(index);
		dta.SetResult(entry->name,entry->size,DOS_PackDate(2002,10,1),DOS_PackTime(12,34,56),DOS_ATTR_READ_ONLY | DOS_ATTR_ARCHIVE);
		return true;
	}
	DOS_SetError(DOSERR_NO_MORE_FILES);
	return false;
}

bool Virtual_Drive::FileCreate(DOS_File **,const char *,uint16_t) { return !WriteProtected(); }
bool Virtual_Drive::FileUnlink(const char *) { return !WriteProtected(); }
bool Virtual_Drive::MakeDir(const char *) { return !WriteProtected(); }
bool Virtual_Drive::RemoveDir(const char *) { return !WriteProtected(); }
bool Virtual_Drive::SetFileAttr(const char *,uint16_t) { return !WriteProtected(); }
bool Virtual_Drive::Rename(const char *,const char *) { return !WriteProtected(); }
bool Virtual_Drive::AllocationInfo(uint16_t * _bytes_sector,uint8_t * _sectors_cluster,uint16_t * _total_clusters,uint16_t * _free_clusters) {
	*_bytes_sector=512;
	*_sectors_cluster=32;
	*_total_clusters=32765;	// total size is always 500 mb
	*_free_clusters=0;		// nothing free here
	return true;
}

uint8_t Virtual_Drive::GetMediaByte(void) {
	return 0xF8;
}

bool Virtual_Drive::isRemote(void) {
	std::string psp_name;
	DOS_MCB psp_mcb(dos.psp()-1);
	psp_name = psp_mcb.GetFileName();
	if (psp_name == "SCANDISK" || psp_name == "CHKDSK") {
		/* Check for SCANDISK.EXE (or CHKDSK.EXE) and return true (Wengier) */
		return true;
	}
	/* Automatically detect if called by SCANDISK.EXE even if it is renamed (tested with the program from MS-DOS 6.20 to Windows ME) */
    if (dos.version.major >= 5 && reg_sp >=0x4000 && mem_readw(SegPhys(ss)+reg_sp)/0x100 == 0x1 && mem_readw(SegPhys(ss)+reg_sp+2)/0x100 >= 0xB && mem_readw(SegPhys(ss)+reg_sp+2)/0x100 <= 0x12)
		return true;

	return false;
}

bool Virtual_Drive::isRemovable(void) {
	return false;
}

Bits Virtual_Drive::UnMount(void) {
	return 1;
}

char const* Virtual_Drive::GetLabel(void) {
	return "DOSBOX-X";
}
