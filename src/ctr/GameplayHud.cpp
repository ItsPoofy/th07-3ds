#include "GameplayHud.hpp"
#include "Training.hpp"
#include "AnmIdx.hpp"
#include "EnemyManager.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "Menu.hpp"
#include "PortraitBlend.hpp"
#include "Renderer.hpp"
#include <touhou_ctr/TiledTexture.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>

extern char g_FpsCounterBuffer[256];

namespace Ctr::Hud
{
namespace
{
constexpr const char *players[] = {"hud:博麗霊夢", "hud:霧雨魔理沙", "hud:十六夜咲夜"};
constexpr const char *playerTitles[] = {"hud:楽園の素敵な巫女", "hud:普通の黒魔術師", "hud:紅魔館のメイド"};
constexpr const char *difficulties[] = {"hud:Easy", "hud:Normal", "hud:Hard", "hud:Lunatic",
                                        "hud:Extra", "hud:Phantasm"};
constexpr const char *stages[] = {"hud:Stage 1", "hud:Stage 2", "hud:Stage 3", "hud:Stage 4",
                                  "hud:Stage 5", "hud:Stage 6", "hud:Extra Stage", "hud:Phantasm Stage"};
struct Encounter
{
    const char *name;
    const char *title;
    int portrait;
    int cards;
};
// Pairs follow Gui::CopyEnemyNameTexture. Stage 4's three alternative second cards
// occupy one phase. Cirno and Alice only use their midboss card on Hard/Lunatic.
// Both Frost Columns scripts select stage 1 face 3. Letty uses faces 0 through 2.
constexpr Encounter encounters[] = {
    {"hud:チルノ", "hud:氷の妖精", 3, 1}, {"hud:レティ", "hud:冬の忘れ物", 0, 2},
    {"hud:橙", "hud:凶兆の黒猫", 0, 1}, {"hud:橙", "hud:凶兆の黒猫", 0, 3},
    {"hud:アリス", "hud:七色の人形使い", 0, 1}, {"hud:アリス", "hud:七色の人形使い", 0, 4},
    {"hud:リリーホワイト", "hud:春の忘れ物", -1, 0}, {"hud:プリズムリバー", "hud:騒霊三姉妹", 0, 4},
    {"hud:魂魄妖夢", "hud:半分幻の庭師", 0, 1}, {"hud:魂魄妖夢", "hud:半分幻の庭師", 0, 4},
    {"hud:魂魄妖夢", "hud:半分幻の庭師", 0, 1}, {"hud:西行寺幽々子", "hud:幽冥楼閣の亡霊少女", 2, 6},
    {"hud:橙", "hud:凶兆の黒猫", 0, 2}, {"hud:八雲藍", "hud:すきま妖怪の式の式", 4, 10},
    {"hud:八雲藍", "hud:すきま妖怪の式の式", 0, 2}, {"hud:八雲紫", "hud:神隠しの主犯", 2, 11}
};
int enemyIndex = 0;
int restingFace[2]{};
int dialogueOpacity[2] = {255, 255};
float dialoguePanel = 0;
bool mainBossSeen = false;
int cards = 0;
int fade = 0;
int lives = 0;
constexpr int battleOpacity = 144;
constexpr int hidden = 13;
constexpr int faceBase[] = {ANM_SPRITE_FACE_PORTRAIT_ARRAY, ANM_OFFSET_FACE_STAGE};
CtrPortraitBlend<hidden + 1> expressions[2];
int portraitAlpha[2] = {battleOpacity, battleOpacity};


void Image(C2D_Image image, float x, float y, float sx = 1, float sy = 1, int alpha = 255)
{
    if (!image.subtex || !alpha)
    {
        return;
    }
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, alpha), 1);
    C2D_DrawImageAt(image, x, y, 0, &tint, sx, sy);
}

void Crop(C2D_Image image, int u, int v, int w, int h, float x, float y,
          float sx = 1, float sy = 1, int alpha = 255)
{
    if (!image.subtex)
    {
        return;
    }
    auto region = *image.subtex;
    region.width = w;
    region.height = h;
    region.left += float(u) / image.tex->width;
    region.top -= float(v) / image.tex->height;
    region.right = region.left + float(w) / image.tex->width;
    region.bottom = region.top - float(h) / image.tex->height;
    Image({image.tex, &region}, x, y, sx, sy, alpha);
}

void Center(const char *key, int x, int y, int alpha = 255)
{
    const auto image = HudImage(key);
    if (image.subtex)
    {
        Image(image, x - image.subtex->width / 2, y, 1, 1, alpha);
    }
}

void Figures(const char *text, float x, float y, float scale = 1, int alpha = 255)
{
    const auto digits = HudImage("figures");
    for (; *text; ++text, x += scale * 14)
    {
        if (*text >= '0' && *text <= '9')
        {
            Crop(digits, (*text - '0') * 16, 0, 16, 16, x, y, scale, scale, alpha);
        }
        else if (*text == '/' || *text == '.')
        {
            Image(HudImage(*text == '/' ? "slash" : "decimal"), x, y, scale, scale, alpha);
        }
    }
}

void Counters(int center, int first, int second, int alpha)
{
    if (!settings.quick)
    {
        return;
    }
    char values[2][12];
    snprintf(values[0], sizeof(values[0]), "%d", std::clamp(first, 0, 99));
    snprintf(values[1], sizeof(values[1]), "%d", std::clamp(second, 0, 99));
    const int width = 44 + 14 * int(strlen(values[0]) + strlen(values[1]));
    int x = center - width / 2;
    for (int i = 0; i < 2; ++i)
    {
        Crop(HudImage("panel"), 64 + 16 * i, 80, 16, 16, x, 156, 1, 1, alpha);
        Figures(values[i], x + 18, 156, 1, alpha);
        x += 22 + 14 * strlen(values[i]);
    }
}

void UpdatePortrait(int side)
{
    const auto &msg = g_Gui.impl->msg;
    const auto &face = msg.portraits[side];
    const auto &spell = side ? g_Gui.impl->enemySpellcardPortrait : g_Gui.impl->bombSpellcardPortrait;
    int targetAlpha = settings.mode == TopOnly ? 199 : battleOpacity;
    int expression = restingFace[side];
    const AnmLoadedSprite *sprite = nullptr;
    if (msg.currentMsgIdx >= 0 && face.visible && face.sprite)
    {
        sprite = face.sprite;
        targetAlpha = dialogueOpacity[side];
    }
    else if (spell.visible && spell.sprite)
    {
        sprite = spell.sprite;
        targetAlpha = 255;
    }
    if (sprite)
    {
        for (int i = 0; i < hidden; ++i)
        {
            if (sprite == g_AnmManager->GetSprite(faceBase[side] + i))
            {
                expression = i;
                if (sprite == face.sprite && msg.currentMsgIdx >= 0 && face.visible)
                    restingFace[side] = i;
                break;
            }
        }
    }
    portraitAlpha[side] = std::clamp(targetAlpha, portraitAlpha[side] - 16, portraitAlpha[side] + 16);
    expressions[side].Select(expression < 0 ? hidden : expression);
    expressions[side].Tick();
}

// Ignore translucent effects such as Youmu's phantom and isolated edge pixels.
int PortraitInset(const C3D_Tex &texture, const AnmLoadedSprite &sprite, int left, int width)
{
    if (texture.fmt != GPU_RGBA8 && texture.fmt != GPU_RGBA4)
        return 0;
    const int x = int(sprite.startPixelInclusive.x) + left;
    const int y = int(sprite.startPixelInclusive.y);
    if (x < 0 || y < 0 || x + width > texture.width)
        return 0;

    const int rows = std::min(int(sprite.heightPx), texture.height - y);
    for (int row = 0; row < rows; ++row)
    {
        int opaque = 0;
        for (int column = 0; column < width; ++column)
        {
            const auto offset = TouhouCtr::TexelOffset(x + column, y + row, texture.width);
            const bool solid = texture.fmt == GPU_RGBA8 ?
                (static_cast<const u32 *>(texture.data)[offset] & 255) >= 224 :
                (static_cast<const u16 *>(texture.data)[offset] & 15) >= 14;
            if (solid && ++opaque == 8)
                return std::max(0, row - 12);
        }
    }
    return 0;
}

// Compress the height differences to keep faces clear of the fixed nameplates.
// Use the expression's owner so a midboss and boss can crossfade independently.
int PortraitOffset(int side, int index)
{
    constexpr int tall = -4, average = 0, shorter = 10, shortest = 13;
    if (side == 0)
    {
        if (g_GameManager.character == CHAR_SAKUYA)
            return tall;
        return g_GameManager.character == CHAR_MARISA ? shorter : average;
    }

    switch (enemyIndex)
    {
    case 0:  // Cirno
    case 2:  // Chen midboss
    case 3:  // Chen boss
    case 12: // Chen Extra
        return shortest;
    case 7:  // Prismriver sisters
        return shorter;
    case 8:  // Youmu midboss
    case 9:  // Youmu boss
    case 10: // Youmu stage 6
        return shorter;
    case 11: // Yuyuko
        return average;
    case 13: // Ran
    case 14:
        return average;
    case 15: // Yukari
        return tall;
    default:
        return average;
    }
}

void DrawExpression(Renderer &renderer, int side, int index, int alpha)
{
    const auto *sprite = g_AnmManager->GetSprite(faceBase[side] + index);
    if (!sprite || unsigned(sprite->sourceFileIndex) >= MAX_TEXTURES || sprite->heightPx <= 0 ||
        sprite->widthPx <= 0)
    {
        return;
    }
    auto *gpu = renderer.PortraitTexture(g_AnmManager->textures[sprite->sourceFileIndex]);
    if (!gpu)
    {
        return;
    }
    Tex3DS_SubTexture sub{u16(sprite->widthPx), u16(sprite->heightPx), sprite->uvStart.x,
                          1 - sprite->uvStart.y, sprite->uvEnd.x, 1 - sprite->uvEnd.y};
    constexpr float scale = 97.f / 126;
    const int width = std::min<int>(126, sub.width);
    const int left = (sub.width - width) / 2;
    struct Inset
    {
        int spriteId = -1;
        int rows = 0;
    };
    static Inset cache[2][hidden];
    auto &inset = cache[side][index];
    if (inset.spriteId != sprite->spriteId)
        inset = {sprite->spriteId, PortraitInset(*gpu, *sprite, left, width)};

    const int top = (settings.mode == TopOnly ? 26 : 50) + PortraitOffset(side, index);
    const int height = std::min(sub.height - inset.rows, int((240 - top) / scale + .5f));
    Crop({gpu, &sub}, left, inset.rows, width, height,
         (side ? 303 : 0) + (97 - width * scale) / 2, top, scale, scale, alpha);
}

void Portrait(Renderer &renderer, int side, int alpha)
{
    for (int i = 0; i < hidden; ++i)
    {
        const int weight = int(expressions[side].weights[i] * portraitAlpha[side] * alpha / 255);
        if (weight > 0)
        {
            DrawExpression(renderer, side, i, weight);
        }
    }
}

void CardLine(const char *key, float centerX, float centerY, int alpha)
{
    const auto image = HudImage(key);
    if (!image.subtex)
    {
        return;
    }
    const float width = std::min(97.f, float(image.subtex->width));
    Image(image, centerX - width / 2, centerY - image.subtex->height / 2.f,
          width / image.subtex->width, 1, alpha);
}

void Name(const char *name, const char *title, bool boss, int alpha)
{
    const float left = boss ? 303.f : 0.f;
    const float center = left + 48.5f;
    // Match the two vertical gradients from TH06's front.anm.
    const u32 top = boss ? C2D_Color32(0, 48, 184, alpha * 189 / 255)
                         : C2D_Color32(187, 0, 0, alpha * 189 / 255);
    const u32 middle = boss ? C2D_Color32(0, 24, 94, alpha * 109 / 255)
                            : C2D_Color32(106, 0, 0, alpha * 109 / 255);
    const u32 bottom = boss ? C2D_Color32(0, 18, 70, alpha * 70 / 255)
                            : C2D_Color32(70, 0, 0, alpha * 70 / 255);
    C2D_DrawRectangle(left, 176, 0, 97, 30, top, top, middle, middle);
    C2D_DrawRectangle(left, 206, 0, 97, 34, middle, middle, bottom, bottom);
    CardLine(title, center, 195, alpha);
    CardLine(name, center, 219, alpha);
}
}

void PortraitInterrupt(int side, int interrupt)
{
    if (unsigned(side) < 2)
        dialogueOpacity[side] = interrupt == 4 ? 128 : 255;
}

float DialogueOpacity()
{
    return dialoguePanel * dialoguePanel * (3 - 2 * dialoguePanel);
}

void SetEnemy(int sprite)
{
    const int index = sprite - ENEMY_NAME_CIRNO_MBOSS_ST1;
    if (unsigned(index) >= std::size(encounters))
    {
        return;
    }
    enemyIndex = index;
    mainBossSeen = false;
    if (index % 2 == 0)
    {
        restingFace[0] = 0;
        expressions[0].Reset();
        portraitAlpha[0] = battleOpacity;
        dialoguePanel = 0;
    }
    restingFace[1] = encounters[index].portrait;
    const int portrait = encounters[index].portrait;
    expressions[1].Reset(portrait < 0 ? hidden : portrait);
    portraitAlpha[1] = battleOpacity;
    cards = encounters[index].cards;
    if ((index == 0 || index == 4) && g_GameManager.difficulty < DIFF_HARD)
    {
        cards = 0;
    }
    lives = 0;
    fade = 0;
    ResetBar();
}

namespace
{
float timerY = 24, timerFrom = 24, timerTarget = 24;
float timerFrame = 60;

void UpdateTimer()
{
    const float home = settings.mode == Original ? 39.f : 24.f;
    const float target = g_EnemyManager.spellcardInfo.isActive ? 67.f : home;
    if (!g_Gui.bossPresent)
    {
        timerTarget = timerY = home;
        timerFrame = 60;
        return;
    }
    if (target != timerTarget)
    {
        timerFrom = timerY;
        timerTarget = target;
        timerFrame = 0;
    }
    if (timerFrame < 60)
    {
        timerFrame = std::min(60.f, timerFrame + g_Supervisor.effectiveFramerateMultiplier);
        const float t = timerFrame / 60.f;
        const float weight = t < .5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
        timerY = timerFrom + (target - timerFrom) * weight;
    }
}
}

float TimerCenterY()
{
    return timerY;
}

void Update()
{
    if (g_GameManager.isInPauseMenu || g_GameManager.isInRetryMenu)
        return;
    UpdateTimer();
    UpdateBar();
    UpdatePortrait(0);
    UpdatePortrait(1);
    const bool speaking = g_Gui.impl->msg.currentMsgIdx >= 0 && g_Gui.impl->msg.portraits[1].visible;
    const bool dialogue = g_Gui.impl->msg.currentMsgIdx >= 0 && !g_Gui.impl->finishedStage;
    dialoguePanel = std::clamp(dialoguePanel + (dialogue ? 1.f / 12 : -1.f / 18), 0.f, 1.f);
    if (!dialogue)
        dialogueOpacity[0] = dialogueOpacity[1] = 255;
    // Main bosses stay on the card across the defeat-to-dialogue gap.
    // Midbosses must leave when their encounter ends.
    if ((enemyIndex % 2) && (g_Gui.bossPresent || speaking))
        mainBossSeen = true;
    const bool present = (g_Gui.bossPresent || speaking || mainBossSeen) && !g_Gui.impl->finishedStage;
    fade = std::clamp(fade + (present ? 1 : -1), 0, 60);
    if (g_Gui.bossPresent)
    {
        lives = std::max(0, int(g_Gui.bossLifeMarkers)) + 1;
    }
}

void DrawReturn(bool top, float left, float width)
{
    if (!Training::remaining) return;
    const int alpha = std::min(255, (601 - Training::remaining) * 15);
    auto caption = [&](const char *text, float x, float y, float advance, bool active) {
        // The completion atlas contains only three-byte Japanese glyphs.
        x -= strlen(text) / 3 * advance * .5f;
        for (; *text; text += 3, x += advance)
        {
            char key[] = "practice:   ";
            memcpy(key + 9, text, 3);
            auto image = HudImage(key);
            if (!image.subtex) continue;
            C2D_ImageTint tint;
            C2D_PlainImageTint(&tint, active ? C2D_Color32(255,255,128,alpha)
                                              : C2D_Color32(255,255,255,alpha), .5f);
            const float scale = advance / 14;
            const float w = image.subtex->width * scale, h = image.subtex->height * scale;
            C2D_DrawImageAt(image, x + (advance - w) * .5f, y - h * .5f, 0, &tint, scale, scale);
        }
    };
    if (top)
    {
        C2D_DrawRectSolid(left,96,0,width,48,C2D_Color32(0,0,0,150*alpha/255));
        const int seconds = (Training::remaining + 59) / 60;
        char number[4];
        snprintf(number,sizeof(number),"%d",seconds);
        const float advance = std::min(13.f,(width-16)/13);
        const float center = left + width*.5f;
        if (EffectiveSettings().english)
        {
            Label("Back in", center - 12, 109, false, false, 1, alpha);
            Figures(number, center + 24, 113, 1, alpha);
            return;
        }
        Figures(number,center - (11 + strlen(number))*advance*.5f,120-advance*.57f,advance/14,alpha);
        caption("秒後に設定画面へ戻ります", center + strlen(number)*advance*.5f, 120, advance, false);
        return;
    }
    C2D_DrawRectSolid(0,0,0,320,240,C2D_Color32(0,0,0,217*alpha/255));
    if (EffectiveSettings().english)
    {
        const char *choices[] = {"Retry Spell Card", "Practice Settings", "Return to Title"};
        for (int i = 0; i < 3; ++i)
            Label(choices[i], 160, 73 + i * 40, Training::returnChoice == i, false, 1, alpha);
        return;
    }
    const char *labels[] = {"スペルカード再挑戦","練習設定へ戻る","タイトルへ戻る"};
    for (int i=0;i<3;++i)
        caption(labels[i],160,84+i*40,18,Training::returnChoice==i);
}

void EndSpell()
{
    if (cards > 0)
    {
        --cards;
    }
}

static void Divider(int x, int y, int alpha, int width = 97)
{
    const auto clear = C2D_Color32(236, 173, 204, 0);
    const auto center = C2D_Color32(245, 206, 216, alpha * 3 / 5);
    const int half = width / 2;
    C2D_DrawRectangle(x, y, 0, half, 1, clear, center, clear, center);
    C2D_DrawRectangle(x + half, y, 0, width - half, 1, center, clear, center, clear);
}

static void TopColumn(Renderer &renderer, int side, const char *title, const char *name,
                      int first, int second, int alpha)
{
    const int x = side ? 303 : 0;
    Portrait(renderer, side, alpha);
    const auto shade = C2D_Color32(21, 12, 32, alpha * 2 / 3);
    const auto base = C2D_Color32(16, 9, 27, alpha * 4 / 5);
    C2D_DrawRectangle(x, 136, 0, 97, 104, shade, shade, base, base);
    Divider(x, 136, alpha);
    CardLine(title, x + 48.5f, 147.5f, alpha);
    const auto label = HudImage(name);
    if (label.subtex)
    {
        Image(label, x + (97 - label.subtex->width * .9f) / 2, 156, .9f, .9f, alpha);
    }
    if (!settings.quick)
    {
        return;
    }
    Divider(x, 186, alpha);
    for (int i = 0; i < 2; ++i)
    {
        const int left = x + 10 + 43 * i;
        const int count = std::clamp(i ? second : first, 0, 99);
        char value[4];
        snprintf(value, sizeof(value), "%d", count);
        Crop(HudImage("panel"), 64 + i * 16, 80, 16, 16, left, 191, 1, 1, alpha);
        const float scale = count > 9 ? .84f : 1.f;
        Figures(value, left + 17, count > 9 ? 192 : 191, scale, alpha);
    }
}

static void SideValue(int value, int right, int centerY, int width, float scale)
{
    char text[16];
    snprintf(text, sizeof(text), "%d", value);
    const int count = int(strlen(text));
    const float step = std::min(14 * scale, float(width) / count);
    const auto digits = HudImage("figures");
    for (int i = 0; i < count; ++i)
    {
        Crop(digits, (text[i] - '0') * 16, 0, 16, 16, right - step * (count - i),
             centerY - 8 * scale, step / 14, scale);
    }
}

static void DrawCherryBar(float x, float y, float width, float height, int value)
{
    C2D_DrawRectSolid(x, y, 0, width, height, C2D_Color32(57, 31, 56, 255));
    if (value > 0)
    {
        const auto left = C2D_Color32(226, 98, 167, 255);
        const auto right = C2D_Color32(255, 219, 239, 255);
        const float filled = std::max(1.f, width * value / 50000);
        C2D_DrawRectangle(x, y, 0, filled, height, left, right, left, right);
    }
}

static void DrawTopStats()
{
    const auto &game = g_GameManager;
    const auto &stats = *game.globals;
    const int cherry = std::clamp(int(game.cherryPlus - stats.cherryStart), 0, 50000);
    Divider(0, 212, 255);
    Image(HudImage("hud:Cherry"), 7, 214, .71f, .75f);
    const auto pink = C2D_Color32(255, 202, 235, 255);
    C2D_DrawRectSolid(49, 220, 0, 5, 1, pink);
    C2D_DrawRectSolid(51, 218, 0, 1, 5, pink);
    SideValue(cherry, 89, 221, 34, .75f);
    DrawCherryBar(8, 231, 81, 4, cherry);

    Divider(303, 212, 255);
    const int points = std::max(0, int(stats.pointItemsCollectedForExtend));
    const int target = int(stats.nextNeededPointItemsForExtend);
    Crop(HudImage("panel"), 0, 176, 64, 16, 310, 215, .75f, .75f);
    SideValue(points, 392, 221, 34, .75f);
    C2D_DrawRectSolid(311, 231, 0, 81, 4, C2D_Color32(37, 35, 70, 255));
    if (target > 0 && points > 0 && stats.extendsFromPointItems >= 0)
    {
        const float filled = std::clamp(81.f * points / target, 1.f, 81.f);
        const auto left = C2D_Color32(106, 145, 238, 255);
        const auto right = C2D_Color32(216, 233, 255, 255);
        C2D_DrawRectangle(311, 231, 0, filled, 4, left, right, left, right);
    }
}

void DrawSides(Renderer &renderer)
{
    const auto &game = g_GameManager;
    const int player = std::min<int>(game.character, 2);
    if (settings.mode == TopOnly)
    {
        for (int x : {0, 303})
        {
            for (int y = 0; y < 240; y += 32)
            {
                for (int tile = 0; tile < 3; ++tile)
                {
                    Crop(HudImage("panel"), 0, 224, 32, 32, x + tile * 32, y,
                         tile == 2 ? 33.f / 32 : 1.f, 1);
                }
            }
            C2D_DrawRectSolid(x, 0, 0, 97, 240, C2D_Color32(17, 9, 27, 173));
            Divider(x, 25, 255);
        }
        if (!game.globals || !g_Gui.impl || !g_AnmManager)
        {
            return;
        }
        Center(difficulties[std::clamp(int(game.difficulty), 0, 5)], 49, 1);
        Center(stages[std::clamp(int(game.currentStage) - 1, 0, 7)], 352, 1);
        TopColumn(renderer, 0, playerTitles[player], players[player], int(game.globals->livesRemaining) + 1,
                  int(game.globals->bombsRemaining), 255);
        if (fade)
        {
            const auto &boss = encounters[enemyIndex];
            TopColumn(renderer, 1, boss.title, boss.name, lives, cards, fade * 255 / 60);
        }
        if (settings.quick)
        {
            DrawTopStats();
        }
        return;
    }
    const auto panel = HudImage("panel");
    for (int x : {0, 303})
    {
        for (int y = 0; y < 240; y += 32)
        {
            for (int tile = 0; tile < 3; ++tile)
            {
                Crop(panel, 0, 224, 32, 32, x + tile * 32, y, tile == 2 ? 33.f / 32 : 1.f, 1);
            }
        }
    }
    if (!game.globals || !g_Gui.impl || !g_AnmManager)
    {
        return;
    }
    Portrait(renderer, 0, 255);
    Name(players[player], playerTitles[player], false, 255);
    Counters(49, int(game.globals->livesRemaining) + 1, int(game.globals->bombsRemaining), 255);
    Center(difficulties[std::clamp(int(game.difficulty), 0, 5)], 49, 0);
    Center(stages[std::clamp(int(game.currentStage) - 1, 0, 7)], 351, 0);
    if (fade)
    {
        const auto &boss = encounters[enemyIndex];
        const int alpha = fade * 255 / 60;
        Portrait(renderer, 1, alpha);
        Name(boss.name, boss.title, true, alpha);
        Counters(351, lives, cards, alpha);
    }
}

static void RightFigures(const char *text, int y, float scale)
{
    const float width = 14.f * strlen(text);
    scale = std::min(scale, 138.f / width);
    Figures(text, 210 - width * scale, y, scale);
}

static void DrawTopModeBottom(C2D_Image panel)
{
    C2D_DrawRectSolid(0, 0, 0, 320, 240, C2D_Color32(17, 9, 27, 173));
    Crop(panel, 128, 0, 128, 256, 211, 7, .8f, .8f, 140);
    const auto *stats = g_GameManager.globals;
    if (!stats)
    {
        return;
    }

    char score[2][32];
    snprintf(score[0], sizeof(score[0]), "%08u%u", unsigned(stats->guiScore), unsigned(stats->numRetries));
    snprintf(score[1], sizeof(score[1]), "%08u%u", unsigned(stats->highScore), unsigned(stats->highScoreNumContinues));
    const float scoreScale = std::min(.95f, 129.f / (14 * std::max(strlen(score[0]), strlen(score[1]))));
    for (int row = 0; row < 2; ++row)
    {
        const int y = 18 + row * 27;
        Crop(panel, 0, row ? 80 : 96, 64, 16, 13, y);
        RightFigures(score[row], y, scoreScale);
    }
    Divider(4, 71, 255, 219);
    for (int row = 0; row < 2; ++row)
    {
        const int y = 80 + row * 22;
        Crop(panel, 0, 112 + row * 16, 64, 16, 13, y);
        const int count = std::clamp(int(row ? stats->bombsRemaining : stats->livesRemaining), 0, 9);
        for (int i = 0; i < count; ++i)
        {
            Crop(panel, 64 + row * 16, 80, 16, 16, 81 + i * (count == 9 ? 14 : 16), y);
        }
    }
    Crop(panel, 0, 144, 64, 16, 13, 125);
    const int power = std::clamp(int(stats->currentPower), 0, 128);
    if (power)
    {
        const auto left = C2D_Color32(255, 163, 206, 153);
        const auto right = C2D_Color32(225, 212, 255, 136);
        C2D_DrawRectangle(81, 127, 0, power, 13, left, right, left, right);
    }
    char text[48];
    if (power == 128)
    {
        Image(HudImage("hud:MAX"), 77, 122, .94f, .94f);
    }
    else
    {
        snprintf(text, sizeof(text), "%d", power);
        Figures(text, 81, 125);
    }
    Divider(4, 148, 255, 219);
    Crop(panel, 0, 160, 64, 16, 13, 155);
    snprintf(text, sizeof(text), "%d", int(stats->grazeInTotal));
    RightFigures(text, 155, 1);
    Crop(panel, 0, 176, 64, 16, 13, 175);
    snprintf(text, sizeof(text), "%d/%d", int(stats->pointItemsCollectedForExtend),
             int(stats->nextNeededPointItemsForExtend));
    RightFigures(text, 175, 1);
    Image(HudImage("hud:Cherry"), 13, 197);
    snprintf(text, sizeof(text), "%d/%d", int(g_GameManager.cherry - stats->cherryStart),
             int(g_GameManager.cherryMax - stats->cherryStart));
    RightFigures(text, 198, .75f);
    const int cherryPlus = std::clamp(int(g_GameManager.cherryPlus - stats->cherryStart), 0, 50000);
    DrawCherryBar(15, 221, 196, 4, cherryPlus);
    if (settings.rank)
    {
        Image(HudImage("hud:Rank"), 11, 225, .75f, .75f);
        snprintf(text, sizeof(text), "%d", int(g_GameManager.rank.rank));
        Figures(text, 57, 227, .75f);
    }
    if (settings.fps)
    {
        const int length = int(strspn(g_FpsCounterBuffer, "0123456789."));
        Figures(g_FpsCounterBuffer, 288 - length * 10.f, 219, .72f);
        Image(HudImage("hud:fps"), 288, 214, .79f, .79f);
    }
}

void DrawBottom()
{
    const auto panel = HudImage("panel");
    for (int y = 0; y < 240; y += 32)
    {
        for (int x = 0; x < 320; x += 32)
        {
            Crop(panel, 0, 224, 32, 32, x, y);
        }
    }
    if (settings.mode == Original)
        return;
    if (settings.mode == TopOnly)
    {
        DrawTopModeBottom(panel);
        return;
    }
    Crop(panel, 128, 0, 128, 256, 100, 0, .9375f, .9375f, 95);
    Crop(panel, 0, 0, 128, 80, 96, 82, 1, 1, 75);
    const auto *stats = g_GameManager.globals;
    if (!stats)
    {
        return;
    }
    char text[48];
    for (int col = 0; col < 2; ++col)
    {
        const int x = col ? 174 : 8;
        Crop(panel, 0, col ? 80 : 96, 64, 16, x, 8);
        snprintf(text, sizeof(text), "%08u%u", unsigned(col ? stats->highScore : stats->guiScore),
                 unsigned(col ? stats->highScoreNumContinues : stats->numRetries));
        Figures(text, x, 28, std::min(1.f, 10.f / strlen(text)));
        Crop(panel, 0, 112 + 16 * col, 64, 16, x, 64);
        const int count = int(col ? stats->bombsRemaining : stats->livesRemaining);
        for (int i = 0; i < std::clamp(count, 0, 9); ++i)
        {
            Crop(panel, 64 + 16 * col, 80, 16, 16, x + 16 * i, 84);
        }
        Crop(panel, 0, 144 + 16 * col, 64, 16, x, 120);
    }
    const int power = std::clamp(int(stats->currentPower), 0, 128);
    if (power)
    {
        C2D_DrawRectSolid(8, 140, 0, power, 16, C2D_Color32(210, 210, 235, 180));
    }
    if (power == 128)
    {
        Image(HudImage("hud:MAX"), 3, 135);
    }
    else
    {
        snprintf(text, sizeof(text), "%d", power);
        Figures(text, 8, 140);
    }
    snprintf(text, sizeof(text), "%d", int(stats->grazeInTotal));
    Figures(text, 174, 140);
    Crop(panel, 0, 176, 64, 16, 8, 176);
    snprintf(text, sizeof(text), "%d/%d", int(stats->pointItemsCollectedForExtend),
             int(stats->nextNeededPointItemsForExtend));
    Figures(text, 8, 196, std::min(1.f, 10.f / strlen(text)));
    Image(HudImage("hud:Cherry"), 174, 176);
    snprintf(text, sizeof(text), "%d/%d", int(g_GameManager.cherry - stats->cherryStart),
             int(g_GameManager.cherryMax - stats->cherryStart));
    Figures(text, 174, 196, std::min(.8f, 10.f / strlen(text)));
    const int cherryPlus = std::clamp(int(g_GameManager.cherryPlus - stats->cherryStart), 0, 50000);
    DrawCherryBar(174, 212, 140, 3, cherryPlus);
    if (settings.rank)
    {
        Image(HudImage("hud:Rank"), 3, 215);
        snprintf(text, sizeof(text), "%d", int(g_GameManager.rank.rank));
        Figures(text, 57, 222, .75f);
    }
    if (settings.fps)
    {
        const int length = int(strspn(g_FpsCounterBuffer, "0123456789."));
        Figures(g_FpsCounterBuffer, 285 - length * 9, 225, 9.f / 14);
        Image(HudImage("hud:fps"), 280, 217);
    }
}
}
