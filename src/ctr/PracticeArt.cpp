#include "Renderer.hpp"
#include <touhou_ctr/Log.hpp>
#include "PracticeArt.hpp"
#include "AssetRoot.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <unordered_map>

namespace Ctr::PracticeArt
{
namespace
{
C3D_Tex texture{};
std::unordered_map<std::string, Tex3DS_SubTexture> tiles;
} // namespace
void Close()
{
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
        TouhouCtr::Log::Error("Invalid or missing practice.bin");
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
            TouhouCtr::Log::Error("Invalid practice.bin tile");
            return false;
        }
        tiles.emplace(box.name,
                      Tex3DS_SubTexture{box.w, box.h, box.x / 1024.f, 1 - box.y / 512.f,
                                        (box.x + box.w) / 1024.f, 1 - (box.y + box.h) / 512.f});
    }
    if (!C3D_TexInit(&texture, 1024, 512, GPU_RGBA4))
    {
        TouhouCtr::Log::Error("Practice needs 1024 KiB, linear free %lu KiB",
                              static_cast<unsigned long>(linearSpaceFree() / 1024));
        return false;
    }
    if (!fread(texture.data, texture.size, 1, file.get()))
    {
        Close();
        TouhouCtr::Log::Error("Short practice.bin pixels");
        return false;
    }
    C3D_TexFlush(&texture);
    C3D_TexSetFilter(&texture, GPU_LINEAR, GPU_LINEAR);
    return true;
}
void Image(const char *key, float x, float top, float alpha, float scale)
{
    if (alpha <= 0)
    {
        return;
    }
    const auto &tile = tiles.at(key);
    const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(alpha);
    float left = x - tile.width * scale * .5f;
    if (scale == 1.f)
    {
        left = std::round(left);
        top = std::round(top);
    }
    Ctr::ScreenBatch::Blit({&texture, &tile}, left, top, tint, scale, scale);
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
    const TouhouCtr::Tint tint = {color, 191};
    auto draw = [&](const Tex3DS_SubTexture &tile, float center) {
        const float x = center - tile.width * scale * .5f;
        const float y = std::round(top + 9 - tile.height * .5f);
        Ctr::ScreenBatch::Blit({&texture, &tile}, scale == 1.f ? std::round(x) : x, y, tint, scale, 1);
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
