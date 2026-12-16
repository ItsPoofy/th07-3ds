#pragma once
#include "inttypes.hpp"
struct MainMenu;
struct ScoreDat;
struct ReplayFile;
struct ResultScreen;
namespace Ctr::Records
{
bool ReloadArt();
bool Active();
void PracticeCard(int card, int x, int y, int width, u32 color, int alignment);
bool Prepare(ScoreDat *data);
void OpenTitlePanel(bool music);
bool UpdateTitlePanel(MainMenu &menu);
bool IsMusic();
bool Returning();
void StartReturn();
void LeaveTitle();
bool WaitingForPanel();
bool ShowingTitle();
bool IsReplay();
void Open(ResultScreen &screen);
void Open(MainMenu &menu);
void Close();
void OpenPostGame(ResultScreen &screen);
void RememberPlayback(const char *path);
bool ShowingPostGame();
u16 TouchPostGame(int x, int y);
void DrawPostGame(bool top);
bool DrawPostGameBackdrop();
void Remember(int index, const ReplayFile &file);
void Input(u32 down);
bool Update();
u16 ReplayInput(u32 down);
void ReplayTransition(int previous);
void DrawTop();
void DrawBottom();
} // namespace Ctr::Records
