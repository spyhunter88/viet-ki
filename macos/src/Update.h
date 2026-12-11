// Update checking on macOS.
//
// This shell deliberately only *checks*: it tells the user a newer build exists
// and opens the download page. It does not replace its own bundle the way the
// Windows shell replaces its .exe, and that is not an oversight —
//
//   VietKi is ad-hoc signed (`codesign --sign -` in CMakeLists.txt), so every
//   build has a different code identity. macOS keys the Accessibility (TCC)
//   grant to that identity, so swapping the bundle underneath a running app
//   revokes the permission VietKi needs to see any keystroke at all. The user
//   would be left with an app that silently stops typing Vietnamese until they
//   walk back through System Settings — after an "update" that, to the system,
//   looks exactly like an app being replaced by a different one.
//
// Signing with a Developer ID (a stable Team ID) is what makes an in-place
// update safe here; until then, handing the user the .dmg is the honest option.
#pragma once

#include <string>

#include "vietki/update.h"

namespace vietki::mac {

// From CFBundleShortVersionString, so Info.plist stays the single source of the
// number on this platform.
vietki::update::Version runningVersion();
std::string runningVersionString();

// This machine's build identity. Reports the native architecture, so a VietKi
// running under Rosetta still points at the Apple Silicon build.
vietki::update::Target updateTarget();

// Ask GitHub for the newest release, asynchronously (NSURLSession). The result
// is handled on the main queue: an alert when there is something newer, and —
// only for a check the user asked for — a confirmation when there is not.
void startUpdateCheck(bool userInitiated);
bool updateCheckInProgress();

// Once-a-day check, called shortly after launch. Does nothing when the option is
// off or a check already succeeded within the last 24 hours.
void maybeStartDailyUpdateCheck();

// Open the project page in the browser (the "Trang GitHub" menu item).
void openRepoPage();

} // namespace vietki::mac
