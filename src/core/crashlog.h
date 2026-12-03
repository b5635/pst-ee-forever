// SPDX-License-Identifier: GPL-2.0-or-later
// Crash diagnostics. The engine writes its own minidumps (Documents\Infinity Engine - Enhanced
// Edition\crash, read them with tools/crash.py or cdb); this adds a line in OUR log for every fatal-kind
// exception (first chance): code, address as module+RVA, registers and the code pointers on the
// stack. pst_forever.dll RVAs resolve with build/Release/pst_forever.map (tools/crash.py --rva).
#pragma once
#include <cstdint>

namespace pstf {

void InstallCrashLog();

// One line with the loaded modules that are not Windows', ours or the game's: another mod's DLL (EEex), an overlay. A
// crash report then shows who else is in the process.
void LogOtherModules();

// Runs fn(arg) and swallows a hardware exception (SEH). Returns false if it faulted; the fault was
// logged by the crash log as well. For our own per-frame code: a bug turns the feature off instead of
// taking the game down.
bool GuardedCall(void (*fn)(uint64_t), uint64_t arg, uint32_t* code = nullptr);

// Test-only fault injection (coverage plan G22 S179): env PSTF_FAULT=site:index[:frame] (site tick | pre | overlay |
// composite | floor; index = the handler's registration index, logged when it is added; frame = the site's call
// count, default 600). True once, at that call: the site then runs a function that faults inside its GuardedCall.
bool FaultWanted(const char* site, int index, uint64_t count);
// A guarded body that faults (a write through a null pointer).
void InjectedFault(uint64_t);

}  // namespace pstf
