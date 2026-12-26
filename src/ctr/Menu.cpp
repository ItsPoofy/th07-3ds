#include <bunbunmaru.hpp>
#include "Training.hpp"
#include "Diagnostics.hpp"
#include "AsciiManager.hpp"
#include "Renderer.hpp"
#include "AssetRoot.hpp"
#include "AnmIdx.hpp"
#include "FileSystem.hpp"
#include <memory>
#include "Records.hpp"
#include "MusicScreen.hpp"
#include "Menu.hpp"
#include "Selection.hpp"
#include "Controller.hpp"
#include "AnmManager.hpp"
#include "GameplayHud.hpp"
#include <cmath>
#include "Display.hpp"
#include "GameManager.hpp"
#include "MainMenu.hpp"
#include "SoundPlayer.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <span>
#include <random>

namespace Ctr
{
Settings settings;
static Settings replaySettings;
static bool playingReplay;

const Settings &EffectiveSettings()
{
    return playingReplay ? replaySettings : settings;
}

bool SetReplaySettings(const Settings *options)
{
    const bool english = EffectiveSettings().english;
    playingReplay = options != nullptr;
    if (options)
        replaySettings = *options;
    if (english == EffectiveSettings().english || g_Supervisor.curState == SUPERVISOR_STATE_EXIT)
        return true;

    static_cast<Renderer *>(g_Supervisor.gfxDevice)->Finish();
    AsciiManager::DeletedCallback(&g_AsciiManager);
    return AsciiManager::AddedCallback(&g_AsciiManager) == ZUN_SUCCESS && LoadMenuArt();
}

namespace
{
enum Page
{
    Main,
    Options,
    Gameplay,
    Controls,
    Display,
    Audio,
    Content,
    Diagnostics,
    Keys
};
Page page = Main;
struct Panel
{
    Page page;
    int cursor;
    // The first shown row of a scrolled page.
    int first = 0;
};
// Longer pages scroll to keep the cursor among this many rows.
constexpr int VisibleRows = 8;
int firstShown = 0;
Panel current{}, previous{};
MainMenu *titleMenu = nullptr;
bool waitingForStart = true;
u32 blockedKeys = 0;
unsigned titleTicks = 0;
constexpr int logoFrames = 56;
int logoFrame = 0;
// Only dismissing the start prompt plays the staggered title entrance.
int titleEntrance = MenuFrames;
struct TitleFlake
{
    float x, y, drift, fall, acceleration, angle, spin, scale;
};
constexpr int regularFlakes = 26;
TitleFlake flakes[regularFlakes + 6];
// Keep the title animation independent of gameplay and replay randomness.
std::minstd_rand snowRandom(7);

float SnowUnit()
{
    return float(snowRandom()) / float(snowRandom.max());
}

void DrawTitleSnow()
{
    const auto image = HudImage("title-snow");
    for (unsigned i = 0; i < std::size(flakes); ++i)
    {
        auto &flake = flakes[i];
        if (titleTicks == 1 || flake.y > 248 || flake.x < -8 || flake.x > 328)
        {
            // Project InitWeatherForward's drift, acceleration and spin onto the menu.
            const float depth = 1 + 1.5f * SnowUnit();
            flake.x = 320 * SnowUnit();
            flake.y = titleTicks == 1 ? 256 * SnowUnit() - 8 : -8;
            flake.drift = (.06f * SnowUnit() - .03f) * depth;
            flake.fall = (.03f + .1f * SnowUnit()) * depth;
            flake.acceleration = (.0002f * SnowUnit() - .0001f) * depth;
            flake.angle = 6.283185f * SnowUnit();
            flake.spin = .031416f * (SnowUnit() - .5f);
            flake.scale = .17f * depth;
        }
        flake.drift += flake.acceleration;
        flake.x += flake.drift;
        flake.y += flake.fall;
        flake.angle += flake.spin;
        TouhouCtr::Tint tint;
        const float opacity = (.22f + flake.scale) * (.65f + .35f * flake.x / 320);
        tint = TouhouCtr::Tint::Opacity(opacity);
        if (i >= regularFlakes)
        {
            for (int trail = 0; trail < 4; ++trail)
            {
                tint = TouhouCtr::Tint::Opacity(opacity * (.4f - .09f * trail));
                Ctr::ScreenBatch::Rotated(image, flake.x - trail, flake.y - trail * 1.5f, flake.angle, tint.color, flake.scale, flake.scale);
            }
        }
        else
        {
            Ctr::ScreenBatch::Rotated(image, flake.x, flake.y, flake.angle, tint.color, flake.scale, flake.scale);
        }
    }
}
int transitionFrame = MenuFrames;
int settingsFrame = 0;

bool SettingsTransition()
{
    return current.page == Main ? settingsFrame > 0 : settingsFrame < PanelEntranceFrames;
}

int tappedRow = -1;
int highlightFrames = 0;
bool visible = false, remap = false, locked = true;
u16 buttons = 0, latched = 0;
u32 pressed = 0;
constexpr u32 keys[] = {KEY_A, KEY_B, KEY_X, KEY_Y, KEY_L, KEY_R, KEY_START};
constexpr u16 commands[] = {TH_BUTTON_SHOOT, TH_BUTTON_BOMB, TH_BUTTON_FOCUS, TH_BUTTON_MENU,
                            TH_BUTTON_SKIP};
constexpr const char *names[] = {"key:A", "key:B", "key:X", "key:Y", "key:L", "key:R", "key:START"};
constexpr const char *titles[] = {"",      "Option",  "Gameplay",    "Controls",  "Display",
                                  "Audio", "Content", "Diagnostics", "Key Config"};
constexpr const char *mainRows[] = {"Start", "Extra Start", "Practice Start", "Replay",
                                    "Score", "Music Room", "Option"};
constexpr const char *options[] = {"Gameplay", "Controls",    "Display",          "Audio",
                                   "Content",  "Diagnostics", "Check for Updates"};
constexpr const char *content[] = {"Language", "Player Sprites", "Reset Defaults"};
constexpr const char *gameplay[] = {"Player", "SlowMode", "PoC", "Catch Up", "Gameplay Bug Fixes"};
constexpr const char *controls[] = {"Toggle Fire", "Toggle Focus", "Key Config"};
constexpr const char *display[] = {"Screen Mode", "Focus Hitbox", "Quick Info", "Boss Bar",
                                   "FPS Counter", "Rank Display"};
constexpr const char *audio[] = {"BGM", "SFX", "Sound Effect", "Allow 200%"};
constexpr const char *diagnostics[] = {"Performance Log", "Error Log", "Startup Log", "Lifecycle Log", "Scene Log", "Frame Log", "GPU Log", "Texture Log", "Memory Log", "Audio Log", "Input Log", "Replay Log", "Timing Log"};
static_assert(std::size(diagnostics) == 1 + unsigned(TouhouCtr::Log::Category::Count));
constexpr const char *bindings[] = {"key:Shot", "key:Bomb", "key:Slow", "key:Pause", "key:Skip"};
constexpr std::span<const char *const> rows[] = {mainRows, options, gameplay, controls, display,
                                                 audio,    content, diagnostics, bindings};
constexpr const char *modes[] = {"Top", "Original", "Top Alt"};
struct RowLayout
{
    int start;
    int spacing;
};

RowLayout Layout(Page view)
{
    switch (view)
    {
    case Main:
        return {14, 26};
    case Options:
        return {48, 26};
    case Keys:
        return {36, 24};
    case Diagnostics:
        return {40, 24};
    default:
        return {40, 27};
    }
}

void TouchRow(int x, int y)
{
    if (Bunbunmaru::Active() || waitingForStart || remap || !titleMenu || !TitlePanel(*titleMenu) ||
        transitionFrame < MenuFrames || SettingsTransition())
    {
        return;
    }
    const auto layout = Layout(page);
    const int top = layout.start - 4;
    if (y < top)
    {
        return;
    }
    const int row = (y - top) / layout.spacing + firstShown;
    if (row >= std::min<int>(rows[page].size(), firstShown + VisibleRows) || (page == Main && row == 1 && locked))
    {
        return;
    }
    titleMenu->cursor = row;
    if (page == Main)
    {
        // Let the selected swish reach the display before entering the destination.
        tappedRow = row;
        highlightFrames = 3;
        titleMenu->demoFramesCount = 0;
        return;
    }
    const bool adjustable = page >= Gameplay && page <= Diagnostics && !(page == Content && row == 2) &&
                            !(page == Controls && row == 2);
    if (adjustable && x < 160)
    {
        buttons |= TH_BUTTON_LEFT;
    }
    else
    {
        buttons |= TH_BUTTON_ENTER;
    }
}

void ApplyDiagnostics()
{
    Diagnostics::Apply(settings.performanceLog, settings.logCategories[0] | settings.logCategories[1] << 8);
}
void Save()
{
    if (auto *file = fopen("display.cfg", "wb"))
    {
        fwrite(&settings, sizeof(settings), 1, file);
        fclose(file);
    }
}
const char *Switch(bool enabled)
{
    return enabled ? "On" : "Off";
}
const char *Value(Page panel, int cursor, int row)
{
    switch (panel)
    {
    case Content:
        if (row == 0)
            return settings.english ? "English" : "日本語";
        return row == 1 ? (settings.newSprites ? "New" : "OG") : nullptr;
    case Gameplay:
        if (row == 4)
            return Switch(settings.gameplayBugFixes);
        if (row == 3)
            return Switch(settings.catchUp);
        if (row == 2)
            return settings.autoCollect ? "Always" : "Max Power Only";
        return row == 1 ? Switch(g_Supervisor.cfg.slowMode) : nullptr;
    case Controls:
        if (row == 0)
        {
            return Switch(settings.fire);
        }
        if (row == 1)
        {
            return Switch(settings.focus);
        }
        break;
    case Display:
        switch (row)
        {
        case 0:
            return modes[settings.mode];
        case 1:
            return Switch(settings.hitbox);
        case 2:
            return Switch(settings.quick);
        case 3:
            return settings.modern ? "Modern" : "OG";
        case 4:
            return Switch(settings.fps);
        case 5:
            return Switch(settings.rank);
        }
        break;
    case Audio:
        if (row == 3)
            return Switch(settings.allowBoost);
        return row == 2 ? Switch(g_Supervisor.cfg.playSounds) : nullptr;
    case Diagnostics:
        if (row == 0)
            return !settings.performanceLog ? "Off" : TouhouCtr::Profiler::Failed() ? "Error" : "On";
        return Switch((settings.logCategories[0] | settings.logCategories[1] << 8) & (1u << (row - 1)));
    case Keys:
        return remap && cursor == row ? "key:Press Key" : names[settings.binding[row]];
    default:
        break;
    }
    return nullptr;
}
bool DisplayDisabled(Page view, int row)
{
    // Focus hitbox, quick info, boss bar and the bottom HUD rank readout.
    return view == Display && settings.mode == Original && ((row >= 1 && row <= 3) || row == 5);
}

void Adjust(int row, int direction)
{
    if (DisplayDisabled(page, row))
        return;
    auto &cfg = g_Supervisor.cfg;
    switch (page)
    {
    case Content:
        if (row == 0)
            settings.english ^= 1;
        else if (row == 1)
            settings.newSprites ^= 1;
        else
            return;
        break;
    case Gameplay:
        if (row == 0)
        {
            cfg.lifeCount = (cfg.lifeCount + 5 + direction) % 5;
        }
        else if (row == 1)
        {
            cfg.slowMode = !cfg.slowMode;
        }
        else if (row == 2)
        {
            settings.autoCollect ^= 1;
        }
        else if (row == 3)
        {
            settings.catchUp ^= 1;
        }
        else if (row == 4)
        {
            settings.gameplayBugFixes ^= 1;
        }
        break;
    case Controls:
        if (row == 0)
        {
            settings.fire ^= 1;
        }
        if (row == 1)
        {
            settings.focus ^= 1;
        }
        break;
    case Display:
        switch (row)
        {
        case 0:
            // Keep Original at saved index 1, but group the two top layouts together.
            settings.mode = (settings.mode + 3 - direction) % 3;
            break;
        case 1:
            settings.hitbox ^= 1;
            break;
        case 2:
            settings.quick ^= 1;
            break;
        case 3:
            settings.modern ^= 1;
            break;
        case 4:
            settings.fps ^= 1;
            break;
        case 5:
            settings.rank ^= 1;
            break;
        }
        break;
    case Audio:
        if (row == 3)
        {
            settings.allowBoost ^= 1;
            if (!settings.allowBoost)
            {
                settings.bgm = std::min<int>(settings.bgm, 10);
                settings.sfx = std::min<int>(settings.sfx, 10);
            }
        }
        else if (row == 2)
        {
            cfg.playSounds = !cfg.playSounds;
        }
        else if (row < 2)
        {
            auto &volume = row ? settings.sfx : settings.bgm;
            volume = std::clamp(volume + direction, 0, settings.allowBoost ? 20 : 10);
        }
        break;
    case Diagnostics:
        if (row == 0)
            settings.performanceLog ^= 1;
        else
            settings.logCategories[(row - 1) / 8] ^= 1u << ((row - 1) % 8);
        ApplyDiagnostics();
        break;
    default:
        return;
    }
    Save();
    g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
}
} // namespace
void LoadSettings()
{
    if (auto *file = fopen("display.cfg", "rb"))
    {
        Settings stored;
        const size_t bytes = fread(&stored, 1, sizeof(stored), file);
        const int limit = stored.allowBoost ? 20 : 10;
        if (bytes >= offsetof(Settings, autoCollect) && stored.autoCollect <= 1 && stored.allowBoost <= 1 &&
            stored.catchUp <= 1 && stored.performanceLog <= 1 && stored.bgm <= limit && stored.sfx <= limit &&
            std::all_of(
                std::begin(stored.binding), std::end(stored.binding),
                [](u8 key) { return key < std::size(keys); }))
        {
            if (stored.mode >= std::size(modes))
            {
                stored.mode = TopOnly;
            }
            stored.english = stored.english == 1;
            stored.newSprites = stored.newSprites == 1;
            stored.gameplayBugFixes = bytes <= offsetof(Settings, gameplayBugFixes) || stored.gameplayBugFixes != 0;
            settings = stored;
        }
        fclose(file);
    }
    ApplyDiagnostics();
}
void ReadButtons(u32 held, u32 down)
{
    blockedKeys &= held;
    held &= ~blockedKeys;
    pressed = down;
    buttons = 0;
    if (tappedRow >= 0)
    {
        if (!titleMenu || page != Main || !TitlePanel(*titleMenu) ||
            titleMenu->cursor != tappedRow || (down & ~KEY_TOUCH))
            tappedRow = -1;
        else if (!(down & KEY_TOUCH) && highlightFrames == 0 && titleMenu->stateTimer >= 10)
        {
            buttons |= TH_BUTTON_ENTER;
            tappedRow = -1;
        }
    }
    if (Records::Active())
    {
        Records::Input(down);
        if (!Records::Returning() && Records::IsReplay())
            buttons |= Records::ReplayInput(down);
        else if (!Records::Returning() && Records::IsMusic() && (down & KEY_TOUCH))
        {
            touchPosition point;
            hidTouchRead(&point);
            MusicScreen::Touch(point.px, point.py);
        }
    }
    else if (down & KEY_TOUCH)
    {
        touchPosition point;
        hidTouchRead(&point);
        if (g_Supervisor.curState == SUPERVISOR_STATE_MAINMENU)
        {
            if (!Selection::Touch(point.px, point.py))
                TouchRow(point.px, point.py);
        }
        else if (g_Supervisor.curState == SUPERVISOR_STATE_RESULTSCREEN_FROM_GAME)
        {
            buttons |= Records::TouchPostGame(point.px, point.py);
        }
        else if (g_Supervisor.curState == SUPERVISOR_STATE_MUSICROOM)
        {
            MusicScreen::Touch(point.px, point.py);
        }
        else if (g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER &&
                 !Training::TouchReturn(point.px, point.py) && settings.mode != Original)
        {
            buttons |= Hud::TouchPause(point.px, point.py);
        }
    }
    if (held & KEY_UP)
    {
        buttons |= TH_BUTTON_UP;
    }
    if (held & KEY_DOWN)
    {
        buttons |= TH_BUTTON_DOWN;
    }
    if (held & KEY_LEFT)
    {
        buttons |= TH_BUTTON_LEFT;
    }
    if (held & KEY_RIGHT)
    {
        buttons |= TH_BUTTON_RIGHT;
    }
    const bool playing = g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER &&
                         !g_GameManager.isInPauseMenu && !g_GameManager.isInRetryMenu &&
                         !g_GameManager.replay;
    if (!playing)
    {
        latched = 0;
    }
    const Settings defaults;
    for (unsigned i = 0; i < std::size(commands); i++)
    {
        const auto key = keys[(playing ? settings : defaults).binding[i]];
        if (playing && ((i == 0 && settings.fire) || (i == 2 && settings.focus)))
        {
            if (down & key)
            {
                latched ^= commands[i];
            }
        }
        else if (held & key)
        {
            buttons |= commands[i];
        }
    }
    buttons |= latched;
}
u16 Buttons()
{
    return buttons;
}
bool TitlePanel(const MainMenu &menu)
{
    return menu.menuState == MENU_STATE_PRE_INPUT || menu.menuState == MENU_STATE_OPTIONS;
}

void CloseTitle()
{
    tappedRow = -1;
    titleMenu = nullptr;
    visible = false;
}

static bool preloadSelection;

void ResetTitle()
{
    preloadSelection = true;
    CloseTitle();
    current = {};
    previous = {};
    page = Main;
    transitionFrame = MenuFrames;
    settingsFrame = 0;
    titleTicks = 0;
    logoFrame = 0;
    titleEntrance = MenuFrames;
    remap = false;
}

bool WaitForStart(MainMenu &menu)
{
    titleMenu = &menu;
    // Wait for the first title frame to retire the startup textures.
    if (preloadSelection && menu.vms)
    {
        preloadSelection = false;
        Selection::LoadArt();
    }
    if (!waitingForStart)
    {
        return false;
    }
    if (!menu.vms)
    {
        g_CurFrameRawInput = 0;
        return false;
    }
    if (!pressed)
    {
        g_AnmManager->ExecuteScript(&menu.vms[0]);
        return true;
    }
    blockedKeys = pressed;
    pressed = 0;
    buttons = 0;
    waitingForStart = false;
    titleEntrance = 0;
    g_CurFrameRawInput = 0;
    menu.stateTimer = 0;
    g_AnmManager->SetInterruptActiveVms(menu.vms + 1, menu.vmCount - 1, 2);
    g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
    return true;
}

bool LoadTitleArt()
{
    struct PageTexture
    {
        int sprite;
        const char *path;
        unsigned width, height;
    };
    const PageTexture pages[] = {
        {ANM_OFFSET_TITLE_0, TH07_LOCALIZED("title02.bin"), 512, 256},
        {ANM_OFFSET_TITLE_6, TH07_LOCALIZED("sl_pltx.bin"), 512, 256},
        {ANM_OFFSET_TITLE_7, TH07_LOCALIZED("sl_text.bin"), 256, 256},
    };
    for (const auto &page : pages)
    {
        std::unique_ptr<u8, decltype(&free)> data(FileSystem::OpenFile(page.path, 1), free);
        if (!data || g_LastFileSize != page.width * page.height * 2)
            return false;
        const auto *sprite = g_AnmManager->GetSprite(page.sprite);
        auto *device = g_Supervisor.gfxDevice;
        device->BindTexture(g_AnmManager->textures[sprite->sourceFileIndex]);
        device->SetTextureImage(page.width, page.height, PIXEL_RGBA, PIXEL_TILED_RGBA4, data.get());
    }
    return true;
}

static u8 loadedLanguage;

void OpenOptions()
{
    loadedLanguage = settings.english;
    page = Options;
    remap = false;
}
void UpdateOptions(MainMenu &menu)
{
    if (Bunbunmaru::Active())
    {
        Bunbunmaru::Input();
        return;
    }
    ++menu.stateTimer;
    if (remap)
    {
        for (unsigned i = 0; i < std::size(keys); i++)
        {
            if (!(pressed & keys[i]))
            {
                continue;
            }
            auto &target = settings.binding[menu.cursor];
            for (auto &key : settings.binding)
            {
                if (key == i)
                {
                    key = target;
                }
            }
            target = i;
            remap = false;
            Save();
            break;
        }
        pressed = 0;
        return;
    }
    const int count = rows[page].size();
    menu.MoveCursorVertical(count);
    if (count <= VisibleRows)
        firstShown = 0;
    else
        firstShown = std::clamp(firstShown, std::max(0, int(menu.cursor) - VisibleRows + 1),
                                std::min(int(menu.cursor), count - VisibleRows));
    const bool select = WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU);
    const bool back = WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU);
    int row = menu.cursor;
    if (!back && page == Options && select && row == count - 1)
    {
        Bunbunmaru::Check();
        return;
    }
    if (back)
    {
        if (page == Options)
        {
            if (loadedLanguage != settings.english)
            {
                static_cast<Renderer *>(g_Supervisor.gfxDevice)->Finish();
                Selection::Close();
                AsciiManager::DeletedCallback(&g_AsciiManager);
                if (AsciiManager::AddedCallback(&g_AsciiManager) != ZUN_SUCCESS ||
                    !LoadTitleArt() || !LoadMenuArt() || !Records::ReloadArt() || !Selection::LoadArt())
                {
                    TouhouCtr::Log::Error("Failed to reload localized menu art");
                    g_Supervisor.curState = SUPERVISOR_STATE_EXIT_ERROR;
                    return;
                }
            }
            menu.SetMenuState(MENU_STATE_PRE_INPUT);
            menu.cursor = MENU_CURSOR_PREINPUT_OPTIONS;
            page = Main;
        }
        else if (page == Keys)
        {
            page = Controls;
            menu.cursor = 2;
        }
        else
        {
            menu.cursor = page - Gameplay;
            page = Options;
        }
        g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
        return;
    }
    if (page == Options && row == count - 1)
    {
        return;
    }
    if (page == Options && select)
    {
        page = Page(Gameplay + row);
        menu.cursor = 0;
        firstShown = 0;
    }
    else if (page == Content && row == 2 && select)
    {
        settings = Settings{};
        g_Supervisor.cfg.lifeCount = 2;
        g_Supervisor.cfg.playSounds = 1;
        g_Supervisor.cfg.slowMode = 0;
        ApplyDiagnostics();
        Save();
    }
    else if (page == Controls && row == 2 && select)
    {
        page = Keys;
        menu.cursor = 0;
    }
    else if (page == Keys && select)
    {
        remap = true;
        pressed = 0;
    }
    else
    {
        if (WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_LEFT))
        {
            Adjust(row, -1);
        }
        else if (select || WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_RIGHT))
        {
            Adjust(row, 1);
        }
        return;
    }
    g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
}
bool DrawMenu(MainMenu &menu)
{
    if (!TitlePanel(menu))
    {
        logoFrame = 0;
        transitionFrame = MenuFrames;
        settingsFrame = 0;
        current = {};
        titleEntrance = MenuFrames;
        return false;
    }
    if (menu.menuState == MENU_STATE_PRE_INPUT)
    {
        if (Records::Returning())
        {
            logoFrame = logoFrames;
            titleEntrance = MenuFrames;
        }
        page = Main;
    }
    visible = true;
    if (current.page != page)
    {
        previous = current;
        if (previous.page == Main || page == Main)
        {
            transitionFrame = MenuFrames;
        }
        else
        {
            settingsFrame = PanelEntranceFrames;
            transitionFrame = 0;
        }
        titleEntrance = MenuFrames;
    }
    if (rows[page].size() <= VisibleRows)
        firstShown = 0;
    current = {page, menu.cursor, firstShown};
    locked = !g_GameManager.HasReachedMaxClearsAnyShotType();
    return true;
}
static float TitleRowProgress(int frame, int index, int count)
{
    constexpr int stagger = 6;
    const float delay = float(stagger * index) / std::max(1, count - 1);
    const float t = std::clamp((frame - delay) / (MenuFrames - stagger), 0.f, 1.f);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

static void DrawPanel(Panel panel, int slide, unsigned opacity, int elapsed, int panelY = 0)
{
    const auto [view, cursor, first] = panel;
    // Same padded label coordinates as TH06's CtrPresentation.
    const int count = std::min<int>(rows[view].size(), first + VisibleRows);
    const auto [start, spacing] = Layout(view);
    if (view != Main)
    {
        Label(titles[view], 160 + slide, 6 + panelY, false, false, 1, opacity);
    }
    for (int i = first; i < count; ++i)
    {
        const bool disabled = (view == Main && i == 1 && locked) || DisplayDisabled(view, i);
        const bool selected = cursor == i && !disabled;
        // TH07 title01.anm uses white faces at full and 8/15 alpha.
        unsigned alpha = selected ? opacity : opacity * 8 / 15;
        const int offset = selected && view != Main ? -2 : 0;
        const int y = start + (i - first) * spacing + offset + panelY;
        const float t = view == Main ? TitleRowProgress(elapsed, i, count) : 1.f;
        const int rowX = slide - int(225 * (1 - t));
        alpha = unsigned(alpha * t);
        if (view == Main && selected)
        {
            const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(alpha / 255.f);
            Ctr::ScreenBatch::Blit(HudImage("title-swish"), rowX, y - 11, tint);
        }
        const int x = view == Main ? 24 : 22;
        // TH06 draws at 315 - tile width - 5, including both 5px gutters.
        const int right = 305 + rowX + offset;
        if (view == Options && i == count - 1)
            Bunbunmaru::DrawLabel(x + rowX + offset, y, selected, alpha);
        else
            Label(rows[view][i], x + rowX + offset, y, selected, disabled, 0, alpha);
        if (const char *value = Value(view, cursor, i))
        {
            if (view == Keys)
            {
                Label(value, 196 + rowX + offset, y, selected, false, 0, alpha);
            }
            else
            {
                Label(value, right, y, selected, disabled, 2, alpha);
            }
        }
        if (view == Gameplay && i == 0)
        {
            Number(g_Supervisor.cfg.lifeCount + 1, right, y, selected, alpha);
        }
        if (view == Audio && i < 2)
        {
            Number((i ? settings.sfx : settings.bgm) * 10, right - 19, y, selected, alpha);
            Label("%", right, y, selected, false, 2, alpha);
        }
    }
    if (first > 0 || count < int(rows[view].size()))
    {
        const u32 color = TouhouCtr::Rgba(255, 255, 255, opacity);
        const int last = start + (count - 1 - first) * spacing + panelY;
        if (first > 0)
            Ctr::ScreenBatch::Triangle(300 + slide, start - 4 + panelY, 308 + slide, start - 4 + panelY, 304 + slide, start - 10 + panelY, color);
        if (count < int(rows[view].size()))
            Ctr::ScreenBatch::Triangle(300 + slide, last + 22, 308 + slide, last + 22, 304 + slide, last + 28, color);
    }
    if (view == Main)
        Bunbunmaru::DrawVersion(slide, opacity);
}

float LogoDrop()
{
    const float t = float(logoFrame) / logoFrames;
    const float progress = t * t * t * (10 + t * (6 * t - 15));
    return 224 * (1 - progress);
}

void DrawTitleUnderlay(bool replay)
{
    Ctr::ScreenBatch::Blit(HudImage("title-backdrop"), 0, 0);
    DrawTitleSnow();
    DrawPanel({Main, replay ? MENU_CURSOR_PREINPUT_REPLAY :
                      Records::IsMusic() ? MENU_CURSOR_PREINPUT_MUSICROOM : MENU_CURSOR_PREINPUT_RESULTS},
              0, 255, MenuFrames);
}

void PresentMenu()
{
    if (!visible)
    {
        return;
    }
    visible = false;
    ++titleTicks;
    logoFrame = std::min(logoFrames, logoFrame + 1);
    titleEntrance = std::min(MenuFrames, titleEntrance + 1);
    Ctr::ScreenBatch::Blit(HudImage("title-backdrop"), 0, 0);
    DrawTitleSnow();
    if (current.page == Main && waitingForStart)
    {
        const int pulse = 189 + int(65 * std::sin(titleTicks * .055f));
        Label("Press any button", 160, 112, false, false, 1, pulse);
        return;
    }
    if (SettingsTransition())
    {
        const bool returning = current.page == Main;
        if (returning)
            settingsFrame = std::max(0, settingsFrame - PanelReturnStep);
        const float titleAlpha = 1 - PanelBackdropOpacity(settingsFrame);
        const auto motion = PanelMotion(settingsFrame, 5);
        DrawPanel(returning ? current : previous, 0, unsigned(255 * titleAlpha), MenuFrames);
        DrawPanel(returning ? previous : current, 0, unsigned(255 * motion.opacity), MenuFrames,
                  int(20 * motion.remaining));
        if (!returning)
            ++settingsFrame;
        return;
    }
    if (transitionFrame < MenuFrames)
    {
        const float t = float(transitionFrame) / MenuFrames;
        const float progress = t * t * (3 - 2 * t);
        ++transitionFrame;
        const int distance = current.page < previous.page ? 320 : -320;
        const int slide = int(distance * progress);
        DrawPanel(previous, slide, unsigned(255 * (1 - progress)), MenuFrames);
        DrawPanel(current, slide - distance, unsigned(255 * progress), MenuFrames);
        return;
    }
    DrawPanel(current, 0, 255, titleEntrance);
    Bunbunmaru::Draw();
    if (tappedRow == current.cursor && highlightFrames > 0)
        --highlightFrames;
}
} // namespace Ctr
