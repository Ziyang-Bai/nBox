#include "nbox.h"
#include "control.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <unistd.h>

Config *control;

int main()
{
    char dir[] = "/tmp/nbox-settings-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    Config config(nullptr);
    control = &config;
    config.AddSection_prop("sdl", nullptr);
    config.AddSection_line("autoexec", nullptr);
    std::string error = "previous error";
    assert(SaveSettings({}, error) && error.empty());
    for (const char *key : {"missing", ".field", "sdl.", "autoexec.command", "sdl.a=b", "sdl.[hud]", "sdl.hud\n"}) {
        assert(!SaveSettings({{key, "2"}}, error));
        assert(error == "Invalid configuration setting");
    }
    assert(!SaveSettings({{"sdl.hud", "1\r\n[autoexec]"}}, error));
    assert(error == "Invalid configuration setting");
    assert(!SaveSettings({{"sdl.hud", "2"}}, error));
    assert(error == "Cannot access nBOX.conf.tns");

    const char *path = "nBOX.conf.tns";
    const std::string prefix = "[sdl]\r\nhud=0\r\n# comment\r\nHUD = ";
    const std::string suffix = "\r\n[autoexec]\r\necho hud=1\r\n";
    std::ofstream(path) << prefix << '1' << suffix;
    assert(SaveSettings({{"sdl.hud", "2"}}, error) && error.empty());
    std::ifstream file(path);
    std::string saved(std::istreambuf_iterator<char>(file), {});
    assert(saved == prefix + '2' + suffix);
    assert(!unlink(path) && !chdir("/") && !rmdir(dir));
}
