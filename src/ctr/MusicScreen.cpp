#include "MusicHistory.hpp"
#include "Renderer.hpp"
#include "MusicScreen.hpp"
#include "Display.hpp"
#include "AnmIdx.hpp"
#include "AnmManager.hpp"
#include "AssetRoot.hpp"
#include "Controller.hpp"
#include "FileSystem.hpp"
#include "MusicRoom.hpp"
#include "SoundPlayer.hpp"
#include "Supervisor.hpp"
#include <algorithm>
#include <touhou_ctr/ScreenTypes.hpp>
#include <cstdio>
#include <memory>

namespace
{
constexpr int TimelineCenter = 179;
constexpr int Visible = 11, PageSize = 8, Count = 20;
struct Track
{
    char path[32];
    u16 title, rows;
};
static_assert(sizeof(Track) == 36);
Track tracks[Count];
constexpr int SheetHeight = 512;
C3D_Tex sheets[2]{}, heading{};
float opacity = 1;
u32 Fade(u32 color)
{
    return (color & 0xffffff) | (u32((color >> 24) * opacity) << 24);
}
int listCursor, first, selected, page;
int tapX, tapY = -1, pressed, highlight;

void Move(int index)
{
    listCursor = (index + Count) % Count;
    first = std::clamp(first, listCursor - Visible + 1, listCursor);
}
void Play(int index)
{
    Move(index);
    if (!MusicHistory::Heard(tracks[listCursor].path))
        return;
    selected = listCursor;
    page = 0;
    g_Supervisor.PlayAudio(tracks[selected].path);
    g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
}
void HandleTap(int x, int y)
{
    if (y >= 160 && y < 190 && x * 2 >= 145 && x * 2 < 495)
    {
        g_SoundPlayer.SeekMusic((x - 72.5f) / 175);
        return;
    }
    if (y < 195)
    {
        return;
    }
    pressed = std::clamp(x * 3 / 320, 0, 2);
    highlight = 8;
    if (pressed != 1)
    {
        int index = selected;
        for (int i = 0; i < Count; ++i)
        {
            index = (index + pressed - 1 + Count) % Count;
            if (MusicHistory::Heard(tracks[index].path))
            {
                Play(index);
                break;
            }
        }
    }
    else if (g_SoundPlayer.curBgmIdx < 0)
    {
        Play(selected);
    }
    else
    {
        g_SoundPlayer.PushCommand(g_SoundPlayer.MusicPaused() ? AUDIO_UNPAUSE : AUDIO_PAUSE, 0,
                                  nullptr);
        g_SoundPlayer.PlaySoundByIdx(SOUND_SELECT, 0);
    }
}

constexpr u32 Normal = 0xe0c0c0c0, Active = 0xffffffff;
void Tile(int u, int v, int width, int height, float x, float y, u32 color, float sx = 1,
          float sy = 1)
{
    const TouhouCtr::Tint tint = {Fade(color)};
    // A 14-pixel row can straddle the boundary between the two tiled sheets.
    while (height > 0)
    {
        const int top = v % SheetHeight;
        const int rows = std::min(height, SheetHeight - top);
        Tex3DS_SubTexture sub{u16(width), u16(rows), u / 1024.f, 1.f - float(top) / SheetHeight,
                              (u + width) / 1024.f, 1.f - float(top + rows) / SheetHeight};
        Ctr::ScreenBatch::Blit({&sheets[v / SheetHeight], &sub}, x, y, tint, sx, sy);
        v += rows;
        y += rows * sy;
        height -= rows;
    }
}
void Row(int row, int width, int x, int y, u32 color)
{
    Tile(row % 3 * 320, row / 3 * 14, width, 14, x, y, color);
}
void Time(int seconds, int x)
{
    char text[8] = "--:--";
    if (seconds >= 0)
    {
        std::snprintf(text, sizeof(text), "%02d:%02d", seconds / 60, seconds % 60);
    }
    for (int i = 0; i < 5; ++i)
    {
        const int glyph = text[i] == '-' ? 11 : text[i] == ':' ? 10 : text[i] - '0';
        Tile(glyph * 9, 14, 9, 14, x + i * 9, TimelineCenter - 7, Normal);
    }
}
} // namespace

void Ctr::MusicScreen::Touch(int x, int y)
{
    tapX = x;
    tapY = y;
}
void Ctr::MusicScreen::DrawTop(float alpha)
{
    opacity = alpha;
    if (!sheets[0].data)
    {
        return;
    }
    const float arrow = alpha * 200.f / 255;
    if (first > 0)
    {
        DrawCursor(372, 60, -1.57079633f, arrow);
    }
    if (first + Visible < Count)
    {
        DrawCursor(372, 218, 1.57079633f, arrow);
    }
    for (int i = 0; i < Visible; ++i)
    {
        const auto &track = tracks[first + i];
        const u32 color = first + i == listCursor ? Active : Normal;
        const bool known = MusicHistory::Heard(track.path);
        Row(track.title, known ? 266 : 22, 27, 59 + i * 15, color);
        if (!known)
            for (int j = 0; j < 10; ++j)
                Tile(99, 14, 9, 14, 49 + 9 * j, 59 + i * 15, color);
    }
}
void Ctr::MusicScreen::DrawBottom(float alpha)
{
    opacity = alpha;
    if (!sheets[0].data)
    {
        return;
    }
    constexpr int stops[] = {0,   11,  22,  33,  44,  54,  65,  76,  87,  98,  109, 120,
                             131, 142, 152, 163, 174, 185, 196, 207, 218, 229, 240};
    for (unsigned i = 0; i + 1 < std::size(stops); ++i)
    {
        Ctr::ScreenBatch::Solid(0, stops[i], 0, 320, stops[i + 1] - stops[i],
                          TouhouCtr::Rgba(27 - i, 0, 0, int(alpha * 255)));
    }
    const auto &track = tracks[selected];
    for (int i = 0; i < PageSize && page * PageSize + i < track.rows; ++i)
    {
        Row(track.title + 1 + page * PageSize + i, 296, 12, 18 + i * 17, Active);
    }

    float elapsed = 0, total = 0;
    const bool playing = g_SoundPlayer.MusicPosition(elapsed, total);
    const int filled = playing ? std::clamp(int(175 * elapsed / total + .5f), 0, 175) : 0;
    if (filled)
    {
        Tile(120, 14, 12, 16, 73, TimelineCenter - 4, Active, filled / 12.f, .5f);
    }
    if (filled < 175)
    {
        Tile(136, 14, 12, 16, 73 + filled, TimelineCenter - 4, Active, (175 - filled) / 12.f, .5f);
    }
    Time(playing ? int(elapsed) : -1, 20);
    Time(playing ? int(total) : -1, 256);
    for (int i = 0; i < 3; ++i)
    {
        const int label = i == 1 && (!playing || g_SoundPlayer.MusicPaused()) ? 3 : i;
        const u32 color = highlight && pressed == i ? TouhouCtr::Rgba(255, 96, 96, 255)
                          : i == 1                  ? Active
                                                    : Normal;
        Tile(label * 80, 0, 80, 14, 20 + 100 * i, 206, color);
    }
    if (highlight)
    {
        --highlight;
    }
}

bool Ctr::MusicScreen::Prepare()
{
    if (sheets[0].data && heading.data)
        return true;
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(TH07_LOCALIZED("music-room.bin"), "rb"),
                                                  fclose);
    if (!file || fread(tracks, sizeof(tracks), 1, file.get()) != 1)
    {
        return false;
    }
    for (const auto &track : tracks)
    {
        if (!track.rows || track.title + track.rows >= 219 || track.path[31])
        {
            return false;
        }
    }
    for (auto &sheet : sheets)
    {
        if (!C3D_TexInit(&sheet, 1024, SheetHeight, GPU_RGBA4) ||
            fread(sheet.data, sheet.size, 1, file.get()) != 1)
        {
            Release();
            return false;
        }
        C3D_TexFlush(&sheet);
        C3D_TexSetFilter(&sheet, GPU_NEAREST, GPU_NEAREST);
    }
    // The first music00 sprite uses the first 64 rows of a tiled 256-wide sheet.
    std::unique_ptr<u8, decltype(&free)> data(FileSystem::OpenFile("data/music00.anm", 0), free);
    u32 header = 0;
    if (data && g_LastFileSize >= 52)
    {
        memcpy(&header, data.get() + 48, sizeof(header));
    }
    constexpr unsigned bytes = 256 * 64 * sizeof(u16);
    if (!header || header > g_LastFileSize || g_LastFileSize - header < 16 + bytes ||
        !C3D_TexInit(&heading, 256, 64, GPU_RGBA4))
    {
        Release();
        return false;
    }
    memcpy(heading.data, data.get() + header + 16, bytes);
    C3D_TexFlush(&heading);
    C3D_TexSetFilter(&heading, GPU_LINEAR, GPU_LINEAR);
    return true;
}
void Ctr::MusicScreen::Release()
{
    if (heading.data)
    {
        C3D_TexDelete(&heading);
    }
    for (auto &sheet : sheets)
    {
        if (sheet.data)
            C3D_TexDelete(&sheet);
        sheet = {};
    }
    heading = {};
}
void Ctr::MusicScreen::DrawHeader(int frame, float alpha)
{
    const float remaining = 1.f - std::min(frame, 30) / 30.f;
    Tex3DS_SubTexture sub{256, 64, 0, 1, 1, 0};
    const TouhouCtr::Tint tint = TouhouCtr::Tint::Opacity(alpha);
    Ctr::ScreenBatch::Blit({&heading, &sub}, 12, 12 - 44 * remaining * remaining, tint, .5f, .5f);
}
void Ctr::MusicScreen::Open()
{
    listCursor = first = selected = page = highlight = 0;
    tapY = -1;
}
ZunResult MusicRoom::AddedCallback(MusicRoom *room)
{
    if (!Ctr::MusicScreen::Prepare() ||
        g_AnmManager->LoadSurface(0, "data/result/music.jpg") != ZUN_SUCCESS ||
        g_AnmManager->LoadAnms(ANM_FILE_MUSIC, "data/music00.anm", ANM_OFFSET_MUSIC) != ZUN_SUCCESS)
    {
        return ZUN_ERROR;
    }
    g_AnmManager->SetAnmIdxAndExecuteScript(&room->vm[0], ANM_SCRIPT_MUSIC);
    room->waitFramesCounter = 0;
    listCursor = first = selected = page = highlight = 0;
    tapY = -1;
    return ZUN_SUCCESS;
}
void Ctr::MusicScreen::Update()
{
    if (WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_UP) ||
        WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_DOWN))
    {
        Move(listCursor + (WAS_PRESSED_RAW_AND_IS_EIGHTH(TH_BUTTON_UP) ? -1 : 1));
        g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
    }
    if (WAS_PRESSED_RAW(TH_BUTTON_SELECTMENU))
    {
        Play(listCursor);
    }
    if (WAS_PRESSED_RAW(TH_BUTTON_LEFT) || WAS_PRESSED_RAW(TH_BUTTON_RIGHT))
    {
        const int pages = (tracks[selected].rows + PageSize - 1) / PageSize;
        page = (page + pages + (WAS_PRESSED_RAW(TH_BUTTON_RIGHT) ? 1 : -1)) % pages;
        g_SoundPlayer.PlaySoundByIdx(SOUND_MOVE_MENU, 0);
    }
    if (tapY >= 0)
    {
        HandleTap(tapX, tapY);
        tapY = -1;
    }
}
u32 MusicRoom::OnUpdate(MusicRoom *room)
{
    room->vm[0].UpdatePrev();
    g_AnmManager->ExecuteScript(&room->vm[0]);
    if (room->waitFramesCounter < 8)
    {
        ++room->waitFramesCounter;
        tapY = -1;
        return CHAIN_CALLBACK_RESULT_CONTINUE;
    }
    Ctr::MusicScreen::Update();
    if (WAS_PRESSED_RAW(TH_BUTTON_RETURNMENU))
    {
        g_SoundPlayer.PlaySoundByIdx(SOUND_BACK, 0);
        g_Supervisor.curState = SUPERVISOR_STATE_MAINMENU;
        return CHAIN_CALLBACK_RESULT_CONTINUE_AND_REMOVE_JOB;
    }
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}
u32 MusicRoom::OnDraw(MusicRoom *room)
{
    g_AnmManager->SetTexture(0);
    g_AnmManager->CopySurfaceToBackBuffer(0, 0, 0, 0, 0);
    // Cancel the wide renderer's 80-unit inset while retaining the PC header animation.
    auto &header = room->vm[0];
    const auto position = header.pos;
    header.pos = header.prevPos.Lerp(position, g_RenderAlpha);
    header.pos.x -= 80;
    g_AnmManager->DrawNoRotation(&header);
    header.pos = position;
    return CHAIN_CALLBACK_RESULT_CONTINUE;
}
ZunResult MusicRoom::DeletedCallback(MusicRoom *room)
{
    Ctr::MusicScreen::Release();
    g_AnmManager->ReleaseSurface(0);
    g_AnmManager->ReleaseAnm(ANM_FILE_MUSIC_0);
    g_AnmManager->ReleaseAnm(ANM_FILE_MUSIC_1);
    g_Chain.Cut(room->drawChain);
    room->drawChain = nullptr;
    return ZUN_SUCCESS;
}
