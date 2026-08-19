// Per-key press tallies and their file format, shared by the keyboard heat maps.
//
// The layout drawing and the recording hook are inherently per-platform (Windows
// virtual keys and GDI, macOS keycodes and AppKit), but the file format, the
// scaling and the colour ramp are not — and keeping one copy means the macOS
// shell, which cannot be compiled on a Windows dev machine, still gets its
// arithmetic covered by the unit tests.
//
// Nothing here touches the filesystem or any OS header; callers own the file.
#pragma once

#include <string>

namespace vietki {

// Both platforms key their tally by a code that fits in a byte (Windows
// virtual-key codes, macOS kVK_* keycodes), so a flat array is both the data
// model and a recording path with no allocation and no lookup.
constexpr int kKeyCodeSlots = 256;

struct KeyCounts {
    long long counts[kKeyCodeSlots] = {};

    long long total() const;
    // Presses on the single busiest key; 0 when nothing was recorded.
    long long busiest() const;
    // Code of the busiest key, or -1 when nothing was recorded.
    int busiestCode() const;
};

// Parse a tally file. `keymap` is the caller's namespace name ("win-vk",
// "macos-vk"): the same numbers mean different keys on different platforms, so a
// file carrying a different marker is discarded rather than drawn as a
// plausible-looking but wrong keyboard. A file with no marker at all is accepted,
// so tallies written before the marker existed still load.
KeyCounts parseKeyCountFile(const std::string& text, const std::string& keymap);

// Render a tally back to file bytes. `headerComment` is prepended verbatim and
// must already be ';'-commented, one line per '\n'. Deterministic for the same
// input, so a periodic save does not churn the file.
std::string serializeKeyCountFile(const KeyCounts& c, const std::string& keymap,
                                  const std::string& headerComment);

// Share of the busiest key, on a logarithmic scale, clamped to 0..1.
//
// Key frequency is wildly skewed — in Vietnamese Telex the vowels and the tone
// keys dwarf everything else — so a linear scale would leave most of the keyboard
// indistinguishably pale. Logarithmic keeps the middle of the distribution
// readable.
double keyIntensity(long long count, long long busiest);

// The shared colour ramp: neutral grey for untouched, then pale green up to deep
// green for the busiest, so a heat map reads the same on every platform. Channels
// are 0..255.
struct HeatColor {
    int r = 0;
    int g = 0;
    int b = 0;
    // True when the fill is dark enough that a label on it needs to be white.
    bool dark = false;
};
HeatColor heatColorFor(double intensity);

} // namespace vietki
