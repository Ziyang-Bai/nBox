#include "nbox.h"
#include "control.h"
#include "cpu.h"
#include "render.h"
#include "timer.h"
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

int PanelKey()
{
    static int previous;
    static uint32_t last, delay;
    for (;;) {
        int key = action();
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
    PanelFooter("", "Enter / Esc: Back");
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

#ifndef NBOX_X
struct Group {
    const char *name;
    const char *keys[9];
};

static const Group groups[] = {
    {"CPU & Video", {"cpu.cputype", "cpu.cycleup", "cpu.cycledown", "render.aspect", "render.scaler"}},
    {"Mixer & MIDI", {"mixer.nosound", "mixer.rate", "mixer.blocksize", "mixer.prebuffer", "midi.mpu401"}},
    {"Sound Blaster", {"sblaster.sbtype", "sblaster.sbbase", "sblaster.irq", "sblaster.dma",
                       "sblaster.hdma", "sblaster.sbmixer"}},
    {"OPL & Speaker", {"sblaster.oplmode", "sblaster.oplemu", "sblaster.oplrate", "speaker.pcspeaker",
                       "speaker.pcrate", "speaker.tandy", "speaker.tandyrate", "speaker.disney"}},
    {"Input & Ports", {"joystick.joysticktype", "joystick.timed", "joystick.swap34", "joystick.buttonwrap",
                       "serial.serial1", "serial.serial2", "serial.serial3", "serial.serial4"}}
};

#endif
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
    for (const char *key : {"cpu.cycles", "cpu.autocycles", "cpu.core", "dosbox.memsize", "dos.xms", "dos.ems", "dos.umb",
                            "render.frameskip", "sdl.osd", "sdl.follow", "sdl.margin", "sdl.sensitivity"})
#else
    for (const char *key : {"cpu.cycles", "cpu.core", "dosbox.memsize", "dosbox.machine",
                            "dos.xms", "dos.ems", "dos.umb", "render.frameskip",
                            "sdl.osd", "sdl.follow", "sdl.margin", "sdl.sensitivity"})
#endif
        capture(key);
#ifndef NBOX_X
    for (const auto &group : groups)
        for (const char *key : group.keys)
            if (key) capture(key);
#endif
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

#ifndef NBOX_X
static void advanced(const Group &group, Settings &values)
{
    int row = 0;
    for (;;) {
        PanelPage();
        PanelDivider(0, group.name);
        int count = 0;
        while (const char *key = group.keys[count]) {
            SetupItem(count, strchr(key, '.') + 1, values.at(key).c_str(), count == row);
            ++count;
        }
        PanelFooter("\x18\x19 Select     +/- Change    Esc Back", "Changes take effect on restart.");
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key == P_UP) row = (row + count - 1) % count;
        if (key == P_DOWN) row = (row + 1) % count;
        if (key == P_PLUS || key == P_MINUS)
            changeOption(group.keys[row], values.at(group.keys[row]), key == P_PLUS ? 1 : -1);
    }
}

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

#ifndef NBOX_X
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
        if (reset || entry.second != saved.at(entry.first)) changes.insert(entry);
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
    saved.swap(values);
    return true;
}

void SettingsMenu()
{
#ifdef NBOX_X
    enum { Main, Display, Tools, Exit, Pages };
    static const char *const tabs[Pages] = {"Main", "Display", "Tools", "Exit"};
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
    fixed = atoi(values.at("cpu.cycles").c_str());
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
#ifndef NBOX_X
        case More:
            for (const auto &group : groups) item(group.name, "Enter");
            break;
#endif
        case Tools:
            item("\x10 Drives");
            item("\x10 Keyboard");
            break;
        case Exit:
            item("Exit Saving Changes");
            item("Exit Discarding Changes");
            item("Load Setup Defaults");
            item("Exit " NBOX_NAME);
            break;
        }
        PanelFooter("\x1b\x1a Page      \x18\x19 Select    +/- Change",
                    "Enter Open   Doc+0 Save    Esc Exit");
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
#ifndef NBOX_X
            if (page == More) advanced(groups[row], values);
#endif
            if (page == Tools) {
                if (row == 0) DrivesMenu();
                else if (discard()) { KeysMenu(false); return; }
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

