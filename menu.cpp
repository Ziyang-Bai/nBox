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
    static Bit32u last, delay;
    for (;;) {
        int key = action();
        const Bit32u now = GetTicks();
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
    PanelTitle("nBOX");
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
    PanelShow("Enter / Esc: back");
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

static std::map<string, string> pending;

static string option(const string &key)
{
    auto it = pending.find(key);
    if (it != pending.end()) return it->second;
    size_t dot = key.find('.');
    return control->GetSection(key.substr(0, dot))->GetPropValue(key.substr(dot + 1));
}

static void stage(const char *key, const string &value)
{
    pending[key] = value;
}

static string fixedCycles(int cycles)
{
    return "fixed " + number(cycles);
}

static void save()
{
    auto values = pending;
    if (!CPU_CycleAutoAdjust && !(CPU_AutoDetermineMode & CPU_AUTODETERMINE_CYCLES))
        values["cpu.cycles"] = fixedCycles(CPU_CycleMax);
    values["sdl.sensitivity"] = number(sensitivity);
    values["sdl.osd"] = number(osdMode);
    values["sdl.follow"] = number(followMode);
    values["sdl.margin"] = number(margin);
    values["render.frameskip"] = number(render.frameskip.max);
    string error;
    if (!SaveSettings(values, error)) {
        PanelMessage(error.c_str());
        return;
    }
    defaultSensitivity = sensitivity;
    PanelMessage("Saved nBOX.conf.tns.\nRestart nBOX to apply starred items.");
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
    pending["cpu.cycles"] = mode == 2 ? "max" : mode == 1 ? "auto" : fixedCycles(fixed);
}

void SettingsMenu()
{
    enum { Main, Display, Tools, Exit, Pages };
    static const char *const tabs[Pages] = {"Main", "Display", "Tools", "Exit"};
    static const char *const modes[] = {"Fixed", "Auto", "Max"};
    static const char *const osd[OsdCount] = {"Off", "Compact", "Detailed"};
    static const char *const follow[FollowCount] = {"Manual", "Mouse", "Text cursor", "Both"};
    static const char *const cores[] = {"normal", "dynamic", "auto", "simple"};
    static const char *const cards[] = {"vgaonly", "svga_s3", "svga_et4000", "svga_et3000", "svga_paradise", "ega", "cga", "hercules"};
    static const char *const memory[] = {"dos.xms", "dos.ems", "dos.umb"};
    int page = Main, cursor[Pages] = {}, fixed = CPU_CycleMax;
    int mode = option("cpu.cycles").find("auto") == 0 ? 1 : CPU_CycleAutoAdjust ? 2 : 0;
    for (;;) {
        int &row = cursor[page];
        int count = 0;
        const char *help = nullptr;
        auto item = [&](const char *name, const char *hint, const char *value) {
            if (count == row) help = hint;
            SetupItem(count, name, value, count == row);
            ++count;
        };
        SetupTitle(tabs, Pages, page);
        switch (page) {
        case Main:
            item("Cycle mode", "Fixed, automatic or maximum CPU.", modes[mode]);
            item("Cycles / ms", "Adjusting selects fixed mode.", number(CPU_CycleMax).c_str());
            item("CPU core *", "CPU engine. Save and restart.", option("cpu.core").c_str());
            item("Memory *", "DOS RAM. Save and restart.", (option("dosbox.memsize") + " MiB").c_str());
            item("Video card *", "Adapter type. Save and restart.", option("dosbox.machine").c_str());
            item("XMS *", "Extended memory. Save and restart.", option(memory[0]).c_str());
            item("EMS *", "Expanded memory. Save and restart.", option(memory[1]).c_str());
            item("UMB *", "Upper memory. Save and restart.", option(memory[2]).c_str());
            break;
        case Display:
            item("OSD", "Show speed and system status.", osd[osdMode]);
            item("Frameskip", "Skip frames to reduce CPU load.", number(render.frameskip.max).c_str());
            item("View", "Full screen or magnified area.", VideoZoomed() ? "Zoom" : "Overview");
            item("Zoom follow", "Track the pointer or text cursor.", follow[followMode]);
            item("Side margin", "Inset the image on both sides.", (number(margin) + " px").c_str());
            item("Mouse speed", "Touchpad pointer sensitivity.", (number(sensitivity) + "%").c_str());
            break;
        case Tools:
            item("\x10 Drives", "Mount, swap or remove a disk.", nullptr);
            item("\x10 Keyboard", "Send keys and key combinations.", nullptr);
            break;
        case Exit:
            item("Save Settings", "Write settings to nBOX.conf.tns.", nullptr);
            item("Resume DOS", "Continue the current session.", nullptr);
            item("Exit nBOX", "Quit to the document browser.", nullptr);
            break;
        }
        SetupShow(help);
        const int key = PanelKey();
        switch (key) {
        case P_BACK: return;
        case P_LEFT: page = (page + Pages - 1) % Pages; continue;
        case P_TAB:
        case P_RIGHT: page = (page + 1) % Pages; continue;
        case P_UP: row = (row + count - 1) % count; continue;
        case P_DOWN: row = (row + 1) % count; continue;
        case P_SAVE: save(); continue;
        case P_OK:
            if (page == Tools) {
                if (row == 0) DrivesMenu();
                else { KeysMenu(false); return; }
            } else if (page == Exit) {
                if (row == 0) save();
                else if (row == 1) return;
                else {
                    PanelTitle("Exit nBOX?", 26, 1);
                    PanelLine(0, "Unsaved work will be lost.");
                    PanelShow("Enter:Exit  Esc:Back");
                    if (PanelKey() == P_OK) throw 0;
                }
            }
            continue;
        case P_MINUS: case P_PLUS: break;
        default: continue;
        }
        const int step = key == P_MINUS ? -1 : 1;
        if (page == Main) switch (row) {
        case 0: mode = (mode + step + 3) % 3; changeCycles(mode, fixed); break;
        case 1:
            mode = 0;
            fixed = adjust(fixed, step * (fixed >= 10000 ? 1000 : 100), 1, 0x7fffffff);
            changeCycles(mode, fixed);
            break;
        case 2: stage("cpu.core", nextValue(option("cpu.core"), cores, step)); break;
        case 3: {
            int ram = atoi(option("dosbox.memsize").c_str());
            stage("dosbox.memsize", number(adjust(ram, step, minMemoryMiB, maxMemoryMiB)));
            break;
        }
        case 4: stage("dosbox.machine", nextValue(option("dosbox.machine"), cards, step)); break;
        default: {
            const char *name = memory[row - 5];
            stage(name, option(name) == "true" ? "false" : "true");
        }
        }
        if (page == Display) switch (row) {
        case 0: osdMode = (osdMode + OsdCount + step) % OsdCount; break;
        case 1: render.frameskip.max = adjust(render.frameskip.max, step, 0, maxFrameskip); break;
        case 2: VideoToggleZoom(); break;
        case 3: followMode = (followMode + FollowCount + step) % FollowCount; break;
        case 4: margin = adjust(margin, step, 0, maxMargin); break;
        case 5: AdjustSensitivity(step); break;
        }
    }
}

