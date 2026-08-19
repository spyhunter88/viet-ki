// Tests for the Linux shell's config.ini format (linux/src/config_ini.cpp).
//
// The regression that motivates most of these: saveCoreConfig() used to write
// only 4 of the 7 Config fields while loadCoreConfig() read 6, so toggling
// Telex/VNI from the IBus panel silently erased lockWordAfterCancel and
// restoreAfterSpace. The round-trip cases below pin the two halves together.
#include "doctest.h"

#include "config_ini.h"

using namespace vietki;
using vietki::linuxcfg::parseConfigIni;
using vietki::linuxcfg::serializeConfigIni;

TEST_CASE("defaults when the file is empty or absent") {
    Config d;
    Config c = parseConfigIni("");
    CHECK(c.method == d.method);
    CHECK(c.tone == d.tone);
    CHECK(c.enabled == d.enabled);
    CHECK(c.spellCheck == d.spellCheck);
    CHECK(c.lockWordAfterCancel == d.lockWordAfterCancel);
    CHECK(c.restoreAfterSpace == d.restoreAfterSpace);
    CHECK(c.fixWholeWord == d.fixWholeWord);
}

TEST_CASE("every field parses") {
    const std::string text =
        "[General]\n"
        "method=VNI\n"
        "tone=Old\n"
        "spellCheck=false\n"
        "enabled=false\n"
        "lockWordAfterCancel=false\n"
        "restoreAfterSpace=false\n"
        "fixWholeWord=false\n";
    Config c = parseConfigIni(text);
    CHECK(c.method == Method::VNI);
    CHECK(c.tone == TonePlacement::Old);
    CHECK(c.spellCheck == false);
    CHECK(c.enabled == false);
    CHECK(c.lockWordAfterCancel == false);
    CHECK(c.restoreAfterSpace == false);
    CHECK(c.fixWholeWord == false);
}

TEST_CASE("fixWholeWord is readable — it used to be write-only-by-default") {
    CHECK(parseConfigIni("[General]\nfixWholeWord=false\n").fixWholeWord == false);
    CHECK(parseConfigIni("[General]\nfix_whole_word=false\n").fixWholeWord == false);
    CHECK(parseConfigIni("[General]\nfixWholeWord=true\n").fixWholeWord == true);
}

TEST_CASE("macroEnabled is readable — it used to be write-only-by-default too") {
    // Same class of bug as fixWholeWord: the key existed in Config but the Linux
    // parser ignored it, so "gõ tắt" could not be turned off from the file.
    CHECK(parseConfigIni("[General]\nmacroEnabled=false\n").macroEnabled == false);
    CHECK(parseConfigIni("[General]\nmacro_enabled=false\n").macroEnabled == false);
    CHECK(parseConfigIni("[General]\nmacroEnabled=true\n").macroEnabled == true);
    CHECK(parseConfigIni("").macroEnabled == true); // default
}

TEST_CASE("every key that can be read is also written") {
    // The bug this whole pairing guards against: a key the parser understands but
    // the writer omits gets erased the next time a panel toggle saves the file.
    // fixWholeWord and macroEnabled were both broken exactly that way.
    const std::string text = serializeConfigIni(Config{});
    for (const char* key : {"method", "tone", "spellCheck", "enabled",
                            "lockWordAfterCancel", "restoreAfterSpace",
                            "fixWholeWord", "macroEnabled"}) {
        CHECK_MESSAGE(text.find(std::string(key) + "=") != std::string::npos,
                      "missing key in serialized output: ", key);
    }
}

TEST_CASE("serialize then parse preserves every field") {
    // Flip every field away from its default so a dropped key cannot pass by
    // accidentally matching the default value.
    Config in;
    in.method = Method::VNI;
    in.tone = TonePlacement::Old;
    in.enabled = false;
    in.spellCheck = false;
    in.lockWordAfterCancel = false;
    in.restoreAfterSpace = false;
    in.fixWholeWord = false;
    in.macroEnabled = false;

    Config out = parseConfigIni(serializeConfigIni(in));
    CHECK(out.macroEnabled == in.macroEnabled);
    CHECK(out.method == in.method);
    CHECK(out.tone == in.tone);
    CHECK(out.enabled == in.enabled);
    CHECK(out.spellCheck == in.spellCheck);
    CHECK(out.lockWordAfterCancel == in.lockWordAfterCancel);
    CHECK(out.restoreAfterSpace == in.restoreAfterSpace);
    CHECK(out.fixWholeWord == in.fixWholeWord);
}

TEST_CASE("round trip is stable for the all-true side too") {
    Config in; // defaults: Telex, Modern, everything on
    Config out = parseConfigIni(serializeConfigIni(in));
    CHECK(out.method == in.method);
    CHECK(out.tone == in.tone);
    CHECK(out.enabled == in.enabled);
    CHECK(out.spellCheck == in.spellCheck);
    CHECK(out.lockWordAfterCancel == in.lockWordAfterCancel);
    CHECK(out.restoreAfterSpace == in.restoreAfterSpace);
    CHECK(out.fixWholeWord == in.fixWholeWord);
    // Serializing a parsed file must be a fixed point, otherwise repeated
    // panel toggles would keep churning the file.
    CHECK(serializeConfigIni(out) == serializeConfigIni(in));
}

TEST_CASE("methods and tone placement round trip individually") {
    for (Method m : {Method::Telex, Method::VNI, Method::VIQR}) {
        Config in;
        in.method = m;
        CHECK(parseConfigIni(serializeConfigIni(in)).method == m);
    }
    for (TonePlacement t : {TonePlacement::Modern, TonePlacement::Old}) {
        Config in;
        in.tone = t;
        CHECK(parseConfigIni(serializeConfigIni(in)).tone == t);
    }
}

TEST_CASE("boolean spellings") {
    CHECK(parseConfigIni("[General]\nenabled=0\n").enabled == false);
    CHECK(parseConfigIni("[General]\nenabled=no\n").enabled == false);
    CHECK(parseConfigIni("[General]\nenabled=OFF\n").enabled == false);
    CHECK(parseConfigIni("[General]\nenabled=1\n").enabled == true);
    CHECK(parseConfigIni("[General]\nenabled=Yes\n").enabled == true);
    CHECK(parseConfigIni("[General]\nenabled=TRUE\n").enabled == true);
    // Unparseable values keep the default rather than silently meaning false.
    CHECK(parseConfigIni("[General]\nenabled=maybe\n").enabled == true);
}

TEST_CASE("keys are case-insensitive and whitespace-tolerant") {
    Config c = parseConfigIni("[general]\n  METHOD  =  vni  \n\tTONE\t=\tOLD\t\n");
    CHECK(c.method == Method::VNI);
    CHECK(c.tone == TonePlacement::Old);
}

TEST_CASE("legacy section names still load") {
    CHECK(parseConfigIni("[Caidat]\nmethod=VNI\n").method == Method::VNI);
    CHECK(parseConfigIni("[Settings]\nmethod=VNI\n").method == Method::VNI);
}

TEST_CASE("keys outside a general section are ignored") {
    // A config.ini copied over from Windows carries app lists whose keys must
    // not leak into the typing options.
    const std::string text =
        "[AppLoaiTru]\n"
        "method=VNI\n"
        "[UngDungGame]\n"
        "enabled=false\n";
    Config c = parseConfigIni(text);
    CHECK(c.method == Method::Telex);
    CHECK(c.enabled == true);
}

TEST_CASE("keys before any section header are ignored") {
    CHECK(parseConfigIni("method=VNI\n").method == Method::Telex);
}

TEST_CASE("comments, blank lines and junk are skipped") {
    const std::string text =
        "; a comment\n"
        "\n"
        "# another\n"
        "[General]\n"
        "no-equals-sign-here\n"
        "method=VNI ; inline comment\n"
        "tone=\"Old\"\n"
        "\n";
    Config c = parseConfigIni(text);
    CHECK(c.method == Method::VNI);
    CHECK(c.tone == TonePlacement::Old);
}

TEST_CASE("CRLF line endings") {
    Config c = parseConfigIni("[General]\r\nmethod=VNI\r\ntone=Old\r\n");
    CHECK(c.method == Method::VNI);
    CHECK(c.tone == TonePlacement::Old);
}

TEST_CASE("a UTF-8 BOM does not swallow the first section") {
    Config c = parseConfigIni("\xEF\xBB\xBF[General]\nmethod=VNI\n");
    CHECK(c.method == Method::VNI);
}

TEST_CASE("a later duplicate key wins") {
    CHECK(parseConfigIni("[General]\nmethod=VNI\nmethod=Telex\n").method ==
          Method::Telex);
}

TEST_CASE("an unknown method falls back to Telex") {
    CHECK(parseConfigIni("[General]\nmethod=Bogus\n").method == Method::Telex);
}

TEST_CASE("serialized output documents itself and is re-readable as comments") {
    const std::string text = serializeConfigIni(Config{});
    CHECK(text.find("[General]") != std::string::npos);
    CHECK(text.find("fixWholeWord=") != std::string::npos);
    CHECK(text.find("lockWordAfterCancel=") != std::string::npos);
    CHECK(text.find("restoreAfterSpace=") != std::string::npos);
    CHECK(text[0] == ';'); // starts with the explanatory header
}
