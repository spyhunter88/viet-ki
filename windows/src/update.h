// Checking for, downloading and installing a new VietKi build on Windows.
//
// The decisions (is this newer, which published file is ours) live in core's
// update.h and are unit-tested there; everything here is the Windows half:
// WinHTTP, SHA-256 through BCrypt, and the binary swap.
//
// The swap does not need a helper script. Windows refuses to *overwrite* a
// running .exe but allows *renaming* it, so the app renames itself out of the
// way, moves the new build into its place, launches it and quits. A .bat or
// .ps1 written to disk and executed would do the same thing while looking
// exactly like malware to every antivirus on the machine.
//
// Everything here is opt-out (AppConfig::updateCheck) and nothing is ever
// installed without the user pressing the button in the update dialog.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

#include "vietki/update.h"

namespace vietki::win {

// Command-line flag the freshly installed build is started with, followed by the
// old process id. main.cpp waits for that process to exit before taking the
// single-instance mutex — without it the new instance would find the mutex still
// held by the process that launched it and quit immediately.
constexpr wchar_t kUpdatedWaitArg[] = L"--updated-wait";

// The version of the running binary, read from its own VS_VERSION_INFO. Reading
// it rather than hardcoding it keeps the updater out of the "bump the number in
// five places" list in CMakeLists.txt.
vietki::update::Version runningVersion();
std::wstring runningVersionString();   // "0.6.2"

// Which build this machine wants: OS is fixed at compile time, the architecture
// is the *native* one, so an x64 build running on an ARM machine still offers
// the ARM build when there is one.
vietki::update::Target updateTarget();

// Housekeeping at startup: remove the "<exe>.old" a completed swap left behind,
// and the scratch directory the download used. Safe to call always; a machine
// that never updated has nothing to clean.
void cleanupAfterUpdate();

// Ask GitHub what the newest release is, on a worker thread. The answer arrives
// as WM_VIETKI_UPDATE_DONE on the message window, so the caller never blocks —
// a check must never stall the thread that owns the keyboard hook.
//
// `userInitiated` decides how quiet the outcome is: a manual check reports "you
// are up to date" and every error, the automatic daily one only speaks up when
// there is actually something to install.
void startUpdateCheck(bool userInitiated);

// WM_VIETKI_UPDATE_DONE handler (message thread). Takes ownership of lParam.
void onUpdateCheckDone(WPARAM userInitiated, LPARAM result);

// True while a check or download is in flight, so the Settings button can show
// it and a second check cannot be started on top of the first.
bool updateCheckInProgress();

// Whether an in-place update is even possible: it needs write access to the
// directory the .exe sits in. Under Program Files with the as_invoker manifest
// it is not, and the update dialog then offers the download page instead.
bool canSelfUpdate();

} // namespace vietki::win
