#include "GameplayHud.hpp"
#include "AssetRoot.hpp"
#include "AnmManager.hpp"
#include "EnemyManager.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "ResultScreen.hpp"
#include "Supervisor.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <vector>

namespace Ctr::Hud
{
namespace
{
// The animation archive occupies slots [0, MAX_ANM_FILES).
constexpr int Atlas = MAX_ANM_FILES;
constexpr float FieldRight = 416.f;
constexpr float BonusLeft = 206.f, BonusRight = 316.f, HistoryLeft = 322.f;

void Glyph(AnmVm &vm, int sx, int sy, int w, int h, float x, float y)
{
    AnmLoadedSprite sprite{};
    sprite.sourceFileIndex = Atlas;
    sprite.textureWidth = 512;
    sprite.textureHeight = 64;
    sprite.uvStart = {sx / 512.f, sy / 64.f};
    sprite.uvEnd = {(sx + w) / 512.f, (sy + h) / 64.f};
    sprite.widthPx = w;
    sprite.heightPx = h;
    vm.sprite = &sprite;
    vm.pos = ZunVec3(x, y, 0);
    vm.scale = vm.prevScale = {1.f, 1.f};
    g_AnmManager->DrawNoRotation(&vm);
    vm.sprite = nullptr;
}

// TH06 BossSpellHud uses the ink bounds of the 12px glyphs and overlaps
// adjacent outlines by one pixel. The slash occupies the last cell.
struct Ink
{
    int left, right;
};
constexpr Ink bounds[] = {{0, 10}, {3, 7}, {0, 10}, {1, 9}, {0, 10}, {1, 9},
                          {1, 10}, {1, 9}, {1, 9}, {1, 10}, {1, 4}, {0, 5}};

void Number(AnmVm &vm, const char *text, float right, float top, u8 outlineAlpha)
{
    const auto face = vm.color;
    for (bool outline : {true, false})
    {
        vm.color.color = outline ? u32(outlineAlpha) << 24 : face.color;
        vm.prevColor = vm.color;
        float x = right - 1;
        for (const char *p = text + std::strlen(text); p != text;)
        {
            const char c = *--p;
            const int index = c == '/' ? 11 : c - '0';
            const auto ink = bounds[index];
            x -= ink.right - ink.left - 1;
            if (outline)
                Glyph(vm, index * 26, 40, 13, 19, x - ink.left - 1, top - 1);
            else
                Glyph(vm, index * 22, 0, 11, 17, x - ink.left, top);
        }
    }
    vm.color = vm.prevColor = face;
}

void DrawInfo(const GuiImpl &gui, float top, float slide)
{
    const auto &indicator = gui.spellcardBonusIndicator;
    const float t = std::clamp((indicator.currentTimeInScript.current - 90) / 30.f, 0.f, 1.f);
    if (!indicator.visible || t <= 0)
        return;
    const float ease = t < .5f ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
    top = std::round(top + 20 * (1 - ease));
    AnmVm vm = gui.captureBonusVm;
    vm.anchor = 3;
    vm.color.bytes.a = u8(indicator.color.bytes.a * t);
    vm.prevColor = vm.color;
    const auto &spell = g_EnemyManager.spellcardInfo;
    const auto &record = g_GameManager.catk[spell.spellcardIdx];
    const int shot = g_GameManager.shotTypeAndCharacter;
    char history[8], score[16];
    std::snprintf(history, sizeof(history), "%02d/%02d", std::min<int>(99, record.numSuccessesPerShot[shot]),
                  std::min<int>(99, record.numAttemptsPerShot[shot]));
    std::snprintf(score, sizeof(score), "%d", int(std::max<i32>(0, spell.captureScore + spell.grazeBonusScore)));
    // TH07 bonuses can have an eighth digit. Leave the history column fixed.
    const float extra = spell.isCapturing ? 9.f * std::max(0, int(std::strlen(score)) - 7) : 0.f;
    Glyph(vm, 0, 24, 48, 16, BonusLeft + slide - extra, top);
    if (spell.isCapturing)
        Number(vm, score, BonusRight + slide, top, indicator.color.bytes.a);
    else
        Glyph(vm, 256, 24, 48, 16, BonusRight + slide - 48, top);
    Glyph(vm, 112, 24, 64, 16, HistoryLeft + slide, top);
    Number(vm, history, FieldRight + slide, top, indicator.color.bytes.a);
}
}

void LoadSpellHud()
{
    if (!settings.modern || g_AnmManager->textures[Atlas])
        return;
    FILE *file = std::fopen(TH07_ASSET_ROOT "spell-hud.bin", "rb");
    if (!file)
        return;
    std::vector<u32> pixels(512 * 64);
    const auto count = std::fread(pixels.data(), sizeof(u32), pixels.size(), file);
    std::fclose(file);
    if (count != pixels.size())
        return;
    auto &device = *g_Supervisor.gfxDevice;
    g_AnmManager->textures[Atlas] = device.CreateTexture();
    device.BindTexture(g_AnmManager->textures[Atlas]);
    device.SetTextureImage(512, 64, PIXEL_RGBA, PIXEL_TILED_RGBA8, pixels.data());
    g_AnmManager->SetTexture(0);
}

void FreeSpellHud()
{
    if (g_AnmManager->textures[Atlas])
        g_AnmManager->ReleaseTexture(Atlas);
}

bool DrawModernSpell(const GuiImpl &gui)
{
    auto title = gui.enemySpellcardName;
    if (!title.sprite || !g_AnmManager->textures[Atlas])
        return false;
    if (gui.finishedStage)
        return true;
    const auto pos = title.prevPos.Lerp(title.pos, g_RenderAlpha);
    const float zoom = title.prevScale.Lerp(title.scale, g_RenderAlpha).y;
    const float base = settings.mode == TopOnly ? 1.15f : 1.f;
    const float height = title.sprite->heightPx * base;
    const float slide = pos.x - 256.f;
    const float right = FieldRight + slide;
    const float center = 344 + (pos.y - 312) * (344 - (16 + height * .5f)) / (312 - 40);
    const float top = center - height * zoom * .5f;
    // TH07 ascii.anm sprite 129 has its underline on rows 25-26.
    // Align its first row to TH06's baseline, one pixel below the title.
    auto band = gui.enemySpellcardNameBg;
    if (band.sprite)
    {
        const float baseline = top + (height + 1) * zoom;
        band.anchor = 3;
        band.pos = ZunVec3(right - band.sprite->widthPx * zoom, baseline - 25 * zoom, pos.z);
        band.scale = band.prevScale = {zoom, zoom};
        band.color = title.color;
        band.prevColor = title.prevColor;
        band.color.color |= 0xffffff;
        band.prevColor.color |= 0xffffff;
        g_AnmManager->DrawNoRotation(&band);
    }

    auto sprite = *title.sprite;
    const float width = std::clamp(g_Gui.spellcardBarLength - 16.f, 1.f, sprite.widthPx);
    sprite.widthPx = width;
    sprite.uvStart.x = sprite.uvEnd.x - width / sprite.textureWidth;
    const float scaleX = std::min(base * zoom, 384.f / width);
    title.sprite = &sprite;
    title.anchor = 3;
    title.pos = ZunVec3(right - width * scaleX, top, pos.z);
    title.scale = title.prevScale = {scaleX, base * zoom};
    g_AnmManager->DrawNoRotation(&title);
    DrawInfo(gui, settings.mode == Original ? 37.f : 16 + height + 3, slide);
    return true;
}
}
