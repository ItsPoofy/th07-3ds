#pragma once
#include "inttypes.hpp"
#include <touhou_ctr/Log.hpp>
#include <algorithm>
struct MainMenu;
namespace Ctr
{
inline constexpr int MenuFrames = 18;
inline constexpr int PanelEntranceFrames = 26;
inline constexpr int PanelBackdropFrames = 15;
inline constexpr int PanelReturnStep = 2;
inline float PanelBackdropOpacity(int frame)
{
    const float t = std::clamp(float(frame) / PanelBackdropFrames, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
struct PanelEntrance
{
    float remaining;
    float opacity;
};
inline PanelEntrance PanelMotion(int frame, int delay)
{
    const float t = std::clamp(float(frame - delay) / (PanelEntranceFrames - delay), 0.f, 1.f);
    const float fade = std::max(0.f, 1 - 1.45f * t);
    return {(1 - t) * (1 - t) * (1 - t), 1 - fade * fade};
}
inline float SlideProgress(int frame)
{
    const float t = std::clamp(float(frame) / MenuFrames, 0.f, 1.f);
    return 1 - (1 - t) * (1 - t);
}
enum Mode : u8
{
    TopOnly,
    Original,
    TopAlt
};
struct Settings
{
    u8 mode = TopOnly, newSprites = 0, hitbox = 1, quick = 1, modern = 1, fps = 1, rank = 0;
    u8 fire = 0, focus = 0, bgm = 10, sfx = 10;
    u8 binding[5] = {0, 1, 4, 6, 2};
    u8 autoCollect = 0;
    u8 english = 1;
    u8 allowBoost = 0;
    u8 catchUp = 0;
    u8 performanceLog = 0;
    // TouhouCtr::Log categories, one bit each, low byte first.
    u8 logCategories[2] = {TouhouCtr::Log::DefaultCategories & 0xff, TouhouCtr::Log::DefaultCategories >> 8};
    u8 gameplayBugFixes = 1;
};
extern Settings settings;
const Settings &EffectiveSettings();
bool SetReplaySettings(const Settings *options);
void LoadSettings();
void ReadButtons(u32 held, u32 down);
bool DrawMenu(MainMenu &menu);
void PresentMenu();
void DrawTitleUnderlay(bool replay);
float LogoDrop();
void UpdateOptions(MainMenu &menu);
bool LoadTitleArt();
void OpenOptions();
void ResetTitle();
void CloseTitle();
bool TitlePanel(const MainMenu &menu);
bool WaitForStart(MainMenu &menu);
void Label(const char *key, int x, int y, bool selected = false, bool dim = false, int anchor = 0,
           unsigned opacity = 255);
void Number(int value, int right, int y, bool selected = false, unsigned opacity = 255);
} // namespace Ctr
