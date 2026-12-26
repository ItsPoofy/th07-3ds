#pragma once
#include <touhou_ctr/ScreenTypes.hpp>

struct MainMenu;
struct ScoreDat;
namespace Ctr
{
class Renderer;
namespace Selection
{
bool ArtLoaded();
bool LoadArt();
void LoadScores(ScoreDat *scores);
void Close();
bool Capture(MainMenu &menu);
bool Input(MainMenu &menu);
bool Touch(int x, int y);
bool Active();
bool ReturningToTitle(const MainMenu &menu);
float TitleOpacity();
void Ask();
void DrawTop(Renderer &renderer);
void DrawBottom(Renderer &renderer);
} // namespace Selection
} // namespace Ctr
