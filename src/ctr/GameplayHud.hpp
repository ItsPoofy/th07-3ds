#pragma once
#include <touhou_ctr/ScreenTypes.hpp>

struct GuiImpl;
namespace Ctr
{
class Renderer;
C3D_Tex *HudPattern();
TouhouCtr::ScreenImage HudImage(const char *key);
namespace Hud
{
void PortraitInterrupt(int side, int interrupt);
float DialogueOpacity();
void SetEnemy(int sprite);
void Update();
float TimerCenterY();
void BeginSpell(int cardId);
void EndSpell();
void DrawPause(bool top);
void DrawReturn(bool top, float left = 0, float width = 320);
u16 TouchPause(int x, int y);
void ResetBar();
void UpdateBar();
unsigned VisiblePrismriverSisters();
void BuildDigitRegions();
void DrawSides(Renderer &renderer);
void DrawBottom();
void LoadSpellHud();
void FreeSpellHud();
bool DrawModernSpell(const GuiImpl &gui);
void DrawBossBar(Renderer &renderer);
bool Initialize();
void Shutdown();
}
}
