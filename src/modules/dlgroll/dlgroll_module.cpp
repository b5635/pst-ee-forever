// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/dlgroll/dlgroll_module.h"
#include "modules/dlgroll/dlgroll_menu.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/dialog.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "platform/platform.h"
#include "modules/dev/lua_bridge.h"
#include "modules/dlgroll/dialog_lists.h"
#include "modules/dlgroll/roll_logic.h"
#include "modules/net/net_bus.h"
#include "modules/rolls/roll_panel.h"
#include "modules/rolls/roll_sync.h"

namespace pstf::dlgroll {
namespace {

enum class State { Locked, Failed, Won, Shown };  // Shown: rolls are off, the row is only there to be seen

struct Roll {
  int index = 0;
  int32_t strref = -1;
  int stat = 0;
  int ability = 0;  // the Protagonist's value when the node was shown
  int need = 0;
  int dc = 0;
  int mod = 0;
  State state = State::Locked;
  bool rolled = false;
  int natural = 0, total = 0;
  Outcome outcome = Outcome::Fail;
};

struct G {
  bool on = false;    // the replies can be rolled for
  bool show = false;  // without rolls: list them anyway, greyed out
  bool text = true;   // with their own words (false: dots)
  bool one = true;    // a reply that comes for a low and a high ability is one line (pstfDlgTwin)
  bool sounds = true;
  uint32_t node = 0;
  std::vector<Roll> rolls;
  std::vector<std::pair<int, int>> wins;  // abilities this node now counts as {stat, value}
  rolls::NetRollRows far;                 // another player's list, until our engine shows that node
  int32_t far_from = 0;
  std::vector<int32_t> watched;           // the replies of the node our engine shows while another player picks
} g;

const char* OneLua() { return g.one ? "pstfDlg.one = true " : "pstfDlg.one = false "; }

Roll* FindRoll(int index) {
  for (auto& r : g.rolls)
    if (r.index == index) return &r;
  return nullptr;
}

const char* StateName(State s) {
  switch (s) {
    case State::Locked: return "locked";
    case State::Failed: return "failed";
    case State::Shown: return "shown";
    default: return "won";
  }
}

std::string RollLua(const Roll& r) {
  const Ability* a = FindAbility(r.stat);
  char b[512];
  std::snprintf(b, sizeof b,
                "{i=%d,strref=%d,stat=%d,ab=%s,ids=%s,card=%d,cur=%d,mod=%d,need=%d,dc=%d,state='%s'}", r.index, r.strref, r.stat,
                engine::LuaQuote(a ? AbilityLabel(*a) : "?").c_str(), engine::LuaQuote(a ? a->ids : "?").c_str(),
                a ? a->card : 0, r.ability, r.mod, r.need, r.dc, StateName(r.state));
  return b;
}

void RunLua(const std::string& code, const char* what) {
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) Log("dlgroll: %s failed: %s", what, err.c_str());
}

// Multiplayer: every PC's engine shows the node, one player picks. That PC makes the rolls and tells the others its list
// (their clicks are votes).
void TellRows() {
  rolls::NetRollRows m;
  if (!g.rolls.empty())
    for (const auto& r : engine::DialogReplies()) {
      const Roll* roll = FindRoll(r.index);
      if (r.number > 0) m.rows.push_back({r.strref, static_cast<uint32_t>(r.number), roll && roll->state == State::Won ? static_cast<uint32_t>(roll->stat) : 0u, false});
      else if (roll && roll->state != State::Won) m.rows.push_back({r.strref, 0, static_cast<uint32_t>(roll->stat), roll->state == State::Failed});
    }
  if (!m.rows.empty()) net::Send(m.Pack());
}
// The rows go up once this PC's engine shows that node too: its own message may come later than ours.
void ShowFarRows() {
  if (g.far.rows.empty()) return;
  std::string list;
  for (const auto& x : g.far.rows) {
    bool here = false;
    for (int32_t s : g.watched) here = here || s == x.strref;
    if (!here) return;
    const Ability* a = x.stat ? FindAbility(static_cast<int>(x.stat)) : nullptr;
    list += "{strref=" + std::to_string(x.strref) + ",n=" + std::to_string(x.number) +
            (a ? ",ab=" + engine::LuaQuote(AbilityLabel(*a)) : std::string()) + (x.failed ? ",state='failed'" : ",state='locked'") + "},";
  }
  Log("dlgroll: player %d picks: %zu rows with rolls among them", g.far_from, g.far.rows.size());
  char cols[64];
  std::snprintf(cols, sizeof cols, "%u, %u", engine::DialogNumberColor(), engine::DialogTextColor());
  RunLua(std::string(OneLua()) + "pstfDlgFar({" + list + "}, " + cols + ")", "another player's rows");
  g.far.rows.clear();
}
void OnRows(int32_t from, net::NetReader& r) {
  rolls::NetRollRows m;
  if (!m.Read(r)) return;
  if (engine::DialogNodeSerial() && engine::DialogPicksHere()) return Log("dlgroll: rows from player %d, but the replies are picked here", from);
  g.far = m, g.far_from = from;
  ShowFarRows();
}

// After every node: the replies the engine hid only because of an ability get a roll row.
void OnShown() {
  g.node = engine::DialogNodeSerial();
  g.rolls.clear();
  g.wins.clear();
  g.watched.clear();
  if (!g.node || !(g.on || g.show)) return;
  if (net::Online() && !engine::DialogPicksHere()) {  // (this engine forgets the node again as soon as it is drawn)
    for (const auto& r : engine::DialogReplies()) g.watched.push_back(r.strref);
    return ShowFarRows();
  }
  for (const auto& r : engine::DialogReplies()) {
    if (!(r.flags & 1) || !(r.flags & 2) || r.number != -1) continue;
    for (int stat : CheckedAbilities(r.cond)) {
      const int cur = engine::ProtagonistAbility(stat);
      if (cur < 0) continue;
      const int need = NeededValue(cur, [&](int v) { return engine::DialogReplyHolds(r.index, stat, v) == 1; });
      if (need < 0) continue;
      Roll x;
      x.index = r.index;
      x.strref = r.strref;
      x.stat = stat;
      x.ability = cur;
      x.need = need;
      x.dc = Dc(need);
      x.mod = Modifier(cur);
      x.state = g.on ? State::Locked : State::Shown;
      g.rolls.push_back(x);
      const Ability* a = FindAbility(stat);
      Log("dlgroll: node %u reply %d: %s %d needed (has %d): DC %d, modifier %+d%s", g.node, r.index, a ? a->ids : "?",
          need, cur, x.dc, x.mod, g.on ? "" : " (rolls are off: only shown)");
      break;
    }
  }
  std::string list;
  for (const auto& r : g.rolls) list += RollLua(r) + ",";
  std::string open;  // the replies the engine lists: the same words are not shown twice (pstfDlgTwin)
  if (!g.rolls.empty())
    for (const auto& r : engine::DialogReplies())
      if (r.number > 0) open += "{i=" + std::to_string(r.index) + ",strref=" + std::to_string(r.strref) + "},";
  RunLua(std::string(OneLua()) + "pstfDlgShown(" + std::to_string(g.node) + ", {" + list + "}, {" + open + "})", "row insert");
  TellRows();
}

// The node's replies again, with the abilities won set: numbers for the engine, rows for the list.
void Rebuild() {
  std::string list;
  int n = 0;
  for (const auto& r : engine::DialogReplies()) {
    const int holds = engine::DialogReplyHoldsWith(r.index, g.wins);
    Roll* roll = FindRoll(r.index);
    if (holds == 1 && (r.flags & 1)) {
      ++n;
      engine::SetDialogReplyNumber(r.index, n);
      const Ability* a = roll && roll->state == State::Won ? FindAbility(roll->stat) : nullptr;
      list += "{i=" + std::to_string(r.index) + ",n=" + std::to_string(n) + ",strref=" + std::to_string(r.strref) +
              (a ? ",won=" + engine::LuaQuote(a->name) : std::string()) + "},";
      continue;
    }
    engine::SetDialogReplyNumber(r.index, -1);
    if (roll && roll->state != State::Won) list += "{i=" + std::to_string(r.index) + ",roll=true},";
  }
  char cols[64];
  std::snprintf(cols, sizeof cols, "%u, %u", engine::DialogNumberColor(), engine::DialogTextColor());
  RunLua(std::string(OneLua()) + "pstfDlgRebuild(" + std::to_string(g.node) + ", {" + list + "}, " + cols + ")", "rebuild");
  Log("dlgroll: node %u rebuilt with %zu ability override(s): %d replies", g.node, g.wins.size(), n);
  TellRows();
}

// --- Lua ------------------------------------------------------------------------------------------------
// PSTF_DlgRoll(index) -> natural, total, outcome (0 fail, 1 success, 2 critical fail, 3 critical success);
// -1 when the reply cannot be rolled. Plays the result sound (it carries the whole roll's cues).
int __cdecl LuaRoll(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  Roll* r = engine::DialogNodeSerial() == g.node ? FindRoll(i) : nullptr;
  if (!r || r->state != State::Locked || r->rolled) {
    engine::LuaPushNumber(L, -1);
    return 1;
  }
  const rolls::D20 d = rolls::RollD20(r->mod, r->dc);
  r->rolled = true;
  r->natural = d.natural;
  r->total = d.total;
  r->outcome = d.outcome;
  const Ability* a = FindAbility(r->stat);
  Log("dlgroll: roll %s reply %d: d20 %d %+d = %d vs DC %d -> %s", a ? a->ids : "?", i, d.natural, r->mod, r->total,
      r->dc, rolls::OutcomeName(r->outcome));
  if (g.sounds) rolls::PlayRollSound(Succeeded(r->outcome), "dlgroll");
  engine::LuaPushNumber(L, d.natural);
  engine::LuaPushNumber(L, r->total);
  engine::LuaPushNumber(L, static_cast<int>(r->outcome));
  return 3;
}

// PSTF_DlgDone(index): the panel closed after a roll; a win reopens the node's replies with the ability.
int __cdecl LuaDone(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  Roll* r = engine::DialogNodeSerial() == g.node ? FindRoll(i) : nullptr;
  if (!r || !r->rolled || r->state != State::Locked) {
    engine::LuaPushBool(L, false);
    return 1;
  }
  if (Succeeded(r->outcome)) {
    r->state = State::Won;
    bool have = false;
    for (auto& w : g.wins)
      if (w.first == r->stat) {
        if (w.second < r->need) w.second = r->need;
        have = true;
      }
    if (!have) g.wins.push_back({r->stat, r->need});
    Rebuild();
  } else {
    r->state = State::Failed;
    RunLua("pstfDlgFailed(" + std::to_string(i) + ")", "failed row");
    TellRows();
  }
  engine::LuaPushBool(L, true);
  return 1;
}

// PSTF_DlgNode() -> the node on screen (0 = no dialogue), quiet (for test loops).
int __cdecl LuaNode(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::DialogNodeSerial());
  return 1;
}

// PSTF_DlgObscure(text) -> what a locked reply's row says: its own words, or dots with dialogue.show_text=0
int __cdecl LuaObscure(engine::LuaState* L) {
  const std::string s = engine::LuaStringArg(L, 1);
  engine::LuaPushString(L, g.text ? s.c_str() : Obscure(s).c_str());
  return 1;
}

// Probe: PSTF_DlgState() -> "node=N rolls=i:STR:need:dc:mod:state,... wins=STR=13,... ability=STR 9 ..."
int __cdecl LuaState(engine::LuaState* L) {
  std::string s = "node=" + std::to_string(engine::DialogNodeSerial()) + " rolls=";
  for (const auto& r : g.rolls) {
    const Ability* a = FindAbility(r.stat);
    char b[96];
    std::snprintf(b, sizeof b, "%d:%s:%d:%d:%+d:%s,", r.index, a ? a->ids : "?", r.need, r.dc, r.mod, StateName(r.state));
    s += b;
  }
  s += " wins=";
  for (const auto& w : g.wins) {
    const Ability* a = FindAbility(w.first);
    s += std::string(a ? a->ids : "?") + "=" + std::to_string(w.second) + ",";
  }
  s += " numbers=";
  for (const auto& r : engine::DialogReplies())
    s += std::to_string(r.index) + ":" + std::to_string(r.number) + ",";
  s += " replies=";
  for (const auto& r : engine::DialogReplies()) {
    char b[96];
    std::snprintf(b, sizeof b, "%d/%X/%d/%d[%.24s];", r.index, r.flags, r.number, r.strref, r.cond.c_str());
    s += b;
  }
  s += " abilities=";
  for (const auto& a : kAbilities) s += std::string(a.ids) + std::to_string(engine::ProtagonistAbility(a.stat)) + ",";
  Log("lua: PSTF_DlgState -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// --- menus ----------------------------------------------------------------------------------------------

// UI.MENU: every reply click goes through pstfDlgReplyClick; every menu with a dialogue reply list gets the
// hover die beside that list (vanilla: WORLD_DIALOG only; Book of Torment: one per dialogue skin).
std::string Transform(const std::string& ui) {
  std::string s = ui;
  const std::string from = "worldScreen:OnDialogReplyClick(", to = "pstfDlgReplyClick(";
  int n = 0;
  for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size(), ++n) s.replace(p, from.size(), to);
  std::vector<DialogList> lists;
  s = InsertDialogDice(s, &lists);
  std::string where;
  for (const auto& l : lists) where += (where.empty() ? "" : ", ") + l.menu + " (x " + std::to_string(l.x) + ")";
  if (lists.empty())
    Log("dlgroll: UI.MENU: %d reply click call(s) rerouted, hover die NOT added (no list with table \"dialogTable\")", n);
  else
    Log("dlgroll: UI.MENU: %d reply click call(s) rerouted, hover die added to %zu dialogue list(s): %s", n,
        lists.size(), where.c_str());
  return s;
}

// PSTF_DlgWrapped(names): the Lua chunk wrapped these reply functions of another UI mod (Book of Torment's
// getDialogEntryText2/3, setDlgResponsesColor) so roll rows work in their lists too; "" = none (vanilla list only).
int __cdecl LuaWrapped(engine::LuaState* L) {
  const std::string names = engine::LuaStringArg(L, 1);
  if (names.empty())
    Log("dlgroll: no other UI mod's reply functions (only getDialogEntryText draws the replies)");
  else
    Log("dlgroll: roll rows also handled in another UI mod's reply function(s): %s", names.c_str());
  return 0;
}

// Test driver (env PSTF_DLG_TEST=1): Lua pstfDlgTest() once per main-loop iteration, also while a dialogue
// holds the world still (pstfTestTick runs only on iterations that advance the world).
void TestTick(uint64_t) {
  const std::string e = engine::LuaDoString("if pstfDlgTest then pstfDlgTest() end");
  if (!e.empty()) {
    Log("dlgroll: test error: %s", e.c_str());
    engine::LuaDoString("pstfDlgTest = nil");
  }
}

// dialogue.rolls and dialogue.show_locked
void LiveRolls(std::string_view id, int v) {
  const bool ok = !v || engine::InstallDialogHooks(&OnShown);
  bool& flag = id == "dialogue.show_locked" ? g.show : g.on;
  flag = v && ok;
  if (!g.on) g.rolls.clear(), g.wins.clear(), g.watched.clear();
  Log("dlgroll: %.*s = %d from the options panel, from the next reply list on", static_cast<int>(id.size()), id.data(), v);
  if (!ok) LiveFailed();
}

void LiveText(std::string_view, int v) {
  g.text = v != 0;
  Log("dlgroll: locked replies show %s, from the next reply list on", v ? "their words" : "dots");
}

void LiveOne(std::string_view, int v) {
  g.one = v != 0;
  Log("dlgroll: the same reply for a low and a high ability: %s, from the next reply list on", v ? "one line" : "both");
}

}  // namespace

void InstallDialogueRolls(const IniMap& ini) {
  // With the options panel the menus are made ready, on or off (UI.MENU is read once); the engine's hook waits for "on".
  const bool on = IniBool(ini, "dialogue.rolls", false);
  const bool show = IniBool(ini, "dialogue.show_locked", false);
  if (!on && !show && !IniBool(ini, "menu.ingame_options", false)) {
    Log("dlgroll: dialogue rolls and locked replies disabled in ini");
    return;
  }
  g.sounds = true;  // the roll sounds come with the rolls (no switch of their own)
  if (!rolls::InstallRollPanel()) {
    Log("dlgroll: no roll panel; dialogue rolls off");
    return;
  }
  if ((on || show) && !engine::InstallDialogHooks(&OnShown)) {
    Log("dlgroll: dialogue functions differ from the manifest; dialogue rolls off");
    return;
  }
  engine::AddMenuText(DialogueRollLua());
  engine::AddMenuTransform(&Transform);
  dev::AddLuaFunction("PSTF_DlgRoll", &LuaRoll);
  dev::AddLuaFunction("PSTF_DlgDone", &LuaDone);
  dev::AddLuaFunction("PSTF_DlgObscure", &LuaObscure);
  dev::AddLuaFunction("PSTF_DlgState", &LuaState);
  dev::AddLuaFunction("PSTF_DlgNode", &LuaNode);
  dev::AddLuaFunction("PSTF_DlgWrapped", &LuaWrapped);
  if (plat::EnvVar("PSTF_DLG_TEST").rfind("1", 0) == 0) AddTickHandler(&TestTick, "dialogue test");
  net::On(net::NetMsg::RollRows, &OnRows);
  g.on = on;
  g.show = show;
  g.text = IniBool(ini, "dialogue.show_text", true);
  g.one = IniBool(ini, "dialogue.one_per_stat", true);
  RegisterLive("dialogue.rolls", &LiveRolls);
  RegisterLive("dialogue.show_locked", &LiveRolls);
  RegisterLive("dialogue.show_text", &LiveText);
  RegisterLive("dialogue.one_per_stat", &LiveOne);
  Log("dlgroll: installed, %s (sounds %s), locked replies without rolls %s, as %s", on ? "on" : "off", g.sounds ? "on" : "off",
      show ? "shown" : "hidden", g.text ? "text" : "dots");
}

}  // namespace pstf::dlgroll
