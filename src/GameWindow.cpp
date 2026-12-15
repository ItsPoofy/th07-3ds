#include "GameWindow.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "AnmManager.hpp"
#include "Chain.hpp"
#include "Controller.hpp"
#include "FileSystem.hpp"
#include "GameErrorContext.hpp"
#include "GameManager.hpp"
#include "ScreenEffect.hpp"
#include "SoundPlayer.hpp"
#include "Stage.hpp"
#include "Supervisor.hpp"
#ifdef __3DS__
#include "ctr/Display.hpp"
#include "ctr/Records.hpp"
#include "ctr/Renderer.hpp"
ZunGraphics *CreateRenderer();
#else
#include "graphics/Gles.hpp"
#endif
#include "graphics/ZunGraphics.hpp"

GameWindow g_GameWindow;
i32 g_FrameCount;
f64 g_LastFrameTime;
u64 g_LastPerfCounter;
f32 g_RenderAlpha = 1.0f;
bool g_SuppressAnmAdvance;

static GfxInit g_RenderingBackends[] = {
#ifdef __3DS__
    CreateRenderer,
#else
    GlesGraphics::Init,
#endif
};

void GameWindow::Present()
{
    char snapshotPath[252];
    i32 i;

    g_Supervisor.gfxDevice->SwapBuffers();

    if (WAS_PRESSED_RAW(TH_BUTTON_HOME))
    {
        std::filesystem::create_directory(FileSystem::GetPrefPath("snapshot"));
        for (i = 0; i < 1000; i++)
        {
            sprintf(snapshotPath, "snapshot/th%.3d.bmp", i);
            if (FileSystem::CheckFileExists(snapshotPath) == 0)
            {
                break;
            }
        }
        if (i < 1000)
        {
            g_Supervisor.TakeSnapshot(snapshotPath);
        }
    }
}

#ifdef __3DS__
static bool FastReplay()
{
    return g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER &&
           g_Supervisor.wantedState == g_Supervisor.curState && g_GameManager.replay &&
           !g_GameManager.demo && g_GameManager.notInMenu && !g_GameManager.isInPauseMenu &&
           !g_GameManager.isInRetryMenu && !Ctr::FirstSceneFrame() && (hidKeysHeld() & KEY_R);
}
#endif

RenderResult GameWindow::Render()
{
    if (!this->isAppActive)
    {
#ifndef __EMSCRIPTEN__
        SDL_WaitEventTimeout(nullptr, 1000);
#endif
        return RENDER_RESULT_KEEP_RUNNING;
    }

    const f64 targetDt = 1.0 / 60.0;
#ifdef __3DS__
    if (Ctr::FadePendingScene())
    {
        ResetAccumulator();
        return RENDER_RESULT_KEEP_RUNNING;
    }
#endif

    u64 currentPerfCounter = SDL_GetPerformanceCounter();
    if (g_LastPerfCounter == 0)
    {
        g_LastPerfCounter = currentPerfCounter;
    }

    f64 elapsed = (f64)(currentPerfCounter - g_LastPerfCounter) / (f64)g_GameWindow.frequency;
    g_LastPerfCounter = currentPerfCounter;

    if (elapsed < 0.0)
    {
        elapsed = 0.0;
    }
    if (elapsed > 0.1)
    {
        elapsed = 0.1;
    }

    this->accumulator += elapsed;
#ifdef __3DS__
    // A synchronized display frame always consumes its input. Keep extra
    // elapsed time for catch-up when rendering misses a refresh.
    this->accumulator = std::max(this->accumulator, targetDt);
#endif

    i32 chainRes = CHAIN_CALLBACK_RESULT_CONTINUE;
    bool updated = false;

#ifndef __3DS__
    u64 timeToRender = SDL_GetTicksNS();
#endif

#ifdef __3DS__
    // Like TH06, run up to four replay ticks per clock step, capped at eight per presentation.
    unsigned repeats = 0;
    for (unsigned steps = 0; steps < 8; ++steps)
    {
        if (repeats && FastReplay())
            --repeats;
        else
        {
            if (this->accumulator < targetDt)
                break;
            this->accumulator -= targetDt;
            repeats = FastReplay() ? 3 : 0;
        }
#else
    while (this->accumulator >= targetDt)
    {
#endif
        chainRes = g_Chain.RunCalcChain();
        g_SoundPlayer.ProcessQueues();

        if (chainRes == 0)
        {
            return RENDER_RESULT_EXIT_SUCCESS;
        }
        if (chainRes == -1)
        {
            return RENDER_RESULT_EXIT_ERROR;
        }

#ifdef __3DS__
        // Let the next update install the new stage or records panel.
        // No swap: both screens retain the last fully composed pair during I/O.
        if (Ctr::Records::WaitingForPanel() ||
            g_Supervisor.curState == SUPERVISOR_STATE_NEXT_STAGE ||
            g_Supervisor.curState == SUPERVISOR_STATE_NEXT_STAGE_USELESS)
        {
            ResetAccumulator();
            return RENDER_RESULT_KEEP_RUNNING;
        }
        if (Ctr::FadePendingScene())
        {
            ResetAccumulator();
            return RENDER_RESULT_KEEP_RUNNING;
        }
#else
        this->accumulator -= targetDt;
#endif
        updated = true;
    }

#ifdef TH_INTERP_FRAMERATE
    g_RenderAlpha = std::clamp((f32)(this->accumulator / targetDt), 0.0f, 1.0f);
    if (g_GameManager.isInPauseMenu || g_GameManager.isInRetryMenu)
    {
        g_RenderAlpha = 1.0f;
    }
#endif

    g_Supervisor.gfxDevice->BeginFrame();
#ifdef __3DS__
    // Records are composed directly on both targets. Keep the previous title
    // scene intact for both directions of the transition.
    if (Ctr::Records::Active() && !Ctr::Records::Returning() &&
        g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
    {
        Present();
        if (updated)
            ++g_FrameCount;
        return RENDER_RESULT_KEEP_RUNNING;
    }
    static_cast<Ctr::Renderer *>(g_Supervisor.gfxDevice)->BeginScene(
        g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER);
    // The offscreen texture survives swaps. Clear before any draw chain,
    // including partial menu draws and the first update after a stage load.
    g_Supervisor.gfxDevice->SetClearColor({0xff000000});
    g_Supervisor.gfxDevice->Clear(CLEAR_COLOR_BUFFER | CLEAR_DEPTH_BUFFER);
    if (Ctr::FirstSceneFrame())
    {
        ResetAccumulator();
    }
#endif
    g_AnmManager->ResetVertexBuffer();
    g_Supervisor.fogEnabled = 255;
    g_Supervisor.DisableFog();

    g_SuppressAnmAdvance = !updated;
    if (g_AnmManager)
    {
        g_AnmManager->offset =
            g_AnmManager->prevShakeOffset.Lerp(g_AnmManager->shakeOffset, g_RenderAlpha);
    }
    g_Chain.RunDrawChain();
    g_SuppressAnmAdvance = false;

    g_AnmManager->Flush();
    g_Supervisor.gfxDevice->BindTexture({0});
    g_Supervisor.gfxDevice->EndFrame();

    Present();

    if (updated)
    {
        g_FrameCount++;
    }

#ifndef __3DS__
    // The 3DS renderer already synchronizes each presented frame to VBlank.
    timeToRender = SDL_GetTicksNS() - timeToRender;

    constexpr u64 nsPerFrame = 1000000000 / 60;
    if (g_Supervisor.vsyncDisabled && timeToRender < nsPerFrame)
    {
        // should have gotten ACTUAL vsync then
        SDL_DelayNS(nsPerFrame - timeToRender);
    }
#endif

    return RENDER_RESULT_KEEP_RUNNING;
}

ZunResult GameWindow::InitInterface()
{
    for (auto gfxInit : g_RenderingBackends)
    {
        g_Supervisor.gfxDevice = gfxInit();
        if (g_Supervisor.gfxDevice)
        {
            g_Supervisor.hasLockableBackbuffer = 1;
            g_Supervisor.lockableBackBuffer = 1;
            return ZUN_SUCCESS;
        }
    }

    g_GameErrorContext.Fatal("Direct3D オブジェクトは何故か作成出来なかった\n");
    return ZUN_ERROR;
}

ZunResult GameWindow::CreateGameWindow()
{
#ifdef __3DS__
    g_GameWindow.isAppActive = 1;
    return ZUN_SUCCESS;
#else
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        g_GameErrorContext.Fatal("Direct3D オブジェクトは何故か作成出来なかった\n");
        return ZUN_ERROR;
    }

    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props)
    {
        Supervisor::DebugPrint("SDL_CreateProperties failed: %s\n", SDL_GetError());
        return ZUN_ERROR;
    }

    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING,
                          "東方妖々夢　〜 Perfect Cherry Blossom. ver 1.00b");
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
#if defined(__APPLE__) && TARGET_OS_IPHONE
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
#elif !defined(__EMSCRIPTEN__)
    if (!g_Supervisor.cfg.windowed)
    {
        SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, true);
    }
    else
    {
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, GAME_WINDOW_WIDTH);
        SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, GAME_WINDOW_HEIGHT);
    }
#endif

    g_GameWindow.isAppActive = 1;
    g_LastPerfCounter = SDL_GetPerformanceCounter();

#ifdef USING_GL
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);

    g_GameWindow.window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (!g_GameWindow.window)
    {
        Supervisor::DebugPrint("sdl window create failed: %s\n", SDL_GetError());
        return ZUN_ERROR;
    }

    SDL_ShowWindow(g_GameWindow.window);
    SDL_SyncWindow(g_GameWindow.window);

    SDL_RaiseWindow(g_GameWindow.window);
    return ZUN_SUCCESS;
#endif
}

ZunResult GameWindow::InitRendering()
{
    ZunVec3 pEye;
    ZunVec3 pAt;
    ZunVec3 pUp;
    f32 fov;
    f32 aspectRatio;
    f32 halfWidth;
    f32 halfHeight;
    f32 halfCameraDistance;

    halfWidth = 320.0f;
    halfHeight = 240.0f;
    aspectRatio = 4.0f / 3.0f;
    fov = ZUN_PI / 6.0f;
    halfCameraDistance = halfHeight / tanf(fov / 2.0f);
    pUp.x = 0.0f;
    pUp.y = 1.0f;
    pUp.z = 0.0f;
    pAt.x = halfWidth;
    pAt.y = -halfHeight;
    pAt.z = 0.0f;
    pEye.x = halfWidth;
    pEye.y = -halfHeight;
    pEye.z = -halfCameraDistance;
    g_Supervisor.viewMatrix.LookAtLH(&pEye, &pAt, &pUp);
    g_Supervisor.projectionMatrix.PerspectiveFovLH(fov, aspectRatio, 100.0f, 10000.0f);
    g_Supervisor.viewProjectionMatrix = g_Supervisor.viewMatrix * g_Supervisor.projectionMatrix;

    g_Supervisor.gfxDevice->SetTransformMatrix(MATRIX_VIEW, g_Supervisor.viewMatrix);
    g_Supervisor.gfxDevice->SetTransformMatrix(MATRIX_PROJECTION, g_Supervisor.projectionMatrix);

    g_Supervisor.viewport.x = 0;
    g_Supervisor.viewport.y = 0;
    g_Supervisor.viewport.width = GAME_WINDOW_WIDTH;
    g_Supervisor.viewport.height = GAME_WINDOW_HEIGHT;
    g_Supervisor.viewport.minZ = 0.0f;
    g_Supervisor.viewport.maxZ = 1.0f;
    g_Supervisor.gfxDevice->SetViewport(g_Supervisor.viewport);

    ResetRenderState();
    ScreenEffect::SetViewport(0xff000000);
    g_Supervisor.lastFrameTime = 0;
    g_Supervisor.cfg.colorMode16bit = 0;

    return ZUN_SUCCESS;
}

void GameWindow::ResetRenderState()
{
    ZunColor fogColor;

    if (!g_Supervisor.cfg.disableZBuffer)
    {
        g_Supervisor.gfxDevice->Enable(CAPS_DEPTH_TEST);
    }
    else
    {
        g_Supervisor.gfxDevice->Disable(CAPS_DEPTH_TEST);
    }

    g_Supervisor.gfxDevice->Enable(CAPS_BLEND);
    g_Supervisor.gfxDevice->SetBlendMode(BLEND_ALPHA, BLEND_ALPHA);
    g_Supervisor.gfxDevice->SetDepthFunc(DEPTH_FUNC_ALWAYS);
    g_Supervisor.gfxDevice->Enable(CAPS_ALPHA_TEST);
    g_Supervisor.gfxDevice->SetAlphaTestRef(4);

    if (!g_Supervisor.cfg.disableFog)
    {
        g_Supervisor.gfxDevice->Enable(CAPS_FOG);
    }
    else
    {
        g_Supervisor.gfxDevice->Disable(CAPS_FOG);
    }

    fogColor.color = 0xffa0a0a0;
    g_Supervisor.gfxDevice->SetFogColor(fogColor);
    g_Supervisor.gfxDevice->SetFogRange(1000.0f, 5000.0f);

    g_Supervisor.gfxDevice->SetTextureFilter();
    if (g_AnmManager)
    {
        g_AnmManager->SetBlendMode(255);
        g_AnmManager->SetColorOp(255);
        g_AnmManager->SetVertexShader(255);
        g_AnmManager->SetTexture(0);
        g_AnmManager->SetCameraMode(255);
    }
    g_Stage.renderStateWasReset = 1;
}

i32 GameWindow::ChecksumExecutable()
{
    // the game uses exechecksum and exesize to write to replay and score files about the program
    // that produced that file, and in the original executable those are compared to values in the
    // verfile to check if they're "good" untampered files. obviously it's not gonna match, so we
    // just return these hardcoded values.
    g_Supervisor.exeSize = 650752;
    return g_Supervisor.exeChecksum = 0xaec5445c;
}
