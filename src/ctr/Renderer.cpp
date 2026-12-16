#include "Renderer.hpp"
#include "Display.hpp"
#include "Menu.hpp"
#include <cmath>
#include "GameplayHud.hpp"
#include "Supervisor.hpp"
#include <touhou_ctr/SceneRaster.hpp>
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
    if (!InitDisplay() || !C3D_TexInitVRAM(&scene, 1024, 512, GPU_RGBA8))
    {
        return false;
    }
    C3D_TexSetFilter(&scene, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&scene, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    target = C3D_RenderTargetCreateFromTex(&scene, GPU_TEXFACE_2D, 0, GPU_RB_DEPTH24);
    shader = DVLB_ParseFile((u32 *)touhou_ctr_sprite_shader, sizeof(touhou_ctr_sprite_shader));
    if (!target || !shader)
    {
        return false;
    }
    shaderProgramInit(&program);
    shaderProgramSetVsh(&program, &shader->DVLE[0]);
    clip = shaderInstanceGetUniformLocation(program.vertexShader, "clipRows");
    uv = shaderInstanceGetUniformLocation(program.vertexShader, "textureRows");
    arena = (Vertex *)linearAlloc(Capacity * sizeof(Vertex));
    if (!arena || !quads.Initialize(arena) || clip < 0 || uv < 0)
    {
        return false;
    }
    for (auto &m : matrices)
    {
        m.Identity();
    }
    Log("Citro3D ready");
    return true;
}
void Renderer::Exit()
{
    if (!initialized)
    {
        return;
    }
    Finish();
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
    if (shader)
    {
        shaderProgramFree(&program);
        DVLB_Free(shader);
    }
    quads.Shutdown();
    linearFree(arena);
    C3D_Fini();
    gfxExit();
    initialized = false;
}

void Renderer::BeginFrame()
{
    if (open)
    {
        return;
    }
    open = C3D_FrameBegin(0);
    if (!open)
    {
        return;
    }
    // FrameBegin has drained the previous segment's reads.
    ++segment;
    cursor = 0;
    wideMenu = clipResult = false;
    dirty = true;
    textureValid = false;
    // FrameBegin follows citro2d composition, which changes citro3d state directly.
    state.Invalidate();
    quads.Invalidate();
    fogDirty = true;
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    C3D_FrameDrawOn(target);
    C3D_BindProgram(&program);
    auto *a = C3D_GetAttrInfo();
    AttrInfo_Init(a);
    AttrInfo_AddLoader(a, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(a, 1, GPU_FLOAT, 2);
    AttrInfo_AddLoader(a, 2, GPU_UNSIGNED_BYTE, 4);
    C3D_CullFace(GPU_CULL_NONE);
    C3D_DepthMap(true, 1, 1);
    for (int i = 0; i < 6; ++i)
    {
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    }
}
void Renderer::EndFrame()
{
    if (g_AnmManager)
    {
        g_AnmManager->Flush();
    }
}
void Renderer::Finish()
{
    if (open)
    {
        C3D_FrameEnd(0);
        open = false;
    }
    // Wait for queued GPU reads before releasing resources. FrameSync only waits for VBlank.
    if (C3D_FrameBegin(0))
    {
        C3D_FrameEnd(0);
    }
}
void Renderer::SwapBuffers()
{
    if (!open)
    {
        return;
    }
    if (g_Supervisor.curState == g_Supervisor.wantedState)
    {
        Hud::DrawBossBar(*this);
    }
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    C3D_DepthMap(true, -1, 0);
    Compose(scene, *this);
    C2D_Flush();
    C3D_FrameEnd(0);
    open = false;
    // Pace once per presentation, before the next HID scan and simulation tick.
    C3D_FrameSync();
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
    if (!gameplay || gameplayUi || !open)
        return;
    g_AnmManager->Flush();
    // A coloured stage clear also fills the reserved UI area. Clear just that
    // rectangle before the first popup, without disturbing the world or depth.
    if (needsUiClear && cursor + 4 <= Capacity)
    {
        C3D_SetViewport(UiLeft, 0, 640, 480);
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
        C3D_AlphaTest(false, GPU_ALWAYS, 0);
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        ApplyFog(true);
        for (int i = 0; i < 4; ++i)
        {
            C3D_FVUnifSet(GPU_VERTEX_SHADER, clip + i, i == 0, i == 1, i == 2, i == 3);
            arena[cursor + i] = {ZunVec3(i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, 0), {}, {0}};
        }
        auto *env = C3D_GetTexEnv(0);
        C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
        quads.DrawArrays(GPU_TRIANGLE_STRIP, cursor, 4);
        cursor += 4;
        state.Invalidate();
    }
    gameplayUi = true;
    grid = {1, 1};
    dirty = true;
}

void Renderer::Clear(u32 bits)
{
    BeginFrame();
    if (!open)
    {
        return;
    }
    if (cursor)
    {
        C3D_FrameSplit(0);
    }
    const auto c = clearColor.bytes;
    u32 rgba = (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a;
    if (gameplay && !gameplayUi && (bits & CLEAR_COLOR_BUFFER))
    {
        // World RGB is copied directly. A black clear can initialize both layers.
        rgba &= 0xffffff00;
        needsUiClear = rgba != 0;
    }
    C3D_RenderTargetClear(target, (C3D_ClearBits)bits, rgba, u32(clearDepth * 0xffffff));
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
    dirty = true;
    if (index == MATRIX_PROJECTION)
    {
        fogDirty = true;
    }
}
void Renderer::ApplyFog(bool screen)
{
    const bool active = enabled[CAPS_FOG] && !screen && farFog > nearFog;
    state.SetFog(active);
    if (!active)
    {
        return;
    }
    if (fogDirty)
    {
        // The depth buffer covers the whole 0-1 range.
        const auto &p = matrices[MATRIX_PROJECTION].m;
        C3D_FogLutBind(&fogTables.For({p[2][2], p[2][3], p[3][2], p[3][3], 0, 1, nearFog, farFog}));
        fogDirty = false;
    }
    state.SetFogColor(C2D_Color32(fogColor.bytes.r, fogColor.bytes.g, fogColor.bytes.b, 0));
}
void Renderer::Apply(bool screen, bool textured)
{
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
        state.SetViewport(left, y.origin, x.extent, y.extent);
        state.SetScissor(left, y.origin, left + x.extent, y.origin + y.extent);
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
            m = matrices[MATRIX_MODEL] * matrices[MATRIX_VIEW] * matrices[MATRIX_PROJECTION];
        }
        // Preserve fractional placement when rounding the native viewport.
        for (auto &row : m.m)
        {
            row[0] = row[0] * x.clipScale + row[3] * x.clipOffset;
            row[1] = row[1] * y.clipScale + row[3] * y.clipOffset;
            row[2] = (row[2] - row[3]) * 0.5f;
        }
        for (int r = 0; r < 4; r++)
        {
            state.SetClipRow(clip, r, FVec4_New(m.m[0][r], m.m[1][r], m.m[2][r], m.m[3][r]));
        }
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
            state.SetTextureRows(uv, FVec4_New(sx, 0, 0, 0), FVec4_New(0, -sy, 0, 1));
        }
        else
        {
            state.SetTextureRows(uv, FVec4_New(t[0][0] * sx, t[1][0] * sx, t[2][0] * sx, 0),
                                 FVec4_New(-t[0][1] * sy, -t[1][1] * sy, -t[2][1] * sy, 1));
        }
        uvDirty = false;
    }
    if (textureChanged)
    {
        state.SetTexture(textured ? &tex.gpu : nullptr);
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
    state.SetCombiner({rgbSource, arg, alphaSource, arg, rgbFunction, alphaFunction,
                       argument == TEX_ARG_TEXTURE ? 0xffffffff : C2D_Color32(c.r, c.g, c.b, c.a)});
    state.SetAlphaTest(enabled[CAPS_ALPHA_TEST], GPU_GEQUAL, alpha);
    state.SetDepthTest(enabled[CAPS_DEPTH_TEST],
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
    state.SetBlend(src, dst, alphaSrc, dst);
}
bool Renderer::PushQuad(const VertexTex1DiffuseXyzrhw *v)
{
    if (!open || cursor + 4 > Capacity)
    {
        return false;
    }
    if (!g_AnmManager->spritesToDraw)
    {
        batchStart = cursor;
    }
    for (int i = 0; i < 4; i++)
    {
        arena[cursor++] = {v[i].pos, v[i].textureUV, v[i].diffuse};
    }
    return true;
}
void Renderer::DrawQuads(u32 count)
{
    if (!open || !count)
    {
        return;
    }
    Apply(true, true);
    quads.Draw(batchStart, count);
}
void Renderer::DrawPrimitive(PrimitiveType type, i32 first, i32 count)
{
    DrawPrimitiveUP(type, count, g_Quad3DFallback + first, sizeof(VertexTex1DiffuseXyz));
}
void Renderer::DrawPrimitiveUP(PrimitiveType type, i32 count, const void *data, i32 stride)
{
    if (!open || count <= 0)
    {
        return;
    }
    const unsigned size = type == PRIM_TRIANGLES ? count * 3 : count + 2;
    if (size > Capacity - cursor)
    {
        return;
    }
    auto *out = arena + cursor;
    const bool screen = stride != sizeof(VertexTex1DiffuseXyz);
    const bool textured = stride != sizeof(VertexDiffuseXyzrhw);
    for (unsigned i = 0; i < size; ++i)
    {
        if (!screen)
        {
            const auto &v = static_cast<const VertexTex1DiffuseXyz *>(data)[i];
            out[i] = {v.pos, v.textureUV, v.diffuse};
        }
        else if (textured)
        {
            const auto &v = static_cast<const VertexTex1DiffuseXyzrhw *>(data)[i];
            out[i] = {v.pos, v.textureUV, v.diffuse};
        }
        else
        {
            const auto &v = static_cast<const VertexDiffuseXyzrhw *>(data)[i];
            out[i] = {v.pos, {}, v.diffuse};
        }
    }
    // Fullscreen fades must also cover the side extensions.
    if (wideMenu && !textured && size == 4 && out[0].position.x == 0 && out[1].position.x >= 639 &&
        out[0].position.y == 0 && out[2].position.y >= 479)
    {
        out[0].position.x = out[2].position.x = -80;
        out[1].position.x = out[3].position.x = 720;
    }
    cursor += size;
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
    quads.DrawArrays(primitive, cursor - size, size);
}
} // namespace Ctr
