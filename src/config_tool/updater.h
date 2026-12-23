// SPDX-License-Identifier: GPL-2.0-or-later
// Update check and install for the options window. The check and the download run on a worker thread and post
// kMsgUpdate to the window; the install runs on the window's thread (it may replace this very exe: the running one is
// renamed to .old first and deleted at the next start). Only the mod zip of a GitHub release is fetched (its SHA-256
// from GitHub is checked), unpacked with Windows' own tar.exe, and only the mod's own files are copied (SafeInstallPath).
#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "core/update_logic.h"

namespace upd {

constexpr UINT kMsgUpdate = WM_APP + 7;

enum class State { Idle, Checking, UpToDate, Available, Downloading, Ready, Installing, Failed };

struct Status {
  State state = State::Idle;
  bool manual = false;          // the user asked: say "up to date" / show a failure even with no update
  pstf::ReleaseInfo rel;        // valid from Available on
  long long got = 0, total = 0; // download progress
  std::wstring error;           // Failed: what went wrong
  // Every release since this build, newest first. The latest one's notes are there as soon as the state is Available;
  // the ones between arrive a moment later from a second request (notes_done; it may fail, then only the latest shows).
  std::shared_ptr<const std::vector<pstf::ReleaseNotes>> notes;
  bool notes_done = false;
};

const char* Version();          // this build's version (the git tag it was built from)
Status Get();
void Check(HWND notify, bool manual);   // ask GitHub for the latest release
void Download(HWND notify);             // fetch + verify + unpack the Available release
// Copy the unpacked files into the game folder. false + err = nothing usable was written (or part: err says).
bool Install(const std::wstring& game, std::wstring* err);
void Dismiss();                          // back to Idle (the band goes away)
void CleanupOld(const std::wstring& game);  // delete the exe a previous update renamed

// Probes (command line): print the check / install a zip from disk. Exit codes as main.cpp documents.
int CliCheck(void (*print)(const std::wstring&));
int CliInstallZip(const std::wstring& zip, const std::wstring& game, void (*print)(const std::wstring&));

bool GameRunning();

}  // namespace upd
