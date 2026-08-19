// Keyboard heat map: how often each physical key is pressed.
//
// A read-only observer, like typing_stats.h — it never influences composition,
// and hook.cpp only calls recordKeyPress() after the engine has already decided
// what to do. Off by default, and gated by AppConfig::keyHeatmap at the call
// site.
//
// Deliberately separate from typing_stats.cpp, with its own file on disk
// (heatmap.dat, not typing_stats.dat) and its own on/off switch: one counts
// *words you wrote*, the other counts *keys you pressed*. Someone may well want
// the anonymous per-key tally without a list of their own vocabulary sitting in
// a file, so neither feature should drag the other in. No network, no telemetry.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

#include "vietki/keycount.h"

namespace vietki::win {

struct KeyHeatmapSnapshot {
    // Tally plus the shared format/scale/colour logic, from core. Keyed by
    // virtual-key code, which is a byte — so recording a press is one array
    // increment, no allocation and no lookup.
    vietki::KeyCounts counts;
    std::wstring busiestLabel; // label of the busiest key ("A", "Space", ...)
};

// Load persisted counts from heatmap.dat at first use.
void loadKeyHeatmap();
// Persist the counters. Message thread only (Settings save/close, app exit) —
// never from the low-level keyboard hook.
void saveKeyHeatmap();

// One physical key reached the engine. Modifier-only keys and shortcut chords are
// filtered out by the caller, so this counts keys that actually produced typing.
void recordKeyPress(UINT vk);

KeyHeatmapSnapshot keyHeatmapSnapshot();

// Wipe the in-memory counters and delete heatmap.dat.
void clearKeyHeatmap();

// Draw the keyboard into `rect` of `dc`, shading each key by its share of
// presses. Only the keys VietKi actually observes are drawn: modifiers never
// reach recordKeyPress(), so showing them would mean showing permanent zeros.
void paintKeyHeatmap(HDC dc, const RECT& rect, const KeyHeatmapSnapshot& snap);

// One line for under the keyboard: total presses and the busiest key, or an
// explanation when there is nothing recorded yet.
std::wstring keyHeatmapSummary(const KeyHeatmapSnapshot& snap);

} // namespace vietki::win
