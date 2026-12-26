// Use the upstream headless entry point, replacing its empty GUI tick.
#include "core/emu.h"
#define gui_do_stuff unused_gui_tick
#include "headless_main.cpp"
#undef gui_do_stuff
#include "core/keypad.h"
#include "core/lcd.h"
#include "keymap.h"
#include <unistd.h>

static int progress;
static void transfer(int percent, void *)
{
    if (percent < 0) exit(2);
    progress = percent;
}

void gui_do_stuff(bool wait)
{
    if (!wait) return;
    static int ticks, delay;
    static const bool dbx = access("nBOX-X.tns", F_OK) == 0;
    const char *config = dbx ? "/Test/nBOX-X.conf.tns" : "/Test/nBOX.conf.tns";
    if (++ticks == 5) {
        usblink_queue_new_dir("/Test", nullptr, nullptr);
        if (access("vm.conf", F_OK) == 0) {
            usblink_queue_new_dir("/Test/VMs", nullptr, nullptr);
            usblink_queue_new_dir("/Test/VMs/DOS", nullptr, nullptr);
            usblink_queue_put_file("vm.conf", "/Test/VMs/DOS/nBOX-X.conf.tns", nullptr, nullptr);
        }
        if (access("game.dat", F_OK) == 0) {
            usblink_queue_new_dir("/Test/GAME", nullptr, nullptr);
            usblink_queue_new_dir("/Test/GAME/DATA", nullptr, nullptr);
            usblink_queue_new_dir("/Test/OUT", nullptr, nullptr);
            usblink_queue_put_file("game.dat", "/Test/GAME/DATA/TEST.DAT.tns", nullptr, nullptr);
        }
        if (access("input.conf", F_OK) == 0)
            usblink_queue_put_file("input.conf", config, nullptr, nullptr);
        usblink_queue_put_file(dbx ? "nBOX-X.tns" : "nBOX.tns", dbx ? "/Test/nBOX-X.tns" : "/Test/nBOX.tns", transfer, nullptr);
    }
    if (ticks > 9000) exit(3);
    if (progress != 100 || delay-- > 0) return;

    static const char *keys = "EMHZ*/=XKT?1P+-0echo _xitB";
    static const int codes[] = {keymap::enter, keymap::menu, keymap::ah, keymap::az,
                                keymap::mult, keymap::div, keymap::equ, keymap::esc,
                                keymap::ak, keymap::tab, keymap::punct, keymap::n1, keymap::pad,
                                keymap::plus, keymap::minus, keymap::n0, keymap::ae, keymap::ac,
                                keymap::ah, keymap::ao, keymap::space, keymap::dot,
                                keymap::ax, keymap::ai, keymap::at, keymap::del};
    static bool release;
    static int code;
    if (release) {
        if (code >= 0) keypad_set_key(code / 11, code % 11, false);
        else touchpad_set_state(.5f, .5f, false, false);
        release = false;
        delay = 10;
        return;
    }
    int key = getchar();
    delay = 10;
    if (key == EOF) exiting = true;
    else if (key == '.') delay = 109;
    else if (key == 'D' || key == 'd') keypad_set_key(keymap::doc / 11, keymap::doc % 11, key == 'D');
    else if (key == 'S' || key == 's') keypad_set_key(keymap::shift / 11, keymap::shift % 11, key == 'S');
    else if (key == 'Q' || key == 'q') {
        keypad_set_key(keymap::ctrl / 11, keymap::ctrl % 11, key == 'Q');
        keypad_set_key(keymap::esc / 11, keymap::esc % 11, key == 'Q');
    } else if (key == 'G') {
        progress = 0;
        usblink_queue_download(config, "saved.conf", transfer, nullptr);
    } else if (key == 'F') {
        progress = 0;
        usblink_queue_download("/Test/OUT/DATA/TEST.DAT.tns", "export.dat", transfer, nullptr);
    } else if (key == 'V') {
        progress = 0;
        usblink_queue_download("/Test/VMs/DOS/O.tns", "result", transfer, nullptr);
    } else if (key == 'R') {
        progress = 0;
        usblink_queue_download("/Test/O.tns", "result", transfer, nullptr);
    } else if (key == '#') {
        uint16_t pixels[320 * 240];
        lcd_cx_draw_frame(pixels);
        FILE *file = fopen("frames", "ab");
        if (!file || fwrite(pixels, sizeof pixels, 1, file) != 1 || fclose(file)) exit(4);
    } else if (strchr("<>^v", key)) {
        touchpad_set_state(key == '<' ? 0 : key == '>' ? 1 : .5f,
                           key == '^' ? 0 : key == 'v' ? 1 : .5f, true, true);
        code = -1;
        release = true;
    } else {
        const char *pos = strchr(keys, key);
        if (!pos) exit(5);
        code = codes[pos - keys];
        keypad_set_key(code / 11, code % 11, true);
        release = true;
    }
}
