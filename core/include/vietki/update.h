// Update checking: the parts of it that are the same on every platform.
//
// Fetching bytes, writing files and swapping a running binary are inherently
// per-platform (WinHTTP + MoveFileEx on Windows, NSURLSession on macOS), but
// deciding *whether* a published release is newer, and *which* of its files this
// particular build should take, are not. Keeping that decision here means it is
// unit-tested once instead of re-implemented per shell — the same reason
// keycount.h exists.
//
// Nothing here touches the network, the filesystem or any OS header; callers own
// the transport and hand the raw response body to parseReleaseJson().
#pragma once

#include <string>
#include <vector>

namespace vietki::update {

// The repository the check reads, as "owner/repo". This is the only
// deployment-specific value in the whole update path — every URL is derived from
// it — so it lives next to the code that uses it rather than in three shells.
inline constexpr char kGithubRepo[] = "spyhunter88/viet-ki";

// GitHub REST endpoint for the newest published release (skips drafts, but can
// still return a prerelease, which shouldOffer() then filters out).
std::string latestReleaseUrl();
// The human-facing releases page, used when there is nothing this build can
// install by itself and the user has to download by hand.
std::string releasesPageUrl();
// The project page, for the "GitHub" button in the settings window.
std::string repoUrl();

// --- versions --------------------------------------------------------------

// A SemVer-shaped version. Only the three numbers are compared numerically; the
// prerelease tail is compared as text, which is enough to keep "0.7.0-beta.1"
// below "0.7.0" without pulling in the full SemVer precedence rules.
struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
    std::string pre;   // "beta.1" from "0.7.0-beta.1"; empty for a final release
    bool valid = false;
};

// Accepts "0.6.2", "v0.6.2", "0.6", "0.6.2.0" (the Windows four-part form, whose
// fourth field is ignored) and "0.7.0-beta.1+build". Anything with no leading
// number yields valid == false.
Version parseVersion(const std::string& text);

// <0 if a is older than b, 0 if equal, >0 if newer.
int compareVersions(const Version& a, const Version& b);

// --- releases --------------------------------------------------------------

struct Asset {
    std::string name;    // "VietKi-0.6.3-win-x64.exe"
    std::string url;     // browser_download_url
    // GitHub publishes "sha256:<hex>" for assets uploaded since 2025; older
    // assets have no digest at all. Empty means "nothing to verify against",
    // not "verification failed".
    std::string digest;
    long long size = 0;
};

struct Release {
    std::string tag;      // tag_name verbatim, e.g. "v0.6.3"
    Version version;      // parsed from tag, falling back to the release name
    std::string title;    // release name
    std::string notes;    // release body (Markdown)
    std::string pageUrl;  // html_url
    bool prerelease = false;
    bool draft = false;
    std::vector<Asset> assets;
    bool valid = false;   // false when the response was not a usable release
};

// Parse one GitHub release object. Returns an invalid Release for malformed
// input, an error object ({"message": "Not Found"}), or anything that is not a
// JSON object — the caller only has to check `valid`.
Release parseReleaseJson(const std::string& json);

// --- picking the right file ------------------------------------------------

enum class Os { Windows, MacOS, Linux };
enum class Arch { X64, Arm64 };

struct Target {
    Os os = Os::Windows;
    Arch arch = Arch::X64;
    // Linux only, read from /etc/os-release. A .deb built on Ubuntu 24.04 does
    // not install cleanly on 22.04 (glibc and libibus move underneath it), so
    // the distro release is part of the identity of a Linux build, unlike on
    // Windows and macOS where these stay empty.
    std::string distroId;        // "ubuntu", "debian", "fedora"
    std::string distroCodename;  // "noble", "jammy"
};

// Index into r.assets of the file this build should download, or -1 when the
// release has nothing usable for it — a Windows-only release seen from macOS,
// an architecture that was not published, or only .sha256/.sig side files.
//
// Matching is by file name, because that is all the Releases API exposes. It is
// deliberately forgiving about naming (win/windows, x64/x86_64/amd64,
// arm64/aarch64, mac/macos/darwin/osx) but strict about the extension, so a
// .dmg is never handed to Windows even if it happens to contain "win" in a
// version string.
int pickAsset(const Release& r, const Target& t);

// --- the decision ----------------------------------------------------------

// Whether `latest` is worth telling the user about. Drafts and prereleases never
// are; neither is a release whose tag the user already chose to skip, nor one
// that is not actually newer than what is running.
bool shouldOffer(const Release& latest, const Version& current,
                 const std::string& skippedTag);

} // namespace vietki::update
