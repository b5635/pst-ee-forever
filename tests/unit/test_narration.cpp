// SPDX-License-Identifier: GPL-2.0-or-later
// Read-aloud panel queue (src/modules/voice/narration_queue.h).
#include "mini_test.h"
#include "modules/voice/narration.h"
#include "modules/voice/narration_queue.h"

using namespace pstf::voice;

namespace {

NarrItem Entry(int32_t text, NarrKind kind = NarrKind::kJournal) {
  NarrItem i;
  i.kind = kind;
  i.text = text;
  return i;
}

}  // namespace

TEST_CASE("narration: a new entry waits 3 s, then plays from the start") {
  NarrQueue q;
  CHECK(q.Add(Entry(100), 1000));
  CHECK(q.Step(3999, 0, false).op == NarrCommand::kNone);
  const NarrCommand c = q.Step(4000, 0, false);
  CHECK(c.op == NarrCommand::kPlay);
  CHECK(c.text == 100);
  CHECK(c.offset_ms == 0);
  q.Started(8000, 4000);
  CHECK(q.Pos(10000) == 6000);
  CHECK(q.Step(11999, 0, true).op == NarrCommand::kNone);
  CHECK(q.HasCurrent());
  q.Step(12000, 0, true);  // read to the end
  CHECK(!q.HasCurrent());
}

TEST_CASE("narration: the wait changed in the options panel counts from the next entry") {
  NarrQueue q;
  q.SetDelay(500);
  CHECK(q.Add(Entry(100), 1000));
  CHECK(q.Step(1499, 0, false).op == NarrCommand::kNone);
  CHECK(q.Step(1500, 0, false).op == NarrCommand::kPlay);
}

TEST_CASE("narration: the same text is never queued twice") {
  NarrQueue q;
  CHECK(q.Add(Entry(100), 0));
  CHECK(!q.Add(Entry(100), 10));
  q.Step(5000, 0, false);
  q.Started(3000, 5000);
  CHECK(!q.Add(Entry(100), 5100));  // being read
  CHECK(q.Add(Entry(101), 5100));
  CHECK(q.Waiting() == 1);
  CHECK(!q.Add(Entry(-1), 5100));
}

TEST_CASE("narration: entries stack and play in order with a gap") {
  NarrQueue q;
  q.Add(Entry(1), 0);
  q.Add(Entry(2, NarrKind::kBestiary), 100);
  q.Add(Entry(3), 200);
  CHECK(q.Step(5000, 0, false).text == 1);
  q.Started(1000, 5000);
  CHECK(q.Waiting() == 2);
  q.Step(6000, 0, true);  // 1 is over
  CHECK(q.Step(6600, 0, false).op == NarrCommand::kNone);  // gap 700 ms
  const NarrCommand c = q.Step(6700, 0, false);
  CHECK(c.text == 2);
  CHECK(q.Current().kind == NarrKind::kBestiary);
  CHECK(q.Waiting() == 1);
}

TEST_CASE("narration: a dialogue stops the voice, it goes on from there 1 s after") {
  NarrQueue q;
  q.Add(Entry(7), 0);
  q.Step(5000, 0, false);
  q.Started(10000, 5000);
  const NarrCommand stop = q.Step(8000, kHoldDialogue, true);
  CHECK(stop.op == NarrCommand::kStop);
  CHECK(q.Pos(20000) == 3000);  // held: the place stays
  CHECK(q.Step(30000, kHoldDialogue, false).op == NarrCommand::kNone);
  CHECK(q.Step(30999, 0, false).op == NarrCommand::kNone);
  const NarrCommand go = q.Step(31000, 0, false);
  CHECK(go.op == NarrCommand::kPlay);
  CHECK(go.offset_ms == 3000);
  q.Started(10000, 31000);
  CHECK(q.Pos(32000) == 4000);
}

TEST_CASE("narration: each hold stops it: fight, area change, cinematic, screens, other voices") {
  for (uint32_t h : {kHoldCombat, kHoldChannel, kHoldScreen, kHoldTravel, kHoldScene, kHoldVoice}) {
    NarrQueue q;
    q.Add(Entry(7), 0);
    q.Step(5000, 0, false);
    q.Started(10000, 5000);
    CHECK_MSG(q.Step(6000, h, true).op == NarrCommand::kStop, "hold stops");
    CHECK_MSG(q.Step(6500, 0, false).op == NarrCommand::kNone, "waits");
    const NarrCommand go = q.Step(7000, 0, false);
    CHECK_MSG(go.op == NarrCommand::kPlay && go.offset_ms == 1000, "goes on where it was");
  }
}

TEST_CASE("narration: the panel hides in a fight, a dialogue or a cinematic, not for the other holds") {
  CHECK(!NarrPanelHidden(0, true));
  CHECK(NarrPanelHidden(kHoldCombat, true));
  CHECK(NarrPanelHidden(kHoldCombat | kHoldUser, true));
  CHECK(!NarrPanelHidden(kHoldCombat, false));  // [tbc] hide_journal off: up, held
  CHECK(NarrPanelHidden(kHoldDialogue, false));
  CHECK(NarrPanelHidden(kHoldScene, false));
  for (uint32_t h : {kHoldUser, kHoldChannel, kHoldScreen, kHoldTravel, kHoldVoice}) CHECK(!NarrPanelHidden(h, true));
}

TEST_CASE("narration: a fight hides the panel and holds the voice; after it, back where it was") {
  NarrQueue q;
  q.Add(Entry(7), 0);
  q.Step(5000, 0, false);
  q.Started(10000, 5000);
  CHECK(q.Step(8000, kHoldCombat, true).op == NarrCommand::kStop);
  CHECK(q.HasCurrent());  // the entry stays while the panel is hidden
  CHECK(NarrPanelHidden(q.Holds(), true));
  CHECK(q.Step(60000, kHoldCombat, false).op == NarrCommand::kNone);
  CHECK(q.Step(60500, 0, false).op == NarrCommand::kNone);
  CHECK(!NarrPanelHidden(q.Holds(), true));  // the panel is back as soon as the fight is over
  const NarrCommand go = q.Step(61500, 0, false);
  CHECK(go.op == NarrCommand::kPlay);
  CHECK(go.offset_ms == 3000);
}

TEST_CASE("narration: the panel stays away between two nodes of a dialogue and comes back with the voice") {
  NarrQueue q;
  q.Add(Entry(7), 0);
  q.Step(5000, 0, false);
  q.Started(10000, 5000);
  CHECK(!q.PanelHidden(6000, true));
  q.Step(8000, kHoldDialogue, true);
  CHECK(q.PanelHidden(8000, true));
  for (uint64_t t = 8010; t <= 8170; t += 10) {  // the engine has no dialogue for up to 161 ms (measured)
    q.Step(t, 0, false);
    CHECK(q.PanelHidden(t, true));
  }
  q.Step(8180, kHoldDialogue, false);  // the next node
  CHECK(q.Step(9179, 0, false).op == NarrCommand::kNone);
  CHECK(q.PanelHidden(9179, true));
  CHECK(q.Step(9180, 0, false).op == NarrCommand::kPlay);
  CHECK(!q.PanelHidden(9180, true));
  q.Started(10000, 9180);
  q.Step(9500, kHoldCombat, true);
  CHECK(q.PanelHidden(9500, true));
  q.Step(9510, 0, false);
  CHECK(!q.PanelHidden(9510, true));  // after a fight: at once, as before
}

TEST_CASE("narration: a new entry added during a hold waits for it") {
  NarrQueue q;
  q.Add(Entry(9), 0);
  CHECK(q.Step(8000, kHoldDialogue, false).op == NarrCommand::kNone);
  CHECK(q.Step(8999, 0, false).op == NarrCommand::kNone);  // 1 s after the dialogue
  CHECK(q.Step(9000, 0, false).text == 9);
}

TEST_CASE("narration: the player's Pause stops it and Play goes on at once") {
  NarrQueue q;
  q.Add(Entry(5), 0);
  q.Step(5000, 0, false);
  q.Started(9000, 5000);
  q.TogglePause();
  CHECK(q.UserPaused());
  CHECK(q.Step(7000, 0, true).op == NarrCommand::kStop);
  CHECK((q.Holds() & kHoldUser) != 0);
  CHECK(q.Step(60000, 0, false).op == NarrCommand::kNone);
  q.TogglePause();
  const NarrCommand go = q.Step(60001, 0, false);
  CHECK(go.op == NarrCommand::kPlay);
  CHECK(go.offset_ms == 2000);
}

TEST_CASE("narration: a voice cut by another sound keeps its place") {
  NarrQueue q;
  q.Add(Entry(5), 0);
  q.Step(5000, 0, false);
  q.Started(9000, 5000);
  CHECK(q.Step(5200, 0, false).op == NarrCommand::kNone);  // just started: not audible yet is fine
  CHECK(q.Playing());
  CHECK(q.Step(6500, 0, false).op == NarrCommand::kNone);  // gone: cut
  CHECK(!q.Playing());
  CHECK(q.Cuts() == 1);
  CHECK(q.Step(7000, kHoldChannel, false).op == NarrCommand::kNone);  // the examine line plays
  const NarrCommand go = q.Step(8000, 0, false);
  CHECK(go.op == NarrCommand::kPlay);
  CHECK(go.offset_ms == 1500);
}

TEST_CASE("narration: a voice that stops in its last moment has ended, it is not cut") {
  NarrQueue q;
  q.Add(Entry(5), 0);
  q.Add(Entry(6), 0);
  q.Step(5000, 0, false);
  q.Started(8160, 5000);
  CHECK(q.Step(13156, 0, false).op == NarrCommand::kNone);  // 4 ms before our clock's end, the sound is over
  CHECK(!q.HasCurrent());
  CHECK(q.Cuts() == 0);
  CHECK(q.Step(13856, 0, false).text == 6);  // the next one, not the last 4 ms again
}

TEST_CASE("narration: Skip goes to the next entry, Close drops them all") {
  NarrQueue q;
  q.Add(Entry(1), 0);
  q.Add(Entry(2), 0);
  q.Add(Entry(3), 0);
  q.Step(5000, 0, false);
  q.Started(9000, 5000);
  CHECK(q.Skip(6000).op == NarrCommand::kStop);
  CHECK(q.Step(6700, 0, false).text == 2);
  q.Started(9000, 6700);
  const NarrCommand c = q.Close(7000);
  CHECK(c.op == NarrCommand::kStop);
  CHECK(c.text == 2);
  CHECK(!q.HasCurrent());
  CHECK(q.Waiting() == 0);
  CHECK(q.Step(20000, 0, false).op == NarrCommand::kNone);
  CHECK(q.Add(Entry(2), 20000));  // a later entry plays again
}

TEST_CASE("narration: a voice that does not play is dropped") {
  NarrQueue q;
  q.Add(Entry(1), 0);
  q.Add(Entry(2), 0);
  q.Step(5000, 0, false);
  q.Started(0, 5000);
  CHECK(!q.HasCurrent());
  CHECK(q.Step(5700, 0, false).text == 2);
}

TEST_CASE("narration: an area change holds until it settles; the first area is no change") {
  AreaWatch w;
  CHECK(!StepAreaWatch(w, 0xA000, 100, 1500));
  CHECK(!StepAreaWatch(w, 0xA000, 5000, 1500));
  CHECK(StepAreaWatch(w, 0, 6000, 1500));  // loading
  CHECK(StepAreaWatch(w, 0xB000, 6100, 1500));
  CHECK(StepAreaWatch(w, 0xB000, 7599, 1500));
  CHECK(!StepAreaWatch(w, 0xB000, 7600, 1500));
}

TEST_CASE("narration: the text window follows the voice, Next lines looks ahead") {
  CHECK(NarrFirstLine(3, 4, 0.5, 0) == 0);  // fits
  CHECK(NarrFirstLine(10, 4, 0.0, 0) == 0);
  CHECK(NarrFirstLine(10, 4, 0.35, 0) == 2);  // reading line 3 -> it is on row 2
  CHECK(NarrFirstLine(10, 4, 1.0, 0) == 6);
  CHECK(NarrFirstLine(10, 4, 0.0, 3) == 3);  // the player moved on 3 lines
  CHECK(NarrFirstLine(10, 4, 0.75, 3) == 6);  // the voice passed it: the window follows the voice
  CHECK(NarrFirstLine(10, 4, 0.5, 8) == 6);  // never past the end
}

TEST_CASE("narration: only the engine's own new journal entries are read") {
  CHECK(IsNewJournalEntry(true, false, false));
  CHECK(!IsNewJournalEntry(false, false, false));  // a load replays the saved ones
  CHECK(!IsNewJournalEntry(true, true, false));    // onSetGlobal: the Quests tab
  CHECK(!IsNewJournalEntry(true, false, true));    // the player's own note
}
