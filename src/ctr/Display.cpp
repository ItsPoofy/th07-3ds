#include <bunbunmaru.hpp>
#include "Records.hpp"
#include "MusicScreen.hpp"
#include "AssetRoot.hpp"
#include "Display.hpp"
#include "AnmManager.hpp"
#include "Renderer.hpp"
#include "FocusEffect.hpp"
#include "GameplayHud.hpp"
#include "GameManager.hpp"
#include "Menu.hpp"
#include "Selection.hpp"
#include "Player.hpp"
#include "Supervisor.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

extern "C"
{
    u32 __ctru_heap_size = 30 * 1024 * 1024;
    u32 __ctru_linear_heap_size = 0;
    u32 __stacksize__ = 512 * 1024;
}

namespace Ctr
{
namespace
{
C3D_RenderTarget *top, *bottom;
C3D_Tex sheet{};
C3D_Tex loading{}, bars{};
constexpr int titleFadeFrames = 70;
int titleFadeRemaining;
struct Tile
{
    char name[32];
    u16 x, y, w, h;
};
C3D_Tex menuBackground{};
Tile tiles[176];
Tex3DS_SubTexture regions[std::size(tiles)];
u32 tileCount;
bool active = false;
constexpr int fadeFrames = MenuFrames / 2;
int fadeOutRemaining = 0;
int fadeInRemaining = 0;

void Draw(C3D_Tex &tex, int x, int y, int w, int h, float left, float topY, float scale, const C2D_ImageTint *tint = nullptr)
{
    Tex3DS_SubTexture crop{u16(w),
                           u16(h),
                           float(x) / tex.width,
                           1.f - float(y) / tex.height,
                           float(x + w) / tex.width,
                           1.f - float(y + h) / tex.height};
    C2D_DrawImageAt({&tex, &crop}, left, topY, 0, tint, scale, scale);
}
} // namespace

void Log(const char *message)
{
    if (auto *file = fopen("startup.txt", "a"))
    {
        fprintf(file, "%s\n", message);
        fclose(file);
    }
}
bool Initialize(const char *launchPath)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/th07", 0777);
    if (chdir("sdmc:/3ds/th07") != 0)
    {
        return false;
    }
    const Bunbunmaru::MenuRenderer menu{
        [](float x, float y, bool selected, unsigned opacity) {
            Label("Check for Updates", x, y, selected, false, 0, opacity);
        },
        [](const char *, float slide, unsigned opacity) {
            Label("version", 310 + slide, 217, false, false, 2, opacity);
        }};
    if (!Bunbunmaru::Initialize(launchPath, menu))
        return false;
    mkdir("replay", 0777);
    Log("TH07 SDL3 startup");
    // SDL mounts the embedded RomFS before calling main on 3DS.
    FILE *f = fopen(TH07_ASSET_ROOT "asset-version.txt", "rb");
    char assetVersion[32]{};
    const auto versionBytes = f ? fread(assetVersion, 1, sizeof(assetVersion), f) : 0;
    if (f)
        fclose(f);
    constexpr char expectedVersion[] = "TH07-3DS assets 9\n";
    std::unique_ptr<FILE, decltype(&fclose)> records(fopen(TH07_ASSET_ROOT "records.bin", "rb"), fclose);
    if (!records || versionBytes != sizeof(expectedVersion) - 1 ||
        std::memcmp(assetVersion, expectedVersion, sizeof(expectedVersion) - 1))
    {
        Log("Assets are missing or outdated");
        gfxInitDefault();
        consoleInit(GFX_BOTTOM, nullptr);
        printf("Touhou 7 for the 3DS\n\nAssets are missing or outdated.\n\nRun TH07 Asset Converter on your PC.\nCopy "
               "its assets folder to:\n\n sd:/3ds/th07/assets/\n\nPress START to exit.\n");
        while (aptMainLoop())
        {
            hidScanInput();
            if (hidKeysDown() & KEY_START)
                break;
            gspWaitForVBlank();
        }
        gfxExit();
        return false;
    }
    LoadSettings();
    return SDL_Init(0);
}
bool Poll()
{
    if (Bunbunmaru::ExitRequested() || !aptMainLoop())
    {
        return false;
    }
    hidScanInput();
    if (!fadeOutRemaining)
    {
        ReadButtons(hidKeysHeld(), hidKeysDown());
    }
    return true;
}
bool LoadMenuArt()
{
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("menu.bin"), "rb"), fclose);
    if (!file || fread(&tileCount, 4, 1, file.get()) != 1 || tileCount > std::size(tiles) ||
        fread(tiles, sizeof(Tile), tileCount, file.get()) != tileCount)
    {
        return false;
    }
    if (fread(sheet.data, sheet.size, 1, file.get()) != 1)
    {
        return false;
    }
    C3D_TexFlush(&sheet);
    file.reset(fopen(TH07_LOCALIZED("original-bars.bin"), "rb"));
    if (!file || fread(bars.data, bars.size, 1, file.get()) != 1)
        return false;
    C3D_TexFlush(&bars);
    for (unsigned i = 0; i < tileCount; ++i)
    {
        const auto &t = tiles[i];
        regions[i] = {t.w, t.h, t.x / 1024.f, 1 - t.y / 512.f,
                      (t.x + t.w) / 1024.f, 1 - (t.y + t.h) / 512.f};
    }
    return true;
}
bool InitDisplay()
{
    // Score and Statistics share the draw buffer during their crossfade.
    if (!C2D_Init(832))
    {
        return false;
    }
    active = true;
    top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    if (!top || !bottom || !C3D_TexInit(&sheet, 1024, 512, GPU_RGBA8))
    {
        return false;
    }
    if (!C3D_TexInit(&bars, 256, 256, GPU_RGBA8) || !LoadMenuArt())
        return false;
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_ASSET_ROOT "menu-background.bin", "rb"), fclose);
    if (!file || !C3D_TexInit(&menuBackground, 512, 256, GPU_RGBA8) ||
        fread(menuBackground.data, menuBackground.size, 1, file.get()) != 1)
        return false;
    C3D_TexFlush(&menuBackground);
    file.reset(fopen(TH07_ASSET_ROOT "loading.bin", "rb"));
    if (!file || !C3D_TexInit(&loading, 512, 256, GPU_RGB565))
    {
        return false;
    }
    if (fread(loading.data, loading.size, 1, file.get()) != 1)
    {
        return false;
    }
    C3D_TexFlush(&loading);
    return FocusEffect::Initialize() && Hud::Initialize();
}
C2D_Image HudImage(const char *key)
{
    for (unsigned i = 0; i < tileCount; ++i)
    {
        if (!strcmp(tiles[i].name, key))
        {
            return {&sheet, &regions[i]};
        }
    }
    return {};
}

void Label(const char *key, int x, int y, bool selected, bool dim, int anchor, unsigned opacity)
{
    for (unsigned i = 0; i < tileCount; i++)
    {
        auto &t = tiles[i];
        if (strcmp(t.name, key))
        {
            continue;
        }
        Tex3DS_SubTexture sub{
            t.w, t.h, t.x / 1024.f, 1 - t.y / 512.f, (t.x + t.w) / 1024.f, 1 - (t.y + t.h) / 512.f};
        C2D_ImageTint tint;
        u32 color = C2D_Color32(255, 255, 255, opacity);
        if (dim)
        {
            color = C2D_Color32(125, 125, 125, opacity);
        }
        else if (selected && g_Supervisor.curState != SUPERVISOR_STATE_MAINMENU)
        {
            color = C2D_Color32(255, 242, 142, opacity);
        }
        C2D_PlainImageTint(&tint, color, 1);
        if (anchor == 1)
        {
            x -= t.w / 2;
        }
        else if (anchor == 2)
        {
            x -= t.w - 5;
        }
        else
        {
            x -= 5;
        }
        const int topY = g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU ? y - 5
                                                                            : y + (22 - int(t.h)) / 2;
        C2D_DrawImageAt({&sheet, &sub}, x, topY, 0, &tint);
        return;
    }
}
void Number(int value, int right, int y, bool selected, unsigned opacity)
{
    do
    {
        char digit[] = {char('0' + value % 10), 0};
        Label(digit, right, y, selected, false, 2, opacity);
        right -= 14;
        value /= 10;
    } while (value > 0);
}
void ShutdownDisplay()
{
    if (!active)
    {
        return;
    }
    Bunbunmaru::Shutdown();
    Hud::Shutdown();
    if (menuBackground.data)
        C3D_TexDelete(&menuBackground);
    if (bars.data)
        C3D_TexDelete(&bars);
    if (loading.data)
    {
        C3D_TexDelete(&loading);
    }
    FocusEffect::Shutdown();
    if (sheet.data)
    {
        C3D_TexDelete(&sheet);
    }
    if (top)
    {
        C3D_RenderTargetDelete(top);
    }
    if (bottom)
    {
        C3D_RenderTargetDelete(bottom);
    }
    C2D_Fini();
    active = false;
}
static void Decorations(float x, float y, float scale)
{
    if (!g_GameManager.notInMenu || g_GameManager.isInPauseMenu || g_GameManager.isInRetryMenu)
    {
        FocusEffect::TakeVeil();
        return;
    }
    FocusEffect::Draw(x, y, scale);
}
static void Blend(bool alpha)
{
    C2D_Flush();
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, alpha ? GPU_SRC_ALPHA : GPU_ONE,
                   alpha ? GPU_ONE_MINUS_SRC_ALPHA : GPU_ZERO, GPU_ONE, GPU_ZERO);
}
static bool OverlayScreens(u32 color)
{
    C2D_SceneBegin(top);
    Blend(true);
    const bool upper = C2D_DrawRectSolid(0, 0, 0, 400, 240, color);
    C2D_Flush();
    C2D_SceneBegin(bottom);
    Blend(true);
    const bool lower = C2D_DrawRectSolid(0, 0, 0, 320, 240, color);
    C2D_Flush();
    return upper && lower;
}

void BeginTitleFade()
{
    // The startup flash owns both displays until the title starts fading in.
    fadeInRemaining = fadeOutRemaining = 0;
    titleFadeRemaining = titleFadeFrames;
}

void DrawCursor(float x, float y, float angle, float alpha)
{
    Tex3DS_SubTexture sub{16, 16, 80.f / 256, .25f, 96.f / 256, 48.f / 256};
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha);
    C2D_DrawImageAtRotated({&bars, &sub}, x, y, 0, angle, &tint, .75f, .75f);
}

static void DrawOriginalBars()
{
    Draw(bars, 0, 0, 40, 240, 0, 0, 1);
    Draw(bars, 40, 0, 40, 240, 360, 0, 1);
    const int stage = std::clamp(int(g_GameManager.currentStage) - 1, 0, 7);
    const int rank = std::clamp(int(g_GameManager.difficulty), 0, 5);
    Draw(bars, 80 + stage * 20, 0, 20, 96, 370, 20, 1);
    Draw(bars, 80 + rank * 20, 96, 20, 96, 370, 124, 1);
}

void BeginMenuFade()
{
    fadeOutRemaining = fadeFrames;
    fadeInRemaining = 0;
}

bool FirstSceneFrame()
{
    return fadeInRemaining == fadeFrames;
}

bool FadePendingScene()
{
    // The supervisor installs curState's chains on the next update. Until
    // then, wantedState still identifies the last complete pair of screens.
    const int from = g_Supervisor.wantedState;
    const int to = g_Supervisor.curState;
    if (Records::WaitingForPanel())
        return false;
    if (!fadeOutRemaining)
    {
        if (from == to || FirstSceneFrame() || from == SUPERVISOR_STATE_INIT ||
            to == SUPERVISOR_STATE_EXIT || to == SUPERVISOR_STATE_EXIT_ERROR)
        {
            return false;
        }
        BeginMenuFade();
    }
    g_Supervisor.gfxDevice->BeginFrame();
    g_Supervisor.gfxDevice->SwapBuffers();
    return true;
}

static void DrawScreens(C3D_Tex &scene, Renderer &renderer)
{
    const bool game = g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER;
    static bool loggedTitle = false;
    if (!loggedTitle && g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
    {
        Log("Title screen ready");
        loggedTitle = true;
    }
    C2D_Prepare();
    C2D_TargetClear(top, 0xff000000);
    C2D_TargetClear(bottom, 0xff000000);
    C2D_SetTintMode(C2D_TintMult);
    C2D_SceneBegin(top);
    if (g_Supervisor.curState == SUPERVISOR_STATE_RESULTSCREEN_FROM_GAME &&
        Records::ShowingPostGame())
    {
        Blend(true);
        Records::DrawPostGame(true);
        C2D_Flush();
        C2D_SceneBegin(bottom);
        Records::DrawPostGame(false);
        return;
    }
    if (Records::Active())
    {
        if (Records::ShowingTitle())
        {
            Blend(false);
            Draw(scene, 0, scene.height - 480, 800, 480, 0, 0, .5f);
        }
        Blend(true);
        Records::DrawTop();
        C2D_Flush();
        C2D_SceneBegin(bottom);
        if (Records::ShowingTitle())
            DrawTitleUnderlay(Records::IsReplay());
        Records::DrawBottom();
        return;
    }
    Blend(false);
    const int margin = scene.height - 480;
    const bool full = !game || settings.mode == Original;
    const float scale = game ? renderer.WorldScale() : .5f;
    const float left = full ? 56.f : (400 - 384 * scale) / 2;
    const float offset = full ? 8.f : 0;
    const bool selecting = g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU && Selection::Active();
    const bool startup = g_Supervisor.curState == SUPERVISOR_STATE_EXIT ||
                         g_Supervisor.curState == SUPERVISOR_STATE_INIT;
    if (startup && g_Supervisor.isInEnding)
    {
        // Sample the original 2x surface directly. The 640-wide scene would clip it.
        if (auto *splash = renderer.PortraitTexture(g_AnmManager->surfaceTextures[0]))
            Draw(*splash, 0, 0, 800, 480, 0, 0, .5f);
    }
    else if (selecting)
    {
        Draw(scene, 0, margin, 640, 384, 0, 0, .625f);
        Blend(true);
        Selection::DrawTop(renderer);
    }
    else if (renderer.WideMenu())
    {
        Draw(scene, 0, margin, 800, 480, 0, 0, .5f);
    }
    else if (!game)
    {
        Draw(scene, 0, margin, 640, 480, 40, 0, .5f);
    }
    else
    {
        if (!full)
        {
            Blend(true);
            Hud::DrawSides(renderer);
            Blend(false);
        }
        const auto pixel = [scale](int n) { return int(std::lround(n * scale)); };
        const int w = pixel(384), h = pixel(448);
        // OG uses the playfield opening in the PC frame, leaving room for its right HUD.
        Draw(scene, pixel(32), scene.height - pixel(16) - h, w, h, std::round(left), offset, 1);
        // The UI layer already contains alpha-weighted RGB.
        C2D_Flush();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA,
                       GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
        if (full)
            Draw(scene, Renderer::UiLeft, margin, 640, 480, 40, 0, scale);
        else
            Draw(scene, Renderer::UiLeft + 32, margin + 16, 384, 448, left, offset, scale);
    }
    Blend(true);
    if (game)
    {
        if (full)
            DrawOriginalBars();
        Decorations(left, offset, scale);
        if (settings.mode != Original)
        {
            Hud::DrawPause(true);
        }
        Hud::DrawReturn(true, left, 384 * scale);
    }
    const bool musicRoom = g_Supervisor.curState == SUPERVISOR_STATE_MUSICROOM;
    if (musicRoom)
        MusicScreen::DrawTop();
    C2D_Flush();
    C2D_SceneBegin(bottom);
    if (g_Supervisor.curState == SUPERVISOR_STATE_RESULTSCREEN_FROM_GAME &&
        Records::DrawPostGameBackdrop())
        return;
    if (musicRoom)
    {
        MusicScreen::DrawBottom();
        return;
    }
    if (selecting)
    {
        Blend(false);
        Draw(scene, 0, margin, 640, 480, 0, 0, .5f);
        Blend(true);
        Selection::DrawBottom(renderer);
        if (const float opacity = Selection::TitleOpacity(); opacity > 0)
        {
            C2D_ImageTint tint;
            C2D_AlphaImageTint(&tint, opacity);
            C2D_DrawImageAt(HudImage("title-backdrop"), 0, 0, 0, &tint);
            if (auto *title = renderer.PortraitTexture(g_AnmManager->surfaceTextures[0]))
            {
                C2D_Flush();
                C2D_SceneBegin(top);
                Draw(*title, 0, 0, 800, 480, 0, 0, .5f, &tint);
            }
        }
        return;
    }
    // Startup clears precede the logo. Keep the lower target black until both screens are ready.
    if (startup && !g_Supervisor.isInEnding)
    {
        return;
    }
    if (startup)
    {
        Draw(loading, 0, 0, 320, 240, 0, 0, 1);
        return;
    }
    if (game)
    {
        Hud::DrawBottom();
        if (settings.mode != Original)
            Hud::DrawPause(false);
        Hud::DrawReturn(false);
        return;
    }
    Draw(menuBackground, 0, 0, 320, 240, 0, 0, 1);
    if (g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
    {
        PresentMenu();
    }
}

void Compose(C3D_Tex &scene, Renderer &renderer)
{
    if (titleFadeRemaining == titleFadeFrames &&
        g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
    {
        // Present the same opaque white frame before drawing either title layer.
        C2D_Prepare();
        C2D_TargetClear(top, 0xffffffff);
        C2D_TargetClear(bottom, 0xffffffff);
        C2D_SceneBegin(top);
        C2D_SceneBegin(bottom);
        --titleFadeRemaining;
        return;
    }
    if (fadeOutRemaining)
    {
        C2D_Prepare();
        // Each overlay darkens the retained targets by one equal brightness step.
        OverlayScreens(C2D_Color32(0, 0, 0, 255 / fadeOutRemaining));
        if (--fadeOutRemaining == 0)
        {
            fadeInRemaining = fadeFrames;
        }
        return;
    }
    DrawScreens(scene, renderer);
    if (g_Supervisor.curState != SUPERVISOR_STATE_MAINMENU)
        titleFadeRemaining = 0;
    if (titleFadeRemaining)
    {
        const int alpha = 255 * titleFadeRemaining-- / titleFadeFrames;
        if (!OverlayScreens(C2D_Color32(255, 255, 255, alpha)))
        {
            Log("Title fade overlay submission failed");
            titleFadeRemaining = 0;
        }
        else if (!titleFadeRemaining)
            Log("Title fade submitted on both screens");
    }
    if (fadeInRemaining)
    {
        C2D_Flush();
        OverlayScreens(C2D_Color32(0, 0, 0, 255 * fadeInRemaining / fadeFrames));
        --fadeInRemaining;
    }
}
} // namespace Ctr
