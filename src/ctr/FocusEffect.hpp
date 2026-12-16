#pragma once

namespace Ctr::FocusEffect
{
bool Initialize();
void Shutdown();
void Reset();
void Update();
void Draw(float left, float top, float scale);
// The seal draws over the finished scene, so a square drawn above the
// playfield this frame must cover it too.
void Veil(unsigned color);
// Returns this frame's coverage and starts the next frame uncovered.
float TakeVeil();
}
