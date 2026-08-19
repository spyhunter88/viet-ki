// VietKi IBus engine (Phase 4.1). A GObject subclass of IBusEngine that wraps
// the OS-independent core (vietki::Engine) and renders composition as an
// underlined preedit, committing on a word break.
//
// Model (PHASE4.1 §2): IBus has no backspace/retype channel, so we ignore the
// core's KeyResult diff entirely and, after every key, read the full syllable
// via Engine::preedit() and push it as the preedit text. On a word break
// (space, punctuation, Enter, arrows, ...) we commit the preedit and let the
// break key pass through to the app.
#include "engine_ibus.h"

#include <glib.h>

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "config_ini.h"
#include "vietki/engine.h"
#include "vietki/macro.h"

using vietki::Config;
using vietki::Engine;
using vietki::KeyResult;
using vietki::Method;
using vietki::PreeditBackspace;
namespace linuxcfg = vietki::linuxcfg;

// ---------------------------------------------------------------------------
// Config: locate and read/write ~/.config/vietki/config.ini. The text format
// itself lives in config_ini.h/.cpp, which is free of IBus/GLib so it can be
// unit-tested on any platform; this section only resolves the path and moves
// bytes. On Linux only the general typing options apply (PHASE4.1 §4); the
// hotkey/exclusion/gaming keys used by the Windows/macOS shells are ignored.
// ---------------------------------------------------------------------------
namespace {

std::string configDir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) return std::string(xdg) + "/vietki";
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.config/vietki";
}

std::string configPath() { return configDir() + "/config.ini"; }

// "Gõ tắt" table. Its own file, not a section of config.ini: the table is
// hand-edited and shared between users, while saveCoreConfig() rewrites the whole
// of config.ini whenever a panel setting changes.
std::string macroPath() { return configDir() + "/macro.txt"; }

std::shared_ptr<const vietki::MacroTable> loadMacros() {
    auto table = std::make_shared<vietki::MacroTable>();
    std::ifstream in(macroPath(), std::ios::binary);
    if (!in) return table; // no file yet: an empty table, so nothing expands
    std::ostringstream buf;
    buf << in.rdbuf();
    *table = vietki::parseMacroFile(buf.str());
    return table;
}

// Cached table, shared by every engine instance (IBus may build one per input
// context) so the file is parsed once rather than per context.
std::shared_ptr<const vietki::MacroTable> g_macros;
bool g_macrosLoaded = false;
time_t g_macroMtime = 0;
off_t g_macroSize = -1;

// Re-read macro.txt when it changes on disk.
//
// Linux has no Settings window, so the table is edited in a text editor. Polling
// the file's timestamp on focus changes means the edit takes effect the next time
// the user switches app, instead of requiring `ibus restart`. Cost is one stat()
// per focus change, which is human-scale, not hot-path.
//
// mtime alone is not enough — an editor can save twice within the same second —
// so the size is part of the signature too. st_mtime and st_size are the two
// fields available without any feature macros; nanosecond precision would need
// st_mtim, which is not exposed under a strict -std=c++17.
std::shared_ptr<const vietki::MacroTable> currentMacros() {
    struct stat st = {};
    const bool present = ::stat(macroPath().c_str(), &st) == 0;
    const time_t mtime = present ? st.st_mtime : 0;
    const off_t size = present ? st.st_size : -1;

    if (g_macrosLoaded && mtime == g_macroMtime && size == g_macroSize)
        return g_macros;

    g_macros = loadMacros();
    g_macrosLoaded = true;
    g_macroMtime = mtime;
    g_macroSize = size;
    return g_macros;
}

Config loadCoreConfig() {
    std::ifstream in(configPath(), std::ios::binary);
    if (!in) return Config{}; // no file yet: defaults (Telex, Modern, spellCheck)
    std::ostringstream buf;
    buf << in.rdbuf();
    return linuxcfg::parseConfigIni(buf.str());
}

// Persist every field the Linux shell owns. Writing a temporary file and then
// renaming it over the target keeps the config atomic: truncating the live file
// in place means a crash mid-write leaves the user with an empty config and all
// settings silently back to defaults. rename(2) within one directory cannot
// produce a half-written file.
void saveCoreConfig(const Config& cfg) {
    const std::string dir = configDir();
    g_mkdir_with_parents(dir.c_str(), 0700);
    const std::string target = configPath();
    const std::string tmp = target + ".tmp";

    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) {
            g_warning("VietKi: cannot write %s; settings not saved.", tmp.c_str());
            return; // leave the existing config untouched
        }
        f << linuxcfg::serializeConfigIni(cfg);
        f.flush();
        if (!f) { // disk full, quota, ...
            g_warning("VietKi: failed writing %s; settings not saved.", tmp.c_str());
            f.close();
            std::remove(tmp.c_str());
            return;
        }
    } // close before renaming

    if (std::rename(tmp.c_str(), target.c_str()) != 0) {
        g_warning("VietKi: cannot replace %s; settings not saved.", target.c_str());
        std::remove(tmp.c_str());
    }
}

// UTF-32 (core) -> newly allocated UTF-8 (IBus). Caller g_free()s the result.
gchar* toUtf8(const std::u32string& s) {
    return g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(s.data()),
                          static_cast<glong>(s.size()), nullptr, nullptr, nullptr);
}

bool isComposeChar(gunichar c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

} // namespace

// ---------------------------------------------------------------------------
// GObject type
// ---------------------------------------------------------------------------
struct _IBusVietKiEngine {
    IBusEngine parent;

    Engine* core;
    IBusPropList* props;    // owned (one ref)
    IBusProperty* prop_vn;  // borrowed (owned by props)
    IBusProperty* prop_telex;
    IBusProperty* prop_vni;
};

struct _IBusVietKiEngineClass {
    IBusEngineClass parent;
};

G_DEFINE_TYPE(IBusVietKiEngine, ibus_vietki_engine, IBUS_TYPE_ENGINE)

// --- helpers ---------------------------------------------------------------
namespace {

void updatePreedit(IBusVietKiEngine* self) {
    IBusEngine* engine = IBUS_ENGINE(self);
    const std::u32string& pre = self->core->preedit();
    if (pre.empty()) {
        ibus_engine_hide_preedit_text(engine);
        return;
    }
    gchar* utf8 = toUtf8(pre);
    IBusText* text = ibus_text_new_from_string(utf8);
    guint len = static_cast<guint>(pre.size());
    ibus_text_append_attribute(text, IBUS_ATTR_TYPE_UNDERLINE,
                               IBUS_ATTR_UNDERLINE_SINGLE, 0, len);
    ibus_engine_update_preedit_text(engine, text, len, TRUE);
    g_free(utf8);
}

// Commit text to the application. A no-op for an empty string, so callers can
// pass an optional commit without checking first.
void commitText(IBusVietKiEngine* self, const std::u32string& s) {
    if (s.empty()) return;
    gchar* utf8 = toUtf8(s);
    IBusText* text = ibus_text_new_from_string(utf8);
    ibus_engine_commit_text(IBUS_ENGINE(self), text);
    g_free(utf8);
}

// Commit whatever is being composed (if anything) and clear the composition.
// Used for context breaks that are not word ends: focus loss, a Ctrl/Alt chord,
// an IME reset, a caret move. Never expands a "gõ tắt" abbreviation — rewriting
// the word underneath an arrow key or a focus change would be a surprise.
void commitAndReset(IBusVietKiEngine* self) {
    commitText(self, self->core->preedit());
    self->core->reset();
    ibus_engine_hide_preedit_text(IBUS_ENGINE(self));
}

// A word-break key finished the word: commit it, then let the key through.
//
// This is also where "gõ tắt" expands, and the preedit model makes that cheap:
// the composed text is not in the application yet, so there is nothing to delete
// and KeyResult::backspaces is irrelevant — committing the expansion *instead of*
// the preedit is the whole operation. The hook shells have to backspace over what
// they already typed; here we simply commit different text.
void commitWordBreak(IBusVietKiEngine* self) {
    const std::u32string typed = self->core->preedit(); // copy: onChar clears it
    const KeyResult r = self->core->onChar(0, /*isWordBreak=*/true);
    commitText(self, r.commit.empty() ? typed : r.commit);
    ibus_engine_hide_preedit_text(IBUS_ENGINE(self));
}

// Preedit-model Backspace: delete the last *glyph* of the composition.
//
// The core's onBackspace() must not be used here. Two of its branches clear the
// buffer and return swallow=false so the application deletes the glyph itself —
// correct for the Windows/macOS hook shells, where the text is already in the
// app, but destructive here: our text lives in the preedit, so a forwarded
// Backspace would delete previously committed text instead. onBackspacePreedit()
// keeps the deletion on our side and hands back glyphs to commit when the
// whole-word fix is off for this word (see PreeditBackspace in engine.h).
//
// This also replaces the old behaviour of popping one entry off the raw keystroke
// buffer and replaying it, which shrank the display by a keystroke rather than by
// a glyph ("ải" + Backspace showed "ai" instead of "ả").
gboolean handleBackspace(IBusVietKiEngine* self) {
    PreeditBackspace r = self->core->onBackspacePreedit();
    if (!r.handled) return FALSE; // nothing composing: the app deletes its own text
    commitText(self, r.commit);   // empty in the common case
    updatePreedit(self);          // renders the shortened composition, or hides it
    return TRUE;
}

void registerProperties(IBusVietKiEngine* self) {
    if (self->props) ibus_engine_register_properties(IBUS_ENGINE(self), self->props);
}

void buildProperties(IBusVietKiEngine* self) {
    const Config& cfg = self->core->config();
    self->props = ibus_prop_list_new();
    g_object_ref_sink(self->props);

    self->prop_vn = ibus_property_new(
        "InputMode", PROP_TYPE_TOGGLE,
        ibus_text_new_from_string("Tiếng Việt"), nullptr,
        ibus_text_new_from_string("Bật/tắt gõ tiếng Việt"),
        TRUE, TRUE,
        cfg.enabled ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED, nullptr);
    ibus_prop_list_append(self->props, self->prop_vn);

    const bool telex = cfg.method == Method::Telex;
    IBusPropList* methods = ibus_prop_list_new();
    self->prop_telex = ibus_property_new(
        "method.telex", PROP_TYPE_RADIO,
        ibus_text_new_from_string("Telex"), nullptr, nullptr, TRUE, TRUE,
        telex ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED, nullptr);
    self->prop_vni = ibus_property_new(
        "method.vni", PROP_TYPE_RADIO,
        ibus_text_new_from_string("VNI"), nullptr, nullptr, TRUE, TRUE,
        telex ? PROP_STATE_UNCHECKED : PROP_STATE_CHECKED, nullptr);
    ibus_prop_list_append(methods, self->prop_telex);
    ibus_prop_list_append(methods, self->prop_vni);

    IBusProperty* methodMenu = ibus_property_new(
        "method", PROP_TYPE_MENU,
        ibus_text_new_from_string("Kiểu gõ"), nullptr,
        ibus_text_new_from_string("Chọn kiểu gõ (Telex/VNI)"),
        TRUE, TRUE, PROP_STATE_UNCHECKED, methods);
    ibus_prop_list_append(self->props, methodMenu);
}

} // namespace

// --- vfuncs ----------------------------------------------------------------
static gboolean ibus_vietki_engine_process_key_event(IBusEngine* engine,
                                                      guint keyval, guint keycode,
                                                      guint modifiers) {
    // The hardware keycode is only useful for a per-key tally, and this shell has
    // no heat map: it belongs next to a settings UI, which an IBus engine has not
    // got. Composition is driven entirely by keyval.
    (void)keycode;
    IBusVietKiEngine* self = reinterpret_cast<IBusVietKiEngine*>(engine);

    // 1. Ignore key releases.
    if (modifiers & IBUS_RELEASE_MASK) return FALSE;

    // Master off: behave like a plain "English (US)" layout.
    if (!self->core->config().enabled) return FALSE;

    // 2. A Ctrl/Alt/Super/Meta chord is a shortcut, not typing: commit and let
    //    the app handle it. (Shift/CapsLock/NumLock alone are fine.)
    if (modifiers & (IBUS_CONTROL_MASK | IBUS_MOD1_MASK | IBUS_SUPER_MASK |
                     IBUS_HYPER_MASK | IBUS_META_MASK | IBUS_MOD4_MASK)) {
        commitAndReset(self);
        return FALSE;
    }

    // 5. Backspace: edit the preedit if composing, else pass through.
    if (keyval == IBUS_KEY_BackSpace) {
        return handleBackspace(self);
    }

    // 4a. Keys that finish a word — text follows them, so a "gõ tắt"
    //     abbreviation may expand. Commit, then pass the key through.
    switch (keyval) {
        case IBUS_KEY_space:
        case IBUS_KEY_Return:
        case IBUS_KEY_KP_Enter:
        case IBUS_KEY_Tab:
        case IBUS_KEY_ISO_Left_Tab:
            commitWordBreak(self);
            return FALSE;
        default:
            break;
    }

    // 4b. Keys that only move the caret or cancel: the composition ends, but
    //     nothing is rewritten.
    switch (keyval) {
        case IBUS_KEY_Escape:
        case IBUS_KEY_Left:  case IBUS_KEY_Right:
        case IBUS_KEY_Up:    case IBUS_KEY_Down:
        case IBUS_KEY_Home:  case IBUS_KEY_End:
        case IBUS_KEY_Page_Up: case IBUS_KEY_Page_Down:
        case IBUS_KEY_Delete: case IBUS_KEY_Insert:
            commitAndReset(self);
            return FALSE;
        default:
            break;
    }

    // 3. Map to a Unicode character.
    gunichar c = ibus_keyval_to_unicode(keyval);
    if (c == 0) {                 // function key etc.: not typing.
        commitAndReset(self);
        return FALSE;
    }
    if (!isComposeChar(c)) {       // punctuation/symbol: the word ends here.
        commitWordBreak(self);
        return FALSE;
    }

    // 6. A composing character: feed the core, refresh the preedit, swallow.
    self->core->onChar(static_cast<char32_t>(c), false);
    updatePreedit(self);
    return TRUE;
}

static void ibus_vietki_engine_focus_in(IBusEngine* engine) {
    IBusVietKiEngine* self = reinterpret_cast<IBusVietKiEngine*>(engine);
    self->core->reset();
    // Pick up an edited macro.txt here rather than only at startup, so changing
    // the table does not need `ibus restart`.
    self->core->setMacros(currentMacros());
    registerProperties(self);
    ibus_engine_hide_preedit_text(engine);
}

static void ibus_vietki_engine_focus_out(IBusEngine* engine) {
    commitAndReset(reinterpret_cast<IBusVietKiEngine*>(engine));
}

static void ibus_vietki_engine_reset(IBusEngine* engine) {
    commitAndReset(reinterpret_cast<IBusVietKiEngine*>(engine));
}

static void ibus_vietki_engine_enable(IBusEngine* engine) {
    IBusVietKiEngine* self = reinterpret_cast<IBusVietKiEngine*>(engine);
    self->core->reset();
    // Switching the input source away and back also re-reads the table, which is
    // the quickest way for a user to apply an edit deliberately.
    self->core->setMacros(currentMacros());
    registerProperties(self);
}

static void ibus_vietki_engine_disable(IBusEngine* engine) {
    commitAndReset(reinterpret_cast<IBusVietKiEngine*>(engine));
}

static void ibus_vietki_engine_property_activate(IBusEngine* engine,
                                                 const gchar* prop_name,
                                                 guint prop_state) {
    (void)prop_state;
    IBusVietKiEngine* self = reinterpret_cast<IBusVietKiEngine*>(engine);
    // Flush any in-progress word before switching settings, so it lands with
    // the old method and the preedit UI does not go stale.
    commitAndReset(self);
    Config cfg = self->core->config();

    if (g_strcmp0(prop_name, "InputMode") == 0) {
        cfg.enabled = !cfg.enabled;
        self->core->setConfig(cfg);
        ibus_property_set_state(
            self->prop_vn,
            cfg.enabled ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED);
        ibus_engine_update_property(engine, self->prop_vn);
        saveCoreConfig(cfg);
    } else if (g_strcmp0(prop_name, "method.telex") == 0 ||
               g_strcmp0(prop_name, "method.vni") == 0) {
        const bool telex = g_strcmp0(prop_name, "method.telex") == 0;
        cfg.method = telex ? Method::Telex : Method::VNI;
        self->core->setConfig(cfg);
        ibus_property_set_state(self->prop_telex,
                                telex ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED);
        ibus_property_set_state(self->prop_vni,
                                telex ? PROP_STATE_UNCHECKED : PROP_STATE_CHECKED);
        ibus_engine_update_property(engine, self->prop_telex);
        ibus_engine_update_property(engine, self->prop_vni);
        saveCoreConfig(cfg);
    }
}

// --- construction / teardown ----------------------------------------------
static void ibus_vietki_engine_init(IBusVietKiEngine* self) {
    self->core = new Engine(loadCoreConfig());
    // Shared cache; re-checked on every focus change (see currentMacros()).
    self->core->setMacros(currentMacros());
    self->props = nullptr;
    self->prop_vn = self->prop_telex = self->prop_vni = nullptr;
    buildProperties(self);
}

static void ibus_vietki_engine_finalize(GObject* object) {
    IBusVietKiEngine* self = reinterpret_cast<IBusVietKiEngine*>(object);
    delete self->core;
    self->core = nullptr;
    if (self->props) {
        g_object_unref(self->props);
        self->props = nullptr;
    }
    G_OBJECT_CLASS(ibus_vietki_engine_parent_class)->finalize(object);
}

static void ibus_vietki_engine_class_init(IBusVietKiEngineClass* klass) {
    GObjectClass* object_class = G_OBJECT_CLASS(klass);
    IBusEngineClass* engine_class = IBUS_ENGINE_CLASS(klass);

    object_class->finalize = ibus_vietki_engine_finalize;
    engine_class->process_key_event = ibus_vietki_engine_process_key_event;
    engine_class->focus_in = ibus_vietki_engine_focus_in;
    engine_class->focus_out = ibus_vietki_engine_focus_out;
    engine_class->reset = ibus_vietki_engine_reset;
    engine_class->enable = ibus_vietki_engine_enable;
    engine_class->disable = ibus_vietki_engine_disable;
    engine_class->property_activate = ibus_vietki_engine_property_activate;
}
