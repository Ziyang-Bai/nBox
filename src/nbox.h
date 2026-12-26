#pragma once

#include "dosbox.h"
#include <stdint.h>
#include <map>
#include <string>

#ifdef NBOX_X
#define NBOX_NAME "nBOX-X"
const char *RestoreDriveC();
void SelectMachine();
bool NBOX_State(bool load);
void KeymapMenu(std::map<std::string, std::string> &values);
int SetupCharacter();
#else
#define NBOX_NAME "nBOX"
#endif
extern const char configPath[];
constexpr int minSensitivity = 1, maxSensitivity = 1000;
constexpr int maxMargin = 12, maxFrameskip = 10;
constexpr int minMemoryMiB = 1, maxMemoryMiB = 63;
enum { OsdOff, OsdCompact, OsdDetailed, OsdCount };
enum { FollowManual, FollowMouse, FollowText, FollowBoth, FollowCount };

void InputInit(Section *section);
void AdjustSensitivity(int step);
void VideoInit();
void VideoQuit();
void NBOX_ResumeClock();
void NBOX_Delay(unsigned ms);
void WaitForKeyRelease();

enum PanelAction { P_UP = 1, P_DOWN, P_LEFT, P_RIGHT, P_PLUS, P_MINUS, P_OK, P_BACK, P_TAB, P_DEL, P_SAVE };
void SetupTabs(const char *const *tabs, int count, int active);
void SetupItem(int row, const char *name, const char *value, bool selected);
void PanelPage();
void PanelFooter(const char *hint = "");
void PanelDialog(const char *title, const char *footer);
void PanelLine(int row, const char *text, bool selected = false);
void PanelKeycap(int row, int column, const char *text, bool selected);
void PanelDivider(int row, const char *title = nullptr);
int PanelKey(bool typing = false);
void PanelMessage(const char *message);
void DrivesMenu();
void KeysMenu(bool special);
void KeysTick(uint32_t now);
bool SaveSettings(const std::map<std::string, std::string> &values, std::string &error);
bool ReadAutoexec(std::string &text, std::string &error);

void CaptureSetupDefaults();
void SettingsMenu();
void VideoToggleZoom();
bool VideoPan(int dx, int dy);
void VideoSpeed(int percent);
void VideoTick(uint32_t now);
void VideoResume();
void VideoFollowMouse(int x, int y, int maxX, int maxY);
void DiskActivity(bool write);
void CycleOSD();
void VideoVisor(bool held);
extern int sensitivity, defaultSensitivity;
extern int osdMode, followMode;
extern int margin;
bool VideoZoomed();
void PanelBegin();
