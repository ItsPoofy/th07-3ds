#pragma once
#include "Menu.hpp"

#ifdef TH07_EMBED_ASSETS
#define TH07_ASSET_ROOT "romfs:/"
#else
#define TH07_ASSET_ROOT "sdmc:/3ds/th07/assets/"
#endif

#define TH07_LOCALIZED(name) (Ctr::EffectiveSettings().english ? TH07_ASSET_ROOT "en/" name : TH07_ASSET_ROOT name)
