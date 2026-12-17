#include "GameplayHud.hpp"
#include "AsciiManager.hpp"
#include "Controller.hpp"
#include "GameManager.hpp"
#include "AnmIdx.hpp"
#include "Renderer.hpp"
#include "Supervisor.hpp"
#include <algorithm>

namespace Ctr::Hud
{
namespace
{
bool Confirming(int state)
{
    return state >= PAUSE_MENU_STATE_CONFIRM_RETURN_SELECTING_YES &&
           state <= PAUSE_MENU_STATE_CONFIRM_RESTART_SELECTING_NO;
}

// PauseMenu::numFrames restarts when a confirmation opens or is cancelled.
// The persistent heading and dimmer should only fade once per pause.
int openFrames;

float Progress(bool retry)
{
    const auto &pause = g_AsciiManager.pauseMenu;
    const auto &continued = g_AsciiManager.retryMenu;
    const int frame = retry ? continued.numFrames : pause.numFrames;
    const bool closing = retry ? continued.curState >= RETRY_MENU_STATE_CONTINUE_GAME
                               : pause.curState == PAUSE_MENU_STATE_UNPAUSING ||
                                     pause.curState >= PAUSE_MENU_STATE_RETURN_TO_MENU;
    const int duration = retry && continued.curState == RETRY_MENU_STATE_CONTINUE_GAME ? 30 : 20;
    float t = openFrames / 12.f;
    if (closing)
    {
        t = std::clamp(1.f - float(frame) / duration, 0.f, 1.f);
    }
    return t * t * (3 - 2 * t);
}
}

u16 TouchPause(int x, int y)
{
    if (g_GameManager.isInRetryMenu)
    {
        auto &retry = g_AsciiManager.retryMenu;
        if (retry.curState < RETRY_MENU_STATE_SELECTING_CONTINUE ||
            retry.curState > RETRY_MENU_STATE_SELECTING_RETURN || y < 99 || y >= 163)
        {
            return 0;
        }
        retry.curState = y < 131 ? RETRY_MENU_STATE_SELECTING_CONTINUE : RETRY_MENU_STATE_SELECTING_RETURN;
        return TH_BUTTON_ENTER;
    }
    if (!g_GameManager.isInPauseMenu)
    {
        return 0;
    }
    auto &state = g_AsciiManager.pauseMenu.curState;
    if (Confirming(state) && y >= 114 && y < 155)
    {
        const bool restart = state >= PAUSE_MENU_STATE_CONFIRM_RESTART_SELECTING_YES;
        state = restart ? PAUSE_MENU_STATE_CONFIRM_RESTART_SELECTING_YES
                        : PAUSE_MENU_STATE_CONFIRM_RETURN_SELECTING_YES;
        if (x >= 160)
        {
            ++state;
        }
        return TH_BUTTON_ENTER;
    }
    if (state >= PAUSE_MENU_STATE_SELECTING_UNPAUSE && state <= PAUSE_MENU_STATE_SELECTING_RESTART &&
        y >= 75 && y < (g_GameManager.replay ? 139 : 171))
    {
        state = PAUSE_MENU_STATE_SELECTING_UNPAUSE + (y - 75) / 32;
        return TH_BUTTON_ENTER;
    }
    return 0;
}

void DrawPause(bool top)
{
    if (!g_GameManager.isInPauseMenu && !g_GameManager.isInRetryMenu)
    {
        openFrames = 0;
        return;
    }
    auto &renderer = *static_cast<Renderer *>(g_Supervisor.gfxDevice);
    if (top)
        openFrames = std::min(openFrames + 1, 12);
    const bool retry = g_GameManager.isInRetryMenu;
    const float progress = Progress(retry);
    const auto state = g_AsciiManager.pauseMenu.curState;
    const bool confirm = !retry && (Confirming(state) || state == PAUSE_MENU_STATE_RETURN_TO_MENU ||
                                    state == PAUSE_MENU_STATE_RESTART_STAGE);
    const float shade = confirm ? 1.f : progress;
    auto glyph = [&renderer](int index, float center, float y, float scale, float alpha, bool pink = false) {
        const auto &sprite = *g_AnmManager->GetSprite(ANM_OFFSET_ASCII_2 + index);
        if (unsigned(sprite.sourceFileIndex) >= MAX_TEXTURES || alpha <= 0)
            return;
        auto *tex = renderer.PortraitTexture(g_AnmManager->textures[sprite.sourceFileIndex]);
        if (!tex)
            return;
        Tex3DS_SubTexture sub{u16(sprite.widthPx), u16(sprite.heightPx), sprite.uvStart.x,
                              1 - sprite.uvStart.y, sprite.uvEnd.x, 1 - sprite.uvEnd.y};
        const int channel = pink ? 128 : 255;
        const u32 color = TouhouCtr::Rgba(255, channel, channel, int(255 * alpha));
        const float left = center - sub.width * scale / 2;
        ScreenBatch::Image({tex, &sub}, left, y, color, scale, scale);
    };
    if (top)
    {
        glyph(retry ? 5 : 0, 200, 108, .75f, shade);
        return;
    }
    ScreenBatch::Solid(0, 0, 0, 320, 240, TouhouCtr::Rgba(0, 0, 0, int(217 * shade)));
    const int slide = int(30 * (1 - progress));
    auto choice = [&](int index, int x, int y, bool selected) {
        const int shift = selected ? -2 : 0;
        glyph(index, x + slide + shift, y + shift, .75f,
              (selected ? 1.f : .54f) * progress, selected && (confirm || retry));
    };
    if (retry)
    {
        const bool resume = g_AsciiManager.retryMenu.curState == RETRY_MENU_STATE_SELECTING_CONTINUE;
        if (g_GameManager.globals)
        {
            const int remaining = g_GameManager.maxRetries - g_GameManager.globals->numRetries;
            glyph(6, 160 + slide, 58, .75f, progress);
            if (remaining > 0)
                glyph(ANM_SPRITE_ASCII_RETRY_MENU_LIVES - ANM_OFFSET_ASCII_2 + remaining,
                      164 + slide, 58, .75f, progress);
        }
        choice(7, 160, 104, resume);
        choice(8, 160, 136, !resume);
        return;
    }
    if (confirm)
    {
        const bool yes = state == PAUSE_MENU_STATE_CONFIRM_RETURN_SELECTING_YES ||
                         state == PAUSE_MENU_STATE_CONFIRM_RESTART_SELECTING_YES ||
                         state == PAUSE_MENU_STATE_RETURN_TO_MENU || state == PAUSE_MENU_STATE_RESTART_STAGE;
        glyph(4, 160 + slide, 76, .75f, progress);
        choice(7, 100, 122, yes);
        choice(8, 220, 122, !yes);
        return;
    }
    choice(1, 160, 80, state == PAUSE_MENU_STATE_SELECTING_UNPAUSE);
    choice(2, 160, 112, state == PAUSE_MENU_STATE_SELECTING_RETURN);
    if (!g_GameManager.replay)
        choice(3, 160, 144, state == PAUSE_MENU_STATE_SELECTING_RESTART);
}
} // namespace Ctr::Hud
