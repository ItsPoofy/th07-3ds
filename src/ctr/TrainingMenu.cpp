#include "Renderer.hpp"
#include "AnmManager.hpp"
#include "Controller.hpp"
#include "Display.hpp"
#include "GameManager.hpp"
#include "MainMenu.hpp"
#include "Menu.hpp"
#include "PracticeArt.hpp"
#include "PracticeData.hpp"
#include "Records.hpp"
#include "Selection.hpp"
#include "SoundPlayer.hpp"
#include "Supervisor.hpp"
#include "Training.hpp"
#include <algorithm>
#include <array>
#include <touhou_ctr/ScreenTypes.hpp>
#include <cstdio>
#include <string>
#include <vector>

namespace Ctr::Training
{
namespace
{
enum Screen
{
    Off,
    Mode,
    Selecting,
    Setup,
    Options,
    List,
    RouteList
};
enum Field
{
    StageChoice,
    StartPoint,
    Detail,
    Phase,
    Settings,
    Launch
};
Screen screen;
bool custom;
int cursor, parent, listRow, tap = -1, tapX, held, delay;
int choices[32], choiceCount;
void ResetPanelTransition();

void ChangeScreen(Screen next)
{
    screen = next;
    delay = MenuFrames;
    held = 0;
    tap = -1;
}
constexpr const char *targets[] = {"最初から", "道中",         "中ボス",  "ボス",
                                   "通常攻撃", "スペルカード", "フレーム"};
constexpr const char *fields[] = {"ステージ", "開始地点",   "場面",
                                  "フェーズ", "オプション", "練習開始"};
constexpr const char *labels[] = {"残機",
                                  "ボム",
                                  "パワー",
                                  "スコア",
                                  "グレイズ",
                                  "点アイテム",
                                  "累計点アイテム",
                                  "ステージ点アイテム",
                                  "桜点",
                                  "桜点最大値",
                                  "桜点＋",
                                  "スペルボーナス",
                                  "ランク",
                                  "ランク固定",
                                  "停止するまで繰り返す",
                                  "区間終了で停止",
                                  "会話スキップ",
                                  "機体偽装"};
bool confirmed;
bool OptionEnabled(int i)
{
    if (i == Skip)
    {
        return setup.section >= 0 && sections[setup.section].dialogue >= 0;
    }
    if (i == Total || i == StagePoints)
    {
        return setup.values[Points] == 0;
    }
    return true;
}
constexpr int maximum[] = {8,       8,     128, 999999999, 99999, 9999, 9999, 9999, 9999990,
                           9999990, 50000, 30,  99,        1,     1,    1,    1,    6};
constexpr const char *routes[] = {"選択中", "霊符", "夢符", "魔符", "恋符", "幻符", "時符"};
constexpr int lastFrame[] = {5047, 7651, 3398, 14833, 6118, 2643, 8803, 9263};
int Wrap(int value, int count)
{
    return (value % count + count) % count;
}
bool SectionTarget()
{
    return setup.target >= Midboss && setup.target <= Spell;
}
bool Allowed(int index)
{
    const auto &s = sections[index];
    if (s.stage != setup.stage || !(s.difficulties & (1 << setup.difficulty)))
    {
        return false;
    }
    if (setup.target == Midboss || setup.target == Boss)
    {
        return s.encounter == setup.target - 1;
    }
    return setup.target == Spell ? s.firstCard >= 0 : s.firstCard < 0;
}
void ResetDetail()
{
    setup.section = -1;
    setup.phase = setup.frame = 0;
    setup.portion = 1;
    if (SectionTarget())
    {
        for (int i = 0; i < int(std::size(sections)); ++i)
        {
            if (Allowed(i) && Known(Card(i)))
            {
                setup.section = i;
                break;
            }
        }
    }
}
bool Startable()
{
    return Visited(setup.difficulty, setup.stage) &&
           (!SectionTarget() ||
            (setup.section >= 0 && Allowed(setup.section) && Known(Card(setup.section))));
}
int Phases()
{
    if (setup.section < 0)
    {
        return 1;
    }
    auto &s = sections[setup.section];
    return s.phases[1] >= 0 ? 3 : s.phases[0] >= 0 ? 2 : 1;
}
int FieldAt(int row)
{
    if (row >= Detail && setup.target == Beginning)
    {
        ++row;
    }
    if (row >= Phase && Phases() == 1)
    {
        ++row;
    }
    return row;
}
int Rows()
{
    if (screen == Mode)
    {
        return 2;
    }
    if (screen == RouteList)
    {
        return 7;
    }
    if (screen == List)
    {
        return choiceCount;
    }
    if (screen == Options)
    {
        return setup.stage == 4 && setup.target != Beginning ? OptionCount + 1 : OptionCount;
    }
    return 6 - (setup.target == Beginning) - (Phases() == 1);
}
int First()
{
    return std::clamp(cursor - 4, 0, std::max(0, Rows() - 8));
}
// The draw and input paths share the same availability rules.
bool RowEnabled(int row)
{
    if (row < 0 || row >= Rows())
        return false;
    if (screen == Options)
        return row == Rows() - 1 || OptionEnabled(row);
    if (screen == List)
        return FieldAt(parent) != Detail || !SectionTarget() || Known(Card(choices[row]));
    if (screen == Setup)
    {
        const int field = FieldAt(row);
        if (field == StageChoice)
            return setup.difficulty < 4;
        if (field == Launch)
            return Startable();
        if (field == Detail && SectionTarget())
            return setup.section >= 0 && Known(Card(setup.section));
    }
    return true;
}
int EnabledRow(int from, int direction)
{
    const int count = Rows();
    if (!count)
        return -1;
    for (int i = 0; i < count; ++i)
    {
        const int row = Wrap(from + i * direction, count);
        if (RowEnabled(row))
            return row;
    }
    return -1;
}

int Value(int field)
{
    if (field == StageChoice)
    {
        return setup.stage;
    }
    if (field == StartPoint)
    {
        return setup.target;
    }
    if (field == Phase)
    {
        return setup.phase;
    }
    if (setup.target == Portion)
    {
        return setup.portion;
    }
    if (setup.target == Frame)
    {
        return setup.frame;
    }
    return setup.section;
}
void Fill(int field)
{
    choiceCount = 0;
    if (field == StageChoice)
    {
        if (setup.difficulty >= 4)
        {
            choices[choiceCount++] = setup.difficulty + 3;
        }
        else
        {
            for (int i = 1; i <= 6; ++i)
            {
                if (Visited(setup.difficulty, i))
                {
                    choices[choiceCount++] = i;
                }
            }
        }
    }
    else if (field == Detail && SectionTarget())
    {
        for (int i = 0; i < int(std::size(sections)); ++i)
        {
            if (Allowed(i))
            {
                choices[choiceCount++] = i;
            }
        }
    }
    else
    {
        const int count = field == StartPoint ? 7
                          : field == Phase    ? Phases()
                                              : counts[setup.stage - 1];
        for (int i = 0; i < count; ++i)
        {
            choices[choiceCount++] = i + (field == Detail);
        }
    }
    listRow = 0;
    for (int i = 0; i < choiceCount; ++i)
    {
        if (choices[i] == Value(field))
        {
            listRow = i;
        }
    }
}
void Choose(int field, int value)
{
    if (field == StageChoice)
    {
        setup.stage = value;
        ResetDetail();
    }
    else if (field == StartPoint)
    {
        setup.target = value;
        ResetDetail();
    }
    else if (field == Phase)
    {
        setup.phase = value;
    }
    else if (setup.target == Portion)
    {
        setup.portion = value;
    }
    else if (Known(Card(value)))
    {
        setup.section = value;
        setup.phase = 0;
    }
}
void Adjust(int &value, int low, int high, int step, int direction)
{
    if (value >= high && direction > 0)
    {
        value = low;
    }
    else if (value <= low && direction < 0)
    {
        value = high;
    }
    else
    {
        value = std::clamp(value + step * direction, low, high);
    }
}
void ChangeOption(int direction)
{
    auto &v = setup.values;
    const bool extra = setup.difficulty >= 4;
    int high = cursor == Rank && !v[Lock] ? (extra ? 20 : 32) : maximum[cursor];
    int step = cursor == Cherry || cursor == Maximum ? 10 : 1;
    if (high >= 1000)
    {
        if (g_CurFrameRawInput & TH_BUTTON_FOCUS)
        {
            step *= 100;
        }
        if (held > 90)
        {
            step *= 100;
        }
        else if (held > 30)
        {
            step *= 10;
        }
    }
    Adjust(v[cursor], cursor == Rank ? (extra ? 12 : 10) : 0, high, step, direction);
    if (!v[Lock])
    {
        v[Rank] = std::min(v[Rank], extra ? 20 : 32);
    }
    if (cursor == Cherry)
    {
        v[Maximum] = std::max(v[Maximum], v[Cherry]);
    }
    if (cursor == Maximum)
    {
        v[Cherry] = std::min(v[Maximum], v[Cherry]);
    }
}
void EnterSetup(MainMenu &menu)
{
    menu.SetMenuState(MENU_STATE_SELECT_PRACTICE_STAGE);
    ChangeScreen(Setup);
    ResetPanelTransition();
    cursor = 0;
    g_GameManager.practice = 1;
    int difficulty = g_Supervisor.cfg.defaultDifficulty;
    if (difficulty >= 4)
    {
        cursor = 1;
    }
    if (setup.difficulty != difficulty || !Visited(difficulty, setup.stage) ||
        (difficulty >= 4 && setup.stage != difficulty + 3))
    {
        setup.difficulty = difficulty;
        setup.stage = difficulty >= 4 ? difficulty + 3 : 1;
        setup.values[Rank] = difficulty >= 4 ? 20 : 16;
        ResetDetail();
    }
}
std::string Name(int field, int value)
{
    if (field == StageChoice)
    {
        return value == 7   ? "エクストラ"
               : value == 8 ? "ファンタズム"
                            : "ステージ" + std::to_string(value);
    }
    if (field == StartPoint)
    {
        return targets[value];
    }
    if (field == Phase)
    {
        return value == 0         ? "最初から"
               : value == 2       ? "発狂"
               : setup.stage == 7 ? "全展開"
                                  : "第２段階";
    }
    if (setup.target == Portion)
    {
        // thprac TH07 chapter split, before and after the midboss.
        constexpr int firstHalf[] = {2, 1, 2, 4, 3, 2, 5, 5};
        const int first = firstHalf[setup.stage - 1];
        if (first == counts[setup.stage - 1])
        {
            return "区間" + std::to_string(value);
        }
        return value <= first ? "前半" + std::to_string(value)
                              : "後半" + std::to_string(value - first);
    }
    if (!SectionTarget())
    {
        return std::to_string(value);
    }
    if (value < 0 || !Known(Card(value)))
    {
        return "????????";
    }
    const std::string text = sections[value].label;
    if (text == "Chaos")
    {
        return "混沌";
    }
    if (text == "Spell")
    {
        return "";
    }
    const auto number = text.substr(text.find_first_of("12345678"), 1);
    if (text.find("Mid") != std::string::npos)
    {
        return "中ボス通常" + number;
    }
    if (text.find("Lunasa") != std::string::npos)
    {
        return "ルナサ 通常" + number;
    }
    if (text.find("Merlin") != std::string::npos)
    {
        return "メルラン 通常" + number;
    }
    if (text.find("Lyrica") != std::string::npos)
    {
        return "リリカ 通常" + number;
    }
    return "通常" + number;
}
const char *Label(int field)
{
    if (field == Detail && !SectionTarget())
    {
        return setup.target == Portion ? "区間" : targets[setup.target];
    }
    return fields[field];
}
void Sound(int sound)
{
    g_SoundPlayer.PlaySoundByIdx(sound, 0);
}
} // namespace

void OpenMode()
{
    ChangeScreen(Mode);
    ResetPanelTransition();
    custom = false;
    cursor = 0;
}
int ModeIndex()
{
    return cursor;
}
bool Choosing()
{
    return screen == Mode;
}
bool SetupVisible()
{
    return screen >= Setup;
}
bool Custom()
{
    return custom && screen != Off;
}
void ReturnToSetup(MainMenu &menu)
{
    running = false;
    custom = true;
    menu.isPracticeMode = 0;
    g_Supervisor.cfg.defaultDifficulty = setup.difficulty;
    EnterSetup(menu);
}
bool Touch(int x, int y)
{
    if (screen != Mode && screen < Setup)
    {
        return false;
    }
    if (delay)
    {
        return true;
    }
    tapX = x;
    if (screen == Mode)
    {
        const int top = 71;
        const int step = 49;
        if (x >= 20 && x < 300 && y >= top && y < top + 2 * step)
        {
            tap = (y - top) / step;
        }
    }
    else if (y >= 35 && y < 219)
    {
        for (int row = First(); row < std::min(First() + 8, Rows()); ++row)
        {
            const int top =
                35 + (row - First()) * 23 + (screen == Setup && row == Rows() - 1 ? 6 : 0);
            if (y >= top && y < top + 23)
            {
                tap = row;
                break;
            }
        }
    }
    return true;
}
bool DifficultyUnlocked(int level)
{
    if (FullyUnlocked())
        return true;
    if (level == 4)
    {
        return g_GameManager.HasReachedMaxClearsAnyShotType();
    }
    if (level == 5)
    {
        return g_GameManager.HasUnlockedPhantasmAndMaxClears();
    }
    return true;
}
void ConfirmStart()
{
    confirmed = true;
}
bool Input(MainMenu &menu)
{
    if (screen == Off || running)
    {
        return false;
    }
    if (screen == Selecting)
    {
        if (menu.menuState == MENU_STATE_PRACTICE_SELECT_DIFFICULTY)
        {
            if (menu.menuSubState == MENU_SUBSTATE_SELECT_INPUT &&
                WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU))
            {
                Sound(SOUND_BACK);
                ChangeScreen(Mode);
                cursor = custom;
                return true;
            }
            if (!custom)
            {
                return false;
            }
            if (menu.stateTimer++ < MenuFrames)
            {
                return true;
            }
            menu.menuSubState = MENU_SUBSTATE_SELECT_INPUT;
            if (WAS_PRESSED_RAW(TH_BUTTON_LEFT | TH_BUTTON_RIGHT))
            {
                menu.cursor =
                    menu.cursor < 4 ? 4 : std::clamp(int(g_Supervisor.cfg.defaultDifficulty), 0, 3);
                Sound(SOUND_MOVE_MENU);
                return true;
            }
            menu.MoveCursorVertical(6);
            if (WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
            {
                if (!DifficultyUnlocked(menu.cursor))
                {
                    return true;
                }
                g_Supervisor.cfg.defaultDifficulty = menu.cursor;
                menu.SetMenuState(MENU_STATE_PRACTICE_SELECT_CHARACTER);
                menu.cursor = g_GameManager.character;
                Sound(SOUND_SELECT);
            }
            return true;
        }
        if (custom && menu.menuState == MENU_STATE_PRACTICE_SELECT_SHOTTYPE &&
            menu.menuSubState == MENU_SUBSTATE_SELECT_INPUT &&
            WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
        {
            g_GameManager.shotType = menu.cursor;
            EnterSetup(menu);
            Sound(SOUND_SELECT);
            return true;
        }
        if (menu.menuState == MENU_STATE_PRE_INPUT)
        {
            screen = Off;
        }
        return false;
    }
    if (delay > 0)
    {
        --delay;
        return true;
    }
    if (confirmed)
    {
        confirmed = false;
        if (screen == Setup && Startable())
        {
            running = true;
            screen = Off;
            g_GameManager.practice = 1;
            g_GameManager.replay = 0;
            g_GameManager.currentStage = setup.stage - 1;
            g_GameManager.difficulty = setup.difficulty;
            g_Supervisor.curState = SUPERVISOR_STATE_GAMEMANAGER;
            g_Supervisor.StopAudio();
            while (g_SoundPlayer.ProcessQueues())
            {
            }
        }
        return true;
    }
    bool accept = WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU);
    bool back = WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU);
    int horizontal = (g_CurFrameRawInput & TH_BUTTON_RIGHT ? 1 : 0) -
                     (g_CurFrameRawInput & TH_BUTTON_LEFT ? 1 : 0);
    if (!horizontal || WAS_PRESSED_RAW(TH_BUTTON_LEFT | TH_BUTTON_RIGHT))
    {
        held = 0;
    }
    else
    {
        ++held;
    }
    if (held && (held < 16 || held % (held > 45 ? 2 : 4)))
    {
        horizontal = 0;
    }
    int vertical = WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_DOWN) ? 1
                   : WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_UP) ? -1
                                                                 : 0;
    if (tap >= 0)
    {
        const int touched = tap;
        tap = -1;
        if (!RowEnabled(touched))
            return true;
        // Match TH06: first tap focuses a row; a second tap activates it
        // or adjusts its value, instead of instantly changing a setting.
        if (cursor != touched)
        {
            cursor = touched;
            Sound(SOUND_MOVE_MENU);
            return true;
        }
        if (screen == Options && cursor != Rows() - 1 && tapX >= 160)
            horizontal = 1;
        else if (screen == Setup && FieldAt(cursor) < Settings && tapX >= 160)
            horizontal = 1;
        else
            accept = true;
    }
    if (vertical)
    {
        const int next = EnabledRow(cursor + vertical, vertical);
        if (next >= 0 && next != cursor)
        {
            cursor = next;
            Sound(SOUND_MOVE_MENU);
        }
        return true;
    }
    if (!accept && !back && !horizontal)
    {
        return true;
    }
    if (!back && !RowEnabled(cursor))
        return true;
    Sound(back ? SOUND_BACK : accept ? SOUND_SELECT : SOUND_MOVE_MENU);
    if (screen == Mode)
    {
        if (back)
        {
            screen = Off;
            custom = false;
            menu.menuSubState = MENU_SUBSTATE_SELECT_RETURN_TITLE;
            menu.inputDelayTimer = 0;
            g_AnmManager->SetInterruptActiveVms(menu.vms, menu.vmCount, 6);
            // Let the normal difficulty exit run in this update.
            return false;
        }
        else if (accept)
        {
            custom = cursor == 1;
            screen = Selecting;
            menu.SetMenuState(MENU_STATE_PRACTICE_SELECT_DIFFICULTY);
            menu.cursor = std::clamp(int(g_Supervisor.cfg.defaultDifficulty), 0, custom ? 5 : 3);
        }
        return true;
    }
    if (screen == RouteList)
    {
        if (accept || back)
        {
            if (accept)
            {
                setup.values[Route] = cursor;
            }
            ChangeScreen(Options);
            cursor = Route;
        }
        return true;
    }
    if (screen == List || screen == Options)
    {
        if (back || (accept && screen == List))
        {
            if (!back)
            {
                int field = FieldAt(parent);
                if (field == Detail && SectionTarget() && !Known(Card(choices[cursor])))
                {
                    return true;
                }
                Choose(field, choices[cursor]);
            }
            ChangeScreen(Setup);
            cursor = parent;
        }
        else if (screen == Options)
        {
            if (cursor == Rows() - 1)
            {
                if (accept)
                {
                    std::copy_n(Session{}.values, OptionCount, setup.values);
                    setup.values[Rank] = setup.difficulty >= 4 ? 20 : 16;
                }
            }
            else if (cursor == Route && accept)
            {
                ChangeScreen(RouteList);
                cursor = setup.values[Route];
            }
            else if (OptionEnabled(cursor))
            {
                ChangeOption(horizontal ? horizontal : 1);
            }
        }
        else
        {
            const int next = EnabledRow(std::clamp(cursor + horizontal * 8, 0, Rows() - 1),
                                        horizontal < 0 ? -1 : 1);
            if (next >= 0)
                cursor = next;
        }
        return true;
    }
    if (back)
    {
        screen = Selecting;
        menu.SetMenuState(MENU_STATE_PRACTICE_SELECT_SHOTTYPE);
        menu.cursor = g_GameManager.shotType;
        return true;
    }
    int field = FieldAt(cursor);
    parent = cursor;
    if (field == StageChoice && setup.difficulty >= 4)
    {
        return true;
    }
    if (field == Launch)
    {
        if (accept && Startable())
        {
            Selection::Ask();
        }
    }
    else if (field == Settings)
    {
        if (accept)
        {
            ChangeScreen(Options);
            cursor = EnabledRow(0, 1);
        }
    }
    else if (field == Detail && setup.target == Frame)
    {
        int step = (g_CurFrameRawInput & TH_BUTTON_FOCUS) ? 60 : 1;
        Adjust(setup.frame, 0, lastFrame[setup.stage - 1],
               step * (held > 60   ? 60
                       : held > 20 ? 10
                                   : 1),
               horizontal ? horizontal : 1);
    }
    else
    {
        Fill(field);
        if (!choiceCount || (field == Detail && SectionTarget() && setup.section < 0))
        {
            return true;
        }
        if (accept)
        {
            const Screen previous = screen;
            screen = List;
            const int next = EnabledRow(listRow, 1);
            if (next < 0)
            {
                screen = previous;
                return true;
            }
            ChangeScreen(List);
            cursor = next;
        }
        else
        {
            for (int i = 0; i < choiceCount; ++i)
            {
                listRow = Wrap(listRow + horizontal, choiceCount);
                int value = choices[listRow];
                if (field == Detail && SectionTarget() && !Known(Card(value)))
                {
                    continue;
                }
                Choose(field, value);
                break;
            }
        }
    }
    return true;
}
void DrawSummary(float progress)
{
    using PracticeArt::Text;
    const float x = 272 + 400 * (1 - progress);
    const int alpha = int(255 * progress);
    const u32 white = TouhouCtr::Rgba(255, 255, 255, alpha), gold = TouhouCtr::Rgba(255, 255, 128, alpha);
    const int preview = screen == List && FieldAt(parent) == Detail && SectionTarget()
                            ? choices[cursor]
                            : setup.section;
    Text(Name(StageChoice, setup.stage), x, 64, 220, 0, white);
    Text(targets[setup.target], x, 100, 220, 0, white);
    int card = Card(preview);
    if (card >= 0 && Known(card))
    {
        Records::PracticeCard(card, x, 126, 228, gold, true);
        const auto &record = g_GameManager.catk[card];
        Text("履歴", x - 8, 152, 60, 1, white);
        Text(std::to_string(record.numSuccessesPerShot[6]) + "/" +
                 std::to_string(record.numAttemptsPerShot[6]),
             x + 2, 152, 110, -1, white);
    }
    else if (setup.target != Beginning)
    {
        Text(Name(Detail, SectionTarget() ? preview : Value(Detail)), x, 126, 228, 0, gold);
    }
}
namespace
{
// TH06 PracticeMenu.cpp panel layout and transition. The final setup action
// is the only centered row. Lists use the same left edge as the setting labels.
constexpr float RowsTop = 38, HeadingY = 6, ValueRight = 300, LabelLeft = 26, RowSpacing = 23,
                DividerY = 31;
constexpr int VisibleRows = 8;
struct Row
{
    std::string label, value;
    int card = -1;
    bool enabled = true;
};
struct Panel
{
    Screen page = Off;
    std::string heading;
    std::vector<Row> rows;
    int cursor = 0, first = 0;
    bool centeredLast = false;
};
Panel currentPanel, previousPanel;
int panelFrame = MenuFrames;
bool backwards;
void ResetPanelTransition()
{
    currentPanel = {};
    previousPanel = {};
    panelFrame = MenuFrames;
    backwards = false;
}
u32 RowColor(bool selected, bool enabled, unsigned alpha)
{
    if (!enabled)
    {
        return TouhouCtr::Rgba(125, 125, 125, alpha * 128 / 255);
    }
    return selected ? TouhouCtr::Rgba(255, 255, 128, alpha)
                    : TouhouCtr::Rgba(255, 255, 255, alpha * 128 / 255);
}
Row BuildRow(int i)
{
    if (screen == RouteList)
    {
        return {routes[i], ""};
    }
    if (screen == Options)
    {
        if (i == Rows() - 1)
        {
            return {"初期設定に戻す", ""};
        }
        const int v = setup.values[i];
        std::string value = i == Route  ? routes[v]
                            : i >= Lock ? (v ? "オン" : "オフ")
                                        : std::to_string(v);
        if (i == Score && v)
        {
            value += '0';
        }
        return {labels[i], value, -1, RowEnabled(i)};
    }
    const bool list = screen == List;
    const int field = FieldAt(list ? parent : i);
    if (field >= Settings)
    {
        return {Label(field), "", -1, RowEnabled(i)};
    }
    int value = list ? choices[i] : Value(field);
    const bool entry = field == Detail && SectionTarget();
    const int card = entry ? Card(value) : -1;
    const bool enabled = RowEnabled(i);
    const auto name = Name(field, value);
    if (list)
    {
        return {name, "", enabled ? card : -1, enabled};
    }
    return {Label(field), name, enabled ? card : -1, enabled};
}
void DrawPanel(const Panel &p, float slide, float opacity)
{
    using PracticeArt::Text;
    if (opacity <= 0 || p.rows.empty())
    {
        return;
    }
    const unsigned alpha = unsigned(opacity * 255);
    Text(p.heading, 160 + slide, HeadingY, 300, 0, TouhouCtr::Rgba(255, 255, 255, alpha));
    const auto divider = TouhouCtr::Rgba(94, 51, 45, alpha);
    Ctr::ScreenBatch::Solid(28 + slide, (DividerY) - .5f, 0, 264, 1, divider);
    int count = p.rows.size();
    for (int i = p.first; i < std::min(count, p.first + VisibleRows); ++i)
    {
        const auto &row = p.rows[i];
        bool selected = i == p.cursor;
        float y = RowsTop + (i - p.first) * RowSpacing - (selected ? 1 : 0);
        auto color = RowColor(selected, row.enabled, alpha);
        if (p.centeredLast && i == count - 1)
        {
            const float top = RowsTop + std::min(count - 1, VisibleRows) * RowSpacing + 6;
            Ctr::ScreenBatch::Solid(28 + slide, (top - 4) - .5f, 0, 264, 1, divider);
            Text(row.label, 160 + slide, top - (selected ? 1 : 0), 280, 0, color);
            continue;
        }
        if (row.card >= 0 && p.page == List)
        {
            Records::PracticeCard(row.card, LabelLeft + slide, y, 274, color, -1);
            continue;
        }
        const int valueWidth = row.card >= 0 ? 196 : std::min(196, PracticeArt::Width(row.value));
        const int width = row.value.empty() && row.card < 0 ? 274 : 262 - valueWidth;
        Text(row.label, LabelLeft + slide, y, width, -1, color);
        if (row.card >= 0)
        {
            Records::PracticeCard(row.card, ValueRight + slide, y, 196, color, 1);
        }
        else if (!row.value.empty())
        {
            Text(row.value, ValueRight + slide, y, valueWidth, 1, color);
        }
    }
    if (p.first > 0)
    {
        DrawCursor(310 + slide, 46, -1.57079633f, opacity);
    }
    if (p.first + VisibleRows < count)
    {
        DrawCursor(310 + slide, 207, 1.57079633f, opacity);
    }
}
} // namespace
void DrawControls(float progress)
{
    if (!SetupVisible())
    {
        DrawPanel(currentPanel, 320 * (1 - progress), progress);
        return;
    }
    if (currentPanel.page != screen)
    {
        backwards = screen == Setup || currentPanel.page == RouteList;
        previousPanel = std::move(currentPanel);
        currentPanel = {};
        currentPanel.page = screen;
        panelFrame = previousPanel.page == Off || progress < 1 ? MenuFrames : 0;
    }
    currentPanel.heading =
        screen == RouteList ? "機体偽装"
        : screen == Options ? "オプション"
        : screen == List ? (FieldAt(parent) == Detail && SectionTarget() ? targets[setup.target]
                                                                         : Label(FieldAt(parent)))
                         : "カスタム練習";
    currentPanel.cursor = cursor;
    currentPanel.first = First();
    currentPanel.centeredLast = screen == Setup;
    currentPanel.rows.resize(Rows());
    for (int i = First(); i < std::min(First() + VisibleRows, Rows()); ++i)
    {
        currentPanel.rows[i] = BuildRow(i);
    }
    const float p = SlideProgress(panelFrame);
    const int direction = backwards ? -1 : 1;
    if (panelFrame < MenuFrames)
    {
        DrawPanel(previousPanel, -direction * 320 * p, 1 - p);
        ++panelFrame;
    }
    DrawPanel(currentPanel, 320 * (1 - progress) + direction * 320 * (1 - p), progress * p);
}
} // namespace Ctr::Training
