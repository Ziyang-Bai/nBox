#include "nbox.h"
#include "keyboard.h"
#include <initializer_list>
#include <stdio.h>
#include <string.h>
#ifdef NBOX_X
#include <algorithm>
#include <strings.h>
#endif

struct Key {
    const char *name;
    KBD_KEYS code;
    char shifted;
    unsigned mods;
};

typedef std::initializer_list<Key> KeyRow;

enum { Ctrl = 1, Alt = 2, Shift = 4, RCtrl = 8, RAlt = 16, RShift = 32 };
static const KeyRow modifiers = {
    {"Ctrl", KBD_leftctrl}, {"Alt", KBD_leftalt}, {"Shift", KBD_leftshift},
    {"RCtrl", KBD_rightctrl}, {"RAlt", KBD_rightalt}, {"RShift", KBD_rightshift}
};

static const KeyRow specialKeys[] = {
    {{"F1", KBD_f1}, {"F2", KBD_f2}, {"F3", KBD_f3}, {"F4", KBD_f4},
     {"F5", KBD_f5}, {"F6", KBD_f6}},
    {{"F7", KBD_f7}, {"F8", KBD_f8}, {"F9", KBD_f9}, {"F10", KBD_f10},
     {"F11", KBD_f11}, {"F12", KBD_f12}},
    {{"Ins", KBD_insert}, {"Del", KBD_delete}, {"Home", KBD_home},
     {"End", KBD_end}, {"PgUp", KBD_pageup}, {"PgDn", KBD_pagedown}},
    {{"Esc", KBD_esc}, {"Tab", KBD_tab}, {"Pause", KBD_pause},
     {"PrtSc", KBD_printscreen}, {"Scroll", KBD_scrolllock}},
    {{"Space", KBD_space}, {"BkSp", KBD_backspace}, {"Enter", KBD_enter},
     {"Ctrl+C", KBD_c, 0, Ctrl}, {"Ctrl+Esc", KBD_esc, 0, Ctrl}}
};

static const KeyRow typingKeys[] = {
    {{"1", KBD_1, '!'}, {"2", KBD_2, '@'}, {"3", KBD_3, '#'}, {"4", KBD_4, '$'},
     {"5", KBD_5, '%'}, {"6", KBD_6, '^'}, {"7", KBD_7, '&'}, {"8", KBD_8, '*'},
     {"9", KBD_9, '('}, {"0", KBD_0, ')'}, {"-", KBD_minus, '_'}, {"=", KBD_equals, '+'}},
    {{"q", KBD_q, 'Q'}, {"w", KBD_w, 'W'}, {"e", KBD_e, 'E'}, {"r", KBD_r, 'R'},
     {"t", KBD_t, 'T'}, {"y", KBD_y, 'Y'}, {"u", KBD_u, 'U'}, {"i", KBD_i, 'I'},
     {"o", KBD_o, 'O'}, {"p", KBD_p, 'P'}, {"[", KBD_leftbracket, '{'}, {"]", KBD_rightbracket, '}'}},
    {{"a", KBD_a, 'A'}, {"s", KBD_s, 'S'}, {"d", KBD_d, 'D'}, {"f", KBD_f, 'F'},
     {"g", KBD_g, 'G'}, {"h", KBD_h, 'H'}, {"j", KBD_j, 'J'}, {"k", KBD_k, 'K'},
     {"l", KBD_l, 'L'}, {";", KBD_semicolon, ':'}, {"'", KBD_quote, '"'}, {"\\", KBD_backslash, '|'}},
    {{"z", KBD_z, 'Z'}, {"x", KBD_x, 'X'}, {"c", KBD_c, 'C'}, {"v", KBD_v, 'V'},
     {"b", KBD_b, 'B'}, {"n", KBD_n, 'N'}, {"m", KBD_m, 'M'}, {",", KBD_comma, '<'},
     {".", KBD_period, '>'}, {"/", KBD_slash, '?'}, {"`", KBD_grave, '~'}, {"<>", KBD_extra_lt_gt}},
    {{"Space", KBD_space}, {"Backspace", KBD_backspace}, {"Enter", KBD_enter},
     {"Tab", KBD_tab}, {"Esc", KBD_esc}}
};

static const KeyRow punctuation = {
    {"[", KBD_leftbracket, '{'}, {"]", KBD_rightbracket, '}'}, {";", KBD_semicolon, ':'},
    {"'", KBD_quote, '"'}, {"\\", KBD_backslash, '|'}, {",", KBD_comma, '<'},
    {".", KBD_period, '>'}, {"/", KBD_slash, '?'}, {"`", KBD_grave, '~'}
};

static const KeyRow commonKeys[] = {
    modifiers,
    {{"Left", KBD_left}, {"Up", KBD_up}, {"Down", KBD_down}, {"Right", KBD_right},
     {"Caps", KBD_capslock}, {"Num", KBD_numlock}},
    {{"Ctrl+Alt+Del", KBD_delete, 0, Ctrl | Alt}, {"Alt+F4", KBD_f4, 0, Alt},
     {"Alt+Tab", KBD_tab, 0, Alt}},
    {{"KP7", KBD_kp7}, {"KP8", KBD_kp8}, {"KP9", KBD_kp9},
     {"KP/", KBD_kpdivide}, {"KP*", KBD_kpmultiply}},
    {{"KP4", KBD_kp4}, {"KP5", KBD_kp5}, {"KP6", KBD_kp6},
     {"KP-", KBD_kpminus}, {"KP+", KBD_kpplus}},
    {{"KP1", KBD_kp1}, {"KP2", KBD_kp2}, {"KP3", KBD_kp3},
     {"KP0", KBD_kp0}, {"KP.", KBD_kpperiod}, {"KPEnter", KBD_kpenter}}
};

#ifdef NBOX_X
static const KeyRow windows[] = {
    {{"Win", KBD_lwindows}, {"RWin", KBD_rwindows}, {"Menu", KBD_rwinmenu}}
};

int KeyCharacter(KBD_KEYS code, bool shift)
{
    switch (code) {
    case KBD_space: return ' ';
    case KBD_kpplus: return '+';
    case KBD_kpminus: return '-';
    case KBD_kpmultiply: return '*';
    case KBD_kpperiod: return '.';
    default: break;
    }
    for (const KeyRow &row : typingKeys)
        for (const Key &key : row)
            if (key.code == code && key.shifted) return shift ? key.shifted : key.name[0];
    return 0;
}

KBD_KEYS KeyByName(const char *name)
{
    auto find = [name](const auto &rows) {
        for (const KeyRow &row : rows)
            for (const Key &key : row)
                if (!key.mods && !strcasecmp(name, key.name)) return key.code;
        return KBD_NONE;
    };
    if (auto key = find(typingKeys)) return key;
    if (auto key = find(specialKeys)) return key;
    if (auto key = find(commonKeys)) return key;
    return find(windows);
}
#endif

static const KeyRow actions[] = {
    {{"Special keys"}, {"Tap mods"}, {"Send"}},
    {{"QWERTY"}, {"Tap mods"}, {"Send"}}
};

struct Stroke {
    const Key *key;
    unsigned mods;
};

static const int capacity = 128;
static Stroke queue[capacity];
static int first, count;
static bool pressed;
static unsigned held;

#ifdef NBOX_X
void KeysHeld(bool *keys)
{
    if (!count) return;
    for (unsigned i = 0; i < modifiers.size(); ++i)
        if (held & (1u << i)) keys[modifiers.begin()[i].code] = true;
    if (pressed && queue[first].key->code) keys[queue[first].key->code] = true;
}

void KeysClear()
{
    first = count = 0;
    pressed = false;
    held = 0;
}
#endif

void KeysTick(uint32_t now)
{
    static uint32_t last;
    if (!count || now - last < (pressed ? 32u : 16u)) return;
    last = now;
    const Stroke &s = queue[first];
    if (!pressed) {
#ifndef NBOX_X
        for (unsigned i = 0; i < modifiers.size(); ++i)
            if ((s.mods & ~held) & (1u << i)) KEYBOARD_AddKey(modifiers.begin()[i].code, true);
        if (s.key->code) KEYBOARD_AddKey(s.key->code, true);
#endif
        held = s.mods;
    } else {
#ifndef NBOX_X
        if (s.key->code) KEYBOARD_AddKey(s.key->code, false);
#endif
        first = (first + 1) % capacity;
        --count;
        // Keep Alt down across a numeric keypad sequence, for example.
        const unsigned keep = count && s.key->code && queue[first].key->code ? queue[first].mods : 0;
#ifndef NBOX_X
        for (int i = modifiers.size() - 1; i >= 0; --i)
            if ((held & ~keep) & (1u << i)) KEYBOARD_AddKey(modifiers.begin()[i].code, false);
#endif
        held &= keep;
    }
    pressed = !pressed;
}

static void drawRow(int row, const KeyRow &keys, int selected, unsigned mods)
{
    int space = 37;
    for (const Key &key : keys) space -= strlen(key.name);
    int i = 0, used = 0;
    for (const Key &key : keys) {
        const int pos = used + space * (i + 1) / (keys.size() + 1);
        const int len = strlen(key.name);
        const char shifted[] = {key.shifted, 0};
        const char *label = key.shifted && (mods & (Shift | RShift)) ? shifted : key.name;
        PanelKeycap(row, pos, label, i == selected);
        used += len;
        ++i;
    }
}

#ifdef NBOX_X
void EditKeymap(const char *name, std::string &value)
{
    static const KeyRow *rows[] = {
        &typingKeys[0], &typingKeys[1], &typingKeys[2], &typingKeys[3], &typingKeys[4],
        &modifiers, &commonKeys[1], &windows[0],
        &specialKeys[0], &specialKeys[1], &specialKeys[2], &specialKeys[3],
        &commonKeys[3], &commonKeys[4], &commonKeys[5]
    };
    constexpr int last = sizeof rows / sizeof *rows - 1;
    const Key *keys[KBD_LAST];
    int n = 0, row = 0, col = 0;
    std::string chord;
    for (;;) {
        PanelPage();
        PanelDivider(0, name);
        const int width = rows[row]->size();
        if (col >= width) col = width - 1;
        for (int i = 0; i <= last; ++i)
            drawRow(i + 1, *rows[i], row == i ? col : -1, 0);
        PanelDivider(16);
        char line[38];
        snprintf(line, sizeof line, "Old: %.32s", value.empty() ? "Default" : value.c_str());
        PanelLine(16, line);
        const char *text = chord.c_str();
        if (chord.size() > 32) text += chord.size() - 32;
        snprintf(line, sizeof line, "New: %s", text);
        PanelLine(17, line);
        PanelFooter("Enter Add    Del Undo    Tab Set");
        switch (PanelKey()) {
        case P_UP: row = row ? row - 1 : last; break;
        case P_DOWN: row = row == last ? 0 : row + 1; break;
        case P_LEFT: col = (col + width - 1) % width; break;
        case P_RIGHT: col = (col + 1) % width; break;
        case P_DEL:
            if (n) {
                --n;
                chord.resize(chord.size() - strlen(keys[n]->name) - (n != 0));
            }
            break;
        case P_BACK: return;
        case P_TAB:
            if (n) value.swap(chord);
            return;
        case P_OK: {
            const Key *key = rows[row]->begin() + col;
            if (std::find(keys, keys + n, key) != keys + n) break;
            if (n) chord += '+';
            chord += key->name;
            keys[n++] = key;
            break;
        }
        }
    }
}
#endif

static void preview(int start)
{
    char line[38] = {};
    int pos = 37;
    for (int i = count - 1; i >= start; --i) {
        const Stroke &s = queue[(first + i) % capacity];
        const Key &key = *s.key;
        const bool shift = s.mods & (Shift | RShift);
        const bool ctrl = s.mods & (Ctrl | RCtrl);
        const bool alt = s.mods & (Alt | RAlt);
        char text[32];
        if (key.shifted && !ctrl && !alt) {
            text[0] = shift ? key.shifted : key.name[0];
            text[1] = 0;
        } else if (key.code == KBD_space && !s.mods) {
            strcpy(text, " ");
        } else if (key.mods) {
            snprintf(text, sizeof(text), "<%s>", key.name);
        } else {
            snprintf(text, sizeof(text), "<%s%s%s%s>", ctrl ? "C-" : "", alt ? "A-" : "",
                     shift ? "S-" : "", key.code ? key.name : "tap");
        }
        const int len = strlen(text);
        if (pos - len < 5) break;
        pos -= len;
        memcpy(line + pos, text, len);
    }
    char status[38];
    snprintf(status, sizeof(status), "%3d: %s", count - start, count == start ? "(empty)" : line + pos);
    PanelLine(17, status);
}

void KeysMenu(bool special)
{
    // A previous sequence may still be playing when the panel opens again.
    const int start = count;
    unsigned mods = 0;
    int row = 0, col = 0;
    for (;;) {
        PanelPage();
        const KeyRow *page = special ? specialKeys : typingKeys;
        const KeyRow *rows[] = {
            &typingKeys[0], &punctuation, &page[0], &page[1], &page[2], &page[3], &page[4],
            &commonKeys[0], &commonKeys[1], &commonKeys[2], &commonKeys[3], &commonKeys[4],
            &commonKeys[5], &actions[special]
        };
        constexpr int last = sizeof rows / sizeof *rows - 1;
        const int width = rows[row]->size();
        if (col >= width) col = width - 1;
        const Key *key = rows[row]->begin() + col;
        const unsigned shifted = mods & RShift ? mods : mods | Shift;
        for (int r = 0; r < last; ++r)
            drawRow(r + (r >= 10), *rows[r], row == r ? col : -1, r < 2 ? shifted : mods);
        PanelDivider(2);
        PanelDivider(7);
        PanelDivider(10, " Numeric Keypad ");
        PanelDivider(14, " Actions ");
        drawRow(15, *rows[last], row == last ? col : -1, mods);
        PanelDivider(16);
        char locked[38] = "Mod:";
        for (unsigned i = 0; i < modifiers.size(); ++i) {
            if (!(mods & (1u << i))) continue;
            strcat(locked, " ");
            strcat(locked, modifiers.begin()[i].name);
        }
        PanelLine(16, mods ? locked : "Mod: -");
        preview(start);
        PanelFooter("Enter Add    Del Undo    Tab Send");
        switch (PanelKey()) {
        case P_UP: row = row ? row - 1 : last; break;
        case P_DOWN: row = row == last ? 0 : row + 1; break;
        case P_LEFT: col = (col + width - 1) % width; break;
        case P_RIGHT: col = (col + 1) % width; break;
        case P_DEL: if (count > start) --count; break;
        case P_BACK: count = start; return;
        case P_TAB: return;
        case P_OK:
            if (row == 7) {
                mods ^= 1u << col;
            } else if (row == last && col == 0) {
                special = !special;
                row = 0;
            } else if (row == last && col == 2) {
                return;
            } else if (!key->code && !mods) {
                PanelMessage("Select Ctrl, Alt or Shift first.");
            } else if (count == capacity) {
                PanelMessage("Queue full. Tab to send.");
            } else {
                const unsigned selectedMods = row < 2 ? shifted : mods;
                queue[(first + count) % capacity] = {key, key->mods ? key->mods : selectedMods};
                ++count;
            }
            break;
        }
    }
}
