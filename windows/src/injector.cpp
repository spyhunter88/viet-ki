// Key injection via SendInput (guide 5.3, 5.4). All injected events carry the
// LLKHF_INJECTED flag automatically, which the hook uses to ignore its own
// output and break the feedback loop.
#include "app.h"

#include <vector>

namespace vietki::win {

namespace {

// Convert UTF-32 to UTF-16, splitting non-BMP code points into surrogate pairs.
std::vector<wchar_t> toUtf16(const std::u32string& text) {
    std::vector<wchar_t> out;
    out.reserve(text.size());
    for (char32_t c : text) {
        if (c <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(c));
        } else {
            c -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (c & 0x3FF)));
        }
    }
    return out;
}

void pushKey(std::vector<INPUT>& in, WORD vk, bool keyUp) {
    INPUT i = {};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.dwFlags = keyUp ? KEYEVENTF_KEYUP : 0;
    in.push_back(i);
}

// The grey navigation cluster shares its scan codes with the numeric keypad and
// is distinguished only by the extended-key bit. Without it, VK_LEFT is injected
// as scan code 0x4B, which is Numpad4.
bool isExtendedKey(WORD vk) {
    switch (vk) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
        case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_INSERT: case VK_DELETE:
            return true;
        default:
            return false;
    }
}

// A chord key (modifier or navigation) that a target application must recognise
// as a *combination*, not just as two independent virtual keys.
//
// This has to carry the real scan code and the extended-key bit, unlike
// pushKey() above. Measured against the Chromium omnibox on Windows 11
// 26220.9472: injecting Shift+Left as a bare {wVk=VK_SHIFT} + {wVk=VK_LEFT}
// pair — no scan codes, no extended bit — produces NO SELECTION AT ALL. Chrome
// sees a plain Left, moves the caret, and the replacement text is then inserted
// mid-word instead of overwriting ("o" + "o" -> "oôutlook.office.com/mail/").
// The form below selects correctly. docs/WINDOWS_INPUT_QUIRKS.md has the log.
void pushChordKey(std::vector<INPUT>& in, WORD vk, bool keyUp) {
    INPUT i = {};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    i.ki.dwFlags = (keyUp ? KEYEVENTF_KEYUP : 0) |
                   (isExtendedKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0);
    in.push_back(i);
}

void pushUnicode(std::vector<INPUT>& in, wchar_t unit, bool keyUp) {
    INPUT i = {};
    i.type = INPUT_KEYBOARD;
    i.ki.wScan = unit;
    i.ki.dwFlags = KEYEVENTF_UNICODE | (keyUp ? KEYEVENTF_KEYUP : 0);
    in.push_back(i);
}

} // namespace

void replayPhysicalKey(UINT vk, UINT scanCode) {
    // Phase 5 F.4: send one physical press (down+up) for the double-trigger
    // escape, by scan code so the game gets the real key for the current layout.
    // KEYEVENTF_SCANCODE makes these carry the scan code; SendInput tags them
    // LLKHF_INJECTED, so our own hook ignores them and no loop forms (F.4).
    INPUT in[2] = {};
    for (int i = 0; i < 2; ++i) {
        in[i].type = INPUT_KEYBOARD;
        in[i].ki.wVk = (WORD)vk;
        in[i].ki.wScan = (WORD)scanCode;
        in[i].ki.dwFlags = (scanCode ? KEYEVENTF_SCANCODE : 0) |
                           (i == 1 ? KEYEVENTF_KEYUP : 0);
    }
    SendInput(2, in, sizeof(INPUT));
}

void sendBackspaces(int n) {
    if (n <= 0) return;
    std::vector<INPUT> in;
    in.reserve(n * 2);
    for (int i = 0; i < n; ++i) {
        pushKey(in, VK_BACK, false);
        pushKey(in, VK_BACK, true);
    }
    SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

void sendUnicodeString(const std::u32string& text) {
    if (text.empty()) return;
    std::vector<wchar_t> units = toUtf16(text);
    std::vector<INPUT> in;
    in.reserve(units.size() * 2);
    for (wchar_t u : units) {
        pushUnicode(in, u, false);
        pushUnicode(in, u, true);
    }
    SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

void injectResult(int backspaces, const std::u32string& commit, InjectMode mode) {
    if (backspaces <= 0 && commit.empty()) return;

    if (mode == InjectMode::SelectionReplace && backspaces > 0) {
        // Select the trailing characters with Shift+Left so the overwrite also
        // swallows any autocomplete suggestion, then type over them (guide 5.4).
        std::vector<INPUT> sel;
        sel.reserve(backspaces * 4);
        // Press Shift, tap Left N times, release Shift. LSHIFT rather than the
        // generic VK_SHIFT, and every key with its scan code — see pushChordKey.
        pushChordKey(sel, VK_LSHIFT, false);
        for (int i = 0; i < backspaces; ++i) {
            pushChordKey(sel, VK_LEFT, false);
            pushChordKey(sel, VK_LEFT, true);
        }
        pushChordKey(sel, VK_LSHIFT, true);
        SendInput((UINT)sel.size(), sel.data(), sizeof(INPUT));
        if (commit.empty()) {
            // Nothing to type over the selection: delete it.
            sendBackspaces(1);
        } else {
            sendUnicodeString(commit);
        }
        return;
    }

    if (mode == InjectMode::DismissAutocomplete && backspaces > 0) {
        // The Chromium omnibox writes its inline suggestion into the field as
        // selected text immediately after the caret, so the first Backspace
        // would delete the suggestion rather than the character we mean to
        // replace. Delete removes exactly that selection first; with no
        // suggestion showing and the caret at the end of the text — which is the
        // only place a composition can be — it is a measured no-op.
        //
        // Delete and the Backspaces go in ONE SendInput batch so Chrome cannot
        // slip a freshly computed suggestion (it recomputes asynchronously after
        // every edit) in between them.
        std::vector<INPUT> del;
        del.reserve((backspaces + 1) * 2);
        pushChordKey(del, VK_DELETE, false);
        pushChordKey(del, VK_DELETE, true);
        for (int i = 0; i < backspaces; ++i) {
            pushKey(del, VK_BACK, false);
            pushKey(del, VK_BACK, true);
        }
        SendInput((UINT)del.size(), del.data(), sizeof(INPUT));
        sendUnicodeString(commit);
        return;
    }

    // Default path: send Backspaces then the new text in one batch each.
    sendBackspaces(backspaces);
    sendUnicodeString(commit);
}

} // namespace vietki::win
