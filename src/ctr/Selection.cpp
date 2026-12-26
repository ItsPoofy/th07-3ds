#include <touhou_ctr/Log.hpp>
#include "Selection.hpp"
#include "AnmIdx.hpp"
#include "AssetRoot.hpp"
#include "Controller.hpp"
#include "Display.hpp"
#include "GameManager.hpp"
#include "GameplayHud.hpp"
#include "MainMenu.hpp"
#include "Menu.hpp"
#include "PracticeArt.hpp"
#include "Renderer.hpp"
#include "ResultScreen.hpp"
#include "SoundPlayer.hpp"
#include "Training.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>

namespace Ctr::Selection
{
namespace
{
constexpr float PromptTop = 1.f, PromptScale = .75f;
constexpr float ChoiceCenter = 130.f;
constexpr float CardCenter = 10.f + 47.f / 2;
constexpr float CardSpacing = 49.f;

constexpr float ChoiceTop(int index, int count)
{
    return ChoiceCenter - CardCenter + (index - (count - 1) * .5f) * CardSpacing;
}
enum Page
{
    None,
    Mode,
    Difficulty,
    Character,
    Shot,
    Practice
};
Page PageFor(int state)
{
    switch (state)
    {
    case MENU_STATE_NORMAL_SELECT_DIFFICULTY:
    case MENU_STATE_PRACTICE_SELECT_DIFFICULTY:
    case MENU_STATE_EXTRA_SELECT_DIFFICULTY:
        return Difficulty;
    case MENU_STATE_NORMAL_SELECT_CHARACTER:
    case MENU_STATE_PRACTICE_SELECT_CHARACTER:
    case MENU_STATE_EXTRA_SELECT_CHARACTER:
        return Character;
    case MENU_STATE_NORMAL_SELECT_SHOTTYPE:
    case MENU_STATE_PRACTICE_SELECT_SHOTTYPE:
    case MENU_STATE_EXTRA_SELECT_SHOTTYPE:
        return Shot;
    case MENU_STATE_SELECT_PRACTICE_STAGE:
        return Practice;
    default:
        return None;
    }
}

C3D_Tex atlas{};
Tex3DS_SubTexture tiles[31];
char totals[6][6][5][32];
Page page = None, previous = None;
int level, hero, shot, stage, direction, frame, turn;
struct Portrait
{
    float weight, x;
};
Portrait origins[3];
int touched = -1;
bool extra, prompt, yes;
int selectedMode, priorLevel, levelFrame = MenuFrames;
constexpr int TurnFrames = 8;
int promptFrame;
bool closingPracticePrompt, acceptPracticePrompt;
int practicePromptCloseFrame;
float practicePromptCloseOpacity;
float titleOpacity;

float Ease(int tick, int duration)
{
    const float t = std::clamp(float(tick) / duration, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

Portrait Blend(int i)
{
    const float t = Ease(turn, TurnFrames);
    const float weight = i == hero ? 1.f : 0.f;
    const float end = i == hero ? 0.f : -direction * 74.f;
    return {origins[i].weight * (1 - t) + weight * t, origins[i].x * (1 - t) + end * t};
}

int StageCount()
{
    if (Training::FullyUnlocked())
        return 6;
    const int count = g_GameManager.clrd[hero * 2 + shot].difficultyClearedWithoutRetries[level];
    return std::clamp(count, 1, 6);
}

int DifficultyCount()
{
    if (Training::Custom())
    {
        return 6;
    }
    return extra ? (g_GameManager.HasUnlockedPhantasmAndMaxClears() ? 2 : 1) : 4;
}

int ShotCenter()
{
    return hero == 2 ? 94 : 226;
}

bool Available(int player, int weapon)
{
    if (Training::Custom() && Training::FullyUnlocked())
        return true;
    if (level == 4)
    {
        return g_GameManager.HasReachedMaxClearsAnyDifficulty(player * 2 + weapon);
    }
    if (level == 5)
    {
        return g_GameManager.HasUnlockedPhantasm(player * 2 + weapon);
    }
    return true;
}

void Draw(TouhouCtr::ScreenImage image, float x, float y, float scale, float opacity)
{
    if (opacity <= 0)
    {
        return;
    }
    if (scale == 1.f)
    {
        x = std::round(x);
        y = std::round(y);
    }
    const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(std::min(1.f, opacity));
    Ctr::ScreenBatch::Blit(image, x, y, tint, scale, scale);
}

void Tile(int id, float center, float y, float scale = 1, float opacity = 1)
{
    const float left = center - tiles[id].width * scale / 2;
    Draw({&atlas, &tiles[id]}, left, y, scale, opacity);
}

void Sprite(Renderer &renderer, int id, float center, float y, float scale, float opacity)
{
    const auto &s = *g_AnmManager->GetSprite(id);
    if (unsigned(s.sourceFileIndex) >= MAX_TEXTURES || opacity <= 0)
    {
        return;
    }
    auto *texture = renderer.PortraitTexture(g_AnmManager->textures[s.sourceFileIndex]);
    if (!texture)
    {
        return;
    }
    Tex3DS_SubTexture sub{u16(s.widthPx),  u16(s.heightPx), s.uvStart.x,
                          1 - s.uvStart.y, s.uvEnd.x,       1 - s.uvEnd.y};
    Draw({texture, &sub}, center - sub.width * scale / 2, y, scale, opacity);
}

void Bitmap(const char *text, float center, float y, float height, float opacity)
{
    const float scale = height / 16;
    float x = center - (14 * strlen(text) + 2) * scale / 2;
    for (; *text; ++text, x += 14 * scale)
    {
        unsigned c = static_cast<unsigned char>(*text);
        if (c == ' ')
        {
            continue;
        }
        if (c < 32 || c > 126)
        {
            c = '?';
        }
        const float u = tiles[24].left + (c % 16) * 16.f / 1024;
        const float v = tiles[24].top - (c / 16 - 2) * 16.f / 512;
        Tex3DS_SubTexture sub{16, 16, u, v, u + 16.f / 1024, v - 16.f / 512};
        Draw({&atlas, &sub}, x, y, scale, opacity);
    }
}

void Scores(float progress)
{
    const float x = 132 - 270 * (1 - progress);
    const char *players[] = {"REIMU", "MARISA", "SAKUYA"};
    char text[40];
    snprintf(text, sizeof(text), "%s - SHOT %c", players[hero], 'A' + shot);
    Bitmap(text, x, 104, 13.5f, progress);
    const bool practice = g_GameManager.practice && level < 4;
    Bitmap(practice ? "BEST STAGE" : "BEST TOTAL", x, 124, 11, progress);
    const int player = hero * 2 + shot;
    for (int i = 0; i < (practice ? 6 : 5); ++i)
    {
        if (practice)
        {
            snprintf(text, sizeof(text), "STAGE %d %08u0", i + 1,
                     unsigned(g_GameManager.pscr[player][i][level].score));
            const bool dim = page == Practice && stage != i;
            Bitmap(text, x, 143 + i * 14, 10.5f, progress * (dim ? .5f : 1.f));
        }
        else
        {
            Bitmap(totals[level][player][i], x, 143 + i * 16, 10.5f, progress);
        }
    }
}

float Amount(Page threshold)
{
    const float t = SlideProgress(frame);
    return (previous >= threshold ? 1 - t : 0) + (page >= threshold ? t : 0);
}
} // namespace

void LoadScores(ScoreDat *scores)
{
    for (int d = 0; d < 6; ++d)
    {
        for (int player = 0; player < 6; ++player)
        {
            ScoreListNode head;
            ResultScreen::GetHighScore(scores, &head, player, d, nullptr);
            auto *node = head.next;
            for (int i = 0; i < 5; ++i)
            {
                auto &line = totals[d][player][i];
                if (node && node->data)
                {
                    const auto &run = *node->data;
                    snprintf(line, sizeof(line), "%d %-8.8s %08u%d", i + 1, run.name,
                             unsigned(run.score), std::clamp(int(run.numRetries), 0, 9));
                    node = node->next;
                }
                else
                {
                    snprintf(line, sizeof(line), "%d -------- 000000000", i + 1);
                }
            }
            ResultScreen::FreeAllScores(&head);
        }
    }
}

bool ArtLoaded()
{
    return atlas.data != nullptr;
}

bool LoadArt()
{
    if (ArtLoaded())
        return true;
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("selection.bin"), "rb"),
                                                  fclose);
    if (!file)
    {
        TouhouCtr::Log::Error("Cannot open selection.bin");
        return false;
    }
    for (auto &tile : tiles)
    {
        u16 box[4];
        if (fread(box, sizeof(box), 1, file.get()) != 1)
        {
            TouhouCtr::Log::Error("Short selection.bin header");
            return false;
        }
        const auto [x, y, w, h] = box;
        tile = {w, h, x / 1024.f, 1 - y / 512.f, (x + w) / 1024.f, 1 - (y + h) / 512.f};
    }
    if (!C3D_TexInit(&atlas, 1024, 512, GPU_RGBA4))
    {
        TouhouCtr::Log::Error("Selection needs 1024 KiB, linear free %lu KiB",
                              static_cast<unsigned long>(linearSpaceFree() / 1024));
        return false;
    }
    if (fread(atlas.data, atlas.size, 1, file.get()) != 1)
    {
        Close();
        TouhouCtr::Log::Error("Short selection.bin pixels");
        return false;
    }
    C3D_TexFlush(&atlas);
    C3D_TexSetFilter(&atlas, GPU_LINEAR, GPU_LINEAR);
    if (!PracticeArt::Load())
    {
        Close();
        return false;
    }
    return true;
}

void Close()
{
    PracticeArt::Close();
    if (atlas.data)
    {
        C3D_TexDelete(&atlas);
        atlas = {};
    }
    page = previous = None;
    titleOpacity = 0;
    touched = -1;
    prompt = closingPracticePrompt = false;
}

bool Active()
{
    return page != None;
}

bool ReturningToTitle(const MainMenu &menu)
{
    return PageFor(menu.menuState) == Difficulty && menu.menuSubState == MENU_SUBSTATE_SELECT_RETURN_TITLE;
}

float TitleOpacity()
{
    return titleOpacity;
}

bool Capture(MainMenu &menu)
{
    // Keep the outgoing page intact even after Training has closed its mode picker.
    if (ReturningToTitle(menu))
    {
        titleOpacity = 1 - PanelBackdropOpacity(PanelEntranceFrames - menu.inputDelayTimer * PanelReturnStep);
        return true;
    }
    titleOpacity = 0;
    const auto next = Training::Choosing() ? Mode : PageFor(menu.menuState);
    if (next != None && !ArtLoaded() && !LoadArt())
    {
        menu.SetMenuState(MENU_STATE_PRE_INPUT);
        return false;
    }
    if (next == Mode)
    {
        selectedMode = Training::ModeIndex();
    }
    if (next != page)
    {
        previous = page;
        levelFrame = MenuFrames;
        page = next;
        frame = previous == None && next > Difficulty ? MenuFrames : 0;
        if (previous != Character || next != Shot)
        {
            turn = MenuFrames;
        }
        prompt = closingPracticePrompt = false;
        touched = -1;
    }
    else
    {
        frame = std::min(frame + 1, MenuFrames);
        turn = std::min(turn + 1, MenuFrames);
    }
    if (page == None)
    {
        return false;
    }
    extra = menu.menuState == MENU_STATE_EXTRA_SELECT_DIFFICULTY;
    if (page == Difficulty)
    {
        const int chosen = (extra ? 4 : 0) + std::clamp(int(menu.cursor), 0, DifficultyCount() - 1);
        if (Training::Custom() && frame > 0 && (level >= 4) != (chosen >= 4))
        {
            priorLevel = level;
            levelFrame = 0;
        }
        else
        {
            levelFrame = std::min(MenuFrames, levelFrame + 1);
        }
        level = chosen;
    }
    else if (page != Mode)
    {
        level = std::clamp(int(g_Supervisor.cfg.defaultDifficulty), 0, 5);
    }
    if (page == Character)
    {
        const int chosen =
            std::clamp(menu.menuSubState == MENU_SUBSTATE_SELECT_INIT && !menu.stateTimer
                           ? int(g_GameManager.character)
                           : int(menu.cursor),
                       0, 2);
        if (hero != chosen && frame > 0)
        {
            // Restart from the currently visible blend when the player taps rapidly.
            for (int i = 0; i < 3; ++i)
            {
                origins[i] = Blend(i);
            }
            direction = (chosen + 3 - hero) % 3 == 1 ? 1 : -1;
            if (origins[chosen].weight == 0)
            {
                origins[chosen].x = direction * 74.f;
            }
            turn = 0;
        }
        hero = chosen;
    }
    else if (page >= Shot)
    {
        hero = std::clamp(int(g_GameManager.character), 0, 2);
        const bool initialized = menu.stateTimer || menu.menuSubState != MENU_SUBSTATE_SELECT_INIT;
        shot = std::clamp(
            page == Shot && initialized ? int(menu.cursor) : int(g_GameManager.shotType), 0, 1);
        stage = std::clamp(int(menu.cursor), 0, 5);
    }
    return true;
}

bool Touch(int x, int y)
{
    if (!Active())
    {
        return false;
    }
    if (prompt)
    {
        if (Training::SetupVisible() && (closingPracticePrompt || promptFrame < 4))
            return true;
        if (y >= 110 && y < 170 && x >= 40 && x < 280)
        {
            touched = x < 160 ? 0 : 1;
        }
        return true;
    }
    if (Training::Touch(x, y))
    {
        return true;
    }
    if (Training::Custom() && page == Difficulty)
    {
        const int count = level < 4 ? 4 : 2;
        const int top = 38 + (4 - count) * 24;
        if (x < 38 || x >= 282)
        {
            touched = -2;
        }
        else if (y >= top && y < top + count * 49)
        {
            touched = (level >= 4 ? 4 : 0) + (y - top) / 49;
        }
        return true;
    }
    if (y < 35)
    {
        return true;
    }
    switch (page)
    {
    case Difficulty: {
        const int top = extra ? 38 + (4 - DifficultyCount()) * 24 : 38;
        if (y >= top && y < top + DifficultyCount() * 49)
        {
            touched = (y - top) / 49;
        }
        break;
    }
    case Character:
        touched = x * 3 / 320;
        break;
    case Shot:
        if (std::abs(x - ShotCenter()) < 87 && y < 205)
        {
            touched = (y - 35) / 85;
        }
        break;
    case Practice:
        if (y >= 42 && y < 42 + StageCount() * 24 && std::abs(x - (hero == 0 ? 200 : 120)) < 82)
        {
            touched = (y - 42) / 24;
        }
        break;
    default:
        break;
    }
    return true;
}

void Ask()
{
    prompt = true;
    yes = false;
    promptFrame = 0;
    closingPracticePrompt = false;
}
bool Input(MainMenu &menu)
{
    if (Training::Choosing() || (Training::SetupVisible() && !prompt))
    {
        return false;
    }
    const auto target = PageFor(menu.menuState);
    const int tap = touched;
    touched = -1;
    if (target == None || page != target ||
        (!prompt && menu.menuSubState != MENU_SUBSTATE_SELECT_INPUT))
    {
        return false;
    }
    if (prompt)
    {
        if (Training::SetupVisible())
        {
            if (closingPracticePrompt)
            {
                if (++practicePromptCloseFrame < MenuFrames)
                    return true;
                prompt = closingPracticePrompt = false;
                if (acceptPracticePrompt)
                {
                    Training::ConfirmStart();
                    return false;
                }
                return true;
            }

            ++promptFrame;
            if (promptFrame < 4)
                return true;
            const bool back = WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU);
            if (!back && WAS_PRESSED_RAW(TH_BUTTON_DIRECTION))
            {
                yes = !yes;
                g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
            }
            if (!back && tap >= 0)
                yes = tap == 0;
            if (back || tap >= 0 || WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
            {
                acceptPracticePrompt = !back && yes;
                closingPracticePrompt = true;
                practicePromptCloseFrame = 0;
                practicePromptCloseOpacity = Ease(promptFrame + 1, 9);
                if (!acceptPracticePrompt)
                    g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
            }
            return true;
        }

        ++promptFrame;
        if (WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU))
        {
            prompt = false;
            g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
            return true;
        }
        if (WAS_PRESSED_RAW(TH_BUTTON_DIRECTION))
        {
            yes = !yes;
            g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
        }
        if (tap >= 0)
        {
            yes = tap == 0;
        }
        if (tap < 0 && !WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
        {
            return true;
        }
        prompt = false;
        if (!yes)
        {
            g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
            return true;
        }
        if (Training::SetupVisible())
        {
            Training::ConfirmStart();
            return false;
        }
        g_CurFrameRawInput = TH_BUTTON_ENTER;
        g_LastFrameRawInput &= ~TH_BUTTON_SELECTMENU;
        return false;
    }
    if (tap == -2 && page == Difficulty)
    {
        g_CurFrameRawInput = TH_BUTTON_RIGHT;
        g_LastFrameRawInput &= ~TH_BUTTON_RIGHT;
        return false;
    }
    if (tap >= 0)
    {
        if ((page == Character && !Available(tap, 0) && !Available(tap, 1)) ||
            (page == Shot && !Available(hero, tap)))
        {
            return true;
        }
        menu.cursor = tap;
        if (page == Shot)
        {
            shot = tap;
        }
        if (page == Practice)
        {
            stage = tap;
        }
        g_CurFrameRawInput = TH_BUTTON_ENTER;
        g_LastFrameRawInput &= ~TH_BUTTON_SELECTMENU;
    }
    if ((page == Practice || (page == Shot && !g_GameManager.practice)) &&
        WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
    {
        Ask();
        g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
        return true;
    }
    return false;
}

void DrawTop(Renderer &renderer)
{
    const float characters = Amount(Character);
    const float weapons = Amount(Shot);
    Ctr::ScreenBatch::Solid(0, 0, 0, 400, 240, TouhouCtr::Rgba(9, 4, 28, 89));
    constexpr int descriptionTop = 107;
    const float mode = Amount(Mode) - Amount(Difficulty);
    const float practice = Training::Custom() ? Amount(Practice) : 0;
    if (mode > 0)
    {
        const float x = 200 + (previous == None ? 400 : -400) * (1 - mode);
        PracticeArt::Image(selectedMode ? "title1" : "title0", x, 5, mode);
        PracticeArt::Image(selectedMode ? "desc1" : "desc0", x, descriptionTop, mode);
        PracticeArt::Image(selectedMode ? "note1" : "note0", x, descriptionTop + 29, mode);
    }
    if (characters > 0)
    {
        const auto dark = TouhouCtr::Rgba(11, 3, 27, int(172 * characters));
        const auto clear = TouhouCtr::Rgba(11, 3, 27, 0);
        Ctr::ScreenBatch::Rectangle(0, 0, 0, 310, 240, dark, clear, dark, clear);
        const float cx = 328 + 200 * (1 - characters) - 240 * practice;
        for (int i = 0; i < 3; ++i)
        {
            const auto pose = Blend(i);
            if (pose.weight <= 0)
            {
                continue;
            }
            const float opacity = characters * pose.weight;
            Sprite(renderer, ANM_OFFSET_TITLE_3 + i * 5, cx + pose.x, 0, .5f, opacity);
            Sprite(renderer, ANM_OFFSET_TITLE_6 + i, 130 - 42 * practice + 320 * (1 - characters),
                   42 + 111 * practice, .88f - .24f * practice, opacity);
            const int profile = 18 + i * 2;
            Tile(profile, 23 + tiles[profile].width * .5f + 320 * (1 - characters - weapons), 101,
                 1, opacity * (1 - weapons));
        }
    }
    const float entering = Amount(Difficulty);
    const float incoming = 400 * (1 - entering);
    const float flip = SlideProgress(levelFrame);
    auto drawLevel = [&](int id, float visibility) {
        const float x = 200 - 70 * characters - 40 * practice + incoming;
        const float scale = 1 - .36f * characters;
        const float titleAlpha = entering * visibility;
        const float descAlpha = (entering - characters) * visibility;
        if (Training::Custom() && !Training::DifficultyUnlocked(id))
        {
            PracticeArt::Image("lockedTitle", x, 5, titleAlpha * .52f, scale);
            PracticeArt::Image("lockedDesc", 200 + incoming, descriptionTop, descAlpha * .52f);
            return;
        }
        Tile(id * 3, x, 5, scale, titleAlpha);
        Tile(id * 3 + 1, 200 + incoming, descriptionTop, 1, descAlpha);
    };
    if (flip < 1)
    {
        drawLevel(priorLevel, 1 - flip);
    }
    drawLevel(level, flip);
    if (weapons > practice)
    {
        Scores(weapons - practice);
    }
    if (practice > 0)
    {
        const char *types[] = {"shot0", "shot1", "shot2", "shot3", "shot4", "shot5"};
        PracticeArt::Image(types[hero * 2 + shot], 88, 202, practice);
        Training::DrawSummary(practice);
    }
}

void DrawBottom(Renderer &renderer)
{
    const float characters = Amount(Character);
    const float weapons = Amount(Shot);
    const float practice = Amount(Practice);
    const float difficulty = Amount(Difficulty) - characters;
    const float mode = Amount(Mode) - Amount(Difficulty);
    const float difficultyX = 160 + 320 * (1 - Amount(Difficulty) - characters);
    // Keep the committed shot character during the return slide, even if the cursor moves.
    const float swap = g_GameManager.character == CHAR_MARISA ? weapons : 0.f;
    Ctr::ScreenBatch::Solid(0, 0, 0, 320, 240, TouhouCtr::Rgba(9, 4, 28, 140));
    if (mode > 0)
    {
        const float x = 160 + (previous == None ? 320 : -320) * (1 - mode);
        PracticeArt::Image("prompt", x, PromptTop, mode, PromptScale);
        for (int i = 0; i < 2; ++i)
        {
            PracticeArt::Image(i ? "mode1" : "mode0", x, ChoiceTop(i, 2),
                               mode * (selectedMode == i ? 1 : .63f));
        }
    }
    if (difficulty > 0)
    {
        auto drawLevels = [&](int selected, float x, float alpha) {
            const int count =
                selected < 4                                                            ? 4
                : Training::Custom() || g_GameManager.HasUnlockedPhantasmAndMaxClears() ? 2
                                                                                        : 1;
            for (int i = 0; i < count; ++i)
            {
                const int id = i + (selected >= 4 ? 4 : 0);
                const float y = count == 4 ? 28 + i * CardSpacing : ChoiceTop(i, count);
                if (Training::Custom() && !Training::DifficultyUnlocked(id))
                {
                    PracticeArt::Image("lockedCard", x, y,
                                       alpha * (id == selected ? .52f : .28f));
                }
                else
                {
                    Tile(3 * id + 2, x, y, 1, alpha * (id == selected ? 1 : .63f));
                }
            }
        };
        const float t = SlideProgress(levelFrame);
        const int sign = level >= 4 ? 1 : -1;
        if (t < 1)
        {
            drawLevels(priorLevel, difficultyX - sign * 320 * t, difficulty * (1 - t));
        }
        drawLevels(level, difficultyX + sign * 320 * (1 - t), difficulty * t);
        if (Training::Custom())
        {
            DrawCursor(difficultyX - 138, ChoiceCenter, 3.14159265f, difficulty);
            DrawCursor(difficultyX + 138, ChoiceCenter, 0, difficulty);
        }
    }
    if (characters > 0 && practice < 1)
    {
        for (int i = 0; i < 3; ++i)
        {
            float slot = i;
            if (i == CHAR_REIMU)
                slot += swap;
            else if (i == CHAR_MARISA)
                slot -= swap;
            const float x = 320 * (1 - characters - practice) + (slot + .5f) * 320 / 3;
            const float weight = Blend(i).weight;
            const bool enabled = Available(i, 0) || Available(i, 1);
            const float opacity = enabled ? 1.f : .35f;
            Tile(19 + i * 2, x, 0, 1, opacity * ((48 + 207 * weight) / 255));
            const int strength = int((78 + 98 * weight) * opacity * characters * (1 - practice));
            const u32 colors[] = {TouhouCtr::Rgba(111, 6, 52, strength),
                                  TouhouCtr::Rgba(196, 146, 36, strength),
                                  TouhouCtr::Rgba(25, 53, 112, strength)};
            const auto edge = TouhouCtr::Rgba(12, 6, 32, 0);
            // Share column boundaries and keep the backdrop out of the bottom row.
            const float left = std::round(x - 160.f / 3);
            const float width = std::round(x + 160.f / 3) - left;
            const float visible = characters * (1 - practice);
            const int alpha = int(255 * visible);
            const float light = enabled ? 1 + weight : 1;
            const u32 foot[] = {TouhouCtr::Rgba(46 * light, 4 * light, 21 * light, alpha),
                                TouhouCtr::Rgba(73 * light, 51 * light, 9 * light, alpha),
                                TouhouCtr::Rgba(10 * light, 22 * light, 48 * light, alpha)};
            Ctr::ScreenBatch::Rectangle(left, 151, 0, width, 62, edge, edge, colors[i], colors[i]);
            Ctr::ScreenBatch::Rectangle(left, 213, 0, width, 27, colors[i], colors[i], foot[i], foot[i]);
            Sprite(renderer, ANM_OFFSET_TITLE_6 + i, x, 208, .41f,
                   opacity * ((128 + 127 * weight) / 255));
        }
    }
    if (weapons > 0 && practice < 1)
    {
        const float x = ShotCenter() + (hero == 2 ? -320 : 320) * (1 - weapons) - 320 * practice;
        for (int i = 0; i < 2; ++i)
        {
            const float opacity = Available(hero, i) ? (i == shot ? 1 : .54f) : .22f;
            Tile(25 + hero * 2 + i, x, 35 + i * 85, i == shot ? 1.f : 166.f / 174,
                 opacity * weapons);
        }
    }
    if (practice > 0 && Training::Custom())
    {
        Training::DrawControls(practice);
    }
    else if (practice > 0 && level < 4)
    {
        const float center = (hero == 0 ? 200 : 120) + 320 * (1 - practice);
        for (int i = 0; i < 6; ++i)
        {
            const bool enabled = i < StageCount();
            const int alpha = int(255 * practice * (enabled ? (stage == i ? 1 : .55f) : .28f));
            PracticeArt::Text("STAGE " + std::to_string(i + 1), center, 45 + i * 24, 155, 0,
                              TouhouCtr::Rgba(255, 255, enabled && stage == i ? 128 : 255, alpha));
        }
    }
    Sprite(renderer, ANM_OFFSET_TITLE_7, difficultyX, PromptTop, PromptScale, difficulty);
    Sprite(renderer, ANM_OFFSET_TITLE_7 + 1, 160 + 320 * (1 - characters - weapons), PromptTop, PromptScale,
           characters * (1 - weapons));
    Sprite(renderer, ANM_OFFSET_TITLE_7 + 2, 160 + 320 * (1 - weapons - practice), PromptTop, PromptScale,
           weapons * (1 - practice));
    if (!Training::Custom())
    {
        Sprite(renderer, ANM_OFFSET_TITLE_7 + 3, 160 + 320 * (1 - practice), PromptTop, PromptScale, practice);
    }
    if (prompt)
    {
        const float t = closingPracticePrompt
                            ? practicePromptCloseOpacity * (1 - SlideProgress(practicePromptCloseFrame))
                            : Ease(promptFrame + 1, 9);
        Ctr::ScreenBatch::Solid(0, 0, 0, 320, 240, TouhouCtr::Rgba(0, 0, 0, int(217 * t)));
        const auto choice = [t](const char *name, float center, float y, bool selected,
                                float opacity) {
            const auto image = HudImage(name);
            if (!image.subtex)
            {
                return;
            }
            const float scale = selected ? 1.08f : 1.f;
            // Odd-width glyphs land on texel boundaries when centered at half pixels.
            const float left = center - image.subtex->width * scale / 2;
            Draw(image, left, y - (selected ? 2 : 0), scale, opacity * t);
        };
        choice("Are you sure?", 160, 76, false, 1);
        choice("Yes", 100, 128, yes, yes ? 1 : .7f);
        choice("No", 220, 128, !yes, yes ? .7f : 1);
    }
}
} // namespace Ctr::Selection
