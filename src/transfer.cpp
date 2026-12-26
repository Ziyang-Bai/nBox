#include "transfer.h"
#include "nbox.h"
#include "drives.h"
#include "bios_disk.h"
#include "support.h"
#include <algorithm>
#include <errno.h>
#include <memory>
#include <strings.h>
#include <sys/stat.h>

bool filename_not_8x3(const char *name);

namespace {

using std::string;

static bool valid_name(const string &name)
{
    if (filename_not_8x3(name.c_str()) || name.back() == '.') return false;
    for (unsigned char c : name)
        if (!c || c == '/' || c >= 128) return false;
    const string base = name.substr(0, name.find('.'));
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" || base == "CLOCK$") return false;
    return !(base.size() == 4 && base[3] >= '1' && base[3] <= '9' &&
             (!base.compare(0, 3, "COM") || !base.compare(0, 3, "LPT")));
}

struct Transfer {
    fatDrive &disk;
    string &error;
    unsigned copied = 0, skipped = 0;
    const uint16_t oldError = dos.errorcode;
    char entryName[CROSS_LEN], shortName[CROSS_LEN];
    uint32_t parents[DOS_PATHLENGTH / 2];

    ~Transfer() { dos.errorcode = oldError; }

    bool fail(const char *reason, const string &path)
    {
        error = reason + path;
        return false;
    }

    bool finish(bool ok)
    {
        if (ok && skipped) {
            char text[96];
            snprintf(text, sizeof(text), "Files copied: %u. Skipped: %u (existing, mounted or nBOX files).", copied, skipped);
            error = text;
        }
        return ok;
    }

    bool copy_file(const string &host, const string &path, uint32_t size, bool importing)
    {
        FILE *doc = fopen(host.c_str(), importing ? "rb" : "wb");
        if (!doc) return fail("Cannot open ", host);
        DOS_File *file = nullptr;
        const bool opened = importing ? disk.FileCreate(&file, path.c_str(), DOS_ATTR_ARCHIVE)
                                      : disk.FileOpen(&file, path.c_str(), OPEN_READ);
        bool ok = opened;
        if (opened) {
            uint8_t buf[4096];
            while (size && ok) {
                const uint16_t count = std::min<uint32_t>(size, sizeof(buf));
                uint16_t n = count;
                if (importing) {
                    ok = fread(buf, 1, count, doc) == count && file->Write(buf, &n) && n == count;
                } else {
                    ok = file->Read(buf, &n) && n == count && fwrite(buf, 1, count, doc) == count;
                }
                if (disk.loadedDisk->diskimg && ferror(disk.loadedDisk->diskimg)) ok = false;
                size -= count;
            }
            // Upstream fatFile::Close flushes the image and always returns false.
            file->Close();
            delete file;
        }
        if (fclose(doc) || (disk.loadedDisk->diskimg && ferror(disk.loadedDisk->diskimg))) ok = false;
        if (!ok) {
            if (!importing) remove(host.c_str());
            else if (opened) disk.FileUnlink(path.c_str());
            return fail("Copy failed. Check free space: ", path);
        }
        ++copied;
        return true;
    }

    bool import_dir(const string &folder, const string &dir)
    {
        std::unique_ptr<dir_information, decltype(&close_directory)> handle(open_directory(folder.c_str()), close_directory);
        if (!handle) return fail("Cannot open ", folder);
        // open_directory uses a single static handle. Descend only after closing it.
        std::vector<string> folders;
        bool subdir;
        for (bool more = read_directory_first(handle.get(), entryName, shortName, subdir); more;
             more = read_directory_next(handle.get(), entryName, shortName, subdir)) {
            if (!strcmp(entryName, ".") || !strcmp(entryName, "..")) continue;
            const string host = folder + entryName;
            if (host.size() + subdir >= CROSS_LEN) return fail("Path too long: ", host);
            string name = upcase(entryName);
            if (!subdir) {
                if (name == "NBOX.TNS" || name == "NBOX-X.TNS" || !name.compare(0, 10, "NBOX.CONF.") ||
                    !name.compare(0, 12, "NBOX-X.CONF.") || MountedImageError(host)) {
                    ++skipped;
                    continue;
                }
                if (name.size() >= 4 && !name.compare(name.size() - 4, 4, ".TNS")) name.resize(name.size() - 4);
            }
            if (!valid_name(name)) return fail("Use a DOS 8.3 name: ", host);
            const string path = dir + name;
            if (path.size() + subdir >= DOS_PATHLENGTH) return fail("Path too long: ", path);
            uint16_t attr;
            const bool exists = disk.GetFileAttr(path.c_str(), &attr);
            if (disk.loadedDisk->diskimg && ferror(disk.loadedDisk->diskimg)) return fail("Cannot read image: ", path);
            if (exists && bool(attr & DOS_ATTR_DIRECTORY) != subdir) return fail("Name conflict: ", path);
            if (subdir) {
                if (!exists && !disk.MakeDir(path.c_str())) return fail("Cannot create folder: ", path);
                folders.emplace_back(host, folder.size());
            } else if (exists) {
                ++skipped;
            } else {
                struct stat info;
                if (stat(host.c_str(), &info) || info.st_size < 0) return fail("Cannot read ", host);
                if (!copy_file(host, path, info.st_size, true)) return false;
            }
        }
        handle.reset();
        for (const auto &subfolder : folders) {
            string name = subfolder;
            upcase(name);
            if (!import_dir(folder + subfolder + '/', dir + name + '\\')) return false;
        }
        return true;
    }

    bool export_dir(const string &folder, const string &dir, uint32_t cluster, unsigned depth = 0)
    {
        // Browse by cluster and index, leaving the guest DTA and FindFirst state alone.
        direntry entry;
        for (unsigned i = 0; i <= UINT16_MAX; ++i) {
            bool more = disk.directoryBrowse(cluster, &entry, i);
            if (disk.loadedDisk->diskimg && ferror(disk.loadedDisk->diskimg)) return fail("Cannot read image: ", dir);
            if (!more) return true;
            if (entry.entryname[0] == 0xe5 || (entry.attrib & DOS_ATTR_VOLUME)) continue;
            const char *raw = reinterpret_cast<const char *>(entry.entryname);
            string name(raw, 8);
            name.erase(name.find_last_not_of(' ') + 1);
            if (raw[8] != ' ') {
                name += '.';
                name.append(raw + 8, 3);
                name.erase(name.find_last_not_of(' ') + 1);
            }
            if (name == "." || name == "..") continue;
            upcase(name);
            if (!valid_name(name)) return fail("Invalid DOS 8.3 name: ", dir + name);
            const bool subdir = entry.attrib & DOS_ATTR_DIRECTORY;
            const string path = dir + name;
            const string host = folder + name + (subdir ? "" : ".tns");
            if (path.size() + subdir >= DOS_PATHLENGTH || host.size() + subdir >= CROSS_LEN)
                return fail("Path too long: ", path);
            struct stat info;
            const bool exists = !stat(host.c_str(), &info);
            if (!exists && errno != ENOENT) return fail("Cannot access ", host);
            if (exists && bool(S_ISDIR(info.st_mode)) != subdir) return fail("Name conflict: ", host);
            const uint32_t first = disk.GetBPB().is_fat32() ? entry.Cluster32() : entry.loFirstClust;
            if ((subdir || entry.entrysize) && (first < 2 || first > disk.GetHighestClusterNumber()))
                return fail("Invalid FAT entry: ", path);
            if (subdir) {
                if (std::find(parents, parents + depth, first) != parents + depth)
                    return fail("Folder loop: ", path);
                parents[depth] = first;
                if (!exists && mkdir(host.c_str(), 0700)) return fail("Cannot create ", host);
                if (!export_dir(host + '/', path + '\\', first, depth + 1)) return false;
            } else if (exists) {
                ++skipped;
            } else if (!copy_file(host, path, entry.entrysize, false)) return false;
        }
        return fail("Too many entries in ", dir);
    }
};

} // namespace

bool ImportFolder(fatDrive &disk, const string &folder, string &error)
{
    if (!strcasecmp(folder.c_str(), "/documents/")) {
        error = "Select a game folder first.";
        return false;
    }
    Transfer transfer{disk, error};
    return transfer.finish(transfer.import_dir(folder, ""));
}

bool ExportFolder(fatDrive &disk, const string &folder, string &error)
{
    Transfer transfer{disk, error};
    const auto &bpb = disk.GetBPB();
    return transfer.finish(transfer.export_dir(folder, "", bpb.is_fat32() ? bpb.v32.BPB_RootClus : 0));
}
