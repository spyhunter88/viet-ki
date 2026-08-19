#include "config_ini.h"

#include <sstream>

namespace vietki {
namespace linuxcfg {

namespace {

std::string trim(std::string s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

bool parseBool(const std::string& v, bool def) {
    std::string s = lower(trim(v));
    if (s == "1" || s == "true" || s == "yes" || s == "on") return true;
    if (s == "0" || s == "false" || s == "no" || s == "off") return false;
    return def;
}

const char* methodName(Method m) {
    switch (m) {
        case Method::VNI:  return "VNI";
        case Method::VIQR: return "VIQR";
        case Method::Telex: break;
    }
    return "Telex";
}

const char* boolName(bool b) { return b ? "true" : "false"; }

} // namespace

Config parseConfigIni(const std::string& text) {
    Config cfg; // defaults: Telex, Modern, enabled, spellCheck on
    std::istringstream in(text);

    std::string line, section;
    bool firstLine = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        // A UTF-8 BOM would otherwise glue itself to the first section header
        // and silently drop the whole [General] block.
        if (firstLine) {
            firstLine = false;
            if (line.size() >= 3 && (unsigned char)line[0] == 0xEF &&
                (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
                line.erase(0, 3);
        }
        std::string raw = trim(line);
        if (raw.empty() || raw[0] == ';' || raw[0] == '#') continue;
        if (raw.front() == '[' && raw.back() == ']') {
            section = lower(trim(raw.substr(1, raw.size() - 2)));
            continue;
        }
        size_t eq = raw.find('=');
        if (eq == std::string::npos) continue;
        std::string key = lower(trim(raw.substr(0, eq)));
        std::string value = trim(raw.substr(eq + 1));
        // Strip a trailing inline comment and surrounding quotes.
        for (size_t i = 0; i < value.size(); ++i)
            if (value[i] == ';' || value[i] == '#') { value = trim(value.substr(0, i)); break; }
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);

        const bool general =
            section == "general" || section == "caidat" || section == "settings";
        if (!general) continue; // ignore Linux-irrelevant sections

        if (key == "method") {
            std::string v = lower(value);
            cfg.method = (v == "vni")  ? Method::VNI
                       : (v == "viqr") ? Method::VIQR
                                       : Method::Telex;
        } else if (key == "tone") {
            cfg.tone = (lower(value) == "old") ? TonePlacement::Old
                                               : TonePlacement::Modern;
        } else if (key == "spellcheck") {
            cfg.spellCheck = parseBool(value, cfg.spellCheck);
        } else if (key == "enabled") {
            cfg.enabled = parseBool(value, cfg.enabled);
        } else if (key == "lockwordaftercancel") {
            cfg.lockWordAfterCancel = parseBool(value, cfg.lockWordAfterCancel);
        } else if (key == "restoreafterspace" || key == "restore_after_space") {
            cfg.restoreAfterSpace = parseBool(value, cfg.restoreAfterSpace);
        } else if (key == "fixwholeword" || key == "fix_whole_word") {
            cfg.fixWholeWord = parseBool(value, cfg.fixWholeWord);
        } else if (key == "macroenabled" || key == "macro_enabled") {
            cfg.macroEnabled = parseBool(value, cfg.macroEnabled);
        }
    }
    return cfg;
}

std::string serializeConfigIni(const Config& cfg) {
    std::ostringstream out;
    out << "; VietKi (Linux/IBus) configuration.\n"
           ";\n"
           "; This file belongs to the Linux shell, which rewrites it in full\n"
           "; whenever a setting changes from the IBus panel menu. Only the\n"
           "; [General] keys below survive that rewrite; sections used by the\n"
           "; Windows/macOS shells ([AppLoaiTru], [UngDungGame], ...) are ignored\n"
           "; on load and dropped on the next save.\n"
           ";\n"
           "; Việt/Anh switching is done by changing the IBus input source\n"
           "; (Super+Space by default), not by a hotkey.\n"
           ";\n"
           "; method               Telex | VNI | VIQR\n"
           "; tone                 Modern (hoà, thuý) | Old (hòa, thúy)\n"
           "; spellCheck           only apply marks while the word is still a\n"
           ";                      plausible Vietnamese syllable\n"
           "; enabled              master Vietnamese on/off\n"
           "; lockWordAfterCancel  after an explicit cancel (\"offf\" -> \"off\"),\n"
           ";                      keep the rest of the word literal\n"
           "; restoreAfterSpace    Backspace right after Space restores the word\n"
           ";                      just committed so tones can still be fixed\n"
           "; fixWholeWord         order-independent ươ pairing, and keep\n"
           ";                      composing after a Backspace\n"
           "; macroEnabled         expand \"gõ tắt\" abbreviations from macro.txt\n"
           "\n"
           "[General]\n"
        << "method=" << methodName(cfg.method) << "\n"
        << "tone=" << (cfg.tone == TonePlacement::Old ? "Old" : "Modern") << "\n"
        << "spellCheck=" << boolName(cfg.spellCheck) << "\n"
        << "enabled=" << boolName(cfg.enabled) << "\n"
        << "lockWordAfterCancel=" << boolName(cfg.lockWordAfterCancel) << "\n"
        << "restoreAfterSpace=" << boolName(cfg.restoreAfterSpace) << "\n"
        << "fixWholeWord=" << boolName(cfg.fixWholeWord) << "\n"
        << "macroEnabled=" << boolName(cfg.macroEnabled) << "\n";
    return out.str();
}

} // namespace linuxcfg
} // namespace vietki
