#include "nbox.h"
#include "control.h"
#include "support.h"
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <map>
#include <new>
#include <string>

using std::map;
using std::string;

#define CONFIG_NAME NBOX_NAME ".conf"
const char configPath[] = CONFIG_NAME ".tns";
static const char temp[] = CONFIG_NAME ".tmp.tns";
static const char backup[] = CONFIG_NAME ".bak.tns";

struct Change {
    size_t length = 0;
    string text;
};

static void edit_settings(const string &data, const map<string, string> &values,
                          map<size_t, Change> &changes)
{
    const char *space = " \r\t\f";
    const size_t lf = data.find('\n');
    const char *eol = lf != string::npos && lf && data[lf - 1] == '\r' ? "\r\n" : "\n";
    size_t append = data.size();
    map<string, size_t> offsets;
    string section, line;
    bool custom = false;
    for (size_t pos = 0, next; pos < data.size(); pos = next) {
        size_t end = data.find('\n', pos);
        next = end == string::npos ? data.size() : end + 1;
        if (end == string::npos) end = data.size();
        if (end > pos && data[end - 1] == '\r') --end;
        line.assign(data, pos, end - pos);
        size_t start = line.find_first_not_of(space);
        if (start == string::npos || line[start] == '#' || line[start] == '%') continue;
        if (line[start] == '[') {
            size_t close = line.find(']', start + 1);
            if (close == string::npos) continue;
            string name = line.substr(start + 1, close - start - 1);
            lowcase(name);
            // ParseConfigFile keeps the previous section active for unknown headers.
            custom = !control->GetSection(name);
            if (custom) continue;
            if (name == "autoexec") {
                if (append == data.size()) append = pos;
                section.clear();
            } else {
                append = data.size();
                section = name + '.';
                offsets[section] = end;
            }
            continue;
        }
        if (section.empty()) continue;
        size_t eq = line.find('=', start);
        if (eq == string::npos || eq == start) continue;
        size_t last = line.find_last_not_of(space, eq - 1);
        string key = section + line.substr(start, last + 1 - start);
        lowcase(key);
        // Only the last assignment wins. Override a custom block without editing it.
        if (values.count(key)) offsets[key] = custom ? string::npos : pos + eq + 1;
    }

    string extra, previous;
    for (const auto &item : values) {
        auto found = offsets.find(item.first);
        if (found != offsets.end() && found->second != string::npos) {
            size_t pos = found->second;
            line.assign(data, pos, data.find('\n', pos) - pos);
            size_t first = line.find_first_not_of(" \t\f");
            if (first == string::npos) first = line.size();
            size_t last = line.find_last_not_of(space);
            size_t length = last == string::npos ? 0 : last + 1 - first;
            // DOSBox treats inline notes as part of the value, even for string options.
            size_t note = line.find_first_of("#;%", first);
            while (note != string::npos && note > first && !strchr(space, line[note - 1]))
                note = line.find_first_of("#;%", note + 1);
            if (note != string::npos) length = note - first;
            if (note == string::npos && line.compare(first, length, item.second) == 0) continue;
            Change &change = changes[pos + first];
            change.length = length;
            change.text = item.second;
            if (note != string::npos) change.text += eol;
            continue;
        }
        size_t dot = item.first.find('.');
        string name = item.first.substr(0, dot);
        string setting = item.first.substr(dot + 1) + '=' + item.second;
        auto header = offsets.find(name + '.');
        if (found == offsets.end() && header != offsets.end()) {
            changes[header->second].text += eol + setting;
        } else {
            if (name != previous) {
                extra += '[' + name + ']' + eol;
                previous = name;
            }
            extra += setting + eol;
        }
    }
    if (!extra.empty()) {
        string &text = changes[append].text;
        if (append && data[append - 1] != '\n') text += eol;
        text += extra;
    }
}

static bool write_settings(const string &data, const map<size_t, Change> &changes, string &error)
{
    struct stat info;
    if (stat(temp, &info) == 0 || errno != ENOENT || stat(backup, &info) == 0 || errno != ENOENT) {
        error = "Check " CONFIG_NAME ".tmp.tns and " CONFIG_NAME ".bak.tns before saving.";
        return false;
    }
    FILE *out = fopen(temp, "wb");
    if (!out) {
        error = "Cannot create " CONFIG_NAME ".tmp.tns";
        return false;
    }
    size_t pos = 0;
    bool written = true;
    for (const auto &entry : changes) {
        const Change &change = entry.second;
        size_t count = entry.first - pos;
        if (fwrite(data.data() + pos, 1, count, out) != count ||
            fwrite(change.text.data(), 1, change.text.size(), out) != change.text.size()) {
            written = false;
            break;
        }
        pos = entry.first + change.length;
    }
    if (written) written = fwrite(data.data() + pos, 1, data.size() - pos, out) == data.size() - pos;
    if (fclose(out) || !written) {
        remove(temp);
        error = "Cannot write " CONFIG_NAME ".tmp.tns";
        return false;
    }
    if (rename(temp, configPath) == 0) return true;
    // Some filesystems cannot rename over an existing document.
    if (rename(configPath, backup) == 0) {
        if (rename(temp, configPath) == 0) {
            remove(backup);
            return true;
        }
        if (rename(backup, configPath) != 0) {
            error = "Save failed. Restore " CONFIG_NAME ".bak.tns as " CONFIG_NAME ".tns.";
            return false;
        }
    }
    remove(temp);
    error = "Cannot replace " CONFIG_NAME ".tns";
    return false;
}

static bool valid_setting(const string &key, const string &value)
{
    const size_t dot = key.find('.');
    return dot != string::npos && dot > 0 && dot + 1 < key.size() &&
           key.compare(0, dot, "autoexec") != 0 &&
           key.find_first_of("[]=\r\n") == string::npos &&
           value.find_first_of("\r\n") == string::npos;
}

bool SaveSettings(const map<string, string> &values, string &error)
{
    error.clear();
    if (values.empty()) return true;
    for (const auto &item : values) {
        if (!valid_setting(item.first, item.second)) {
            error = "Invalid configuration setting";
            return false;
        }
    }
    struct stat info;
    if (stat(configPath, &info) || S_ISDIR(info.st_mode)) {
        error = "Cannot access " CONFIG_NAME ".tns";
        return false;
    }
    try {
        string data(info.st_size, '\0');
        FILE *in = fopen(configPath, "rb");
        if (!in) {
            error = "Cannot open " CONFIG_NAME ".tns";
            return false;
        }
        bool read = data.empty() || fread(&data[0], 1, data.size(), in) == data.size();
        if (fclose(in) || !read) {
            error = "Cannot read " CONFIG_NAME ".tns";
            return false;
        }
        map<size_t, Change> changes;
        edit_settings(data, values, changes);
        return changes.empty() || write_settings(data, changes, error);
    } catch (const std::bad_alloc &) {
        error = "Not enough memory to save settings";
        return false;
    }
}
