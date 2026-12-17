#include "AssetRoot.hpp"
#include "AnmManager.hpp"
#include "GameplayHud.hpp"
#include "Renderer.hpp"
#include "PackedSprite.hpp"
#include "EnemyManager.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "Menu.hpp"
#include "ResultScreen.hpp"
#include <algorithm>
#include <cmath>

namespace Ctr::Hud
{
namespace
{
// TH20 front.anm 374-377: 38 segments, radius 112, width 8, borders 108/116.
// Use the same half-size ring as TH06. Keep the 10-frame entrance and 20-frame exit.
constexpr int Segments = 38;
constexpr float Tau = 6.28318530718f;
Float2 unit[Segments + 1];
PackedSprite artwork;
Vertex vertices[4 * (Segments * 4 + 4)];
unsigned count;
u32 tint;
const Enemy *actor = nullptr;
Renderer::Ring rings[3]{};
unsigned centerCount = 0;
bool sharedHealth = false;
float opacity = 0, health = 0, marker = -1;

Float2 At(float fraction)
{
    const float scaled = std::clamp(fraction, 0.f, 1.f) * Segments;
    const int index = std::min(Segments, int(scaled));
    if (index == Segments || scaled == index)
        return unit[index];
    const float angle = -Tau * fraction - Tau * .25f;
    return {std::cos(angle), std::sin(angle)};
}
void Quad(const Float2 *points, float x0, float y0, float x1, float y1)
{

    for (int i = 0; i < 4; i++)
    {
        auto &v = vertices[count++];
        v.position = ZunVec3(points[i].x, points[i].y, .495f);
        v.diffuse.color = tint;
        v.textureUV = Float2((i & 1 ? x1 : x0) / 32.f, (i >= 2 ? y1 : y0) / 32.f);
    }

}
void Arc(float radius, float width, float fraction, float x0, float x1)
{
    const float end = std::clamp(fraction, 0.f, 1.f) * Segments;
    for (int segment = 0; segment < int(std::ceil(end)); segment++)
    {
        const auto &a = unit[segment];
        const auto b = end >= segment + 1 ? unit[segment + 1] : At(fraction);
        const float inner = radius - width * .5f, outer = radius + width * .5f;
        Float2 points[] = {{a.x * inner, a.y * inner},
                            {a.x * outer, a.y * outer},
                            {b.x * inner, b.y * inner},
                            {b.x * outer, b.y * outer}};
        Quad(points, x0, .5f, x1, 31.5f);
    }
}
void PhaseMarker()
{
    if (marker <= 0 || marker >= 1)
        return;
    const auto radial = At(marker);
    const Float2 tangent{-radial.y, radial.x};
    Float2 points[4];
    for (int i = 0; i < 4; i++)
    {
        const float r = i >= 2 ? 59.f : 53.f, t = i & 1 ? 1.5f : -1.5f;
        points[i] = {radial.x * r + tangent.x * t, radial.y * r + tangent.y * t};
    }
    Quad(points, 20.5f, .5f, 25.5f, 11.5f);
}
}

bool Initialize()
{
    for (int i = 0; i <= Segments; ++i)
    {
        const float angle = -Tau * i / Segments - Tau * .25f;
        unit[i] = {std::cos(angle), std::sin(angle)};
    }
    return artwork.Load(TH07_ASSET_ROOT "boss-lifebar.bin");
}

void Shutdown()
{
    artwork.Clear();
}

void ResetBar()
{
    actor = nullptr;
    centerCount = 0;
    sharedHealth = false;
    opacity = health = 0;
}

void UpdateBar()
{
    const Enemy *next = nullptr;
    if (g_Gui.bossPresent && !g_Gui.HasCurrentMsgIdx() && !g_Gui.impl->finishedStage)
    {
        for (const auto *boss : g_EnemyManager.bosses)
        {
            if (boss && boss->active && boss->isBoss && boss->maxLife > 0)
            {
                next = boss;
                break;
            }
        }
    }
    if (next)
    {
        if (next != actor)
        {
            health = 0;
            actor = next;
        }
        // The Prismriver controller owns HP in slot 0. Slots 1-3 are the sisters,
        // and slots 4-6 are their instruments. The midboss uses slot 0 directly.
        sharedHealth = g_GameManager.currentStage == STAGE4 && next == g_EnemyManager.bosses[0] &&
                       next->hasNoCollision && g_EnemyManager.bosses[1];
        if (!sharedHealth)
        {
            rings[0] = {{32 + next->pos.x, 16 + next->pos.y}, 255};
            centerCount = 1;
        }
        const float target = std::clamp(float(next->life) / next->maxLife, 0.f, 1.f);
        health = std::clamp(target, health - .04f, health + .1f);
        marker = -1;
        for (const int threshold : next->lifeCallbackThreshold)
        {
            if (threshold > 0 && threshold < next->life)
            {
                marker = std::max(marker, float(threshold) / next->maxLife);
            }
        }
    }
    opacity = std::clamp(opacity + (next ? .1f : -.05f), 0.f, 1.f);
    if (!opacity)
    {
        actor = nullptr;
    }
    if (!next)
        sharedHealth = false;
}

static bool VisibleSister(const Enemy *sister)
{
    return sister && sister->active && !sister->invisibleOnBomb && !(sister->trailFlags & 16) &&
           sister->primaryVm.visible && sister->primaryVm.color.bytes.a;
}

unsigned VisiblePrismriverSisters()
{
    // Slot zero controls the fight. Slots four through six are instruments.
    // Inactive performers can still animate at x=-128, x=512 or y=-48.
    unsigned mask = 0;
    for (int slot = 1; slot <= 3; ++slot)
    {
        const auto *sister = g_EnemyManager.bosses[slot];
        if (!VisibleSister(sister))
            continue;
        const auto &vm = sister->primaryVm;
        if (!vm.active || !vm.sprite || (vm.useColor2 && !vm.color2.bytes.a))
            continue;
        const auto center = sister->pos + vm.offset;
        const float width = std::abs(vm.scale.x * vm.sprite->widthPx);
        const float height = std::abs(vm.scale.y * vm.sprite->heightPx);
        if (width && height && g_GameManager.IsInBounds(center.x, center.y, width, height))
            mask |= 1u << (slot - 1);
    }
    return mask;
}

void DrawBossBar(Renderer &renderer)
{
    if (!settings.modern || !opacity || g_Supervisor.curState != SUPERVISOR_STATE_GAMEMANAGER ||
        !g_Gui.impl || g_Gui.impl->finishedStage || g_Gui.HasCurrentMsgIdx() ||
        g_GameManager.isInPauseMenu || g_GameManager.isInRetryMenu)
    {
        return;
    }
    if (sharedHealth)
    {
        // Read after enemy rendering so the ring includes interpolation and sprite bobbing.
        centerCount = 0;
        for (int slot = 1; slot <= 3; ++slot)
        {
            const Enemy *sister = g_EnemyManager.bosses[slot];
            if (!VisibleSister(sister))
                continue;
            const auto &vm = sister->primaryVm;
            const auto previous = vm.prevUseColor2 ? vm.prevColor2 : vm.prevColor;
            const auto current = vm.useColor2 ? vm.color2 : vm.color;
            const auto alpha = ZunColor::Lerp(previous, current, g_RenderAlpha).bytes.a;
            rings[centerCount++] = {{vm.pos.x, vm.pos.y}, alpha};
        }
    }
    if (!centerCount)
        return;

    // All rings share one local mesh. Motion alone only changes the translation.
    static float lastHealth, lastMarker;
    static u32 lastAlpha;
    const u32 alpha = u32(opacity * 255) << 24;
    if (!count || health != lastHealth || marker != lastMarker || alpha != lastAlpha)
    {
        lastHealth = health;
        lastMarker = marker;
        lastAlpha = alpha;
        count = 0;
        tint = alpha;
        Arc(56, 4, health, 3.5f, 6.5f);
        tint |= 0xffffff;
        Arc(54, 1, 1, 12.5f, 15.5f);
        Arc(58, 1, 1, 12.5f, 15.5f);
        Arc(56, 4, health, .5f, 7.5f);
        PhaseMarker();
    }
    renderer.DrawRings(artwork.texture, vertices, count, rings, centerCount);
}
}

namespace Ctr
{
void Renderer::DrawRings(C3D_Tex &texture, const Vertex *vertices, unsigned count,
                         const Ring *rings, unsigned ringCount)
{
    if (!frames.IsOpen() || !gameplayUi)
        return;
    const unsigned total = count * ringCount;
    Vertex *const first = pipeline.Reserve(total);
    if (!first)
        return;
    g_AnmManager->Flush();
    // Use the full PC projection but clip the ring to the playfield.
    const auto saved = viewport;
    SetViewport({0, 0, 640, 480, 0, 1});
    Apply(true, false);
    SetViewport(saved);
    C3D_SetScissor(GPU_SCISSOR_NORMAL, UiLeft + 32, 16, UiLeft + 416, 464);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uv, 1, 0, 0, 0);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, uv + 1, 0, -1, 0, 1);
    C3D_TexBind(0, &texture);
    auto *env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR);
    C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    Vertex *out = first;
    for (unsigned ring = 0; ring < ringCount; ++ring)
    {
        const auto center = rings[ring].center;
        for (unsigned i = 0; i < count; ++i)
        {
            Vertex vertex = vertices[i];
            vertex.position.x += center.x;
            vertex.position.y += center.y;
            if (rings[ring].alpha != 255)
                vertex.diffuse.bytes.a = ZunColor::Multiply(vertex.diffuse.bytes.a, rings[ring].alpha);
            *out++ = vertex;
        }
    }
    FlushClear();
    pipeline.quads.Draw(unsigned(first - pipeline.Arena()), total / 4);
    // The ring sets citro3d state directly.
    pipeline.state.Invalidate();
    dirty = uvDirty = true;
    textureValid = false;
    AfterDraw();
}
}
