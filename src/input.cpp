#include "nbox.h"
#include "control.h"
#include "keyboard.h"
#include "mapper.h"
#include "mouse.h"
#include "timer.h"
#include "video.h"
#include <os.h>
#ifdef NBOX_X
#include "support.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <vector>

KBD_KEYS KeyByName(const char *name);
int KeyCharacter(KBD_KEYS code, bool shift);
void EditKeymap(const char *name, std::string &value);
void KeysHeld(bool *keys);
void KeysClear();
static void load_keymap();
#endif

int sensitivity, defaultSensitivity;

void InputInit(Section *section)
{
    Section_prop *sdl = static_cast<Section_prop *>(section);
#ifdef NBOX_X
    sensitivity = defaultSensitivity = sdl->Get_multival("sensitivity")->GetSection()->Get_int("xsens");
    load_keymap();
#else
    sensitivity = defaultSensitivity = sdl->Get_int("sensitivity");
#endif
    osdMode = sdl->Get_int("osd");
    followMode = sdl->Get_int("follow");
    margin = sdl->Get_int("margin");
}

#ifndef NBOX_X
struct Hotkey {
    KBD_KEYS key;
    MAPPER_Handler *handler[4];
    MAPPER_Handler *held;
};

/* Indexed by MapKeys. MMOD1 is Ctrl and MMOD2 is Alt. */
static Hotkey hotkeys[] = {
    {KBD_f1}, {KBD_f2}, {KBD_f3}, {KBD_f4}, {KBD_f5}, {KBD_f6},
    {KBD_f7}, {KBD_f8}, {KBD_f9}, {KBD_f10}, {KBD_f11}, {KBD_f12},
    {KBD_enter}, {KBD_kpminus}, {KBD_scrolllock}, {KBD_printscreen}, {KBD_pause}
};

void MAPPER_AddHandler(MAPPER_Handler *handler, MapKeys key, Bitu mods,
                       const char *, const char *)
{
    hotkeys[key].handler[mods] = handler;
}

#endif

static bool down[KBD_LAST];

static void update_key(KBD_KEYS key, bool pressed, Bitu mods)
{
    if (down[key] == pressed) return;
    down[key] = pressed;

#ifndef NBOX_X
    for (auto &h : hotkeys) {
        if (h.key != key) continue;
        /* A modifier can be released before the function key. */
        if (pressed) h.held = h.handler[mods];
        if (!h.held) break;
        h.held(pressed);
        return;
    }
#endif
    KEYBOARD_AddKey(key, pressed);
}

struct Button {
    const t_key &source;
#ifdef NBOX_X
    const char *name;
#endif
    KBD_KEYS normal, doc;
    bool shifted;
    KBD_KEYS withShift, held;
    bool local;
#ifdef NBOX_X
    std::vector<KBD_KEYS> mapping;
    bool mapped;
#endif
};

#ifdef NBOX_X
#define BUTTON(k, ...) {KEY_NSPIRE_##k, #k, __VA_ARGS__}
#else
#define BUTTON(k, ...) {KEY_NSPIRE_##k, __VA_ARGS__}
#endif
static Button buttons[] = {
    BUTTON(CTRL, KBD_leftctrl), BUTTON(ESC, KBD_esc),
    BUTTON(MENU, KBD_leftalt), BUTTON(SHIFT, KBD_leftshift),
    BUTTON(EE, KBD_NONE), BUTTON(PI, KBD_NONE),
    BUTTON(A, KBD_a), BUTTON(B, KBD_b), BUTTON(C, KBD_c),
    BUTTON(D, KBD_d), BUTTON(E, KBD_e), BUTTON(F, KBD_f),
    BUTTON(G, KBD_g), BUTTON(H, KBD_h), BUTTON(I, KBD_i),
    BUTTON(J, KBD_j), BUTTON(K, KBD_k), BUTTON(L, KBD_l),
    BUTTON(M, KBD_m), BUTTON(N, KBD_n), BUTTON(O, KBD_o),
    BUTTON(P, KBD_p), BUTTON(Q, KBD_q), BUTTON(R, KBD_r),
    BUTTON(S, KBD_s), BUTTON(T, KBD_t), BUTTON(U, KBD_u),
    BUTTON(V, KBD_v), BUTTON(W, KBD_w), BUTTON(X, KBD_x),
    BUTTON(Y, KBD_y), BUTTON(Z, KBD_z),
    BUTTON(1, KBD_1, KBD_f1), BUTTON(2, KBD_2, KBD_f2),
    BUTTON(3, KBD_3, KBD_f3), BUTTON(4, KBD_4, KBD_f4),
    BUTTON(5, KBD_5, KBD_f5), BUTTON(6, KBD_6, KBD_f6),
    BUTTON(7, KBD_7, KBD_f7), BUTTON(8, KBD_8, KBD_f8),
    BUTTON(9, KBD_9, KBD_f9), BUTTON(0, KBD_0, KBD_f10),
    BUTTON(MINUS, KBD_minus, KBD_f11), BUTTON(PLUS, KBD_kpplus, KBD_f12),
    BUTTON(SPACE, KBD_space), BUTTON(TAB, KBD_tab),
    BUTTON(ENTER, KBD_enter), BUTTON(RET, KBD_kpenter),
    BUTTON(DEL, KBD_backspace, KBD_delete), BUTTON(CAT, KBD_insert),
    BUTTON(FLAG, KBD_capslock, KBD_scrolllock),
#ifdef NBOX_X
    BUTTON(HOME, KBD_lwindows),
    BUTTON(eEXP, KBD_pause),
#else
    BUTTON(HOME, KBD_leftwin),
    BUTTON(eEXP, KBD_break),
#endif
    BUTTON(SQU, KBD_capslock),
    BUTTON(TENX, KBD_numlock),
    BUTTON(EQU, KBD_equals), BUTTON(NEGATIVE, KBD_kpminus),
    BUTTON(MULTIPLY, KBD_kpmultiply), BUTTON(DIVIDE, KBD_slash),
    BUTTON(PERIOD, KBD_period, KBD_kpperiod), BUTTON(COMMA, KBD_comma),
    BUTTON(FRAC, KBD_backslash, KBD_grave), BUTTON(VAR, KBD_semicolon, KBD_quote),
    BUTTON(LP, KBD_9, KBD_leftbracket, true),
    BUTTON(RP, KBD_0, KBD_rightbracket, true),
    BUTTON(TRIG, KBD_semicolon, KBD_NONE, true),
    BUTTON(QUESEXCL, KBD_slash, KBD_NONE, true, KBD_1),
    BUTTON(EXP, KBD_6, KBD_NONE, true)
};
#undef BUTTON

#ifdef NBOX_X
int SetupCharacter()
{
    if (isKeyPressed(KEY_NSPIRE_CTRL)) return 0;
    const bool shift = isKeyPressed(KEY_NSPIRE_SHIFT);
    const bool doc = isKeyPressed(KEY_NSPIRE_DOC);
    for (const auto &b : buttons) {
        if (b.normal == KBD_leftshift || !isKeyPressed(b.source)) continue;
        if (doc && b.doc) return KeyCharacter(b.doc, shift);
        if (shift && b.withShift) return KeyCharacter(b.withShift, true);
        return KeyCharacter(b.normal, shift || b.shifted);
    }
    return 0;
}

void KeymapMenu(std::map<std::string, std::string> &values)
{
    constexpr int count = sizeof buttons / sizeof *buttons;
    constexpr int page = 16;
    std::string *mapping[count];
    for (int i = 0; i < count; ++i) {
        std::string key = "keymap.";
        key += buttons[i].name;
        lowcase(key);
        mapping[i] = &values.at(key);
    }
    int row = 0;
    for (;;) {
        PanelPage();
        char line[38];
        snprintf(line, sizeof line, " Key map  %d/%d ", row + 1, count);
        PanelDivider(0, line);
        const int first = row / page * page;
        for (int i = first; i < first + page && i < count; ++i) {
            const auto &value = *mapping[i];
            snprintf(line, sizeof line, "%-10s %.26s", buttons[i].name,
                     value.empty() ? "Default" : value.c_str());
            PanelLine(1 + i - first, line, i == row);
        }
        PanelFooter("\x1b\x1a Page    Del Default");
        switch (PanelKey()) {
        case P_UP: row = (row + count - 1) % count; break;
        case P_DOWN: row = (row + 1) % count; break;
        case P_LEFT: row = row >= page ? row - page : 0; break;
        case P_RIGHT: row = row + page < count ? row + page : count - 1; break;
        case P_OK: EditKeymap(buttons[row].name, *mapping[row]); break;
        case P_DEL: mapping[row]->clear(); break;
        case P_BACK: return;
        }
    }
}

void NBOX_AddKeySettings(Config &config)
{
    auto *section = config.AddSection_prop("keymap", nullptr);
    for (const auto &b : buttons)
        section->Add_string(b.name, Property::Changeable::OnlyAtStart, "");
}

static void load_keymap()
{
    auto *section = static_cast<Section_prop *>(control->GetSection("keymap"));
    for (auto &b : buttons) {
        b.mapping.clear();
        const char *start = section->Get_string(b.name);
        if (!*start) continue;
        for (;;) {
            const char *end = strchr(start, '+');
            // The numeric keypad's plus key is itself labelled KP+.
            if (end && end - start >= 2 && !strncasecmp(end - 2, "KP", 2))
                end = strchr(end + 1, '+');
            std::string name(start, end ? end - start : strlen(start));
            trim(name);
            const KBD_KEYS key = KeyByName(name.c_str());
            if (!key) {
                b.mapping.clear();
                break;
            }
            b.mapping.push_back(key);
            if (!end) break;
            start = end + 1;
        }
    }
}
#endif

static bool shortcut(KBD_KEYS key)
{
    switch (key) {
    case KBD_z: VideoToggleZoom(); return true;
    case KBD_h: CycleOSD(); return true;
    case KBD_kpmultiply: AdjustSensitivity(1); break;
    case KBD_slash: AdjustSensitivity(-1); break;
    case KBD_equals: sensitivity = defaultSensitivity; break;
    default: return false;
    }
    VideoSpeed(sensitivity);
    return true;
}

static void mouse_button(uint8_t button, bool pressed)
{
    static bool down[2];
    if (down[button] == pressed) return;
    down[button] = pressed;
    if (pressed) Mouse_ButtonPressed(button);
    else Mouse_ButtonReleased(button);
}

static void update_mouse(bool doc, bool *keys, uint32_t now, bool left, bool right)
{
    static bool tracking, clicked, padHeld;
    static unsigned panDirection = TPAD_ARROW_NONE;
    static uint32_t lastPan, repeatDelay;
    static int x, y;
    touchpad_report_t pad;
    if (!touchpad_scan(&pad)) {
        // Releasing Doc first must not turn a direction press into a mouse click.
        if (!pad.pressed) padHeld = false;
        else if (doc) padHeld = true;
        const unsigned d = pad.pressed && (doc || !padHeld) ? pad.arrow : TPAD_ARROW_NONE;
        clicked = !doc && d == TPAD_ARROW_CLICK;
        if (d == TPAD_ARROW_NONE || d == TPAD_ARROW_CLICK) {
            panDirection = TPAD_ARROW_NONE;
        } else {
            const int dx = (d == TPAD_ARROW_RIGHT || d == TPAD_ARROW_UPRIGHT || d == TPAD_ARROW_RIGHTDOWN)
                         - (d == TPAD_ARROW_LEFT || d == TPAD_ARROW_LEFTUP || d == TPAD_ARROW_DOWNLEFT);
            const int dy = (d == TPAD_ARROW_DOWN || d == TPAD_ARROW_DOWNLEFT || d == TPAD_ARROW_RIGHTDOWN)
                         - (d == TPAD_ARROW_UP || d == TPAD_ARROW_UPRIGHT || d == TPAD_ARROW_LEFTUP);
            const bool first = d != panDirection;
            if (!doc) {
                panDirection = TPAD_ARROW_NONE;
                keys[KBD_left] |= dx < 0;
                keys[KBD_right] |= dx > 0;
                keys[KBD_up] |= dy < 0;
                keys[KBD_down] |= dy > 0;
            } else if (first || now - lastPan >= repeatDelay) {
                if (VideoPan(dx * 8, dy * 8)) {
                    panDirection = d;
                    lastPan = now;
                    repeatDelay = first ? 250 : 50;
                } else {
                    panDirection = TPAD_ARROW_NONE;
                    keys[KBD_home] |= dx < 0;
                    keys[KBD_end] |= dx > 0;
                    keys[KBD_pageup] |= dy < 0;
                    keys[KBD_pagedown] |= dy > 0;
                }
            }
        }
        if (pad.contact && !doc && !pad.pressed) {
            if (tracking && (pad.x != x || pad.y != y)) {
                const touchpad_info_t *size = touchpad_getinfo();
                // DOS defaults to 8 horizontal and 16 vertical mickeys per 8 pixels.
                if (size && size->width && size->height)
                    Mouse_CursorMoved((pad.x - x) * 640.f * sensitivity / (100.f * size->width),
                                      (y - pad.y) * 400.f * sensitivity / (100.f * size->height), 0, 0, true);
            }
            x = pad.x;
            y = pad.y;
            tracking = true;
        } else {
            tracking = false;
        }
    }
    mouse_button(0, clicked || left);
    mouse_button(1, right);
}

static void send_keys(const bool *keys)
{
    const Bitu mods = (keys[KBD_leftctrl] ? MMOD1 : 0) | (keys[KBD_leftalt] ? MMOD2 : 0);
#ifdef NBOX_X
    // Finish the old chord before applying modifiers for the new one.
    for (int i = KBD_1; i < KBD_LAST; ++i) {
        if (!down[i] || keys[i]) continue;
        if (i >= KBD_leftalt && i <= KBD_rightshift) continue;
        if (i == KBD_lwindows || i == KBD_rwindows) continue;
        update_key(KBD_KEYS(i), false, mods);
    }
    for (int i = KBD_leftalt; i <= KBD_rightshift; ++i) update_key(KBD_KEYS(i), keys[i], mods);
    update_key(KBD_lwindows, keys[KBD_lwindows], mods);
    update_key(KBD_rwindows, keys[KBD_rwindows], mods);
    for (int i = KBD_1; i < KBD_LAST; ++i)
        if (keys[i] && !down[i]) update_key(KBD_KEYS(i), true, mods);
#else
    for (int i = KBD_leftalt; i < KBD_LAST; ++i) update_key(KBD_KEYS(i), keys[i], mods);
    for (int i = KBD_1; i < KBD_leftalt; ++i) update_key(KBD_KEYS(i), keys[i], mods);
#endif
}

void GFX_Events(void)
{
    static uint32_t last = -8;
    const uint32_t now = GetTicks();
    if (now - last < 8) return;
    last = now;
    VideoTick(now);

    bool keys[KBD_LAST] = {};
    if (isKeyPressed(KEY_NSPIRE_CTRL) && isKeyPressed(KEY_NSPIRE_ESC)) throw 0;
    const bool doc = isKeyPressed(KEY_NSPIRE_DOC);
    static bool printScreen;
    const bool scratch = isKeyPressed(KEY_NSPIRE_SCRATCHPAD);
    printScreen = scratch && (doc || printScreen);
    keys[KBD_printscreen] = printScreen;
    const bool setup = doc && isKeyPressed(KEY_NSPIRE_MENU);
    bool panel = setup || (scratch && !printScreen);
#ifdef NBOX_X
    const bool load = doc && isKeyPressed(KEY_NSPIRE_L);
    const bool state = load || (doc && isKeyPressed(KEY_NSPIRE_S));
    panel |= state;
#endif
    if (panel) {
        for (auto &b : buttons) {
            b.held = KBD_NONE;
            b.local = false;
        }
        keys[KBD_printscreen] = false;
#ifdef NBOX_X
        if (state || setup) KeysClear();
        else KeysHeld(keys);
#endif
        send_keys(keys);
        mouse_button(0, false);
        mouse_button(1, false);
        WaitForKeyRelease();
        PanelBegin();
#ifdef NBOX_X
        if (state) NBOX_State(load);
        else
#endif
        if (setup) SettingsMenu();
        else KeysMenu(true);
        WaitForKeyRelease();
        VideoResume();
        return;
    }
    VideoVisor(doc);
    KeysTick(now);
    bool left = false, right = false;
    for (auto &b : buttons) {
        // CX and CX II report Home/On through the power controller.
        const bool pressed = &b.source == &KEY_NSPIRE_HOME ? on_key_pressed() : isKeyPressed(b.source);
        if (!pressed) {
            b.held = KBD_NONE;
            b.local = false;
            continue;
        }
        if (b.local) continue;
        if (!b.held) {
            b.local = doc && !b.doc && !b.shifted && shortcut(b.normal);
            if (b.local) continue;
#ifdef NBOX_X
            b.mapped = !b.mapping.empty() && !(doc && b.doc);
            if (b.mapped) b.held = b.mapping.front();
            else
#endif
            if (doc && b.doc) b.held = b.doc;
            else if (b.withShift && keys[KBD_leftshift]) b.held = b.withShift;
            else b.held = b.normal;
        }
#ifdef NBOX_X
        if (b.mapped) {
            for (KBD_KEYS key : b.mapping) keys[key] = true;
            continue;
        }
        if (b.held == KBD_pause) keys[KBD_leftctrl] = true;
#endif
        if (!b.held) {
            if (&b.source == &KEY_NSPIRE_EE) left = true;
            else right = true;
            continue;
        }
        keys[b.held] = true;
        if (b.shifted && b.held != b.doc) keys[KBD_rightshift] = true;
    }

#ifdef NBOX_X
    KeysHeld(keys);
#endif
    update_mouse(doc, keys, now, left, right);
    send_keys(keys);
}
