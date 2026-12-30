// SPDX-License-Identifier: GPL-2.0-or-later
// Frame hitches: core/tick.cpp times every main-loop iteration; modules add what their slow paths cost
// (perf::Add / perf::Scope). An iteration much longer than the typical one logs
// "perf: hitch N ms ... ours M ms: <what> ms (count), ..." so a stutter names its cause, or shows it was not ours.
// Game thread only.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::perf {

double NowMs();
// what must be a string literal (kept by pointer).
void Add(const char* what, double ms);

struct Scope {
  explicit Scope(const char* what) : what_(what), t0_(NowMs()) {}
  ~Scope() { Add(what_, NowMs() - t0_); }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;

 private:
  const char* what_;
  double t0_;
};

// The engine's CChitin::SynchronousUpdate of this iteration (world update and draw, our draw hooks inside it).
void EngineFrame(double ms);
// From the frame tick, at the start of each main-loop iteration.
void IterationStart(uint64_t frame);
// One line: "frames=.. hitches=.. worst=.. median=.. p99=.. p999=.. ours_worst=.. last=<the latest hitch line>".
std::string Summary();
void Reset();
// Every iteration as a line of logs/frames_<label>.csv until the recording stops (label "" = stop). tools/frames.py reads it.
bool Record(const std::string& label);
void InstallProbe();  // PSTF_Perf([reset]), PSTF_PerfRecord([label])

}  // namespace pstf::perf
