#include "vietki/update.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace vietki::update {

namespace {

// --------------------------------------------------------------------------
// A very small JSON reader.
//
// The release endpoint hands back a document with free-text fields in it (the
// release body is user-written Markdown), so scanning for "tag_name": with
// string search is not safe — a release note that quotes the word tag_name
// would steal the match. A real parser is a few hundred lines and removes the
// whole class of problem, so we pay for it once here.
// --------------------------------------------------------------------------

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;
};

// A hostile (or merely odd) document must not be able to recurse us off the
// stack; nothing GitHub returns is anywhere near this deep.
constexpr int kMaxDepth = 32;

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : s_(text) {}

    bool parse(JsonValue& out) {
        skipSpace();
        if (!readValue(out, 0)) return false;
        skipSpace();
        return i_ == s_.size();
    }

private:
    const std::string& s_;
    size_t i_ = 0;

    bool eof() const { return i_ >= s_.size(); }
    char peek() const { return s_[i_]; }

    void skipSpace() {
        while (i_ < s_.size()) {
            char c = s_[i_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++i_;
            else break;
        }
    }

    bool literal(const char* word) {
        size_t n = std::strlen(word);
        if (s_.compare(i_, n, word) != 0) return false;
        i_ += n;
        return true;
    }

    // Append one code point as UTF-8. The rest of the codebase speaks UTF-8 for
    // anything that came off disk or the network, so \uXXXX escapes are decoded
    // here rather than handed on as-is.
    static void appendUtf8(std::string& out, unsigned int cp) {
        if (cp <= 0x7F) {
            out.push_back((char)cp);
        } else if (cp <= 0x7FF) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    bool readHex4(unsigned int& value) {
        if (i_ + 4 > s_.size()) return false;
        value = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s_[i_ + k];
            int digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            value = value * 16 + (unsigned)digit;
        }
        i_ += 4;
        return true;
    }

    bool readString(std::string& out) {
        if (eof() || peek() != '"') return false;
        ++i_;
        out.clear();
        while (!eof()) {
            char c = s_[i_++];
            if (c == '"') return true;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (eof()) return false;
            char esc = s_[i_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    unsigned int cp = 0;
                    if (!readHex4(cp)) return false;
                    // A non-BMP character arrives as a surrogate pair; joining
                    // them here keeps release notes with emoji intact.
                    if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 1 < s_.size() &&
                        s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                        size_t save = i_;
                        i_ += 2;
                        unsigned int low = 0;
                        if (readHex4(low) && low >= 0xDC00 && low <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            i_ = save;
                        }
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool readValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth || eof()) return false;
        char c = peek();
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return readString(out.str);
        }
        if (c == '{') return readObject(out, depth);
        if (c == '[') return readArray(out, depth);
        if (c == 't') {
            if (!literal("true")) return false;
            out.type = JsonValue::Type::Bool;
            out.boolean = true;
            return true;
        }
        if (c == 'f') {
            if (!literal("false")) return false;
            out.type = JsonValue::Type::Bool;
            out.boolean = false;
            return true;
        }
        if (c == 'n') {
            if (!literal("null")) return false;
            out.type = JsonValue::Type::Null;
            return true;
        }
        return readNumber(out);
    }

    bool readNumber(JsonValue& out) {
        size_t start = i_;
        if (!eof() && (peek() == '-' || peek() == '+')) ++i_;
        bool digits = false;
        while (!eof()) {
            char c = peek();
            if (c >= '0' && c <= '9') { digits = true; ++i_; }
            else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') ++i_;
            else break;
        }
        if (!digits) return false;
        out.type = JsonValue::Type::Number;
        out.number = std::strtod(s_.substr(start, i_ - start).c_str(), nullptr);
        return true;
    }

    bool readArray(JsonValue& out, int depth) {
        ++i_; // '['
        out.type = JsonValue::Type::Array;
        skipSpace();
        if (!eof() && peek() == ']') { ++i_; return true; }
        for (;;) {
            skipSpace();
            JsonValue item;
            if (!readValue(item, depth + 1)) return false;
            out.array.push_back(std::move(item));
            skipSpace();
            if (eof()) return false;
            char c = s_[i_++];
            if (c == ']') return true;
            if (c != ',') return false;
        }
    }

    bool readObject(JsonValue& out, int depth) {
        ++i_; // '{'
        out.type = JsonValue::Type::Object;
        skipSpace();
        if (!eof() && peek() == '}') { ++i_; return true; }
        for (;;) {
            skipSpace();
            std::string key;
            if (!readString(key)) return false;
            skipSpace();
            if (eof() || s_[i_++] != ':') return false;
            skipSpace();
            JsonValue value;
            if (!readValue(value, depth + 1)) return false;
            out.object.emplace_back(std::move(key), std::move(value));
            skipSpace();
            if (eof()) return false;
            char c = s_[i_++];
            if (c == '}') return true;
            if (c != ',') return false;
        }
    }
};

const JsonValue* member(const JsonValue& obj, const char* key) {
    if (obj.type != JsonValue::Type::Object) return nullptr;
    for (const auto& kv : obj.object)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

std::string memberString(const JsonValue& obj, const char* key) {
    const JsonValue* v = member(obj, key);
    return (v && v->type == JsonValue::Type::String) ? v->str : std::string();
}

bool memberBool(const JsonValue& obj, const char* key) {
    const JsonValue* v = member(obj, key);
    return (v && v->type == JsonValue::Type::Bool) ? v->boolean : false;
}

long long memberInt(const JsonValue& obj, const char* key) {
    const JsonValue* v = member(obj, key);
    return (v && v->type == JsonValue::Type::Number) ? (long long)v->number : 0;
}

// --------------------------------------------------------------------------
// Asset name matching
// --------------------------------------------------------------------------

std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

// Split a file name into lowercase alphanumeric tokens. Tokens rather than
// substrings because "darwin-x64.zip" contains "win" — matching on substrings
// would hand a macOS build to Windows.
std::vector<std::string> tokenize(const std::string& name) {
    std::vector<std::string> out;
    std::string cur;
    for (char raw : lower(name)) {
        bool alnum = (raw >= 'a' && raw <= 'z') || (raw >= '0' && raw <= '9');
        if (alnum) {
            cur.push_back(raw);
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

bool hasToken(const std::vector<std::string>& tokens, const char* word) {
    return std::find(tokens.begin(), tokens.end(), word) != tokens.end();
}

bool endsWith(const std::string& s, const char* suffix) {
    size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// Files that live in a release next to the builds: checksums, signatures,
// notes. None of them is something to install.
bool isSideFile(const std::string& lowerName) {
    static const char* kSuffixes[] = {".sha256", ".sha512", ".sha256sum", ".sig",
                                      ".asc",    ".txt",    ".md",        ".json",
                                      ".pdb",    ".sym",    ".sbom"};
    for (const char* suffix : kSuffixes)
        if (endsWith(lowerName, suffix)) return true;
    return false;
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isAlnum(char c) {
    return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

// The first dotted number embedded in free text, e.g. "0.6.3" out of a release
// titled "VietKi 0.6.3". parseVersion() alone cannot do this: it reads from the
// start of the string, and the leading "V" of "VietKi" looks exactly like the
// optional "v" prefix of a tag.
Version findVersionInText(const std::string& text) {
    for (size_t i = 0; i < text.size(); ++i) {
        if (!isDigit(text[i])) continue;
        if (i > 0 && isAlnum(text[i - 1])) continue;   // mid-word digits are noise
        size_t j = i;
        while (j < text.size() && isDigit(text[j])) ++j;
        if (j >= text.size() || text[j] != '.') continue;  // "VietKi 2" is not a version
        Version v = parseVersion(text.substr(i));
        if (v.valid) return v;
    }
    return {};
}

enum class NameArch { None, X64, Arm64, Bits32, Universal };

NameArch archOf(const std::vector<std::string>& tokens) {
    if (hasToken(tokens, "universal") || hasToken(tokens, "universal2"))
        return NameArch::Universal;
    if (hasToken(tokens, "arm64") || hasToken(tokens, "aarch64") ||
        hasToken(tokens, "arm"))
        return NameArch::Arm64;
    if (hasToken(tokens, "x64") || hasToken(tokens, "amd64") ||
        hasToken(tokens, "win64") || hasToken(tokens, "x8664") ||
        (hasToken(tokens, "x86") && hasToken(tokens, "64")))
        return NameArch::X64;
    if (hasToken(tokens, "x86") || hasToken(tokens, "i386") ||
        hasToken(tokens, "i686") || hasToken(tokens, "ia32") ||
        hasToken(tokens, "win32"))
        return NameArch::Bits32;
    return NameArch::None;
}

bool namesWindows(const std::vector<std::string>& t) {
    return hasToken(t, "win") || hasToken(t, "win32") || hasToken(t, "win64") ||
           hasToken(t, "windows");
}

bool namesMac(const std::vector<std::string>& t) {
    return hasToken(t, "mac") || hasToken(t, "macos") || hasToken(t, "osx") ||
           hasToken(t, "darwin") || hasToken(t, "apple");
}

bool namesLinux(const std::vector<std::string>& t) {
    return hasToken(t, "linux") || hasToken(t, "ubuntu") || hasToken(t, "debian") ||
           hasToken(t, "fedora");
}

// Score one asset for one target. A negative result means "never use this file";
// higher is a better fit. Only the ordering matters, not the absolute numbers.
int scoreAsset(const Asset& asset, const Target& target) {
    const std::string name = lower(asset.name);
    if (name.empty() || isSideFile(name)) return -1;
    const std::vector<std::string> tokens = tokenize(asset.name);

    int score = 0;

    // 1. The extension is the reliable signal, so it decides first: a .dmg is a
    //    macOS file whatever the rest of the name says.
    switch (target.os) {
        case Os::Windows:
            if (endsWith(name, ".exe")) score += 6;          // swappable in place
            else if (endsWith(name, ".msi")) score += 3;     // installer, not a swap
            else if (endsWith(name, ".zip")) {
                // .zip is used by both Windows and macOS releases, so an
                // unlabelled archive is ambiguous and deliberately not matched.
                if (!namesWindows(tokens)) return -1;
                score += 4;
            } else {
                return -1;
            }
            if (namesMac(tokens) || namesLinux(tokens)) return -1;
            break;
        case Os::MacOS:
            if (endsWith(name, ".dmg")) score += 5;
            else if (endsWith(name, ".pkg")) score += 4;
            else if (endsWith(name, ".zip")) {
                if (!namesMac(tokens)) return -1;
                score += 6;   // a zipped .app is what an in-place update wants
            } else {
                return -1;
            }
            if (namesWindows(tokens) || namesLinux(tokens)) return -1;
            break;
        case Os::Linux: {
            const bool debianLike =
                target.distroId.empty() || target.distroId == "ubuntu" ||
                target.distroId == "debian" || target.distroId == "linuxmint" ||
                target.distroId == "pop" || target.distroId == "elementary";
            if (endsWith(name, ".deb")) {
                if (!debianLike) return -1;
                score += 6;
            } else if (endsWith(name, ".rpm")) {
                if (debianLike) return -1;
                score += 6;
            } else if (endsWith(name, ".appimage")) {
                score += 3;
            } else if (endsWith(name, ".tar.gz") || endsWith(name, ".tar.xz")) {
                if (!namesLinux(tokens)) return -1;
                score += 2;
            } else {
                return -1;
            }
            if (namesWindows(tokens) || namesMac(tokens)) return -1;
            break;
        }
    }

    // 2. Architecture. An x64 build runs on Windows on ARM through emulation, so
    //    it stays usable there as a last resort; the reverse never works, so an
    //    arm64 file is rejected outright for an x64 machine.
    const NameArch named = archOf(tokens);
    if (named == NameArch::Bits32) return -1;   // we have not shipped 32-bit
    if (target.arch == Arch::X64) {
        if (named == NameArch::Arm64) return -1;
        score += (named == NameArch::X64 || named == NameArch::Universal) ? 4 : 2;
    } else {
        if (named == NameArch::Arm64 || named == NameArch::Universal) score += 4;
        else if (named == NameArch::None) score += 2;
        else score += 1;                        // x64 under emulation
    }

    // 3. Linux only: the distro release is part of the file's identity, so a
    //    build named for this exact release wins over a generic one, and a build
    //    named for a different release is worse than nothing being named at all.
    if (target.os == Os::Linux && !target.distroCodename.empty()) {
        if (hasToken(tokens, target.distroCodename.c_str())) score += 8;
        else if (!target.distroId.empty() && hasToken(tokens, target.distroId.c_str()))
            score += 2;
    }

    return score;
}

} // namespace

// --------------------------------------------------------------------------

std::string latestReleaseUrl() {
    return std::string("https://api.github.com/repos/") + kGithubRepo +
           "/releases/latest";
}

std::string releasesPageUrl() {
    return std::string("https://github.com/") + kGithubRepo + "/releases/latest";
}

std::string repoUrl() { return std::string("https://github.com/") + kGithubRepo; }

Version parseVersion(const std::string& text) {
    Version v;
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V')) ++i;
    if (i >= text.size() || text[i] < '0' || text[i] > '9') return v;

    int* fields[3] = {&v.major, &v.minor, &v.patch};
    for (int f = 0; f < 3; ++f) {
        if (i >= text.size() || text[i] < '0' || text[i] > '9') break;
        long long value = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            // Clamp instead of overflowing on a nonsense tag like "v99999999999".
            if (value < 1000000000LL) value = value * 10 + (text[i] - '0');
            ++i;
        }
        *fields[f] = (int)value;
        if (f < 2 && i < text.size() && text[i] == '.') ++i;
        else break;
    }
    v.valid = true;

    // A fourth numeric field is the Windows FILEVERSION shape (0.6.2.0); it
    // carries no meaning here and is skipped rather than treated as prerelease.
    if (i < text.size() && text[i] == '.') {
        size_t j = i + 1;
        while (j < text.size() && text[j] >= '0' && text[j] <= '9') ++j;
        if (j > i + 1) i = j;
    }
    if (i < text.size() && text[i] == '-') {
        size_t end = text.find('+', i);
        v.pre = text.substr(i + 1, end == std::string::npos ? end : end - i - 1);
    }
    return v;
}

int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    // SemVer: a version with a prerelease tail precedes the plain release.
    if (a.pre.empty() != b.pre.empty()) return a.pre.empty() ? 1 : -1;
    if (a.pre == b.pre) return 0;
    return a.pre < b.pre ? -1 : 1;
}

Release parseReleaseJson(const std::string& json) {
    Release r;
    JsonValue root;
    if (!JsonReader(json).parse(root)) return r;
    if (root.type != JsonValue::Type::Object) return r;

    r.tag = memberString(root, "tag_name");
    r.title = memberString(root, "name");
    r.notes = memberString(root, "body");
    r.pageUrl = memberString(root, "html_url");
    r.draft = memberBool(root, "draft");
    r.prerelease = memberBool(root, "prerelease");

    // An error payload ({"message":"Not Found"}) has no tag, and a release
    // without one cannot be compared against anything.
    if (r.tag.empty()) return r;
    r.version = parseVersion(r.tag);
    // Some projects keep the number only in the release title ("VietKi 0.6.3")
    // and use a non-numeric tag; fall back to that rather than giving up.
    if (!r.version.valid) r.version = findVersionInText(r.title);
    if (!r.version.valid) return r;

    if (const JsonValue* assets = member(root, "assets")) {
        if (assets->type == JsonValue::Type::Array) {
            for (const JsonValue& item : assets->array) {
                if (item.type != JsonValue::Type::Object) continue;
                Asset a;
                a.name = memberString(item, "name");
                a.url = memberString(item, "browser_download_url");
                a.digest = memberString(item, "digest");
                a.size = memberInt(item, "size");
                if (a.name.empty() || a.url.empty()) continue;
                r.assets.push_back(std::move(a));
            }
        }
    }
    r.valid = true;
    return r;
}

int pickAsset(const Release& r, const Target& t) {
    int bestIndex = -1;
    int bestScore = 0;
    for (int i = 0; i < (int)r.assets.size(); ++i) {
        int score = scoreAsset(r.assets[i], t);
        if (score > bestScore) {
            bestScore = score;
            bestIndex = i;
        }
    }
    return bestIndex;
}

bool shouldOffer(const Release& latest, const Version& current,
                 const std::string& skippedTag) {
    if (!latest.valid || latest.draft || latest.prerelease) return false;
    if (!latest.version.valid || !current.valid) return false;
    if (!skippedTag.empty() && skippedTag == latest.tag) return false;
    return compareVersions(latest.version, current) > 0;
}

} // namespace vietki::update
