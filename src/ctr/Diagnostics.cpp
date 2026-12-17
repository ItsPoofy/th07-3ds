#include "Diagnostics.hpp"
#include "BulletManager.hpp"
#include "EnemyManager.hpp"
#include "GameManager.hpp"
#include "Renderer.hpp"
#include "Supervisor.hpp"
#include <iterator>

namespace
{
// Chain priorities from Chain.hpp. Priorities shared by two callbacks name both.
constexpr const char *UpdateNames[] = {"supervisor",      "ascii",         "game",        "menu_music_room",
                                       "ending",          "replay_high",   "replay_low",  "stage",
                                       "player",          "unused",        "enemy",       "effects",
                                       "bullets",         "gui",           "result",      "screen_effect",
                                       "replay_rec_high", "replay_rec_low"};
constexpr const char *DrawNames[] = {"menu_music_room", "ending",     "game",       "stage_high",    "stage_low",
                                     "enemy_high",      "player_high", "enemy_low", "player_low",    "effects",
                                     "bullets",         "popups",     "gui",        "result",        "replay",
                                     "supervisor",      "ascii",      "screen_effect"};
constexpr const char *SectionNames[] = {
    "compose_top",     "compose_top_hud", "compose_bottom",  "compose_flush", "items_update",
    "bullets_update",  "lasers_update",  "lasers_draw",   "items_draw",    "bullets_draw",
    "enemy_timeline",  "enemy_move",     "enemy_scripts", "enemy_anm",     "sfx_mix"};
static_assert(std::size(SectionNames) == size_t(Ctr::Diagnostics::Section::Count));
void Describe(TouhouCtr::Profiler::ReportText &text)
{
    const bool playing = g_Supervisor.curState == SUPERVISOR_STATE_GAMEMANAGER;
    text.Append(" scene=%d stage=%d difficulty=%d replay=%d bullets=%d spell=%d capturing=%d",
                int(g_Supervisor.curState), playing ? int(g_GameManager.currentStage) : 0,
                int(g_GameManager.difficulty), playing && g_GameManager.replay,
                playing ? int(g_BulletManager.bulletCount) : 0,
                playing && g_EnemyManager.spellcardInfo.isActive ? int(g_EnemyManager.spellcardInfo.spellcardIdx) : -1,
                playing && g_EnemyManager.spellcardInfo.isCapturing);
}
void PassChanged()
{
    if (g_Supervisor.gfxDevice)
        static_cast<Ctr::Renderer *>(g_Supervisor.gfxDevice)->KickPassDraws();
}
} // namespace

void Ctr::Diagnostics::Initialize()
{
    TouhouCtr::Log::Initialize("sdmc:/3ds/th07");
    TouhouCtr::Profiler::Configure({"TH07", "sdmc:/3ds/th07", UpdateNames, std::size(UpdateNames), DrawNames,
                                    std::size(DrawNames), Describe, PassChanged, SectionNames,
                                    std::size(SectionNames)});
    TouhouCtr::Profiler::SetEnabled(TouhouCtr::Log::ProfilerRequested());
}
void Ctr::Diagnostics::Apply(bool performanceLog, u32 logCategories)
{
    TouhouCtr::Log::SetCategories(logCategories);
    TouhouCtr::Profiler::SetEnabled(performanceLog || TouhouCtr::Log::ProfilerRequested());
}
void Ctr::Diagnostics::Shutdown()
{
    TouhouCtr::Profiler::Shutdown();
    TouhouCtr::Log::Shutdown();
}
