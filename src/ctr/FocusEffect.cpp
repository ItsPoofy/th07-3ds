#include "AssetRoot.hpp"
#include "PackedSprite.hpp"
#include "FocusEffect.hpp"
#include "GameWindow.hpp"
#include "Gui.hpp"
#include "Menu.hpp"
#include "Player.hpp"
#include "Supervisor.hpp"
#include <algorithm>
#include <citro2d.h>
#include <cmath>
#include <cstdio>

namespace Ctr::FocusEffect
{
namespace
{
PackedSprite ring, dot;
float frames = 0;
float opacity = 0;
float veil = 1;

bool Available()
{
    return settings.hitbox && (!g_Gui.impl || !g_Gui.impl->finishedStage) &&
           (g_Player.playerState == PLAYER_STATE_ALIVE ||
            g_Player.playerState == PLAYER_STATE_INVULNERABLE ||
            g_Player.playerState == PLAYER_STATE_BORDER);
}
}

bool Initialize()
{
    return ring.Load(TH07_ASSET_ROOT "focus-th20.bin", 64, 64) && dot.Load(TH07_ASSET_ROOT "focus-dot.bin", 14, 16);
}

void Shutdown()
{
    ring.Clear();
    dot.Clear();
}

void Reset()
{
    opacity = 0;
    frames = 0;
    veil = 1;
}

void Veil(unsigned color)
{
    veil *= (255 - (color >> 24)) / 255.f;
}

float TakeVeil()
{
    const float shown = veil;
    veil = 1;
    return shown;
}

void Update()
{
    if (!Available())
    {
        Reset();
        return;
    }
    const float elapsed = g_Supervisor.effectiveFramerateMultiplier;
    opacity = std::clamp(opacity + (g_Player.isFocus ? elapsed : -elapsed) / 10.f, 0.f, 1.f);
    frames = opacity > 0 ? frames + elapsed : 0;
}

void Draw(float left, float top, float scale)
{
    const float shown = TakeVeil();
    if (opacity <= 0 || shown <= 0 || !Available())
    {
        return;
    }
    const auto pos = g_Player.prevPos.Lerp(g_Player.pos, g_RenderAlpha);
    const float x = left + pos.x * scale;
    const float y = top + pos.y * scale;
    const unsigned alpha = unsigned(255 * shown * opacity * opacity * (3 - 2 * opacity));
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, alpha), 0);
    C2D_Flush();
    C2D_SetTintMode(C2D_TintSolid);
    // The top framebuffer is rotated relative to the playfield.
    C3D_SetScissor(GPU_SCISSOR_NORMAL, unsigned(std::max(0.f, 240 - top - 448 * scale)),
                   unsigned(std::floor(400 - left - 384 * scale)), unsigned(std::ceil(240 - top)),
                   unsigned(std::ceil(400 - left)));
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ONE, GPU_ONE);
    for (float speed : {-0.0423598811f, 0.0323598795f})
    {
        const float angle = std::fmod(frames * speed, 6.2831853f);
        C2D_DrawImageAtRotated({&ring.texture, &ring.sub}, x, y, 0, angle, &tint, scale, scale);
    }
    C2D_Flush();
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
                   GPU_ONE, GPU_ZERO);
    C2D_DrawImageAtRotated({&dot.texture, &dot.sub}, x, y, 0, 0, &tint, scale, scale);
    C2D_Flush();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C2D_SetTintMode(C2D_TintMult);
}
}
