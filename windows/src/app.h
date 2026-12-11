// Shared state and declarations for the VietKi Windows shell.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <map>
#include <string>
#include <vector>

#include <memory>

#include "vietki/engine.h"
#include "vietki/gaming.h"
#include "vietki/macro.h"

namespace vietki::win {

// Phase 5 A/H: Gaming Mode policy. "Gaming Mode" is only a group name — there is
// no separate on/off switch; the policy is one of three mutually exclusive modes.
//   Disabled            the Gaming Apps list has no effect at all (B.3).
//   ToggleForCurrentApp games default to V-; the existing "toggle V-/V+ for the
//                       current app" hotkey forces V+ via Override::ForceVN (B.2).
//   TemporaryTrigger    games receive keys raw; a trigger key starts a short
//                       Vietnamese session driven by GamingSession (C/D).
enum class GamingPolicy { Disabled, ToggleForCurrentApp, TemporaryTrigger };

// Phase 5 C.2: the temporary-trigger binding, stored by physical key. The OEM
// keys recommended for the trigger (']' ';' '\'' '\\') change character with the
// keyboard layout, and games bind by physical key, so we keep the scan code as
// the primary identity and fall back to the virtual key.
struct TriggerBinding {
    UINT vk = 0;         // virtual key (VK_OEM_6 for ']' by default)
    UINT scanCode = 0;   // OEM scan code; preferred when matching the hot path
    UINT modifiers = 0;  // HOTKEYF_* mask; normally 0 (trigger is a bare key)
};

// Full Windows-side configuration (superset of the engine Config).
struct AppConfig {
    Method method = Method::Telex;
    TonePlacement tone = TonePlacement::Modern;
    bool enabled = true;            // master Vietnamese on/off (guide 5.7)
    bool spellCheck = true;         // Phase 3 E.2 spell checking
    // Phase 4 C.4: lock the rest of the word to literal after an explicit cancel.
    bool lockWordAfterCancel = true;
    // Phase 6: restore the word Space just committed if Backspace follows
    // immediately, so the user can keep correcting tones (see engine.h).
    bool restoreAfterSpace = true;
    // "Fix whole-word completely": order-independent ươ pairing + keep composing
    // across a Backspace. Auto-suppressed for the current word after >1 Backspace
    // in a row so unusual sequences can be hand-typed (see engine.h Config).
    bool fixWholeWord = true;
    // Phase 6 section 7: local-only typing stats (word counts, WPM, backspace
    // ratio). Off by default; collected data lives in its own file next to
    // config.ini, never here and never sent anywhere (see typing_stats.h).
    // "Gõ tắt": expand an abbreviation when the word ends ("vk" + Space ->
    // "vũ khí"). The table itself lives in macro.txt next to config.ini and
    // ships empty, so this defaulting to on cannot surprise anyone.
    bool macroEnabled = true;
    bool typingStats = false;
    // Keyboard heat map: a per-key press tally, kept in heatmap.dat. Independent
    // of typingStats and stored separately — one counts the words you wrote, the
    // other the keys you pressed, so enabling either must not drag in the other.
    bool keyHeatmap = false;
    bool autostart = false;
    // When autostart is on, launch elevated via a "highest privileges" logon task
    // instead of the HKCU Run value, so VietKi can drive admin/anti-cheat windows
    // from boot. Registering that task needs admin rights (config.cpp).
    bool autostartAdmin = false;
    bool autocompleteFix = true;
    bool soundOnGlobalToggle = true;    // beep when switching E <-> V globally
    bool soundOnExcludedToggle = true;  // beep when switching V- <-> V+ for excluded app
    // Whether the per-app exclusion list is honoured at all (Phase 2 D.2).
    bool exclusionFeatureOn = true;
    // Drop a per-app override when its app loses focus (Phase 2 D.4). Default off.
    bool revertOverrideOnBlur = false;
    // Master Vietnamese on/off hotkey (Phase 3 D.1). Now any combination, e.g.
    // "Ctrl+Shift", "Ctrl+Alt", "Alt+Z" or "Ctrl+Shift+Space". A modifier-only
    // value fires on release; a value with a base key fires on key-down and is
    // swallowed so e.g. Alt+Z does not ring the menu bell.
    std::wstring hotkey = L"Ctrl+Shift";
    bool toggleVietnameseHotkeyEnabled = true;
    // Phase 2 hotkeys, encoded the way the msctls_hotkey32 control reports them:
    // LOBYTE = virtual key, HIBYTE = HOTKEYF_* modifier mask. 0 means unbound.
    // Default Ctrl+Shift+Space: VK_SPACE (0x20) | (HOTKEYF_CONTROL|HOTKEYF_SHIFT)<<8.
    // Toggle V- <-> V+ for the focused app, but only when it is in Excluded Apps.
    WORD toggleForCurrentAppHotkey = 0x0320;
    bool toggleForCurrentAppHotkeyEnabled = true;
    WORD toggleExclusionHotkey = 0;          // legacy config key; no longer used
    std::vector<std::wstring> excludedProcesses = {
        L"devenv.exe", L"Code.exe", L"WindowsTerminal.exe", L"cmd.exe",
        L"powershell.exe"};
    // Browser address bars need selection-replace to swallow inline autocomplete;
    // the modern Windows 11 Notepad (WinUI/TSF "web-style" editor) needs it for a
    // different reason — its async text stack drops the plain Backspace relative to
    // the following Unicode insert, so "as"->"á" corrupts to "ss" and "được"->
    // "uược" on the racy plain path. Shift+Left select-and-type-over avoids the
    // race (Notepad honors a real selection, unlike web contenteditable). It is not
    // a Chromium browser, so omniboxDetect stays false and it always takes the
    // selection-replace branch (see selectionReplace() in hook.cpp).
    std::vector<std::wstring> autocompleteProcesses = {
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"notepad.exe"};
    // Modern web/contenteditable apps (new Outlook, new Teams, WhatsApp Desktop)
    // whose async input stacks corrupt BOTH the plain-Backspace and the Shift+Left
    // selection-replace inject paths. For these, VietKi types plain ASCII natively
    // and applies only the diacritic TRANSFORMS through CF_UNICODETEXT + Ctrl+V (the
    // same coalesced clipboard-paste path Gaming Mode uses), which sidesteps the
    // synthetic-edit race. Independent of autocompleteFix; takes precedence over
    // selection-replace when an app happens to be in both lists (see hook.cpp).
    std::vector<std::wstring> pasteCompatProcesses = {
        L"olk.exe", L"ms-teams.exe", L"whatsapp.exe"};

    // --- Phase 5: Gaming Mode -------------------------------------------------
    GamingPolicy gamingPolicy = GamingPolicy::Disabled;
    // The default suggestion list is seeded exactly once, the first time a gaming
    // policy is enabled, and is the user's to edit from then on (B.4).
    bool gamingListInitialized = false;
    // Notify on automatic mode switches (TemporaryTrigger only). Off by default
    // so it never covers fullscreen game content (G.2).
    bool notifyOnAutomaticModeSwitch = false;
    // Resolved to the physical ']' key at load time when unset (C.1/H.1).
    TriggerBinding gamingTrigger;
    // The Gaming Apps list, kept independent of excludedProcesses (B.1).
    std::vector<std::wstring> gamingProcesses;
    // Games that require composed text to be pasted as CF_UNICODETEXT instead
    // of injected one UTF-16 key at a time. Must remain an explicit per-game opt-in.
    std::vector<std::wstring> gamingPasteProcesses;
    // Translucent on-screen badge while a gaming Vietnamese session is on (G+),
    // so the player is sure Vietnamese typing is active. Renders over
    // borderless-fullscreen games, not exclusive-fullscreen DirectX.
    bool gamingOverlayEnabled = true;
    int gamingOverlayCorner = 3; // 0=top-left, 1=top-right, 2=bottom-left, 3=bottom-right
    // Phase 5.1: beep when VietKi auto-switches Vietnamese on/off in a gaming
    // session — audible even in fullscreen, where a toast cannot show.
    bool soundOnGamingModeSwitch = false;

    // --- Updates (update.h) ---------------------------------------------------
    // Ask GitHub once a day whether a newer release exists. On by default, but
    // it only ever *asks*: nothing is downloaded or installed without the user
    // pressing the button in the update dialog.
    bool updateCheck = true;
    // Unix time of the last check that actually reached GitHub. A failed check
    // does not update it, so a machine that was offline retries on the next run.
    long long updateLastCheck = 0;
    // Tag the user pressed "Bỏ qua bản này" on, e.g. "v0.6.3". Only silences
    // that one release; a later one is offered normally.
    std::wstring updateSkipVersion;
};

// The built-in Windows suggestion list, restored on demand (B.4). Lower-cased
// matching is done at the call sites; entries keep their display casing.
const std::vector<std::wstring>& defaultGamingProcesses();
// The subset (currently: all) of defaultGamingProcesses() that ships with the
// "Dán Unicode" (CF_UNICODETEXT + Ctrl+V) option pre-enabled.
const std::vector<std::wstring>& defaultGamingPasteProcesses();

// Temporary per-session override of the typing mode for one app (Phase 2 D.2).
// Windows currently only creates ForceVN for apps in Excluded Apps; ForceEN is
// kept as a legacy enum value so old in-memory/debug labels remain harmless.
enum class Override { None, ForceVN, ForceEN };

// Which status icon the tray currently shows (Phase 2 E + Phase 3).
//   V      master on, current app types Vietnamese.
//   E      master off — Vietnamese disabled globally (true "English everywhere").
//   VPlus  Vietnamese forced inside an otherwise-excluded app (override).
//   VMinus master on, but the current excluded app types English. Distinct from E
//          so "excluded app" no longer looks like "VietKi turned off".
//   Gaming   a Gaming App is active and typing English safely (G).
//   GamingVN a Gaming App has Vietnamese on — ForceVN in ToggleForCurrentApp,
//            or an Armed/Active session in TemporaryTrigger (G+).
enum class IconState { V, E, VPlus, VMinus, Gaming, GamingVN };

// Phase 5 G.2: why a temporary session changed, used to pick the notification.
enum class GamingEndReason { EnteredGame, Triggered, EndedEnter, EndedEscape,
                             EndedMouse, EndedFocus };

// Process-wide application state. The low-level hook reads this on the hot path,
// so it is kept as a plain struct already resident in RAM (guide 10).
struct AppState {
    Engine* engine = nullptr;
    AppConfig config;
    HWND messageWindow = nullptr;
    HWND settingsWindow = nullptr;  // modeless Settings dialog, or null
    HHOOK keyboardHook = nullptr;
    HHOOK mouseHook = nullptr;       // Phase 4 E.3: reset on mouse button down
    HWINEVENTHOOK focusHook = nullptr;
    HWINEVENTHOOK focusObjHook = nullptr; // EVENT_OBJECT_FOCUS: omnibox detection
    std::wstring currentApp;        // foreground process .exe name, lower-cased
    HWND currentWindow = nullptr;    // Phase 4 E.3: foreground top-level window
    bool useAutocompleteFix = false; // foreground app needs selection-replace
    bool omniboxDetect = false;     // Chromium browser: refine fix by focused control
    bool usePasteCompat = false;    // foreground app needs clipboard-paste injection
    bool currentModeVN = true;      // resolved Vietnamese state for currentApp
    IconState currentIcon = IconState::V;
    // Per-app override, keyed by .exe name. RAM-only, never persisted (D.2).
    std::map<std::wstring, Override> perAppOverride;
    // Phase 5: temporary-trigger session for the focused gaming context. RAM-only.
    GamingSession gamingSession;
};

AppState& state();

// Command-line flag appended to both autostart launch mechanisms (the HKCU Run
// value and the elevated logon task). Its presence means "started at logon" — the
// app stays silently in the tray; its absence means a manual launch (double-click)
// and the Settings window is surfaced. Shared verbatim by config.cpp (which writes
// it into the launch commands) and main.cpp (which detects it).
constexpr wchar_t kAutostartArg[] = L"--autostart";

// config.cpp
std::wstring configPath();
void loadConfig(AppConfig& cfg);
void saveConfig(const AppConfig& cfg);

// "Gõ tắt" table. Kept in its own UTF-8 file next to config.ini rather than
// inside it: the table is hand-edited, shared between users, and can run to
// hundreds of lines, while saveConfig() rewrites the whole of config.ini on
// every settings change.
std::wstring macroPath();
// Never returns null; a missing or unreadable file yields an empty table.
std::shared_ptr<vietki::MacroTable> loadMacros();
bool saveMacros(const vietki::MacroTable& table);
// Point/clear the non-elevated HKCU Run logon value at the current VietKi.exe.
void applyAutostart(bool enable);
// Reconcile both logon mechanisms (HKCU Run + the elevated "highest privileges"
// scheduled task) with cfg, leaving at most one active. Returns false only when
// the elevated task needs to be created or removed but the process is not
// elevated — the caller should then offer to relaunch as admin.
bool reconcileAutostart(const AppConfig& cfg);
// True if the elevated logon task is currently registered.
bool autostartAdminTaskExists();
// True if the current process is running elevated (admin token).
bool isProcessElevated();

// Parse a hotkey string such as "Alt+Z" or "Ctrl+Shift" into a HOTKEYF_* modifier
// mask and a virtual-key code (0 = modifier-only). Returns false if nothing
// usable was found. Defined in config.cpp, shared with the hook (D.1).
bool parseHotkeyString(const std::wstring& s, BYTE& mods, BYTE& vk);
std::wstring normalizeHotkeyString(const std::wstring& s); // canonical form, or empty

// Local extension bit stored beside HOTKEYF_* flags for Win-key hotkeys.
constexpr BYTE VIETKI_HOTKEYF_WIN = 0x08;

// hook.cpp
bool installKeyboardHook();
void removeKeyboardHook();
bool installMouseHook();    // Phase 4 E.3
void removeMouseHook();

// How a KeyResult's deletion is expressed to the focused control. Which one is
// correct is a property of the target surface, measured per surface — see
// docs/WINDOWS_INPUT_QUIRKS.md for the experiments behind these three.
enum class InjectMode {
    // Plain Backspace. Correct everywhere that has no inline autocomplete.
    Plain,
    // Select the trailing characters with Shift+Left and type over them. Needed
    // where a plain Backspace races the following Unicode insert (modern
    // Notepad), or where a selection is the only way to swallow an autocomplete
    // suggestion (Firefox's address bar).
    SelectionReplace,
    // Press Delete first to dismiss an inline autocomplete suggestion, then use
    // plain Backspace. The Chromium omnibox keeps its suggestion INSIDE the
    // field as selected text sitting right after the caret, so a bare Backspace
    // eats the suggestion instead of the character the engine meant to replace
    // ("o" + "o" -> "oô"). Delete removes exactly that selection, and is a
    // measured no-op when there is none.
    DismissAutocomplete,
};

// injector.cpp — execute a KeyResult against the focused control.
void injectResult(int backspaces, const std::u32string& commit, InjectMode mode);
void sendUnicodeString(const std::u32string& text);
void sendBackspaces(int n);
// Phase 5 F.4: replay one physical key press (down+up) for the double-trigger
// escape. The injected events carry LLKHF_INJECTED so the hook ignores them.
void replayPhysicalKey(UINT vk, UINT scanCode);

// omnibox_probe.cpp — UIA detection of a focused browser address bar. Only the
// address bar needs InjectMode::DismissAutocomplete; web content (Notion, Docs,
// plain inputs) must use plain Backspace or it accumulates characters.
bool omniboxFocused();      // hot-path read of the cached verdict (no UIA)
void updateOmniboxFocus();  // re-evaluate via UIA (message-loop thread only)
void clearOmniboxFocus();   // reset to "not the omnibox"
void shutdownOmniboxProbe();

// paste_inject.cpp — per-game Unicode clipboard injection (Phase 5.1 E).
// Only engine TRANSFORMS (diacritics/tones, r.swallow) are pasted via the
// clipboard; plain ASCII keys type natively for instant feedback. Adjacent
// fast-burst transforms are coalesced into one paste (pasteHandleKey).
bool beginPasteSession();
void endPasteSession();
bool injectResultPaste(int backspaces, const std::u32string& commit);
// Hot path: handle one composed key. display = engine display(), transform =
// r.swallow. Returns true if pasted (swallow the key), false to type natively.
bool pasteHandleKey(const std::u32string& display, bool transform);
void flushPendingPaste();   // paste any deferred diacritic now (game still focused)
void resetPasteBaseline();  // flush, then forget the current syllable's text
void discardPendingPaste(); // drop deferred text WITHOUT pasting (focus lost)
void onPasteFlushTimer();   // WM_TIMER handler: kPasteFlushTimer (pause fallback)
void onPasteRestoreTimer(); // WM_TIMER handler: kPasteRestoreTimer (restore clipboard)

// Timer IDs shared between paste_inject.cpp and the message window in main.cpp.
constexpr UINT_PTR kPasteFlushTimer = 2;
constexpr UINT_PTR kPasteRestoreTimer = 3;

// overlay.cpp — Phase 5 translucent "Tiếng Việt" badge over the game (G+).
void initGamingOverlay();
void destroyGamingOverlay();
void updateGamingOverlay();   // show/hide + reposition from the resolved state

// tray.cpp
bool createTray(HWND owner);
void destroyTray();
// Re-register the tray icon after Explorer (re)creates the taskbar — used both on
// the "TaskbarCreated" broadcast and when the shell was not yet ready at startup.
void readdTrayIcon();
void updateTrayIcon();      // reflect the resolved V / E / V+ / G / G+ state
void showTrayMenu(HWND owner);
// Phase 5 G.2: a non-activating tray notification, de-duplicated over a short
// window so repeated focus events do not spam the user.
void showModeNotification(const std::wstring& text);

// settings.cpp — the Phase 2 Settings window (C) and drag-to-exclude picker (A).
void openSettings();
void refreshSettingsWindow();   // re-read state into the open dialog, if any

// main.cpp helpers shared with tray/hook/settings
void toggleEnabled();                  // flip the master VN/EN switch
void setMethod(Method m);
void setTonePlacement(TonePlacement t);
void refreshForegroundApp();           // recompute resolved mode, reset engine, repaint
void toggleOverrideForCurrentApp();    // D.3 override hotkey action
void toggleExclusionFeature();         // D.3 exclusion-feature toggle
void applyResolvedState();             // push resolved mode to engine + icon
bool isExcludedMember(const std::wstring& app); // membership in the list (any case)
void playGlobalToggleSound(bool vietnameseNow);
void playExcludedToggleSound(bool forceVietnameseNow);

// --- Phase 5: Gaming Mode helpers (main.cpp) -------------------------------
bool isGamingApp(const std::wstring& app);       // membership in Gaming Apps
bool isGamingPasteApp(const std::wstring& app);  // per-game Unicode paste opt-in
// Membership in the modern web-app clipboard-paste compatibility list (main.cpp).
bool isPasteCompatApp(const std::wstring& app);
bool gamingAppliesTo(const std::wstring& app);   // policy != Disabled && gaming app
// Whether the "toggle V-/V+ for current app" action applies to this app, given
// both Excluded Apps and the Gaming policy (F.1). Gaming apps in TemporaryTrigger
// are deliberately excluded — only the trigger drives them.
bool canToggleForCurrentApp(const std::wstring& app);
// Seed the suggestion list once on first enable; no-op afterwards (B.4).
void seedGamingListIfNeeded();
// Switch policy with the required cleanup: seed once, clear gaming ForceVN and
// reset the session when the mode actually changes (B.2).
void applyGamingPolicy(GamingPolicy policy);
// End the temporary session (idempotent) and re-resolve state (F.3).
void endGamingTypingSession(GamingEndReason reason);
// Emit a mode-switch notification for the given reason, subject to the user's
// notification option and the active policy (G.2).
void notifyGamingMode(GamingEndReason reason);
// hook.cpp: handle the trigger and session for a TemporaryTrigger gaming app.
// Returns true if the event was fully consumed (swallowed).
bool handleGamingTriggerAndSession(UINT vk, UINT scanCode, bool keyDown, bool keyUp);
bool matchesGamingTrigger(UINT vk, UINT scanCode); // hot-path trigger compare

// Window messages.
constexpr UINT WM_VIETKI_TRAY = WM_APP + 1;
// Posted to the running instance's message window by a second launch so it surfaces
// its UI instead of the second process exiting silently.
constexpr UINT WM_VIETKI_SHOW_SETTINGS = WM_APP + 2;
// Posted by the update check worker when it has an answer (update.cpp). wParam is
// non-zero when the user asked for the check; lParam owns the result.
constexpr UINT WM_VIETKI_UPDATE_DONE = WM_APP + 3;

// Timer that fires the once-a-day update check shortly after startup, so a check
// never delays the app becoming usable (main.cpp).
constexpr UINT_PTR kUpdateCheckTimer = 4;

} // namespace vietki::win
