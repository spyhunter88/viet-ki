// "Gõ tắt" expansion inside the engine: when it fires, what it produces, and how
// Backspace undoes it. The table format itself is covered in macro_tests.cpp.
//
// The harness drives the engine exactly the way the Windows hook does: onChar()
// for regular keys, onSpace() for Space specifically, onBackspace() for
// Backspace, and — importantly — it treats "inject something" and "swallow the
// key" as two separate decisions, which is what a macro expansion requires
// (the word-break key passes through while text is injected before it).
#include "doctest.h"

#include "vietki/engine.h"
#include "vietki/macro.h"

#include <memory>
#include <string>

using namespace vietki;

namespace {

bool isBreakChar(char32_t c) {
    return c == U'\t' || c == U'\n' || c == U'.' || c == U',' || c == U';' ||
           c == U'!' || c == U'?';
}

struct HookShell {
    Engine e;
    std::u32string screen;

    explicit HookShell(Config cfg, std::shared_ptr<const MacroTable> macros)
        : e(cfg) {
        e.setMacros(std::move(macros));
    }

    // The one rule every shell must follow: inject when there is something to
    // inject, and separately decide whether the original key still reaches the
    // app.
    void apply(const KeyResult& r, char32_t typed) {
        if (r.backspaces || !r.commit.empty()) {
            for (int i = 0; i < r.backspaces && !screen.empty(); ++i)
                screen.pop_back();
            screen += r.commit;
        }
        if (!r.swallow && typed) screen.push_back(typed);
    }

    void key(char32_t c) { apply(e.onChar(c, false), c); }

    void type(const std::u32string& s) {
        for (char32_t c : s) {
            if (c == U' ') space();
            else if (isBreakChar(c)) wordBreak(c);
            else key(c);
        }
    }

    void space() { apply(e.onSpace(), U' '); }

    // Shells call onChar(0, true) for a word-break key and let the key through.
    void wordBreak(char32_t c) { apply(e.onChar(0, true), c); }

    void backspace() {
        KeyResult r = e.onBackspace();
        if (r.backspaces || !r.commit.empty()) {
            for (int i = 0; i < r.backspaces && !screen.empty(); ++i)
                screen.pop_back();
            screen += r.commit;
        } else if (!r.swallow && !screen.empty()) {
            screen.pop_back(); // the app deletes the glyph itself
        }
    }
};

std::shared_ptr<MacroTable> table() { return std::make_shared<MacroTable>(); }

Config telexCfg() { return Config{Method::Telex, TonePlacement::Modern, true}; }

// The usual fixture: one plain abbreviation.
std::shared_ptr<MacroTable> vkTable() {
    auto t = table();
    t->add(U"vk", U"vũ khí");
    return t;
}

} // namespace

TEST_CASE("an abbreviation expands on Space") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    CHECK(s.screen == U"vũ khí ");
}

TEST_CASE("expansion only fires at a word break, not mid-word") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk");
    CHECK(s.screen == U"vk"); // still just the abbreviation on screen
    s.space();
    CHECK(s.screen == U"vũ khí ");
}

TEST_CASE("a longer word that merely starts with the key does not expand") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vkx ");
    CHECK(s.screen == U"vkx ");
}

TEST_CASE("punctuation and Tab trigger expansion too") {
    for (char32_t brk : {U',', U'.', U'!', U'?', U'\t', U'\n'}) {
        HookShell s(telexCfg(), vkTable());
        s.type(U"vk");
        s.wordBreak(brk);
        std::u32string expected = U"vũ khí";
        expected.push_back(brk);
        CHECK(s.screen == expected);
    }
}

TEST_CASE("the rest of the sentence is untouched") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"mua vk moiws ");
    CHECK(s.screen == U"mua vũ khí mới ");
}

TEST_CASE("a key written in Vietnamese matches the composed abbreviation") {
    // "đc" is not a Vietnamese syllable ("dc" is not an onset), but spell check no
    // longer judges a vowel-less buffer (syllable.cpp), so dd->đ completes and the
    // screen really shows "đc" — exactly how the user would write the key in
    // macro.txt.
    auto t = table();
    t->add(U"đc", U"được");
    HookShell s(telexCfg(), t);
    s.type(U"ddc");
    REQUIRE(s.screen == U"đc"); // what the user actually sees while typing
    s.space();
    CHECK(s.screen == U"được ");
}

TEST_CASE("the same abbreviation also works written as raw keystrokes") {
    auto t = table();
    t->add(U"ddc", U"được");
    HookShell s(telexCfg(), t);
    s.type(U"ddc ");
    CHECK(s.screen == U"được ");
}

TEST_CASE("casing carries through the composed-form match") {
    auto t = table();
    t->add(U"đc", U"được");
    HookShell s(telexCfg(), t);
    s.type(U"DDC ");
    CHECK(s.screen == U"ĐƯỢC ");
}

TEST_CASE("a key written as raw keystrokes matches") {
    // "as" composes to "á", so the on-screen text never equals the key; the raw
    // keystroke buffer still does.
    auto t = table();
    t->add(U"as", U"Anh Sơn");
    HookShell s(telexCfg(), t);
    s.type(U"as ");
    CHECK(s.screen == U"Anh Sơn ");
}

TEST_CASE("typed casing is projected onto the expansion") {
    HookShell s1(telexCfg(), vkTable());
    s1.type(U"Vk ");
    CHECK(s1.screen == U"Vũ khí ");

    HookShell s2(telexCfg(), vkTable());
    s2.type(U"VK ");
    CHECK(s2.screen == U"VŨ KHÍ ");

    HookShell s3(telexCfg(), vkTable());
    s3.type(U"vK ");
    CHECK(s3.screen == U"vũ khí ");
}

TEST_CASE("a key that is also a valid Vietnamese syllable still expands") {
    auto t = table();
    t->add(U"ma", U"máy ảnh");
    HookShell s(telexCfg(), t);
    s.type(U"ma ");
    CHECK(s.screen == U"máy ảnh ");
}

TEST_CASE("a toned form of the key does not expand") {
    auto t = table();
    t->add(U"ma", U"máy ảnh");
    HookShell s(telexCfg(), t);
    s.type(U"maf "); // "mà" — neither the display nor the raw keys are "ma"
    CHECK(s.screen == U"mà ");
}

TEST_CASE("Backspace right after an expansion restores the abbreviation") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    CHECK(s.screen == U"vũ khí ");
    s.backspace();
    CHECK(s.screen == U"vk");
    // The buffer is live again, so the word can simply be continued.
    s.key(U'x');
    CHECK(s.screen == U"vkx");
}

TEST_CASE("the undone abbreviation can be expanded again") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    s.backspace();
    CHECK(s.screen == U"vk");
    s.space();
    CHECK(s.screen == U"vũ khí ");
}

TEST_CASE("undo works after a punctuation break and restores that key too") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk");
    s.wordBreak(U',');
    CHECK(s.screen == U"vũ khí,");
    s.backspace();
    CHECK(s.screen == U"vk");
}

TEST_CASE("undo is a one-shot: a second Backspace deletes normally") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    s.backspace();
    CHECK(s.screen == U"vk");
    s.backspace();
    CHECK(s.screen == U"v");
}

TEST_CASE("any keystroke after an expansion drops the undo") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    s.key(U'a');
    CHECK(s.screen == U"vũ khí a");
    s.backspace();
    CHECK(s.screen == U"vũ khí "); // plain deletion, no resurrection
}

TEST_CASE("undo survives an expansion whose value has upper-cased glyphs") {
    auto t = table();
    t->add(U"dc", U"được");
    HookShell s(telexCfg(), t);
    s.type(U"DC ");
    CHECK(s.screen == U"ĐƯỢC ");
    s.backspace();
    CHECK(s.screen == U"DC");
}

TEST_CASE("undo is available even when restoreAfterSpace is off") {
    // Expansion is something VietKi did on its own, so it is always reversible;
    // the Phase 6 restore setting is a different feature.
    Config cfg = telexCfg();
    cfg.restoreAfterSpace = false;
    HookShell s(cfg, vkTable());
    s.type(U"vk ");
    s.backspace();
    CHECK(s.screen == U"vk");
}

TEST_CASE("macroEnabled off means nothing expands") {
    Config cfg = telexCfg();
    cfg.macroEnabled = false;
    HookShell s(cfg, vkTable());
    s.type(U"vk ");
    CHECK(s.screen == U"vk ");
}

TEST_CASE("no table, empty table and a null table all behave like no feature") {
    {
        HookShell s(telexCfg(), nullptr);
        s.type(U"vk ");
        CHECK(s.screen == U"vk ");
    }
    {
        HookShell s(telexCfg(), table()); // empty
        s.type(U"vk ");
        CHECK(s.screen == U"vk ");
    }
}

TEST_CASE("Vietnamese typing is unaffected while a table is loaded") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"dduwowngf ");
    CHECK(s.screen == U"đường ");
    s.type(U"Vieejt Nam ");
    CHECK(s.screen == U"đường Việt Nam ");
}

TEST_CASE("Phase 6 restore still works for words that are not macros") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"chao ");
    CHECK(s.screen == U"chao ");
    s.backspace();          // Phase 6: removes the space, buffer restored
    CHECK(s.screen == U"chao");
    s.key(U'f');            // keep correcting tones
    CHECK(s.screen == U"chào");
}

TEST_CASE("an expansion replaces the Phase 6 restore rather than stacking with it") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk ");
    s.backspace();
    // The abbreviation came back, not the expansion-with-space.
    CHECK(s.screen == U"vk");
    CHECK(s.e.display() == U"vk");
}

TEST_CASE("a second Space does not re-expand or double-inject") {
    HookShell s(telexCfg(), vkTable());
    s.type(U"vk  ");
    CHECK(s.screen == U"vũ khí  ");
}

TEST_CASE("expansion is skipped when Vietnamese is off") {
    Config cfg = telexCfg();
    cfg.enabled = false;
    HookShell s(cfg, vkTable());
    s.type(U"vk ");
    CHECK(s.screen == U"vk ");
}

TEST_CASE("a multi-word value lands intact") {
    auto t = table();
    t->add(U"ntn", U"như thế nào");
    HookShell s(telexCfg(), t);
    s.type(U"ntn ");
    CHECK(s.screen == U"như thế nào ");
    s.backspace();
    CHECK(s.screen == U"ntn");
}

// The invariant the Windows/macOS shells rely on: outside a macro expansion, a
// pass-through result carries nothing to inject. It is what makes splitting
// "inject" from "swallow" a behaviour-preserving refactor, so it is asserted
// directly rather than left as a comment.
TEST_CASE("swallow=false implies nothing to inject, except for macro expansion") {
    Engine e(telexCfg()); // no table at all
    for (char32_t c : std::u32string(U"dduwowngf")) {
        KeyResult r = e.onChar(c, false);
        if (!r.swallow) {
            CHECK(r.backspaces == 0);
            CHECK(r.commit.empty());
        }
    }
    KeyResult sp = e.onSpace();
    CHECK_FALSE(sp.swallow);
    CHECK(sp.backspaces == 0);
    CHECK(sp.commit.empty());

    KeyResult bs = e.onBackspace();
    CHECK_FALSE(bs.swallow);
    CHECK(bs.backspaces == 0);
    CHECK(bs.commit.empty());

    KeyResult wb = e.onChar(0, true);
    CHECK_FALSE(wb.swallow);
    CHECK(wb.backspaces == 0);
    CHECK(wb.commit.empty());
}
