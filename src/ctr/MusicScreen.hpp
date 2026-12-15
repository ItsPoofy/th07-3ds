#pragma once
namespace Ctr::MusicScreen
{
bool Prepare();
void Release();
void Open();
void Update();
void DrawHeader(int frame, float alpha);
void DrawTop(float alpha = 1);

void DrawBottom(float alpha = 1);
void Touch(int x, int y);
}
