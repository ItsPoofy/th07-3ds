#pragma once
#include "inttypes.hpp"
#include <algorithm>
struct MainMenu;
namespace Ctr
{
inline constexpr int MenuFrames = 18;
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
    u8 english = 0;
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
