#include "Training.hpp"
#include "AnmIdx.hpp"
#include "AnmManager.hpp"
#include "BulletManager.hpp"
#include "Controller.hpp"
#include "EclManager.hpp"
#include "EnemyManager.hpp"
#include "FileSystem.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "Player.hpp"
#include "PracticeData.hpp"
#include "SoundPlayer.hpp"
#include "Stage.hpp"
#include "Supervisor.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Ctr::Training
{
Session setup;
bool running;
int remaining, returnChoice;
namespace
{
struct Progress
{
    unsigned char visits[6][8], spells[141];
};
Progress progress{};
bool unlocked;
bool loaded;
void ProgressFile(bool save)
{
    if (loaded && !save)
    {
        return;
    }
    loaded = true;
    if (auto *file = fopen(FileSystem::GetPrefPath("practice.dat").c_str(), save ? "wb" : "rb"))
    {
        if (save)
        {
            fwrite(&progress, sizeof(progress), 1, file);
            fputc(unlocked, file);
        }
        else if (!fread(&progress, sizeof(progress), 1, file))
        {
            progress = {};
        }
        else
        {
            unlocked = fgetc(file) == 1;
        }
        fclose(file);
    }
}

Warp start{};
int route, endFrame, returnTap = -1;
bool seenBoss, seenSpell, seenAttack;
int previousTimer;
unsigned Checksum(const unsigned char *data, unsigned length)
{
    unsigned crc = ~0u;
    while (length--)
    {
        crc ^= *data++;
        for (int bit = 0; bit < 8; ++bit)
        {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return ~crc;
}
} // namespace
bool FullyUnlocked()
{
    ProgressFile(false);
    return unlocked;
}

void UnlockAll()
{
    ProgressFile(false);
    unlocked = true;
    ProgressFile(true);
}

bool Known(int card)
{
    if (card < 0)
    {
        return true;
    }
    ProgressFile(false);
    return unlocked || progress.spells[card] || g_GameManager.catk[card].numAttemptsPerShot[6];
}
bool Visited(int level, int stage)
{
    ProgressFile(false);
    if (unlocked || progress.visits[level][stage - 1])
    {
        return true;
    }
    int shot = g_GameManager.character * 2 + g_GameManager.shotType;
    if (level == 4)
    {
        return g_GameManager.HasReachedMaxClearsAnyDifficulty(shot);
    }
    if (level == 5)
    {
        return g_GameManager.HasUnlockedPhantasm(shot);
    }
    const auto &clears = g_GameManager.clrd[shot];
    const auto &record = g_GameManager.pscr[shot][stage - 1][level];
    int reached = std::max(clears.difficultyClearedWithRetries[level],
                           clears.difficultyClearedWithoutRetries[level]);
    return stage == 1 || (reached > 1 && stage <= reached + 1) || record.playCount || record.score;
}
void RecordSpell(int card)
{
    if (running || g_GameManager.demo || g_GameManager.replay || unsigned(card) >= 141)
    {
        return;
    }
    ProgressFile(false);
    progress.spells[card] = 1;
}
int Card(int index)
{
    if (index < 0 || sections[index].firstCard < 0)
    {
        return -1;
    }
    const auto &s = sections[index];
    return s.firstCard + (s.stage >= 7 ? 0 : setup.difficulty - (s.difficulties == 12 ? 2 : 0));
}
int Shot(int actual)
{
    return running && route >= 0 ? route : actual;
}
bool Prepare(void *data, unsigned size)
{
    if (!running)
    {
        return true;
    }
    int stage = setup.stage - 1;
    auto *bytes = static_cast<unsigned char *>(data);
    if (unsigned(stage) >= 8 || stage != g_GameManager.currentStage - 1 || size != lengths[stage] ||
        Checksum(bytes, size) != checksums[stage])
    {
        return false;
    }
    start = {};
    start.route = -1;
    if (setup.target == Portion)
    {
        if (setup.portion < 1 || setup.portion > counts[stage])
        {
            return false;
        }
        start = warps[portions[stage][setup.portion - 1]];
    }
    else if (setup.target == Frame)
    {
        start.frame = setup.frame;
        start.background = stage == 2 && setup.frame > 0;
    }
    else if (setup.target != Beginning)
    {
        if (unsigned(setup.section) >= std::size(sections) || unsigned(setup.phase) > 2)
        {
            return false;
        }
        const auto &s = sections[setup.section];
        if (s.stage != setup.stage || !(s.difficulties & (1 << setup.difficulty)))
        {
            return false;
        }
        int index = s.start;
        if (s.dialogue >= 0 && !setup.values[Skip])
        {
            index = s.dialogue;
        }
        if (setup.phase && s.phases[setup.phase - 1] >= 0)
        {
            index = s.phases[setup.phase - 1];
        }
        start = warps[index];
    }
    for (int i = 0; i < start.count; ++i)
    {
        const auto &edit = edits[start.first + i];
        if (edit.offset + edit.width > size)
        {
            return false;
        }
        memcpy(bytes + edit.offset, &edit.value, edit.width);
    }
    // Resurrection Butterfly skips the dialogue wait and resumes at the first attack.
    if (start.resurrection)
    {
        for (int pos = 0xbad8; pos < 0xc074; pos += 4)
        {
            // Only instruction timestamps change. Never rewrite operands.
            unsigned time;
            memcpy(&time, bytes + pos, 4);
            if (time == ~0u || time < 480)
            {
                break;
            }
            time -= 480;
            memcpy(bytes + pos, &time, 4);
            unsigned short length;
            memcpy(&length, bytes + pos + 6, 2);
            if (length < 12)
            {
                break;
            }
            pos += length - 4;
        }
    }
    route = setup.stage == 4 && setup.values[Route] ? setup.values[Route] - 1 : start.route;
    return true;
}
bool BossMusic()
{
    return running && setup.section >= 0 && sections[setup.section].music;
}
void Start()
{
    auto &game = g_GameManager;
    if (!running)
    {
        if (!game.replay && !game.demo && unsigned(game.currentStage - 1) < 8 &&
            unsigned(game.difficulty) < 6)
        {
            ProgressFile(false);
            progress.visits[game.difficulty][game.currentStage - 1] = 1;
        }
        return;
    }
    const auto &v = setup.values;
    auto &g = *game.globals;
    game.SetLivesRemaining(v[Lives]);
    game.SetBombsRemainingAndComputeCsum(v[Bombs]);
    g.currentPower = v[Power];
    g.score = g.guiScore = v[Score];
    g.grazeInTotal = g.grazeInStage = v[Graze];
    g.pointItemsCollectedForExtend = v[Points] ? v[Points] : v[Total];
    g.pointItemsCollectedThisStage = v[Points] ? v[Points] : v[StagePoints];
    for (int n = 0;; ++n)
    {
        int next = game.difficulty >= 4 ? (n == 0   ? 200
                                           : n == 1 ? 500
                                                    : 800 + 500 * (n - 2))
                   : n < 3              ? 50 + 75 * n
                   : n < 5              ? 300 + 150 * (n - 3)
                                        : 800 + 200 * (n - 5);
        if (g.pointItemsCollectedForExtend < next)
        {
            g.extendsFromPointItems = n;
            g.nextNeededPointItemsForExtend = next;
            break;
        }
    }
    game.cherry = g.cherryStart + v[Cherry];
    game.cherryMax = g.cherryStart + v[Maximum];
    game.cherryPlus = g.cherryStart + v[Plus];
    g.spellCardsCaptured = v[Captures];
    game.InitializeRank();
    game.rank.rank = v[Rank];
    if (v[Lock])
    {
        game.rank.minRank = game.rank.maxRank = v[Rank];
    }
    game.RegenerateGameIntegrityCsum();
    if (start.frame)
    {
        g_Player.playerState = PLAYER_STATE_ALIVE;
        for (int i = 0; i < g_EclManager.eclFile->timelineCount; ++i)
        {
            g_EnemyManager.timelines[i].timelineTime = start.frame;
        }
    }
    // Apply the configured gauge after the practice warp sets the player state.
    // A full gauge queues the normal border during spawn, or activates it
    // immediately for an already-alive player.
    if (game.cherryPlus >= g.cherryStart + 50000)
    {
        game.cherryPlus = g.cherryStart + 50000;
        if (g_Player.borderState != BORDER_ACTIVE)
            g_Player.ActivateBorder();
    }
    // Skipping the stage dialogue also bypasses its portrait, drops and background setup.
    const bool directBoss = setup.section >= 0 && sections[setup.section].encounter == 2 &&
                            (v[Skip] || sections[setup.section].dialogue < 0);
    if (directBoss || start.name)
        Gui::PrepareBoss();
    if (start.background)
    {
        auto *raw =
            reinterpret_cast<unsigned short *>(g_AnmManager->anmFiles[ANM_FILE_STAGE_BG].raw);
        if (raw)
        {
            for (int i : {0xa0, 0xd2, 0x104, 0x136})
            {
                raw[i] = 2;
            }
        }
    }
    if (directBoss && sections[setup.section].music)
    {
        g_Supervisor.PlayLoadedAudio(sections[setup.section].music);
    }
    seenBoss = seenSpell = seenAttack = false;
    remaining = 0;
    returnTap = -1;
    previousTimer = -1;
    endFrame = 0;
    if (setup.target == Frame || setup.target == Portion)
    {
        for (int i = 0; i < counts[setup.stage - 1]; ++i)
        {
            int frame = warps[portions[setup.stage - 1][i]].frame;
            if (frame > start.frame)
            {
                endFrame = frame;
                break;
            }
        }
    }
}
void Finish()
{
    if (!running && loaded && !g_GameManager.demo && !g_GameManager.replay)
    {
        ProgressFile(true);
    }
}
void Complete()
{
    if (remaining)
    {
        return;
    }
    if (setup.values[Repeat])
    {
        g_Supervisor.curState = SUPERVISOR_STATE_RESTART_FROM_BEGINNING;
        return;
    }
    remaining = 600;
    returnChoice = 1;
    returnTap = -1;
}

bool TouchReturn(int x, int y)
{
    if (!remaining)
    {
        return false;
    }
    if (x >= 14 && x < 306 && y >= 64 && y < 184)
    {
        returnTap = (y - 64) / 40;
    }
    return true;
}

bool Countdown()
{
    if (!running || !remaining)
    {
        return false;
    }
    const int before = returnChoice;
    if (WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_UP))
    {
        returnChoice = (returnChoice + 2) % 3;
    }
    if (WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_DOWN))
    {
        returnChoice = (returnChoice + 1) % 3;
    }
    bool accept = WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU);
    if (returnTap >= 0)
    {
        accept = returnTap == returnChoice;
        returnChoice = returnTap;
        returnTap = -1;
    }
    if (before != returnChoice)
    {
        g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
    }
    if (!--remaining || WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU))
    {
        returnChoice = 1;
        accept = true;
    }
    if (accept)
    {
        g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
        remaining = 0;
        if (returnChoice == 2)
        {
            running = false;
            g_GameManager.practice = 0;
        }
        g_Supervisor.curState =
            returnChoice == 0 ? SUPERVISOR_STATE_RESTART_FROM_BEGINNING : SUPERVISOR_STATE_MAINMENU;
    }
    return true;
}

void Tick()
{
    if (!running || remaining || g_GameManager.isInPauseMenu ||
        g_Supervisor.curState != SUPERVISOR_STATE_GAMEMANAGER)
    {
        return;
    }
    if (!setup.values[Stop])
    {
        return;
    }
    const bool spell = g_EnemyManager.spellcardInfo.isActive;
    const bool boss = g_EnemyManager.HasActiveBoss();
    bool done = endFrame && g_EnemyManager.timelines[0].timelineTime.current >= endFrame;
    if (setup.section >= 0)
    {
        if (Card(setup.section) >= 0)
        {
            done = seenSpell && !spell;
        }
        else
        {
            auto *enemy = g_EnemyManager.bosses[0];
            const int timer = enemy && enemy->timerCallbackThreshold >= 0 ? enemy->timer.current : -1;
            // Stages 4-6 reset timers while warping through earlier attacks. Wait for
            // a spell or boss exit, except when the sisters go straight to Nonspell 2.
            const auto &section = sections[setup.section];
            const bool scriptedWarp = section.stage >= 4 && section.stage <= 6;
            const bool firstPrismriver = section.stage == 4 && section.encounter == 2 &&
                                         section.dialogue >= 0;
            constexpr int prismriverSecondNonspellTimeout = 46;
            const bool nextNonspell = firstPrismriver && timer >= 0 &&
                                      enemy->timerCallbackSub == prismriverSecondNonspellTimeout;
            const bool timerReset = !scriptedWarp && timer >= 0 && timer < previousTimer;
            done = seenAttack && (spell || nextNonspell || timerReset);
            if (timer > 0)
            {
                seenAttack = true;
            }
            previousTimer = timer;
        }
    }
    if (done || (setup.section >= 0 && seenBoss && !boss))
    {
        Complete();
    }
    seenBoss |= boss;
    seenSpell |= spell;
}
} // namespace Ctr::Training
