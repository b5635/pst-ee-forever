# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/duration_follow.ps1 and its two Lua drivers must write exactly the lines of
docs/DURATION_AUDIT_RUNBOOK.md section 2, and the tool must accept every parameter the runbook's 3.6 commands use.
These are the static guards; the in-game run of row 1 in all three modes is the behavioural check (runbook gate A4)."""
import os, re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = open(os.path.join(ROOT, "tools", "duration_follow.ps1"), encoding="utf8").read()
TB = open(os.path.join(ROOT, "tests", "ingame", "duration_follow.lua"), encoding="utf8").read()
RT = open(os.path.join(ROOT, "tests", "ingame", "duration_follow_rt.lua"), encoding="utf8").read()
RUNBOOK = open(os.path.join(ROOT, "docs", "DURATION_AUDIT_RUNBOOK.md"), encoding="utf8").read()

PARAM_BLOCK = TOOL[TOOL.index("param("):TOOL.index("$ErrorActionPreference")]
PARAMS = set(re.findall(r"\$(\w+)", PARAM_BLOCK))


def test_tool_and_drivers_exist():
  assert os.path.isfile(os.path.join(ROOT, "tools", "duration_follow.ps1"))
  assert "pstfDuration" in TB and "pstfDuration" in RT


def test_tool_accepts_every_parameter_the_runbook_commands_use():
  used = set()
  for m in re.finditer(r"duration_follow\.ps1 ([^|\n]+)", RUNBOOK):
    used |= set(re.findall(r"(?:^|\s)-(\w+)", m.group(1)))
  used |= {"Mode"}  # 3.2 adds -Mode tb|rt|vanilla to every command
  missing = used - PARAMS
  assert not missing, f"runbook 3.6 uses parameters the tool does not have: {missing}"
  for want in ("Res", "Cast", "Owner", "Turns", "Mode", "Level", "Stats", "Saves", "FoeAttacks", "FoePre",
               "FoeHp", "OwnerHp", "CasterAttacks", "During", "Kill", "RtSeconds"):
    assert want in PARAMS, want


def test_mode_validate_set_and_output_path():
  assert re.search(r"\[ValidateSet\('tb', 'rt', 'vanilla'\)\]\[string\]\$Mode", TOOL)
  assert '"$Res.$Owner.$Mode.txt"' in TOOL  # build\duration\<RES>.<owner>.<mode>.txt
  assert "with_ini.ps1') -AllOff -Run" in TOOL  # vanilla = every switch off, the probes still work
  assert "deploy.ps1" not in TOOL  # F-05: deploy -Remove leaves no DLL, so no probes and no lines


def test_tb_driver_writes_the_runbook_lines():
  # Python's % is compatible with Lua string.format for these specifiers; the formatted samples are the
  # runbook section 2 lines with values filled in
  assert "STEP cast-turn on=%d icon=%s state=%X hp=%d stats=[%s]" in TB
  assert "STEP cast-turn on=1 icon=r6 state=0 hp=12 stats=[9,10]" == \
    "STEP cast-turn on=%d icon=%s state=%X hp=%d stats=[%s]" % (1, "r6", 0, 12, "9,10")
  assert "STEP other-turn %s on=%d icon=%s hp=%d" in TB
  assert "STEP other-turn Morte on=1 icon=r6 hp=12" == \
    "STEP other-turn %s on=%d icon=%s hp=%d" % ("Morte", 1, "r6", 12)
  assert "STEP own-turn %d on=%d icon=%s state=%X hp=%d hits=%d acted=%d lost=%d stats=[%s]" in TB
  assert "STEP own-turn 2 on=1 icon=r5 state=0 hp=12 hits=0 acted=1 lost=0 stats=[9,10]" == \
    "STEP own-turn %d on=%d icon=%s state=%X hp=%d hits=%d acted=%d lost=%d stats=[%s]" % (2, 1, "r5", 0, 12, 0, 1, 0, "9,10")
  assert "END own-turn %d" in TB and "END other-turn %s" in TB
  assert "PSTF_Note('duration: ' .. m)" in TB  # the tool's parser matches this prefix
  assert "PSTF_Note('TEST FAIL: duration: ' .. m)" in TB


def test_tb_driver_ends_only_after_the_effect_has_landed():
  # Regression guard (2026-12-28, Blessing SPPR101): a timing-0 buff can be put on by a round-clocked onset a
  # turn or two AFTER the cast, so on=0 at the cast turn means "not landed yet", not "gone". END must fire only
  # once the effect has been seen on (landed) and is then absent; the cast-turn sample alone can never show "gone".
  assert "landed = true" in TB                       # the flag is set when a sample shows the effect on
  assert TB.count("on == 0 and landed") >= 2         # both the own-turn and the other-turn END sites are gated
  assert "note('END cast-turn')" not in TB           # the old early-exit on on=0 at the cast turn is gone
  assert "landed = true" in RT                       # the real-time driver gates its DONE the same way


def test_tb_driver_finishes_when_the_owner_dies_in_the_cast_turn():
  # Deathbolt (row 62) kills the foe in the cast turn; it never gets an own turn, and the runbook says only the cast
  # turn counts. Without this the driver waited for own turns that never came and the launch timeout made it ERROR.
  assert "if h <= 0 then" in TB and "The owner died in the cast turn" in TB
  assert "note('DONE')" in TB


def test_a_turn_with_many_combatants_gets_a_long_enough_default_timeout():
  # Confusion (row 33) has 30+ combatants; 15 s a turn cut it off after own-turn 5 at its 8-turn limit.
  tool = open(os.path.join(ROOT, "tools", "duration_follow.ps1"), encoding="utf8").read()
  assert "60 + $Turns * 45" in tool


def test_tb_driver_forces_turn_based_and_moves_the_caster_not_the_foe():
  # turn_based=0 in the player's ini left every fight real-time and TBC's current -1 ("no fight"); the driver now
  # asks for turn-based. Moving the foe before the fight started real-time attacks (Swarm row 54), so the caster
  # goes next to the fixed foe on its own turn instead.
  assert "PSTF_CombatMode(1, 'duration tb')" in TB
  assert "game:GetPartyAI()" in TB
  assert "PSTF_EvalAs(caster, string.format('JumpToPoint" in TB
  assert "PSTF_EvalAs(foe, string.format('JumpToPoint" not in TB


def test_tb_driver_does_not_end_the_casters_turn_before_the_spell_resolves():
  # The pass-the-party-turns shortcut also hit the caster after it issued (the guard only skipped it before
  # issued): Prayer row 8 and Aid on Morte row 7 had Grace's turn ended 6 frames in, before the cast resolved.
  assert "not (id == caster and not castTurnOver)" in TB
  assert "not (id == caster and not issued)" not in TB
  # The caster's end request while the module settles the spell is rate-limited (the log showed one every tick).
  assert "frames - endAsked >= 15" in TB


def test_tb_driver_waits_for_the_level_before_starting_the_fight():
  # ChangeStat is queued; a fight start clears the party queue. All-spells checks the level before making the foe
  # hostile (rows 8/9 Prayer at level 14 failed with the fight started at frame 30 regardless).
  assert "local foeMade, madeFrame" in TB and "frames >= 30 and ready" in TB
  assert "PSTF_Stat(caster, st)" in TB and "caster level" in TB


def test_tb_driver_parks_other_hostiles_when_the_owner_is_a_foe():
  # Row 5 (Halo) picked another Hive thug with NearestEnemyOf; the fixed foe's stats stayed unchanged.
  # Park other hostiles away, never the fixed foe itself.
  assert "local parked" in TB
  assert "if not parked and F.owner == 'foe'" in TB
  assert "not isParty(w) and w ~= foe" in TB
  assert "parked the other hostiles away" in TB


def test_tb_driver_moves_the_caster_for_a_named_party_target():
  # Row 7 (Aid cast at "Morte") fizzled while row 6 (cast on Myself) worked; a named party target needs range too.
  # The area/self cast observed on an ally (row 2) must keep still (its cast has no named target, only Myself).
  assert "local partyOwner" in TB and "local castAtOwner" in TB and "local moveTo" in TB
  assert "string.find(F.cast or '', 'Myself'" in TB


def test_rt_driver_writes_the_runbook_lines():
  assert "RT %.1f on=%d icon=%s hp=%d stats=[%s]" in RT
  assert "RT 30.0 on=0 icon=none hp=12 stats=[]" == "RT %.1f on=%d icon=%s hp=%d stats=[%s]" % (30.0, 0, "none", 12, "")
  assert "PSTF_Note('duration: ' .. m)" in RT
  assert "PSTF_Note('TEST FAIL: duration: ' .. m)" in RT
  # Seconds come from the world clock, 15 ticks to a second. Counting pstfTestTick calls is wrong: it runs twice per
  # world tick, and the first driver reported every second twice (investigation F-11).
  assert "WORLD_TICKS = 15" in RT and "PSTF_WorldTicks()" in RT
  assert "(now - castAt) / WORLD_TICKS" in RT
  assert not re.search(r"frames\s*-\s*(castFrame|goneAt|lastEmit)", RT)
  # FX lines need PSTF_FxLog (plan P1): absent until it is built, and both drivers say so
  assert "PSTF_FxLog" in TB and "PSTF_FxLog" in RT


def test_drivers_follow_one_creature_at_a_time():
  # PSTF_TbcCurrent is who has the player's orders: with shared turns or a swarm that is not whose turn it is, and
  # Blessing looked two turns late (investigation F-09)
  follow = open(os.path.join(ROOT, "tests", "ingame", "spell_follow.lua"), encoding="utf8").read()
  for lua in (TB, follow):
    off, fight = lua.index("PSTF_SharedTurns(0)"), lua.index("PSTF_MakeEnemy(foe)")
    assert off < fight and lua.index("PSTF_Swarm(0)") < fight  # before the fight: kinds are given as a creature joins


def test_rt_driver_honours_the_set_up_parameters():
  # rows 37, 63 (-FoeHp) and 65 (-OwnerHp) cannot land without them in real time either
  for key in ("F.foeHp", "F.ownerHp", "F.pre", "F.kill"):
    assert key in RT, key
  # The attack-dependent rows (42, 45-47, 49, 51 with -FoeAttacks; 22 with -CasterAttacks) need the real-time
  # driver to make the foe hostile and issue the attack after the cast, as the turn-based driver does.
  for key in ("F.foeAttacks", "F.casterAttacks"):
    assert key in RT, key
  assert "PSTF_EvalAs(foe, 'Attack(' .. F.foeAttacks .. ')', 1)" in RT
  assert "PSTF_EvalAs(caster, 'Attack(NearestEnemyOf(Myself))', 1)" in RT


def test_rt_driver_makes_the_target_reachable_and_stops_party_ai():
  # Real time has no fight to reveal the save's foe (it is 536 px from the caster in 000000990): the cast at
  # NearestEnemyOf failed until the foe was moved next to the caster. The party's real-time AI also overrode the
  # queued cast. Both belong to the setup, not to the spell.
  assert "game:ToggleAI()" in RT and "game:GetPartyAI()" in RT
  assert "JumpToPoint" in RT and "F.owner == 'foe' or F.foeAttacks or F.casterAttacks" in RT


def test_every_probe_of_the_rt_driver_exists_with_combat_off():
  # -Mode vanilla runs with every switch off: what InstallTbc registers before its early return, the dev bridge's own
  # functions and PSTF_PartyNames (InstallParty, before its early return) are all there is (investigation F-12)
  def src(*p):
    return open(os.path.join(ROOT, "src", "modules", *p), encoding="utf8").read()
  tbc, party, dev = src("tbc", "tbc_module.cpp"), src("party", "party_module.cpp"), src("dev", "lua_bridge.cpp")
  start = tbc.index("bool InstallTbc(const IniMap& ini)")
  off = tbc[start:tbc.index("return false;", start)]
  start = party.index("void InstallParty(const IniMap& ini)")
  off += party[start:party.index("return;", start)]
  have = set(re.findall(r'AddLuaFunction\("(PSTF_\w+)"', off)) | set(re.findall(r'\{"(PSTF_\w+)"', dev))
  code = "\n".join(l.split("--")[0] for l in RT.splitlines())
  used = set(re.findall(r"\b(PSTF_\w+)\(", code))
  assert used and not used - have, used - have


def test_tool_parser_reads_the_drivers_output():
  # the engine logs a note as "HH:MM:SS.mmm lua note: duration: <line>"; the tool must recover <line>
  note_re = re.search(r"-match '(lua note: duration: \(\.\*\)\$)'", TOOL).group(1)
  fail_re = re.search(r"-match '(lua note: TEST FAIL: duration: \(\.\*\)\$)'", TOOL).group(1)
  for line in ("STEP cast-turn on=1 icon=r6 state=0 hp=12 stats=[9,10]",
               "STEP other-turn Morte on=1 icon=r6 hp=12",
               "STEP own-turn 2 on=1 icon=r5 state=0 hp=12 hits=0 acted=1 lost=0 stats=[9,10]",
               "END own-turn 7", "RT 30.0 on=0 icon=none hp=12 stats=[]", "DONE"):
    m = re.search(note_re, f"22:57:49.173 lua note: duration: {line}")
    assert m and m.group(1) == line, line
  m = re.search(fail_re, "22:57:49.173 lua note: TEST FAIL: duration: no fight")
  assert m and m.group(1) == "no fight"


def test_runbook_table_covers_what_the_drivers_write():
  # every non-FX line kind of section 2 must be produced by a driver (FX lines are P1, documented as absent)
  kinds = set(re.findall(r"^\| `(\w[\w-]*)", RUNBOOK, re.M))
  for k in ("STEP", "END", "RT", "DONE", "FX"):
    assert k in kinds, k


def test_each_run_uses_its_own_temporary_driver():
  # The temp Lua is written before the game lock is acquired. Two queued runs with one fixed path meant the waiting
  # run's game executed the other's configuration (F-21); $PID makes each file private.
  assert "tmp_duration_follow_$PID.lua" in TOOL and "tmp_duration_follow_rt_$PID.lua" in TOOL


def test_the_objects_debug_switch_logs_the_cast_turn_objects():
  # F-19: area clouds create secondary projectiles; -Objects dumps the caster's objects/projectiles and the owner's
  # effects at the end of the cast turn (game log, copied to .objects.txt while the lock is held).
  assert "Objects" in PARAMS and "objects = true" in TOOL
  assert "if F.objects then" in TB and "PSTF_Objects(caster)" in TB and "PSTF_ProjectilesOf(caster)" in TB
  # -AllObjects: the Acid cloud's source need not be the caster, so dump every object too.
  assert "AllObjects" in PARAMS and "allobjects = true" in TOOL and "PSTF_Objects(-2)" in TB


def test_the_tb_driver_does_not_step_out_of_melee_to_its_own_teleport_point():
  # F-28: at 2.2 ft the caster was moved to the 3.75 ft destination; that provoked an attack of
  # opportunity against Grace and the queued SpellNoDec was dropped at turn end (row 3 Curse).
  assert "if d <= 60 / 16 then" in TB
  assert "stays (%.1f ft from target" in TB
  assert "PSTF_EvalAs(caster, string.format('JumpToPoint([%d.%d])', fx + 60, fy), 1)" in TB


def test_the_rt_driver_accepts_a_stats_only_effect():
  # F-31: Halo/Prayer in real time have no parent/icon; their AC/hit stats are the only mark.
  assert "local stat0, statOnly = nil, false" in RT
  assert "local statChanged = stat0 ~= nil and st ~= stat0" in RT
  assert "elseif statChanged and not landed then" in RT
  assert "if st == stat0 then" in RT
  assert "no HP or stat change in 40 s" in RT


def test_the_effect_op_switch_follows_a_refreshed_stacked_effect():
  # Row 9 (Prayer on a foe): the 6 s op 379 is refreshed every round and the icon can vanish while the newest
  # effect is active; the opcode keeps the run going instead of ENDing at the old effect's icon.
  assert "EffectOp" in PARAMS and "effectOp = " in TOOL
  assert "PSTF_HasEffect(id, F.effectOp, 1)" in TB


def test_the_game_lock_is_held_while_the_log_is_read():
  # Several workspaces share the game. Without the outer lock another test can start between launch and the read and
  # overwrite pst_forever.log with its own (fresh!) log, which the freshness check alone cannot tell apart.
  assert "Enter-Game" in TOOL and "Exit-Game $gameLock" in TOOL
  assert TOOL.index("Enter-Game") < TOOL.index("Get-Content $log") < TOOL.index("Exit-Game $gameLock")


def test_a_failed_run_cannot_reuse_the_previous_modes_log():
  # The first -Mode vanilla run after -Mode rt found the game still closing, with_ini refused, and the tool read
  # the old rt log as a successful vanilla run. launch.ps1 now waits for the process; duration_follow.ps1 only
  # reads a log written after it started, so a refused/failed run reports ERROR instead of stale RT lines.
  launch = open(os.path.join(ROOT, "tools", "launch.ps1"), encoding="utf8").read()
  assert "Stop-Process -Id $p.Id" in launch and "if (-not $p.WaitForExit(10000))" in launch
  assert "$started = Get-Date" in TOOL and "LastWriteTimeUtc -ge $started.ToUniversalTime()" in TOOL
  assert "ERROR the run wrote no fresh log" in TOOL
