// SPDX-License-Identifier: GPL-2.0-or-later
// Faults of the game itself that close it. Two are in the native Linux Torment only. Its compiler turned slips in the
// game's source into code that cannot work:
//  - CMessageColorReset::Run reads one byte past an array of seven, and the loop lost its end test: a joining player's game ran through
//    its memory until it crashed, and so did a single player's after Bandages used on the inventory screen (their short colour glow).
//  - CBaldurMessage::OnUpdateCharacterSlotReply copies 4 bytes into a 2-byte number, and the checked memcpy closes the game: the host's,
//    as soon as the party of two players changes area.
// tools/linux_symbols.tsv has the places. A scan of the whole program found no other loop or copy like these.
// The third is in both games: a creature's new body (opcode 53, our Customize) is asked for the sound of its action before any
// action was set, and its constructor leaves the number of sounds unset. A big leftover number there reads far outside.
// The fourth too: the music is stopped softly while no song is loaded, or a song's file does not open. The engine then fills the
// music's buffers with silence and asks for the frequency and the position of file number 0. Windows reads 224 GB past its table (crash
// Torment.exe+47A22D, then +47AA7D), Linux just before it (some number).
#pragma once
#include <cstdint>

namespace pstf::engine {

bool InstallLinuxFixes();  // always, with or without [mp]; true = both in, or nothing to do (Windows)

bool InstallActionSoundFix();  // both games

bool InstallMusicFix();  // both games, always
// Probe: on 0/1 (-1 = leave; 0 = the engine's own way: the next such stop closes the Windows game); how often there was no file.
void MusicFix(int set, bool* on, uint64_t* caught);

// The engine asks a walking Planescape body for its step (GetSndWalk) and plays that sound at its feet. step(animation id, search map
// terrain, name): writes a resource name of at most 7 letters ("" = silent) and says true, or false = the engine's own WAL_nn.
// One step every `walk` ticks, every `run` ticks while the run cycle shows: the engine has no number for these
// bodies (-1) and plays one on every tick.
// false = the bytes differ, the engine's own steps for everybody.
using StepFn = bool (*)(int anim_id, int terrain, char* name);
bool InstallSteps(StepFn step, int walk, int run);
// Probe: on 0/1 (-1 = leave); how often an unset number was caught.
void ActionSoundFix(int set, bool* on, uint64_t* caught);
// Test: gives the creature's body a leftover number of sounds, played on `frame` of its animation. false = no such creature.
bool SpoilActionSounds(int32_t id, int32_t count, int32_t frame);

}  // namespace pstf::engine
