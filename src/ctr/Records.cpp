#include "Records.hpp"
#include "Display.hpp"
#include "AssetRoot.hpp"
#include "AnmManager.hpp"
#include "Controller.hpp"
#include "GameManager.hpp"
#include "MainMenu.hpp"
#include "Menu.hpp"
#include "MusicScreen.hpp"
#include "ResultScreen.hpp"
#include "SoundPlayer.hpp"
#include "Supervisor.hpp"
#include <algorithm>
#include <citro2d.h>
#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>

namespace Ctr::Records
{
namespace
{
enum Page
{
    Board,
    Cards,
    Stats,
    Music,
    Replay
};
Page page;
int difficulty = 1, player = 0, shot = 0, action = 0, row = 0;
int card = 0, filter = 6, column = 6;
int tapX, tapY = -1, shoulder;
constexpr int EntranceFrames = 26;
constexpr int BackdropFrames = 15;
constexpr int ExitFrames = 11;
int frame, direction;
bool waitingForPanel, fromTitle;
struct View
{
    Page page;
    int card, step, cursor;
};
MainMenu *replays;
ResultScreen *postGame;
std::string playedPath;
View previous;
View currentView()
{
    return {page, card, replays ? int(replays->menuSubState) : 0,
            replays ? int(replays->cursor) : 0};
}
bool transitioning;
int screenWidth;
ResultScreen *scores;
std::unique_ptr<ResultScreen> rankings;
bool musicActive, returning;
int musicFrame;
u32 stageScores[60][7];
C3D_Tex atlas{}, backdrops{};
std::unordered_map<std::string, Tex3DS_SubTexture> tiles;
constexpr u32 White = 0xffffffff, Dim = 0xffb7a5b9, Gold = 0xffa0e0ff, Rose = 0xffd6c6f4;
float offset, vertical, opacity;

void entrance(int delay, float x, float y)
{
    const float t = std::clamp(float(frame - delay) / (EntranceFrames - delay), 0.f, 1.f);
    const float remaining = (1 - t) * (1 - t) * (1 - t);
    offset = x * remaining;
    vertical = y * remaining;
    const float fade = std::max(0.f, 1 - 1.45f * t);
    opacity = 1 - fade * fade;
}

int wrap(int i, int n)
{
    return (i + n) % n;
}
void slide(int sign = 1)
{
    transitioning = true;
    frame = 0;
    direction = sign;
}
void moved()
{
    g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
}
void select()
{
    g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
}
bool load()
{
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("records.bin"), "rb"),
                                                  fclose);
    char version[4];
    if (!file || fread(version, 4, 1, file.get()) != 1 || memcmp(version, "REC2", 4))
    {
        return false;
    }
    for (u32 i = 0; i < 321; ++i)
    {
        struct
        {
            char key[16];
            u16 x, y, w, h;
        } box;
        if (fread(&box, sizeof(box), 1, file.get()) != 1)
        {
            return false;
        }
        auto &[key, x, y, w, h] = box;
        tiles[key] = {w, h, x / 1024.f, 1 - y / 512.f, (x + w) / 1024.f, 1 - (y + h) / 512.f};
    }
    for (auto *texture : {&backdrops, &atlas})
    {
        if (!texture->data && !C3D_TexInit(texture, 1024, 512, texture == &atlas ? GPU_RGBA4 : GPU_RGB565))
        {
            Close();
            return false;
        }
        if (fread(texture->data, texture->size, 1, file.get()) != 1)
        {
            Close();
            return false;
        }
        C3D_TexFlush(texture);
    }
    return true;
}
std::string id(const char *base, int n)
{
    return base + std::to_string(n);
}
void tile(const std::string &key, float x, float y, u32 color = White, float scale = 1,
          int limit = 400, bool center = false, C3D_Tex *texture = &atlas)
{
    const auto &t = tiles.at(key);
    float w = std::min(float(limit), t.width * scale);
    float left = x + offset - (center ? w / 2 : 0);
    if (left >= screenWidth || left + w <= 0 || opacity <= 0)
    {
        return;
    }
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, (color & 0xffffff) | (u32((color >> 24) * opacity) << 24), 1);
    C2D_DrawImageAt({texture, &t}, left, y + vertical - t.height * scale / 2, 0, &tint, w / t.width,
                    scale);
}
void mid(const std::string &key, int x, int y, u32 color = White, float scale = 1, int limit = 320)
{
    tile(key, x, y, color, scale, limit, true);
}
void text(const char *str, float x, int y, int size = 11, u32 ink = White, int limit = 320,
          bool centered = false)
{
    int n = strlen(str);
    if (!n)
    {
        return;
    }
    float advance = std::min(size * .875f, float(limit) / n);
    if (centered)
    {
        x -= advance * n / 2;
    }
    for (int i = 0; i < n; ++i)
    {
        unsigned char ch = str[i];
        if (ch != ' ')
        {
            tile(id("g", ch < 32 || ch > 126 ? '?' : ch), x, y, ink, size / 16.f, int(advance + 1));
        }
        x += advance;
    }
}
template <typename... Args>
void print(int x, int y, int size, u32 color, int width, const char *fmt, Args... args)
{
    char buf[64];
    snprintf(buf, sizeof(buf), fmt, args...);
    text(buf, x, y, size, color, width, true);
}
void rule(int x, int y, int end)
{
    C2D_DrawRectSolid(x + offset, y + vertical, 0, end - x, 1,
                      C2D_Color32(171, 124, 148, int(210 * opacity)));
}
void arrow(int x, int y, int sign = 1)
{
    DrawCursor(x + offset + sign * 3, y + vertical, sign > 0 ? 0.f : 3.14159265f, opacity);
}
void arrows(int y)
{
    arrow(36, y, -1);
    arrow(284, y);
}
void background(const char *key, bool top, float alpha = 1)
{
    screenWidth = top ? 400 : 320;
    offset = vertical = 0;
    opacity = alpha;
    tile(key, 0, 120, White, 1, 400, false, &backdrops);
    opacity = 1;
}
void drawBoard()
{
    tile(id("level", difficulty), 16, 46.5f);
    tile(id("name", player), 125, 46);
    tile(id("shot", 2 * player + shot), 212, 46);
    tile("No", 10, 65, Rose);
    tile("Name", 32, 65, Rose);
    tile("Score", 95, 65, Rose);
    tile("St", 162, 65, Rose);
    mid("Date", 196, 65, Rose);
    mid("Slow", 237, 65, Rose);
    mid("Cnt", 270, 65, Rose);
    rule(13, 73, 280);
    auto *node = scores->scoreLists[difficulty][player * 2 + shot].next;
    for (int i = 0; i < 10 && node; ++i, node = node->next)
    {
        const auto &s = *node->data;
        const int y = 84 + i * 15;
        const u32 color = i ? 0xffcdcdff : Gold;
        const char stage = s.stage > 8 ? 'C' : s.stage > 6 ? '1' : char('0' + s.stage);
        print(19, y, 10, color, 18, "%02d", i + 1);
        print(57, y, 10, color, 49, "%-8.8s", s.name);
        print(121, y, 10, color, 72, "%9u%d", unsigned(s.score), s.numRetries);
        print(170, y, 10, color, 10, "%c", stage);
        print(196, y, 10, Rose, 33, "%.5s", s.date);
        print(237, y, 10, White, 37, "%.2f%%", double(s.slowRatePercent));
        print(270, y, 11, Rose, 12, "%d", s.numRetries);
    }
}
constexpr int difficultyCenters[] = {29, 77, 126, 175, 226, 284};
constexpr int playerSpacing = 92;

void drawFilters()
{
    constexpr int start = 22, stride = 59;
    const char *labels[] = {"Difficulty", "Player", "Shot Type"};
    for (int i = 0; i < 3; i++)
    {
        int y = start + i * stride;
        tile(labels[i], 27, y, Gold);
        rule(96, y, 294);
    }
    int y = start + 26;
    constexpr int widths[] = {30, 45, 32, 46, 34, 56};
    auto option = [&](const std::string &key, int x, int line, bool selected, int limit = 320) {
        const int centerY = y + stride * line;
        mid(key, x, centerY, selected ? White : Dim, 1, limit);
        if (selected && row == line)
        {
            const int width = std::min(int(tiles.at(key).width), limit);
            arrow(x - width / 2 - 10, centerY);
        }
    };
    for (int i = 0; i < 6; i++)
    {
        option(id("diff", i), difficultyCenters[i], 0, difficulty == i, widths[i]);
    }
    for (int i = 0; i < 3; i++)
    {
        option(id("name", i), 160 + playerSpacing * (i - 1), 1, player == i);
    }
    for (int i = 0; i < 2; i++)
    {
        option(id("shot", player * 2 + i), 85 + 132 * i, 2, shot == i);
        text(i ? "B" : "A", 107 + 132 * i, y + 2 * stride, 13, shot == i ? White : Dim);
    }
    rule(26, 192, 294);
    constexpr const char *actions[] = {"cards", "stats"};
    for (int i = 0; i < 2; ++i)
    {
        const int center = 80 + i * 160;
        mid(actions[i], center, 212);
        if (row == 3 && action == i)
            arrow(center - int(tiles.at(actions[i]).width) / 2 - 12, 212);
    }
}
std::string spell(int i)
{
    return g_GameManager.catk[i].numAttemptsPerShot[6] ? id("card", i) : "unknown";
}
void drawCards(bool top, int card)
{
    if (top)
    {
        tile("Spell Card", 18, 44, White, 1.25f);
        print(237, 44, 11, Rose, 68, "%02d / 15", card / 10 + 1);
        rule(18, 55, 268);
        for (int i = card / 10 * 10; i < std::min(141, card / 10 * 10 + 10); i++)
        {
            auto &s = g_GameManager.catk[i];
            int y = 69 + 16 * (i % 10), w = s.numSuccessesPerShot[filter],
                a = s.numAttemptsPerShot[filter];
            u32 color = w ? Gold : a ? Rose : Dim;
            if (i == card)
            {
                arrow(8, y);
            }
            print(29, y, 10, color, 25, "%03d", i + 1);
            tile(spell(i), 46, y, color, .92f, 165);
            if (a)
            {
                print(243, y, 10, color, 55, "%d/%d", w, a);
            }
            else
            {
                text("---/---", 243, y, 10, Dim, 55, true);
            }
        }
        return;
    }
    tile("Player", 21, 19, Gold);
    print(244, 19, 12, Gold, 116, "%d / 141", scores->spellsCapturedPerShot[filter]);
    arrows(44);
    if (filter == 6)
    {
        mid("all", 160, 44);
    }
    else
    {
        mid(id("name", filter / 2), 141, 44);
        mid(id("shot", filter), 210, 44);
    }
    rule(22, 61, 298);
    print(160, 77, 11, Rose, 200, "SPELL CARD No.%03d", card + 1);
    mid(spell(card), 160, 102, Gold, 1.25f, 296);
    auto &s = g_GameManager.catk[card];
    int w = s.numSuccessesPerShot[filter], a = s.numAttemptsPerShot[filter];
    mid("Captured", 61, 129, Rose);
    mid("Attempts", 160, 129, Rose);
    mid("Rate", 259, 129, Rose);
    mid("Max Bonus", 98, 176, Gold, 1.15f);
    if (a)
    {
        print(61, 148, 14, White, 84, "%d", w);
        print(160, 148, 14, White, 84, "%d", a);
        print(259, 148, 14, White, 84, "%d%%", 100 * w / a);
        print(221, 176, 14, White, 125, "%08u", s.highScorePerShot[filter]);
    }
    else
    {
        for (int x : {61, 160, 259})
        {
            text("--", x, 148, 14, Dim, 40, true);
        }
        text("--------", 221, 176, 14, Dim, 125, true);
    }
    rule(22, 194, 298);
    mid("prev", 80, 214);
    mid("next", 240, 214);
}
void drawStats(bool top)
{
    auto &p = g_GameManager.plst;
    if (top)
    {
        tile("stats", 18, 47);
        mid("stat2", 232, 47, Gold);
        const char *names[] = {"Easy", "Norm", "Hard", "Luna", "Ex", "Ph", "All"};
        for (int j = 0; j < 7; j++)
        {
            auto &data = p.playDataByDifficulty[j];
            int x = 75 + 30 * j;
            mid(names[j], x, 72, j == column ? Gold : Rose, .9f, 28);
            for (int i = 0; i < 7; i++)
            {
                print(x, 96 + i * 19, 11, j == column || i == 6 ? Gold : White, 28, "%u",
                      i == 6 ? data.playCount : data.playCountPerShotType[i]);
            }
            mid(id("short", j), 37, 96 + j * 19);
        }
        rule(18, 82, 270);
        rule(18, 201, 270);
        return;
    }
    mid("stat0", 87, 20, Rose);
    mid("stat1", 233, 20, Rose);
    print(87, 42, 15, White, 135, "%03u:%02u:%02u", p.totalHours, p.totalMinutes, p.totalSeconds);
    print(233, 42, 15, White, 135, "%03u:%02u:%02u", p.gameHours, p.gameMinutes, p.gameSeconds);
    rule(24, 60, 296);
    arrows(81);
    mid(id("diff", column), 160, 81, Gold, 1.4f);
    auto &d = p.playDataByDifficulty[column];
    u32 values[] = {d.playCount, d.noContinueClearCount, d.continueCount, d.practiceCount,
                    d.retryCount};
    for (int i = 0; i < 5; i++)
    {
        tile(id("stat", i + 2), 57, 112 + i * 25);
        print(236, 112 + i * 25, 13, Rose, 78, "%5u", values[i]);
    }
}
void drawReplay(bool top, int step, int cursor)
{
    auto &m = *replays;
    int idx = m.chosenReplay;
    if (top)
    {
        tile("No", 17, 50, Rose);
        tile("Name", 47, 50, Rose);
        tile("Date", 104, 50, Rose);
        tile("Player", 150, 50, Rose);
        tile("Rank", 218, 50, Rose);
        rule(18, 58, 272);
        if (!m.replayFilesNum)
        {
            mid("none", 136, 124);
        }
        const int first = std::clamp(idx - 5, 0, std::max(0, int(m.replayFilesNum) - 11));
        for (int i = first; i < std::min<int>(first + 11, m.replayFilesNum); ++i)
        {
            const auto &d = m.replays[i].data;
            int y = 70 + 15 * (i - first);
            if (i == idx)
            {
                arrow(8, y);
            }
            u32 color = i == idx ? White : Dim;
            const char *label = m.replayLabels[i];
            text(label[0] == 'N' ? label + 3 : label, 17, y, 10, color, 26);
            print(73, y, 10, color, 53, "%-8.8s", d.name);
            print(120, y, 10, color, 37, "%.5s", d.date);
            mid(id("short", d.shotType), 170, y, color);
            mid(id("diff", d.difficulty), 240, y, color, 1, 55);
        }
        return;
    }
    if (!m.replayFilesNum)
    {
        return;
    }
    auto &file = m.replays[idx];
    auto &d = file.data;
    if (step <= 1)
    {
        arrows(20);
    }
    print(160, 19, 11, Gold, 215, "Replay %.5s   %.5s", m.replayLabels[idx], d.date);
    print(160, 41, 17, White, 178, "%.8s", d.name);
    mid(id("name", d.shotType / 2), 96, 62);
    mid(id("shot", d.shotType), 162, 62);
    mid(id("diff", d.difficulty), 227, 62);
    tile("Stage", 24, 83, Gold);
    rule(66, 83, 100);
    mid("Last Score", 160, 83, Gold);
    rule(220, 83, 296);
    for (int j = 0; j < 7; ++j)
    {
        int x = j < 6 ? 49 + 132 * (j / 3) : 113, y = j < 6 ? 103 + 16 * (j % 3) : 151;
        bool valid = file.head.stageReplayDataOffsets[j];
        bool active = step == 2 ? cursor == j : step == 3 && m.selectedStage == j;
        if (active)
        {
            arrow(x - 9, y);
        }
        u32 color = valid && (active || step < 2) ? White : Dim;
        if (j < 6)
        {
            print(x + 5, y, 11, color, 12, "%d", j + 1);
        }
        else
        {
            text(d.difficulty == 5 ? "PH" : "EX", x, y, 10, color);
        }
        if (valid)
        {
            print(x + 68, y, 10, color, 88, "%9u0", stageScores[idx][j]);
        }
        else
        {
            text("----------", x + 24, y, 10, 0xff827784);
        }
    }
    mid("slow", 113, 174, Rose, .86f);
    print(209, 174, 12, White, 91, "%.3f%%", double(d.slowdownRate));
    rule(28, 190, 292);
    if (step == 3)
    {
        const char *modes[] = {"normal", "skip", "boss"};
        for (int i = 0; i < 3; i++)
        {
            mid(modes[i], (2 * i + 1) * 320 / 6, 211, cursor == i ? Gold : Dim);
        }
    }
    else
    {
        mid("play", 160, 211);
    }
}
} // namespace

void PracticeCard(int card, int x, int y, int width, u32 color, int alignment)
{
    offset = vertical = 0;
    opacity = 1;
    screenWidth = 400;
    const auto key=id("card",card);
    const int w=std::min(width,int(tiles.at(key).width*1.45f));
    tile(key, x-(alignment+1)*w/2, y+9, color, 1.45f, w);
}

void LeaveTitle()
{
    waitingForPanel = true;
}
bool WaitingForPanel()
{
    return waitingForPanel;
}
bool ShowingTitle()
{
    return Active() && fromTitle && !transitioning && frame < BackdropFrames;
}
bool IsReplay()
{
    return replays != nullptr;
}
bool Active()
{
    return scores || replays || musicActive;
}
bool ReloadArt()
{
    MusicScreen::Release();
    return load() && MusicScreen::Prepare();
}

bool Prepare(ScoreDat *data)
{
    if (!load() || !MusicScreen::Prepare())
    {
        Close();
        return false;
    }
    rankings = std::make_unique<ResultScreen>();
    rankings->InitRankings();
    rankings->CountCaptures();
    // Ranking nodes borrow entries from the decoded score file for the title lifetime.
    rankings->scoreDat = data;
    for (int d = 0; d < DIFF_COUNT; ++d)
    {
        for (int shot = 0; shot < SHOT_COUNT; ++shot)
        {
            ResultScreen::GetHighScore(data, &rankings->scoreLists[d][shot], shot, d, nullptr);
        }
    }
    return true;
}
static void Dismiss()
{
    scores = nullptr;
    postGame = nullptr;
    replays = nullptr;
    returning = musicActive = waitingForPanel = false;
    tapY = -1;
    shoulder = 0;
}
void Close()
{
    if (rankings)
    {
        for (int d = 0; d < DIFF_COUNT; ++d)
        {
            for (int s = 0; s < SHOT_COUNT; ++s)
            {
                rankings->FreeScore(d, s);
            }
        }
        ResultScreen::ReleaseScoreDat(rankings->scoreDat);
        rankings->scoreDat = nullptr;
        rankings.reset();
    }
    MusicScreen::Release();
    if (backdrops.data)
    {
        C3D_TexDelete(&backdrops);
        backdrops = {};
    }
    if (atlas.data)
    {
        C3D_TexDelete(&atlas);
        atlas = {};
    }
    tiles.clear();
    Dismiss();
}
void OpenPostGame(ResultScreen &screen)
{
    if (load())
        postGame = &screen;
}

void RememberPlayback(const char *path)
{
    playedPath = path;
}

static int SaveState()
{
    return postGame->resultScreenState == RESULT_STATE_EXITING ?
        postGame->lastResultScreenState : postGame->resultScreenState;
}

bool ShowingReplaySave()
{
    if (!postGame)
        return false;
    const int state = SaveState();
    return state >= RESULT_STATE_REPLAY_SAVE_PROMPT && state <= RESULT_STATE_REPLAY_OVERWRITE &&
           (postGame->resultScreenState != RESULT_STATE_REPLAY_SAVE_PROMPT || postGame->frameTimer > 60);
}

void DrawReplaySave(bool top)
{
    const auto &screen = *postGame;
    const int state = SaveState();

    const bool question = state == RESULT_STATE_REPLAY_SAVE_PROMPT;
    const bool unavailable = state == RESULT_STATE_REPLAY_CANNOT_SAVE;
    const bool naming = state == RESULT_STATE_REPLAY_SAVING;
    const int slot = std::clamp(int(screen.chosenReplayIdx), 0, 14);
    background(top ? "replay" : "replayLower", top);
    if (top)
    {
        tile("repLogo", 55, 14);
        mid("Replay", 144, 30);
        if (question || unavailable)
            return;

        tile("No", 58, 50, Rose);
        tile("Name", 88, 50, Rose);
        tile("Player", 158, 50, Rose);
        tile("Score", 236, 50, Rose);
        rule(58, 58, 330);
        const int first = std::clamp(slot - 5, 0, 4);
        for (int i = first; i < first + 11; ++i)
        {
            const int y = 70 + (i - first) * 15;
            const u32 color = i == slot ? White : Dim;
            if (i == slot)
                arrow(49, y);
            print(68, y, 10, color, 20, "%02d", i + 1);
            const auto &file = screen.replays[i];
            const bool preview = naming && i == slot;
            if (!preview && file.head.magic != REPLAY_MAGIC)
            {
                text("--------", 88, y, 10, color, 64);
                continue;
            }
            const auto &data = preview ? screen.defaultReplay.data : file.data;
            print(120, y, 10, color, 64, "%-8.8s", preview ? screen.replayName : data.name);
            mid(id("short", preview ? g_GameManager.shotTypeAndCharacter : data.shotType), 190, y, color);
            print(282, y, 10, color, 94, "%9d0", data.score);
        }
        return;
    }

    if (unavailable)
    {
        print(160, 90, 14, White, 300, "Cannot save replay");
        const char *reason = g_Supervisor.IsSlowMode() || g_Supervisor.timingBad ?
            "Slow mode or unstable frame rate" :
            (g_GameManager.globals->numRetries ? "A continue was used" : "Touch controls were used");
        print(160, 114, 11, Rose, 304, "%s", reason);
    }
    else if (question || state == RESULT_STATE_REPLAY_OVERWRITE)
    {
        if (question)
        {
            print(160, 60, 16, White, 300, "Save");
            print(160, 88, 14, White, 300, "Save replay?");
        }
        else
            print(160, 76, 14, White, 300, "Overwrite No.%02d?", slot + 1);
        print(100, 138, 15, screen.cursor == 0 ? Gold : Dim, 80, "Yes");
        print(220, 138, 15, screen.cursor == 1 ? Gold : Dim, 80, "No");
        arrow(screen.cursor == 0 ? 68 : 188, 138);
    }
    else
    {
        print(160, 76, 15, White, 300, "%s", naming ? "Replay name" : "Choose a slot");
        const auto &file = screen.replays[slot];
        const char *name = file.head.magic == REPLAY_MAGIC ? file.data.name : "--------";
        print(160, 124, 17, White, 264, "%.8s", naming ? screen.replayName : name);
        print(160, 148, 12, Dim, 264, "No.%02d", slot + 1);
    }
}

bool DrawPostGameBackdrop()
{
    if (!backdrops.data)
    {
        return false;
    }
    background("resultLower", false);
    return true;
}
static bool openPanel()
{
    fromTitle = waitingForPanel;
    waitingForPanel = false;
    frame = 0;
    transitioning = false;
    return atlas.data || load();
}
void Open(ResultScreen &screen)
{
    if (!openPanel())
    {
        return;
    }
    scores = &screen;
    page = Board;
    row = action = 0;
}
bool IsMusic()
{
    return musicActive;
}
bool Returning()
{
    return returning;
}
void StartReturn()
{
    if (transitioning)
    {
        frame = EntranceFrames;
    }
    transitioning = false;
    fromTitle = true;
    returning = true;
    frame = std::min(frame, EntranceFrames);
}
void OpenTitlePanel(bool music)
{
    LeaveTitle();
    Open(*rankings);
    if (music)
    {
        scores = nullptr;
        page = Music;
        musicActive = true;
        musicFrame = 0;
        MusicScreen::Open();
    }
}
bool UpdateTitlePanel(MainMenu &menu)
{
    if (returning)
    {
        if (replays && menu.menuState == MENU_STATE_SELECT_REPLAY)
        {
            menu.menuState = MENU_STATE_PRE_INPUT;
            menu.menuSubState = MENU_SUBSTATE_PREINPUT_INPUT;
            menu.cursor = MENU_CURSOR_PREINPUT_REPLAY;
            menu.selected = -1;
            menu.curDescriptionVm = &menu.descriptionVms[menu.cursor];
            g_AnmManager->SetInterruptActiveVms(menu.vms, menu.vmCount, 2);
            g_AnmManager->ExecuteScripts(menu.vms, menu.vmCount);
        }
        frame = std::max(0, frame - 2);
        if (!frame)
        {
            if (musicActive)
            {
                g_Supervisor.PlayAudio("bgm/th07_01.mid");
            }
            menu.idleFrames = menu.demoFramesCount = 0;
            Dismiss();
        }
        return true;
    }
    if (musicActive)
    {
        ++musicFrame;
        frame = std::min(EntranceFrames, frame + 1);
        if (WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU))
        {
            g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
            StartReturn();
        }
        else if (frame >= 8)
        {
            MusicScreen::Update();
        }
        return true;
    }
    if (scores)
    {
        Update();
        return true;
    }
    return false;
}
void Open(MainMenu &menu)
{
    if (!openPanel())
    {
        return;
    }
    replays = &menu;
    page = Replay;
    menu.chosenReplay = 0;
    for (int i = 0; i < menu.replayFilesNum; ++i)
        if (playedPath == menu.replayFilenames[i])
            menu.chosenReplay = i;
    playedPath.clear();
    menu.selectedStage = -1;
}
void Remember(int index, const ReplayFile &file)
{
    for (int j = 0; j < 7; j++)
    {
        stageScores[index][j] = file.stageReplayData[j] ? file.stageReplayData[j]->score : 0;
    }
}
void Input(u32 down)
{
    shoulder = int(bool(down & KEY_R)) - int(bool(down & KEY_L));
    tapY = -1;
    if (down & KEY_TOUCH)
    {
        touchPosition p;
        hidTouchRead(&p);
        tapX = p.px;
        tapY = p.py;
    }
}
static void drawPanel(View view, bool top)
{
    switch (view.page)
    {
    case Board:
        if (top)
        {
            drawBoard();
        }
        else
        {
            drawFilters();
        }
        break;
    case Cards:
        drawCards(top, view.card);
        break;
    case Stats:
        drawStats(top);
        break;
    case Music:
        break;
    case Replay:
        drawReplay(top, view.step, view.cursor);
        break;
    }
}
static void drawScreen(bool top)
{
    const bool replay = page == Replay;
    const bool opening = !transitioning;
    const float t = ShowingTitle() ? float(frame) / BackdropFrames : 1.f;
    const char *key = replay ? (top ? "replay" : "replayLower") : (top ? "result" : "resultLower");
    background(key, top, t * t * (3 - 2 * t));
    if (musicActive)
    {
        const float alpha = std::min(1.f, frame / 15.f);
        if (top)
        {
            MusicScreen::DrawHeader(musicFrame, alpha);
            MusicScreen::DrawTop(alpha);
        }
        else
        {
            MusicScreen::DrawBottom(alpha);
        }
        return;
    }
    if (top)
    {
        if (replay && replays->replayFilesNum)
        {
            if (opening)
            {
                entrance(0, 32, 4);
            }
            const int hero = replays->replays[replays->chosenReplay].data.shotType / 2;
            tile(id("hero", hero), 272, 120, 0xd0ffffff);
        }
        if (opening)
        {
            entrance(0, -48, -8);
        }
        if (replay)
        {
            tile("repLogo", 55, 14);
            mid("Replay", 144, 30);
        }
        else
        {
            tile("logo", 12, 17.5f);
        }
    }

    const auto current = currentView();
    if (replay && transitioning)
    {
        // Only the lower controls change when choosing a stage or playback mode.
        if (!top && frame < MenuFrames)
        {
            float progress = float(frame) / MenuFrames;
            progress = progress * progress * (3 - 2 * progress);
            offset = -direction * screenWidth * progress;
            opacity = 1 - progress;
            drawPanel(previous, false);
            offset = direction * screenWidth * (1 - progress);
            opacity = progress;
        }
    }
    else
    {
        if (transitioning && frame < ExitFrames)
        {
            const float exit = float(frame) / ExitFrames;
            offset = -direction * 48 * exit * exit;
            opacity = 1 - exit;
            drawPanel(previous, top);
        }
        if (top)
        {
            entrance(3, opening ? -54 : direction * 54, 4);
        }
        else
        {
            entrance(5, 0, 20);
        }
    }
    drawPanel(current, top);
}
void DrawTop()
{
    drawScreen(true);
}
void DrawBottom()
{
    drawScreen(false);
}
bool Update()
{
    frame = std::min(EntranceFrames, frame + 1);
    int dx = int(WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_RIGHT)) -
             int(WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_LEFT));
    int dy = int(WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_DOWN)) -
             int(WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_UP));
    bool ok = WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU), back = WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU);
    int x = tapX, y = tapY;
    tapY = -1;
    if (frame < ExitFrames && transitioning)
    {
        return false;
    }
    previous = currentView();
    if (page == Board)
    {
        if (dy)
        {
            row = wrap(row + dy, 4);
        }
        int *fields[] = {&difficulty, &player, &shot, &action};
        constexpr int counts[] = {6, 3, 2, 2};
        if (dx)
        {
            *fields[row] = wrap(*fields[row] + dx, counts[row]);
        }
        if (y >= 0)
        {
            if (y >= 192)
            {
                row = 3;
                action = x >= 160;
                ok = true;
            }
            else if (y < 65)
            {
                row = 0;
                difficulty = 0;
                while (difficulty < 5 && 2 * x >= difficultyCenters[difficulty] +
                                                   difficultyCenters[difficulty + 1])
                {
                    ++difficulty;
                }
            }
            else if (y < 125)
            {
                row = 1;
                player = x < 160 - playerSpacing / 2 ? 0 : x < 160 + playerSpacing / 2 ? 1 : 2;
            }
            else
            {
                row = 2;
                shot = x >= 160;
            }
        }
        if (ok && row == 3)
        {
            page = action == 0 ? Cards : Stats;
            slide();
            select();
            return false;
        }
        else if (ok)
        {
            row = wrap(row + 1, 4);
        }
        if (dx || dy || y >= 0 || ok)
        {
            moved();
        }
    }
    else if (page == Cards)
    {
        if (y >= 194)
        {
            dx = x < 160 ? -1 : 1;
        }
        else if (y >= 0 && y < 62)
        {
            shoulder = x < 160 ? -1 : 1;
        }
        else if (y >= 62)
        {
            dy = x < 160 ? -1 : 1;
        }
        if (shoulder)
        {
            filter = wrap(filter + shoulder, 7);
        }
        if (dy)
        {
            card = wrap(card + dy, 141);
        }
        if (dx)
        {
            card = std::min(140, wrap(card / 10 + dx, 15) * 10 + card % 10);
        }
        if (dx || dy || shoulder)
        {
            moved();
        }
    }
    else if (page == Stats)
    {
        if (y >= 60 && y < 100)
        {
            dx = x < 160 ? -1 : 1;
        }
        if (!dx)
        {
            dx = shoulder;
        }
        if (dx)
        {
            column = wrap(column + dx, 7);
            moved();
        }
    }
    if (back)
    {
        g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
        if (page == Board)
        {
            if (scores == rankings.get())
            {
                StartReturn();
                return false;
            }
            g_Supervisor.curState = SUPERVISOR_STATE_MAINMENU;
            return true;
        }
        page = Board;
        slide(-1);
    }
    return false;
}

u16 ReplayInput(u32 down)
{
    auto &m = *replays;
    if (frame >= MenuFrames - 1 || !transitioning)
    {
        previous = currentView();
    }
    frame = std::min(transitioning ? MenuFrames : EntranceFrames, frame + 1);
    int x = tapX, y = tapY;
    if (frame < MenuFrames && transitioning)
    {
        y = -1;
    }
    if (m.menuSubState == 1)
    {
        m.selectedStage = -1;
        if (!m.replayFilesNum)
        {
            return 0;
        }
        if (y >= 190 && x >= 112 && x < 208)
        {
            return TH_BUTTON_SHOOT;
        }
        if (y >= 0 && y < 42)
        {
            return x < 160 ? TH_BUTTON_UP : TH_BUTTON_DOWN;
        }
        if (y >= 95 && y < 160)
        {
            int j = y >= 143 ? 6 : (x >= 160 ? 3 : 0) + (y - 95) / 16;
            if (m.replays[m.cursor].head.stageReplayDataOffsets[j])
            {
                m.selectedStage = j;
                return TH_BUTTON_SHOOT;
            }
        }
    }
    else if (m.menuSubState == 2)
    {
        if (y >= 190 && x >= 112 && x < 208)
        {
            return TH_BUTTON_SHOOT;
        }
        if (y >= 95 && y < 160)
        {
            int j = y >= 143 ? 6 : (x >= 160 ? 3 : 0) + (y - 95) / 16;
            if (m.currentReplay->stageReplayData[j])
            {
                m.cursor = j;
                moved();
            }
        }
        if (m.cursor < 6 && (down & (KEY_LEFT | KEY_RIGHT)))
        {
            int j = (m.cursor + 3) % 6;
            if (m.currentReplay->stageReplayData[j])
            {
                m.cursor = j;
                moved();
            }
        }
    }
    else if (m.menuSubState == 3)
    {
        if (y >= 190)
        {
            m.cursor = x * 3 / 320;
            return TH_BUTTON_SHOOT;
        }
        if (down & KEY_LEFT)
        {
            return TH_BUTTON_UP;
        }
        if (down & KEY_RIGHT)
        {
            return TH_BUTTON_DOWN;
        }
    }
    return 0;
}
void ReplayTransition(int previous)
{
    if (previous != replays->menuSubState && previous > 0)
    {
        if (replays->menuSubState == 4)
        {
            return;
        }
        slide(previous < replays->menuSubState ? 1 : -1);
        if (previous == 2 && replays->menuSubState == 3)
        {
            select();
        }
    }
}
} // namespace Ctr::Records
