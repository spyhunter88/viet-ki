// Keyboard heat map data for the macOS shell (see heatmap.h).
//
// Plain C++ on purpose: no Foundation, no AppKit. The file location comes from
// keyHeatmapPath() in main.mm (which owns supportDir()), and the drawing lives in
// Settings.mm. That leaves this file as just the tally, the layout table, and the
// file I/O — the parts with no platform API in them.
#include "heatmap.h"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace vietki {
namespace mac {

namespace {

// Names the keycode namespace inside the file. The Windows build writes "win-vk"
// for the same shape of data and the numbers mean different keys, so a file from
// the other platform is discarded rather than drawn as a wrong keyboard.
const char* const kKeymap = "macos-vk";

struct State {
    bool loaded = false;
    bool dirty = false;
    vietki::KeyCounts counts;
};

State g_heat;

void ensureLoaded() {
    if (!g_heat.loaded) loadKeyHeatmap();
}

// macOS virtual keycodes (kVK_*, from Carbon's HIToolbox/Events.h). Spelled out
// numerically so this file needs no Carbon include: these values are fixed by the
// platform and identical on every Mac keyboard, being positional rather than
// layout-dependent.
const HeatKeyCap kRow0[] = {
    {50, "`", 1.0},  {18, "1", 1.0},  {19, "2", 1.0},  {20, "3", 1.0},
    {21, "4", 1.0},  {23, "5", 1.0},  {22, "6", 1.0},  {26, "7", 1.0},
    {28, "8", 1.0},  {25, "9", 1.0},  {29, "0", 1.0},  {27, "-", 1.0},
    {24, "=", 1.0},  {51, "Delete", 2.0}, // kVK_Delete is the Backspace key
};
const HeatKeyCap kRow1[] = {
    {48, "Tab", 1.5}, {12, "Q", 1.0}, {13, "W", 1.0}, {14, "E", 1.0},
    {15, "R", 1.0},   {17, "T", 1.0}, {16, "Y", 1.0}, {32, "U", 1.0},
    {34, "I", 1.0},   {31, "O", 1.0}, {35, "P", 1.0}, {33, "[", 1.0},
    {30, "]", 1.0},   {42, "\\", 1.5},
};
const HeatKeyCap kRow2[] = {
    {0, "A", 1.0},  {1, "S", 1.0},  {2, "D", 1.0},  {3, "F", 1.0},
    {5, "G", 1.0},  {4, "H", 1.0},  {38, "J", 1.0}, {40, "K", 1.0},
    {37, "L", 1.0}, {41, ";", 1.0}, {39, "'", 1.0}, {36, "Return", 2.0},
};
const HeatKeyCap kRow3[] = {
    {6, "Z", 1.0},  {7, "X", 1.0},  {8, "C", 1.0},  {9, "V", 1.0},
    {11, "B", 1.0}, {45, "N", 1.0}, {46, "M", 1.0}, {43, ",", 1.0},
    {47, ".", 1.0}, {44, "/", 1.0},
};
const HeatKeyCap kRow4[] = {
    {49, "Space", 8.0},
};

const HeatKeyRow kRows[] = {
    {kRow0, (int)(sizeof(kRow0) / sizeof(kRow0[0])), 0.00},
    {kRow1, (int)(sizeof(kRow1) / sizeof(kRow1[0])), 0.00},
    {kRow2, (int)(sizeof(kRow2) / sizeof(kRow2[0])), 0.40},
    {kRow3, (int)(sizeof(kRow3) / sizeof(kRow3[0])), 0.90},
    {kRow4, (int)(sizeof(kRow4) / sizeof(kRow4[0])), 3.50},
};

constexpr int kRowCount = (int)(sizeof(kRows) / sizeof(kRows[0]));
constexpr double kRowUnits = 15.0; // widest row (row 0)

} // namespace

const HeatKeyRow* keyHeatmapRows(int& rowCount, double& rowUnits) {
    rowCount = kRowCount;
    rowUnits = kRowUnits;
    return kRows;
}

std::string keyHeatmapLabel(int keycode) {
    if (keycode < 0) return {};
    for (int r = 0; r < kRowCount; ++r)
        for (int i = 0; i < kRows[r].count; ++i)
            if (kRows[r].keys[i].keycode == keycode) return kRows[r].keys[i].label;
    return {};
}

void loadKeyHeatmap() {
    g_heat = State{};
    g_heat.loaded = true;
    std::ifstream in(keyHeatmapPath(), std::ios::binary);
    if (!in) return;
    std::ostringstream buf;
    buf << in.rdbuf();
    g_heat.counts = vietki::parseKeyCountFile(buf.str(), kKeymap);
}

void saveKeyHeatmap() {
    // Never recorded anything since the last save: don't touch disk at all, so a
    // user who leaves the option off never gets a file.
    if (!g_heat.loaded || !g_heat.dirty) return;

    const std::string header =
        "; VietKi keyboard heat map -- local only, never sent anywhere.\n"
        "; One line per key: <macOS virtual keycode>=<presses>.\n"
        "; Separate from typing_stats.dat on purpose; deleting either one\n"
        "; leaves the other untouched.\n";

    // Write a temporary file and rename it over the target, so a crash mid-write
    // cannot leave a truncated tally behind.
    const std::string target = keyHeatmapPath();
    const std::string tmp = target + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << vietki::serializeKeyCountFile(g_heat.counts, kKeymap, header);
        f.flush();
        if (!f) {
            f.close();
            std::remove(tmp.c_str());
            return;
        }
    }
    if (std::rename(tmp.c_str(), target.c_str()) != 0) {
        std::remove(tmp.c_str());
        return;
    }
    g_heat.dirty = false;
}

void recordKeyPress(unsigned keycode) {
    if (keycode >= (unsigned)vietki::kKeyCodeSlots) return;
    ensureLoaded();
    ++g_heat.counts.counts[keycode];
    g_heat.dirty = true;
}

KeyHeatmapSnapshot keyHeatmapSnapshot() {
    ensureLoaded();
    KeyHeatmapSnapshot snap;
    snap.counts = g_heat.counts;
    const int busiest = snap.counts.busiestCode();
    if (busiest >= 0) {
        snap.busiestLabel = keyHeatmapLabel(busiest);
        if (snap.busiestLabel.empty()) snap.busiestLabel = "?";
    }
    return snap;
}

void clearKeyHeatmap() {
    g_heat = State{};
    g_heat.loaded = true; // dirty stays false: nothing to write until new activity
    std::remove(keyHeatmapPath().c_str());
}

} // namespace mac
} // namespace vietki
