#pragma once

namespace Ctr::FocusEffect
{
bool Initialize();
void Shutdown();
void Reset();
void Update();
void Draw(float left, float top, float scale);
}
