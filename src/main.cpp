#include "nbox.h"
#include "control.h"
#ifdef NBOX_X
#include "render.h"
#include <climits>
void DOSBOX_Start();
#endif
#include <SDL.h>
#include <os.h>
#include <errno.h>
#include <sys/stat.h>
#include <new>
#include <stdarg.h>

bool startup_state_numlock = false;
bool startup_state_capslock = false;

void GFX_ShowMsg(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

// SDL uses the first SP804 counter. Borrow the second only while it is idle.
static bool waitForTimer(unsigned ms, bool verify)
{
    volatile unsigned *const timer = reinterpret_cast<volatile unsigned *>(0x900c0020);
    volatile unsigned *const vic = reinterpret_cast<volatile unsigned *>(0xdc000000);
    constexpr unsigned irq = 1u << 18;
    enum { Load, Value, Control, Clear, Pending };
    enum { IrqStatus = 0, RawStatus = 2, Select, Enable, Disable };
    unsigned psr;
    asm volatile("mrs %0, cpsr" : "=r"(psr));
    const unsigned mask = vic[Enable];
    const unsigned control = timer[Control];
    if (!(psr & 0x80) || !(mask & irq) || (vic[Select] & irq) || (vic[RawStatus] & irq) ||
        (control & 0x80) || timer[Pending])
        return false;

    const unsigned load = timer[Load];
    timer[Control] = 0;
    timer[Clear] = 1;
    const unsigned ticks = 32 * ms;
    timer[Load] = ticks;
    timer[Control] = 0xa3; // 32-bit one-shot, interrupt enabled
    // Poll the first interrupt. On subsequent reloads the 32 kHz counter
    // must start counting down before it is safe to wait for its interrupt.
    const Uint32 start = SDL_GetTicks();
    while (!(vic[IrqStatus] & irq) && SDL_GetTicks() - start <= ms) {
        const unsigned value = timer[Value];
        if (verify || !value || value >= ticks) continue;
        vic[Disable] = mask & ~irq & ~vic[Select];
        asm volatile("mcr p15, 0, %0, c7, c0, 4" :: "r"(0) : "memory");
        vic[Enable] = mask;
        break;
    }
    const bool expired = (vic[IrqStatus] & irq) && timer[Pending];
    timer[Control] = 0;
    timer[Clear] = 1;
    timer[Load] = load;
    timer[Control] = control;
    return expired;
}

static bool canSleep;

void NBOX_Delay(unsigned ms)
{
    if (!ms) return;
    const Uint32 start = SDL_GetTicks();
    if (canSleep && waitForTimer(ms, false)) return;
    while (SDL_GetTicks() - start < ms) {}
}

void WaitForKeyRelease()
{
    while (any_key_pressed()) NBOX_Delay(1);
}

static void run_dosbox(const char *name)
{
    CommandLine command(name, "");
    Config config(&command);
    control = &config;
    Section_prop *sdl = config.AddSection_prop("sdl", InputInit, true);
    Prop_int *speed = sdl->Add_int("sensitivity", Property::Changeable::Always, 100);
    speed->SetMinMax(minSensitivity, maxSensitivity);
    speed->Set_help("Mouse speed in percent. Doc+multiply/divide adjusts it, Doc+= resets it.");
    Prop_int *osd = sdl->Add_int("osd", Property::Changeable::Always, OsdOff);
    osd->SetMinMax(OsdOff, OsdCount - 1);
    osd->Set_help("On-screen display (Doc+H): 0 off, 1 compact, 2 detailed.");
    Prop_int *follow = sdl->Add_int("follow", Property::Changeable::Always, 0);
    follow->SetMinMax(FollowManual, FollowCount - 1);
    follow->Set_help("Zoom follow: 0 manual, 1 mouse, 2 text cursor, 3 both.");
    Prop_int *edge = sdl->Add_int("margin", Property::Changeable::Always, 4);
    edge->SetMinMax(0, maxMargin);
    edge->Set_help("Horizontal safe area on each side, in LCD pixels.");
#ifdef NBOX_X
    const auto start = Property::Changeable::OnlyAtStart;
    auto *dosbox = config.AddSection_prop("dosbox", nullptr);
    dosbox->Add_int("memsize", start, 2)->SetMinMax(minMemoryMiB, maxMemoryMiB);
    auto *cpu = config.AddSection_prop("cpu", nullptr);
    static const char *const cores[] = {"normal", "dynamic", nullptr};
    cpu->Add_string("core", start, "normal")->Set_values(cores);
    cpu->Add_int("cycles", start, 1000)->SetMinMax(1, INT_MAX);
    cpu->Add_bool("autocycles", start, false);
    auto *display = config.AddSection_prop("render", nullptr);
    display->Add_int("frameskip", start, 1)->SetMinMax(0, maxFrameskip);
    auto *dos = config.AddSection_prop("dos", nullptr);
    dos->Add_bool("xms", start, true);
    dos->Add_bool("umb", start, true);
    dos->Add_bool("hma", start, true);
    static const char *const ems[] = {"true", "false", nullptr};
    dos->Add_string("ems", start, "true")->Set_values(ems);
    dos->Add_bool("vcpi", start, true);
    dos->Add_int("ems system handle memory size", start, 384);
    config.AddSection_line("autoexec", nullptr);
#else
    DOSBOX_Init();
    config.GetSection("dosbox")->HandleInputline("machine=vgaonly");
    config.GetSection("dosbox")->HandleInputline("memsize=2");
    config.GetSection("cpu")->HandleInputline("core=normal");
    config.GetSection("cpu")->HandleInputline("cycles=fixed 1000");
    config.GetSection("render")->HandleInputline("scaler=none");
    config.GetSection("mixer")->HandleInputline("nosound=true");
    config.GetSection("midi")->HandleInputline("mpu401=none");
    config.GetSection("midi")->HandleInputline("mididevice=none");
    config.GetSection("sblaster")->HandleInputline("sbtype=none");
    config.GetSection("sblaster")->HandleInputline("oplmode=none");
    config.GetSection("speaker")->HandleInputline("pcspeaker=false");
    config.GetSection("speaker")->HandleInputline("disney=false");
    config.GetSection("joystick")->HandleInputline("joysticktype=none");
    config.GetSection("dos")->HandleInputline("keyboardlayout=none");
#endif
#ifdef NBOX_BENCH
    void RunBenchmark(Config &);
    RunBenchmark(config);
    return;
#endif
    CaptureSetupDefaults();

    struct stat info;
    if (stat(configPath, &info) == 0) {
        PanelDialog(NBOX_NAME, "Esc: Start with defaults");
        const Uint32 start = SDL_GetTicks();
        bool defaults = false;
        while (SDL_GetTicks() - start < 500) {
            if (isKeyPressed(KEY_NSPIRE_ESC)) {
                defaults = true;
                WaitForKeyRelease();
                break;
            }
            NBOX_Delay(8);
        }
        if (!defaults && (S_ISDIR(info.st_mode) || !config.ParseConfigFile(configPath)))
            E_Exit("Cannot read %s", configPath);
    } else {
        if (errno != ENOENT)
            E_Exit("Cannot access %s", configPath);
        if (!config.PrintConfig(configPath)) {
            remove(configPath);
            E_Exit("Cannot create %s", configPath);
        }
    }
#ifdef NBOX_X
    InputInit(sdl);
    render.frameskip.max = display->Get_int("frameskip");
    DOSBOX_Start();
#else
    config.Init();
    config.StartUp();
#endif
}

int main(int argc, char **argv)
{
    if (!argc || enable_relative_paths(argv)) {
        show_msgbox(NBOX_NAME, "Cannot open program directory");
        return 1;
    }
    // SDL_GetTicks only needs the clock; SDL_INIT_TIMER also creates a thread.
    if (SDL_Init(0) < 0) {
        show_msgbox(NBOX_NAME, SDL_GetError());
        return 1;
    }
    canSleep = is_cx2 && waitForTimer(1, true);
    const char *error = nullptr;
    try {
        VideoInit();
        run_dosbox(argv[0]);
    } catch (int code) {
        if (code) error = "DOS requested a restart";
    } catch (const char *message) {
        error = message;
    } catch (const std::bad_alloc &) {
        error = "Not enough free memory. Hold Esc when opening " NBOX_NAME " to use defaults.";
    }
    // The document browser can reopen the selected file on a held Enter.
    WaitForKeyRelease();
    VideoQuit();
    SDL_Quit();
    if (error) {
        show_msgbox(NBOX_NAME, error);
        WaitForKeyRelease();
    }
    return error ? 1 : 0;
}
