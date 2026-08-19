#include "vietki/macro.h"

#include "internal.h"

#include <sstream>

namespace vietki {

// ---------------------------------------------------------------------------
// UTF-8
// ---------------------------------------------------------------------------

std::u32string utf8Decode(const std::string& s) {
    std::u32string out;
    out.reserve(s.size());
    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char lead = static_cast<unsigned char>(s[i]);
        char32_t cp = 0;
        int extra = 0;
        if (lead < 0x80) {
            cp = lead;
        } else if ((lead & 0xE0) == 0xC0) {
            cp = lead & 0x1Fu;
            extra = 1;
        } else if ((lead & 0xF0) == 0xE0) {
            cp = lead & 0x0Fu;
            extra = 2;
        } else if ((lead & 0xF8) == 0xF0) {
            cp = lead & 0x07u;
            extra = 3;
        } else {
            ++i; // stray continuation byte or invalid lead: skip it
            continue;
        }
        if (i + static_cast<size_t>(extra) >= n) break; // truncated at end of input
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if (!ok) { ++i; continue; }
        i += static_cast<size_t>(extra) + 1;
        out.push_back(cp);
    }
    return out;
}

std::string utf8Encode(const std::u32string& s) {
    std::string out;
    out.reserve(s.size() * 3); // Vietnamese NFC is 3 bytes per composed glyph
    for (char32_t cp : s) {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        // Anything above U+10FFFF cannot come from a decoded string; drop it.
    }
    return out;
}

// ---------------------------------------------------------------------------
// Case folding
// ---------------------------------------------------------------------------
namespace {

// True for a character whose case we understand: ASCII letters plus the
// Vietnamese composed vowels and đ/Đ that composeChar/decomposeChar cover.
bool casedChar(char32_t c, bool& upper) {
    if (c >= U'a' && c <= U'z') { upper = false; return true; }
    if (c >= U'A' && c <= U'Z') { upper = true; return true; }
    char32_t base;
    Mark mark;
    Tone tone;
    bool up;
    if (decomposeChar(c, base, mark, tone, up)) { upper = up; return true; }
    return false;
}

} // namespace

char32_t macroToLower(char32_t c) {
    if (c >= U'A' && c <= U'Z') return c + 32;
    char32_t base;
    Mark mark;
    Tone tone;
    bool upper;
    if (decomposeChar(c, base, mark, tone, upper) && upper)
        return composeChar(base, mark, tone, false);
    return c;
}

char32_t macroToUpper(char32_t c) {
    if (c >= U'a' && c <= U'z') return c - 32;
    char32_t base;
    Mark mark;
    Tone tone;
    bool upper;
    if (decomposeChar(c, base, mark, tone, upper) && !upper)
        return composeChar(base, mark, tone, true);
    return c;
}

std::u32string applyMacroCase(const std::u32string& typedKey,
                              const std::u32string& value) {
    int cased = 0;
    int uppers = 0;
    bool firstIsUpper = false;
    bool seenFirst = false;
    for (char32_t c : typedKey) {
        bool upper = false;
        if (!casedChar(c, upper)) continue;
        ++cased;
        if (upper) ++uppers;
        if (!seenFirst) {
            seenFirst = true;
            firstIsUpper = upper;
        }
    }
    if (cased == 0 || !firstIsUpper) return value; // typed lower-case: as written

    if (cased >= 2 && uppers == cased) {
        std::u32string out;
        out.reserve(value.size());
        for (char32_t c : value) out.push_back(macroToUpper(c));
        return out;
    }

    // Sentence case: upper-case the first character we know how to case, so a
    // value that starts with punctuation or a digit still capitalises its first
    // letter.
    std::u32string out = value;
    for (char32_t& c : out) {
        bool upper = false;
        if (!casedChar(c, upper)) continue;
        c = macroToUpper(c);
        break;
    }
    return out;
}

// ---------------------------------------------------------------------------
// MacroTable
// ---------------------------------------------------------------------------
namespace {

std::u32string lowerAll(const std::u32string& s) {
    std::u32string out;
    out.reserve(s.size());
    for (char32_t c : s) out.push_back(macroToLower(c));
    return out;
}

bool isSpace(char32_t c) {
    return c == U' ' || c == U'\t' || c == U'\r' || c == U'\n';
}

std::u32string trim(const std::u32string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) ++a;
    while (b > a && isSpace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

bool hasSpace(const std::u32string& s) {
    for (char32_t c : s)
        if (isSpace(c)) return true;
    return false;
}

} // namespace

bool MacroTable::add(const std::u32string& key, const std::u32string& value) {
    // A key with whitespace can never match: the engine's buffer covers a single
    // word, and a word break clears it before the key could complete.
    if (key.empty() || value.empty() || hasSpace(key)) return false;
    map_[lowerAll(key)] = value;
    return true;
}

bool MacroTable::remove(const std::u32string& key) {
    return map_.erase(lowerAll(key)) > 0;
}

const std::u32string* MacroTable::find(const std::u32string& key) const {
    if (key.empty()) return nullptr;
    auto it = map_.find(lowerAll(key));
    return it == map_.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------------------
// File format
// ---------------------------------------------------------------------------

MacroTable parseMacroFile(const std::string& utf8Content) {
    MacroTable table;
    std::u32string text = utf8Decode(utf8Content);
    // A UTF-8 BOM decodes to U+FEFF; it would otherwise become part of the first
    // key and make that entry unmatchable.
    if (!text.empty() && text[0] == 0xFEFF) text.erase(0, 1);

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(U'\n', pos);
        std::u32string line =
            text.substr(pos, nl == std::u32string::npos ? std::u32string::npos
                                                       : nl - pos);
        pos = (nl == std::u32string::npos) ? text.size() + 1 : nl + 1;

        line = trim(line); // also drops a trailing '\r' from CRLF files
        if (line.empty() || line[0] == U'#' || line[0] == U';') continue;
        size_t eq = line.find(U'=');
        if (eq == std::u32string::npos) continue;
        table.add(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
    return table;
}

std::string serializeMacroFile(const MacroTable& table) {
    std::ostringstream out;
    out << "# VietKi — bảng gõ tắt (macro). UTF-8.\n"
           "#\n"
           "# Mỗi dòng một mục, dạng  khoá=giá trị\n"
           "# Dòng trống và dòng bắt đầu bằng # hoặc ; là ghi chú.\n"
           "# Dấu = đầu tiên là dấu phân cách; hai bên đều được cắt khoảng trắng.\n"
           "#\n"
           "# Khoá không phân biệt hoa/thường và không được chứa khoảng trắng.\n"
           "# Cách gõ khoá quyết định chữ hoa của kết quả:\n"
           "#   vk -> vũ khí     Vk -> Vũ khí     VK -> VŨ KHÍ\n"
           "#\n"
           "# Khoá có thể viết theo chữ hiện trên màn hình hoặc theo phím thô:\n"
           "#   đc=được    và    ddc=được    đều chạy.\n"
           "#\n"
           "# Mục được bung khi kết thúc từ (dấu cách, dấu câu, Tab, Enter).\n"
           "# Bấm Backspace ngay sau đó để hoàn tác.\n"
           "\n";
    for (const auto& kv : table.entries())
        out << utf8Encode(kv.first) << "=" << utf8Encode(kv.second) << "\n";
    return out.str();
}

} // namespace vietki
