#include "nbox.h"
#include "control.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <unistd.h>

Config *control;

static std::string saved()
{
    std::ifstream file(configPath, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}

int main()
{
    char dir[] = "/tmp/nbox-settings-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    Config config(nullptr);
    control = &config;
    config.AddSection_prop("sdl", nullptr);
    config.AddSection_prop("keymap", nullptr);
    config.AddSection_line("autoexec", nullptr);
    std::string error = "previous error";
    assert(SaveSettings({}, error) && error.empty());
    for (const char *key : {"missing", ".field", "sdl.", "autoexec.command", "AutoExec.command",
                            "sdl.a=b", "sdl.[osd]", "sdl.osd\n"}) {
        assert(!SaveSettings({{key, "2"}}, error));
        assert(error == "Invalid configuration setting");
    }
    assert(!SaveSettings({{"sdl.osd", "1\r\n[autoexec]"}}, error));
    assert(error == "Invalid configuration setting");
    assert(!SaveSettings({{"sdl.osd", "2"}}, error));
    assert(error == "Cannot access nBOX.conf.tns");
    std::string script;
    assert(!ReadAutoexec(script, error) && error == "Cannot access nBOX.conf.tns");

    const char *path = "nBOX.conf.tns";
    const std::string prefix = "[sdl]\r\nosd=0\r\n# comment\r\nOSD = ";
    const std::string suffix = "\r\n[autoexec]\r\necho osd=1\r\n";
    std::ofstream(path) << prefix << '1' << suffix;
    assert(SaveSettings({{"sdl.osd", "2"}}, error) && error.empty());
    assert(saved() == prefix + '2' + suffix);
    assert(ReadAutoexec(script, error) && error.empty() && script == "echo osd=1");

    for (const char *text : {"cls\n [sdl]\nosd=0", "cls\r\n#DOSBOX-X: [sdl]", "#DOSBOX-X-ADV:[sdl]",
                             "cls\rexit"}) {
        assert(!SaveSettings({{"sdl.osd", "0"}, {"autoexec", text}}, error));
        assert(error == "Invalid configuration setting");
        assert(saved() == prefix + '2' + suffix);
    }

    const std::string first = "# local\r\n [AUTOEXEC] # startup\r\n";
    const std::string middle = "[custom]\nkeep=it\n[keymap]\r\nA = ";
    const std::string last = "\r\n[autoexec]\r\n";
    std::ofstream(path) << first << "  echo [a] \r\n\r\n# note\r\n" << middle << ';' << last << "set A=B";
    assert(ReadAutoexec(script, error) && script == "  echo [a] \n\n# note\nset A=B");
    assert(SaveSettings({{"keymap.A", "Shift+;"}}, error));
    assert(saved() == first + "  echo [a] \r\n\r\n# note\r\n" + middle + "Shift+;" + last + "set A=B");
    assert(SaveSettings({{"autoexec", "@echo off\n\n%COMSPEC%\r\ncls"}, {"keymap.a", ";"}}, error));
    assert(saved() == first + "@echo off\r\n\r\n%COMSPEC%\r\ncls\r\n" + middle + ';' + last);
    assert(ReadAutoexec(script, error) && script == "@echo off\n\n%COMSPEC%\ncls");
    assert(SaveSettings({{"autoexec", ""}}, error));
    assert(saved() == first + middle + ';' + last);
    assert(ReadAutoexec(script, error) && script.empty());

    std::ofstream(path) << "[sdl]\nosd=0";
    assert(ReadAutoexec(script, error) && script.empty());
    assert(SaveSettings({{"autoexec", "echo start\ncls"}, {"sdl.osd", "1"}}, error));
    assert(saved() == "[sdl]\nosd=1\n[autoexec]\necho start\ncls\n");
    std::ofstream(path) << "[autoexec]";
    assert(SaveSettings({{"autoexec", "cls"}, {"sdl.osd", "2"}}, error));
    assert(saved() == "[sdl]\nosd=2\n[autoexec]\ncls\n");
    assert(!unlink(path) && !chdir("/") && !rmdir(dir));
}
