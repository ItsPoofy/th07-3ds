#pragma once
#include <citro2d.h>

struct GuiImpl;
namespace Ctr
{
class Renderer;
C2D_Image HudImage(const char *key);
namespace Hud
{
void PortraitInterrupt(int side, int interrupt);
float DialogueOpacity();
void SetEnemy(int sprite);
void Update();
float TimerCenterY();
void EndSpell();
void DrawPause(bool top);
void DrawReturn(bool top, float left = 0, float width = 320);
u16 TouchPause(int x, int y);
void ResetBar();
void UpdateBar();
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
