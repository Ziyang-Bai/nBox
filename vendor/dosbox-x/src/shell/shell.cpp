/*
 *  Copyright (C) 2002-2021  The DOSBox Team
 *  Modified for nBOX-X on 2026-12-19.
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

#include <assert.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>
#include "dosbox.h"
#include "logging.h"
#include "regs.h"
#include "control.h"
#include "shell.h"
#include "cpu.h"
#include "callback.h"
#include "dos_inc.h"
#include "support.h"
#include "../dos/drives.h"
#include "../ints/int10.h"
#include <unistd.h>
#include <time.h>
#include <string>
#include <sstream>
#include <vector>
static bool stdin_redirected;              // status of redirection (false if not redirected)
static bool stdout_redirected;             // status of redirection (false if not redirected)

extern bool shell_keyboard_flush;
extern bool ctrlbrk, DOS_BreakConioFlag;
bool dos_shell_running_program = false;
static unsigned int dosbox_shell_env_size = 1024;
DOS_Device* DOS_GetCONDevice(void);
bool outcon = true, usecon = true, pipetmpdev = true;
bool shellrun = false, prepared = false, testerr = false;

char char_yes = 'y', char_no = 'n'; // YES NO CHARS in lower case

uint16_t shell_psp = 0;
Bitu call_int2e = 0;
Bitu call_int23 = 0;

static Bitu call_shellstop = 0;
/* Larger scope so shell_del autoexec can use it to
 * remove things from the environment */
DOS_Shell * first_shell = nullptr;

static Bitu shellstop_handler(void) {
	return CBRET_STOP;
}

void SHELL_ProgramStart(Program * * make) {
	*make = new DOS_Shell;
}
//Repeat it with the correct type, could do it in the function below, but this way it should be
//clear that if the above function is changed, this function might need a change as well.
static void SHELL_ProgramStart_First_shell(DOS_Shell * * make) {
	DOS_Shell *sh = new DOS_Shell;
	sh->free_your_own_psp = true; /* shell does not exit normally using INT 21h and must free it's own memory by itself */
	*make = sh;
}
DOS_Shell::~DOS_Shell() {
	if (bf != NULL) delete bf; /* free batch file */

	/* shell termination is not handled like a normal program.
	 * memory allocated by the shell is not automatically freed on termination.
	 * files are not automatically closed */
	if (free_your_own_psp && psp && psp->GetSegment()) {
		DOS_FreeProcessMemory(psp->GetSegment());
        free_your_own_psp = false;
		/* NTS: DOS_PSP would ideally allow JFT handle operations regardless of whatever the
		 *      current PSP segment is, but that's not how the code is written */
		const uint16_t o_psp = dos.psp();
		dos.psp(psp->GetSegment());
		psp->CloseFiles();
		dos.psp(o_psp);
	}

	if (psp->GetSegment() == shell_psp)
		shell_psp = 0;
}

DOS_Shell::DOS_Shell():Program(){
	input_handle=STDIN;
	echo=true;
	exit=false;
	perm = false;
	bf = nullptr;
	call=false;
	exec=false;
	lfnfor = uselfn;
	input_eof=false;
	completion_index = 0;
}

Bitu DOS_Shell::GetRedirection(char *s, char **ifn, char **ofn, char **toc,bool * append) {

	char * lr=s;
	char * lw=s;
	char ch;
	Bitu num=0;
	bool quote = false;
	char* t;
	int q;

	while ( (ch=*lr++) ) {
		if(quote && ch != '"') { /* don't parse redirection within quotes. Not perfect yet. Escaped quotes will mess the count up */
			*lw++ = ch;
			continue;
		}
		switch (ch) {
		case '"':
			quote = !quote;
			break;
		case '>':
			*append = ((*lr) == '>');
			if (*append)
				lr++;
			lr = ltrim(lr);
			if (*ofn)
				free(*ofn);
			*ofn = lr;
			q = 0;
			while (*lr && (q/2*2!=q || *lr != ' ') && *lr != '<' && *lr != '|') {
				if (*lr=='"')
					q++;
				lr++;
			}
			// if it ends on a : => remove it.
			if ((*ofn != lr) && (lr[-1] == ':'))
				lr[-1] = 0;
			t = (char*)malloc(lr-*ofn+1);
			safe_strncpy(t, *ofn, lr-*ofn+1);
			*ofn = t;
			continue;
		case '<':
			if (*ifn)
				free(*ifn);
			lr = ltrim(lr);
			*ifn = lr;
			q = 0;
			while (*lr && (q/2*2!=q || *lr != ' ') && *lr != '>' && *lr != '|') {
				if (*lr=='"')
					q++;
				lr++;
			}
			if ((*ifn != lr) && (lr[-1] == ':'))
				lr[-1] = 0;
			t = (char*)malloc(lr-*ifn+1);
			safe_strncpy(t, *ifn, lr-*ifn+1);
			*ifn = t;
			continue;
		case '|':
			num++;
			if (*toc)
				free(*toc);
			lr = ltrim(lr);
			*toc = lr;
			while (*lr)
				lr++;
			t = (char*)malloc(lr-*toc+1);
			safe_strncpy(t, *toc, lr-*toc+1);
			*toc = t;
			continue;
		}
		*lw++=ch;
	}
	*lw=0;
	return num;
}

DOS_COMMAND_TYPE DOS_Shell::DOS_GetCommandType(const char* command)
{
    if(!command || !*command) return DOS_COMMAND_NONE;

    char name[DOS_PATHLENGTH];
    safe_strncpy(name, command, sizeof(name));

    /* Extract command name */
    char* p = name;

    if(*p == '"') {
        p++;
        char* end = strchr(p, '"');
        if(!end) return DOS_COMMAND_NONE;
        memmove(name, p, end - p);
        name[end - p] = 0;
    }
    else {
        p = strpbrk(name, " \t<>|");
        if(p) *p = 0;
    }

    /* Check shell command */
    DOS_COMMAND_TYPE cmd_type = DOS_IsShellCommand(name);
    if(cmd_type == DOS_COMMAND_SHELL)
        return cmd_type;
    else if(cmd_type == DOS_COMMAND_CALL)
        return DOS_COMMAND_BATCH;

    /* Check extension */
    char* ext = strrchr(name, '.');
    if(ext) {
        if(!strcasecmp(ext, ".BAT"))
            return Which(name) ? DOS_COMMAND_BATCH : DOS_COMMAND_NONE;
        if(!strcasecmp(ext, ".COM"))
            return Which(name) ? DOS_COMMAND_COM : DOS_COMMAND_NONE;
        if(!strcasecmp(ext, ".EXE"))
            return Which(name) ? DOS_COMMAND_EXE : DOS_COMMAND_NONE;
        return DOS_COMMAND_NONE;
    }

    /* Search executable extensions */
    strcat(name, ".COM");
    if(Which(name)) return DOS_COMMAND_COM;

    name[strlen(name) - 4] = 0;
    strcat(name, ".EXE");
    if(Which(name)) return DOS_COMMAND_EXE;

    name[strlen(name) - 4] = 0;
    strcat(name, ".BAT");
    if(Which(name)) return DOS_COMMAND_BATCH;

    return DOS_COMMAND_NONE;
}

class device_TMP : public DOS_Device {
public:
    std::string str = "";
    unsigned long long curpos = 0;
	device_TMP(char *name) { SetName(name); };
	bool Read(uint8_t * data,uint16_t * size) override {
        int i;
        for (i=0; i<*size; i++) {
            if (curpos+i>=str.size()) break;
            *data++ = str.substr(curpos++, 1)[0];
        }
		*size = i;
		return true;
	}
	bool Write(const uint8_t * data,uint16_t * size) override {
        for (int i=0; i<*size; i++) str += std::string(1, data[i]);
		return true;
	}
	bool Seek(uint32_t * pos,uint32_t type) override {
		switch (type) {
            case 0:
                curpos = *pos;
                break;
            case 1:
                curpos = curpos+*pos;
                break;
            case 2:
                curpos = str.size()+*pos;
                break;
            default:
                DOS_SetError(DOSERR_FUNCTION_NUMBER_INVALID);
                return false;
		}
		if (curpos > str.size()) curpos = str.size();
		return true;
	}
	bool Close() override { return true; }
	uint16_t GetInformation(void) override { return (RunningProgram == "WCLIP" ? 0 : DeviceInfoFlags::Device) | DeviceInfoFlags::EofOnInput; }
	bool ReadFromControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) override { (void)bufptr; (void)size; (void)retcode; return false; }
	bool WriteToControlChannel(PhysPt bufptr,uint16_t size,uint16_t * retcode) override { (void)bufptr; (void)size; (void)retcode; return false; }
};

void DOS_Shell::ParseLine(char * line) {
	LOG(LOG_EXEC,LOG_DEBUG)("Parsing command line: %s",line);
	/* Check for a leading @ */
	if (line[0] == '@') line[0] = ' ';
	line = trim(line);

	/* Do redirection and pipe checks */

	char * in  = nullptr;
	char * out = nullptr;
	char * toc = nullptr;

	uint16_t dummy,dummy2;
    uint16_t saved_stdout = 0xff, saved_stdin = 0xff; 
	uint32_t bigdummy = 0;
	bool append;
	bool normalstdin  = false;	/* whether stdin/out are open on start. */
	bool normalstdout = false;	/* Bug: Assumed is they are "con"      */

    DOS_COMMAND_TYPE cmd_type = DOS_GetCommandType(line);
    if(cmd_type != DOS_COMMAND_BATCH)           // Genuine MS-DOS doesn't redirect batch files
        GetRedirection(line, &in, &out, &toc, &append);
    if(out && cmd_type == DOS_COMMAND_NONE) {   // Don't redirect output if command doesn't exist,
        free(out);                              // but pipes are allowed to redirect output
        out = nullptr;
    }
    /* TO-DO: Handle redirecting inputs */

	if(toc && *trim(toc) == '\0') {
		SyntaxError(); /* No command to pass output */
		if(in) free(in);
		if(out) free(out);
		if(toc) free(toc);
		return;
	}

	if (in || out || toc) {
		normalstdin  = (psp->GetFileHandle(0) != 0xff);
		normalstdout = (psp->GetFileHandle(1) != 0xff);
        if(in && normalstdin) {
            if(!DOS_DuplicateEntry(0, &saved_stdin))
                saved_stdin = 0xff;
        }

        if((out || toc) && normalstdout) {
            if(!DOS_DuplicateEntry(1, &saved_stdout))
                saved_stdout = 0xff;
        }
	}
	if (in) {
		if(DOS_OpenFile(in,OPEN_READ,&dummy)) {	//Test if file exists
			DOS_CloseFile(dummy);
			LOG_MSG("SHELL:Redirect input from %s",in);
			if(normalstdin) DOS_CloseFile(0);	//Close stdin
            DOS_OpenFile(in, OPEN_READ, &dummy); //Open new stdin
		} else {
			WriteOut(!*in?"File open error\n":(dos.errorcode==DOSERR_ACCESS_DENIED?MSG_Get("SHELL_CMD_FILE_ACCESS_DENIED"):"File open error - %s\n"), in);
			if(in) free(in);
			if(out) free(out);
			if(toc) free(toc);
			return;
		}
	}
	bool fail=false;
    char pipetmp[270];
    pipetmp[0] = 0;
	uint16_t fattr;
    static uint32_t pipeid_counter = 0;
    if(toc) {
		// Try to get TEMP or TMP environment variable
		std::string tempPath;
		if(!GetEnvStr("TEMP", tempPath) && !GetEnvStr("TMP", tempPath)) {
			// Fallback: use current drive root as fallback directory (e.g., "C:\")
			char currentDrive = DOS_GetDefaultDrive() + 'A';
			tempPath = std::string(1, currentDrive) + ":\\";
		}
		else {
			// Extract directory from environmental variable
			std::string::size_type idx = tempPath.find('=');
			if(idx != std::string::npos)
				tempPath = tempPath.substr(idx + 1);
		}

		// Ensure the path ends with backslash
		if(!tempPath.empty() && tempPath.back() != '\\') {
			tempPath += '\\';
		}

		// Check if directory is valid
		uint16_t fattr;
		if(!(DOS_GetFileAttr(tempPath.c_str(), &fattr) && (fattr & DOS_ATTR_DIRECTORY))) {
			// Fallback to current drive root again if directory is invalid
			char currentDrive = DOS_GetDefaultDrive() + 'A';
			tempPath = std::string(1, currentDrive) + ":\\";
		}

		// Assign to tempEnv after fixing the path
		const char* tempEnv = tempPath.c_str();

		// Generate unique pipe file path
        bool found = false;

        for(uint32_t i = 0; i < 10000; i++) {
            uint32_t pipeid = pipeid_counter++ % 10000;
            snprintf(pipetmp, sizeof(pipetmp), "%spipe%u.tmp", tempEnv, (unsigned int)pipeid);

            if(!DOS_GetFileAttr(pipetmp, &fattr)) {
                found = true;
                break;
            }
        }

        if(!found) pipetmp[0] = 0;

	}
	DOS_Device *tmpdev = NULL;
	if (out||toc) {
		//if (out&&toc) WriteOut(!*out?"Duplicate redirection\n":"Duplicate redirection - %s\n", out);
        LOG_MSG("SHELL:Redirect output to %s",
            toc ? (*pipetmp ? pipetmp : "(empty pipetmp)") :
            (out && *out ? out : "(empty out)"));

		if(normalstdout) DOS_CloseFile(1);
		if(!normalstdin && !in) DOS_OpenFile("con",OPEN_READWRITE,&dummy);
		bool status = true;
		/* Create if not exist. Open if exist. Both in read/write mode */
		if(!toc&&append) {
			if (DOS_GetFileAttr(out, &fattr) && fattr&DOS_ATTR_READ_ONLY) {
				DOS_SetError(DOSERR_ACCESS_DENIED);
				status = false;
			} else if( (status = DOS_OpenFile(out,OPEN_READWRITE,&dummy)) ) {
				DOS_SeekFile(1,&bigdummy,DOS_SEEK_END);
			} else {
				status = DOS_CreateFile(out,DOS_ATTR_ARCHIVE,&dummy);	//Create if not exists.
			}
		} else if (!toc&&DOS_GetFileAttr(out, &fattr) && fattr&DOS_ATTR_READ_ONLY) {
			DOS_SetError(DOSERR_ACCESS_DENIED);
			status = false;
		} else {
            if(toc && !*pipetmp) {
                fail = true;
                status = false;
            }
            else {
                bool device = DOS_FindDevice(pipetmp) != DOS_DEVICES;
                if(toc && !device && DOS_FindFirst(pipetmp, ~DOS_ATTR_VOLUME) && !DOS_UnlinkFile(pipetmp))
                    fail = true;
                status = device ? false : DOS_OpenFileExtended(toc && !fail ? pipetmp : out, OPEN_READWRITE, DOS_ATTR_ARCHIVE, 0x12, &dummy, &dummy2);
            }
            if(!bf && status) stdout_redirected = true;
			bool pipetmp_is_zdrive = strncasecmp(pipetmp, "Z:\\", 3) == 0;
			if (toc&&(fail||!status)&&(!strchr(pipetmp,'\\')|| pipetmp_is_zdrive)) {
				if (!pipetmp_is_zdrive && ((Drives[0]&&!Drives[0]->readonly)||(Drives[2]&&!Drives[2]->readonly))) {
					int len = (int)strlen(pipetmp);
					if(len > 266) {
						len = 266;
						pipetmp[len] = 0;
					}
                    else if(len == 0) {
                        bool found = false;
                        for(uint32_t i = 0; i < 10000; i++) {
                            uint32_t pipeid = pipeid_counter++ % 10000;
                            snprintf(pipetmp, sizeof(pipetmp), "pipe%u.tmp", (unsigned int)pipeid);

                            if(!DOS_GetFileAttr(pipetmp, &fattr)) {
                                found = true;
                                break;
                            }
                        }

                        if(!found)
                            pipetmp[0] = 0;
                    }
					for(int i = len; i >= 0; i--)
						pipetmp[i + 3] = pipetmp[i];
					pipetmp[0] = Drives[2] ? 'c' : 'a';
					pipetmp[1] = ':';
					pipetmp[2] = '\\';
					fail = false;
				} else if (!tmpdev && pipetmpdev) {
                    if(strlen(pipetmp) == 0) {
                        for(uint32_t i = 0; i < 10000; i++) {
                            uint32_t pipeid = pipeid_counter++ % 10000;
                            snprintf(pipetmp, sizeof(pipetmp), "pipe%u.tmp", (unsigned int)pipeid);

                            if(!DOS_DeviceNameExists(pipetmp)) {
                                break;
                            }
                        }
                    }
                    char* filename_only = strrchr(pipetmp, '\\');
					if(!filename_only) filename_only = pipetmp;
					else filename_only++;
					char tmpname[270];
					strncpy(tmpname, filename_only, sizeof(tmpname));
					tmpname[sizeof(tmpname) - 1] = 0;

					char* p = strchr(tmpname, '.');
					if(p) *p = 0;

					tmpdev = new device_TMP(tmpname);
					if(p) *p = '.';

					if(tmpdev) {
						DOS_AddDevice(tmpdev);
						fail = false;
					}
				} else
					fail=true;
				if (!tmpdev && DOS_FindFirst(pipetmp, ~DOS_ATTR_VOLUME) && !DOS_UnlinkFile(pipetmp))
					fail=true;
				else
					status = DOS_OpenFileExtended(pipetmp, OPEN_READWRITE, DOS_ATTR_ARCHIVE, 0x12, &dummy, &dummy2);
			}

            bool toc_has_output_redirect = false;
            if(toc) {
                bool quote = false;
                for(const char* p = toc; *p; p++) {
                    if(*p == '"')
                        quote = !quote;
                    else if(!quote && *p == '>') {
                        toc_has_output_redirect = true;
                        break;
                    }
                }
            }

            // Do not redirect the left command's output if the pipe command
            // has its own output redirection, e.g. "echo x > a.txt | more > b.txt".
            if(toc && out && !toc_has_output_redirect && !fail && status) {
                DOS_CloseFile(1);
                status = DOS_OpenFile(out, OPEN_READWRITE, &dummy);

                if(!status) {
                    status = DOS_CreateFile(out, DOS_ATTR_ARCHIVE, &dummy);
                }

                if(status && dummy != 1) {
                    uint16_t new_handle = 1;
                    bool dup_status = DOS_DuplicateEntry(dummy, &new_handle);
                    if(dup_status) {
                        DOS_CloseFile(dummy);
                    }
                }
            }
		}
		if(!status && normalstdout) {
			DOS_OpenFile("con", OPEN_READWRITE, &dummy);							// Read only file, open con again
			if (!toc) {
				WriteOut(!*out?"File creation error\n":(dos.errorcode==DOSERR_ACCESS_DENIED?MSG_Get("SHELL_CMD_FILE_ACCESS_DENIED"):"File creation error - %s\n"), out);
				DOS_CloseFile(1);
				DOS_OpenFile("nul", OPEN_READWRITE, &dummy);
			}
		}
		if(!normalstdin && !in) DOS_CloseFile(0);
	}
	/* Run the actual command */

	if (this == first_shell) dos_shell_running_program = true;
	if (toc||(!toc&&((out&&DOS_FindDevice(out)!=DOS_FindDevice("con"))))) outcon=false;
	if (toc||(!toc&&((out&&DOS_FindDevice(out)!=DOS_FindDevice("con"))||(in&&DOS_FindDevice(in)!=DOS_FindDevice("con"))))) usecon=false;

	DoCommand(line);

	if (this == first_shell) dos_shell_running_program = false;

	/* Restore handles */
	if(in) {
        if(normalstdin && saved_stdin != 0xff) {
            if(DOS_ForceDuplicateEntry(saved_stdin, 0)) {
                DOS_CloseFile(saved_stdin);
                saved_stdin = 0xff;
            }
            else {
                DOS_CloseFile(saved_stdin);
                saved_stdin = 0xff;
                DOS_CloseFile(0);
                DOS_OpenFile("con", OPEN_READWRITE, &dummy);
            }
        }
        else {
            DOS_CloseFile(0);
            if(normalstdin) DOS_OpenFile("con", OPEN_READWRITE, &dummy);
        }
        free(in);
	}
	if(out||toc) {
		DOS_CloseFile(1);
		if(!normalstdin) DOS_OpenFile("con",OPEN_READWRITE,&dummy);
        if(normalstdout) {
            if(saved_stdout != 0xff) {
                if(DOS_ForceDuplicateEntry(saved_stdout, 1)) {
                    DOS_CloseFile(saved_stdout);
                    saved_stdout = 0xff;
                }
                else {
                    DOS_CloseFile(saved_stdout);
                    saved_stdout = 0xff;
                    DOS_OpenFile("con", OPEN_READWRITE, &dummy);
                }
            }
            else
                DOS_OpenFile("con", OPEN_READWRITE, &dummy);
        }
		if(!normalstdin) DOS_CloseFile(0);
		if (out) free(out);
	}
	if (toc) {
		if(tmpdev != nullptr) {
			std::string path(pipetmp);
			size_t lastSlash = path.find_last_of("\\/");
			if(lastSlash != std::string::npos)
				path = path.substr(lastSlash + 1);
			size_t dot = path.find_last_of('.');
			if(dot != std::string::npos)
				path = path.substr(0, dot);
			strncpy(pipetmp, path.c_str(), sizeof(pipetmp) - 1);
			pipetmp[sizeof(pipetmp) - 1] = '\0';
		}
		if (!fail&&DOS_OpenFile(pipetmp, OPEN_READ, &dummy))					// Test if file can be opened for reading
		{
            uint16_t saved_pipe_stdin = 0xff;
            bool pipe_stdin_saved = false;
            bool pipe_stdin_ready = false;
			if (normalstdin)
                pipe_stdin_saved = DOS_DuplicateEntry(0, &saved_pipe_stdin);	// Close stdin
            if(!normalstdin || pipe_stdin_saved) {
                if(normalstdin)
                    DOS_CloseFile(0);

                if(dummy == 0) {
                    pipe_stdin_ready = true;
                }
                else if(DOS_ForceDuplicateEntry(dummy, 0)) {
                    pipe_stdin_ready = true;
                    DOS_CloseFile(dummy);
                    dummy = 0xff;
                }
            }
            if(pipe_stdin_ready) {
                ParseLine(toc);
                //LOG_MSG("SHELL:ParseLine ENTER: this=%p line='%s' pipetmp='%s'",
                //    (void*)this, line, pipetmp);
                DOS_CloseFile(0);
            }
            if(pipe_stdin_saved) {
                if(!DOS_ForceDuplicateEntry(saved_pipe_stdin, 0)) {
                    DOS_CloseFile(saved_pipe_stdin);
                    DOS_OpenFile("con", OPEN_READWRITE, &dummy);
                }
                else {
                    DOS_CloseFile(saved_pipe_stdin);
                }
            }
            else if(normalstdin && !pipe_stdin_ready) {
                DOS_OpenFile("con", OPEN_READWRITE, &dummy);
            }
            if(dummy != 0xff)
                DOS_CloseFile(dummy);
		}
		else
			WriteOut("\nFailed to create/open a temporary file for piping. Check the %%TEMP%% variable.\n");
		free(toc);
		if (tmpdev) {
			DOS_DelDevice(tmpdev);
			tmpdev = NULL;
		} else if (DOS_FindFirst(pipetmp, ~DOS_ATTR_VOLUME)) DOS_UnlinkFile(pipetmp);
	}
	outcon=usecon=true;
}

void DOS_Shell::RunInternal(void) {
	char input_line[CMD_MAXLINE] = {0};
	while (bf) {
		if (bf->ReadLine(input_line)) {
			if (echo) {
				if (input_line[0] != '@') {
					ShowPrompt();
					WriteOut_NoParsing(input_line);
					WriteOut_NoParsing("\n");
				}
			}
			ParseLine(input_line);
            if (CheckBatchBreak()) continue;
			if (echo) WriteOut_NoParsing("\n");
		}
	}
}
static char const * const path_string="PATH=Z:\\";
static char const * const comspec_string="COMSPEC=Z:\\COMMAND.COM";
static char const * const prompt_string="PROMPT=$P$G";
static char const * const full_name="Z:\\COMMAND.COM";
static char const * const init_line="/INIT AUTOEXEC.BAT";
void DOS_Shell::Run(void) {
	shellrun=true;
	char input_line[CMD_MAXLINE] = {0};
	std::string line;
	bool optP=cmd->FindStringRemain("/P",line), optC=cmd->FindStringRemainBegin("/C",line), optK=false;
	if (!optC) optK=cmd->FindStringRemainBegin("/K",line);
	if (optP) perm=true;
	if (optC||optK) {
		input_line[CMD_MAXLINE-1u] = 0;
		strncpy(input_line,line.c_str(),CMD_MAXLINE-1u);
		char* sep = strpbrk(input_line,"\r\n"); //GTA installer
		if (sep) *sep = 0;
		DOS_Shell temp;
		temp.echo = echo;
		temp.exec=true;
		temp.ParseLine(input_line);		//for *.exe *.com  |*.bat creates the bf needed by runinternal;
		temp.RunInternal();				// exits when no bf is found.
		temp.exec=false;
		if (!optK||(!perm&&temp.exit)) {
			shellrun=false;
			return;
		}
	} else if (cmd->FindStringRemain("/?",line)) {
		WriteOut(MSG_Get("SHELL_CMD_COMMAND_HELP"));
		shellrun=false;
		return;
	}

	bool optInit=cmd->FindString("/INIT",line,true);
	if (this != first_shell && !optInit)
		WriteOut(optK ? "\n" : "DOSBox-X command shell [Version %s %s]\n"
		         "Copyright DOSBox-X Team. All rights reserved.\n"
		         "SDL Copyright (C) 1997-2012 Sam Lantinga\n"
		         "See licenses/LGPL-2.1.txt in the source distribution.\n\n",VERSION,"Ndless");

	if(optInit) {
		input_line[CMD_MAXLINE - 1u] = 0;
		strncpy(input_line, line.c_str(), CMD_MAXLINE - 1u);
		line.erase();
		ParseLine(input_line);
	}
	if (!exit) {
		RunningProgram = "COMMAND";
	}
	do {
		/* Get command once a line */
		if (bf) {
			if (bf->ReadLine(input_line)) {
				if (echo) {
					if (input_line[0]!='@') {
						ShowPrompt();
						WriteOut_NoParsing(input_line);
						WriteOut_NoParsing("\n");
					}
				}
			} else input_line[0]='\0';
		} else {
			if (optInit && control->opt_exit) break;

			if (echo) ShowPrompt();
			InputCommand(input_line);
			if (echo && !input_eof) WriteOut("\n");

			/* Bugfix: CTTY NUL will return immediately, the shell input will return
			 *         immediately, and if we don't consume CPU cycles to compensate,
			 *         will leave DOSBox-X running in an endless loop, hung. */
			if (input_eof) CALLBACK_Idle();
		}

		/* do it */
		if(strlen(input_line)!=0) {
            if(bf == NULL/*not running a batch file*/) {
                if(shell_keyboard_flush) DOS_FlushSTDIN();
                stdout_redirected = false;
                stdin_redirected = false;
            }
            ParseLine(input_line);
            if(CheckBatchBreak()) continue;
            if (echo && !bf) WriteOut_NoParsing("\n");
            if(bf == NULL/*not running a batch file*/) {
                if(shell_keyboard_flush) DOS_FlushSTDIN();
                stdout_redirected = false;
                stdin_redirected = false;
            }
		}
	} while (perm||!exit);
	shellrun=false;
}

void DOS_Shell::SyntaxError(void) {
	WriteOut(MSG_Get("SHELL_SYNTAXERROR"));
}

bool DOS_Shell::CheckBatchBreak(void) {
    if(!bf || !ctrlbrk) return false;

    ctrlbrk = false;
    DOS_BreakConioFlag = false;
    std::string prompt = formatString("Terminate batch job (%c/%c)?",
        (char)toupper(char_yes), (char)toupper(char_no));

    DOS_Device* con = DOS_GetCONDevice();
    if(!con) {
        LOG_MSG("CheckBatchBreak: CON device not found, terminating batch file");
        return true;
    }
    uint8_t c, lower_c;
    uint16_t n = 1;
    while(!stdout_redirected) {
        WriteOut_NoParsing(prompt.c_str());

        n = 1;
        con->Read(&c, &n);
        if(!n) continue;

        std::string msg = formatString("%c", c);
        WriteOut_NoParsing(msg.c_str());

        lower_c = (uint8_t)tolower(c);
        if(lower_c == char_yes || lower_c == char_no) break;

        WriteOut("\r\n");
    }
    WriteOut("\r\n");

    if(stdout_redirected || lower_c == char_yes) {
        while(bf) delete bf;
        return true;
    }
    return false;
}
static std::string autoexec_data;
void AUTOEXEC_Startup(Section *sec) {
	autoexec_data = static_cast<Section_line *>(sec)->data;
	VFILE_Register("AUTOEXEC.BAT",(uint8_t *)autoexec_data.data(),autoexec_data.size());
}

static Bitu INT23_Handler(void) {
	LOG(LOG_MISC,LOG_DEBUG)("DOS shell received CTRL+C signal");
	SETFLAGBIT(CF,true);
	return CBRET_NONE;
}

static Bitu INT2E_Handler(void) {
	/* Save return address and current process */
	RealPt save_ret=real_readd(SegValue(ss),reg_sp);
	uint16_t save_psp=dos.psp();

	/* Set first shell as process and copy command */
	dos.psp(shell_psp);//DOS_FIRST_SHELL);
	DOS_PSP psp(shell_psp);//DOS_FIRST_SHELL);
	psp.SetCommandTail(RealMakeSeg(ds,reg_si));
	SegSet16(ss,RealSeg(psp.GetStack()));
	reg_sp=2046;

	/* Read and fix up command string */
	CommandTail tail;
	MEM_BlockRead(PhysMake(dos.psp(),CTBUF+1),&tail,CTBUF+1);
	if (tail.count<CTBUF) tail.buffer[tail.count]=0;
	else tail.buffer[CTBUF-1]=0;
	char* crlf=strpbrk(tail.buffer,"\r\n");
	if (crlf) *crlf=0;

	/* Execute command */
	if (strlen(tail.buffer)) {
		DOS_Shell temp;
		temp.ParseLine(tail.buffer);
		temp.RunInternal();
	}

	/* Restore process and "return" to caller */
	dos.psp(save_psp);
	SegSet16(cs,RealSeg(save_ret));
	reg_ip=RealOff(save_ret);
	reg_ax=0;
	return CBRET_NONE;
}

void SHELL_MessagesInit() {
	/* Add messages */
	MSG_Add("SHELL_CMD_TREE_ERROR", "No subdirectories exist\n");
	MSG_Add("SHELL_CMD_VOL_TREE", "Directory PATH listing for Volume %s\n");
	MSG_Add("SHELL_CMD_VOL_DRIVE","\n Volume in drive %c ");
	MSG_Add("SHELL_CMD_VOL_SERIAL"," Volume Serial Number is ");
	MSG_Add("SHELL_CMD_VOL_SERIAL_NOLABEL","has no label\n");
	MSG_Add("SHELL_CMD_VOL_SERIAL_LABEL","is %s\n");
	MSG_Add("SHELL_ILLEGAL_PATH","Path not found\n");
	MSG_Add("SHELL_ILLEGAL_DRIVE","Invalid drive specification\n");
	MSG_Add("SHELL_CMD_HELP","If you want a list of all supported internal commands type \033[33;1mHELP /ALL\033[0m.\nYou can also find external commands on the Z: drive as programs.\nA short list of the most often used commands:\n");
	MSG_Add("SHELL_CMD_HELP_END1","External commands such as \033[33;1mMOUNT\033[0m and \033[33;1mIMGMOUNT\033[0m can be found on the Z: drive.\n");
	MSG_Add("SHELL_CMD_HELP_END2","Type \033[33;1mHELP command\033[0m or \033[33;1mcommand /?\033[0m for help information for the specified command.\n");
	MSG_Add("SHELL_CMD_ECHO_ON","ECHO is on.\n");
	MSG_Add("SHELL_CMD_ECHO_OFF","ECHO is off.\n");
	MSG_Add("SHELL_ILLEGAL_SWITCH","Invalid switch - %s\n");
	MSG_Add("SHELL_INVALID_PARAMETER","Invalid parameter - %s\n");
	MSG_Add("SHELL_MISSING_PARAMETER","Required parameter missing.\n");
	MSG_Add("SHELL_MISSING_FILE","The following file is missing or corrupted: %s\n");
	MSG_Add("SHELL_CMD_CHDIR_ERROR","Invalid directory - %s\n");
	MSG_Add("SHELL_CMD_CHDIR_HINT","Hint: To change to different drive type \033[31m%c:\033[0m\n");
	MSG_Add("SHELL_CMD_CHDIR_HINT_2","directoryname contains unquoted spaces.\nTry \033[31mcd %s\033[0m or properly quote them with quotation marks.\n");
	MSG_Add("SHELL_CMD_CHDIR_HINT_3","You are still on drive Z:, and the specified directory cannot be found.\nFor accessing a mounted drive, change to the drive with a syntax like \033[31mC:\033[0m.\n");
	MSG_Add("SHELL_CMD_DATE_HELP","Displays or changes the internal date.\n");
	MSG_Add("SHELL_CMD_DATE_ERROR","The specified date is not correct.\n");
	MSG_Add("SHELL_CMD_DATE_DAYS","3SunMonTueWedThuFriSat"); // "2SoMoDiMiDoFrSa"
	MSG_Add("SHELL_CMD_DATE_NOW","Current date: ");
	MSG_Add("SHELL_CMD_DATE_SETHLP","Type 'date %s' to change.\n");
	MSG_Add("SHELL_CMD_DATE_HELP_LONG","DATE [[/T] [/H] [/S] | date]\n"\
			"  date:       New date to set\n"\
			"  /S:         Permanently use host time and date as DOS time\n"\
			"  /F:         Switch back to DOSBox-X internal time (opposite of /S)\n"\
			"  /T:         Only display date\n"\
			"  /H:         Synchronize with host\n");
	MSG_Add("SHELL_CMD_TIME_HELP","Displays or changes the internal time.\n");
	MSG_Add("SHELL_CMD_TIME_ERROR","The specified time is not correct.\n");
	MSG_Add("SHELL_CMD_TIME_NOW","Current time: ");
	MSG_Add("SHELL_CMD_TIME_SETHLP","Type 'time %s' to change.\n");
	MSG_Add("SHELL_CMD_TIME_HELP_LONG","TIME [[/T] [/H] | time]\n"\
			"  time:       New time to set\n"\
			"  /T:         Display simple time\n"\
			"  /H:         Synchronize with host\n");
	MSG_Add("SHELL_CMD_MKDIR_EXIST","Directory already exists - %s\n");
	MSG_Add("SHELL_CMD_MKDIR_ERROR","Unable to create directory - %s\n");
	MSG_Add("SHELL_CMD_RMDIR_ERROR","Invalid path, not directory, or directory not empty - %s\n");
	MSG_Add("SHELL_CMD_RMDIR_FULLTREE_CONFIRM", "Delete directory \"%s\" and all its subdirectories? (Y/N)?");
	MSG_Add("SHELL_CMD_RMDIR_SINGLE_CONFIRM", "Delete file \"%s\" (Y/N)?");
	MSG_Add("SHELL_CMD_RENAME_ERROR","Unable to rename - %s\n");
	MSG_Add("SHELL_CMD_ATTRIB_GET_ERROR","Unable to get attributes: %s\n");
	MSG_Add("SHELL_CMD_ATTRIB_SET_ERROR","Unable to set attributes: %s\n");
	MSG_Add("SHELL_CMD_DEL_ERROR","Unable to delete - %s\n");
	MSG_Add("SHELL_CMD_DEL_CONFIRM", "Delete %s (Y/N)?");
	MSG_Add("SHELL_CMD_DEL_SURE","All files in directory will be deleted!\nAre you sure [Y/N]?");
	MSG_Add("SHELL_SYNTAXERROR","Syntax error\n");
	MSG_Add("SHELL_CMD_SET_NOT_SET","Environment variable %s not defined.\n");
	MSG_Add("SHELL_CMD_SET_OUT_OF_SPACE","Not enough environment space left.\n");
	MSG_Add("SHELL_CMD_IF_EXIST_MISSING_FILENAME","IF EXIST: Missing filename.\n");
	MSG_Add("SHELL_CMD_IF_ERRORLEVEL_MISSING_NUMBER","IF ERRORLEVEL: Missing number.\n");
	MSG_Add("SHELL_CMD_IF_ERRORLEVEL_INVALID_NUMBER","IF ERRORLEVEL: Invalid number.\n");
	MSG_Add("SHELL_CMD_GOTO_MISSING_LABEL","No label supplied to GOTO command.\n");
	MSG_Add("SHELL_CMD_GOTO_LABEL_NOT_FOUND","GOTO: Label %s not found.\n");
	MSG_Add("SHELL_CMD_FILE_ACCESS_DENIED","Access denied - %s\n");
	MSG_Add("SHELL_CMD_FILE_NOT_FOUND","File not found - %s\n");
	MSG_Add("SHELL_CMD_FILE_EXISTS","File %s already exists.\n");
	MSG_Add("SHELL_CMD_DIR_INTRO"," Directory of %s\n\n");
	MSG_Add("SHELL_CMD_DIR_BYTES_USED","%5d File(s) %17s Bytes\n");
	MSG_Add("SHELL_CMD_DIR_BYTES_FREE","%5d Dir(s)  %17s Bytes free\n");
	MSG_Add("SHELL_CMD_DIR_FILES_LISTED","Total files listed:\n");
	MSG_Add("SHELL_EXECUTE_DRIVE_NOT_FOUND","Drive %c does not exist!\nYou must \033[31mmount\033[0m it first. Type \033[1;33mintro\033[0m or \033[1;33mintro mount\033[0m for more information.\n");
	MSG_Add("SHELL_EXECUTE_ALIAS_EXPAND_OVERFLOW","Alias expansion too long: %s\n");
	MSG_Add("SHELL_EXECUTE_ILLEGAL_COMMAND","Bad command or filename - \"%s\"\n");
	MSG_Add("SHELL_CMD_PAUSE","Press any key to continue . . .\n");
	MSG_Add("SHELL_CMD_PAUSE_HELP","Waits for one keystroke to continue.\n");
	MSG_Add("SHELL_CMD_PAUSE_HELP_LONG","PAUSE\n");
	MSG_Add("SHELL_CMD_COPY_FAILURE","Copy failure - %s\n");
	MSG_Add("SHELL_CMD_COPY_SUCCESS","   %d File(s) copied.\n");
	MSG_Add("SHELL_CMD_COPY_CONFIRM","Overwrite %s (Yes/No/All)?");
	MSG_Add("SHELL_CMD_COPY_NOSPACE","Insufficient disk space - %s\n");
	MSG_Add("SHELL_CMD_COPY_ERROR","Copy error - %s\n");
	MSG_Add("SHELL_CMD_COPY_NOSELF", "File cannot be copied onto itself\r\n");
	MSG_Add("SHELL_CMD_SUBST_DRIVE_LIST","The currently mounted local drives are:\n");
	MSG_Add("SHELL_CMD_SUBST_NO_REMOVE","Unable to remove, drive not in use.\n");
	MSG_Add("SHELL_CMD_SUBST_IN_USE","Target drive is already in use.\n");
	MSG_Add("SHELL_CMD_SUBST_NOT_LOCAL","It is only possible to use SUBST on local drives.\n");
	MSG_Add("SHELL_CMD_SUBST_INVALID_PATH","The specified drive or path is invalid.\n");
	MSG_Add("SHELL_CMD_SUBST_FAILURE","SUBST: There is an error in your command line.\n");
	MSG_Add("SHELL_ALLFILES_CHAR", "a");
    MSG_Add("SHELL_CMD_CHOICE_TIMEOUT_ERROR", "CHOICE: Incorrect timeout syntax. Expected form: Tc,nn or T:c,nn\n");
    MSG_Add("SHELL_CMD_CHOICE_SWITCH_ERROR", "CHOICE: Switch syntax is invalid. Expected form: /C[:]choices\n");
    MSG_Add("SHELL_CMD_CHOICE_DEFAULT_ERROR", "CHOICE: Your default choice is not one of the valid choices.\n");
    MSG_Add("SHELL_CMD_CHOICE_SYNTAX_ERROR", "Switch on command line is not valid. Expected form:\n    CHOICE [/C[:]choices] [/N] [/S] [/T[:]c,nn] [text]\n");

	MSG_Add("SHELL_CMD_BREAK_HELP","Sets or clears extended CTRL+C checking.\n");
	MSG_Add("SHELL_CMD_BREAK_HELP_LONG","BREAK [ON | OFF]\n\nType BREAK without a parameter to display the current BREAK setting.\n");
	MSG_Add("SHELL_CMD_CHDIR_HELP","Displays or changes the current directory.\n");
	MSG_Add("SHELL_CMD_CHDIR_HELP_LONG","CHDIR [drive:][path]\n"
			"CHDIR [..]\n"
			"CD [drive:][path]\n"
			"CD [..]\n\n"
			"  ..   Specifies that you want to change to the parent directory.\n\n"
			"Type CD drive: to display the current directory in the specified drive.\n"
			"Type CD without parameters to display the current drive and directory.\n");
	MSG_Add("SHELL_CMD_CLS_HELP","Clears screen.\n");
	MSG_Add("SHELL_CMD_CLS_HELP_LONG","CLS\n");
	MSG_Add("SHELL_CMD_DIR_HELP","Displays a list of files and subdirectories in a directory.\n");
	MSG_Add("SHELL_CMD_DIR_HELP_LONG","DIR [drive:][path][filename] [/[W|B]] [/S] [/P] [/A[D|H|S|R|A]] [/O[N|E|G|S|D]]\n\n"
			"  [drive:][path][filename]\n"
			"              Specifies drive, directory, and/or files to list.\n"
			"  /W          Uses wide list format.\n"
			"  /B          Uses bare format (no heading information or summary).\n"
			"  /S          Displays files in specified directory and all subdirectories.\n"
			"  /P          Pauses after each screenful of information.\n"
			"  /A          Displays files with specified attributes.\n"
			"  attributes   D  Directories                R  Read-only files\n"
			"               H  Hidden files               A  Files ready for archiving\n"
			"               S  System files               -  Prefix meaning not\n"
			"  /O          List by files in sorted order.\n"
			"  sortorder    N  By name (alphabetic)       S  By size (smallest first)\n"
			"               E  By extension (alphabetic)  D  By date & time (earliest first)\n"
			"               G  Group directories first    -  Prefix to reverse order\n\n"
			"Switches may be preset in the DIRCMD environment variable.  Override\n"
			"preset switches by prefixing any switch with - (hyphen)--for example, /-W.\n"
	       );
	MSG_Add("SHELL_CMD_ECHO_HELP","Displays messages, or turns command-echoing on or off.\n");
	MSG_Add("SHELL_CMD_ECHO_HELP_LONG","  ECHO [ON | OFF]\n  ECHO [message]\n\nType ECHO without parameters to display the current echo setting.\n");
	MSG_Add("SHELL_CMD_EXIT_HELP","Exits from the command shell.\n");
	MSG_Add("SHELL_CMD_EXIT_HELP_LONG","EXIT\n");
	MSG_Add("SHELL_CMD_HELP_HELP","Shows DOSBox-X command help.\n");
	MSG_Add("SHELL_CMD_HELP_HELP_LONG","HELP [/A or /ALL]\nHELP [command]\n\n"
			"   /A or /ALL   Lists all supported internal commands.\n"
			"   [command]    Shows help for the specified command.\n\n"
			"\033[0mE.g., \033[37;1mHELP COPY\033[0m or \033[37;1mCOPY /?\033[0m shows help information for COPY command.\n\n"
			"Note: External commands like \033[33;1mMOUNT\033[0m and \033[33;1mIMGMOUNT\033[0m are not listed by HELP [/A].\n"
			"      These commands can be found on the Z: drive as programs (e.g. MOUNT.COM).\n"
			"      Type \033[33;1mcommand /?\033[0m or \033[33;1mHELP command\033[0m for help information for that command.\n");
	MSG_Add("SHELL_CMD_LS_HELP","Lists directory contents.\n");
	MSG_Add("SHELL_CMD_LS_HELP_LONG","LS [drive:][path][filename] [/A] [/L] [/P] [/Z]\n\n"
			"  /A     Lists hidden and system files also.\n"
			"  /L     Lists names one per line.\n"
			"  /P     Pauses after each screenful of information.\n"
			"  /Z     Displays short names even if LFN support is available.\n");
	MSG_Add("SHELL_CMD_MKDIR_HELP","Creates a directory.\n");
	MSG_Add("SHELL_CMD_MKDIR_HELP_LONG","MKDIR [drive:][path]\n"
			"MD [drive:][path]\n");
	MSG_Add("SHELL_CMD_RMDIR_HELP","Removes a directory.\n");
	MSG_Add("SHELL_CMD_RMDIR_HELP_LONG","RMDIR [drive:][path]\n"
			"RD [drive:][path]\n");
	MSG_Add("SHELL_CMD_SET_HELP","Displays or changes environment variables.\n");
	MSG_Add("SHELL_CMD_SET_HELP_LONG","SET [variable=[string]]\n\n"
			"   variable     Specifies the environment-variable name.\n"
			"   string       Specifies a series of characters to assign to the variable.\n\n"
			"* If no string is specified, the variable is removed from the environment.\n\n"
			"Type SET without parameters to display the current environment variables.\n");
	MSG_Add("SHELL_CMD_IF_HELP","Performs conditional processing in batch programs.\n");
	MSG_Add("SHELL_CMD_IF_HELP_LONG","IF [NOT] ERRORLEVEL number command\n"
			"IF [NOT] string1==string2 command\n"
			"IF [NOT] EXIST filename command\n\n"
			"  NOT               Specifies that DOS should carry out\n"
			"                    the command only if the condition is false.\n\n"
			"  ERRORLEVEL number Specifies a true condition if the last program run\n"
			"                    returned an exit code equal to or greater than the number\n"
			"                    specified.\n\n"
			"  string1==string2  Specifies a true condition if the specified text strings\n"
			"                    match.\n\n"
			"  EXIST filename    Specifies a true condition if the specified filename\n"
			"                    exists.\n\n"
			"  command           Specifies the command to carry out if the condition is\n"
			"                    met.  Command can be followed by ELSE command which\n"
			"                    will execute the command after the ELSE keyword if the\n"
			"                    specified condition is FALSE\n");
	MSG_Add("SHELL_CMD_GOTO_HELP","Jumps to a labeled line in a batch program.\n");
	MSG_Add("SHELL_CMD_GOTO_HELP_LONG","GOTO label\n\n"
			"   label   Specifies a text string used in the batch program as a label.\n\n"
			"You type a label on a line by itself, beginning with a colon.\n");
	MSG_Add("SHELL_CMD_HISTORY_HELP","Displays or clears the command history list.\n");
	MSG_Add("SHELL_CMD_HISTORY_HELP_LONG","HISTORY [/C]\n\n  /C  Clears the command history list.\n");
	MSG_Add("SHELL_CMD_SHIFT_HELP","Changes the position of replaceable parameters in a batch file.\n");
	MSG_Add("SHELL_CMD_SHIFT_HELP_LONG","SHIFT\n");
	MSG_Add("SHELL_CMD_FOR_HELP","Runs a specified command for each file in a set of files.\n");
	MSG_Add("SHELL_CMD_FOR_HELP_LONG","FOR %%variable IN (set) DO command [command-parameters]\n\n  %%variable  Specifies a replaceable parameter.\n  (set)      Specifies a set of one or more files. Wildcards may be used.\n  command    Specifies the command to carry out for each file.\n  command-parameters\n             Specifies parameters or switches for the specified command.\n\nTo use the command in a batch program, specify %%%%variable instead of %%variable.\n");
	MSG_Add("SHELL_CMD_LFNFOR_HELP","Enables or disables long filenames when processing FOR wildcards.\n");
	MSG_Add("SHELL_CMD_LFNFOR_HELP_LONG","LFNFOR [ON | OFF]\n\nType LFNFOR without a parameter to display the current LFNFOR setting.\n\nThis command is only useful if LFN support is currently enabled.\n");
	MSG_Add("SHELL_CMD_TYPE_HELP","Displays the contents of a text file.\n");
	MSG_Add("SHELL_CMD_TYPE_HELP_LONG","TYPE [drive:][path][filename]\n");
	MSG_Add("SHELL_CMD_REM_HELP","Adds comments in a batch file.\n");
	MSG_Add("SHELL_CMD_REM_HELP_LONG","REM [comment]\n");
	MSG_Add("SHELL_CMD_RENAME_HELP","Renames a file/directory or files.\n");
	MSG_Add("SHELL_CMD_RENAME_HELP_LONG","RENAME [drive:][path][directoryname1 | filename1] [directoryname2 | filename2]\n"
			"REN [drive:][path][directoryname1 | filename1] [directoryname2 | filename2]\n\n"
			"Note that you can not specify a new drive or path for your destination.\n\n"
			"Wildcards (* and ?) are supported for files. For example, the following command\n"
			"renames all text files: \033[37;1mREN *.TXT *.BAK\033[0m\n");
	MSG_Add("SHELL_CMD_DELETE_HELP","Removes one or more files.\n");
	MSG_Add("SHELL_CMD_DELETE_HELP_LONG","DEL [/P] [/F] [/Q] names\n"
			"ERASE [/P] [/F] [/Q] names\n\n"
			"  names         Specifies a list of one or more files or directories.\n"
			"                Wildcards may be used to delete multiple files. If a\n"
			"                directory is specified, all files within the directory\n"
			"                will be deleted.\n"
			"  /P            Prompts for confirmation before deleting one or more files.\n"
			"  /F            Force deleting of read-only files.\n"
			"  /Q            Quiet mode, do not ask if ok to delete on global wildcard.\n");
	MSG_Add("SHELL_CMD_COPY_HELP","Copies one or more files.\n");
	MSG_Add("SHELL_CMD_COPY_HELP_LONG","COPY [/Y | /-Y] source [+source [+ ...]] [destination]\n\n"
			"  source        Specifies the file or files to be copied.\n"
			"  destination   Specifies the directory and/or filename for the new file(s).\n"
			"  /Y            Suppresses prompting to confirm you want to overwrite an\n"
			"                existing destination file.\n"
			"  /-Y           Causes prompting to confirm you want to overwrite an\n"
			"                existing destination file.\n\n"
			"The switch /Y may be preset in the COPYCMD environment variable.\n"
			"This may be overridden with /-Y on the command line.\n\n"
			"To append files, specify a single file for destination, but multiple files\n"
			"for source (using wildcards or file1+file2+file3 format).\n");
	MSG_Add("SHELL_CMD_CALL_HELP","Starts a batch file from within another batch file.\n");
	MSG_Add("SHELL_CMD_CALL_HELP_LONG","CALL [drive:][path]filename [batch-parameters]\n\n"
			"batch-parameters   Specifies any command-line information required by\n"
			"                   the batch program.\n");
	MSG_Add("SHELL_CMD_SUBST_HELP","Assigns an internal directory to a drive.\n");
	MSG_Add("SHELL_CMD_SUBST_HELP_LONG","SUBST [drive1: [drive2:]path]\nSUBST drive1: /D\n\n"
			"  drive1:       Specifies a drive to which you want to assign a path.\n"
			"  [drive2:]path Specifies a mounted local drive and path you want to assign to.\n"
			"  /D            Deletes a mounted or substituted drive.\n\n"
			"Type SUBST with no parameters to display a list of mounted local drives.\n");
	MSG_Add("SHELL_CMD_LOADHIGH_HELP","Loads a program into upper memory (requires XMS and UMB memory).\n");
	MSG_Add("SHELL_CMD_LOADHIGH_HELP_LONG","LH              [drive:][path]filename [parameters]\n"
			"LOADHIGH        [drive:][path]filename [parameters]\n");
	MSG_Add("SHELL_CMD_CHOICE_HELP","Waits for a user keypress to choose one of a set of choices.\n");
	MSG_Add("SHELL_CMD_CHOICE_HELP_LONG","CHOICE [/C[:]choices] [/N] [/S] [/T[:]c,nn] [text]\n\n"
			"  /C[:]choices Specifies allowable keys.  Default is: yn.\n"
			"  /N           Do not display the choices at end of prompt.\n"
			"  /S           Treats choice keys as case-sensitive.\n"
			"  /T[:]c,nn    Default choice to c after <nn> seconds.\n"
			"  text         The text to display as a prompt.\n\n"
			"ERRORLEVEL is set to offset of key user presses in choices.\n");
	MSG_Add("SHELL_CMD_ATTRIB_HELP","Displays or changes file attributes.\n");
	MSG_Add("SHELL_CMD_ATTRIB_HELP_LONG","ATTRIB [+R | -R] [+A | -A] [+S | -S] [+H | -H] [drive:][path][filename] [/S]\n\n"
			"  +   Sets an attribute.\n"
			"  -   Clears an attribute.\n"
			"  R   Read-only file attribute.\n"
			"  A   Archive file attribute.\n"
			"  S   System file attribute.\n"
			"  H   Hidden file attribute.\n"
			"  [drive:][path][filename]\n"
			"      Specifies file(s) or directory for ATTRIB to process.\n"
			"  /S  Processes files in all directories in the specified path.\n");
	MSG_Add("SHELL_CMD_PATH_HELP","Displays or sets a search path for executable files.\n");
	MSG_Add("SHELL_CMD_PATH_HELP_LONG","PATH [[drive:]path[;...][;%PATH%]\n"
			"PATH ;\n\n"
			"Type PATH ; to clear all search path settings.\n"
			"Type PATH without parameters to display the current path.\n");
	MSG_Add("SHELL_CMD_PUSHD_HELP","Stores the current directory for use by the POPD command, then\nchanges to the specified directory.\n");
	MSG_Add("SHELL_CMD_PUSHD_HELP_LONG","PUSHD [path]\n\n"
			"path        Specifies the directory to make the current directory.\n\n"
			"Type PUSHD with no parameters to display currently stored directories.\n");
	MSG_Add("SHELL_CMD_POPD_HELP","Changes to the directory stored by the PUSHD command.\n");
	MSG_Add("SHELL_CMD_POPD_HELP_LONG","POPD\n");
	MSG_Add("SHELL_CMD_VERIFY_HELP","Controls whether to verify files are written correctly to a disk.\n");
	MSG_Add("SHELL_CMD_VERIFY_HELP_LONG","VERIFY [ON | OFF]\n\nType VERIFY without a parameter to display the current VERIFY setting.\n");
	MSG_Add("SHELL_CMD_VER_HELP","Displays or sets DOSBox-X's reported DOS version.\n");
	MSG_Add("SHELL_CMD_VER_HELP_LONG","VER [/R]\n"
			"VER [SET] number or VER SET [major minor]\n\n"
			"  /R                 Display platform information.\n"
			"  /V                 Display DOSBox-X's reported DOS version.\n"
			"  [SET] number       Set the specified number as the reported DOS version.\n"
			"  SET [major minor]  Set the reported DOS version in major and minor format.\n\n"
			"  \033[0mE.g., \033[37;1mVER 6.0\033[0m or \033[37;1mVER 7.1\033[0m sets the DOS version to 6.0 and 7.1, respectively.\n"
			"  On the other hand, \033[37;1mVER SET 7 1\033[0m sets the DOS version to 7.01 instead of 7.1.\n\n"
			"Type VER without parameters to display DOSBox-X and the reported DOS version.\n");
	MSG_Add("SHELL_CMD_VER_VER","DOSBox-X version %s (%s). Reported DOS version %d.%02d.\n");
	MSG_Add("SHELL_CMD_VER_INVALID","The specified DOS version is not correct.\n");
	MSG_Add("SHELL_CMD_VOL_HELP","Displays the disk volume label and serial number, if they exist.\n");
	MSG_Add("SHELL_CMD_VOL_HELP_LONG","VOL [drive]\n");
	MSG_Add("SHELL_CMD_PROMPT_HELP","Changes the command prompt.\n");
	MSG_Add("SHELL_CMD_PROMPT_HELP_LONG","PROMPT [text]\n"
			"  text    Specifies a new command prompt.\n\n"
			"Prompt can be made up of normal characters and the following special codes:\n"
			"  $A   & (Ampersand)\n"
			"  $B   | (pipe)\n"
			"  $C   ( (Left parenthesis)\n"
			"  $D   Current date\n"
			"  $E   Escape code (ASCII code 27)\n"
			"  $F   ) (Right parenthesis)\n"
			"  $G   > (greater-than sign)\n"
			"  $H   Backspace (erases previous character)\n"
			"  $L   < (less-than sign)\n"
			"  $N   Current drive\n"
			"  $P   Current drive and path\n"
			"  $Q   = (equal sign)\n"
			"  $S     (space)\n"
			"  $T   Current time\n"
			"  $V   DOS version number\n"
			"  $_   Carriage return and linefeed\n"
			"  $$   $ (dollar sign)\n");
	MSG_Add("SHELL_CMD_ALIAS_HELP", "Defines or displays aliases.\n");
	MSG_Add("SHELL_CMD_ALIAS_HELP_LONG", "ALIAS [name[=value] ... ]\n\nType ALIAS without parameters to display the list of aliases in the form:\n`ALIAS NAME = VALUE'\n");
	MSG_Add("SHELL_CMD_ASSOC_HELP", "Displays or changes file extension associations.\n");
	MSG_Add("SHELL_CMD_ASSOC_HELP_LONG", "ASSOC [.ext[=command] ... ]\n\nType ASSOC without parameters to display the current file associations.\nFile extensions must start with a dot (.); wildcards (* and ?) are allowed.\n");
	MSG_Add("SHELL_CMD_COUNTRY_HELP", "Displays or changes the current country.\n");
	MSG_Add("SHELL_CMD_COUNTRY_HELP_LONG", "COUNTRY [nnn] \n\n  nnn   Specifies a country code.\n\nCountry-specific information such as date and time formats will be affected.\n");
	MSG_Add("SHELL_CMD_CTTY_HELP","Changes the terminal device used to control the system.\n");
	MSG_Add("SHELL_CMD_CTTY_HELP_LONG","CTTY device\n  device        The terminal device to use, such as CON.\n");
	MSG_Add("SHELL_CMD_MORE_HELP","Displays output one screen at a time.\n");
	MSG_Add("SHELL_CMD_MORE_HELP_LONG","MORE [drive:][path][filename]\nMORE < [drive:][path]filename\ncommand-name | MORE [drive:][path][filename]\n");
	MSG_Add("SHELL_CMD_TRUENAME_HELP","Finds the fully-expanded name for a file.\n");
	MSG_Add("SHELL_CMD_TRUENAME_HELP_LONG","TRUENAME [/H] file\n");
	MSG_Add("SHELL_CMD_COMMAND_HELP","Starts the DOSBox-X command shell.\n\nThe following options are accepted:\n\n  /C    Executes the specified command and returns.\n  /K    Executes the specified command and continues running.\n  /P    Loads a permanent copy of the command shell.\n  /INIT Initializes the command shell.\n");

}

void DOS_ApplyMinMCBAndDummyDCB(void);

void SHELL_Init() {
	LOG(LOG_MISC,LOG_DEBUG)("Initializing DOS shell");
	DOS_ApplyMinMCBAndDummyDCB();
	SHELL_MessagesInit();
	PROGRAMS_MakeFile("COMMAND.COM",SHELL_ProgramStart);

	/* Regular startup */
	if (call_shellstop == 0) call_shellstop = CALLBACK_Allocate();

	/* Setup the startup CS:IP to kill the last running machine when exited */
	RealPt newcsip=CALLBACK_RealPointer(call_shellstop);
	SegSet16(cs,RealSeg(newcsip));
	reg_ip=RealOff(newcsip);

	CALLBACK_Setup(call_shellstop,shellstop_handler,CB_IRET,"shell stop");

	/* NTS: Some DOS programs behave badly if run from a command interpreter
	 *      who's PSP segment is too low in memory and does not appear in
	 *      the MCB chain (SimCity 2000). So allocate shell memory normally
	 *      as any DOS application would do.
	 *
	 *      That includes allocating COMMAND.COM stack NORMALLY (not up in
	 *      the UMB as DOSBox SVN would do) */

	/* Now call up the shell for the first time */
	uint16_t psp_seg;//=DOS_FIRST_SHELL;
	uint16_t env_seg;//=DOS_FIRST_SHELL+19; //DOS_GetMemory(1+(4096/16))+1;
	uint16_t stack_seg;//=DOS_GetMemory(2048/16,"COMMAND.COM stack");
	uint16_t tmp,total_sz;
	bool tiny_memory_mode = false;

	// below a certain memory size, alter memory arrangement and allocation to minimize memory
	if (MEM_ConventionalPages() < 0x8) tiny_memory_mode = true;

	// decide shell env size
	if (dosbox_shell_env_size == 0) {
		if (MEM_ConventionalPages() >= 0x10/*64KB or more*/)
			dosbox_shell_env_size = (0x158u - (0x118u + 19u)) << 4u; /* equivalent to DOSBox SVN */
		else if (MEM_ConventionalPages() >= 0x8/*32KB or more*/)
			dosbox_shell_env_size = 384;
		else if (MEM_ConventionalPages() >= 0x4/*16KB or more*/)
			dosbox_shell_env_size = 256;
		else
			dosbox_shell_env_size = 144;
	}
	else {
		dosbox_shell_env_size = (dosbox_shell_env_size+15u)&(~15u); /* round up to paragraph */
	}

	LOG_MSG("COMMAND.COM env size:             %u bytes",dosbox_shell_env_size);

	// According to some sources, 0x0008 is a special PSP segment value used by DOS before the first
	// program is used. We need the current PSP segment to be nonzero so that DOS_AllocateMemory()
	// can properly allocate memory.
	dos.psp(8);

	// COMMAND.COM main binary (including PSP and stack)
	if (tiny_memory_mode)
		tmp = 0x13 + (1536/16);
	else
		tmp = 0x1A + (2048/16);
	total_sz = tmp;

	// Use normal MCB allocation unless memsize is 4KB
	if (MEM_ConventionalPages() > 1) {
		if (!DOS_AllocateMemory(&psp_seg,&tmp)) E_Exit("COMMAND.COM failed to allocate main body + PSP segment");
	}
	else {
		psp_seg = DOS_GetMemory(tmp,"COMMAND.COM main body and PSP");
	}

	LOG_MSG("COMMAND.COM main body (PSP):      0x%04x sz=0x%04x",psp_seg,tmp);

	// COMMAND.COM environment block
	// Allocate the environment after the shell body/PSP so the MCB chain and
	// ownership layout matches DOS expectations for COMMAND.COM.
	tmp = dosbox_shell_env_size>>4;
	if (!DOS_AllocateMemory(&env_seg,&tmp)) E_Exit("COMMAND.COM failed to allocate environment block segment");
	LOG_MSG("COMMAND.COM environment block:    0x%04x sz=0x%04x",env_seg,tmp);


	// now COMMAND.COM has a main body and PSP segment, reflect it
	dos.psp(psp_seg);
	shell_psp = psp_seg;

	{
		DOS_MCB mcb((uint16_t)(env_seg-1));
		mcb.SetPSPSeg(psp_seg);
		mcb.SetFileName("COMMAND");
	}

	{
		DOS_MCB mcb((uint16_t)(psp_seg-1));
		mcb.SetPSPSeg(psp_seg);
		mcb.SetFileName("COMMAND");
	}

	// set the stack at 0x1A
	if (tiny_memory_mode)
		stack_seg = psp_seg + 0x13;
	else
		stack_seg = psp_seg + 0x1A;
	LOG_MSG("COMMAND.COM stack:                0x%04x",stack_seg);

	// set the stack pointer
	SegSet16(ss,stack_seg);

	if (tiny_memory_mode)
		reg_sp=1534;
	else
		reg_sp=2046;

	LOG(LOG_MISC,LOG_DEBUG)("Shell init SS:SP %04x:%04x",(unsigned int)stack_seg,(unsigned int)reg_sp);

	/* Set up int 24 and psp (Telarium games) */
	real_writeb(psp_seg+16+1,0,0xea);		/* far jmp */
	real_writed(psp_seg+16+1,1,real_readd(0,0x24*4));
	real_writed(0,0x24*4,((uint32_t)psp_seg<<16) | ((16+1)<<4));

	/* Old comment: Set up int 23 to "int 20" in the psp. Fixes what.exe */
	/* 2023/09/28: Point INT 23h at a vector that calls our callback and then calls INT 21h AH=4Ch. Real COMMAND.COM does this too. */
	if (call_int23 == 0) call_int23 = CALLBACK_Allocate();

	RealPt addr_int23=RealMake(psp_seg,8+((16+2)*16));

	CALLBACK_Setup(call_int23,&INT23_Handler,CB_RETF,Real2Phys(addr_int23),"Shell Int 23 CTRL+C");
	RealSetVec(0x23,addr_int23);

	/* Set up int 2e handler */
	if (call_int2e == 0) call_int2e = CALLBACK_Allocate();

	//	RealPt addr_int2e=RealMake(psp_seg+16+1,8);
	// NTS: It's apparently common practice to enumerate MCBs by reading the segment value of INT 2Eh and then
	//      scanning forward from there. The assumption seems to be that COMMAND.COM writes INT 2Eh there using
	//      it's PSP segment and an offset like that of a COM executable even though COMMAND.COM is often an EXE file.
	RealPt addr_int2e=RealMake(psp_seg,8+((16+1)*16));

	CALLBACK_Setup(call_int2e,&INT2E_Handler,CB_IRET_STI,Real2Phys(addr_int2e),"Shell Int 2e");
	RealSetVec(0x2e,addr_int2e);

	/* Setup environment */
	PhysPt env_write=PhysMake(env_seg,0);
	MEM_BlockWrite(env_write,path_string,(Bitu)(strlen(path_string)+1));
	env_write += (PhysPt)(strlen(path_string)+1);
	MEM_BlockWrite(env_write,comspec_string,(Bitu)(strlen(comspec_string)+1));
	env_write += (PhysPt)(strlen(comspec_string)+1);
	MEM_BlockWrite(env_write,prompt_string,(Bitu)(strlen(prompt_string)+1));
	env_write +=(PhysPt)(strlen(prompt_string)+1);
	mem_writeb(env_write++,0);
	mem_writew(env_write,1);
	env_write+=2;
	MEM_BlockWrite(env_write,full_name,(Bitu)(strlen(full_name)+1));
	DOS_PSP psp(psp_seg);
	psp.MakeNew(0);
	dos.psp(psp_seg);

	/* The start of the filetable in the psp must look like this:
	 * 01 01 01 00 02
	 * In order to achieve this: First open 2 files. Close the first and
	 * duplicate the second (so the entries get 01) */
	DOS_OpenExistingSFTEntry(0,1);
	DOS_OpenExistingSFTEntry(1,1);
	DOS_OpenExistingSFTEntry(2,1);
	DOS_OpenExistingSFTEntry(3,0);
	DOS_OpenExistingSFTEntry(4,2);

	psp.SetSize(psp_seg + total_sz);
	psp.SetStack(((unsigned int)stack_seg << 16u) + (unsigned int)reg_sp);

	/* Create appearance of handle inheritance by first shell */
	for (uint16_t i=0;i<5;i++) {
		uint8_t handle=psp.GetFileHandle(i);
		if (Files[handle]) Files[handle]->AddRef();
	}

	psp.SetParent(psp_seg);
	/* Set the environment */
	psp.SetEnvironment(env_seg);
	/* Set the command line for the shell start up */
	CommandTail tail;
	tail.count=(uint8_t)strlen(init_line);
	memset(&tail.buffer, 0, CTBUF);
	strncpy(tail.buffer,init_line,CTBUF);
	MEM_BlockWrite(PhysMake(psp_seg,CTBUF+1),&tail,CTBUF+1);

	/* Setup internal DOS Variables */
	dos.dta(RealMake(psp_seg,CTBUF+1));
	dos.psp(psp_seg);
}

void CALLBACK_DeAllocate(Bitu in);

void SHELL_Shutdown() {
	if (call_int23) CALLBACK_DeAllocate(call_int23);
	if (call_int2e) CALLBACK_DeAllocate(call_int2e);
	if (call_shellstop) CALLBACK_DeAllocate(call_shellstop);
	call_int23 = call_int2e = call_shellstop = 0;
}

void SHELL_Run() {
	dos_shell_running_program = false;
	LOG(LOG_MISC,LOG_DEBUG)("Running DOS shell now");

	if (first_shell != NULL) E_Exit("Attempt to start shell when shell already running");
	SHELL_ProgramStart_First_shell(&first_shell);
	// The VGA ROM starts in 80 columns. Each banner row wraps at column 40.
	INT10_SetVideoMode(0x1);
	first_shell->WriteOut(
		"\033[44;1m\xC9\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD"
		"\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xBB"
		"\xBA \033[32mnBOX-X\033[37m \033[33m%-8.8s\033[37m  DOSBox-X %-10.10s \xBA"
		"\xBA                                      \xBA"
		"\xBA \033[33mMOUNT C .\033[37m   Mount this folder        \xBA"
		"\xBA \033[33mC:\033[37m          Switch to drive C        \xBA"
		"\xBA \033[33mHELP\033[37m        List commands            \xBA"
		"\xBA                                      \xBA"
		"\xBA Doc+Menu    Setup     Doc+K   Keys   \xBA"
		"\xBA Doc+Z       Zoom      Doc+H   OSD    \xBA"
		"\xBA Doc+arrows  Pan while zoomed         \xBA"
		"\xBA                                      \xBA"
		"\xBA Save before \033[33mEXIT\033[37m.  \033[31mCtrl+Esc\033[37m quits.   \xBA"
		"\xC8\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD"
		"\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xCD\xBC\033[0m\n",
		NBOX_REVISION, VERSION);
	try {
		first_shell->Run();
		delete first_shell;
		first_shell = nullptr;//Make clear that it shouldn't be used anymore
		prepared = false;
		dos_shell_running_program = false;
	}
	catch (...) {
		delete first_shell;
		first_shell = nullptr;//Make clear that it shouldn't be used anymore
		prepared = false;
		dos_shell_running_program = false;
		throw;
	}
}
