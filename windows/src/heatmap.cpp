// Keyboard heat map (see heatmap.h). Recording is a single array increment on
// the hook thread; everything else runs on the message thread.
//
// The file format, the logarithmic scale and the colour ramp live in
// core/src/keycount.cpp, shared with the macOS heat map. What stays here is the
// part that genuinely is Windows: the virtual-key layout table, GDI painting, and
// the file location.
#include "heatmap.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vietki::win {

namespace {

// Names the keycode namespace inside the file. macOS writes "macos-vk" for the
// same shape of data, and the numbers are not interchangeable, so a file from the
// other platform is discarded rather than drawn as a wrong keyboard.
const char* const kKeymap = "win-vk";

std::wstring exeDir() {
    wchar_t path[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring full(path, n);
    size_t slash = full.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : full.substr(0, slash);
}

// Its own file, next to typing_stats.dat but never mixed with it, so clearing
// one leaves the other alone.
std::wstring heatmapPath() { return exeDir() + L"\\heatmap.dat"; }

struct State {
    bool loaded = false;
    bool dirty = false;
    vietki::KeyCounts counts;
};

State g_heat;

void ensureLoaded() {
    if (g_heat.loaded) return;
    loadKeyHeatmap();
}

// --- keyboard layout ------------------------------------------------------
// One entry per drawn key. `units` is the key's width in "key units", where a
// normal letter key is 1.0 — the same convention keycap sets use, so the picture
// reads as a keyboard instead of a uniform grid.
struct KeyCap {
    UINT vk;
    const wchar_t* label;
    double units;
};

// Modifiers are absent on purpose: isModifier() in hook.cpp returns before
// recordKeyPress(), so Shift/Ctrl/Alt/CapsLock would always read zero and
// suggest the data was broken.
const KeyCap kRow0[] = {
    {VK_OEM_3, L"`", 1.0},   {'1', L"1", 1.0},  {'2', L"2", 1.0},
    {'3', L"3", 1.0},        {'4', L"4", 1.0},  {'5', L"5", 1.0},
    {'6', L"6", 1.0},        {'7', L"7", 1.0},  {'8', L"8", 1.0},
    {'9', L"9", 1.0},        {'0', L"0", 1.0},  {VK_OEM_MINUS, L"-", 1.0},
    {VK_OEM_PLUS, L"=", 1.0}, {VK_BACK, L"Backspace", 2.0},
};
const KeyCap kRow1[] = {
    {VK_TAB, L"Tab", 1.5},  {'Q', L"Q", 1.0}, {'W', L"W", 1.0}, {'E', L"E", 1.0},
    {'R', L"R", 1.0},       {'T', L"T", 1.0}, {'Y', L"Y", 1.0}, {'U', L"U", 1.0},
    {'I', L"I", 1.0},       {'O', L"O", 1.0}, {'P', L"P", 1.0},
    {VK_OEM_4, L"[", 1.0},  {VK_OEM_6, L"]", 1.0}, {VK_OEM_5, L"\\", 1.5},
};
const KeyCap kRow2[] = {
    {'A', L"A", 1.0},      {'S', L"S", 1.0}, {'D', L"D", 1.0}, {'F', L"F", 1.0},
    {'G', L"G", 1.0},      {'H', L"H", 1.0}, {'J', L"J", 1.0}, {'K', L"K", 1.0},
    {'L', L"L", 1.0},      {VK_OEM_1, L";", 1.0}, {VK_OEM_7, L"'", 1.0},
    {VK_RETURN, L"Enter", 2.0},
};
const KeyCap kRow3[] = {
    {'Z', L"Z", 1.0}, {'X', L"X", 1.0}, {'C', L"C", 1.0}, {'V', L"V", 1.0},
    {'B', L"B", 1.0}, {'N', L"N", 1.0}, {'M', L"M", 1.0},
    {VK_OEM_COMMA, L",", 1.0}, {VK_OEM_PERIOD, L".", 1.0}, {VK_OEM_2, L"/", 1.0},
};
const KeyCap kRow4[] = {
    {VK_SPACE, L"Space", 8.0},
};

struct Row {
    const KeyCap* keys;
    int count;
    double indent; // leading offset in key units, so the rows stagger
};

const Row kRows[] = {
    {kRow0, (int)std::size(kRow0), 0.00},
    {kRow1, (int)std::size(kRow1), 0.00},
    {kRow2, (int)std::size(kRow2), 0.40},
    {kRow3, (int)std::size(kRow3), 0.90},
    {kRow4, (int)std::size(kRow4), 3.50},
};

constexpr double kRowUnits = 15.0; // widest row (row 0), used to scale to the rect

const wchar_t* labelFor(int vk) {
    if (vk < 0) return nullptr;
    for (const Row& row : kRows)
        for (int i = 0; i < row.count; ++i)
            if (row.keys[i].vk == (UINT)vk) return row.keys[i].label;
    return nullptr;
}

std::wstring groupDigits(long long v) {
    std::wstring s = std::to_wstring(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L".");
    return s;
}

} // namespace

void loadKeyHeatmap() {
    g_heat = State{};
    g_heat.loaded = true;

    std::ifstream in(heatmapPath(), std::ios::binary);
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
        "; One line per key: <virtual-key code>=<presses>.\n"
        "; Separate from typing_stats.dat on purpose; deleting either one\n"
        "; leaves the other untouched.\n";

    const std::wstring target = heatmapPath();
    const std::wstring tmp = target + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return;
        f << vietki::serializeKeyCountFile(g_heat.counts, kKeymap, header);
        f.flush();
        if (!f) { // disk full, quota, ...
            f.close();
            DeleteFileW(tmp.c_str());
            return;
        }
    } // close before replacing
    if (!MoveFileExW(tmp.c_str(), target.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return;
    }
    g_heat.dirty = false;
}

void recordKeyPress(UINT vk) {
    if (vk >= (UINT)vietki::kKeyCodeSlots) return;
    ensureLoaded();
    ++g_heat.counts.counts[vk];
    g_heat.dirty = true;
}

KeyHeatmapSnapshot keyHeatmapSnapshot() {
    ensureLoaded();
    KeyHeatmapSnapshot snap;
    snap.counts = g_heat.counts;
    const int busiest = snap.counts.busiestCode();
    if (busiest >= 0) {
        const wchar_t* label = labelFor(busiest);
        snap.busiestLabel = label ? label : L"?";
    }
    return snap;
}

void clearKeyHeatmap() {
    g_heat = State{};
    g_heat.loaded = true; // dirty stays false: nothing to write until new activity
    DeleteFileW(heatmapPath().c_str());
}

void paintKeyHeatmap(HDC dc, const RECT& rect, const KeyHeatmapSnapshot& snap) {
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) return;

    const long long busiest = snap.counts.busiest();
    const int rowCount = (int)std::size(kRows);
    const int gap = std::max(1, height / 90);
    // The panel has a fixed size in the dialog, so fill it: one key unit is the
    // width of the widest row divided across the space, and the rows split the
    // height evenly.
    const double unit = (double)(width - gap) / kRowUnits;
    const int keyH = (height - gap * rowCount) / rowCount;

    HFONT font = CreateFontW(std::max(10, keyH / 3), 0, 0, 0, FW_SEMIBOLD, FALSE,
                             FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HFONT oldFont = (HFONT)SelectObject(dc, font);
    const int oldMode = SetBkMode(dc, TRANSPARENT);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(206, 210, 216));
    HPEN oldPen = (HPEN)SelectObject(dc, pen);

    int y = rect.top;
    for (int r = 0; r < rowCount; ++r) {
        const Row& row = kRows[r];
        double x = (double)rect.left + row.indent * unit;
        for (int i = 0; i < row.count; ++i) {
            const KeyCap& cap = row.keys[i];
            const int kx = (int)x;
            const int kw = (int)(cap.units * unit) - gap;
            RECT key = {kx, y, kx + kw, y + keyH - gap};

            const vietki::HeatColor hc = vietki::heatColorFor(
                vietki::keyIntensity(snap.counts.counts[cap.vk], busiest));
            HBRUSH brush = CreateSolidBrush(RGB(hc.r, hc.g, hc.b));
            HBRUSH oldBrush = (HBRUSH)SelectObject(dc, brush);
            RoundRect(dc, key.left, key.top, key.right, key.bottom, 4, 4);
            SelectObject(dc, oldBrush);
            DeleteObject(brush);

            SetTextColor(dc, hc.dark ? RGB(255, 255, 255) : RGB(48, 52, 58));
            DrawTextW(dc, cap.label, -1, &key,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                          DT_END_ELLIPSIS);

            x += cap.units * unit;
        }
        y += keyH;
    }

    SelectObject(dc, oldPen);
    DeleteObject(pen);
    SetBkMode(dc, oldMode);
    SelectObject(dc, oldFont);
    DeleteObject(font);
}

std::wstring keyHeatmapSummary(const KeyHeatmapSnapshot& snap) {
    const long long total = snap.counts.total();
    if (total == 0)
        return L"Chưa có dữ liệu. Bật tuỳ chọn ở trên rồi gõ một lúc, số liệu sẽ "
               L"xuất hiện ở đây.";
    return L"Tổng số lần bấm: " + groupDigits(total) +
           L"   ·   Phím nhiều nhất: " + snap.busiestLabel + L" (" +
           groupDigits(snap.counts.busiest()) + L" lần)";
}

} // namespace vietki::win
