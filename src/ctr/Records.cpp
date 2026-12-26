#include <touhou_ctr/Log.hpp>
#include "Records.hpp"
#include "Display.hpp"
#include "AssetRoot.hpp"
#include "AnmManager.hpp"
#include "Controller.hpp"
#include "GameManager.hpp"
#include "MainMenu.hpp"
#include "Menu.hpp"
#include "MusicScreen.hpp"
#include "Renderer.hpp"
#include "Selection.hpp"
#include "ResultScreen.hpp"
#include "SoundPlayer.hpp"
#include "Supervisor.hpp"
#include "Training.hpp"
#include <algorithm>
#include <touhou_ctr/ScreenTypes.hpp>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
constexpr int ExitFrames = 11;
int frame, direction;
bool waitingForPanel, fromTitle;
struct View
{
    Page page;
    int card, step, cursor;
};
MainMenu *replays;
int modeFadeFrame;
int modeCursor;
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
C3D_Tex atlas{}, backdrops{}, postArt{};
std::unique_ptr<MainMenu> history;
std::unordered_map<std::string, Tex3DS_SubTexture> tiles;
constexpr u32 White = 0xffffffff, Dim = 0xffb7a5b9, Gold = 0xffa0e0ff, Rose = 0xffd6c6f4;
float offset, vertical, opacity;

void entrance(int delay, float x, float y)
{
    const auto motion = PanelMotion(frame, delay);
    offset = x * motion.remaining;
    vertical = y * motion.remaining;
    opacity = motion.opacity;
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
bool readRegions(FILE *file, unsigned count, float width, float height)
{
    for (u32 i = 0; i < count; ++i)
    {
        struct
        {
            char key[16];
            u16 x, y, w, h;
        } box;
        if (fread(&box, sizeof(box), 1, file) != 1)
        {
            return false;
        }
        auto &[key, x, y, w, h] = box;
        tiles[key] = {w, h, x / width, 1 - y / height, (x + w) / width, 1 - (y + h) / height};
    }
    return true;
}

bool load()
{
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("records.bin"), "rb"),
                                                  fclose);
    char version[4];
    if (!file || fread(version, 4, 1, file.get()) != 1 || memcmp(version, "REC2", 4))
    {
        TouhouCtr::Log::Error("Invalid or missing records.bin");
        return false;
    }
    if (!readRegions(file.get(), 321, 1024, 512))
    {
        TouhouCtr::Log::Error("Short records.bin header");
        return false;
    }
    for (auto *texture : {&backdrops, &atlas})
    {
        if (!texture->data && !C3D_TexInit(texture, 1024, 512, texture == &atlas ? GPU_RGBA4 : GPU_RGB565))
        {
            TouhouCtr::Log::Error("records.bin texture allocation failed, linear free %lu KiB",
                                  static_cast<unsigned long>(linearSpaceFree() / 1024));
            Close();
            return false;
        }
        if (fread(texture->data, texture->size, 1, file.get()) != 1)
        {
            TouhouCtr::Log::Error("Short records.bin pixels");
            Close();
            return false;
        }
        C3D_TexFlush(texture);
    }
    C3D_TexSetFilter(&atlas, GPU_LINEAR, GPU_LINEAR);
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
    const TouhouCtr::Tint tint = {(color & 0xffffff) | (u32((color >> 24) * opacity) << 24)};
    float top = y + vertical - t.height * scale / 2;
    if (scale == 1.f && w == t.width)
    {
        left = std::round(left);
        top = std::round(top);
    }
    Ctr::ScreenBatch::Blit({texture, &t}, left, top, tint, w / t.width, scale);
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
    Ctr::ScreenBatch::Solid(x + offset, y + vertical, 0, end - x, 1,
                      TouhouCtr::Rgba(171, 124, 148, int(210 * opacity)));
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
void drawBoard(const ResultScreen &board, int difficulty, int player, int shot)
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
    auto *node = board.scoreLists[difficulty][player * 2 + shot].next;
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
    constexpr int centers[] = {94, 226};
    constexpr const char *actions[] = {"cards", "stats"};
    constexpr int divider = 192, actionY = (divider + 240) / 2;
    rule(26, divider, 294);
    for (int i = 0; i < 2; ++i)
    {
        const auto key = id("shot", player * 2 + i);
        const int width = tiles.at(key).width;
        constexpr int gap = 4, suffix = 12;
        const int left = centers[i] - (width + gap + suffix) / 2;
        const auto ink = shot == i ? White : Dim;
        tile(key, left, y + 2 * stride, ink);
        text(i ? "B" : "A", left + width + gap, y + 2 * stride, 13, ink);
        if (row == 2 && shot == i)
            arrow(left - 10, y + 2 * stride);

        mid(actions[i], centers[i], actionY);
        if (row == 3 && action == i)
            arrow(centers[i] - int(tiles.at(actions[i]).width) / 2 - 10, actionY);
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
struct StageGrid
{
    int stages[7]{};
    int count = 0;
    int rows, top, slowdown, divider;

    explicit StageGrid(const ReplayFile &file)
    {
        for (int stage = 0; stage < 7; ++stage)
            if (file.head.stageReplayDataOffsets[stage])
                stages[count++] = stage;
        rows = count > 3 ? (count + 1) / 2 : count;
        const int height = (std::max(1, rows) - 1) * 16 + 14;
        divider = std::max(172, (100 + height + 22 + 3) / 4 * 4);
        const int available = divider - 104;
        const int gap = std::clamp(available - height - 14, 4, 16);
        top = 107 + (available - height - gap - 14) / 2;
        slowdown = top + height + gap;
    }

    int at(int x, int y) const
    {
        if (y < top - 8 || y >= top - 8 + rows * 16)
            return -1;
        const int i = (count > 3 && x >= 160 ? rows : 0) + (y - top + 8) / 16;
        return i < count ? stages[i] : -1;
    }

    int across(int stage) const
    {
        if (count > 3)
            for (int i = 0; i < count; ++i)
                if (stages[i] == stage)
                    return stages[i < rows ? std::min(count - 1, i + rows) : i - rows];
        return stage;
    }
};

void replayTable(const MainMenu &m, int idx)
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
        text(label + 3, 17, y, 10, color, 26);
        print(73, y, 10, color, 53, "%-8.8s", d.name);
        print(120, y, 10, color, 37, "%.5s", d.date);
        mid(id("short", d.shotType), 170, y, color);
        mid(id("diff", d.difficulty), 240, y, color, 1, 55);
    }
}

void drawReplay(bool top, int step, int cursor)
{
    auto &m = *replays;
    int idx = m.chosenReplay;
    if (top)
    {
        replayTable(m, idx);
        return;
    }
    if (!m.replayFilesNum)
    {
        return;
    }
    auto &file = m.replays[idx];
    auto &d = file.data;
    const StageGrid grid(file);
    if (step <= 1 && m.replayFilesNum > 1)
    {
        arrow(10, 23, -1);
        arrow(304, 23);
    }
    print(84, 23, 12, Gold, 112, "Replay No.%d", std::atoi(m.replayLabels[idx] + 3));
    rule(148, 23, 218);
    print(259, 23, 14, Dim, 66, "%.5s", d.date);
    print(160, 43, 16, White, 178, "%.8s", d.name);
    mid(id("name", d.shotType / 2), 77, 65, Rose, 1.15f, 76);
    mid(id("shot", d.shotType), 160, 65, Rose, 1.15f, 76);
    mid(id("diff", d.difficulty), 243, 65, Gold, 1.15f, 76);
    tile("Stage", 28, 85, step == 2 ? Gold : Dim);
    rule(76, 85, 292);
    for (int col = 0; col < (grid.count > 3 ? 2 : 1); ++col)
    {
        const int first = col * grid.rows;
        const int end = std::min(grid.count, first + grid.rows);
        const int center = grid.count <= 3 ? 160 : (col ? 226 : 94);
        int digits = 1;
        for (int i = first; i < end; ++i)
            digits = std::max(digits, int(std::to_string(stageScores[idx][grid.stages[i]]).size()) + 1);
        const int width = std::min(94, digits * 12);
        const int left = center - (width + 24) / 2;
        for (int i = first; i < end; ++i)
        {
            const int stage = grid.stages[i];
            const int y = grid.top + (i - first) * 16;
            const bool active = step == 2 ? cursor == stage : step == 3 && m.selectedStage == stage;
            const u32 color = active || step < 2 ? White : Dim;
            if (active)
                arrow(left - 11, y);
            if (stage == 6)
                print(left + 6, y, 13, color, 22, "%s", d.difficulty == 5 ? "PH" : "EX");
            else
                print(left + 6, y, 14, color, 12, "%d", stage + 1);
            print(left + 24 + width / 2, y, 14, color, width, "%u0", stageScores[idx][stage]);
        }
    }
    mid("slow", 112, grid.slowdown, Rose, 1, 86);
    print(208, grid.slowdown, 14, White, 86, "%.3f%%", double(d.slowdownRate));
    rule(28, grid.divider, 292);
    constexpr int buttonY = 207;
    constexpr float buttonScale = 1.25f;
    const float panelOpacity = opacity;
    const float t = float(modeFadeFrame) / MenuFrames;
    const float blend = t * t * (3 - 2 * t);
    if (modeFadeFrame < MenuFrames)
    {
        opacity = panelOpacity * (1 - blend);
        mid("play", 160, buttonY, White, buttonScale);
    }
    if (modeFadeFrame > 0)
    {
        opacity = panelOpacity * blend;
        const char *modes[] = {"normal", "skip", "boss"};
        for (int i = 0; i < 3; i++)
        {
            mid(modes[i], (2 * i + 1) * 320 / 6, buttonY,
                modeCursor == i ? Gold : Dim, buttonScale);
        }
    }
    opacity = panelOpacity;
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
    return Active() && fromTitle && !transitioning && frame < PanelBackdropFrames;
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
    return load();
}

bool Prepare(ScoreDat *data)
{
    if (!load())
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
    history.reset();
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
    if (postArt.data)
    {
        C3D_TexDelete(&postArt);
        postArt = {};
    }
    tiles.clear();
    Dismiss();
}
void OpenPostGame(ResultScreen &screen)
{
    if (!load())
        return;
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("postgame.bin"), "rb"), fclose);
    if (!file || !readRegions(file.get(), 5, 256, 256) ||
        !C3D_TexInit(&postArt, 256, 256, GPU_RGBA4))
        return;
    if (fread(postArt.data, postArt.size, 1, file.get()) != 1)
    {
        Close();
        return;
    }
    C3D_TexSetFilter(&postArt, GPU_LINEAR, GPU_LINEAR);
    C3D_TexFlush(&postArt);
    history = std::make_unique<MainMenu>();
    MainMenu::CacheReplayList(*history);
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

bool ShowingPostGame()
{
    if (!postGame)
        return false;
    const int state = SaveState();
    return state >= RESULT_STATE_ENTER_NAME && state <= RESULT_STATE_FINAL_STATS_WAIT;
}

u16 TouchPostGame(int x, int y)
{
    if (!postGame || x < 40 || x >= 280 || y < 110 || y >= 170)
        return 0;
    const int state = postGame->resultScreenState;
    if ((state == RESULT_STATE_REPLAY_SAVE_PROMPT && postGame->frameTimer >= 80) ||
        (state == RESULT_STATE_REPLAY_OVERWRITE && postGame->frameTimer >= 20))
    {
        postGame->cursor = x < 160 ? 0 : 1;
        return TH_BUTTON_SHOOT;
    }
    return 0;
}

static void DrawSkills(bool top)
{
    const auto &game = g_GameManager;
    const auto &stats = *game.globals;
    background(top ? "result" : "resultLower", top);
    if (!top)
        return;
    frame = SaveState() == RESULT_STATE_FINAL_STATS_WAIT ?
        std::max(0, PanelEntranceFrames - int(postGame->frameTimer)) : postGame->frameTimer;
    entrance(0, -48, -8);
    tile("skills", 34, 119, White, 1, 192, false, &postArt);
    const float duration = game.difficulty < DIFF_EXTRA ? 180621.f :
                           game.difficulty == DIFF_EXTRA ? 80000.f : 85000.f;
    const float progress = game.finished ? 100.f : std::min(99.f, game.totalPlayTime * 100.f / duration);
    const float rate = g_Supervisor.fpsAccumulator > 0 ?
        g_Supervisor.framerateMultiplier / g_Supervisor.fpsAccumulator : 1.f;
    const float slowdown = std::clamp((1.f - rate) * 200.f, 0.f, 100.f);
    const auto value = [](int row, const char *format, auto... args) {
        char buf[32];
        const int length = snprintf(buf, sizeof(buf), format, args...);
        const float width = std::min(107.f, length * 12.25f);
        text(buf, 288 - width, 73 + (33 * row + 1) / 2, 14, White, 107);
    };
    value(0, "%d%d", int(stats.guiScore), int(stats.numRetries));
    const auto rank = id("diff", game.difficulty);
    const int width = std::min(106, int(tiles.at(rank).width * 1.15f));
    tile(rank, 288 - width, 90, White, 1.15f, width);
    value(2, "%.2f%%", progress);
    value(3, "%d", int(stats.numRetries));
    value(4, "%d", int(stats.deaths));
    value(5, "%d", int(stats.bombsUsed));
    value(6, "%d", int(stats.spellCardsCaptured));
    value(7, "%.2f%%", slowdown);
}

void DrawPostGame(bool top)
{
    if (SaveState() == RESULT_STATE_ENTER_NAME)
    {
        background(top ? "result" : "resultLower", top);
        frame = postGame->frameTimer;
        entrance(0, -48, -8);
        if (top)
        {
            tile("logo", 12, 17.5f);
            drawBoard(*postGame, postGame->diffPlayed, postGame->charUsed / 2, postGame->charUsed % 2);
        }
        else
            print(160, 120, 18, White, 290, "Score name");
        return;
    }
    if (SaveState() == RESULT_STATE_FINAL_STATS_SHOW || SaveState() == RESULT_STATE_FINAL_STATS_WAIT)
    {
        DrawSkills(top);
        return;
    }
    const auto &screen = *postGame;
    const int state = SaveState();

    const bool question = state == RESULT_STATE_REPLAY_SAVE_PROMPT;
    const bool unavailable = state == RESULT_STATE_REPLAY_CANNOT_SAVE;
    const bool naming = state == RESULT_STATE_REPLAY_SAVING;
    const int slot = std::clamp(int(screen.chosenReplayIdx), 0, 14);
    const bool leaving = screen.resultScreenState == RESULT_STATE_EXITING;
    const bool overview = question || unavailable;
    frame = leaving ? std::max(0, PanelEntranceFrames - int(screen.frameTimer)) :
            overview ? std::max(0, int(screen.frameTimer) - 60) : screen.frameTimer;
    if (overview && !leaving && frame < PanelBackdropFrames)
    {
        background(top ? "result" : "resultLower", top);
        const float blend = PanelBackdropOpacity(frame);
        if (!blend)
            return;
        background(top ? "replay" : "replayLower", top, blend);
    }
    else
        background(top ? "replay" : "replayLower", top);
    if (top)
    {
        if (overview || leaving || state == RESULT_STATE_REPLAY_SELECT_SAVE_SLOT)
            entrance(0, -48, -8);
        if (overview && history->replayFilesNum)
            tile(id("hero", history->replays[0].data.shotType / 2), 272, 120, 0xd0ffffff);
        tile("repLogo", 55, 14);
        mid("Replay", 144, 30);
        if (overview)
        {
            replayTable(*history, 0);
            return;
        }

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
            if (!preview && (file.head.magic != REPLAY_MAGIC || file.data.shotType >= SHOT_COUNT))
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

    entrance(0, 0, 24);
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
        const auto prompt = [](const char *key, int x, int y, bool selected, bool dim) {
            const float scale = selected ? 1.08f : 1.f;
            const float center = y + tiles.at(key).height * scale / 2 - (selected ? 2 : 0);
            tile(key, x, center, dim ? 0xb3ffffff : White, scale, 310, true, &postArt);
        };
        prompt(question ? "save" : "replace", 160, 76, false, false);
        prompt("yes", 100, 128, screen.cursor == 0, screen.cursor != 0);
        prompt("no", 220, 128, screen.cursor == 1, screen.cursor != 1);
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
    screen.cheatCodeStep = 0;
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
        frame = PanelEntranceFrames;
    }
    transitioning = false;
    fromTitle = true;
    returning = true;
    frame = std::min(frame, PanelEntranceFrames);
}
void OpenTitlePanel(bool music)
{
    if (music && Selection::ArtLoaded())
    {
        static_cast<Renderer *>(g_Supervisor.gfxDevice)->Finish();
        Selection::Close();
    }
    if (music && !MusicScreen::Prepare())
    {
        Selection::LoadArt();
        TouhouCtr::Log::Error("Music Room load failed, linear free %lu KiB",
                              static_cast<unsigned long>(linearSpaceFree() / 1024));
        return;
    }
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
        frame = std::max(0, frame - PanelReturnStep);
        if (!frame)
        {
            if (musicActive)
            {
                static_cast<Renderer *>(g_Supervisor.gfxDevice)->Finish();
                MusicScreen::Release();
                Selection::LoadArt();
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
        frame = std::min(PanelEntranceFrames, frame + 1);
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
    modeFadeFrame = 0;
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
            drawBoard(*scores, difficulty, player, shot);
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
    const float backdropOpacity = ShowingTitle() ? PanelBackdropOpacity(frame) : 1.f;
    const char *key = replay ? (top ? "replay" : "replayLower") : (top ? "result" : "resultLower");
    background(key, top, backdropOpacity);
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
static bool PracticeCode()
{
    auto &step = scores->cheatCodeStep;
    if (page != Board || difficulty != DIFF_EXTRA || !(hidKeysHeld() & (KEY_L | KEY_R)))
    {
        step = 0;
        return false;
    }
    const u32 pressed = hidKeysDown() & ~(KEY_L | KEY_R);
    if (!pressed)
        return true;
    const u32 expected = step < 5 ? KEY_START : step < 7 ? KEY_A : KEY_B;
    if (pressed != expected)
        step = pressed == KEY_START ? 1 : 0;
    else if (++step == 10)
    {
        step = 0;
        Training::UnlockAll();
        g_SoundPlayer.PlaySoundByIdx(SOUND_EXTEND, 0);
    }
    return true;
}

bool Update()
{
    frame = std::min(PanelEntranceFrames, frame + 1);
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
    if (scores && PracticeCode())
        return false;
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
    frame = std::min(PanelEntranceFrames, frame + 1);
    if (m.menuSubState == 3)
    {
        modeCursor = m.cursor;
        modeFadeFrame = std::min(MenuFrames, modeFadeFrame + 1);
    }
    else
    {
        modeFadeFrame = std::max(0, modeFadeFrame - 1);
    }
    int x = tapX, y = tapY;
    if (modeFadeFrame > 0 && modeFadeFrame < MenuFrames)
        y = -1;
    if (m.menuSubState == 1)
        m.selectedStage = -1;
    if ((m.menuSubState == 1 || m.menuSubState == 2) && m.replayFilesNum)
    {
        const StageGrid grid(m.replays[m.chosenReplay]);
        if (y >= grid.divider && x >= 112 && x < 208)
            return TH_BUTTON_SHOOT;
        if (m.menuSubState == 1 && y >= 0 && y < 42)
            return x < 160 ? TH_BUTTON_UP : TH_BUTTON_DOWN;
        const int stage = grid.at(x, y);
        if (stage >= 0 && m.menuSubState == 1)
        {
            m.selectedStage = stage;
            return TH_BUTTON_SHOOT;
        }
        if (m.menuSubState == 2)
        {
            const int next = (down & (KEY_LEFT | KEY_RIGHT)) ? grid.across(m.cursor) : stage;
            if (next >= 0 && next != m.cursor)
            {
                m.cursor = next;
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
    if (previous == 2 && replays->menuSubState == 3)
        select();
}
} // namespace Ctr::Records
