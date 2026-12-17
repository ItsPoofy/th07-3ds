#pragma once
#include <touhou_ctr/ScreenTypes.hpp>
#include <touhou_ctr/TextureFile.hpp>

namespace Ctr
{
struct PackedSprite
{
    C3D_Tex texture{};
    Tex3DS_SubTexture sub{};

    bool Load(const char *path)
    {
        u32 width = 0, height = 0;
        if (!TouhouCtr::LoadTextureFile(path, texture, width, height))
        {
            return false;
        }
        sub = {u16(width), u16(height), 0, 1, float(width) / texture.width, 1 - float(height) / texture.height};
        return true;
    }

    void Clear()
    {
        if (texture.data)
        {
            C3D_TexDelete(&texture);
            texture = {};
        }
    }
};

}