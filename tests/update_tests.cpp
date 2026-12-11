// Tests for the shared update logic: version comparison, parsing a GitHub
// release payload, and choosing which published file a given build should take.
//
// The asset picker is the part worth the most coverage: it is the only thing
// standing between "there is an update" and handing a macOS disk image to a
// Windows machine, and it runs against file names a human typed when uploading.
#include "doctest.h"
#include "vietki/update.h"

using namespace vietki::update;

namespace {

Asset asset(const char* name) {
    Asset a;
    a.name = name;
    a.url = std::string("https://github.test/") + name;
    return a;
}

Release releaseWith(std::vector<const char*> names) {
    Release r;
    r.valid = true;
    r.tag = "v0.6.3";
    r.version = parseVersion(r.tag);
    for (const char* n : names) r.assets.push_back(asset(n));
    return r;
}

Target windowsTarget(Arch arch = Arch::X64) {
    Target t;
    t.os = Os::Windows;
    t.arch = arch;
    return t;
}

Target macTarget(Arch arch = Arch::Arm64) {
    Target t;
    t.os = Os::MacOS;
    t.arch = arch;
    return t;
}

Target ubuntuTarget(const char* codename) {
    Target t;
    t.os = Os::Linux;
    t.arch = Arch::X64;
    t.distroId = "ubuntu";
    t.distroCodename = codename;
    return t;
}

// The name of the picked asset, or "" when nothing fits.
std::string picked(const Release& r, const Target& t) {
    int i = pickAsset(r, t);
    return i < 0 ? std::string() : r.assets[(size_t)i].name;
}

} // namespace

TEST_CASE("parseVersion accepts the shapes a tag can arrive in") {
    CHECK(parseVersion("0.6.2").major == 0);
    CHECK(parseVersion("0.6.2").minor == 6);
    CHECK(parseVersion("0.6.2").patch == 2);
    CHECK(parseVersion("v0.6.2").patch == 2);
    CHECK(parseVersion("V1.0").minor == 0);
    CHECK(parseVersion("V1.0").major == 1);

    // The Windows resource carries a fourth field that means nothing here.
    Version four = parseVersion("0.6.2.0");
    CHECK(four.valid);
    CHECK(four.patch == 2);
    CHECK(four.pre.empty());

    Version pre = parseVersion("0.7.0-beta.1");
    CHECK(pre.valid);
    CHECK(pre.minor == 7);
    CHECK(pre.pre == "beta.1");

    // Build metadata is not part of precedence, so it is dropped.
    CHECK(parseVersion("0.7.0-rc.1+abc123").pre == "rc.1");

    CHECK_FALSE(parseVersion("").valid);
    CHECK_FALSE(parseVersion("nightly").valid);
    CHECK_FALSE(parseVersion("v").valid);
}

TEST_CASE("compareVersions orders numerically, not lexically") {
    CHECK(compareVersions(parseVersion("0.6.10"), parseVersion("0.6.9")) > 0);
    CHECK(compareVersions(parseVersion("0.7.0"), parseVersion("0.6.99")) > 0);
    CHECK(compareVersions(parseVersion("1.0.0"), parseVersion("0.99.99")) > 0);
    CHECK(compareVersions(parseVersion("0.6.2"), parseVersion("0.6.2")) == 0);
    CHECK(compareVersions(parseVersion("0.6.2"), parseVersion("v0.6.2.0")) == 0);
    // A prerelease sorts below the release it leads up to.
    CHECK(compareVersions(parseVersion("0.7.0-beta.1"), parseVersion("0.7.0")) < 0);
    CHECK(compareVersions(parseVersion("0.7.0-beta.2"),
                          parseVersion("0.7.0-beta.1")) > 0);
}

TEST_CASE("parseReleaseJson reads the fields the updater needs") {
    const std::string json = R"({
        "tag_name": "v0.6.3",
        "name": "VietKi 0.6.3",
        "draft": false,
        "prerelease": false,
        "html_url": "https://github.com/owner/repo/releases/tag/v0.6.3",
        "body": "Sửa lỗi \"tag_name\" và việc khác.\nDòng hai.",
        "assets": [
            {
                "name": "VietKi-0.6.3-win-x64.exe",
                "size": 1482304,
                "digest": "sha256:abc123",
                "browser_download_url": "https://github.test/win.exe"
            },
            {
                "name": "VietKi-0.6.3.dmg",
                "size": 3000000,
                "browser_download_url": "https://github.test/mac.dmg"
            }
        ]
    })";

    Release r = parseReleaseJson(json);
    REQUIRE(r.valid);
    CHECK(r.tag == "v0.6.3");
    CHECK(r.title == "VietKi 0.6.3");
    CHECK(r.version.patch == 3);
    CHECK_FALSE(r.draft);
    CHECK_FALSE(r.prerelease);
    CHECK(r.pageUrl == "https://github.com/owner/repo/releases/tag/v0.6.3");
    // \uXXXX escapes come back as UTF-8, and an embedded quote does not end the
    // string early — the two reasons this is a parser and not a string search.
    CHECK(r.notes == "Sửa lỗi \"tag_name\" và việc khác.\nDòng hai.");
    REQUIRE(r.assets.size() == 2);
    CHECK(r.assets[0].size == 1482304);
    CHECK(r.assets[0].digest == "sha256:abc123");
    CHECK(r.assets[1].digest.empty());
}

TEST_CASE("parseReleaseJson rejects what is not a usable release") {
    CHECK_FALSE(parseReleaseJson("").valid);
    CHECK_FALSE(parseReleaseJson("not json").valid);
    CHECK_FALSE(parseReleaseJson("[1,2,3]").valid);
    // The API's 404 body is well-formed JSON with no release in it.
    CHECK_FALSE(parseReleaseJson(R"({"message":"Not Found"})").valid);
    // Truncated payloads (a dropped connection) must not parse as valid.
    CHECK_FALSE(parseReleaseJson(R"({"tag_name": "v0.6.3", "assets": [{)").valid);
    // A release whose tag has no number in it anywhere cannot be compared.
    CHECK_FALSE(parseReleaseJson(R"({"tag_name":"nightly","name":"nightly"})").valid);
    // ...but a non-numeric tag with the number in the title still works.
    CHECK(parseReleaseJson(R"({"tag_name":"latest","name":"VietKi 0.6.3"})").valid);
}

TEST_CASE("parseReleaseJson keeps a release body with a nested JSON quote intact") {
    // A release note that pastes a config snippet used to be able to steal the
    // match from the real field when this was a string search.
    const std::string json =
        R"({"body":"vi du: {\"tag_name\": \"v9.9.9\"}","tag_name":"v0.6.3"})";
    Release r = parseReleaseJson(json);
    REQUIRE(r.valid);
    CHECK(r.tag == "v0.6.3");
    CHECK(r.version.patch == 3);
}

TEST_CASE("pickAsset gives Windows the executable, never another platform's file") {
    Release r = releaseWith({"VietKi-0.6.3.dmg", "ibus-vietki_0.6.3_amd64.deb",
                             "VietKi-0.6.3-win-x64.exe",
                             "VietKi-0.6.3-win-x64.exe.sha256"});
    CHECK(picked(r, windowsTarget()) == "VietKi-0.6.3-win-x64.exe");
    CHECK(picked(r, macTarget()) == "VietKi-0.6.3.dmg");
    CHECK(picked(r, ubuntuTarget("noble")) == "ibus-vietki_0.6.3_amd64.deb");
}

TEST_CASE("pickAsset handles the naming VietKi releases actually use") {
    // Verbatim asset names from the 0.6.0 and 0.6.1 releases. The picker has to
    // work against what is already published, not against a convention invented
    // afterwards, so these stay as a regression guard.
    Release r = releaseWith({"Vietki-0.6.1-amd64.deb", "VietKi-0.6.1-windows-x64.zip",
                             "VietKi-0.6.1.dmg"});
    CHECK(picked(r, windowsTarget()) == "VietKi-0.6.1-windows-x64.zip");
    CHECK(picked(r, macTarget()) == "VietKi-0.6.1.dmg");
    CHECK(picked(r, ubuntuTarget("noble")) == "Vietki-0.6.1-amd64.deb");

    Release older = releaseWith({"ibus-vietki_0.6.0_amd64.deb",
                                 "VietKi-0.6.0-windows-x64.zip", "VietKi-0.6.dmg"});
    CHECK(picked(older, windowsTarget()) == "VietKi-0.6.0-windows-x64.zip");
    CHECK(picked(older, macTarget()) == "VietKi-0.6.dmg");
    CHECK(picked(older, ubuntuTarget("jammy")) == "ibus-vietki_0.6.0_amd64.deb");
}

TEST_CASE("pickAsset prefers the in-place swappable file on Windows") {
    // Both are usable; the bare .exe is the one that can replace the running
    // binary without unpacking, so it wins.
    Release r = releaseWith({"VietKi-0.6.3-win-x64.zip", "VietKi-0.6.3-win-x64.exe"});
    CHECK(picked(r, windowsTarget()) == "VietKi-0.6.3-win-x64.exe");

    Release zipOnly = releaseWith({"VietKi-0.6.3-win-x64.zip"});
    CHECK(picked(zipOnly, windowsTarget()) == "VietKi-0.6.3-win-x64.zip");
}

TEST_CASE("pickAsset does not confuse darwin with win") {
    // "darwin-x64.zip" contains the substring "win"; matching by token is what
    // keeps a macOS archive away from a Windows machine.
    Release r = releaseWith({"VietKi-0.6.3-darwin-x64.zip"});
    CHECK(picked(r, windowsTarget()).empty());
    CHECK(picked(r, macTarget(Arch::X64)) == "VietKi-0.6.3-darwin-x64.zip");
}

TEST_CASE("pickAsset refuses an unlabelled archive") {
    // A .zip with no platform in its name could be for anyone; guessing wrong
    // means swapping the running binary for something that cannot start.
    Release r = releaseWith({"VietKi-0.6.3.zip"});
    CHECK(picked(r, windowsTarget()).empty());
    CHECK(picked(r, macTarget()).empty());
}

TEST_CASE("pickAsset matches architecture, allowing x64 on ARM but not the reverse") {
    Release both = releaseWith({"VietKi-0.6.3-win-arm64.exe", "VietKi-0.6.3-win-x64.exe"});
    CHECK(picked(both, windowsTarget(Arch::X64)) == "VietKi-0.6.3-win-x64.exe");
    CHECK(picked(both, windowsTarget(Arch::Arm64)) == "VietKi-0.6.3-win-arm64.exe");

    // An ARM machine runs the x64 build under emulation rather than nothing.
    Release x64Only = releaseWith({"VietKi-0.6.3-win-x64.exe"});
    CHECK(picked(x64Only, windowsTarget(Arch::Arm64)) == "VietKi-0.6.3-win-x64.exe");

    // An x64 machine cannot run an ARM build at all.
    Release armOnly = releaseWith({"VietKi-0.6.3-win-arm64.exe"});
    CHECK(picked(armOnly, windowsTarget(Arch::X64)).empty());

    // 32-bit has never been shipped; if one ever appears it is not ours to take.
    Release x86 = releaseWith({"VietKi-0.6.3-win32.exe"});
    CHECK(picked(x86, windowsTarget(Arch::X64)).empty());

    // x86_64 and amd64 are the same thing spelled differently.
    CHECK(picked(releaseWith({"VietKi-0.6.3-windows-x86_64.zip"}), windowsTarget()) ==
          "VietKi-0.6.3-windows-x86_64.zip");
    CHECK(picked(releaseWith({"VietKi-0.6.3-win-amd64.exe"}), windowsTarget()) ==
          "VietKi-0.6.3-win-amd64.exe");
}

TEST_CASE("pickAsset treats a universal macOS build as fitting either Mac") {
    Release r = releaseWith({"VietKi-0.6.3-macos-universal.zip"});
    CHECK(picked(r, macTarget(Arch::Arm64)) == "VietKi-0.6.3-macos-universal.zip");
    CHECK(picked(r, macTarget(Arch::X64)) == "VietKi-0.6.3-macos-universal.zip");

    // With per-architecture builds present, the exact one wins.
    Release split = releaseWith({"VietKi-0.6.3-mac-x64.zip", "VietKi-0.6.3-mac-arm64.zip"});
    CHECK(picked(split, macTarget(Arch::Arm64)) == "VietKi-0.6.3-mac-arm64.zip");
    CHECK(picked(split, macTarget(Arch::X64)) == "VietKi-0.6.3-mac-x64.zip");
}

TEST_CASE("pickAsset picks the .deb built for this Ubuntu release") {
    // The whole reason the Linux target carries a codename: a 24.04 package is
    // not a 22.04 package, and installing the wrong one fails on library
    // versions rather than politely declining.
    Release r = releaseWith({"ibus-vietki_0.6.3_amd64_jammy.deb",
                             "ibus-vietki_0.6.3_amd64_noble.deb"});
    CHECK(picked(r, ubuntuTarget("noble")) == "ibus-vietki_0.6.3_amd64_noble.deb");
    CHECK(picked(r, ubuntuTarget("jammy")) == "ibus-vietki_0.6.3_amd64_jammy.deb");

    // An unknown release still gets a package rather than nothing; a generic
    // build is the best available guess.
    CHECK(picked(r, ubuntuTarget("plucky")).empty() == false);
}

TEST_CASE("pickAsset keeps rpm and deb on their own distros") {
    Release r = releaseWith({"ibus-vietki-0.6.3.x86_64.rpm", "ibus-vietki_0.6.3_amd64.deb"});
    CHECK(picked(r, ubuntuTarget("noble")) == "ibus-vietki_0.6.3_amd64.deb");

    Target fedora;
    fedora.os = Os::Linux;
    fedora.arch = Arch::X64;
    fedora.distroId = "fedora";
    CHECK(picked(r, fedora) == "ibus-vietki-0.6.3.x86_64.rpm");
}

TEST_CASE("pickAsset returns nothing when the release has no file for this build") {
    Release r = releaseWith({"VietKi-0.6.3-win-x64.exe"});
    CHECK(picked(r, macTarget()).empty());
    CHECK(picked(r, ubuntuTarget("noble")).empty());
    CHECK(picked(releaseWith({}), windowsTarget()).empty());
    // Checksums and signatures are not installable files.
    CHECK(picked(releaseWith({"SHA256SUMS.txt", "VietKi.exe.asc"}), windowsTarget())
              .empty());
}

TEST_CASE("shouldOffer only offers a newer, final, unskipped release") {
    Release r = releaseWith({"VietKi-0.6.3-win-x64.exe"});
    const Version current = parseVersion("0.6.2");

    CHECK(shouldOffer(r, current, ""));
    CHECK_FALSE(shouldOffer(r, parseVersion("0.6.3"), ""));
    CHECK_FALSE(shouldOffer(r, parseVersion("0.7.0"), ""));
    CHECK_FALSE(shouldOffer(r, current, "v0.6.3"));   // the user skipped this one
    CHECK(shouldOffer(r, current, "v0.6.1"));         // a stale skip does not stick

    Release pre = r;
    pre.prerelease = true;
    CHECK_FALSE(shouldOffer(pre, current, ""));

    Release draft = r;
    draft.draft = true;
    CHECK_FALSE(shouldOffer(draft, current, ""));

    Release broken;
    CHECK_FALSE(shouldOffer(broken, current, ""));
    // An unreadable local version must not trigger an "update" to anything.
    CHECK_FALSE(shouldOffer(r, parseVersion("unknown"), ""));
}
