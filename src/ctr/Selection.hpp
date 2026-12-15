#pragma once
#include <citro2d.h>

struct MainMenu;
struct ScoreDat;
namespace Ctr
{
class Renderer;
namespace Selection
{
bool LoadArt();
bool Load(ScoreDat *scores);
void Close();
bool Capture(MainMenu &menu);
bool Input(MainMenu &menu);
bool Touch(int x, int y);
bool Active();
void Ask();
void DrawTop(Renderer &renderer);
void DrawBottom(Renderer &renderer);
} // namespace Selection
} // namespace Ctr
