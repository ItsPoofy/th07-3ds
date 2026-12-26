#include "Renderer.hpp"
#include "AnmIdx.hpp"
#include "GameManager.hpp"
#include "Diagnostics.hpp"
#include <touhou_ctr/TiledTexture.hpp>
#include <touhou_ctr/VramTexture.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
namespace Ctr
{
using TouhouCtr::TexelOffset;

GfxTextureHandle Renderer::CreateTexture()
{
    unsigned id = 1;
    while (id < textures.size() && textures[id].used)
    {
        ++id;
    }
    if (id == textures.size())
    {
        textures.emplace_back();
    }
    textures[id].used = true;
    return id;
}
void Renderer::SyncTexture(unsigned id)
{
    if (textures[id].lastSampled != segment || !frames.CanRender())
    {
        return;
    }
    FinishTextureReads();
}
void Renderer::FinishTextureReads()
{
    if (frames.IsOpen())
    {
        FlushClear();
        frames.Submit();
        BeginFrame();
        return;
    }
    Finish();
    ++segment;
}
// Queued draws may still sample a texture used in this segment. Free it after
// the GPU finishes instead of waiting for the GPU now.
void Renderer::ReleaseTexture(unsigned id)
{
    auto &texture = textures[id].gpu;
    if (textures[id].lastSampled == segment)
        frames.Retire(texture);
    else if (texture.data)
        C3D_TexDelete(&texture);
    texture = {};
}
void Renderer::DeleteTexture(GfxTextureHandle handle)
{
    if (!handle)
    {
        return;
    }
    ReleaseTexture(handle.id);
    textures[handle.id] = {};
    if (bound == handle.id)
    {
        bound = 0;
    }
}
void Renderer::SetTextureFilter()
{
    auto &t = textures[bound].gpu;
    if (t.data)
    {
        C3D_TexSetFilter(&t, GPU_LINEAR, GPU_LINEAR);
        textureValid = false;
        pipeline.state.InvalidateTexture();
    }
}
void Renderer::SetTextureImage(u32 w, u32 h, PixelFormat, PixelDataType type, const void *data)
{
    auto &t = textures[bound];
    const auto format = type == PIXEL_TILED_RGBA4    ? GPU_RGBA4
                        : type == PIXEL_TILED_RGB565 ? GPU_RGB565
                                                     : GPU_RGBA8;
    if (w != t.width || h != t.height || !t.gpu.data || t.gpu.fmt != format)
    {
        ReleaseTexture(bound);
        // Stage 2's five-texel roof pattern aliases at grazing angles. Limit
        // the chain to 4x4 footprints so small atlas regions stay separate.
        const bool village = type == PIXEL_TILED_RGBA8 && w == 512 && h == 512 &&
                             g_AnmManager && bound == g_AnmManager->textures[ANM_FILE_STAGE_BG].id &&
                             g_GameManager.currentStage == STAGE2;
        const bool mipmapped = village && C3D_TexInitWithParams(
            &t.gpu, nullptr, {512, 512, 2, GPU_RGBA8, GPU_TEX_2D, false});
        const auto allocate = [&] {
            return C3D_TexInit(&t.gpu, std::max<u32>(8, std::bit_ceil(w)),
                               std::max<u32>(8, std::bit_ceil(h)), format);
        };
        if (!mipmapped && !allocate())
        {
            // The previous scene may still own the memory until its GPU reads finish.
            const bool canReclaim = frames.HasRetired() && frames.CanRender();
            if (canReclaim)
                FinishTextureReads();
            if (!canReclaim || !allocate())
            {
                TouhouCtr::Log::Error("texture %u: allocation failed %lux%lu", bound, w, h);
                return;
            }
        }
        t.width = w;
        t.height = h;
        TouhouCtr::Log::Texture("texture %u: create %lux%lu as %ux%u format %d, %lu KiB, %lu KiB linear free", bound,
                                w, h, t.gpu.width, t.gpu.height, int(t.gpu.fmt),
                                static_cast<unsigned long>(t.gpu.size / 1024),
                                static_cast<unsigned long>(linearSpaceFree() / 1024));
        SetTextureFilter();
        C3D_TexSetWrap(&t.gpu, village ? GPU_CLAMP_TO_EDGE : GPU_REPEAT, GPU_REPEAT);
        if (type == PIXEL_UNSIGNED_BYTE && (t.gpu.width != w || t.gpu.height != h))
        {
            memset(t.gpu.data, 0, t.gpu.size);
            // Uploads flush only their own rows. Filtering can sample the padding.
            C3D_TexFlush(&t.gpu);
        }
    }
    else
        SyncTexture(bound);
    if (type == PIXEL_TILED_RGBA4 || type == PIXEL_TILED_RGBA8 || type == PIXEL_TILED_RGB565)
    {
        memcpy(t.gpu.data, data, t.gpu.size);
        if (t.gpu.maxLevel)
        {
            // The village ground occupies the first 256 square texels.
            // Keep its border opaque and clear its spill into the tree gutter.
            auto *pixels = static_cast<u32 *>(t.gpu.data);
            for (unsigned i = 0; i < 256; ++i)
            {
                pixels[TexelOffset(i, 0, w)] |= 0xffu;
                pixels[TexelOffset(0, i, w)] |= 0xffu;
                pixels[TexelOffset(256, i, w)] = 0;
            }
        }
        // The GPU and the mipmap transfer read memory, not the CPU cache.
        C3D_TexFlush(&t.gpu);
        if (t.gpu.maxLevel)
        {
            C3D_TexGenerateMipmap(&t.gpu, GPU_TEXFACE_2D);
            C3D_TexSetFilterMipmap(&t.gpu, GPU_LINEAR);
        }
        RequestPromotion();
        return;
    }
    Upload(0, 0, w, h, data);
    RequestPromotion();
}
void Renderer::RequestPromotion()
{
    if (g_AnmManager)
        for (const int file : HotTextures)
            promoteTextures |= bound == g_AnmManager->textures[file].id;
}
void Renderer::CopyName(GfxTextureHandle destination, GfxTextureHandle source, const SDL_Rect &to,
                        const SDL_Rect &from)
{
    auto &dst = textures[destination.id].gpu;
    const auto &src = textures[source.id].gpu;
    if (!dst.data || !src.data || dst.fmt != GPU_RGBA8 || src.fmt != GPU_RGBA8 || to.x < 0 ||
        to.y < 0 || from.x < 0 || from.y < 0 || to.x + to.w > dst.width ||
        to.y + to.h > dst.height || from.x + from.w > src.width || from.y + from.h > src.height)
    {
        return;
    }
    SyncTexture(destination.id);
    for (int y = 0; y < to.h; ++y)
    {
        for (int x = 0; x < to.w; ++x)
        {
            const int sx = from.x + x * from.w / to.w;
            const int sy = from.y + y * from.h / to.h;
            static_cast<u32 *>(dst.data)[TexelOffset(to.x + x, to.y + y, dst.width)] =
                static_cast<const u32 *>(src.data)[TexelOffset(sx, sy, src.width)];
        }
    }
    C3D_TexFlush(&dst);
}

bool Renderer::UploadDialogue(int y, const u32 *pixels)
{
    auto &dst = textures[bound].gpu;
    if (!dst.data || dst.fmt != GPU_RGBA8 || dst.width < 320 || y < 0 || y % 2 ||
        y + 16 > dst.height)
    {
        return false;
    }
    SyncTexture(bound);
    // PC text slots are 18 pixels apart. Copy intact 2x2 Morton blocks even
    // when the destination starts between 8-pixel tile boundaries.
    for (int row = 0; row < 16; row += 2)
    {
        for (int x = 0; x < 320; x += 2)
        {
            memcpy(static_cast<u32 *>(dst.data) + TexelOffset(x, y + row, dst.width),
                   pixels + TexelOffset(x, row, 320), 4 * sizeof(u32));
        }
    }
    TouhouCtr::FlushRgba8Rows(dst, y, 16);
    return true;
}

void Renderer::SetTextureSubImage(i32 x, i32 y, i32 w, i32 h, const void *data)
{
    SyncTexture(bound);
    Upload(x, y, w, h, data);
}
void Renderer::Upload(int x, int y, int w, int h, const void *pixels)
{
    auto &t = textures[bound];
    if (!pixels || !t.gpu.data || x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > int(t.width) ||
        y + h > int(t.height))
    {
        return;
    }
    if (t.gpu.fmt == GPU_RGBA4)
    {
        auto *dest = static_cast<u16 *>(t.gpu.data);
        auto *src = static_cast<const u8 *>(pixels);
        for (int row = 0; row < h; ++row)
        {
            for (int col = 0; col < w; ++col)
            {
                dest[TexelOffset(x + col, y + row, t.gpu.width)] =
                    ((src[0] >> 4) << 12) | ((src[1] >> 4) << 8) | ((src[2] >> 4) << 4) |
                    (src[3] >> 4);
                src += 4;
            }
        }
        TouhouCtr::FlushTextureRows(t.gpu, y, h, 2);
        return;
    }
    TouhouCtr::WriteRgba8Rect(t.gpu, x, y, w, h, static_cast<const u8 *>(pixels));
}
void Renderer::ReadPixels(i32 x, i32 y, i32 w, i32 h, void *pixels)
{
    TouhouCtr::Profiler::Scope timing(TouhouCtr::Profiler::Metric::Readback);
    if (!frames.CanRender())
        return;
    const bool resume = frames.IsOpen();
    FlushClear();
    frames.Submit();
    if (!frames.Begin())
        return;
    GSPGPU_InvalidateDataCache(scene.data, scene.size);
    auto *src = static_cast<u32 *>(scene.data);
    auto *dest = static_cast<u32 *>(pixels);
    // Use the same rounded viewport origin as composition. At 240/448 scale,
    // rounding after adding the first pixel centre samples a row outside it.
    const int originX = std::lround(x * worldScale);
    // Display crops the render target from its top row. Sample that same
    // rectangle in top-to-bottom order for the capture texture and its tiles.
    const int originY = scene.height - std::lround((480 - y - h) * worldScale) - std::lround(h * worldScale);
    for (int j = 0; j < h; ++j)
    {
        const int sy = originY + int((j + .5f) * worldScale);
        for (int i = 0; i < w; ++i)
        {
            u32 pixel = 0;
            if (unsigned(x + i) < 640 && unsigned(y + j) < 480)
            {
                const int sx = originX + int((i + .5f) * worldScale);
                pixel = TouhouCtr::TexelToRgba(src[TexelOffset(sx, sy, scene.width)]);
                if (gameplayUi)
                    pixel = TouhouCtr::CompositeOverlay(
                        pixel, src[TexelOffset(UiLeft + x + i, scene.height - 480 + y + j, scene.width)]);
            }
            *dest++ = pixel;
        }
    }
    FlushClear();
    frames.Submit();
    if (resume)
    {
        BeginFrame();
    }
}
} // namespace Ctr
