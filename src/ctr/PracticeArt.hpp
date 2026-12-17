#pragma once
#include <touhou_ctr/ScreenTypes.hpp>
#include <string>

namespace Ctr::PracticeArt
{
bool Load();
void Close();
int Width(const std::string &value);
void Image(const char *key, float x, float top, float alpha, float scale = 1);
void Text(const std::string &value, float x, float top, float width, int alignment, u32 color);
} // namespace Ctr::PracticeArt
