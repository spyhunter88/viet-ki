// Tests for the "gõ tắt" table and its file format (core/src/macro.cpp).
// Expansion inside the engine is covered separately in engine_macro_tests.cpp.
#include "doctest.h"

#include "vietki/macro.h"

using namespace vietki;

TEST_CASE("UTF-8 round trip covers ASCII, Vietnamese and astral planes") {
    for (const std::u32string& s :
         {std::u32string(U""), std::u32string(U"vk"),
          std::u32string(U"vũ khí"), std::u32string(U"Được đấy!"),
          std::u32string(U"ĐƯỜNG"), std::u32string(U"a\U0001F600b")}) {
        CHECK(utf8Decode(utf8Encode(s)) == s);
    }
}

TEST_CASE("UTF-8 decoding of known byte sequences") {
    CHECK(utf8Decode("vk") == U"vk");
    CHECK(utf8Decode("\xC4\x91") == U"đ");             // U+0111
    CHECK(utf8Decode("\xE1\xBB\x87") == U"ệ");         // U+1EC7
    CHECK(utf8Encode(U"đ") == "\xC4\x91");
    CHECK(utf8Encode(U"ệ") == "\xE1\xBB\x87");
}

TEST_CASE("malformed UTF-8 is skipped, not fatal") {
    // Note the split literals: a hex escape would otherwise swallow the 'b'.
    CHECK(utf8Decode("a\xFF" "b") == U"ab");        // invalid lead byte
    CHECK(utf8Decode("a\x80\x80" "b") == U"ab");    // stray continuation bytes
    CHECK(utf8Decode("a\xC4") == U"a");         // truncated sequence at the end
    CHECK(utf8Decode("a\xC4z") == U"az");       // truncated sequence mid-string
}

TEST_CASE("case folding knows the Vietnamese letters") {
    CHECK(macroToLower(U'Đ') == U'đ');
    CHECK(macroToUpper(U'đ') == U'Đ');
    CHECK(macroToLower(U'Ế') == U'ế');
    CHECK(macroToUpper(U'ự') == U'Ự');
    CHECK(macroToUpper(U'ẳ') == U'Ẳ');
    CHECK(macroToLower(U'A') == U'a');
    CHECK(macroToUpper(U'z') == U'Z');
    // Uncased characters are returned unchanged.
    CHECK(macroToUpper(U'7') == U'7');
    CHECK(macroToLower(U'!') == U'!');
}

TEST_CASE("applyMacroCase projects the typed casing onto the value") {
    const std::u32string v = U"vũ khí";
    CHECK(applyMacroCase(U"vk", v) == U"vũ khí");
    CHECK(applyMacroCase(U"Vk", v) == U"Vũ khí");
    CHECK(applyMacroCase(U"VK", v) == U"VŨ KHÍ");
    // Mixed with a lower-case first letter stays as written.
    CHECK(applyMacroCase(U"vK", v) == U"vũ khí");
}

TEST_CASE("applyMacroCase needs two cased letters to shout") {
    // A single capital is sentence case, never all-caps.
    CHECK(applyMacroCase(U"V", U"vũ khí") == U"Vũ khí");
    // Digits do not count towards the all-caps rule.
    CHECK(applyMacroCase(U"K9", U"kênh chín") == U"Kênh chín");
}

TEST_CASE("applyMacroCase capitalises the first cased character of the value") {
    CHECK(applyMacroCase(U"Dc", U"đúng chứ") == U"Đúng chứ");
    CHECK(applyMacroCase(U"Sm", U"...sao mà") == U"...Sao mà");
    CHECK(applyMacroCase(U"N1", U"123 nhé") == U"123 Nhé");
}

TEST_CASE("applyMacroCase upper-cases Vietnamese glyphs in the all-caps path") {
    CHECK(applyMacroCase(U"DC", U"được") == U"ĐƯỢC");
    CHECK(applyMacroCase(U"NT", U"như thế nào") == U"NHƯ THẾ NÀO");
}

TEST_CASE("table lookup is case-insensitive") {
    MacroTable t;
    REQUIRE(t.add(U"VK", U"vũ khí"));
    REQUIRE(t.find(U"vk") != nullptr);
    CHECK(*t.find(U"vk") == U"vũ khí");
    CHECK(t.find(U"Vk") != nullptr);
    CHECK(t.find(U"VK") != nullptr);
    CHECK(t.find(U"vkx") == nullptr);
    CHECK(t.find(U"") == nullptr);
}

TEST_CASE("table lookup folds Vietnamese keys") {
    MacroTable t;
    REQUIRE(t.add(U"Đc", U"được"));
    CHECK(t.find(U"đc") != nullptr);
    CHECK(t.find(U"ĐC") != nullptr);
}

TEST_CASE("table rejects entries that could never match") {
    MacroTable t;
    CHECK_FALSE(t.add(U"", U"gì đó"));
    CHECK_FALSE(t.add(U"vk", U""));
    CHECK_FALSE(t.add(U"v k", U"vũ khí")); // a key with a space cannot match
    CHECK_FALSE(t.add(U"v\tk", U"vũ khí"));
    CHECK(t.empty());
}

TEST_CASE("table add replaces, remove deletes") {
    MacroTable t;
    t.add(U"vk", U"vũ khí");
    t.add(U"vk", U"vũ khí hạng nặng");
    CHECK(t.size() == 1);
    CHECK(*t.find(U"vk") == U"vũ khí hạng nặng");
    CHECK(t.remove(U"VK"));      // case-insensitive removal
    CHECK(t.empty());
    CHECK_FALSE(t.remove(U"vk"));
}

TEST_CASE("parsing a macro file") {
    const std::string text =
        "# a comment\n"
        "; another comment\n"
        "\n"
        "vk=v\xC5\xA9 kh\xC3\xAD\n"        // vk=vũ khí
        "  ntn  =  nh\xC6\xB0 th\xE1\xBA\xBF n\xC3\xA0o  \n" // trimmed both sides
        "no-equals-sign\n"
        "=orphan value\n"
        "orphan-key=\n";
    MacroTable t = parseMacroFile(text);
    CHECK(t.size() == 2);
    REQUIRE(t.find(U"vk") != nullptr);
    CHECK(*t.find(U"vk") == U"vũ khí");
    REQUIRE(t.find(U"ntn") != nullptr);
    CHECK(*t.find(U"ntn") == U"như thế nào");
}

TEST_CASE("parsing tolerates CRLF, a BOM and a missing final newline") {
    MacroTable t = parseMacroFile("\xEF\xBB\xBF" "vk=vu khi\r\nntn=nhu the nao");
    CHECK(t.size() == 2);
    REQUIRE(t.find(U"vk") != nullptr);
    CHECK(*t.find(U"vk") == U"vu khi");   // no stray CR at the end of the value
    REQUIRE(t.find(U"ntn") != nullptr);
    CHECK(*t.find(U"ntn") == U"nhu the nao");
}

TEST_CASE("a value may contain '=' and other punctuation") {
    MacroTable t = parseMacroFile("eq=a = b\n");
    REQUIRE(t.find(U"eq") != nullptr);
    CHECK(*t.find(U"eq") == U"a = b");
}

TEST_CASE("a later duplicate key wins") {
    MacroTable t = parseMacroFile("vk=one\nVK=two\n");
    CHECK(t.size() == 1);
    CHECK(*t.find(U"vk") == U"two");
}

TEST_CASE("an empty file gives an empty table") {
    CHECK(parseMacroFile("").empty());
    CHECK(parseMacroFile("# only comments\n\n;and blanks\n").empty());
}

TEST_CASE("serialize then parse round trips, and output is deterministic") {
    MacroTable t;
    t.add(U"vk", U"vũ khí");
    t.add(U"đc", U"được");
    t.add(U"ntn", U"như thế nào");
    t.add(U"VietKi", U"VietKi — bộ gõ tiếng Việt");

    const std::string text = serializeMacroFile(t);
    MacroTable back = parseMacroFile(text);
    CHECK(back.size() == t.size());
    for (const auto& kv : t.entries()) {
        REQUIRE(back.find(kv.first) != nullptr);
        CHECK(*back.find(kv.first) == kv.second);
    }
    // Same content must always produce the same bytes, so a settings save does
    // not churn the file.
    CHECK(serializeMacroFile(back) == text);
}

TEST_CASE("serialized file keys are lower-cased and the header is a comment") {
    MacroTable t;
    t.add(U"VietKi", U"xin chào");
    const std::string text = serializeMacroFile(t);
    CHECK(text.find("vietki=") != std::string::npos);
    CHECK(text.find("VietKi=") == std::string::npos);
    CHECK(text[0] == '#');
}
