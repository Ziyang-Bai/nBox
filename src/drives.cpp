#include "nbox.h"
#include "control.h"
#include "drives.h"
#include <algorithm>
#include <memory>
#include <strings.h>
#include <stdint.h>
#include "bios_disk.h"
#ifdef NBOX_X
#include "shell.h"
#include "transfer.h"
#include <cerrno>
#include <os.h>

void runMount(const char *);
void runImgmount(const char *);
void runImgmake(const char *);
void MenuUnmountDrive(char);
bool MSCDEX_HasDrive(char);
#endif
namespace {

enum Medium { Folder, Floppy, HardDisk, CD, Other, NewImage };
enum BrowseMode { Mount, Import, Export };
const char *const names[] = {"Folder", "Floppy", "HDD", "ISO", "System"};
#ifdef NBOX_X
const bool &booted = dos_kernel_disabled;
static const char *image_name(const imageDisk *disk) { return disk->diskname.c_str(); }
static const char unmount_error[] = "Cannot unmount this drive.";
#else
const bool &booted = DriveManager::booted;
static const char *image_name(const imageDisk *disk) { return reinterpret_cast<const char *>(disk->diskname); }
static const char unmount_error[] = "Remove the first or last CD drive first.";
#endif
const char root[] = "/documents/";
const int rows = 15;

struct Entry {
    std::string name;
    Medium type;
};

static Medium image_type(const char *name)
{
#ifdef NBOX_X
    const char *ext = ImageExtension(name);
    if (!ext) return Other;
    if (IsCDImageExtension(ext)) return CD;
    if (!strcasecmp(ext, ".vhd") || !strcasecmp(ext, ".hdi") || !strcasecmp(ext, ".qcow2")) return HardDisk;
    if (!strcasecmp(ext, ".d88") || !strcasecmp(ext, ".nfd") || !strcasecmp(ext, ".vfd") ||
        !strcasecmp(ext, ".td0") || !strcasecmp(ext, ".img") || !strcasecmp(ext, ".ima") ||
        !strcasecmp(ext, ".dsk")) return Floppy;
#else
    size_t len = strlen(name);
    if (len >= 4 && !strcasecmp(name + len - 4, ".tns")) len -= 4;
    if (len < 4) return Other;
    const char *ext = name + len - 4;
    if (!strncasecmp(ext, ".iso", 4)) return CD;
    if (!strncasecmp(ext, ".img", 4) || !strncasecmp(ext, ".ima", 4) ||
        !strncasecmp(ext, ".dsk", 4)) return Floppy;
#endif
    return Other;
}

static std::string start_directory()
{
    char path[CROSS_LEN];
    if (!getcwd(path, sizeof(path))) return root;
    std::string dir(path);
    if (dir.empty() || dir.back() != '/') dir += '/';
    return !strncasecmp(dir.c_str(), root, sizeof(root) - 1) ? dir : root;
}

static const char *tail(const char *path, size_t width)
{
    size_t len = strlen(path);
    return len > width ? path + len - width : path;
}

static void move(int key, int &pos, int count)
{
    if (key == P_UP) pos = pos ? pos - 1 : count - 1;
    if (key == P_DOWN) pos = (pos + 1) % count;
    if (key == P_LEFT) pos = std::max(0, pos - rows);
    if (key == P_RIGHT) pos = std::min(count - 1, pos + rows);
}

static bool confirm(int drive, const std::string &path, Medium type, bool &readOnly)
{
    char line[38];
    for (;;) {
        PanelPage();
        snprintf(line, sizeof(line), "%c:  %s", 'A' + drive, names[type]);
        PanelLine(0, line);
        PanelDivider(1);
        for (size_t i = 0; i < path.size(); i += 37) {
            snprintf(line, sizeof(line), "%.37s", path.c_str() + i);
            PanelLine(1 + i / 37, line);
        }
        const int access = 2 + (path.size() + 36) / 37;
        PanelDivider(access - 1);
        PanelLine(access, "Access");
        if (type == CD) {
            PanelKeycap(access, 15, "[Read only]", false);
        } else {
            PanelKeycap(access, 12, readOnly ? "\x11  Read only   \x10" : "\x11 Read / write \x10", true);
        }
        if (!readOnly) PanelLine(access + 1, "DOS can modify the original files.");
        PanelFooter("Enter Mount");
        int key = PanelKey();
        if (key == P_BACK) return false;
        if (key == P_OK) return true;
        if (type != CD && (key == P_TAB || key == P_LEFT || key == P_RIGHT ||
                           key == P_PLUS || key == P_MINUS)) readOnly = !readOnly;
    }
}

static bool same_image(const std::string &path, const imageDisk *disk)
{
    if (!disk) return false;
    const char *name = image_name(disk);
    if (*name == '/') return !strcasecmp(name, path.c_str());
    while (name[0] == '.' && name[1] == '/') name += 2;
    return !strcasecmp((start_directory() + name).c_str(), path.c_str());
}

} // namespace

const char *MountedImageError(const std::string &path)
{
    for (int i = 0; i < DOS_DRIVES; i++) {
        fatDrive *fat = dynamic_cast<fatDrive *>(Drives[i]);
        if (fat && same_image(path, fat->loadedDisk)) return "Image already mounted. Unmount it first.";
    }
    for (imageDisk *disk : imageDiskList)
        if (same_image(path, disk)) return "Image already mounted in the BIOS.";
    return nullptr;
}

namespace {

static bool drive_busy(int drive)
{
#ifdef NBOX_X
    for (Bitu i = 0; i < DOS_FILES; ++i)
        if (Files[i] && Files[i]->GetDrive() == drive) return true;
    for (auto *batch = first_shell ? first_shell->bf : nullptr; batch; batch = batch->prev)
        if (batch->filename.size() >= 2 && toupper(batch->filename[0]) == 'A' + drive) return true;
    return false;
#else
    return DriveManager::InUse(drive);
#endif
}

static const char *mount(int drive, const std::string &path, Medium type, bool readOnly)
{
    if (type == Floppy || type == HardDisk) {
        if (const char *error = MountedImageError(path)) return error;
    }
#ifdef NBOX_X
    if (path.find('"') != std::string::npos) return "Invalid path.";
    const char letter = 'A' + drive;
    std::string args(1, booted ? '0' + drive : letter);
    if (type == Other) {
        if (booted) runImgmount((args + " -u").c_str());
        else MenuUnmountDrive(letter);
        return (booted ? imageDiskList[drive] != nullptr : Drives[drive] != nullptr) ? unmount_error : nullptr;
    }
    DOS_Drive *old = booted ? nullptr : Drives[drive];
    imageDisk *raw = booted ? imageDiskList[drive] : nullptr;
    const auto *cd = dynamic_cast<isoDrive *>(old);
    if (old && type == CD && !cd)
        return "IMGMOUNT can only replace a CD with a CD. Eject this drive first.";
    if (cd) {
        if (MSCDEX_HasDrive(letter - 1) && MSCDEX_HasDrive(letter + 1))
            return "Remove the first or last CD drive first.";
        if (type != CD && (DOS_GetDefaultDrive() == drive || DOS_PSP(dos.psp()).GetParent() != dos.psp()))
            return "Exit the program and switch drives before replacing a CD with a fixed disk.";
    }
    args += " \"" + path + "\"";
    if (drive < 2) args += " -t floppy";
    if (type == CD) args += " -t iso";
    if (readOnly) args += " -ro";
    if (old || raw) args += " -replace";
    if (type == Folder) runMount(args.c_str());
    else runImgmount(args.c_str());
    if (booted ? !imageDiskList[drive] || imageDiskList[drive] == raw : !Drives[drive] || Drives[drive] == old)
        return "Cannot mount drive.";
    return nullptr;
#else
    const uint8_t media = drive < 2 ? 0xf0 : 0xf8;
    if (booted) {
        imageDisk *disk = nullptr;
        if (type != Other) {
            FILE *file = fopen_wrap(path.c_str(), readOnly ? "rb" : "rb+");
            if (!file) return "Cannot open floppy image.";
            std::unique_ptr<FILE, decltype(&fclose)> handle(file, fclose);
            if (fseek(file, 0, SEEK_END)) return "Cannot read floppy image.";
            disk = new imageDisk(file, (Bit8u *)path.c_str(), ftell(file) / 1024, false);
            handle.release();
            disk->readOnly = readOnly;
            disk->changed = true;
            if (!disk->active) {
                delete disk;
                return "Unsupported floppy image size.";
            }
        }
        imageDisk *old = imageDiskList[drive];
        imageDiskList[drive] = disk;
        if (old && old != imageDiskList[1 - drive] && !DriveManager::ImageInUse(old)) delete old;
        updateDPT();
        return nullptr;
    }
    if (type == Other) {
        if (DriveManager::UnmountDrive(drive)) return unmount_error;
        return nullptr;
    }
    if (drive >= 2 && Drives[drive] && Drives[drive]->isRemote() && type != CD &&
        (DOS_GetDefaultDrive() == drive || DOS_PSP(dos.psp()).GetParent() != dos.psp()))
        return "Exit the program and switch drives before replacing a CD with a fixed disk.";

    std::unique_ptr<DOS_Drive> disk;
    if (type == Folder) {
        if (path.size() + DOS_PATHLENGTH + 2 >= CROSS_LEN) return "Folder path too long for DOSBox.";
        if (drive < 2) disk.reset(new localDrive(path.c_str(), 512, 1, 2880, 2880, media));
        else disk.reset(new localDrive(path.c_str(), 512, 127, 16383, 4031, media));
        char label[12];
        snprintf(label, sizeof(label), "%c_%s", 'A' + drive, drive < 2 ? "FLOPPY" : "DRIVE");
        disk->readOnly = readOnly;
        disk->dirCache.SetLabel(label, false, true);
    } else if (type == CD) {
        int error;
        disk.reset(new isoDrive('A' + drive, path.c_str(), media, error));
        if (error == 1) return "CD drive letters must be consecutive.";
        if (error == 4) return "Too many CD drives.";
        if (error) return "Cannot open image. Select an ISO 9660 data CD.";
    } else {
        fatDrive *fat = new fatDrive(path.c_str(), 0, 0, 0, 0, readOnly);
        disk.reset(fat);
        if (!fat->created_successfully) {
            if (!fat->loadedDisk) return "Cannot open image. Try read-only access.";
            return "Invalid disk image. Use a FAT12 or FAT16 image with 512-byte sectors.";
        }
    }
    if (DriveManager::MountDrive(drive, disk.get(), media)) return unmount_error;
    disk.release();
    return nullptr;
#endif
}

#ifdef NBOX_X
static void create_image(int drive, const std::string &dir)
{
    char name[32];
    struct stat info;
    std::string path;
    for (unsigned id = 1; ; ++id) {
        snprintf(name, sizeof(name), "DISK%u.IMG.tns", id);
        path = dir + name;
        if (path.size() >= CROSS_LEN) {
            PanelMessage("Path too long.");
            return;
        }
        if (stat(path.c_str(), &info) == 0) continue;
        if (errno == ENOENT) break;
        PanelMessage("Cannot check the image name.");
        return;
    }
    unsigned mib = 8;
    for (;;) {
        PanelPage();
        PanelDivider(1, "New FAT16 hard disk");
        PanelLine(3, tail(dir.c_str(), 36));
        PanelLine(4, path.c_str() + dir.size());
        PanelLine(6, "Size");
        char size[20];
        snprintf(size, sizeof(size), "\x11 %2u MiB \x10", mib);
        PanelKeycap(6, 15, size, true);
        snprintf(name, sizeof(name), "Mount as %c: (read / write)", 'A' + drive);
        PanelLine(8, name);
        PanelFooter("Enter Create");
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key == P_OK) break;
        if (key == P_RIGHT || key == P_PLUS) mib = mib == 64 ? 4 : mib * 2;
        if (key == P_LEFT || key == P_MINUS) mib = mib == 4 ? 64 : mib / 2;
    }
    PanelDialog("Creating FAT16 image", "Please wait");
    std::string args = "\"" + path + "\" -t hd -chs " + std::to_string(mib * 4) + ",16,32 -fat 16";
    runImgmake(args.c_str());
    if (stat(path.c_str(), &info) || info.st_size != mib * 1024 * 1024)
        PanelMessage("Cannot create image. Check free space.");
    else if (const char *reason = mount(drive, path, HardDisk, false)) PanelMessage(reason);
}
#endif

static void browse(int drive, BrowseMode mode = Mount)
{
    static std::string dir = start_directory();
    char line[38];
    for (;;) {
        std::unique_ptr<dir_information, decltype(&close_directory)> handle(open_directory(dir.c_str()), close_directory);
        if (!handle) {
            dir = root;
            PanelMessage("Cannot open folder.");
            return;
        }
        std::vector<Entry> entries;
        if (!booted) {
            const char *label = mode == Import ? "[Import this folder]" :
                                mode == Export ? "[Export here]" : "[Mount this folder]";
            entries.push_back({label, Folder});
#ifdef NBOX_X
            if (mode == Mount && drive >= 2) entries.push_back({"[New FAT16 image]", NewImage});
#endif
        }
        if (dir.size() > sizeof(root) - 1) entries.push_back({"..", Folder});
        size_t first = entries.size();
        char name[CROSS_LEN];
        bool folder;
#ifdef NBOX_X
        char sname[CROSS_LEN];
        for (bool more = read_directory_first(handle.get(), name, sname, folder); more;
             more = read_directory_next(handle.get(), name, sname, folder)) {
#else
        for (bool more = read_directory_first(handle.get(), name, folder); more;
             more = read_directory_next(handle.get(), name, folder)) {

#endif
            if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
            if (mode != Mount && !folder) continue;
            Medium type = folder ? Folder : image_type(name);
            if (type != Other && (!booted || type != CD)) entries.push_back({name, type});
        }
        handle.reset();
        if (entries.empty()) {
            PanelMessage("No folders or floppy images found.");
            return;
        }
        std::sort(entries.begin() + first, entries.end(), [](const Entry &a, const Entry &b) {
            if ((a.type == Folder) != (b.type == Folder)) return a.type == Folder;
            return strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
        });
        int pos = 0;
        for (;;) {
            PanelPage();
            snprintf(line, sizeof(line), "%c: %s", 'A' + drive, tail(dir.c_str(), 34));
            PanelLine(0, line);
            PanelDivider(1);
            int top = pos / rows * rows;
            for (int i = top; i < top + rows && i < (int)entries.size(); ++i) {
                const Entry &e = entries[i];
                const char *prefix = e.type == Folder ? "/" : " ";
                snprintf(line, sizeof(line), "%s%.35s", i < (int)first ? "" : prefix, e.name.c_str());
                PanelLine(2 + i - top, line, i == pos);
            }
            PanelFooter("\x1b\x1a Page");
            int key = PanelKey();
            if (key == P_BACK) return;
            if (key != P_OK) {
                move(key, pos, entries.size());
                continue;
            }
            const Entry &e = entries[pos];
            if (e.name == "..") {
                dir.erase(dir.rfind('/', dir.size() - 2) + 1);
                break;
            }
#ifdef NBOX_X
            if (e.type == NewImage) {
                create_image(drive, dir);
                return;
            }
            if (mode != Mount && pos == 0) {
                const bool importing = mode == Import;
                snprintf(line, sizeof(line), importing ? "Copy folder into %c:\\?" : "Copy %c:\\ to this folder?", 'A' + drive);
                PanelDialog(line, "Enter: Copy    Esc: Back");
                if (PanelKey() != P_OK) continue;
                PanelDialog(importing ? "Importing files" : "Exporting files", "Please wait");
                auto &fat = static_cast<fatDrive &>(*Drives[drive]);
                std::string result;
                bool ok = importing ? ImportFolder(fat, dir, result) : ExportFolder(fat, dir, result);
                PanelMessage(ok && result.empty() ? "Copy complete." : result.c_str());
                return;
            }
#endif
            std::string path = pos < (int)first ? dir : dir + e.name;
            if (path.size() + 1 >= CROSS_LEN) {
                PanelMessage("Path too long.");
                continue;
            }
            Medium type = e.type;
            if (type == Folder && pos >= (int)first) {
                dir = path + '/';
                break;
            }
            if (type == Floppy) {
                struct stat info;
                if (stat(path.c_str(), &info)) {
                    PanelMessage("Cannot access image.");
                    continue;
                }
                if (info.st_size / 1024 > 2880) type = HardDisk;
            }
            if (drive < 2 && (type == HardDisk || type == CD)) {
                PanelMessage("Use C: or higher for this image.");
                continue;
            }
            if (drive >= 2 && type == Floppy) {
                PanelMessage("Use A: or B: for a floppy.");
                continue;
            }
            bool readOnly = true;
            if (!confirm(drive, path, type, readOnly)) continue;
            const char *error = mount(drive, path, type, readOnly);
            if (!error) return;
            PanelMessage(error);
        }
    }
}

#ifdef NBOX_X
static void drive_options(int drive)
{
    DOS_Drive *disk = Drives[drive];
    auto *fat = dynamic_cast<fatDrive *>(disk);
    auto *local = dynamic_cast<localDrive *>(disk);
    if (!fat && drive != 2) {
        PanelMessage("Mount a FAT image to copy files.");
        return;
    }
    auto *config = static_cast<Section_prop *>(control->GetSection("drives"));
    int pos = 0;
    for (;;) {
        PanelPage();
        char title[24];
        snprintf(title, sizeof(title), "Drive %c:", 'A' + drive);
        PanelDivider(1, title);
        int count = 0;
        auto item = [&](const char *label) {
            PanelLine(3 + count, label, pos == count);
            return count++;
        };
        int importFiles = fat && !disk->readonly ? item("Import folder into image") : -1;
        int exportFiles = fat ? item("Export image files") : -1;
        int save = drive == 2 && (fat || local) ? item("Save C: for startup") : -1;
        if (drive == 2) {
            const char *path = config->Get_string("c");
            if (*path) item("Clear startup drive");
            PanelDivider(9, "Startup C:");
            PanelLine(11, *path ? tail(path, 36) : "Not set");
            if (*path) PanelLine(12, config->Get_bool("readonly") ? "Read only" : "Read / write");
        }
        if (!count) {
            PanelMessage("Mount a folder or image as C: first.");
            return;
        }
        PanelFooter();
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key != P_OK) {
            move(key, pos, count);
            continue;
        }
        if (pos == importFiles || pos == exportFiles) {
            if (drive_busy(drive) || DOS_PSP(dos.psp()).GetParent() != dos.psp()) {
                PanelMessage("Exit the running program and close files first.");
                return;
            }
            browse(drive, pos == importFiles ? Import : Export);
            return;
        }
        const bool remember = pos == save;
        PanelDialog(remember ? "Mount C: on startup?" : "Clear startup drive?", "Enter: Yes    Esc: No");
        if (PanelKey() != P_OK) continue;
        std::string path;
        if (remember) path = fat ? image_name(fat->loadedDisk) : local->getBasedir();
        const char *access = remember && !disk->readonly ? "false" : "true";
        std::string error;
        if (!SaveSettings({{"drives.c", path}, {"drives.readonly", access}}, error)) {
            PanelMessage(error.c_str());
            return;
        }
        config->HandleInputline("c=" + path);
        config->HandleInputline(std::string("readonly=") + access);
        return;
    }
}
#endif

static void manage()
{
    static int drive;
    int count = booted ? 2 : DOS_DRIVES;
    if (drive >= count) drive = 0;
    char line[38];
    for (;;) {
        PanelPage();
        int top = drive / rows * rows;
        for (int i = top; i < std::min(top + rows, count); ++i) {
            DOS_Drive *disk = booted ? nullptr : Drives[i];
            fatDrive *fat = dynamic_cast<fatDrive *>(disk);
            imageDisk *image = fat ? fat->loadedDisk : i < 2 ? imageDiskList[i] : nullptr;
            const char *info = image ? image_name(image) : disk ? disk->GetInfo() : "";
#ifdef NBOX_X
            bool readOnly = image ? image->writeProtected : disk && (disk->readonly || dynamic_cast<isoDrive *>(disk));
#else
            bool readOnly = image ? image->readOnly : disk && (disk->readOnly || dynamic_cast<Virtual_Drive *>(disk));

#endif
            if (image || disk) snprintf(line, sizeof(line), "%c: %s %s", 'A' + i, readOnly ? "RO" : "RW", tail(info, 31));
            else snprintf(line, sizeof(line), "%c: --", 'A' + i);
            PanelLine(i - top, line, i == drive);
        }
#ifdef NBOX_X
        if (!booted)
            PanelFooter("Tab Options    Del Eject");
        else
#endif
            PanelFooter("Del Eject");
        int key = PanelKey();
        if (key == P_BACK) return;
#ifdef NBOX_X
        if (!booted && key == P_TAB) {
            drive_options(drive);
            continue;
        }
#endif
        if (key != P_OK && key != P_DEL) {
            move(key, drive, count);
            continue;
        }
        DOS_Drive *disk = Drives[drive];
        if (!booted) {
            if (dynamic_cast<Virtual_Drive *>(disk)) {
                PanelMessage("DOSBox system drive cannot be changed.");
                continue;
            }
            if (drive < 2 && imageDiskList[drive] && !dynamic_cast<fatDrive *>(disk)) {
                PanelMessage("BIOS drive in use. Remove the raw image with IMGMOUNT -u 0 or 1.");
                continue;
            }
            if (disk && drive_busy(drive)) {
                PanelMessage("Drive busy. Close open files and batch programs first.");
                continue;
            }
            if (disk && drive >= 2 && !disk->isRemovable() && DOS_PSP(dos.psp()).GetParent() != dos.psp()) {
                PanelMessage("Exit the running program before changing a fixed drive.");
                continue;
            }
            if (disk && DOS_GetDefaultDrive() == drive && (key == P_DEL || (drive >= 2 && !disk->isRemovable()))) {
                PanelMessage("Current drive. Switch to another drive in DOS first.");
                continue;
            }
        }
        if (key == P_OK) browse(drive);
        else if (booted ? imageDiskList[drive] != nullptr : disk != nullptr) {
            snprintf(line, sizeof(line), "Unmount %c:?", 'A' + drive);
            PanelDialog(line, "Enter:Unmount  Esc:Back");
            if (PanelKey() == P_OK) {
                const char *error = mount(drive, "", Other, true);
                if (error) PanelMessage(error);
            }
        }
    }
}

} // namespace

#ifdef NBOX_X
void SelectMachine()
{
    const std::string base = start_directory() + "VMs/";
    std::unique_ptr<dir_information, decltype(&close_directory)> dir(open_directory(base.c_str()), close_directory);
    if (!dir) return;
    std::vector<std::string> machines = {"[Default]"};
    char name[CROSS_LEN], shortName[CROSS_LEN];
    bool folder;
    for (bool more = read_directory_first(dir.get(), name, shortName, folder); more;
         more = read_directory_next(dir.get(), name, shortName, folder)) {
        if (folder && strcmp(name, ".") && strcmp(name, "..")) machines.emplace_back(name);
    }
    if (machines.size() == 1) return;
    dir.reset();
    std::sort(machines.begin() + 1, machines.end());
    WaitForKeyRelease();
    int pos = 0;
    for (;;) {
        PanelPage();
        PanelDivider(0, "Boot Manager");
        const int first = pos / rows * rows;
        for (int i = first; i < first + rows && i < (int)machines.size(); ++i)
            PanelLine(2 + i - first, tail(machines[i].c_str(), 36), i == pos);
        PanelFooter("Esc Default");
        const int key = PanelKey();
        if (key == P_BACK || (key == P_OK && !pos)) break;
        if (key == P_OK) {
            if (!NU_Set_Current_Dir((base + machines[pos]).c_str())) break;
            PanelMessage("Cannot open machine folder.");
        } else move(key, pos, machines.size());
    }
    WaitForKeyRelease();
}

const char *RestoreDriveC()
{
    auto *config = static_cast<Section_prop *>(control->GetSection("drives"));
    std::string path = config->Get_string("c");
    if (path.empty() || control->SecureMode()) return nullptr;
    struct stat info;
    if (path.size() >= CROSS_LEN || stat(path.c_str(), &info))
        return "Saved C: not found.";
    bool folder = S_ISDIR(info.st_mode);
    if (folder && path.back() != '/') path += '/';
    if (!folder && image_type(path.c_str()) == Floppy && info.st_size <= 2880 * 1024)
        return "C: needs a hard disk image.";
    return mount(2, path, folder ? Folder : HardDisk, config->Get_bool("readonly"));
}
#endif

void DrivesMenu()
{
    if (control->SecureMode()) {
        PanelMessage("Drive changes disabled in secure mode.");
        return;
    }
    try {
        manage();
    } catch (const std::bad_alloc &) {
        PanelMessage("Not enough memory to open drive.");
    }
}
