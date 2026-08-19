// VietKi core engine — OS-independent Vietnamese input method logic.
//
// The engine keeps a "raw buffer" of the printable keys typed for the current
// syllable and, on every key, rebuilds the whole display string from scratch
// (see IMPLEMENTATION_GUIDE.md 3.1). It then diffs the new display against the
// previous one and reports how many Backspaces to send and what text to commit.
//
// This header must NOT include any OS headers; it is compiled into both the
// Windows and macOS shells and is unit-tested in isolation.
#pragma once

#include <memory>
#include <string>

namespace vietki {

class MacroTable; // vietki/macro.h — "gõ tắt" abbreviation table

enum class Method { Telex, VNI, VIQR };

// Tone position for the open oa/oe/uy clusters with no final consonant.
// Modern (default) places the tone on the second vowel (hoà, thuý); Old places
// it on the first (hòa, thúy). See tone_placement.cpp and the B.4 test cases.
enum class TonePlacement { Modern, Old };

// Phase 4 D — per-word composition state. While Composing the engine rebuilds
// the display from the raw buffer on every key. Once a word is LiteralLocked
// (an explicit cancel with lockWordAfterCancel on, or a structurally invalid
// word under spell check) every further key in the word passes through as a
// literal — no tones, no transforms, no re-running spell check — until a word
// or context break resets the engine.
enum class CompositionMode { Composing, LiteralLocked };

struct Config {
    Method method = Method::Telex;
    TonePlacement tone = TonePlacement::Modern;
    bool enabled = true; // Vietnamese on/off
    // Spell checking (Phase 3 E.2): only apply tones/transforms while the word
    // stays a plausible Vietnamese syllable, and let words that cannot be
    // Vietnamese (e.g. "override") pass through as typed. When false the engine
    // applies marks "freely" the way Phase 1/2 did.
    bool spellCheck = true;
    // Phase 4 C.4: after an explicit cancel (re-typing a tone/transform key to
    // undo it, e.g. "off" -> "of"), lock the rest of the word to literal so
    // later keys cannot re-create marks ("offf" -> "off", "tesst" -> "test").
    // When false, only the current key is cancelled and composing continues
    // freely ("offf" -> "òf"), which suits sequences like "đượợợợợc".
    bool lockWordAfterCancel = true;
    // Phase 6: after Space commits a word, an immediate Backspace restores the
    // just-committed buffer instead of only deleting the space, so the user can
    // keep correcting tones. Any other keystroke, or an explicit reset() (mouse
    // click, focus change, caret movement, a non-Space word break), drops the
    // cache. When false, Backspace after Space behaves exactly as before.
    bool restoreAfterSpace = true;
    // "Fix whole-word completely": keep the whole syllable coherent regardless of
    // key order and across edits. It (a) pairs the ươ horn no matter whether the
    // horn key comes before or after the o ("uwo"/"đựoc" auto-fix to "ươ"/"được")
    // and (b) rebuilds the composition after a Backspace so re-typing re-places
    // tones on the whole cluster ("air" -> "ải" -> Backspace -> "ir" -> "ải").
    // The engine also turns this off for the current word once the user presses
    // Backspace more than once in a row, so an intentional oddity (e.g. repeated
    // tone marks "ảảảả") can be typed by hand. When false, both behaviours are
    // off for every word.
    bool fixWholeWord = true;
    // "Gõ tắt": expand an abbreviation from the MacroTable when the word ends
    // ("vk" + Space -> "vũ khí"). Has no effect until a shell supplies a table
    // via setMacros(); the table ships empty, so nothing expands by surprise.
    bool macroEnabled = true;
};

// Result of feeding one key to the engine, for the OS shell to execute.
struct KeyResult {
    bool swallow = false;        // true: eat the original key, do not pass it to the app
    int backspaces = 0;          // number of Backspace presses to send first
    std::u32string commit;       // UTF-32 text to type after the backspaces
};

// Result of a Backspace in a composition-model shell (IBus preedit, TSF, IMKit).
//
// Such a shell must not use onBackspace(): two of that function's branches
// deliberately clear the buffer and return swallow=false so the *application*
// deletes the glyph. That is right when the composed text already lives in the
// app (hook + injection), and wrong when it does not — the glyph is in the
// preedit, so the app would delete whatever precedes it, eating committed text.
//
// onBackspacePreedit() therefore never delegates the deletion. It either shrinks
// the composition by one glyph and keeps composing, or (when the whole-word fix
// is off for this word) hands the remaining glyphs back as `commit`, mirroring
// the hook model where those glyphs leave the buffer and live in the app.
struct PreeditBackspace {
    // false: nothing was composing, so the key is not ours — pass it to the app.
    bool handled = false;
    // The new composition to render. Empty means "hide the preedit".
    std::u32string preedit;
    // Text to commit before clearing the composition. Empty in the common case.
    std::u32string commit;
};

class Engine {
public:
    explicit Engine(Config cfg);

    void setConfig(const Config& cfg);
    const Config& config() const { return cfg_; }

    // Supply the "gõ tắt" table. The shell owns the table and the file it came
    // from; the engine only reads it. Shared and const so a shell can swap in a
    // freshly loaded table (the user pressed Save) while the engine keeps
    // whatever it is holding, without copying the whole table on every settings
    // change. Passing nullptr disables expansion.
    void setMacros(std::shared_ptr<const MacroTable> macros) {
        macros_ = std::move(macros);
    }


    // ch: printable character already mapped from keycode + Shift/CapsLock,
    //     or 0 when the key is not a character (e.g. a bare modifier).
    // isWordBreak: true for keys that end the current word (space, tab, enter,
    //     punctuation, arrows, Home/End/PageUp/Down, Esc, Delete, ...).
    KeyResult onChar(char32_t ch, bool isWordBreak);

    // Phase 6: Space, specifically. Behaves like onChar(0, true) (commits and
    // clears the buffer) but, when restoreAfterSpace is on and the buffer is
    // non-empty, first snapshots it so a following Backspace can restore it.
    KeyResult onSpace();

    // The user pressed Backspace themselves: undo the last raw key, or (Phase 6)
    // restore the word just committed by Space if the cache is still valid.
    // Hook-model shells (Windows, macOS) only — see PreeditBackspace.
    KeyResult onBackspace();

    // Backspace for a composition-model shell. Deletes the last glyph of the
    // composition without ever asking the application to delete anything.
    PreeditBackspace onBackspacePreedit();

    // Clear the buffer (focus change, mouse click, word break). Also drops any
    // pending Phase 6 commit cache.
    void reset();

    // Exposed for testing / shells that want to inspect the current composition.
    const std::u32string& rawBuffer() const { return raw_; }
    const std::u32string& display() const { return display_; }

    // Phase 4.1 (Linux/IBus): the full display string of the syllable being
    // composed. A composition-model shell (IBus preedit, TSF, IMKit) renders
    // this as the uncommitted preedit on every key instead of using the
    // backspace/commit diff in KeyResult. Read-only; identical to display().
    const std::u32string& preedit() const { return display_; }

private:
    KeyResult emitDiff(const std::u32string& next, char32_t ch);

    // Rebuild the raw key buffer from the glyphs still on screen after a
    // Backspace so the syllable can keep composing. For a Composing Telex/VNI
    // word each glyph is decomposed back into its keystrokes ("ả" -> "ar");
    // locked or VIQR text is already literal and reconstructs to itself.
    std::u32string reconstructRaw(const std::u32string& display) const;

    // "Gõ tắt" — look up the word that is ending. Tries the on-screen text first
    // and the raw keystrokes second, so a table may be written either way
    // ("đc=được" or "ddc=được"). On a hit, `expansion` receives the value with
    // the typed casing projected onto it. Returns false when there is no match.
    bool lookupMacro(std::u32string& expansion) const;

    // Handle a word break: expand a macro if one matches, then clear the buffer.
    // Shared by onChar(ch, isWordBreak=true) and onSpace().
    KeyResult expandOnWordBreak(std::u32string key, std::u32string keyRaw,
                                CompositionMode keyMode,
                                const std::u32string& expansion);

    // Drop the one-shot cache behind Phase 6 restore and macro undo.
    void clearCommitCache();

    Config cfg_;
    std::shared_ptr<const MacroTable> macros_; // "gõ tắt" table, owned by the shell
    std::u32string raw_;     // printable keys typed for the current syllable
    std::u32string display_; // what is currently shown on screen for this syllable
    CompositionMode mode_ = CompositionMode::Composing; // Phase 4 D

    // "Fix whole-word" per-word escape hatch: once the user presses Backspace
    // more than once in a row, the whole-word fix is suppressed for the rest of
    // the current word so they can hand-place an unusual sequence. Both reset on
    // any word/context break (reset()) and the counter clears on the next key.
    bool wordFixOverride_ = false;
    int consecutiveBackspaces_ = 0;

    // Phase 6: one-shot cache of the word Space just committed, consumed by the
    // very next onBackspace() if nothing else touched the engine in between.
    // Reused by macro undo, which stores the expansion in cachedDisplay_ and the
    // abbreviation that produced it in cachedMacroKey_.
    bool hasCommitCache_ = false;
    std::u32string cachedRaw_;
    std::u32string cachedDisplay_;
    CompositionMode cachedMode_ = CompositionMode::Composing;
    // True when the cache describes a macro expansion rather than a plain
    // Space commit, so onBackspace() undoes the expansion instead of restoring.
    bool cachedWasMacro_ = false;
    std::u32string cachedMacroKey_; // the abbreviation, as it was on screen
};

} // namespace vietki
