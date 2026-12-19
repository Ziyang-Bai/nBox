#include "nbox.h"
#include "control.h"
#include "keyboard.h"
#include "mapper.h"
#include "mouse.h"
#include "timer.h"
#include "video.h"
#include <os.h>

int sensitivity, defaultSensitivity;

void InputInit(Section *section)
{
    Section_prop *sdl = static_cast<Section_prop *>(section);
    sensitivity = defaultSensitivity = sdl->Get_int("sensitivity");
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
static void update_key(KBD_KEYS key, bool pressed, Bitu mods)
{
    static bool down[KBD_LAST];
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
    KBD_KEYS normal, doc;
    bool shifted;
    KBD_KEYS withShift, held;
    bool local;
};

static Button buttons[] = {
    {KEY_NSPIRE_A, KBD_a}, {KEY_NSPIRE_B, KBD_b}, {KEY_NSPIRE_C, KBD_c},
    {KEY_NSPIRE_D, KBD_d}, {KEY_NSPIRE_E, KBD_e}, {KEY_NSPIRE_F, KBD_f},
    {KEY_NSPIRE_G, KBD_g}, {KEY_NSPIRE_H, KBD_h}, {KEY_NSPIRE_I, KBD_i},
    {KEY_NSPIRE_J, KBD_j}, {KEY_NSPIRE_K, KBD_k}, {KEY_NSPIRE_L, KBD_l},
    {KEY_NSPIRE_M, KBD_m}, {KEY_NSPIRE_N, KBD_n}, {KEY_NSPIRE_O, KBD_o},
    {KEY_NSPIRE_P, KBD_p}, {KEY_NSPIRE_Q, KBD_q}, {KEY_NSPIRE_R, KBD_r},
    {KEY_NSPIRE_S, KBD_s}, {KEY_NSPIRE_T, KBD_t}, {KEY_NSPIRE_U, KBD_u},
    {KEY_NSPIRE_V, KBD_v}, {KEY_NSPIRE_W, KBD_w}, {KEY_NSPIRE_X, KBD_x},
    {KEY_NSPIRE_Y, KBD_y}, {KEY_NSPIRE_Z, KBD_z},
    {KEY_NSPIRE_1, KBD_1, KBD_f1}, {KEY_NSPIRE_2, KBD_2, KBD_f2},
    {KEY_NSPIRE_3, KBD_3, KBD_f3}, {KEY_NSPIRE_4, KBD_4, KBD_f4},
    {KEY_NSPIRE_5, KBD_5, KBD_f5}, {KEY_NSPIRE_6, KBD_6, KBD_f6},
    {KEY_NSPIRE_7, KBD_7, KBD_f7}, {KEY_NSPIRE_8, KBD_8, KBD_f8},
    {KEY_NSPIRE_9, KBD_9, KBD_f9}, {KEY_NSPIRE_0, KBD_0, KBD_f10},
    {KEY_NSPIRE_MINUS, KBD_minus, KBD_f11}, {KEY_NSPIRE_PLUS, KBD_kpplus, KBD_f12},
    {KEY_NSPIRE_SPACE, KBD_space}, {KEY_NSPIRE_TAB, KBD_tab},
    {KEY_NSPIRE_ENTER, KBD_enter}, {KEY_NSPIRE_RET, KBD_kpenter},
    {KEY_NSPIRE_DEL, KBD_backspace, KBD_delete}, {KEY_NSPIRE_CAT, KBD_insert},
    {KEY_NSPIRE_FLAG, KBD_capslock, KBD_scrolllock},
#ifdef NBOX_X
    {KEY_NSPIRE_HOME, KBD_lwindows, KBD_end},
#else
    {KEY_NSPIRE_HOME, KBD_leftwin, KBD_end},
#endif
    {KEY_NSPIRE_eEXP, KBD_break, KBD_f2},
    {KEY_NSPIRE_SQU, KBD_capslock, KBD_f4},
    {KEY_NSPIRE_TENX, KBD_numlock, KBD_f6},
    {KEY_NSPIRE_EQU, KBD_equals}, {KEY_NSPIRE_NEGATIVE, KBD_kpminus},
    {KEY_NSPIRE_MULTIPLY, KBD_kpmultiply}, {KEY_NSPIRE_DIVIDE, KBD_slash},
    {KEY_NSPIRE_PERIOD, KBD_period, KBD_kpperiod}, {KEY_NSPIRE_COMMA, KBD_comma, KBD_numlock},
    {KEY_NSPIRE_FRAC, KBD_backslash, KBD_grave}, {KEY_NSPIRE_VAR, KBD_semicolon, KBD_quote},
    {KEY_NSPIRE_LP, KBD_9, KBD_leftbracket, true},
    {KEY_NSPIRE_RP, KBD_0, KBD_rightbracket, true},
    {KEY_NSPIRE_TRIG, KBD_semicolon, KBD_NONE, true},
    {KEY_NSPIRE_QUESEXCL, KBD_slash, KBD_NONE, true, KBD_1},
    {KEY_NSPIRE_EXP, KBD_6, KBD_NONE, true}
};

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

static void update_mouse(bool doc, bool *keys, uint32_t now)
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
            keys[KBD_space] |= doc && d == TPAD_ARROW_CLICK;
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
                    keys[KBD_pageup] = dy < 0;
                    keys[KBD_pagedown] = dy > 0;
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
    mouse_button(0, clicked || isKeyPressed(KEY_NSPIRE_EE));
    mouse_button(1, isKeyPressed(KEY_NSPIRE_PI));
}

void GFX_Events(void)
{
    static uint32_t last = -8;
    const uint32_t now = GetTicks();
    if (now - last < 8) return;
    last = now;
    VideoTick(now);
    KeysTick(now);

    bool keys[KBD_LAST] = {};
    keys[KBD_leftctrl] = isKeyPressed(KEY_NSPIRE_CTRL);
    keys[KBD_esc] = isKeyPressed(KEY_NSPIRE_ESC);
    if (keys[KBD_leftctrl] && keys[KBD_esc]) throw 0;
    keys[KBD_leftalt] = isKeyPressed(KEY_NSPIRE_MENU);
    keys[KBD_leftshift] = isKeyPressed(KEY_NSPIRE_SHIFT);
    const bool doc = isKeyPressed(KEY_NSPIRE_DOC);
    static bool printScreen;
    const bool scratch = isKeyPressed(KEY_NSPIRE_SCRATCHPAD);
    printScreen = scratch && (doc || printScreen);
    keys[KBD_printscreen] = printScreen;
    const bool setup = doc && keys[KBD_leftalt];
    if (setup || (doc && isKeyPressed(KEY_NSPIRE_K)) || (scratch && !printScreen)) {
        for (auto &b : buttons) {
            b.held = KBD_NONE;
            b.local = false;
        }
        for (int i = KBD_1; i < KBD_LAST; ++i) update_key(KBD_KEYS(i), false, 0);
        mouse_button(0, false);
        mouse_button(1, false);
        WaitForKeyRelease();
        PanelBegin();
        if (setup) SettingsMenu();
        else KeysMenu(true);
        WaitForKeyRelease();
        VideoResume();
        return;
    }
    VideoVisor(doc);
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
            if (doc && b.doc) b.held = b.doc;
            else if (b.withShift && keys[KBD_leftshift]) b.held = b.withShift;
            else b.held = b.normal;
        }
        keys[b.held] = true;
        if (b.shifted && b.held != b.doc) keys[KBD_rightshift] = true;
    }

    update_mouse(doc, keys, now);
    const Bitu mods = (keys[KBD_leftctrl] ? MMOD1 : 0) | (keys[KBD_leftalt] ? MMOD2 : 0);
    /* Send modifiers before printable keys sampled in the same poll. */
    for (int i = KBD_leftalt; i < KBD_LAST; ++i) update_key(KBD_KEYS(i), keys[i], mods);
    for (int i = KBD_1; i < KBD_leftalt; ++i) update_key(KBD_KEYS(i), keys[i], mods);
}
