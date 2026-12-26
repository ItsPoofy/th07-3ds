#include <touhou_ctr/AssetConversion.hpp>
#include <bunbunmaru.hpp>
#include "Records.hpp"
#include "MusicScreen.hpp"
#include "AssetRoot.hpp"
#include "Display.hpp"
#include "Diagnostics.hpp"
#include <touhou_ctr/ScreenTarget.hpp>
#include <touhou_ctr/TiledTexture.hpp>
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
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

extern "C"
{
    // libctru gives the remaining application memory to the linear heap.
    // Leave room for title surfaces, selection, records and Music Room textures.
    u32 __ctru_heap_size = 20 * 1024 * 1024;
    u32 __ctru_linear_heap_size = 0;
    u32 __stacksize__ = 512 * 1024;
}

namespace Ctr
{
namespace
{
C3D_RenderTarget *top, *bottom;
C3D_Tex sheet{}, hudTile{};
bool opaqueHudTile = false;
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
// The Diagnostics page labels, shared by both languages.
C3D_Tex diagnosticsSheet{};
Tile diagnosticsTiles[16];
u32 diagnosticsTileCount;
bool active = false;
constexpr int fadeFrames = MenuFrames / 2;
int fadeOutRemaining = 0;
int fadeInRemaining = 0;

void Draw(C3D_Tex &tex, int x, int y, int w, int h, float left, float topY, float scale, TouhouCtr::Tint tint = {})
{
    Tex3DS_SubTexture crop{u16(w),
                           u16(h),
                           float(x) / tex.width,
                           1.f - float(y) / tex.height,
                           float(x + w) / tex.width,
                           1.f - float(y + h) / tex.height};
    ScreenBatch::Blit({&tex, &crop}, left, topY, tint, scale, scale);
}
} // namespace

bool Initialize(const char *launchPath)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/th07", 0777);
    if (chdir("sdmc:/3ds/th07") != 0)
    {
        return false;
    }
    Diagnostics::Initialize();
    std::atexit(Diagnostics::Shutdown);
    auto menu = Bunbunmaru::MenuRenderer::ForScreen<ScreenBatch>();
    menu.updateLabel = [](float x, float y, bool selected, unsigned opacity) {
        Label("Check for Updates", x, y, selected, false, 0, opacity);
    };
    menu.version = [](const char *, float slide, unsigned opacity) {
        Label("version", 310 + slide, 217, false, false, 2, opacity);
    };
    if (!Bunbunmaru::Initialize(launchPath, menu))
        return false;
    mkdir("replay", 0777);
    TouhouCtr::Log::Startup("TH07 SDL3 startup: heap %lu KiB, linear heap %lu KiB",
                              static_cast<unsigned long>(__ctru_heap_size / 1024),
                              static_cast<unsigned long>(__ctru_linear_heap_size / 1024));
    // SDL mounts the embedded RomFS before calling main on 3DS.
#ifndef TH07_EMBED_ASSETS
    if (!TouhouCtr::ConvertOriginalAssets("sdmc:/3ds/th07"))
        return false;
#endif
    FILE *f = fopen(TH07_ASSET_ROOT "asset-version.txt", "rb");
    char assetVersion[32]{};
    const auto versionBytes = f ? fread(assetVersion, 1, sizeof(assetVersion), f) : 0;
    if (f)
        fclose(f);
    constexpr char expectedVersion[] = "TH07-3DS assets 10\n";
    std::unique_ptr<FILE, decltype(&fclose)> records(fopen(TH07_ASSET_ROOT "records.bin", "rb"), fclose);
    if (!records || versionBytes != sizeof(expectedVersion) - 1 ||
        std::memcmp(assetVersion, expectedVersion, sizeof(expectedVersion) - 1))
    {
        TouhouCtr::Log::Error("Assets are missing or outdated");
        gfxInitDefault();
        consoleInit(GFX_BOTTOM, nullptr);
        printf("Touhou 7 for the 3DS\n\nAssets are missing or outdated.\n\n"
               "Copy th07.dat and thbgm.dat\ninto an empty /3ds/th07/assets/\n"
               "folder.\n"
               "Restart with Wi-Fi to convert.\n\nPress START to exit.\n");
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
    const bool updateExit = Bunbunmaru::ExitRequested();
    if (updateExit || !aptMainLoop())
    {
        TouhouCtr::Log::Startup("%s requested exit", updateExit ? "Updater" : "APT");
        return false;
    }
    hidScanInput();
    if (!fadeOutRemaining)
    {
        ReadButtons(hidKeysHeld(), hidKeysDown());
    }
    return true;
}
// The shared settings sheet includes the gameplay bug-fix label.
static bool LoadDiagnosticsArt()
{
    diagnosticsTileCount = 0;
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_ASSET_ROOT "diagnostics.bin", "rb"), fclose);
    u32 count = 0;
    if (!file || fread(&count, 4, 1, file.get()) != 1 || count > std::size(diagnosticsTiles) ||
        fread(diagnosticsTiles, sizeof(Tile), count, file.get()) != count)
        return false;
    auto *end = diagnosticsTiles + count;
    if (std::none_of(diagnosticsTiles, end, [](const Tile &tile) {
            return memchr(tile.name, 0, sizeof(tile.name)) && !strcmp(tile.name, "Gameplay Bug Fixes");
        }))
        return false;
    if ((!diagnosticsSheet.data && !C3D_TexInit(&diagnosticsSheet, 512, 256, GPU_RGBA8)) ||
        fread(diagnosticsSheet.data, diagnosticsSheet.size, 1, file.get()) != 1)
    {
        TouhouCtr::Log::Error("Failed to load diagnostics.bin");
        return false;
    }
    C3D_TexFlush(&diagnosticsSheet);
    C3D_TexSetFilter(&diagnosticsSheet, GPU_LINEAR, GPU_LINEAR);
    diagnosticsTileCount = count;
    return true;
}
// Most callers pass string literals, so a key's address usually finds its
// earlier result. A reused buffer keeps one entry, updated when its name changes.
// Zero marks an empty slot. Store the tile index plus one.
static u8 tileIndex[512];
static_assert(std::size(tiles) <= 255 && std::size(tiles) < std::size(tileIndex));

static unsigned TileSlot(const char *key)
{
    unsigned hash = 5381;
    for (const unsigned char *c = reinterpret_cast<const unsigned char *>(key); *c; ++c)
        hash = hash * 33 + *c;
    unsigned slot = hash % std::size(tileIndex);
    while (tileIndex[slot] && strcmp(tiles[tileIndex[slot] - 1].name, key))
        slot = (slot + 1) % std::size(tileIndex);
    return slot;
}

static const Tile *FindTile(const char *key)
{
    const unsigned entry = tileIndex[TileSlot(key)];
    return entry ? &tiles[entry - 1] : nullptr;
}

C3D_Tex *HudPattern()
{
    return hudTile.data ? &hudTile : nullptr;
}

static void LoadHudTile()
{
    opaqueHudTile = false;
    // Repeat just the panel's 32x32 pattern, never the surrounding atlas.
    const auto panel = HudImage("panel");
    if (!panel.subtex || panel.subtex->width < 32 || panel.subtex->height < 256 ||
        panel.subtex->left > 1.f - 32.f / sheet.width || panel.subtex->top < 256.f / sheet.height)
    {
        if (hudTile.data)
        {
            C3D_TexDelete(&hudTile);
            hudTile = {};
        }
        return;
    }
    if (!hudTile.data && !C3D_TexInit(&hudTile, 32, 32, GPU_RGBA8))
        return;
    const unsigned x0 = panel.subtex->left * sheet.width;
    const unsigned y0 = (1 - panel.subtex->top) * sheet.height + 224;
    const auto *src = static_cast<const u32 *>(sheet.data);
    auto *dst = static_cast<u32 *>(hudTile.data);
    for (unsigned y = 0; y < 32; ++y)
        for (unsigned x = 0; x < 32; ++x)
            dst[TouhouCtr::TexelOffset(x, y, 32)] =
                src[TouhouCtr::TexelOffset(x0 + x, y0 + y, sheet.width)];
    opaqueHudTile = std::all_of(dst, dst + 32 * 32, [](u32 pixel) { return (pixel & 255) == 255; });
    C3D_TexSetWrap(&hudTile, GPU_REPEAT, GPU_REPEAT);
    C3D_TexSetFilter(&hudTile, GPU_LINEAR, GPU_LINEAR);
    C3D_TexFlush(&hudTile);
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
    memset(tileIndex, 0, sizeof(tileIndex));
    C3D_TexFlush(&sheet);
    C3D_TexSetFilter(&sheet, GPU_LINEAR, GPU_LINEAR);
    file.reset(fopen(TH07_LOCALIZED("original-bars.bin"), "rb"));
    if (!file || fread(bars.data, bars.size, 1, file.get()) != 1)
        return false;
    C3D_TexFlush(&bars);
    for (unsigned i = 0; i < tileCount; ++i)
    {
        const auto &t = tiles[i];
        if (!memchr(t.name, 0, sizeof(t.name)))
            return false;
        auto &entry = tileIndex[TileSlot(t.name)];
        if (!entry)
            entry = i + 1;
        regions[i] = {t.w, t.h, t.x / 1024.f, 1 - t.y / 512.f,
                      (t.x + t.w) / 1024.f, 1 - (t.y + t.h) / 512.f};
    }
    LoadHudTile();
    return true;
}
bool InitDisplay()
{
    active = true;
    top = TouhouCtr::stereo.Initialize();
    bottom = TouhouCtr::CreateScreenTarget(GFX_BOTTOM);
    if (!top || !bottom || !C3D_TexInit(&sheet, 1024, 512, GPU_RGBA8))
    {
        return false;
    }
    if (!C3D_TexInit(&bars, 256, 256, GPU_RGBA8) || !LoadMenuArt())
        return false;
    if (!LoadDiagnosticsArt())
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
    Hud::BuildDigitRegions();
    return FocusEffect::Initialize() && Hud::Initialize();
}
TouhouCtr::ScreenImage HudImage(const char *key)
{
    if (const auto *tile = FindTile(key))
        return {&sheet, &regions[tile - tiles]};
    return {};
}

void Label(const char *key, int x, int y, bool selected, bool dim, int anchor, unsigned opacity)
{
    const Tile *found = FindTile(key);
    C3D_Tex *texture = &sheet;
    for (unsigned i = 0; i < diagnosticsTileCount && !found; i++)
        if (!strcmp(diagnosticsTiles[i].name, key))
        {
            found = &diagnosticsTiles[i];
            texture = &diagnosticsSheet;
        }
    if (found)
    {
        const auto &t = *found;
        const float width = texture->width, height = texture->height;
        Tex3DS_SubTexture sub{
            t.w, t.h, t.x / width, 1 - t.y / height, (t.x + t.w) / width, 1 - (t.y + t.h) / height};
        u32 color = TouhouCtr::Rgba(255, 255, 255, opacity);
        if (dim)
        {
            color = TouhouCtr::Rgba(125, 125, 125, opacity);
        }
        else if (selected && g_Supervisor.curState != SUPERVISOR_STATE_MAINMENU)
        {
            color = TouhouCtr::Rgba(255, 242, 142, opacity);
        }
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
        ScreenBatch::Image({texture, &sub}, x, topY, color, 1, 1);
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
    if (hudTile.data)
    {
        C3D_TexDelete(&hudTile);
        hudTile = {};
    }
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
    if (diagnosticsSheet.data)
        C3D_TexDelete(&diagnosticsSheet);
    diagnosticsSheet = {};
    diagnosticsTileCount = 0;
    TouhouCtr::stereo.Shutdown();
    if (bottom)
    {
        C3D_RenderTargetDelete(bottom);
    }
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
    Ctr::ScreenBatch::Flush();
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, alpha ? GPU_SRC_ALPHA : GPU_ONE,
                   alpha ? GPU_ONE_MINUS_SRC_ALPHA : GPU_ZERO, GPU_ONE, GPU_ZERO);
}
static bool OverlayScreens(u32 color)
{
    Ctr::ScreenBatch::Begin(top);
    Blend(true);
    const bool upper = ScreenBatch::Solid(0, 0, 0, 400, 240, color);
    Ctr::ScreenBatch::Flush();
    Ctr::ScreenBatch::Begin(bottom);
    Blend(true);
    const bool lower = ScreenBatch::Solid(0, 0, 0, 320, 240, color);
    Ctr::ScreenBatch::Flush();
    return upper && lower;
}

bool TitleFlashPending()
{
    return titleFadeRemaining == titleFadeFrames &&
           g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU;
}

void BeginTitleFade()
{
    // The startup flash owns both displays until the title starts fading in.
    fadeInRemaining = fadeOutRemaining = 0;
    titleFadeRemaining = titleFadeFrames;
    TouhouCtr::Log::Startup("Title fade started");
}

void DrawCursor(float x, float y, float angle, float alpha)
{
    Tex3DS_SubTexture sub{16, 16, 80.f / 256, .25f, 96.f / 256, 48.f / 256};
    const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(alpha);
    Ctr::ScreenBatch::Rotated({&bars, &sub}, x, y, angle, tint.color, .75f, .75f);
}

static void DrawOriginalBars()
{
    const int stage = std::clamp(int(g_GameManager.currentStage) - 1, 0, 7);
    const int rank = std::clamp(int(g_GameManager.difficulty), 0, 5);
    // Both language packs use the same 256 x 256 atlas layout.
    static Vertex vertices[16];
    static int lastStage = -1, lastRank = -1;
    if (stage != lastStage || rank != lastRank)
    {
        const auto tile = [](int index, int u, int v, int w, int h, int x, int y) {
            TouhouCtr::WriteRectangle(vertices + index * 4, x, x + w, y, y + h, 0,
                                      u / 256.f, 1.f - v / 256.f, (u + w) / 256.f,
                                      1.f - (v + h) / 256.f, 0xffffffff);
        };
        tile(0, 0, 0, 40, 240, 0, 0);
        tile(1, 40, 0, 40, 240, 360, 0);
        tile(2, 80 + stage * 20, 0, 20, 96, 370, 20);
        tile(3, 80 + rank * 20, 96, 20, 96, 370, 124);
        lastStage = stage;
        lastRank = rank;
    }
    if (ScreenBatch::CachedQuads(bars, vertices))
        return;
    Draw(bars, 0, 0, 40, 240, 0, 0, 1);
    Draw(bars, 40, 0, 40, 240, 360, 0, 1);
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
    if (from == SUPERVISOR_STATE_GAMEMANAGER &&
        (to == SUPERVISOR_STATE_NEXT_STAGE || to == SUPERVISOR_STATE_NEXT_STAGE_USELESS))
        return false;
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
    TouhouCtr::Profiler::SectionScope topTiming(Diagnostics::Section::ComposeTop);
    const bool game = g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER;
    static bool loggedTitle = false;
    if (!loggedTitle && g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
    {
        TouhouCtr::Log::Startup("Title screen ready, linear free %lu KiB",
                                 static_cast<unsigned long>(linearSpaceFree() / 1024));
        loggedTitle = true;
    }
    Ctr::ScreenBatch::Flush();
    TouhouCtr::ClearTarget(top, 0xff000000);
    TouhouCtr::stereo.ClearTop(0x000000ff);
    // The gameplay panel overwrites the entire depthless lower screen.
    // Retain the clear for translucent replacements and the atlas fallback.
    if (!game || Records::Active() || !opaqueHudTile || !hudTile.data)
        TouhouCtr::ClearTarget(bottom, 0xff000000);
    Ctr::ScreenBatch::Begin(top);
    if (g_Supervisor.curState == SUPERVISOR_STATE_RESULTSCREEN_FROM_GAME &&
        Records::ShowingPostGame())
    {
        Blend(true);
        Records::DrawPostGame(true);
        Ctr::ScreenBatch::Flush();
        Ctr::ScreenBatch::Begin(bottom);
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
        Ctr::ScreenBatch::Flush();
        Ctr::ScreenBatch::Begin(bottom);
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
        Ctr::ScreenBatch::WorldImage(true);
        Draw(scene, pixel(32), scene.height - pixel(16) - h, w, h, std::round(left), offset, 1);
        Ctr::ScreenBatch::WorldImage(false);
        // The UI layer already contains alpha-weighted RGB.
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA,
                       GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
        if (full)
            Draw(scene, Renderer::UiLeft, margin, 640, 480, 40, 0, scale);
        else
            Draw(scene, Renderer::UiLeft + 32, margin + 16, 384, 448, left, offset, scale);
    }
    topTiming.Stop();
    TouhouCtr::Profiler::SectionScope hudTiming(Diagnostics::Section::ComposeTopHud);
    Blend(true);
    if (game)
    {
        if (full)
        {
            DrawOriginalBars();
        }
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
    Ctr::ScreenBatch::Flush();
    hudTiming.Stop();
    TouhouCtr::Profiler::SectionScope bottomTiming(Diagnostics::Section::ComposeBottom);
    Ctr::ScreenBatch::Begin(bottom);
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
            const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(opacity);
            Ctr::ScreenBatch::Blit(HudImage("title-backdrop"), 0, 0, tint);
            if (auto *title = renderer.PortraitTexture(g_AnmManager->surfaceTextures[0]))
            {
                Ctr::ScreenBatch::Flush();
                Ctr::ScreenBatch::Begin(top);
                Draw(*title, 0, 0, 800, 480, 0, 0, .5f, tint);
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
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_TexBind(0, nullptr);
    Blend(true);
    if (TitleFlashPending())
    {
        // Draw both targets explicitly, as on the subsequent fade frames.
        if (OverlayScreens(0xffffffff))
        {
            --titleFadeRemaining;
            return;
        }
        TouhouCtr::Log::Error("Title flash submission failed");
        titleFadeRemaining = 0;
    }
    if (fadeOutRemaining)
    {
        // Each overlay darkens the retained targets by one equal brightness step.
        OverlayScreens(TouhouCtr::Rgba(0, 0, 0, 255 / fadeOutRemaining));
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
        if (!OverlayScreens(TouhouCtr::Rgba(255, 255, 255, alpha)))
        {
            TouhouCtr::Log::Error("Title fade overlay submission failed");
            titleFadeRemaining = 0;
        }
        else if (!titleFadeRemaining)
            TouhouCtr::Log::Startup("Title fade submitted on both screens");
    }
    if (fadeInRemaining)
    {
        Ctr::ScreenBatch::Flush();
        OverlayScreens(TouhouCtr::Rgba(0, 0, 0, 255 * fadeInRemaining / fadeFrames));
        --fadeInRemaining;
    }
}
} // namespace Ctr
