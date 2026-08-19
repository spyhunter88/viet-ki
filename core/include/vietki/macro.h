// VietKi "gõ tắt" (macro / abbreviation expansion).
//
// A macro is a short key the user types ("vk") that VietKi replaces with a
// longer value ("vũ khí") when the word ends. The table is owned by the OS shell
// (it reads and writes the file) and handed to the engine as read-only data, so
// the same table format and the same matching rules apply on every platform.
//
// Matching rules that this header fixes for all shells:
//   - Keys are matched case-insensitively; the table stores them lower-cased.
//   - The value keeps exactly the casing the user wrote in the file.
//   - The casing the user *typed* is projected onto the value at expansion time
//     by applyMacroCase(), so "Vk" gives "Vũ khí" and "VK" gives "VŨ KHÍ".
#pragma once

#include <cstddef>
#include <map>
#include <string>

namespace vietki {

// UTF-8 <-> UTF-32 conversion. The macro file is UTF-8 on every platform while
// the engine works in UTF-32, so the conversion has to live somewhere shared;
// shells may reuse these for their own file and UI plumbing. Malformed byte
// sequences are skipped rather than reported: a hand-edited file should degrade
// to "that line looks odd", never to a hard failure.
std::u32string utf8Decode(const std::string& s);
std::string utf8Encode(const std::u32string& s);

// Lower/upper-case one character, aware of the Vietnamese letters that ASCII
// tables get wrong (đ/Đ and every tone-bearing vowel). Non-cased characters are
// returned unchanged.
char32_t macroToLower(char32_t c);
char32_t macroToUpper(char32_t c);

// Project the casing of the key as it was typed onto the expansion:
//   "vk" -> value unchanged          ("vũ khí")
//   "Vk" -> first letter upper-cased ("Vũ khí")
//   "VK" -> every letter upper-cased ("VŨ KHÍ")
// The all-caps rule needs at least two cased characters, so a one-letter key
// like "V" only capitalises the first letter — otherwise every capitalised
// single-letter macro would shout.
std::u32string applyMacroCase(const std::u32string& typedKey,
                              const std::u32string& value);

// The abbreviation table. Ordered (not hashed) so that serializeMacroFile()
// produces byte-identical output for the same content: the file is hand-edited
// and shared between users, and a shell may rewrite it on every settings save.
class MacroTable {
public:
    using Map = std::map<std::u32string, std::u32string>;

    // Adds or replaces an entry. `key` is lower-cased; `value` is stored as
    // given. A key that is empty, contains whitespace, or has an empty value is
    // rejected (it could never match a word buffer). Returns whether it was
    // stored.
    bool add(const std::u32string& key, const std::u32string& value);

    // Removes an entry. Returns whether anything was removed.
    bool remove(const std::u32string& key);

    // Looks up a typed word. `key` is lower-cased internally, so callers pass
    // the buffer exactly as typed. Returns nullptr when there is no match.
    // The pointer is valid until the table is modified.
    const std::u32string* find(const std::u32string& key) const;

    bool empty() const { return map_.empty(); }
    std::size_t size() const { return map_.size(); }
    void clear() { map_.clear(); }

    // Ordered view, for serialization and for the Settings list.
    const Map& entries() const { return map_; }

private:
    Map map_;
};

// Parse the `key=value` lines of a macro file (UTF-8). Blank lines and lines
// starting with '#' or ';' are comments. The first '=' separates key from value;
// both sides are trimmed, so a value cannot start or end with a space. Lines
// that cannot produce a usable entry are skipped. A later duplicate key wins.
MacroTable parseMacroFile(const std::string& utf8Content);

// Render a table back to file bytes, with a header explaining the format.
// Deterministic for a given table content.
std::string serializeMacroFile(const MacroTable& table);

} // namespace vietki
