// SPDX-License-Identifier: GPL-2.0-or-later
// Read-aloud panel for new journal and bestiary entries: the queue and its clock (pure, unit-tested:
// tests/unit/test_narration.cpp). The adapter (narration.cpp) feeds it the time and what holds it, and carries out
// the one command a Step returns (play from an offset / stop). Nothing here touches the engine.
//
// Rules:
//  - a new entry waits `delay_ms` (the engine's "Journal updated" line comes first), then the next free slot;
//  - one plays at a time, the rest wait in order (the panel shows "+N");
//  - a dialogue, a fight, an area change, a cinematic, a menu screen, another voice (the mod's examine and screen-text
//    voices pause it before they play) or the player's Pause holds it: the voice stops and
//    remembers where it was; when nothing holds it any more it goes on from there after `resume_ms`;
//  - a voice that ends early without us stopping it was cut by another sound: it is held like a pause, not lost;
//  - Skip drops the entry being read, Close drops it and every waiting one;
//  - the same text is never queued twice.
#pragma once
#include <cstdint>
#include <deque>
#include <string>

#include "modules/voice/voice_speed_logic.h"

namespace pstf::voice {

enum class NarrKind : int { kJournal = 0, kBestiary = 1 };

// What holds the voice (bits).
enum NarrHold : uint32_t {
  kHoldUser = 1,       // Pause button
  kHoldDialogue = 2,   // a dialogue is up
  kHoldCombat = 4,     // the engine's battle state (battle music), or a turn-based fight runs
  kHoldChannel = 8,    // another voice is on the narration channel (examine line, journal-screen voice)
  kHoldScreen = 16,    // not on the world screen, or a menu of ours that speaks / rolls is up (journal, roll panel)
  kHoldTravel = 32,    // the area changed (or a game loaded) less than a moment ago
  kHoldScene = 64,     // a spell cinematic froze the world, or the engine is in cutscene mode
  kHoldVoice = 128,    // another voice of the mod (examine line, screen text) asked for the channel
};

// The panel steps out of the way (the entry stays, with its place in the voice) while a dialogue or a cinematic holds
// it, and while a fight does unless `hide_in_fight` is off ([tbc] hide_journal off in a turn-based fight). After a fight
// the panel is back at once and the voice goes on `resume_ms` later where it stopped. After a dialogue or a cinematic
// both wait `resume_ms` (NarrQueue::PanelHidden): from one node or dialogue to the next the engine has none for 30 to 160
// ms, and the panel flashed up in between.
inline bool NarrPanelHidden(uint32_t holds, bool hide_in_fight) {
  if (holds & (kHoldDialogue | kHoldScene)) return true;
  return hide_in_fight && (holds & kHoldCombat) != 0;
}

struct NarrItem {
  NarrKind kind = NarrKind::kJournal;
  int32_t text = -1;   // strref of the text read (VT<strref>.WAV)
  int32_t title = -1;  // strref shown as the title (quest / creature name), -1 none
  std::string image;   // bestiary picture (MOS), "" none
  uint64_t added_ms = 0;
};

struct NarrCommand {
  enum Op { kNone, kPlay, kStop } op = kNone;
  int32_t text = -1;
  uint32_t offset_ms = 0;  // kPlay: where to start
};

struct NarrTiming {
  uint32_t delay_ms = 3000;   // a new entry's wait
  uint32_t resume_ms = 1000;  // after a hold ends
  uint32_t gap_ms = 700;      // between two entries
  uint32_t start_ms = 400;    // a voice not playing this long after we started it was cut
  uint32_t end_ms = 300;      // a voice that stops this close to its end has ended (our clock runs a little behind)
};

class NarrQueue {
 public:
  explicit NarrQueue(NarrTiming t = {}) : t_(t) {}
  void SetDelay(uint32_t ms) { t_.delay_ms = ms; }  // entries queued from now on

  // False when that text is already being read or waiting.
  bool Add(NarrItem item, uint64_t now) {
    if (item.text < 0) return false;
    if (has_current_ && current_.text == item.text) return false;
    for (const NarrItem& q : wait_)
      if (q.text == item.text) return false;
    item.added_ms = now;
    wait_.push_back(std::move(item));
    return true;
  }

  // One call per frame. `holds` = NarrHold bits other than the user's; `sounding` = our voice is still audible
  // (only read while we think it plays). `length_ms` of a voice comes in with Started().
  NarrCommand Step(uint64_t now, uint32_t holds, bool sounding) {
    holds_ = (holds & ~kHoldUser) | (user_paused_ ? kHoldUser : 0u);
    if (holds_ & (kHoldDialogue | kHoldScene)) away_until_ = now + t_.resume_ms;
    NarrCommand c;
    if (has_current_ && playing_) {
      const uint64_t pos = Pos(now);
      if (length_ms_ && pos >= length_ms_) {  // read to the end
        Finish(now);
        return c;
      }
      if (holds_ != 0) {  // dialogue, fight, Pause: stop and keep the place
        base_ms_ = static_cast<uint32_t>(pos);
        playing_ = false;
        c.op = NarrCommand::kStop;
        c.text = current_.text;
        if (holds_ & ~kHoldUser) held_since_ = now;  // the player's own Pause goes on at once
        return c;
      }
      if (!sounding && now - since_ms_ >= t_.start_ms && length_ms_ && pos + t_.end_ms >= length_ms_) {
        Finish(now);  // it played out a moment before our clock said so
        return c;
      }
      if (!sounding && now - since_ms_ >= t_.start_ms) {  // cut by another sound: hold like a pause
        base_ms_ = static_cast<uint32_t>(pos);
        playing_ = false;
        held_since_ = now;
        ++cuts_;
        return c;
      }
      return c;
    }
    if (holds_ != 0) {
      if (holds_ & ~kHoldUser) held_since_ = now;
      return c;
    }
    if (now < held_since_ + t_.resume_ms || now < next_at_) return c;
    if (!has_current_) {
      if (wait_.empty() || now < wait_.front().added_ms + t_.delay_ms) return c;
      current_ = std::move(wait_.front());
      wait_.pop_front();
      has_current_ = true;
      base_ms_ = 0;
      length_ms_ = 0;
    }
    playing_ = true;
    since_ms_ = now;
    c.op = NarrCommand::kPlay;
    c.text = current_.text;
    c.offset_ms = base_ms_;
    return c;
  }

  // The voice was started: its whole length (0 = it did not play: the entry is dropped). Another length than before a hold:
  // the voice speed was changed meanwhile, and the place in it moves along.
  void Started(uint32_t length_ms, uint64_t now) {
    if (!has_current_) return;
    if (length_ms == 0) {
      Finish(now);
      return;
    }
    base_ms_ = SameSpot(base_ms_, length_ms_, length_ms);
    length_ms_ = length_ms;
  }

  // Pause / go on (the button).
  void TogglePause() { user_paused_ = !user_paused_; }
  bool UserPaused() const { return user_paused_; }

  // Skip: the entry being read is dropped, the next one starts after the gap. Returns the command to carry out.
  NarrCommand Skip(uint64_t now) {
    NarrCommand c;
    if (!has_current_) return c;
    if (playing_) {
      c.op = NarrCommand::kStop;
      c.text = current_.text;
    }
    Finish(now);
    user_paused_ = false;
    return c;
  }

  // Close: everything goes, nothing more is read until a new entry comes.
  NarrCommand Close(uint64_t now) {
    NarrCommand c = Skip(now);
    wait_.clear();
    return c;
  }

  // A game was loaded: nothing of the old one is read. No command: the caller stops the voice itself.
  void Reset() {
    has_current_ = playing_ = user_paused_ = false;
    wait_.clear();
    base_ms_ = length_ms_ = 0;
  }

  bool HasCurrent() const { return has_current_; }
  bool Playing() const { return playing_; }
  const NarrItem& Current() const { return current_; }
  size_t Waiting() const { return wait_.size(); }
  const NarrItem* WaitingAt(size_t i) const { return i < wait_.size() ? &wait_[i] : nullptr; }
  uint32_t Holds() const { return holds_; }
  bool PanelHidden(uint64_t now, bool hide_in_fight) const { return now < away_until_ || NarrPanelHidden(holds_, hide_in_fight); }
  uint32_t LengthMs() const { return length_ms_; }
  uint32_t Cuts() const { return cuts_; }
  // Where the voice is (ms into it), also while it is held.
  uint64_t Pos(uint64_t now) const {
    if (!has_current_) return 0;
    const uint64_t p = playing_ ? base_ms_ + (now - since_ms_) : base_ms_;
    return length_ms_ && p > length_ms_ ? length_ms_ : p;
  }

 private:
  void Finish(uint64_t now) {
    has_current_ = playing_ = false;
    base_ms_ = length_ms_ = 0;
    next_at_ = now + t_.gap_ms;
  }

  NarrTiming t_;
  std::deque<NarrItem> wait_;
  NarrItem current_;
  bool has_current_ = false, playing_ = false, user_paused_ = false;
  uint32_t base_ms_ = 0, length_ms_ = 0, holds_ = 0, cuts_ = 0;
  uint64_t since_ms_ = 0, held_since_ = 0, next_at_ = 0, away_until_ = 0;
};

// Area changes: held while there is no area (loading) and `settle_ms` after the area last changed, so the voice goes
// on once the new area is up and the travel sounds are over. The first area seen is not a change.
struct AreaWatch {
  uint64_t area = 0, changed_at = 0;
  bool known = false;
};
inline bool StepAreaWatch(AreaWatch& w, uint64_t area, uint64_t now, uint32_t settle_ms) {
  if (area == 0 || (w.known && area != w.area)) w.changed_at = now;
  if (area != 0) w.known = true;
  w.area = area;
  return area == 0 || (w.changed_at != 0 && now < w.changed_at + settle_ms);
}

// The panel's text window: which part of the text shows. `lines` = the text's wrapped lines, `shown` = how many fit,
// progress 0..1 of the voice, `at_least` = the first line the player moved to ("next lines"; the voice passes it by
// and the window follows the voice again). The voice reads the lines in order, so the window keeps the line being
// read on its second row (one line of context above it).
inline int NarrFirstLine(int lines, int shown, double progress, int at_least) {
  if (lines <= shown) return 0;
  if (progress < 0) progress = 0;
  if (progress > 1) progress = 1;
  const int reading = static_cast<int>(progress * lines);
  int first = reading - 1 > at_least ? reading - 1 : at_least;
  if (first < 0) first = 0;
  if (first > lines - shown) first = lines - shown;
  return first;
}

}  // namespace pstf::voice
