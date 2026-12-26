#include "nbox.h"
#include "control.h"
#include "cpu.h"
#include "render.h"
#include "timer.h"
#ifdef NBOX_X
#include "dos_inc.h"
#include "support.h"
#include <vector>
#endif
#include <os.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using std::string;

static int action()
{
    if (isKeyPressed(KEY_NSPIRE_ESC)) return P_BACK;
    if (isKeyPressed(KEY_NSPIRE_ENTER) || isKeyPressed(KEY_NSPIRE_RET)) return P_OK;
    if (isKeyPressed(KEY_NSPIRE_TAB)) return P_TAB;
    if (isKeyPressed(KEY_NSPIRE_DEL)) return P_DEL;
    if (isKeyPressed(KEY_NSPIRE_PLUS)) return P_PLUS;
    if (isKeyPressed(KEY_NSPIRE_MINUS)) return P_MINUS;
    if (isKeyPressed(KEY_NSPIRE_DOC) && isKeyPressed(KEY_NSPIRE_0)) return P_SAVE;
    touchpad_report_t pad;
    if (!touchpad_scan(&pad) && pad.pressed) {
        switch (pad.arrow) {
        case TPAD_ARROW_UP: return P_UP;
        case TPAD_ARROW_DOWN: return P_DOWN;
        case TPAD_ARROW_LEFT: return P_LEFT;
        case TPAD_ARROW_RIGHT: return P_RIGHT;
        case TPAD_ARROW_CLICK: return P_OK;
        }
    }
    return 0;
}

int PanelKey(bool typing)
{
    static int previous;
    static uint32_t last, delay;
    for (;;) {
        int key = action();
#ifdef NBOX_X
        if (typing && (!key || key == P_PLUS || key == P_MINUS))
            key = SetupCharacter();
#else
        (void)typing;
#endif
        const uint32_t now = GetTicks();
        if (!key) previous = 0;
        else if (key != previous || (key <= P_MINUS && now - last >= delay)) {
            delay = key == previous ? 95 : 350;
            previous = key;
            last = now;
            return key;
        }
        NBOX_Delay(8);
    }
}

void PanelMessage(const char *text)
{
    PanelPage();
    for (int row = 1; row < 18 && *text; ++row) {
        char line[38];
        size_t n = strcspn(text, "\n");
        if (n > 37) {
            n = 37;
            while (n && text[n] != ' ') --n;
            if (!n) n = 37;
        }
        memcpy(line, text, n);
        line[n] = 0;
        PanelLine(row, line);
        text += n;
        if (*text == ' ' || *text == '\n') ++text;
    }
    PanelFooter();
    int key;
    do key = PanelKey(); while (key != P_BACK && key != P_OK);
}

static string number(int n)
{
    char text[16];
    snprintf(text, sizeof text, "%d", n);
    return text;
}

static int adjust(int value, int delta, int low, int high)
{
    if (delta > 0 && value > high - delta) return high;
    return value + delta < low ? low : value + delta;
}

void AdjustSensitivity(int step)
{
    sensitivity = adjust(sensitivity, step * 25, minSensitivity, maxSensitivity);
}

template<int count>
static string nextValue(const string &value, const char *const (&options)[count], int step)
{
    for (int i = 0; i < count; ++i)
        if (value == options[i]) return options[(i + count + step) % count];
    return options[0];
}

using Settings = std::map<string, string>;
static Settings defaults, saved;
static std::map<string, Property *> properties;

#ifdef NBOX_X
size_t GetGameState_Run();
void NextSaveSlot_Run();
void PreviousSaveSlot_Run();
void SaveGameState_Run();
void LoadGameState_Run();
void NBOX_JitStats(char *text, size_t size);
void NBOX_CpuStats(unsigned &cpuMs, unsigned &idleMs);
unsigned NBOX_VideoMs();
#endif

struct Option {
    const char *key;
    const char *label;
    constexpr Option(const char *key = nullptr, const char *label = nullptr) : key(key), label(label) {}
};

struct Group {
    const char *name;
    Option options[9];
};

static const Group groups[] = {
#ifdef NBOX_X
    {"CPU", {"cpu.cputype", "cpu.fpu", {"cpu.use dynamic core with paging on", "Paged JIT"},
             "cpu.segment limits", "cpu.lds wraparound", "cpu.double fault",
             {"cpu.reset on triple fault", "Triple reset"}, {"cpu.enable cmpxchg8b", "CMPXCHG8B"}}},
    {"Audio", {"midi.mpu401", "sblaster.oplmode", "speaker.pcspeaker", "speaker.tandy", "speaker.disney"}},
    {"Input & Ports", {"joystick.joysticktype", "serial.serial1", "serial.serial2", "serial.serial3", "serial.serial4"}},
    {"DOS", {"dos.lfn", {"dos.fat32setversion", "FAT32 DOS ver"}, "dos.shellhigh",
             {"dos.int33", "DOS mouse"}, {"dos.ver", "DOS version"}, {"config.country", "Country,CP"}}},
    {"System", {"dosbox.fastbioslogo", {"dosbox.compresssaveparts", "Compress saves"}, "dosbox.enable port 92",
                {"dosbox.allow port 92 reset", "Port 92 reset"}, "video.pci vga", {"video.enable 8-bit dac", "8-bit DAC"}}},
#else
    {"CPU & Video", {"cpu.cputype", "cpu.cycleup", "cpu.cycledown", "render.aspect", "render.scaler"}},
    {"Mixer & MIDI", {"mixer.nosound", "mixer.rate", "mixer.blocksize", "mixer.prebuffer", "midi.mpu401"}},
#endif
    {"Sound Blaster", {"sblaster.sbtype", "sblaster.sbbase", "sblaster.irq", "sblaster.dma",
                       "sblaster.hdma", "sblaster.sbmixer"}},
#ifdef NBOX_X
    {"Video", {"dosbox.machine", "render.aspect", {"video.vmemsize", "VRAM (MiB)"},
               {"video.vmemsizekb", "Extra KiB"}, {"video.scanline render on demand", "On demand"},
               {"video.skip render if nothing changed", "Skip unchanged"}}},
    {"BIOS", {"cpu.isapnpbios", "cpu.apmbios", "cpu.apmbios version", "cpu.apmbios pnp",
              {"cpu.apmbios allow realmode", "APM real mode"},
              {"cpu.apmbios allow 16-bit protected mode", "APM 16-bit"},
              {"cpu.apmbios allow 32-bit protected mode", "APM 32-bit"}}},
#else
    {"OPL & Speaker", {"sblaster.oplmode", "sblaster.oplemu", "sblaster.oplrate", "speaker.pcspeaker",
                       "speaker.pcrate", "speaker.tandy", "speaker.tandyrate", "speaker.disney"}},
    {"Input & Ports", {"joystick.joysticktype", "joystick.timed", "joystick.swap34", "joystick.buttonwrap",
                       "serial.serial1", "serial.serial2", "serial.serial3", "serial.serial4"}}
#endif
};

void CaptureSetupDefaults()
{
    // Capture only editable settings, after nBOX overrides and before the user's file.
    auto capture = [](const string &key) {
        const size_t dot = key.find('.');
        auto *section = static_cast<Section_prop *>(control->GetSection(key.substr(0, dot)));
        const string name = key.substr(dot + 1);
        for (int i = 0; Property *prop = section->Get_prop(i); ++i) {
            if (prop->propname != name) continue;
            properties[key] = prop;
            defaults[key] = prop->GetValue().ToString();
            return;
        }
        E_Exit("Unknown setup option: %s", key.c_str());
    };
#ifdef NBOX_X
    auto *keymap = static_cast<Section_prop *>(control->GetSection("keymap"));
    for (int i = 0; Property *prop = keymap->Get_prop(i); ++i) {
        string key = "keymap." + prop->propname;
        lowcase(key);
        properties[key] = prop;
        defaults[key] = prop->GetValue().ToString();
    }
    for (const char *key : {"cpu.cycles", "cpu.autocycles", "cpu.core", "dosbox.memsize", "dos.xms", "dos.ems", "dos.umb",
                            "render.frameskip", "sdl.osd", "sdl.follow", "sdl.margin", "sdl.sensitivity"})
#else
    for (const char *key : {"cpu.cycles", "cpu.core", "dosbox.memsize", "dosbox.machine",
                            "dos.xms", "dos.ems", "dos.umb", "render.frameskip",
                            "sdl.osd", "sdl.follow", "sdl.margin", "sdl.sensitivity"})
#endif
        capture(key);
    for (const auto &group : groups)
        for (const auto &option : group.options)
            if (option.key) capture(option.key);
}

static void changeOption(const string &key, string &value, int step)
{
    if (key.compare(0, 7, "serial.") == 0) {
        value = value == "dummy" ? "disabled" : "dummy";
        return;
    }
    if (key == "cpu.cycleup" || key == "cpu.cycledown") {
        value = number(adjust(atoi(value.c_str()), step, 1, 1000000));
        return;
    }
    if (key == "mixer.prebuffer") {
        value = number(adjust(atoi(value.c_str()), step, 0, 100));
        return;
    }
    Property *prop = properties.at(key);
#ifdef NBOX_X
    if (key == "video.vmemsize" || key == "video.vmemsizekb") {
        auto *size = static_cast<Prop_int *>(prop);
        value = number(adjust(atoi(value.c_str()), key == "video.vmemsize" ? step : step * 64,
                              size->getMin(), size->getMax()));
        return;
    }
    if (key == "dos.ver") {
        static const char *const versions[] = {"", "3.3", "5.0", "6.22", "7.0", "7.1"};
        value = nextValue(value, versions, step);
        return;
    }
    if (key == "config.country") {
        static const char *const locales[] = {"", "1,437", "44,850", "33,850", "49,850",
                                              "7,866", "81,932", "86,936", "82,949", "886,950"};
        value = nextValue(value, locales, step);
        return;
    }
#endif
    if (prop->Get_type() == Value::V_BOOL) {
        value = value == "true" ? "false" : "true";
        return;
    }
    const auto &choices = prop->GetValues();
    const int count = choices.size();
    for (int i = 0; i < count; ++i) {
        if (choices[i].ToString() == value) {
            value = choices[(i + count + step) % count].ToString();
            return;
        }
    }
    value = choices.front().ToString();
}

#ifdef NBOX_X
static bool editLine(const char *title, string &text)
{
    size_t pos = text.size();
    for (;;) {
        PanelPage();
        PanelDivider(0, title);
        const size_t start = pos > 32 ? pos - 32 : 0;
        PanelLine(7, text.substr(start, 37).c_str());
        const char cursor[] = {pos == text.size() ? ' ' : text[pos], 0};
        PanelKeycap(7, pos - start, cursor, true);
        PanelFooter("Tab Clear");
        const int key = PanelKey(true);
        if (key == P_BACK) return false;
        if (key == P_OK) return true;
        if (key == P_LEFT && pos) --pos;
        if (key == P_RIGHT && pos < text.size()) ++pos;
        if (key == P_DEL && pos) text.erase(--pos, 1);
        if (key == P_TAB) {
            text.clear();
            pos = 0;
        }
        if (key >= ' ') text.insert(pos++, 1, char(key));
    }
}

static void editCountry(string &value)
{
    string text = value;
    while (editLine("Country,Code page", text)) {
        char *end;
        const auto country = strtoul(text.c_str(), &end, 10);
        const bool hasPage = *end == ',';
        const auto page = hasPage ? strtoul(end + 1, &end, 10) : 0;
        if (!*end && country <= UINT16_MAX && (!hasPage || (page <= UINT16_MAX && isSupportedCP(page))) &&
            text.find_first_not_of("0123456789,") == string::npos) {
            value = text;
            return;
        }
        PanelMessage("Country,code page (e.g. 86,936)\nBlank = Auto");
    }
}

static void autoexecMenu(Settings &values)
{
    string original, error;
    if (!ReadAutoexec(original, error)) {
        PanelMessage(error.c_str());
        return;
    }
    const auto pending = values.find("autoexec");
    const string &text = pending == values.end() ? original : pending->second;
    std::vector<string> lines;
    if (!text.empty()) {
        for (size_t pos = 0;;) {
            const size_t end = text.find('\n', pos);
            lines.emplace_back(text, pos, end - pos);
            if (end == string::npos) break;
            pos = end + 1;
        }
    }
    size_t row = 0;
    for (;;) {
        PanelPage();
        PanelDivider(0, " AUTOEXEC ");
        const size_t first = row / 16 * 16;
        for (size_t i = first; i < first + 16 && i <= lines.size(); ++i) {
            char line[38];
            snprintf(line, sizeof line, "%.37s", i == lines.size() ? "<Add command>" :
                     lines[i].empty() ? "<Blank>" : lines[i].c_str());
            PanelLine(1 + i - first, line, i == row);
        }
        PanelFooter("+ Insert    Del Remove");
        const int key = PanelKey();
        if (key == P_BACK) break;
        if (key == P_UP) row = row ? row - 1 : lines.size();
        if (key == P_DOWN) row = row == lines.size() ? 0 : row + 1;
        if (key == P_DEL && row < lines.size()) lines.erase(lines.begin() + row);
        if (key == P_OK || key == P_PLUS) {
            const bool insert = key == P_PLUS || row == lines.size();
            string command = insert ? "" : lines[row];
            if (key == P_PLUS) WaitForKeyRelease();
            if (!editLine("AUTOEXEC", command)) continue;
            if (insert) lines.insert(lines.begin() + row++, std::move(command));
            else lines[row] = std::move(command);
        }
    }
    string result;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) result += '\n';
        result += lines[i];
    }
    if (result == original) values.erase("autoexec");
    else values["autoexec"] = std::move(result);
}
#endif

static void advanced(const Group &group, Settings &values)
{
    int row = 0;
    for (;;) {
        PanelPage();
        PanelDivider(0, group.name);
        int count = 0;
        while (const char *key = group.options[count].key) {
            const char *label = group.options[count].label;
            if (!label) label = strchr(key, '.') + 1;
            const string &value = values.at(key);
            const char *shown = value.c_str();
#ifdef NBOX_X
            if (value.empty() || (!strcmp(key, "video.vmemsize") && value == "-1")) shown = "Auto";
#endif
            SetupItem(count, label, shown, count == row);
            ++count;
        }
        const char *hint = "Restart required";
#ifdef NBOX_X
        const char *option = group.options[row].key;
        const bool country = !strcmp(option, "config.country");
        if (country) hint = "Enter: Country,CP (e.g. 86,936)";
        if (!strcmp(option, "video.vmemsizekb")) hint = "Ignored with Auto VRAM";
        if (!strcmp(option, "video.skip render if nothing changed")) hint = "Requires On demand";
#endif
        PanelFooter(hint);
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key == P_UP) row = (row + count - 1) % count;
        if (key == P_DOWN) row = (row + 1) % count;
#ifdef NBOX_X
        if (key == P_OK && country) editCountry(values.at(option));
#endif
        if (key == P_PLUS || key == P_MINUS)
            changeOption(group.options[row].key, values.at(group.options[row].key), key == P_PLUS ? 1 : -1);
    }
}

#ifndef NBOX_X
static void changeCycles(int mode, int fixed)
{
    CPU_AutoDetermineMode &= ~(CPU_AUTODETERMINE_CYCLES | (CPU_AUTODETERMINE_CYCLES << CPU_AUTODETERMINE_SHIFT));
    CPU_CycleAutoAdjust = mode == 2 || (mode == 1 && cpu.pmode);
    if (mode == 1 && !cpu.pmode) CPU_AutoDetermineMode |= CPU_AUTODETERMINE_CYCLES;
    CPU_CycleLimit = -1;
    CPU_CyclePercUsed = 100;
    CPU_CycleMax = mode ? 3000 : fixed;
    CPU_Reset_AutoAdjust();
}

#endif
static bool confirm(const char *question)
{
    PanelDialog(question, "Enter: Yes    Esc: No");
    int key;
    do key = PanelKey(); while (key != P_OK && key != P_BACK);
    return key == P_OK;
}

#ifdef NBOX_X
bool NBOX_State(bool load)
{
    const size_t slot = GetGameState_Run();
    const bool empty = SaveState::instance().isEmpty(slot);
    if (load && empty) {
        PanelMessage("Empty slot.");
        return false;
    }
    if (!empty) {
        char question[40];
        snprintf(question, sizeof(question), load ? "Load slot %u and lose work?" : "Overwrite slot %u?",
                 unsigned(slot + 1));
        if (!confirm(question)) return false;
    }
    PanelDialog(load ? "Loading state" : "Saving state", "Please wait");
    if (load) LoadGameState_Run();
    else SaveGameState_Run();
    return true;
}

static void performance()
{
    unsigned cpu, idle;
    NBOX_CpuStats(cpu, idle);
    char text[512];
    int used = snprintf(text, sizeof(text),
                        "Since startup (ms)\nCPU          %u\nScale + LCD  %u\nIdle wait    %u\n\n",
                        cpu, NBOX_VideoMs(), idle);
    NBOX_JitStats(text + used, sizeof(text) - used);
    PanelMessage(text);
}
#else
static int cycleMode(const string &cycles)
{
    if (cycles.find("auto") == 0) return 1;
    if (cycles.find("max") == 0) return 2;
    return 0;
}

#endif
static bool save(Settings &values, bool zoom, bool reset, int fixed)
{
    if (!confirm("Save changes and exit?")) return false;
#ifndef NBOX_X
    if (values.at("cpu.core") == "simple" && values.at("cpu.cputype") == "386_prefetch") {
        PanelMessage("386_prefetch needs the normal, auto or dynamic core.");
        return false;
    }
#endif
    Settings changes;
    for (const auto &entry : values)
        if (entry.first == "autoexec" || entry.second != saved.at(entry.first) ||
            (reset && entry.first.compare(0, 7, "keymap.") != 0)) changes.insert(entry);
    string error;
    if (!SaveSettings(changes, error)) {
        PanelMessage(error.c_str());
        return false;
    }
#ifdef NBOX_X
    if (reset || changes.count("cpu.autocycles") || changes.count("cpu.cycles")) {
        CPU_CycleAutoAdjust = values.at("cpu.autocycles") == "true";
        CPU_CycleMax = fixed;
    }
#else
    const string &cycles = values.at("cpu.cycles");
    const int mode = cycleMode(cycles);
    if (cycles != saved.at("cpu.cycles") || (!mode && fixed != CPU_CycleMax))
        changeCycles(mode, fixed);
#endif
    defaultSensitivity = sensitivity = atoi(values.at("sdl.sensitivity").c_str());
    osdMode = atoi(values.at("sdl.osd").c_str());
    followMode = atoi(values.at("sdl.follow").c_str());
    margin = atoi(values.at("sdl.margin").c_str());
    render.frameskip.max = atoi(values.at("render.frameskip").c_str());
    if (zoom != VideoZoomed()) VideoToggleZoom();
    values.erase("autoexec");
    saved.swap(values);
    return true;
}

void SettingsMenu()
{
#ifdef NBOX_X
    enum { Main, Display, Tools, More, Exit, Pages };
    static const char *const tabs[Pages] = {"Main", "Display", "Tools", "More", "Exit"};
#else
    enum { Main, Display, More, Tools, Exit, Pages };
    static const char *const tabs[Pages] = {"Main", "Display", "More", "Tools", "Exit"};
    static const char *const modes[] = {"Fixed", "Auto", "Max"};
#endif
    static const char *const osd[OsdCount] = {"Off", "Compact", "Detailed"};
    static const char *const follow[FollowCount] = {"Manual", "Mouse", "Text cursor", "Both"};
#ifndef NBOX_X
    static const char *const cores[] = {"normal", "dynamic", "auto", "simple"};
    static const char *const cards[] = {"vgaonly", "svga_s3", "svga_et4000", "svga_et3000", "svga_paradise", "ega", "cga", "hercules"};
#endif
    static const char *const memory[] = {"dos.xms", "dos.ems", "dos.umb"};
    if (saved.empty())
        for (const auto &entry : properties) saved[entry.first] = entry.second->GetValue().ToString();
    Settings initial = saved;
    initial["sdl.sensitivity"] = number(sensitivity);
    initial["sdl.osd"] = number(osdMode);
    initial["sdl.follow"] = number(followMode);
    initial["sdl.margin"] = number(margin);
    initial["render.frameskip"] = number(render.frameskip.max);
#ifndef NBOX_X
    if (!CPU_CycleAutoAdjust && !(CPU_AutoDetermineMode & (CPU_AUTODETERMINE_CYCLES |
            (CPU_AUTODETERMINE_CYCLES << CPU_AUTODETERMINE_SHIFT))))
        initial["cpu.cycles"] = "fixed " + number(CPU_CycleMax);
#endif
    Settings values = initial;
    bool zoom = VideoZoomed(), reset = false;
    int page = Main, cursor[Pages] = {}, fixed = CPU_CycleMax;
#ifdef NBOX_X
    const string &budget = values.at("cpu.cycles");
    const int configured = atoi(budget.c_str() + (budget.compare(0, 6, "fixed ") == 0 ? 6 : 0));
    if (configured > 0) fixed = configured;
#endif
    auto discard = [&]() {
        return (!reset && values == initial && zoom == VideoZoomed()) || confirm("Discard changes?");
    };
    for (;;) {
        int &row = cursor[page];
        string &cycles = values.at("cpu.cycles");
#ifndef NBOX_X
        int mode = cycleMode(cycles);
#endif
        const int speed = atoi(values.at("sdl.sensitivity").c_str());
        const int osdIndex = atoi(values.at("sdl.osd").c_str());
        const int followIndex = atoi(values.at("sdl.follow").c_str());
        int count = 0;
        auto item = [&](const char *name, const char *value = nullptr) {
            SetupItem(count, name, value, count == row);
            ++count;
        };
        SetupTabs(tabs, Pages, page);
        switch (page) {
        case Main:
#ifdef NBOX_X
            item("Cycle mode", values.at("cpu.autocycles") == "true" ? "Auto" : "Fixed");
            item(values.at("cpu.autocycles") == "true" ? "Start cycles / ms" : "Cycles / ms", cycles.c_str());
#else
            item("Cycle mode", modes[mode]);
            item("Cycles / ms", number(mode ? CPU_CycleMax : fixed).c_str());
#endif
            item("CPU core *", values.at("cpu.core").c_str());
            item("Memory *", (values.at("dosbox.memsize") + " MiB").c_str());
#ifndef NBOX_X
            item("Video card *", values.at("dosbox.machine").c_str());
#endif
            item("XMS *", values.at(memory[0]).c_str());
            item("EMS *", values.at(memory[1]).c_str());
            item("UMB *", values.at(memory[2]).c_str());
            break;
        case Display:
            item("OSD", osd[osdIndex]);
            item("Frameskip", values.at("render.frameskip").c_str());
            item("View", zoom ? "Zoom" : "Overview");
            item("Zoom follow", follow[followIndex]);
            item("Side margin", (values.at("sdl.margin") + " px").c_str());
            item("Mouse speed", (number(speed) + "%").c_str());
            break;
        case More:
            for (const auto &group : groups) item(group.name);
            break;
        case Tools:
            item("\x10 Drives");
            item("\x10 Keyboard");
#ifdef NBOX_X
            item("State slot", number(GetGameState_Run() + 1).c_str());
            item("\x10 Save state");
            item("\x10 Load state");
            item("\x10 Performance");
            item("\x10 Key map *");
            item("\x10 AUTOEXEC *");
#endif
            break;
        case Exit:
            item("Exit Saving Changes");
            item("Exit Discarding Changes");
            item("Load Setup Defaults");
            item("Exit " NBOX_NAME);
            break;
        }
        PanelFooter(page == Main || page == Tools ? "Doc+0 Save    * Restart required" : "Doc+0 Save");
        const int key = PanelKey();
        switch (key) {
        case P_BACK:
            if (discard()) return;
            continue;
        case P_LEFT: page = (page + Pages - 1) % Pages; continue;
        case P_TAB:
        case P_RIGHT: page = (page + 1) % Pages; continue;
        case P_UP: row = (row + count - 1) % count; continue;
        case P_DOWN: row = (row + 1) % count; continue;
        case P_SAVE:
        case P_OK:
            if (key == P_SAVE || (page == Exit && row == 0)) {
                if (save(values, zoom, reset, fixed)) return;
                continue;
            }
            if (page == More) advanced(groups[row], values);
            if (page == Tools) {
                if (row == 0) DrivesMenu();
                else if (row == 1 && discard()) { KeysMenu(false); return; }
#ifdef NBOX_X
                else if (row == 3) NBOX_State(false);
                else if (row == 4 && discard() && NBOX_State(true)) return;
                else if (row == 5) performance();
                else if (row == 6) KeymapMenu(values);
                else if (row == 7) autoexecMenu(values);
#endif
            }
            if (page == Exit) {
                if (row == 1 && discard()) return;
                if (row == 2 && confirm("Load setup defaults?")) {
                    values = defaults;
#ifdef NBOX_X
                    fixed = atoi(values.at("cpu.cycles").c_str());
#else
                    fixed = atoi(values.at("cpu.cycles").c_str() + 6);
#endif
                    zoom = false;
                    reset = true;
                }
                if (row == 3 && confirm("Exit " NBOX_NAME " and lose work?")) throw 0;
            }
            continue;
        case P_MINUS: case P_PLUS: break;
        default: continue;
        }
        const int step = key == P_MINUS ? -1 : 1;
#ifdef NBOX_X
        if (page == Tools && row == 2) {
            if (step > 0) NextSaveSlot_Run();
            else PreviousSaveSlot_Run();
        }
#endif
        if (page == Main) switch (row) {
#ifdef NBOX_X
        case 0: changeOption("cpu.autocycles", values.at("cpu.autocycles"), step); break;
        case 1:
            fixed = adjust(fixed, step * (fixed >= 10000 ? 1000 : 100), 1, 0x7fffffff);
            cycles = number(fixed);
            break;
        case 2: changeOption("cpu.core", values.at("cpu.core"), step); break;
#else
        case 0:
            mode = (mode + step + 3) % 3;
            cycles = mode == 2 ? "max" : mode == 1 ? "auto" : "fixed " + number(fixed);
            break;
        case 1:
            fixed = adjust(fixed, step * (fixed >= 10000 ? 1000 : 100), 1, 0x7fffffff);
            cycles = "fixed " + number(fixed);
            break;
        case 2: values["cpu.core"] = nextValue(values.at("cpu.core"), cores, step); break;
#endif
        case 3: {
            int ram = atoi(values.at("dosbox.memsize").c_str());
            values["dosbox.memsize"] = number(adjust(ram, step, minMemoryMiB, maxMemoryMiB));
            break;
        }
#ifdef NBOX_X
        default: changeOption(memory[row - 4], values.at(memory[row - 4]), step); break;
#else
        case 4: values["dosbox.machine"] = nextValue(values.at("dosbox.machine"), cards, step); break;
        default: changeOption(memory[row - 5], values.at(memory[row - 5]), step); break;
#endif
        }
        if (page == Display) switch (row) {
        case 0: values["sdl.osd"] = number((osdIndex + OsdCount + step) % OsdCount); break;
        case 1: values["render.frameskip"] = number(adjust(atoi(values.at("render.frameskip").c_str()), step, 0, maxFrameskip)); break;
        case 2: zoom = !zoom; break;
        case 3: values["sdl.follow"] = number((followIndex + FollowCount + step) % FollowCount); break;
        case 4: values["sdl.margin"] = number(adjust(atoi(values.at("sdl.margin").c_str()), step, 0, maxMargin)); break;
        case 5: values["sdl.sensitivity"] = number(adjust(speed, step * 25, minSensitivity, maxSensitivity)); break;
        }
    }
}

