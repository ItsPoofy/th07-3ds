#pragma once
#include "inttypes.hpp"
#include <touhou_ctr/ScreenTypes.hpp>
namespace Ctr
{
bool LoadMenuArt();
bool Initialize(const char *launchPath);
bool Poll();
bool FadePendingScene();
bool FirstSceneFrame();
void BeginMenuFade();
void BeginTitleFade();
bool TitleFlashPending();
void DrawCursor(float x, float y, float angle, float alpha);
u16 Buttons();
bool InitDisplay();
void ShutdownDisplay();
class Renderer;
void Compose(C3D_Tex &scene, Renderer &renderer);
} // namespace Ctr
