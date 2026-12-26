#include "nbox.h"
#include "cpu.h"
#include "pic.h"
#include "mem.h"
#include "video.h"
#include "render.h"
#include "vga.h"
#include "timer.h"
#ifdef NBOX_X
#include "logging.h"
#include "paging.h"
#include "sdlmain.h"
#endif
#include <algorithm>
#include <os.h>
#include <stdlib.h>
#include <string.h>

alignas(4) static uint16_t screen[SCREEN_WIDTH * SCREEN_HEIGHT];
int margin = 4;
int osdMode, followMode;
static Bitu usableWidth;
static bool inPanel;
static bool visor;
static uint32_t sampleStart, guestStart;
static unsigned renderedFrames, fps, rate;
static unsigned videoMs;
static unsigned ioFlags;
static char osd[3][40];
static uint16_t *surface, *view;
static size_t surfaceBytes;
static Bitu width, height, viewWidth, viewHeight;
static uint16_t cols[SCREEN_WIDTH + 1], rows[SCREEN_HEIGHT + 1];
static GFX_CallBack_t callback;
static bool updating, text40;
static bool zoom;
static Bitu left, top, cropWidth, cropHeight;
static int mouseX, mouseY;
static bool scrolling;
static uint32_t lastScroll;
static char notice[40];
static uint32_t noticeTime, noticeDuration;

void VideoInit()
{
    if (!lcd_init(SCR_320x240_565))
        E_Exit("Cannot initialize RGB565 display");
}

void VideoQuit()
{
    if (callback)
        callback(GFX_CallBackStop);
    callback = nullptr;
    free(surface);
    surface = nullptr;
    surfaceBytes = 0;
    lcd_init(SCR_TYPE_INVALID);
    refresh_osscr();
}

#ifndef NBOX_X
void GFX_SetTitle(Bit32s cycles, Bits frameskip, bool paused)
{
    extern const char *RunningProgram;
    const char *program = RunningProgram;
    static int32_t speed;
    static Bits skip;
    if (cycles != -1) speed = cycles;
    if (frameskip != -1) skip = frameskip;
    LOG_MSG("%s: cycles %ld, frameskip %ld%s", program,
            (long)speed, (long)skip, paused ? " PAUSED" : "");
}
#endif

Bitu GFX_GetBestMode(Bitu flags)
{
    return (flags & GFX_CAN_16) ? GFX_CAN_16 | GFX_CAN_RANDOM : 0;
}

Bitu GFX_GetRGB(uint8_t red, uint8_t green, uint8_t blue)
{
    return ((red & 0xf8) << 8) | ((green & 0xfc) << 3) | (blue >> 3);
}

#ifndef NBOX_X
void GFX_SetPalette(Bitu start, Bitu count, GFX_PalEntry *entries)
{
    // RGB565 has no hardware palette. DOSBox converts these on the next frame.
    for (Bitu i = 0; i < count; ++i)
        RENDER_SetPal(start + i, entries[i].r, entries[i].g, entries[i].b);
}
#endif

static void layout()
{
    usableWidth = SCREEN_WIDTH - 2 * margin;
    cropWidth = std::min(width, width > SCREEN_WIDTH ? usableWidth : usableWidth / 2);
    viewWidth = width < usableWidth ? width : usableWidth;
    view = screen + (SCREEN_HEIGHT - viewHeight) / 2 * SCREEN_WIDTH
                  + (SCREEN_WIDTH - viewWidth) / 2;
    for (Bitu x = 0; x <= viewWidth; ++x)
        cols[x] = (x * width + viewWidth / 2) / viewWidth;
}

Bitu GFX_SetSize(Bitu w, Bitu h, Bitu flags, double sx, double sy, GFX_CallBack_t cb)
{
#ifdef NBOX_X
    sdl.draw.width = w;
    sdl.draw.height = h;
    sdl.draw.flags = flags;
    sdl.draw.callback = cb;
    sdl.draw.scalex = sx;
    sdl.draw.scaley = sy;
    GFX_Start();
#endif
    updating = false;
    callback = cb;
    zoom = false;
    scrolling = false;
    notice[0] = 0;
    width = w;
    height = h;
    text40 = vga.mode == M_TEXT && w == 320 && h == 200;
    viewHeight = text40 ? 25 * 9 : (h == 400 ? 200 : (h > SCREEN_HEIGHT ? SCREEN_HEIGHT : h));
    layout();
    memset(screen, 0, sizeof screen);

    // A mode change redraws every row. Release the old frame before growing
    // so the heap only needs to accommodate one surface during the switch.
    const size_t bytes = w * h * sizeof(*surface);
    if (bytes > surfaceBytes) {
        free(surface);
        surface = static_cast<uint16_t *>(malloc(bytes));
        if (!surface) E_Exit("Cannot allocate DOSBox video surface");
        surfaceBytes = bytes;
    }
    for (Bitu y = 0; y <= viewHeight; ++y)
        rows[y] = text40 ? y - (y + 1) / 9 : (y * h + viewHeight / 2) / viewHeight;
    return flags & GFX_CAN_16;
}

bool GFX_StartUpdate(uint8_t *&pixels, Bitu &pitch)
{
    if (!callback || updating) return false;
    updating = true;
    pixels = reinterpret_cast<uint8_t *>(surface);
    pitch = width * sizeof(uint16_t);
    return true;
}

static inline uint16_t average(uint16_t a, uint16_t b)
{
    return (a & b) + (((a ^ b) & 0xf7de) >> 1);
}

// Fit each 40-pixel block into 39 columns without losing either outer edge.
static void fitRow(uint16_t *dst, const uint16_t *src)
{
    for (Bitu x = 0; x < SCREEN_WIDTH; x += 40, src += 40, dst += 39) {
        memcpy(dst, src, 19 * sizeof(*dst));
        dst[19] = average(src[19], src[20]);
        memcpy(dst + 20, src + 21, 19 * sizeof(*dst));
    }
}

static inline uint16_t average2x2(const uint16_t *src)
{
    return average(average(src[0], src[1]),
                   average(src[SCREEN_WIDTH * 2], src[SCREEN_WIDTH * 2 + 1]));
}

static void scaleRow(Bitu y)
{
    uint16_t *dst = view + y * SCREEN_WIDTH;
    const uint16_t *src = surface + rows[y] * width;
    if (width == viewWidth && (text40 || height == viewHeight)) {
        memcpy(dst, src, viewWidth * sizeof(*dst));
        return;
    }
    if (margin == 4 && width == SCREEN_WIDTH && (text40 || height == viewHeight)) {
        fitRow(dst, src);
        return;
    }
    if (width == SCREEN_WIDTH * 2 && height == viewHeight * 2 && (margin == 4 || !margin)) {
        if (!margin) {
            for (Bitu x = 0; x < SCREEN_WIDTH; ++x, src += 2)
                *dst++ = average2x2(src);
            return;
        }
        // Fold fitRow into the VGA downsample instead of copying a temporary row.
        for (Bitu x = 0; x < SCREEN_WIDTH; x += 40) {
            for (int i = 0; i < 19; ++i, src += 2)
                *dst++ = average2x2(src);
            *dst++ = average(average2x2(src), average2x2(src + 2));
            src += 4;
            for (int i = 0; i < 19; ++i, src += 2)
                *dst++ = average2x2(src);
        }
        return;
    }
    for (Bitu x = 0; x < viewWidth; ++x) {
        uint16_t color = 0;
        for (Bitu j = rows[y]; j == rows[y] || j < rows[y + 1]; ++j) {
            const uint16_t *line = surface + j * width;
            uint16_t pixel = line[cols[x]];
            for (Bitu i = cols[x] + 1; i < cols[x + 1]; ++i)
                pixel = average(pixel, line[i]);
            color = j == rows[y] ? pixel : average(color, pixel);
        }
        dst[x] = color;
    }
}

static void drawText(int x, int y, const char *text, uint16_t ink, uint16_t paper)
{
    extern uint8_t int10_font_08[256 * 8];
    for (; *text && x + 8 <= SCREEN_WIDTH - margin; ++text, x += 8) {
        const uint8_t *glyph = int10_font_08 + (unsigned char)*text * 8;
        for (int j = 0; j < 8; ++j) {
            uint16_t *line = screen + (y + j) * SCREEN_WIDTH + x;
            for (int i = 0; i < 8; ++i)
                line[i] = glyph[j] & (128 >> i) ? ink : paper;
        }
    }
}

void PanelBegin()
{
    inPanel = true;
}

static constexpr uint16_t blue = 0x0015, white = 0xffff, yellow = 0xffe0, red = 0xa800;
static constexpr uint16_t gray = 0xc618;
static constexpr int panelX = 12, panelY = 5, rowHeight = 11;

static void panelRule(int y, int x, uint16_t color)
{
    std::fill_n(screen + y * SCREEN_WIDTH + x, SCREEN_WIDTH - 2 * x, color);
}

void PanelPage()
{
    std::fill_n(screen, 208 * SCREEN_WIDTH, gray);
    std::fill(screen + 208 * SCREEN_WIDTH, screen + SCREEN_WIDTH * SCREEN_HEIGHT, blue);
}

void PanelFooter(const char *hint)
{
    drawText(16, 220, hint, white, blue);
    lcd_blit(screen, SCR_320x240_565);
}

void PanelDialog(const char *title, const char *footer)
{
    const int top = SCREEN_HEIGHT / 2 - 19;
    std::fill_n(screen, SCREEN_WIDTH * SCREEN_HEIGHT, blue);
    for (int inset : {0, 2}) {
        const int x = 40 + inset, y = top + inset;
        panelRule(y, x, white);
        panelRule(SCREEN_HEIGHT - y - 1, x, white);
        for (int j = y; j < SCREEN_HEIGHT - y; ++j) {
            uint16_t *line = screen + j * SCREEN_WIDTH;
            line[x] = line[SCREEN_WIDTH - x - 1] = white;
        }
    }
    drawText((SCREEN_WIDTH - 8 * (int)strlen(title)) / 2, top + 6, title, white, blue);
    panelRule(top + 18, 42, white);
    drawText((SCREEN_WIDTH - 8 * (int)strlen(footer)) / 2, SCREEN_HEIGHT - top - 14, footer, 0x07ff, blue);
    lcd_blit(screen, SCR_320x240_565);
}

void PanelKeycap(int row, int column, const char *text, bool selected)
{
    const int x = panelX + column * 8;
    const int y = panelY + row * rowHeight + (rowHeight - 8) / 2;
    if (selected) {
        const int width = strlen(text) * 8 + 6;
        for (int j = y - 1; j < y + 9; ++j)
            std::fill_n(screen + j * SCREEN_WIDTH + x - 3, width, red);
    }
    drawText(x, y, text, selected ? white : 0, selected ? red : gray);
}

void PanelLine(int row, const char *text, bool selected)
{
    PanelKeycap(row, 0, text, selected);
}

void PanelDivider(int row, const char *title)
{
    const int y = panelY + row * rowHeight + (title ? rowHeight / 2 : -1);
    panelRule(y, panelX, blue);
    if (title)
        drawText((SCREEN_WIDTH - 8 * (int)strlen(title)) / 2, y - 4, title, blue, gray);
}

void SetupTabs(const char *const *tabs, int count, int active)
{
    PanelPage();
    std::fill_n(screen, 20 * SCREEN_WIDTH, blue);
    int x = 14;
    for (int i = 0; i < count; ++i) {
        const int width = 8 * strlen(tabs[i]);
        if (i == active) {
            for (int y = 5; y < 20; ++y)
                std::fill_n(screen + y * SCREEN_WIDTH + x, width + 16, gray);
        }
        drawText(x + 8, 9, tabs[i], i == active ? blue : white, i == active ? gray : blue);
        x += width + 20;
    }
    for (int y : {26, 201}) panelRule(y, panelX, blue);
    for (int y = 26; y <= 201; ++y) {
        screen[y * SCREEN_WIDTH + 12] = blue;
        screen[y * SCREEN_WIDTH + 307] = blue;
    }
}

void SetupItem(int row, const char *name, const char *value, bool selected)
{
    const int y = 33 + row * 22;
    if (selected)
        for (int j = y - 2; j < y + 10; ++j)
            std::fill_n(screen + j * SCREEN_WIDTH + 20, 280, blue);
    const uint16_t paper = selected ? blue : gray;
    drawText(28, y, name, selected ? white : 0, paper);
    if (value) {
        char text[19];
        snprintf(text, sizeof text, "[%.15s]", value);
        drawText(156, y, text, selected ? yellow : blue, paper);
    }
}

void DiskActivity(bool write)
{
    ioFlags |= write ? 2 : 1;
}

static const char *coreName()
{
#ifdef NBOX_X
    if (paging.enabled) return dynrec_paged_active ? "ARM+PG" : "normal";
#endif
    if (cpudecoder == CPU_Core_Dynrec_Run || cpudecoder == CPU_Core_Dynrec_Trap_Run)
        return "ARM";
#ifndef NBOX_X
    if (cpudecoder == CPU_Core_Simple_Run) return "simple";
    if (cpudecoder == CPU_Core_Full_Run) return "full";
    if (cpudecoder == CPU_Core_Prefetch_Run) return "prefetch";
#endif
    return "normal";
}

static void updateOSD()
{
    snprintf(osd[0], sizeof osd[0], "%u FPS  %d cyc  %u%%  %uMB %s", fps, (int)CPU_CycleMax,
             rate, MEM_TotalPages() / 256, ioFlags == 3 ? "RW" : ioFlags == 2 ? "W" : ioFlags ? "R" : "");
    if (osdMode != OsdDetailed) return;
    snprintf(osd[1], sizeof osd[1], "%s %ux%u FS:%u Mouse:%d%%", coreName(),
             width, height, render.frameskip.max, sensitivity);
    if (zoom)
        snprintf(osd[2], sizeof osd[2], "Zoom %ux%u @ %u,%u", cropWidth, cropHeight, left, top);
    else
        snprintf(osd[2], sizeof osd[2], "Overview  %u KiB free pages", MEM_FreeTotal() * 4);
}

unsigned NBOX_VideoMs()
{
    return videoMs;
}

static void present(uint32_t start = GetTicks())
{
    if (inPanel) return;
    const int lines = osdMode == OsdDetailed ? 3 : osdMode || notice[0] ? 1 : 0;
    static uint16_t saved[4 * 8 * SCREEN_WIDTH];
    const size_t bytes = (lines + visor) * 8 * SCREEN_WIDTH * sizeof(*screen);
    if (bytes) {
        memcpy(saved, screen, bytes);
        for (int i = 0; i < lines; ++i) {
            const bool hint = i == 0 && notice[0];
            drawText(margin, i * 8, hint ? notice : osd[i], hint ? 0xffff : 0xffe0, 0);
        }
    }
    if (visor) {
        const int y = lines * 8;
        std::fill_n(screen + y * SCREEN_WIDTH, 8 * SCREEN_WIDTH, 0x0148);
#ifdef NBOX_X
        drawText(4, y, "Doc+S/L:Save/Load", 0xffe0, 0x0148);
        drawText(148, y, zoom ? "Menu Z:Fit Pad:Pan" : "Menu Z:Zoom H:OSD", 0xffff, 0x0148);
#else
        drawText(12, y, "Menu:Setup", 0xffe0, 0x0148);
        drawText(124, y, zoom ? "Z:Full  Pad:Pan" : "Z:Zoom  H:OSD", 0xffff, 0x0148);
#endif
    }
    lcd_blit(screen, SCR_320x240_565);
    if (bytes) memcpy(screen, saved, bytes);
    videoMs += GetTicks() - start;
}

void VideoVisor(bool held)
{
    if (visor == held) return;
    visor = held;
    present();
}

void CycleOSD()
{
    osdMode = (osdMode + 1) % OsdCount;
    notice[0] = 0;
    updateOSD();
    present();
}

void VideoSpeed(int percent)
{
    snprintf(notice, sizeof notice, "%d%%", percent);
    noticeTime = GetTicks();
    noticeDuration = 1000;
    present();
}

static int followDelta(int pos, int size)
{
    const int edge = std::min(16, (size - 1) / 2);
    return pos < edge ? pos - edge : pos >= size - edge ? pos - size + edge + 1 : 0;
}

static int scrollStep(int delta)
{
    return delta < 0 ? -((3 - delta) / 4) : (delta + 3) / 4;
}

void VideoFollowMouse(int x, int y, int maxX, int maxY)
{
    if (!zoom || !(followMode & FollowMouse) || maxX <= 0 || maxY <= 0) return;
    mouseX = x * (int)(width - 1) / maxX;
    mouseY = y * (int)(height - 1) / maxY;
    scrolling = true;
}

static bool pan(int dx, int dy);

void VideoTick(uint32_t now)
{
    static Bitu cursor;
    if (vga.mode == M_TEXT && vga.draw.cursor.enabled && vga.draw.address_add) {
        const Bitu pos = vga.config.cursor_start - vga.config.real_start;
        if (zoom && (followMode & FollowText) && pos != cursor) {
#ifdef NBOX_X
            const Bitu columns = vga.draw.address_add >> vga.config.addr_shift;
#else
            const Bitu columns = vga.draw.address_add / 2;
#endif
            if (columns && (pos / columns) * vga.draw.address_line_total < height) {
                const int x = (pos % columns) * width / columns;
                const int y = (pos / columns) * vga.draw.address_line_total;
                VideoPan(followDelta(x - (int)left, cropWidth), followDelta(y - (int)top, cropHeight));
            }
        }
        cursor = pos;
    }
    const uint32_t elapsed = now - sampleStart;
    bool refresh = false;
    if (elapsed >= 1000) {
        fps = renderedFrames * 1000 / elapsed;
        rate = (PIC_Ticks - guestStart) * 100 / elapsed;
        sampleStart = now;
        guestStart = PIC_Ticks;
        renderedFrames = 0;
        if (osdMode) {
            updateOSD();
            refresh = true;
        }
        ioFlags = 0;
#ifdef NBOX_X
        dynrec_paged_active = false;
#endif
    }
    if (notice[0] && now - noticeTime >= noticeDuration) {
        notice[0] = 0;
        refresh = true;
    }
    if (scrolling && now - lastScroll >= 24) {
        const int dx = scrollStep(followDelta(mouseX - (int)left, cropWidth));
        const int dy = scrollStep(followDelta(mouseY - (int)top, cropHeight));
        scrolling = pan(dx, dy);
        if (scrolling) {
            lastScroll = now;
            return;
        }
    }
    if (refresh) present();
}

static bool zoomRow(Bitu y, bool check)
{
    const uint16_t *src = surface + y * width;
    src += left;
    const Bitu repeat = height <= SCREEN_HEIGHT ? 2 : 1;
    uint16_t *dst = screen + margin + (y - top) * repeat * SCREEN_WIDTH;
    if (width <= SCREEN_WIDTH) {
        for (Bitu x = 0; x < cropWidth; ++x)
            dst[x * 2] = dst[x * 2 + 1] = src[x];
    } else {
        // A dirty VGA line can have all of its changes outside the crop.
        if (check && !memcmp(dst, src, cropWidth * sizeof(*dst))) return false;
        memcpy(dst, src, cropWidth * sizeof(*dst));
    }
    if (repeat == 2)
        memcpy(dst + SCREEN_WIDTH, dst, usableWidth * sizeof(*dst));
    return true;
}

static void redrawZoom()
{
    for (Bitu y = top; y < top + cropHeight; ++y)
        zoomRow(y, false);
}

static void zoomNotice(const char *text, uint32_t start)
{
    snprintf(notice, sizeof notice, "%s", text);
    noticeTime = GetTicks();
    noticeDuration = 2000;
    present(start);
}

bool VideoZoomed()
{
    return zoom;
}

void VideoResume()
{
    NBOX_ResumeClock();
    inPanel = false;
    visor = false;
    scrolling = false;
    sampleStart = GetTicks();
    guestStart = PIC_Ticks;
    renderedFrames = 0;
    notice[0] = 0;
    memset(screen, 0, sizeof screen);
    if (!surface) return;
    layout();
    if (zoom) {
        if (left + cropWidth > width) left = width - cropWidth;
        redrawZoom();
    } else {
        for (Bitu y = 0; y < viewHeight; ++y) scaleRow(y);
    }
    if (osdMode) updateOSD();
    present(sampleStart);
}

void VideoToggleZoom()
{
    scrolling = false;
    const uint32_t start = GetTicks();
    if (zoom) {
        zoom = false;
        memset(screen, 0, sizeof screen);
        for (Bitu y = 0; y < viewHeight; ++y) scaleRow(y);
        zoomNotice("Full view", start);
        return;
    }
    if (!width || !height) return;

    zoom = true;
    cropHeight = height > SCREEN_HEIGHT ? SCREEN_HEIGHT : SCREEN_HEIGHT / 2;
    if (cropHeight > height) cropHeight = height;
    left = (width - cropWidth) / 2;
    top = (height - cropHeight) / 2;
    memset(screen, 0, sizeof screen);
    redrawZoom();
    zoomNotice("Doc+arrows: pan", start);
}

static Bitu panAxis(Bitu pos, int delta, Bitu limit)
{
    const int next = static_cast<int>(pos) + delta;
    if (next < 0) return 0;
    return static_cast<Bitu>(next) > limit ? limit : next;
}

static bool pan(int dx, int dy)
{
    const Bitu nx = panAxis(left, dx, width - cropWidth);
    const Bitu ny = panAxis(top, dy, height - cropHeight);
    if (nx == left && ny == top) return false;
    left = nx;
    top = ny;
    const uint32_t start = GetTicks();
    redrawZoom();
    present(start);
    return true;
}

bool VideoPan(int dx, int dy)
{
    if (!zoom) return false;
    scrolling = false;
    pan(dx, dy);
    return true;
}

void GFX_EndUpdate(const uint16_t *changedLines)
{
    if (!updating) return;
    updating = false;
    if (!changedLines || changedLines[0] == height) return;
    const uint32_t start = GetTicks();
    if (zoom) {
        Bitu y = *changedLines++;
        bool visible = false;
        while (y < height) {
            const Bitu end = y + *changedLines++;
            if (y >= top + cropHeight) break;
            if (y < top) y = top;
            for (; y < end && y < top + cropHeight; ++y)
                visible |= zoomRow(y, true);
            if (end == height) break;
            y = end + *changedLines++;
        }
        if (!visible) {
            videoMs += GetTicks() - start;
            return;
        }
    } else if (height == viewHeight * 2) {
        // Both source rows contribute to one LCD row, even for a one-line change.
        Bitu y = *changedLines++;
        while (y < height) {
            const Bitu end = y + *changedLines++;
            for (Bitu row = y / 2; row < (end + 1) / 2; ++row) scaleRow(row);
            if (end == height) break;
            y = end + *changedLines++;
        }
    } else {
        // DOSBox alternates unchanged and changed source-line runs.
        Bitu end = *changedLines++;
        bool dirty = false;
        for (Bitu y = 0; y < viewHeight; ++y) {
            while (end <= rows[y]) {
                end += *changedLines++;
                dirty = !dirty;
            }
            if (dirty || end < rows[y + 1]) scaleRow(y);
        }
    }
    ++renderedFrames;
    present(start);
}
