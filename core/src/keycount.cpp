#include "vietki/keycount.h"

#include <cmath>
#include <sstream>

namespace vietki {

namespace {

std::string trim(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

const char* const kSection = "[BanPhim]";

} // namespace

long long KeyCounts::total() const {
    long long t = 0;
    for (int i = 0; i < kKeyCodeSlots; ++i) t += counts[i];
    return t;
}

long long KeyCounts::busiest() const {
    long long m = 0;
    for (int i = 0; i < kKeyCodeSlots; ++i)
        if (counts[i] > m) m = counts[i];
    return m;
}

int KeyCounts::busiestCode() const {
    int code = -1;
    long long m = 0;
    for (int i = 0; i < kKeyCodeSlots; ++i) {
        if (counts[i] > m) {
            m = counts[i];
            code = i;
        }
    }
    return code;
}

KeyCounts parseKeyCountFile(const std::string& text, const std::string& keymap) {
    KeyCounts out;
    std::istringstream in(text);
    std::string line;
    bool inKeys = false;
    bool keymapOk = true; // no marker: assume the file is ours
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 && (unsigned char)line[0] == 0xEF &&
            (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
            line.erase(0, 3);
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            inKeys = (line == kSection);
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (key == "keymap") {
            keymapOk = (value == keymap);
            continue;
        }
        if (!inKeys || !keymapOk) continue;
        try {
            const int code = std::stoi(key);
            const long long count = std::stoll(value);
            if (code >= 0 && code < kKeyCodeSlots && count > 0)
                out.counts[code] = count;
        } catch (...) {
            // A hand-mangled line is skipped, never fatal.
        }
    }
    // A marker for another platform means the numbers are meaningless here.
    if (!keymapOk) return KeyCounts{};
    return out;
}

std::string serializeKeyCountFile(const KeyCounts& c, const std::string& keymap,
                                  const std::string& headerComment) {
    std::ostringstream out;
    out << headerComment;
    if (!headerComment.empty() && headerComment.back() != '\n') out << "\n";
    out << "\nkeymap=" << keymap << "\n\n" << kSection << "\n";
    for (int i = 0; i < kKeyCodeSlots; ++i)
        if (c.counts[i] > 0) out << i << "=" << c.counts[i] << "\n";
    return out.str();
}

double keyIntensity(long long count, long long busiest) {
    if (count <= 0 || busiest <= 0) return 0.0;
    if (count >= busiest) return 1.0;
    if (busiest == 1) return 1.0;
    const double t =
        std::log(1.0 + (double)count) / std::log(1.0 + (double)busiest);
    return t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
}

HeatColor heatColorFor(double intensity) {
    const double t = intensity < 0.0 ? 0.0 : (intensity > 1.0 ? 1.0 : intensity);
    HeatColor c;
    if (t <= 0.0) {
        // Untouched keys are a neutral grey, not the pale end of the ramp, so
        // "never pressed" is visibly different from "pressed once".
        c.r = c.g = 244;
        c.b = 247;
    } else {
        // Pale green -> deep green. Green reads more comfortably than the red ramp
        // this replaced: red on a keyboard picture looks like a warning, and the
        // busiest keys are the ones you want to look at, not be alarmed by.
        c.r = (int)(232 + (22 - 232) * t);
        c.g = (int)(246 + (110 - 246) * t);
        c.b = (int)(237 + (60 - 237) * t);
    }
    // Rec. 601 luma; below the midpoint a label needs to flip to white.
    const double luma = 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
    c.dark = luma < 140.0;
    return c;
}

} // namespace vietki
