#include "nbox.h"
#include "control.h"
#include "cpu.h"
#include "mem.h"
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
        else if (key != previous || (key <= P_RIGHT && now - last >= delay)) {
            delay = key == previous ? 95 : 350;
            previous = key;
            last = now;
            return key;
        }
        msleep(8);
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

static void setting(int row, int cursor, const char *name, const string &value)
{
    char line[38];
    snprintf(line, sizeof line, " %-17s %s", name, value.c_str());
    PanelLine(row, line, row == cursor);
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
    values["sdl.hud"] = number(hudMode);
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

static void performance()
{
    static const char *const modes[] = {"Fixed", "Auto", "Max"};
    static const char *const cores[] = {"normal", "dynamic", "auto", "simple"};
    static const char *const cards[] = {"vgaonly", "svga_s3", "svga_et4000", "svga_et3000", "svga_paradise", "ega", "cga", "hercules"};
    static const char *const memory[] = {"dos.xms", "dos.ems", "dos.umb"};
    int row = 0, fixed = CPU_CycleMax;
    int mode = option("cpu.cycles").find("auto") == 0 ? 1 : CPU_CycleAutoAdjust ? 2 : 0;
    for (;;) {
        PanelTitle("CPU & memory");
        setting(0, row, "Cycle mode", modes[mode]);
        setting(1, row, "Cycles / ms", number(CPU_CycleMax));
        setting(2, row, "Core *", option("cpu.core"));
        setting(3, row, "RAM *", option("dosbox.memsize") + " MiB");
        setting(4, row, "Video card *", option("dosbox.machine"));
        setting(5, row, "XMS *", option(memory[0]));
        setting(6, row, "EMS *", option(memory[1]));
        setting(7, row, "UMB *", option(memory[2]));
        setting(8, row, "Current RAM", number(MEM_TotalPages() / 256) + " MiB");
        setting(9, row, "Free pages", number(MEM_FreeTotal() * 4) + " KiB");
        PanelLine(11, "* Save & restart to apply.");
        PanelLine(12, "RAM needs one contiguous block.");
        PanelLine(13, "Hold Esc at launch for safe defaults.");
        PanelLine(15, "Normal: compatible interpreter");
        PanelLine(16, "Dynamic: ARM translation (extra RAM)");
        PanelShow("Up/Down: select  L/R: edit  Esc: back");
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key == P_UP || key == P_DOWN) row = (row + (key == P_UP ? 7 : 1)) % 8;
        if (key != P_LEFT && key != P_RIGHT && key != P_OK) continue;
        int step = key == P_LEFT ? -1 : 1;
        switch (row) {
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
    }
}

static void display()
{
    static const char *const hud[HudCount] = {"Off", "Compact", "Detailed"};
    static const char *const follow[FollowCount] = {"Manual", "Mouse", "Text cursor", "Both"};
    int row = 0;
    for (;;) {
        PanelTitle("Display & mouse");
        setting(0, row, "HUD", hud[hudMode]);
        setting(1, row, "Frameskip", number(render.frameskip.max));
        setting(2, row, "View", VideoZoomed() ? "Zoom" : "Overview");
        setting(3, row, "Zoom follow", follow[followMode]);
        setting(4, row, "Side margin", number(margin) + " px");
        setting(5, row, "Mouse speed", number(sensitivity) + "%");
        PanelLine(8, "Doc+H: cycle HUD   Doc+Z: zoom");
        PanelLine(9, "Doc+pad arrows: move zoom window");
        PanelLine(10, "Doc+* / Doc+/: adjust mouse speed");
        PanelLine(11, "Doc+=: reset mouse speed");
        PanelLine(13, "FPS counts changed frames. Speed is");
        PanelLine(14, "guest time / elapsed time.");
        PanelShow("Up/Down: select  L/R: edit  Esc: back");
        int key = PanelKey();
        if (key == P_BACK) return;
        if (key == P_UP || key == P_DOWN) row = (row + (key == P_UP ? 5 : 1)) % 6;
        if (key != P_LEFT && key != P_RIGHT && key != P_OK) continue;
        int step = key == P_LEFT ? -1 : 1;
        switch (row) {
        case 0: hudMode = (hudMode + HudCount + step) % HudCount; break;
        case 1: render.frameskip.max = adjust(render.frameskip.max, step, 0, maxFrameskip); break;
        case 2: VideoToggleZoom(); break;
        case 3: followMode = (followMode + FollowCount + step) % FollowCount; break;
        case 4: margin = adjust(margin, step, 0, maxMargin); break;
        case 5: AdjustSensitivity(step); break;
        }
    }
}

void SettingsMenu()
{
    static const char *const items[] = {"CPU & memory", "Display & mouse", "Drives", "Special keys", "Virtual keyboard", "Save configuration", "Resume", "Exit nBOX"};
    int row = 0;
    for (;;) {
        PanelTitle("nBOX  /  Paused");
        for (int i = 0; i < 8; ++i) PanelLine(2 * i, items[i], row == i);
        PanelLine(17, "Doc+K: special keys   Doc+H: HUD");
        PanelShow("Pad: move  Enter: open  Esc: resume");
        switch (PanelKey()) {
        case P_BACK: return;
        case P_UP: row = (row + 7) % 8; break;
        case P_DOWN: row = (row + 1) % 8; break;
        case P_OK:
            switch (row) {
            case 0: performance(); break;
            case 1: display(); break;
            case 2: DrivesMenu(); break;
            case 3: case 4: KeysMenu(row == 3); return;
            case 5: save(); break;
            case 6: return;
            case 7:
                PanelTitle("Exit nBOX?");
                PanelLine(2, "Unsaved guest work will be lost.");
                PanelShow("Enter: exit   Esc: back");
                if (PanelKey() == P_OK) throw 0;
                break;
            }
        }
    }
}
