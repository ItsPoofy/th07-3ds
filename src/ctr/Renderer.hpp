#pragma once
#include "AnmManager.hpp"
#include <3ds.h>
#include <citro2d.h>
#include <deque>

namespace Ctr
{
struct Vertex
{
    ZunVec3 pos;
    Float2 uv;
    ZunColor diffuse;
};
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
    Vertex *arena{};
    u16 *indices{};
    unsigned cursor{}, batchStart{};
    C3D_RenderTarget *target{};
    C3D_Tex scene{};
    shaderProgram_s program{};
    DVLB_s *shader{};
    int clip{}, uv{};
    bool initialized{}, open{}, dirty = true, lastScreen{};
    bool enabled[4]{};
    bool depthWrite = true;
    DepthFunc depthFunc = DEPTH_FUNC_ALWAYS;
    BlendMode source = BLEND_ALPHA, destination = BLEND_ALPHA;
    TextureArg argument = TEX_ARG_DIFFUSE;
    ColorOp ops[2]{};
    bool wideMenu = false, clipResult = false;
    bool gameplay = false, gameplayUi = false, needsUiClear = false;
    float worldScale = 1.f;
    ZunViewport viewport{0, 0, 640, 480, 0, 1};
    ZunMatrix matrices[4];
    ZunColor factor{0xffffffff}, clearColor{}, fogColor{};
    u8 alpha{};
    float clearDepth = 1, nearFog{}, farFog{};
    C3D_FogLut fog{};
    bool fogDirty = true;
    std::deque<Texture> textures{1};
    unsigned bound{};
    u64 segment = 1;
    struct Pipeline
    {
        bool blend, alphaTest, depthTest, depthWrite;
        DepthFunc depthFunc;
        BlendMode source, destination;
        TextureArg argument;
        ColorOp rgb, alphaOp;
        u32 factor;
        u8 alphaRef;
        bool textured;

        bool operator==(const Pipeline &) const = default;
    };
    Pipeline applied{};
    bool pipelineValid = false;
    unsigned appliedTexture = 0;
    bool textureValid = false;
    bool fogActive = false;
    u32 appliedFogColor = 0;
    void Apply(bool screen, bool textured);
    void ApplyFog(bool screen);
    void Bind(const Vertex *start);
    void SyncTexture(unsigned id);
    void Upload(int x, int y, int width, int height, const void *data);

  public:
    void Finish();
    static constexpr int UiLeft = 384;
    void BeginScene(bool game);
    void BeginGameplayUi();
    float WorldScale() const { return worldScale; }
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
    void DrawRing(C3D_Tex &texture, const Vertex *vertices, unsigned count);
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
    RendererType GetType() override
    {
        return RENDERER_CITRO3D;
    }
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
    void DrawPrimitive(PrimitiveType type, i32 first, i32 count) override;
    void DrawPrimitiveUP(PrimitiveType type, i32 count, const void *data, i32 stride) override;
    bool PushQuad(const VertexTex1DiffuseXyzrhw *v) override;
    void DrawQuads(u32 count) override;
    void SwapBuffers() override;
};
} // namespace Ctr
