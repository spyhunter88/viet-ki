// Keyboard heat map for the macOS shell: how often each physical key is pressed.
//
// A read-only observer, like typing_stats.h — it never influences composition, and
// EventTap.mm only calls recordKeyPress() after the engine has already decided
// what to do. Off by default, gated by AppConfig::keyHeatmap at the call site.
//
// Deliberately separate from typing_stats.mm, with its own file on disk
// (heatmap.dat, not typing_stats.dat) and its own switch: one counts *words you
// wrote*, the other counts *keys you pressed*. Someone may well want the anonymous
// per-key tally without a list of their own vocabulary sitting in a file, so
// neither feature should drag the other in. No network, no telemetry.
//
// The file format, the logarithmic scale and the colour ramp come from
// core/keycount.h, shared with the Windows heat map. Keys are tallied by macOS
// virtual keycode (kVK_*), which is a different namespace from the Windows
// virtual-key codes, so the file carries a `keymap=` marker and the two can never
// be misread for each other.
#pragma once

#include <string>

#include "vietki/keycount.h"

namespace vietki {
namespace mac {

struct KeyHeatmapSnapshot {
    vietki::KeyCounts counts;
    std::string busiestLabel; // label of the busiest key ("A", "Space", ...)
};

std::string keyHeatmapPath();

// Load persisted counts from heatmap.dat at first use.
void loadKeyHeatmap();
// Persist the counters. Main thread only (Settings, app exit) — never from the
// event tap. A no-op unless something was recorded since the last save.
void saveKeyHeatmap();

// One physical key reached the engine. Modifier-only keys and shortcut chords are
// filtered out by the caller, so this counts keys that actually produced typing.
void recordKeyPress(unsigned keycode);

KeyHeatmapSnapshot keyHeatmapSnapshot();

// Wipe the in-memory counters and delete heatmap.dat.
void clearKeyHeatmap();

// Label for a keycode as drawn on the layout, or an empty string when the key is
// not on it. Used by the Settings view for its summary line.
std::string keyHeatmapLabel(int keycode);

// The drawn layout, exposed so the Settings view can paint it without this file
// having to know about AppKit. `units` is a key's width where a letter key is 1.0,
// the same convention keycap sets use, so the picture reads as a keyboard rather
// than a uniform grid. Modifiers are absent on purpose: the event tap returns
// before recording for a chord and never reports a bare Shift, so they would
// always read zero and look like a bug.
struct HeatKeyCap {
    int keycode;
    const char* label;
    double units;
};
struct HeatKeyRow {
    const HeatKeyCap* keys;
    int count;
    double indent; // leading offset in key units, so the rows stagger
};
// Returns the row array; `rowCount` receives its length and `rowUnits` the width
// of the widest row, for scaling to a view.
const HeatKeyRow* keyHeatmapRows(int& rowCount, double& rowUnits);

} // namespace mac
} // namespace vietki
