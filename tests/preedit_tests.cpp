// Tests for Engine::onBackspacePreedit(), the Backspace entry point used by
// composition-model shells (the Linux IBus engine today; TSF/IMKit later).
//
// Why this exists at all: onBackspace() has two branches that clear the buffer
// and return swallow=false so the *application* performs the deletion. A hook
// shell wants that, because the composed text is already in the app. A preedit
// shell must never do it — its text is in the preedit, so a pass-through
// Backspace would delete previously committed text instead. The
// "committed text is never touched" cases below pin that down.
#include "doctest.h"

#include "vietki/engine.h"

#include <string>

using namespace vietki;

namespace {

// Drive the engine the way an IBus engine does: composing keys go to onChar()
// and the display is re-read via preedit(); a word break commits the preedit;
// Backspace goes to onBackspacePreedit().
struct PreeditShell {
    Engine e;
    std::u32string committed; // what the application already holds
    std::u32string preedit;   // the underlined, uncommitted composition

    explicit PreeditShell(Config cfg) : e(cfg) {}

    void key(char32_t c) {
        e.onChar(c, false);
        preedit = e.preedit();
    }

    void keys(const std::u32string& s) {
        for (char32_t c : s) key(c);
    }

    // A word-break key: commit the preedit, then the key itself passes through.
    void wordBreak(char32_t c) {
        committed += preedit;
        preedit.clear();
        e.reset();
        committed.push_back(c);
    }

    // Returns whether the engine consumed the key (IBus TRUE/FALSE).
    bool backspace() {
        PreeditBackspace r = e.onBackspacePreedit();
        if (!r.handled) {
            // Not our text — the application deletes its own last character.
            if (!committed.empty()) committed.pop_back();
            return false;
        }
        if (!r.commit.empty()) {
            committed += r.commit;
            preedit.clear();
        } else {
            preedit = r.preedit;
        }
        return true;
    }

    std::u32string screen() const { return committed + preedit; }
};

Config telexCfg(bool fixWholeWord = true) {
    Config c{Method::Telex, TonePlacement::Modern, true};
    c.fixWholeWord = fixWholeWord;
    return c;
}

} // namespace

TEST_CASE("preedit Backspace deletes the last glyph, not the last keystroke") {
    // The old Linux shell popped one entry off the raw keystroke buffer and
    // replayed it, so "air" ("ải") lost the tone and showed "ai". Deleting by
    // glyph matches what the user sees and what Windows/macOS do.
    PreeditShell s(telexCfg());
    s.keys(U"air");
    CHECK(s.screen() == U"ải");
    CHECK(s.backspace());
    CHECK(s.screen() == U"ả");
    CHECK(s.preedit == U"ả");
}

TEST_CASE("the shortened syllable keeps composing") {
    PreeditShell s(telexCfg());
    s.keys(U"air");
    CHECK(s.screen() == U"ải");
    s.backspace();
    CHECK(s.screen() == U"ả");
    s.key(U'i');
    CHECK(s.screen() == U"ải"); // tone re-placed on the a, not "aỉ"
    s.key(U'r');                 // redundant hook: a no-op, not a stray coda
    CHECK(s.screen() == U"ải");
}

TEST_CASE("a horned diphthong survives delete-and-retype") {
    PreeditShell s(telexCfg());
    s.keys(U"dduwowcj");
    CHECK(s.screen() == U"được");
    s.backspace();
    CHECK(s.screen() == U"đượ"); // tone stays on the ơ
    s.key(U'c');
    CHECK(s.screen() == U"được");
    s.backspace();
    s.backspace();               // 2nd in a row: whole-word fix suppressed
    CHECK(s.screen() == U"đư");
}

TEST_CASE("Backspace with nothing composing is passed to the application") {
    PreeditShell s(telexCfg());
    s.keys(U"chao");
    s.wordBreak(U' ');
    CHECK(s.screen() == U"chao ");
    CHECK_FALSE(s.backspace()); // no composition: IBus returns FALSE
    CHECK(s.screen() == U"chao");
}

TEST_CASE("committed text is never touched while composing — whole-word fix on") {
    PreeditShell s(telexCfg());
    s.keys(U"xin");
    s.wordBreak(U' ');
    s.keys(U"air");
    CHECK(s.screen() == U"xin ải");
    CHECK(s.backspace());
    CHECK(s.screen() == U"xin ả"); // the 'n' and the space are intact
    CHECK(s.committed == U"xin ");
}

TEST_CASE("committed text is never touched while composing — whole-word fix off") {
    // This is the branch that made the naive port dangerous. With the fix off,
    // onBackspace() clears the buffer and returns swallow=false; a preedit shell
    // that forwarded that Backspace would lose the composition *and* eat the
    // character before it. onBackspacePreedit() commits the remaining glyphs
    // instead and always reports handled.
    PreeditShell s(telexCfg(/*fixWholeWord=*/false));
    s.keys(U"xin");
    s.wordBreak(U' ');
    s.keys(U"air");
    CHECK(s.screen() == U"xin ải");
    CHECK(s.backspace());          // must consume the key
    CHECK(s.screen() == U"xin ả"); // exactly one glyph gone
    CHECK(s.committed == U"xin ả");
    CHECK(s.preedit == U"");
}

TEST_CASE("repeated Backspace suppresses the whole-word fix, still without data loss") {
    PreeditShell s(telexCfg());
    s.keys(U"xin");
    s.wordBreak(U' ');
    s.keys(U"air");
    CHECK(s.screen() == U"xin ải");
    CHECK(s.backspace());          // 1st: fix on, reconstructs -> "ả"
    CHECK(s.screen() == U"xin ả");
    CHECK(s.backspace());          // 2nd in a row: fix suppressed
    CHECK(s.screen() == U"xin ");  // only the composition is gone
    CHECK(s.committed == U"xin ");
    // The fix stays off until the word breaks: eager ươ pairing no longer runs.
    s.keys(U"uwo");
    CHECK(s.screen() == U"xin ưo");
}

TEST_CASE("a word break re-arms the whole-word fix") {
    PreeditShell s(telexCfg());
    s.keys(U"air");
    s.backspace();
    s.backspace();
    CHECK(s.screen() == U"");
    s.wordBreak(U' ');
    s.keys(U"uwo");
    CHECK(s.screen() == U" ươ"); // paired again
}

TEST_CASE("deleting the only glyph empties the composition and consumes the key") {
    PreeditShell s(telexCfg());
    s.keys(U"xin");
    s.wordBreak(U' ');
    s.key(U'a');
    CHECK(s.screen() == U"xin a");
    CHECK(s.backspace());
    CHECK(s.screen() == U"xin ");
    CHECK(s.preedit == U"");
    CHECK(s.committed == U"xin ");
    // The next Backspace is no longer ours.
    CHECK_FALSE(s.backspace());
    CHECK(s.screen() == U"xin");
}

TEST_CASE("onBackspacePreedit reports handled for every non-empty composition") {
    for (bool fix : {true, false}) {
        for (const std::u32string& word :
             {std::u32string(U"a"), std::u32string(U"air"),
              std::u32string(U"dduwowcj"), std::u32string(U"override")}) {
            PreeditShell s(telexCfg(fix));
            s.keys(word);
            REQUIRE_FALSE(s.preedit.empty());
            // Every glyph must be deletable without ever handing the key back.
            while (!s.preedit.empty()) CHECK(s.backspace());
        }
    }
}

TEST_CASE("Backspace after Space does not try to restore on a preedit shell") {
    // Phase 6 restore-after-space repairs text the application already holds,
    // which a preedit shell cannot do without deleting surrounding text. The
    // cache must simply be dropped, never acted on.
    Config cfg = telexCfg();
    cfg.restoreAfterSpace = true;
    PreeditShell s(cfg);
    s.keys(U"chao");
    s.wordBreak(U' ');
    CHECK(s.screen() == U"chao ");
    CHECK_FALSE(s.backspace()); // plain deletion, no resurrection of "chao"
    CHECK(s.screen() == U"chao");
    CHECK(s.preedit == U"");
}
