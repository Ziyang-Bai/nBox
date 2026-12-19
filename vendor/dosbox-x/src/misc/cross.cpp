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

#include "dosbox.h"
#include "cross.h"
#include "support.h"
#include <sys/stat.h>

dir_information* open_directory(const char* dirname) {
	static dir_information dir;
	dir.dir=opendir(dirname);
	safe_strncpy(dir.base_path,dirname,CROSS_LEN);
	return dir.dir?&dir:NULL;
}
bool read_directory_first(dir_information* dirp, char* entry_name, char* entry_sname, bool& is_directory) {	
	if (!dirp) return false;
	struct dirent* dentry;
	dentry = readdir(dirp->dir);
	if (!dentry) return false;
	safe_strncpy(entry_name,dentry->d_name,CROSS_LEN);
	entry_sname[0]=0;

	char path[2*CROSS_LEN];
	snprintf(path,sizeof(path),"%s/%s",dirp->base_path,entry_name);
	struct stat status;
	is_directory = !stat(path,&status) && S_ISDIR(status.st_mode);
	return true;
}

bool read_directory_next(dir_information* dirp, char* entry_name, char* entry_sname, bool& is_directory) {
	return read_directory_first(dirp,entry_name,entry_sname,is_directory);
}
void close_directory(dir_information* dirp) {
	if (dirp) closedir(dirp->dir);
}

FILE *fopen_wrap(const char *path, const char *mode) {
	return fopen(path, mode);
}
