#include <touhou_ctr/AffineQuad.hpp>
#include "Renderer.hpp"
#include "AnmIdx.hpp"
#include "AnmManager.hpp"
#include "Display.hpp"
#include "Menu.hpp"
#include <cmath>
#include <cstdio>
#include "GameplayHud.hpp"
#include "Supervisor.hpp"
#include "Diagnostics.hpp"
#include <touhou_ctr/SceneRaster.hpp>
#include <touhou_ctr/VramTexture.hpp>
#include <touhou_ctr/sprite_shader.hpp>
#include <algorithm>
#include <memory>

ZunGraphics *CreateRenderer()
{
    auto renderer = std::make_unique<Ctr::Renderer>();
    if (!renderer->Init())
    {
        return nullptr;
    }
    return renderer.release();
}

namespace Ctr
{
bool Renderer::Init()
{
    gfxInitDefault();
    if (!C3D_Init(2 * 1024 * 1024))
    {
        gfxExit();
        return false;
    }
    initialized = true;
    frames.Attach(pipeline.state);
    if (!InitDisplay() || !C3D_TexInitVRAM(&scene, 1024, 512, GPU_RGBA8))
    {
        return false;
    }
    C3D_TexSetFilter(&scene, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&scene, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    // The PC game renders with a 16-bit depth buffer.
    target = C3D_RenderTargetCreateFromTex(&scene, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
    if (!target || !pipeline.Initialize(touhou_ctr_sprite_shader, sizeof(touhou_ctr_sprite_shader), Capacity, 832 * 4))
    {
        return false;
    }
    clip = pipeline.ClipLocation();
    uv = pipeline.TextureLocation();
    eyeFog = std::make_unique<TouhouCtr::LinearEyeFog>();
    if (!eyeFog->Initialize(pipeline.UniformLocation("eyeFogRow")))
        return false;
    for (auto &m : matrices)
    {
        m.Identity();
    }
    TouhouCtr::Log::Startup("Citro3D ready");
    return true;
}

bool Renderer::TakeResume()
{
    if (!frames.TakeResume())
        return false;
    dirty = uvDirty = fogDirty = true;
    textureValid = false;
    return true;
}

void Renderer::Exit()
{
    if (!initialized)
    {
        return;
    }
    PrepareForExit();
    ShutdownDisplay();
    for (auto &t : textures)
    {
        if (t.gpu.data)
        {
            C3D_TexDelete(&t.gpu);
        }
    }
    if (target)
    {
        C3D_RenderTargetDelete(target);
    }
    if (scene.data)
    {
        C3D_TexDelete(&scene);
    }
    // Release the fog texture while citro3d is still initialized.
    eyeFog.reset();
    pipeline.Shutdown();
    C3D_Fini();
    gfxExit();
    initialized = false;
}

// The most sampled textures during spell cards, most sampled first. Each moves
// to VRAM while space remains. Stage 4's boss fight samples its third
// background sheet most, so it goes before the larger stage sheets.
const int Renderer::HotTextures[11] = {ANM_FILE_BULLETS_0,  ANM_FILE_BULLETS_1,  ANM_FILE_BULLETS_2,
                                       ANM_FILE_BULLETS_3,  ANM_FILE_ASCII_0,    ANM_FILE_STAGE4_BG3,
                                       ANM_FILE_STAGE_BG,   ANM_FILE_STAGE4_BG2, ANM_FILE_STAGE4_BG4,
                                       ANM_FILE_STAGE4_BG5, ANM_FILE_PLAYER};

void Renderer::BeginFrame()
{
    if (frames.IsOpen())
    {
        return;
    }
    const bool begun = frames.Begin();
    if (!begun)
    {
        return;
    }
    // FrameBegin has drained the previous segment's reads.
    ++segment;
    if (promoteTextures && g_AnmManager)
    {
        promoteTextures = false;
        for (const int file : HotTextures)
        {
            const unsigned id = g_AnmManager->textures[file].id;
            // The queued upload uses the destination even before its first draw.
            if (id && TouhouCtr::MoveTextureToVram(frames, textures[id].gpu))
                textures[id].lastSampled = segment;
        }
    }
    TouhouCtr::stereo.Begin();
    pipeline.ResetArena();
    pendingBits = 0;
    wideMenu = clipResult = false;
    dirty = true;
    textureValid = false;
    fogDirty = true;
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    C3D_FrameDrawOn(target);
    // FrameBegin follows screen composition, which changes citro3d state directly.
    pipeline.Bind();
    eyeFogBound = false;
    C3D_DepthMap(true, 1, 1);
}
void Renderer::EndFrame()
{
    if (g_AnmManager)
    {
        g_AnmManager->Flush();
    }
}
void Renderer::SwapBuffers()
{
    if (!frames.IsOpen() || !frames.CanRender())
    {
        return;
    }
    FlushClear();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    ApplyFog(true);
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    C3D_DepthMap(true, -1, 0);
    if (frames.ShouldKickBeforeComposition())
        KickRecorded();
    {
        TouhouCtr::Profiler::Scope timing(TouhouCtr::Profiler::Metric::Compose);
        ScreenBatch screen(pipeline);
        Compose(scene, *this);
        TouhouCtr::Profiler::SectionScope flushTiming(Diagnostics::Section::ComposeFlush);
        Ctr::ScreenBatch::Flush();
    }
    if (!frames.SubmitDisplay(pipeline))
        return;
    // Pace once per presentation, before the next HID scan and simulation tick.
    {
        TouhouCtr::Profiler::Scope wait(TouhouCtr::Profiler::Metric::GpuWait);
        frames.Pace();
    }
}
void Renderer::BeginScene(bool game)
{
    gameplay = game;
    gameplayUi = false;
    worldScale = !game ? 1.f : settings.mode == Original ? .5f : 240.f / 448.f;
    grid = {worldScale, 1 / worldScale};
    dirty = true;
}

void Renderer::BeginGameplayUi()
{
    if (!gameplay || gameplayUi || !frames.IsOpen())
        return;
    g_AnmManager->Flush();
    FlushClear();
    // A coloured stage clear also fills the reserved UI area. Clear just that
    // rectangle before the first popup, without disturbing the world or depth.
    Vertex *const clear = needsUiClear ? pipeline.Reserve(4) : nullptr;
    if (clear)
    {
        pipeline.state.SetTexture(nullptr);
        textureValid = false;
        C3D_SetViewport(UiLeft, 0, 640, 480);
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
        C3D_AlphaTest(false, GPU_ALWAYS, 0);
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        ApplyFog(true);
        for (int i = 0; i < 4; ++i)
        {
            C3D_FVUnifSet(GPU_VERTEX_SHADER, clip + i, i == 0, i == 1, i == 2, i == 3);
            clear[i] = {ZunVec3(i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, 0), {}, {0}};
        }
        auto *env = C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
        pipeline.quads.DrawArrays(GPU_TRIANGLE_STRIP, unsigned(clear - pipeline.Arena()), 4);
        pipeline.state.Invalidate();
    }
    gameplayUi = true;
    grid = {1, 1};
    dirty = true;
}

void Renderer::Clear(u32 bits)
{
    BeginFrame();
    if (!frames.IsOpen())
    {
        return;
    }
    const auto c = clearColor.bytes;
    u32 rgba = (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a;
    if (gameplay && !gameplayUi && (bits & CLEAR_COLOR_BUFFER))
    {
        // World RGB is copied directly. A black clear can initialize both layers.
        rgba &= 0xffffff00;
        needsUiClear = rgba != 0;
    }
    // Both clears fill the whole target, so a later clear replaces the buffers
    // it covers. The game clears twice before each stage frame.
    if (bits & CLEAR_COLOR_BUFFER)
        pendingColor = rgba;
    if (bits & CLEAR_DEPTH_BUFFER)
        pendingDepth = u32(clearDepth * 0xffffff);
    pendingBits |= bits;
}
void Renderer::FlushClear()
{
    if (!pendingBits)
        return;
    if (pipeline.Used())
    {
        // A running queue starts each split at once, so its data must be in memory.
        if (frames.Kicked())
            pipeline.FlushArena();
        C3D_FrameSplit(frames.Kicked() ? GX_CMDLIST_FLUSH : 0);
        frames.NoteSplit();
    }
    C3D_RenderTargetClear(target, (C3D_ClearBits)pendingBits, pendingColor, pendingDepth);
    if (auto *other = TouhouCtr::stereo.World(); other && gameplay && !gameplayUi)
    {
        C3D_RenderTargetClear(other, (C3D_ClearBits)pendingBits, pendingColor, pendingDepth);
        frames.NoteEntry();
    }
    pendingBits = 0;
    frames.NoteEntry();
}
void Renderer::SetViewport(const ZunViewport &v)
{
    if (memcmp(&viewport, &v, sizeof(v)))
    {
        viewport = v;
        dirty = true;
    }
}
void Renderer::SetTransformMatrix(TransformMatrix index, const ZunMatrix &m)
{
    if (!memcmp(&matrices[index], &m, sizeof(m)))
    {
        return;
    }
    matrices[index] = m;
    if (index == MATRIX_TEXTURE)
    {
        uvDirty = true;
        return;
    }
    if (index == MATRIX_MODEL)
        return; // Applied to each 3D vertex before submission.
    dirty = true;
    if (index == MATRIX_VIEW)
        fogDirty = true;
}
void Renderer::ApplyFog(bool screen)
{
    // The original enables D3DFOG_LINEAR vertex fog, not table fog.
    pipeline.state.SetFog(false);
    const bool active = enabled[CAPS_FOG] && !screen && farFog > nearFog;
    if (!active)
    {
        if (eyeFogBound)
        {
            eyeFog->Unbind();
            eyeFogBound = false;
        }
        return;
    }
    if (!eyeFogBound || fogDirty)
    {
        // World vertices already have their model transforms applied on CPU.
        // D3D uses row vectors, so view column 2 is the eye-space Z row.
        const auto &view = matrices[MATRIX_VIEW].m;
        const auto eyeZ = FVec4_New(view[0][2], view[1][2], view[2][2], view[3][2]);
        eyeFog->Bind(eyeZ, nearFog, farFog,
                     TouhouCtr::Rgba(fogColor.bytes.r, fogColor.bytes.g, fogColor.bytes.b, 0));
        eyeFogBound = true;
        fogDirty = false;
    }
}
void Renderer::Apply(bool screen, bool textured)
{
    FlushClear();
    const bool screenChanged = screen != lastScreen;
    const bool transformChanged = dirty || screenChanged ||
                                  (clipResult && textured != (appliedTexture != 0));
    if (transformChanged)
    {
        // Place the original 640px UI at the centre of the 800px backdrop.
        auto v = viewport;
        if (wideMenu)
        {
            if (!(clipResult && textured) && screen && v.x == 0 && v.width == 640)
                v.width = 800;
            else
                v.x += 80;
        }
        const float scale = gameplayUi ? 1.f : worldScale;
        const auto x = TouhouCtr::RasterizeAxis(v.x, v.width, scale, 1);
        const auto y = TouhouCtr::RasterizeAxis(480 - v.y - v.height, v.height, scale, 1);
        const int left = x.origin + (gameplayUi ? UiLeft : 0);
        pipeline.state.SetViewport(left, y.origin, x.extent, y.extent);
        pipeline.state.SetScissor(left, y.origin, left + x.extent, y.origin + y.extent);
        ZunMatrix m;
        if (screen)
        {
            m.Identity();
            m.m[0][0] = 2.f / v.width;
            m.m[1][1] = -2.f / v.height;
            m.m[3][0] = -1.f + ((wideMenu ? 80.f : 0.f) - v.x) * m.m[0][0];
            m.m[3][1] = 1.f - v.y * m.m[1][1];
        }
        else
        {
            m = matrices[MATRIX_VIEW] * matrices[MATRIX_PROJECTION];
        }
        // Preserve fractional placement when rounding the native viewport.
        pipeline.SetClip(m.m, x, y, true, [](float z, float w) { return (z - w) * 0.5f; });
        dirty = false;
        lastScreen = screen;
    }
    auto &tex = textures[bound];
    textured = textured && bound && tex.gpu.data;
    const unsigned textureId = textured ? bound : 0;
    const bool textureChanged = !textureValid || appliedTexture != textureId;
    if (textured && (textureChanged || screenChanged || uvDirty))
    {
        tex.lastSampled = segment;
        const float sx = float(tex.width) / tex.gpu.width, sy = float(tex.height) / tex.gpu.height;
        const auto &t = matrices[MATRIX_TEXTURE].m;
        if (screen)
        {
            pipeline.state.SetTextureRows(uv, FVec4_New(sx, 0, 0, 0), FVec4_New(0, -sy, 0, 1));
        }
        else
        {
            pipeline.state.SetTextureRows(uv, FVec4_New(t[0][0] * sx, t[1][0] * sx, t[2][0] * sx, 0),
                                 FVec4_New(-t[0][1] * sy, -t[1][1] * sy, -t[2][1] * sy, 1));
        }
        uvDirty = false;
    }
    textureBound = false;
    if (textureChanged)
    {
        textureBound = pipeline.state.SetTexture(textured ? &tex.gpu : nullptr);
        appliedTexture = textureId;
        textureValid = true;
    }
    ApplyFog(screen);
    const auto c = factor.bytes;
    const auto arg = argument == TEX_ARG_DIFFUSE ? GPU_PRIMARY_COLOR : GPU_CONSTANT;
    const auto stage = [&](ColorOp op) {
        op = textured ? op : COLOR_OP_DISABLE;
        return std::pair{op == COLOR_OP_DISABLE ? arg : GPU_TEXTURE0,
                         op == COLOR_OP_ADD        ? GPU_ADD
                         : op == COLOR_OP_MODULATE ? GPU_MODULATE
                                                   : GPU_REPLACE};
    };
    const auto [rgbSource, rgbFunction] = stage(ops[0]);
    const auto [alphaSource, alphaFunction] = stage(ops[1]);
    pipeline.state.SetCombiner({rgbSource, arg, alphaSource, arg, rgbFunction, alphaFunction,
                       argument == TEX_ARG_TEXTURE ? 0xffffffff : TouhouCtr::Rgba(c.r, c.g, c.b, c.a)});
    pipeline.state.SetAlphaTest(enabled[CAPS_ALPHA_TEST], GPU_GEQUAL, alpha);
    pipeline.state.SetDepthTest(enabled[CAPS_DEPTH_TEST],
                       depthFunc == DEPTH_FUNC_ALWAYS ? GPU_ALWAYS : GPU_LEQUAL,
                       depthWrite && enabled[CAPS_DEPTH_TEST] ? GPU_WRITE_ALL : GPU_WRITE_COLOR);
    auto src = enabled[CAPS_BLEND] && source == BLEND_ALPHA ? GPU_SRC_ALPHA : GPU_ONE;
    auto dst = GPU_ZERO;
    if (enabled[CAPS_BLEND] && destination != BLEND_NONE)
    {
        dst = destination == BLEND_ONE ? GPU_ONE : GPU_ONE_MINUS_SRC_ALPHA;
    }
    // Accumulate coverage independently. Additive effects contribute light only.
    const auto alphaSrc = gameplayUi ? (dst == GPU_ONE ? GPU_ZERO : GPU_ONE) : src;
    pipeline.state.SetBlend(src, dst, alphaSrc, dst);
}
void Renderer::DrawQuads(u32 count)
{
    if (!frames.IsOpen() || !count)
    {
        return;
    }
    Apply(true, true);
    auto submit = [&] { pipeline.quads.Draw(batchStart, count); };
    if (gameplay && !gameplayUi)
        TouhouCtr::stereo.Submit(target, clip, 0, viewport.width * worldScale * .5f, submit);
    else
        submit();
    TouhouCtr::Profiler::CountDraw(count * 4, textureBound);
    AfterDraw();
}
void Renderer::FlushStageQuads()
{
    if (!stageCount)
        return;
    auto submit = [&] { pipeline.quads.Draw(stageFirst, stageCount); };
    if (gameplay && !gameplayUi)
        TouhouCtr::stereo.Submit(target, clip, 30, viewport.width * worldScale * .5f, submit);
    else
        submit();
    TouhouCtr::Profiler::CountDraw(stageCount * 4, textureBound);
    stageCount = 0;
    stageVm = nullptr;
    AfterDraw();
}

bool Renderer::RepeatStageQuad(const AnmVm *vm, const Float2 &offset)
{
    // Stage instances of the same STD quad differ only in translation.
    // Billboard draws and layer boundaries close the current batch.
    if (stageVm != vm || (!vm->skipTransform && (vm->updateScale || vm->updateRotation)))
        return false;

    auto &translation = matrices[MATRIX_MODEL].m[3];
    translation[0] = (stageAnchor.x + vm->pos.x) + offset.x;
    translation[1] = (stageAnchor.y + vm->pos.y) + offset.y;
    translation[2] = vm->pos.z;
    DrawStageQuad(vm, stageAnchor);
    return true;
}

void Renderer::DrawStageQuad(const AnmVm *vm, const Float2 &anchorOffset)
{
    if (!frames.IsOpen())
        return;
    // Instances of one STD quad share the VM, material, camera and texture
    // transform throughout a layer. Only their model translations change.
    if (stageVm != vm)
        FlushStageQuads();
    auto *out = pipeline.Reserve(4);
    if (!out)
        return;
    auto &model = matrices[MATRIX_MODEL];
    if (!stageCount)
        affineStage = stageCorners.Prepare(g_Quad3DFallback, model.m);
    if (affineStage)
        stageCorners.Write(out, g_Quad3DFallback, model.m[3]);
    else
        TouhouCtr::WriteProjectedVertices(out, g_Quad3DFallback, 4, model.m);
    if (!stageCount)
    {
        Apply(false, true);
        stageFirst = unsigned(out - pipeline.Arena());
        stageVm = vm;
        stageAnchor = anchorOffset;
    }
    ++stageCount;
}

void Renderer::DrawPrimitive(PrimitiveType type, i32 first, i32 count)
{
    DrawPrimitiveUP(type, count, g_Quad3DFallback + first, sizeof(VertexTex1DiffuseXyz));
}
void Renderer::DrawPrimitiveUP(PrimitiveType type, i32 count, const void *data, i32 stride)
{
    if (!frames.IsOpen() || count <= 0)
    {
        return;
    }
    const unsigned size = type == PRIM_TRIANGLES ? count * 3 : count + 2;
    auto *out = pipeline.Reserve(size);
    if (!out)
    {
        return;
    }
    const bool screen = stride != sizeof(VertexTex1DiffuseXyz);
    const bool textured = stride != sizeof(VertexDiffuseXyzrhw);
    if (!screen)
    {
        const auto *vertices = static_cast<const VertexTex1DiffuseXyz *>(data);
        auto &model = matrices[MATRIX_MODEL];
        TouhouCtr::WriteProjectedVertices(out, vertices, size, model.m);
    }
    else if (textured)
    {
        const auto *vertices = static_cast<const VertexTex1DiffuseXyzrhw *>(data);
        for (unsigned i = 0; i < size; ++i)
            out[i] = {vertices[i].pos, vertices[i].textureUV, vertices[i].diffuse};
    }
    else
    {
        const auto *vertices = static_cast<const VertexDiffuseXyzrhw *>(data);
        for (unsigned i = 0; i < size; ++i)
            out[i] = {vertices[i].pos, {}, vertices[i].diffuse};
    }
    // Fullscreen fades must also cover the side extensions.
    if (wideMenu && !textured && size == 4 && out[0].position.x == 0 && out[1].position.x >= 639 &&
        out[0].position.y == 0 && out[2].position.y >= 479)
    {
        out[0].position.x = out[2].position.x = -80;
        out[1].position.x = out[3].position.x = 720;
    }
    Apply(screen, textured);
    auto primitive = GPU_TRIANGLES;
    if (type == PRIM_TRIANGLE_STRIP)
    {
        primitive = GPU_TRIANGLE_STRIP;
    }
    if (type == PRIM_TRIANGLE_FAN)
    {
        primitive = GPU_TRIANGLE_FAN;
    }
    auto submit = [&] { pipeline.quads.DrawArrays(primitive, unsigned(out - pipeline.Arena()), size); };
    if (gameplay && !gameplayUi)
        TouhouCtr::stereo.Submit(target, clip, !screen && matrices[MATRIX_PROJECTION].m[3][2] < -30 ? 30 : 0,
                                 viewport.width * worldScale * .5f, submit);
    else
        submit();
    TouhouCtr::Profiler::CountDraw(size, textureBound);
    AfterDraw();
}

void Renderer::KickRecorded()
{
    if (!frames.CanStartEarly())
        return;
    FlushClear();
    frames.StartRecorded(pipeline);
}

void Renderer::KickPassDraws()
{
    // While profiling, each draw callback's geometry is its own command list.
    if (frames.IsOpen() && frames.HasUnstartedDraws() && frames.Queued() < 14)
        KickRecorded();
}

void Renderer::AfterDraw()
{
    frames.NoteDraw();
    if (frames.ShouldKick())
        KickRecorded();
}
} // namespace Ctr
