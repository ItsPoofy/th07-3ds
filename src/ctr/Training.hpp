#pragma once
struct MainMenu;
namespace Ctr::Training
{
enum Target
{
    Beginning,
    Portion,
    Midboss,
    Boss,
    Nonspell,
    Spell,
    Frame
};
enum Option
{
    Lives,
    Bombs,
    Power,
    Score,
    Graze,
    Points,
    Total,
    StagePoints,
    Cherry,
    Maximum,
    Plus,
    Captures,
    Rank,
    Lock,
    Repeat,
    Stop,
    Skip,
    Route,
    OptionCount
};
struct Session
{
    int difficulty = 1, stage = 1, portion = 1, frame = 0, section = -1, phase = 0;
    int target = Beginning;
    int values[OptionCount] = {8, 8, 128, 0, 0, 0, 0, 0, 0, 200000, 0, 0, 16, 0, 0, 1, 1, 0};
};
extern Session setup;
extern bool running;
bool FullyUnlocked();
void UnlockAll();
bool Known(int card);
bool Visited(int level, int stage);
int Card(int section);
bool Prepare(void *data, unsigned size);
bool BossMusic();
void Start();
void Tick();
void Complete();
bool Countdown();
bool TouchReturn(int x, int y);
extern int remaining, returnChoice;
void Finish();
void RecordSpell(int card);
int Shot(int actual);
void OpenMode();
void ReturnToSetup(MainMenu &menu);
bool Input(MainMenu &menu);
bool Touch(int x, int y);
bool Custom();
bool Choosing();
int ModeIndex();
bool SetupVisible();
void DrawSummary(float progress);
void DrawControls(float progress);
bool DifficultyUnlocked(int level);
void ConfirmStart();
} // namespace Ctr::Training
