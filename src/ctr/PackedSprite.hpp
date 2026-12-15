#pragma once
#include <citro2d.h>
#include <cstdio>

namespace Ctr
{
struct PackedSprite
{
    C3D_Tex texture{};
    Tex3DS_SubTexture sub{};

    bool Load(const char *path, unsigned size, unsigned padded)
    {
        FILE *file = fopen(path, "rb");
        if (!file)
        {
            return false;
        }
        // TH06 TXN2 assets store one tiled RGBA8 level after the header.
        u32 header[7];
        const bool valid = fread(header, sizeof(header), 1, file) == 1 &&
                           header[0] == 0x324e5854 && header[1] == size && header[2] == size &&
                           header[3] == padded && header[4] == padded &&
                           header[5] == GPU_RGBA8 && header[6] == 0;
        const bool loaded = valid && C3D_TexInit(&texture, padded, padded, GPU_RGBA8) &&
                            fread(texture.data, 4, padded * padded, file) == padded * padded;
        fclose(file);
        if (!loaded)
        {
            return false;
        }
        C3D_TexSetFilter(&texture, GPU_LINEAR, GPU_LINEAR);
        C3D_TexFlush(&texture);
        const float fraction = float(size) / padded;
        sub = {u16(size), u16(size), 0, 1, fraction, 1 - fraction};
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
