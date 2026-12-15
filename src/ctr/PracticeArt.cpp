#include "PracticeArt.hpp"
#include "AssetRoot.hpp"
#include <algorithm>
#include <cstdio>
#include <memory>
#include <string_view>
#include <unordered_map>

namespace Ctr::PracticeArt
{
namespace
{
C3D_Tex texture{};
// Non-owning view of the same pixels with the original title sprite's filtering.
C3D_Tex promptTexture{};
std::unordered_map<std::string, Tex3DS_SubTexture> tiles;
} // namespace
void Close()
{
    promptTexture = {};
    if (texture.data)
    {
        C3D_TexDelete(&texture);
    }
    texture = {};
    tiles.clear();
}
bool Load()
{
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("practice.bin"), "rb"),
                                                  fclose);
    unsigned count;
    if (!file || !fread(&count, 4, 1, file.get()) || count > 256)
    {
        return false;
    }
    while (count--)
    {
        struct
        {
            char name[40];
            u16 x, y, w, h;
        } box;
        if (!fread(&box, sizeof(box), 1, file.get()) || box.name[39] || box.x + box.w > 1024 ||
            box.y + box.h > 512)
        {
            return false;
        }
        tiles.emplace(box.name,
                      Tex3DS_SubTexture{box.w, box.h, box.x / 1024.f, 1 - box.y / 512.f,
                                        (box.x + box.w) / 1024.f, 1 - (box.y + box.h) / 512.f});
    }
    if (!C3D_TexInit(&texture, 1024, 512, GPU_RGBA4))
    {
        return false;
    }
    if (!fread(texture.data, texture.size, 1, file.get()))
    {
        Close();
        return false;
    }
    C3D_TexFlush(&texture);
    promptTexture = texture;
    C3D_TexSetFilter(&promptTexture, GPU_LINEAR, GPU_LINEAR);
    return true;
}
void Image(const char *key, float x, float top, float alpha, float scale)
{
    if (alpha <= 0)
    {
        return;
    }
    const auto &tile = tiles.at(key);
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha);
    auto *source = std::string_view(key) == "prompt" ? &promptTexture : &texture;
    C2D_DrawImageAt({source, &tile}, x - tile.width * scale * .5f, top, 0, &tint, scale, scale);
}
int Width(const std::string &value)
{
    auto it = tiles.find(value);
    return it == tiles.end() ? int(value.size()) * 11 : it->second.width;
}
void Text(const std::string &value, float x, float top, float width, int alignment, u32 color)
{
    if (value.empty() || !(color >> 24))
    {
        return;
    }
    auto it = tiles.find(value);
    const bool numeric = it == tiles.end();
    if (numeric && value.find_first_not_of("0123456789/") != std::string::npos)
    {
        return;
    }
    const float natural = numeric ? value.size() * 11.f : it->second.width;
    const float scale = std::min(1.f, width / natural);
    const float left = x - (alignment + 1) * .5f * natural * scale;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, color, .75f);
    auto draw = [&](const Tex3DS_SubTexture &tile, float center) {
        C2D_DrawImageAt({&texture, &tile}, center - tile.width * scale * .5f,
                        top + 9 - tile.height * .5f, 0, &tint, scale, 1);
    };
    if (!numeric)
    {
        draw(it->second, left + natural * scale * .5f);
    }
    else
    {
        for (size_t i = 0; i < value.size(); ++i)
        {
            draw(tiles.at(std::string(1, value[i])), left + (i + .5f) * 11 * scale);
        }
    }
}
} // namespace Ctr::PracticeArt
