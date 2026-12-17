#pragma once
#include <touhou_ctr/Log.hpp>
#include <touhou_ctr/Profiler.hpp>

namespace Ctr::Diagnostics
{
// CPU sections in performance.log. Keep SectionNames in Diagnostics.cpp in this order.
enum class Section : unsigned
{
    ComposeTop,
    ComposeTopHud,
    ComposeBottom,
    ComposeFlush,
    ItemsUpdate,
    BulletsUpdate,
    LasersUpdate,
    LasersDraw,
    ItemsDraw,
    BulletsDraw,
    EnemyTimeline,
    EnemyMove,
    EnemyScripts,
    EnemyAnimation,
    SfxMix,
    Count
};
// Prepares debug.log and the profiler. The game folder must exist.
void Initialize();
// Applies the Diagnostics options. "perf" in logging.cfg also starts the profiler.
void Apply(bool performanceLog, u32 logCategories);
void Shutdown();
} // namespace Ctr::Diagnostics
