// VietKi Linux shell — config.ini parsing/serialization.
//
// Kept free of IBus, GLib and file I/O so the whole of it can be unit-tested on
// any platform (it is compiled into vietki_tests as well as into the engine —
// see CMakeLists.txt). The engine shell owns path resolution and the actual
// read/write; this header owns only the text format.
//
// On Linux only the general typing options apply (PHASE4.1 §4); the
// hotkey/exclusion/gaming keys used by the Windows/macOS shells are ignored.
#pragma once

#include <string>

#include "vietki/engine.h"

namespace vietki {
namespace linuxcfg {

// Parse the contents of a config.ini. Accepts [General] (canonical) as well as
// the legacy [Caidat]/[Settings] section names; every other section is ignored.
// Any key that is absent or unparseable keeps its Config default, so a truncated
// or hand-mangled file degrades to defaults instead of failing.
Config parseConfigIni(const std::string& text);

// Render every field the Linux shell owns, with a header documenting the format.
// Must stay a superset of what parseConfigIni() reads: a key that can be read but
// not written is silently erased on the next save, which is exactly the bug this
// pairing exists to prevent.
std::string serializeConfigIni(const Config& cfg);

} // namespace linuxcfg
} // namespace vietki
