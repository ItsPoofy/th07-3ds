#pragma once
#include "AnmManager.hpp"
#include <3ds.h>
#include <touhou_ctr/ScreenTypes.hpp>
#include <deque>
#include <touhou_ctr/Danmaku.hpp>
#include <touhou_ctr/AffineQuad.hpp>
#include <touhou_ctr/LinearEyeFog.hpp>
#include <memory>
#include <touhou_ctr/FrameLifecycle.hpp>
#include <touhou_ctr/PixelMath.hpp>
#include <touhou_ctr/ScreenBatch.hpp>
#include <touhou_ctr/SpriteVertex.hpp>

namespace Ctr
{
using Vertex = TouhouCtr::BasicSpriteVertex<ZunVec3, Float2, ZunColor>;
static_assert(TouhouCtr::IsSpriteVertex<Vertex>());
using ScreenBatch = TouhouCtr::ScreenBatch<Vertex, true>;
struct Texture
{
    C3D_Tex gpu{};
    unsigned width{}, height{};
    bool used{};
    u64 lastSampled{};
};
class Renderer final : public ZunGraphics
{
    static constexpr unsigned Capacity = 49152;
    TouhouCtr::SpritePipeline<Vertex> pipeline;
    unsigned batchStart{};
    const AnmVm *stageVm = nullptr;
    Float2 stageAnchor{};
    TouhouCtr::StageCorners stageCorners;
    bool affineStage = false;
    unsigned stageFirst = 0;
    unsigned stageCount = 0;
    C3D_RenderTarget *target{};
    C3D_Tex scene{};
    int clip{}, uv{};
    bool initialized{}, dirty = true, lastScreen{};
    TouhouCtr::FrameLifecycle frames;
    // GX entries added since FrameBegin, and draws recorded since the last kick.
    void KickRecorded();
    // Issues the clear that Clear defers until the target is next used.
    void FlushClear();
    void AfterDraw();
    bool enabled[4]{};
    bool depthWrite = true;
    DepthFunc depthFunc = DEPTH_FUNC_ALWAYS;
    BlendMode source = BLEND_ALPHA, destination = BLEND_ALPHA;
    TextureArg argument = TEX_ARG_DIFFUSE;
    ColorOp ops[2]{};
    bool wideMenu = false, clipResult = false;
    bool gameplay = false, gameplayUi = false, needsUiClear = false;
    float worldScale = 1.f;
    TouhouCtr::PixelGrid<TouhouCtr::RoundHalfUp> grid{1, 1};
    ZunViewport viewport{0, 0, 640, 480, 0, 1};
    ZunMatrix matrices[4];
    ZunColor factor{0xffffffff}, clearColor{}, fogColor{};
    u8 alpha{};
    float clearDepth = 1, nearFog{}, farFog{};
    std::unique_ptr<TouhouCtr::LinearEyeFog> eyeFog;
    bool fogDirty = true, eyeFogBound = false;
    std::deque<Texture> textures{1};
    unsigned bound{};
    u64 segment = 1;
    u32 pendingBits = 0, pendingColor = 0, pendingDepth = 0;
    unsigned appliedTexture = 0;
    bool textureValid = false;
    // The latest Apply bound a different texture.
    bool textureBound = false;
    // Bullet sheets move to VRAM at the next frame begin, once loading has
    // finished and the GPU is idle.
    static const int HotTextures[11];
    // Moves the bound texture to VRAM at the next frame if it is a hot texture.
    void RequestPromotion();
    bool promoteTextures = false;
    bool uvDirty = true;

    void Apply(bool screen, bool textured);
    void ApplyFog(bool screen);
    void FinishTextureReads();
    void SyncTexture(unsigned id);
    void ReleaseTexture(unsigned id);
    void Upload(int x, int y, int width, int height, const void *data);

  public:
    void Finish() { frames.Finish(); }
    void PrepareForExit() { frames.PrepareForExit(); }
    bool PrepareForApplet() { return frames.PrepareForApplet(); }
    bool TakeResume();
    static constexpr int UiLeft = 384;
    void BeginScene(bool game);
    void BeginGameplayUi();
    float WorldScale() const { return worldScale; }
    // Pixel snapping for the layer being drawn.
    const auto &Grid() const { return grid; }
    void BeginWideMenu()
    {
        wideMenu = true;
        dirty = true;
    }
    void ClipResultForeground()
    {
        clipResult = true;
        dirty = true;
    }
    bool WideMenu() const { return wideMenu; }

    bool Init();
    struct Ring
    {
        Float2 center;
        u8 alpha;
    };
    void DrawRings(C3D_Tex &texture, const Vertex *vertices, unsigned count,
                   const Ring *rings, unsigned ringCount);
    C3D_Tex *PortraitTexture(GfxTextureHandle handle)
    {
        if (!handle.id || handle.id >= textures.size() || !textures[handle.id].gpu.data)
        {
            return nullptr;
        }
        auto &texture = textures[handle.id];
        texture.lastSampled = segment;
        return &texture.gpu;
    }
    ~Renderer() override
    {
        Exit();
    }
    void Exit() override;
    void BeginFrame() override;
    void EndFrame() override;
    void SetFogRange(float n, float f) override
    {
        if (n != nearFog || f != farFog)
        {
            fogDirty = true;
        }
        nearFog = n;
        farFog = f;
    }
    void SetFogColor(ZunColor color) override
    {
        if (color.color != fogColor.color)
            fogDirty = true;
        fogColor = color;
    }
    void SetColorOp(TextureOpComponent c, ColorOp op) override
    {
        ops[c] = op;
    }
    void SetTextureFactor(ZunColor color) override
    {
        factor = color;
    }
    void SetTextureArg(TextureArg arg) override
    {
        argument = arg;
    }
    void SetTransformMatrix(TransformMatrix index, const ZunMatrix &matrix) override;
    void SetTextureFilter() override;
    void GetViewport(ZunViewport &v) override
    {
        v = viewport;
    }
    void SetViewport(const ZunViewport &v) override;
    void Enable(Capabilities c) override
    {
        enabled[c] = true;
    }
    void Disable(Capabilities c) override
    {
        enabled[c] = false;
    }
    void SetBlendMode(BlendMode src, BlendMode dst) override
    {
        source = src;
        destination = dst;
    }
    void SetDepthMask(bool b) override
    {
        depthWrite = b;
    }
    void SetDepthFunc(DepthFunc f) override
    {
        depthFunc = f;
    }
    void SetClearDepth(float d) override
    {
        clearDepth = d;
    }
    void SetClearColor(ZunColor c) override
    {
        clearColor = c;
    }
    void SetAlphaTestRef(u8 ref) override
    {
        alpha = ref;
    }
    void Clear(u32 bits) override;
    GfxTextureHandle CreateTexture() override;
    void BindTexture(GfxTextureHandle handle) override
    {
        bound = handle.id;
    }
    void DeleteTexture(GfxTextureHandle handle) override;
    void SetTextureImage(u32 w, u32 h, PixelFormat fmt, PixelDataType type,
                         const void *data) override;
    void CopyName(GfxTextureHandle destination, GfxTextureHandle source,
                  const SDL_Rect &to, const SDL_Rect &from);
    bool UploadDialogue(int y, const u32 *pixels);
    void SetTextureSubImage(i32 x, i32 y, i32 w, i32 h, const void *data) override;
    void ReadPixels(i32 x, i32 y, i32 w, i32 h, void *pixels) override;
    // Starts the GPU on the draws of the callback that just ended.
    void KickPassDraws();
    void DrawPrimitive(PrimitiveType type, i32 first, i32 count) override;
    void DrawPrimitiveUP(PrimitiveType type, i32 count, const void *data, i32 stride) override;
    TouhouCtr::DanmakuRun<Vertex> BeginParticleRun()
    {
        if (!frames.IsOpen())
            return {};
        return {pipeline.Arena() + pipeline.Used(), (pipeline.Capacity() - pipeline.Used()) / 4};
    }

    void CommitParticleRun(TouhouCtr::DanmakuRun<Vertex> &run)
    {
        if (run.written)
        {
            ReserveQuad(run.written);
            g_AnmManager->spritesToDraw += run.written;
        }
        run = {};
    }

    // Defined here so AnmManager's per-sprite calls inline through this final class.
    Vertex *ReserveQuad(unsigned count = 1)
    {
        if (!frames.IsOpen())
            return nullptr;
        Vertex *out = pipeline.Reserve(4 * count);
        if (out && !g_AnmManager->spritesToDraw)
            batchStart = unsigned(out - pipeline.Arena());
        return out;
    }
    bool PushQuad(const VertexTex1DiffuseXyzrhw *v) override
    {
        Vertex *out = ReserveQuad();
        if (!out)
            return false;
        for (int i = 0; i < 4; i++)
            out[i] = {v[i].pos, v[i].textureUV, v[i].diffuse};
        return true;
    }
    void DrawQuads(u32 count) override;
    bool RepeatStageQuad(const AnmVm *vm, const Float2 &offset);
    void DrawStageQuad(const AnmVm *vm, const Float2 &anchorOffset);
    void FlushStageQuads();
    void SwapBuffers() override;
};
} // namespace Ctr
