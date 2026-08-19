// Tests for the shared heat-map arithmetic and file format
// (core/src/keycount.cpp). This is the part the Windows and macOS heat maps have
// in common — and the reason it lives in core is that the macOS shell cannot be
// compiled on a Windows dev machine, so this is the only way its numbers get
// covered at all.
#include "doctest.h"

#include "vietki/keycount.h"

#include <string>

using namespace vietki;

namespace {

// Windows virtual-key codes: 'A'=65, 'S'=83, VK_SPACE=32, VK_BACK=8.
KeyCounts sample() {
    KeyCounts c;
    c.counts[65] = 1200;
    c.counts[83] = 640;
    c.counts[32] = 3000;
    c.counts[8] = 90;
    return c;
}

const char* const kHeader = "; a header line\n; and another\n";

} // namespace

TEST_CASE("totals, busiest and busiest code") {
    KeyCounts c = sample();
    CHECK(c.total() == 1200 + 640 + 3000 + 90);
    CHECK(c.busiest() == 3000);
    CHECK(c.busiestCode() == 32);

    KeyCounts empty;
    CHECK(empty.total() == 0);
    CHECK(empty.busiest() == 0);
    CHECK(empty.busiestCode() == -1);
}

TEST_CASE("serialize then parse round trips") {
    const KeyCounts in = sample();
    const KeyCounts out =
        parseKeyCountFile(serializeKeyCountFile(in, "win-vk", kHeader), "win-vk");
    for (int i = 0; i < kKeyCodeSlots; ++i) CHECK(out.counts[i] == in.counts[i]);
}

TEST_CASE("output is deterministic and self-describing") {
    const std::string text = serializeKeyCountFile(sample(), "win-vk", kHeader);
    CHECK(text == serializeKeyCountFile(sample(), "win-vk", kHeader));
    CHECK(text.find("keymap=win-vk") != std::string::npos);
    CHECK(text.find("[BanPhim]") != std::string::npos);
    CHECK(text.compare(0, 2, "; ") == 0); // header comes through verbatim
    // Zero-count keys are not written, so the file stays small.
    CHECK(text.find("\n1=") == std::string::npos);
}

TEST_CASE("a header without a trailing newline still separates cleanly") {
    const std::string text = serializeKeyCountFile(sample(), "win-vk", "; one line");
    CHECK(text.find("; one line\n") != std::string::npos);
    CHECK(parseKeyCountFile(text, "win-vk").total() == sample().total());
}

TEST_CASE("an empty tally round trips to empty") {
    CHECK(parseKeyCountFile(serializeKeyCountFile(KeyCounts{}, "win-vk", kHeader),
                            "win-vk")
              .total() == 0);
    CHECK(parseKeyCountFile("", "win-vk").total() == 0);
    CHECK(parseKeyCountFile("; only a comment\n", "win-vk").total() == 0);
}

TEST_CASE("a file from another platform is discarded, not misread") {
    // The same numbers mean different keys on Windows and macOS. Reading one as
    // the other would draw a plausible-looking but wrong keyboard, so the data is
    // dropped instead.
    const std::string macFile =
        serializeKeyCountFile(sample(), "macos-vk", kHeader);
    CHECK(parseKeyCountFile(macFile, "win-vk").total() == 0);
    CHECK(parseKeyCountFile(macFile, "macos-vk").total() == sample().total());
}

TEST_CASE("a file with no keymap marker is accepted as ours") {
    // Forward compatibility the other way: a tally written before the marker
    // existed should still load.
    CHECK(parseKeyCountFile("[BanPhim]\n65=7\n", "win-vk").counts[65] == 7);
}

TEST_CASE("junk lines are skipped") {
    const std::string text =
        "keymap=win-vk\n"
        "[BanPhim]\n"
        "65=100\n"
        "not-a-number=5\n"
        "83=notanumber\n"
        "no-equals\n"
        "999=12\n" // out of range
        "-3=12\n"  // out of range
        "70=0\n"   // zero is not stored
        "71=-5\n"; // negative is not stored
    const KeyCounts c = parseKeyCountFile(text, "win-vk");
    CHECK(c.counts[65] == 100);
    CHECK(c.counts[83] == 0);
    CHECK(c.counts[70] == 0);
    CHECK(c.counts[71] == 0);
    CHECK(c.total() == 100);
}

TEST_CASE("counts outside the [BanPhim] section are ignored") {
    CHECK(parseKeyCountFile("keymap=win-vk\n65=100\n", "win-vk").total() == 0);
    CHECK(parseKeyCountFile("[Khac]\n65=100\n", "win-vk").total() == 0);
}

TEST_CASE("CRLF and a BOM are tolerated") {
    const KeyCounts c = parseKeyCountFile("\xEF\xBB\xBF" "keymap=win-vk\r\n"
                                          "[BanPhim]\r\n65=42\r\n",
                                          "win-vk");
    CHECK(c.counts[65] == 42);
}

TEST_CASE("intensity is 0 for untouched, 1 for the busiest, monotonic between") {
    CHECK(keyIntensity(0, 100) == 0.0);
    CHECK(keyIntensity(100, 100) == 1.0);
    CHECK(keyIntensity(5, 0) == 0.0); // no busiest yet: nothing to scale against
    CHECK(keyIntensity(1, 1) == 1.0);

    const double a = keyIntensity(10, 1000);
    const double b = keyIntensity(100, 1000);
    CHECK(a > 0.0);
    CHECK(a < b);
    CHECK(b < 1.0);
}

TEST_CASE("the log scale keeps quiet keys visible where a linear one would not") {
    // A key pressed 1% as often as the busiest should still land well above the
    // floor — that is the whole point of not using a linear ramp.
    const double t = keyIntensity(100, 10000);
    CHECK(t > 0.4);
    CHECK(t < 0.9);
}

TEST_CASE("colour ramp: untouched is neutral, busiest is deep green, labels stay legible") {
    const HeatColor none = heatColorFor(0.0);
    CHECK(none.r == 244);
    CHECK_FALSE(none.dark); // light fill, so a dark label
    const HeatColor hot = heatColorFor(1.0);
    CHECK(hot.g > hot.r); // green is the dominant channel, not red
    CHECK(hot.g > hot.b);
    CHECK(hot.dark); // dark fill, so a white label
    // The quiet end of the ramp is a pale tint of the same hue, so the whole board
    // reads as one scale rather than two unrelated colours.
    const HeatColor faint = heatColorFor(0.01);
    CHECK(faint.g > faint.r);
    CHECK_FALSE(faint.dark);
    // Out-of-range input is clamped rather than producing nonsense channels.
    for (double t : {-1.0, 2.0}) {
        const HeatColor c = heatColorFor(t);
        CHECK(c.r >= 0);
        CHECK(c.r <= 255);
        CHECK(c.g >= 0);
        CHECK(c.g <= 255);
        CHECK(c.b >= 0);
        CHECK(c.b <= 255);
    }
}
