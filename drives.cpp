#include "nbox.h"
#include "control.h"
#include "drives.h"
#include <algorithm>
#include <memory>
#include <strings.h>
#include <stdint.h>
#include "bios_disk.h"
namespace {

enum Medium { Folder, Floppy, HardDisk, CD, Other };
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
    size_t len = strlen(name);
    if (len >= 4 && !strcasecmp(name + len - 4, ".tns")) len -= 4;
    if (len < 4) return Other;
    const char *ext = name + len - 4;
#ifndef NBOX_X
    if (!strncasecmp(ext, ".iso", 4)) return CD;
#endif
    if (!strncasecmp(ext, ".img", 4) || !strncasecmp(ext, ".ima", 4) ||
        !strncasecmp(ext, ".dsk", 4)) return Floppy;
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
        PanelFooter(type == CD ? "" : "\x1b\x1a or +/- Change access",
                    "Enter Mount               Esc Cancel");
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

static const char *mount(int drive, const std::string &path, Medium type, bool readOnly)
{
    const uint8_t media = drive < 2 ? 0xf0 : 0xf8;
    if (type == Floppy || type == HardDisk) {
        for (int i = 0; i < DOS_DRIVES; i++) {
            fatDrive *fat = dynamic_cast<fatDrive *>(Drives[i]);
            if (fat && same_image(path, fat->loadedDisk)) return "Image already mounted. Unmount it first.";
        }
        for (imageDisk *disk : imageDiskList)
            if (same_image(path, disk)) return "Image already mounted in the BIOS.";
    }
    if (booted) {
        imageDisk *disk = nullptr;
#ifdef NBOX_X
        if (type != Other) {
            disk = imageDisk::Open(path.c_str(), readOnly);
            if (!disk) return "Cannot open floppy image.";
            if (!disk->active || disk->hardDrive) {
                delete disk;
                return "Unsupported floppy image size.";
            }
        }
        SetBIOSDisk(drive, disk);
#else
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
#endif
        return nullptr;
    }
    if (type == Other) {
        if (DriveManager::UnmountDrive(drive)) return unmount_error;
        return nullptr;
    }
#ifndef NBOX_X
    if (drive >= 2 && Drives[drive] && Drives[drive]->isRemote() && type != CD &&
        (DOS_GetDefaultDrive() == drive || DOS_PSP(dos.psp()).GetParent() != dos.psp()))
        return "Exit the program and switch drives before replacing a CD with a fixed disk.";

#endif
    std::unique_ptr<DOS_Drive> disk;
    if (type == Folder) {
        if (path.size() + DOS_PATHLENGTH + 2 >= CROSS_LEN) return "Folder path too long for DOSBox.";
        if (drive < 2) disk.reset(new localDrive(path.c_str(), 512, 1, 2880, 2880, media));
        else disk.reset(new localDrive(path.c_str(), 512, 127, 16383, 4031, media));
        char label[12];
        snprintf(label, sizeof(label), "%c_%s", 'A' + drive, drive < 2 ? "FLOPPY" : "DRIVE");
#ifdef NBOX_X
        disk->readonly = readOnly;
        disk->SetLabel(label, false, true);
#else
        disk->readOnly = readOnly;
        disk->dirCache.SetLabel(label, false, true);
    } else if (type == CD) {
        int error;
        disk.reset(new isoDrive('A' + drive, path.c_str(), media, error));
        if (error == 1) return "CD drive letters must be consecutive.";
        if (error == 4) return "Too many CD drives.";
        if (error) return "Cannot open image. Select an ISO 9660 data CD.";

#endif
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
}

static void browse(int drive)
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
        if (!booted) entries.push_back({"[Mount this folder]", Folder});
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
            PanelFooter("\x1b\x1a Page      \x18\x19 Select", "Enter Open                  Esc Back");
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
            bool readOnly = image ? image->readOnly : disk && disk->readonly;
#else
            bool readOnly = image ? image->readOnly : disk && (disk->readOnly || dynamic_cast<Virtual_Drive *>(disk));

#endif
            if (image || disk) snprintf(line, sizeof(line), "%c: %s %s", 'A' + i, readOnly ? "RO" : "RW", tail(info, 31));
            else snprintf(line, sizeof(line), "%c: --", 'A' + i);
            PanelLine(i - top, line, i == drive);
        }
        PanelFooter("\x1b\x1a Page      \x18\x19 Select      Esc Back",
                    "Enter Mount / Swap      Del Unmount");
        int key = PanelKey();
        if (key == P_BACK) return;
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
            if (disk && DriveManager::InUse(drive)) {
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
