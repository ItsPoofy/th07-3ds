#include "GameWindow.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <optional>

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
#include <touhou_ctr/Log.hpp>
#include <touhou_ctr/Profiler.hpp>
#include "ctr/Display.hpp"
#include "ctr/Menu.hpp"
#include <touhou_ctr/FrameSteps.hpp>
#include "ctr/Records.hpp"
#include "ctr/Renderer.hpp"
ZunGraphics *CreateRenderer();
#include "graphics/ZunGraphics.hpp"

GameWindow g_GameWindow;
i32 g_FrameCount;
f64 g_LastFrameTime;
u64 g_LastPerfCounter;
bool g_SuppressAnmAdvance;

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

static bool GameplayActive()
{
    return g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER &&
           g_Supervisor.wantedState == g_Supervisor.curState && g_GameManager.notInMenu &&
           !g_GameManager.isInPauseMenu && !g_GameManager.isInRetryMenu && !Ctr::FirstSceneFrame();
}

static bool FastReplay()
{
    return GameplayActive() && g_GameManager.replay && !g_GameManager.demo && (hidKeysHeld() & KEY_R);
}

RenderResult GameWindow::Render()
{
    using TouhouCtr::Profiler::Metric;
    TouhouCtr::Profiler::Scope frameTiming(Metric::Frame);
    if (!this->isAppActive)
    {
        ResetAccumulator();
        SDL_Delay(16);
        return RENDER_RESULT_KEEP_RUNNING;
    }

    const f64 targetDt = 1.0 / 60.0;
    if (Ctr::FadePendingScene())
    {
        ResetAccumulator();
        return RENDER_RESULT_KEEP_RUNNING;
    }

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

    const bool catchUp = Ctr::settings.catchUp && GameplayActive();
    const auto consumeTick = [this, targetDt, catchUp](bool first) {
        // Only the first update may borrow time from the next refresh.
        if (this->accumulator < (first ? 0.0 : targetDt))
            return false;
        this->accumulator -= targetDt;
        if (!catchUp)
        {
            while (this->accumulator >= targetDt)
                this->accumulator -= targetDt;
        }
        return true;
    };
    bool updated = false;
    TouhouCtr::FrameSteps steps;
    std::optional<TouhouCtr::Profiler::Scope> updateTiming(Metric::Update);
    while (steps.Next(catchUp, FastReplay() ? 4u : 1u, consumeTick))
    {
        updated = true;
        const i32 chainRes = g_Chain.RunCalcChain();
        TouhouCtr::Profiler::Count(TouhouCtr::Profiler::Counter::UpdateSteps);
        {
            TouhouCtr::Profiler::Scope audioTiming(Metric::Audio);
            g_SoundPlayer.ProcessQueues();
        }

        if (chainRes == 0)
        {
            return RENDER_RESULT_EXIT_SUCCESS;
        }
        if (chainRes == -1)
        {
            return RENDER_RESULT_EXIT_ERROR;
        }

        // Keep the last gameplay frame until the supervisor installs the next stage.
        if (g_Supervisor.curState == SUPERVISOR_STATE_NEXT_STAGE ||
            g_Supervisor.curState == SUPERVISOR_STATE_NEXT_STAGE_USELESS)
        {
            ResetAccumulator();
            return RENDER_RESULT_KEEP_RUNNING;
        }
        // The records panel animates over the retained title scene.
        if (Ctr::Records::WaitingForPanel())
        {
            ResetAccumulator();
            return RENDER_RESULT_KEEP_RUNNING;
        }
        if (Ctr::FadePendingScene())
        {
            ResetAccumulator();
            return RENDER_RESULT_KEEP_RUNNING;
        }
        if (catchUp && !GameplayActive())
            break;
    }

    updateTiming.reset();
    std::optional<TouhouCtr::Profiler::Scope> drawTiming(Metric::Draw);
    g_Supervisor.gfxDevice->BeginFrame();
    // The opaque startup flash covers both displays and needs no scene texture.
    if (Ctr::TitleFlashPending())
    {
        Present();
        if (updated)
            ++g_FrameCount;
        ResetAccumulator();
        return RENDER_RESULT_KEEP_RUNNING;
    }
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
    drawTiming.reset();
    {
        TouhouCtr::Profiler::Scope presentTiming(Metric::Present);
        Present();
    }

    if (updated)
    {
        g_FrameCount++;
    }


    return RENDER_RESULT_KEEP_RUNNING;
}

ZunResult GameWindow::InitInterface()
{
    g_Supervisor.gfxDevice = CreateRenderer();
    if (g_Supervisor.gfxDevice)
    {
        g_Supervisor.hasLockableBackbuffer = 1;
        g_Supervisor.lockableBackBuffer = 1;
        return ZUN_SUCCESS;
    }

    g_GameErrorContext.Fatal("Direct3D オブジェクトは何故か作成出来なかった\n");
    return ZUN_ERROR;
}

ZunResult GameWindow::CreateGameWindow()
{
    g_GameWindow.isAppActive = 1;
    return ZUN_SUCCESS;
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
