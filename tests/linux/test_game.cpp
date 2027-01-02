// SPDX-License-Identifier: GPL-2.0-or-later
// The library's modules in the fake game, from their install to a click on an info point: the hooks sit where the
// manifest says, call the engine functions they should with the right arguments, and the Lua functions work in a real
// Lua 5.2 state (third_party/lua, the version the game has built in).
#include <unistd.h>

#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "platform/platform.h"
#include "core/tick.h"
#include "engine/engine_fixes.h"
#include "engine/screens.h"
#include "engine/world.h"
#include "linux/fake_game.h"
#include "linux/init_linux.h"
#include "mini_test.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

using namespace pstf;

namespace {

// --- the engine's objects ---
alignas(16) uint64_t g_chitin[0x2000 / 8], g_game[0xD000 / 8], g_world[0x1000 / 8], g_dialog[0x100 / 8];
alignas(16) uint64_t g_start[4], g_load[4], g_entry[4], g_mixer[2], g_mixer_imp[0x2800 / 8];
uint64_t g_entries[2];
uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }

struct Imp {
  uint8_t pad0[0x10];
  char res[8];
  uint8_t pad1[0x80];
};
struct Text {  // MFC-style string: the length lies 8 bytes before the characters
  int refs, length, room;
  char chars[32];
};
Text g_text = {1, 0, 0, ""};
Text g_nil = {-1, 0, 0, ""};
char* g_pch_nil = g_nil.chars;

// --- what the mod asked the engine for ---
std::vector<std::string> g_calls;
void Call(const std::string& s) { g_calls.push_back(s); }
int Calls(const std::string& s) {
  int n = 0;
  for (const auto& c : g_calls) n += c == s;
  return n;
}
int g_syncs = 0;

int SoundCtor(uint8_t* snd) {
  *reinterpret_cast<Imp**>(snd + 0x18) = new Imp();
  return 0;
}
void SoundDtor(uint8_t* snd) { delete *reinterpret_cast<Imp**>(snd + 0x18); }
void CStringDtor(void*) { Call("~CString"); }
Imp* ImpOf(uint8_t* snd) { return *reinterpret_cast<Imp**>(snd + 0x18); }

// strref 1: text and sound, 2: text only, 3: sound only, 4: a second voiced text
char Fetch(void* tlk, uint32_t strref, uint8_t* out, int no_prefix) {
  if (A(tlk) != A(g_chitin) + sym::kOffChitinTlk || no_prefix != 0) Call("Fetch: wrong arguments");
  g_text.length = strref == 3 ? 0 : 5;
  *reinterpret_cast<char**>(out) = g_text.chars;
  if (strref != 2) std::memcpy(ImpOf(out + 8)->res, strref == 4 ? "VV856\0\0" : "VV828\0\0", 8);
  return 1;
}
int SetChannel(uint8_t* snd, int channel, uint64_t area) {
  Call(std::string("SetChannel ") + ImpOf(snd)->res + " " + std::to_string(channel) + (area ? " area" : ""));
  return 1;
}
int SetFireForget(uint8_t*, int on) {
  Call("SetFireForget " + std::to_string(on));
  return 1;
}
int Play(uint8_t* snd, int replay) {
  Call(std::string("Play ") + ImpOf(snd)->res + " " + std::to_string(replay));
  return 1;
}
uint32_t PlayTime(uint8_t*) { return 60000; }
void ClearChannel(void* mixer, int channel) {
  if (mixer != g_mixer) Call("ClearChannel: wrong mixer");
  Call("ClearChannel " + std::to_string(channel));
}
int VoiceChannel(const int* voice) { return *voice; }
void Sync(void* chitin) { g_syncs += chitin == g_chitin; }
char ContinueGame(void* screen) {
  Call(screen == g_start ? "ContinueGame" : "ContinueGame: wrong screen");
  return 1;
}

void Screen(const void* s) { fake::Put(A(g_chitin) + sym::kOffChitinActiveEngine, A(s)); }

void BuildEngine() {
  const uint64_t c = A(g_chitin);
  fake::Put(sym::kVaBaldurChitin, c);
  fake::Put(sym::kVaEngineMode, 3);
  fake::Put(sym::kVaRoundLength, 51);
  fake::Put(sym::kVaSoundMixer, A(g_mixer));
  fake::Put(sym::kVaPchNil, A(g_pch_nil));
  fake::Put(c + sym::kOffChitinGame, A(g_game));
  fake::Put(c + sym::kOffChitinStartScreen, A(g_start));
  fake::Put(c + sym::kOffChitinWorldScreen, A(g_world));
  fake::Put(c + sym::kOffChitinLoadScreen, A(g_load));
  fake::Put(A(g_game) + sym::kOffGameWorldTimer, 1234u);
  fake::Put<uint8_t>(A(g_game) + sym::kOffGameWorldTimer + 4, 1);
  fake::Put(A(g_game) + sym::kOffGameRealTime, 777u);
  fake::Put(A(g_world) + sym::kOffWorldDialogSprite, A(g_dialog));
  g_mixer[0] = A(g_mixer_imp);
}

void Dialogue(bool on) {
  g_entries[1] = A(g_entry);
  fake::Put(A(g_dialog) + sym::kOffDlgEntries, A(g_entries));
  fake::Put(A(g_dialog) + sym::kOffDlgEntryCount, 2);
  fake::Put(A(g_dialog) + sym::kOffDlgCurrent, 1);
  fake::Put(A(g_dialog) + sym::kOffDlgActive, on ? 1 : 0);
  fake::Put<uint8_t>(A(g_world) + sym::kOffWorldInDialog, on ? 1 : 0);
}

void ReplaceEngineFunctions() {
  fake::Replace(sym::kRvaTlkFetch, &Fetch);
  fake::Replace(sym::kRvaSoundCtor, &SoundCtor);
  fake::Replace(sym::kRvaSoundDtor, &SoundDtor);
  fake::Replace(sym::kRvaCStringDtor, &CStringDtor);
  fake::Replace(sym::kRvaSetChannel, &SetChannel);
  fake::Replace(sym::kRvaSetFireForget, &SetFireForget);
  fake::Replace(sym::kRvaPlay, &Play);
  fake::Replace(sym::kRvaGetPlayTime, &PlayTime);
  fake::Replace(sym::kRvaClearChannel, &ClearChannel);
  fake::Replace(sym::kRvaVoiceGetChannel, &VoiceChannel);
  fake::Replace(sym::kRvaOnContinueGame, &ContinueGame);
  fake::Jump(static_cast<uint32_t>(sym::kVaChitinSyncUpdate - sym::kImageBase), reinterpret_cast<const void*>(&Sync));
  fake::Replace(sym::kRvaLuaPushCClosure, &lua_pushcclosure);
  fake::Replace(sym::kRvaLuaSetGlobal, &lua_setglobal);
  fake::Replace(sym::kRvaLuaPushNumber, &lua_pushnumber);
  fake::Replace(sym::kRvaLuaPushString, &lua_pushstring);
  fake::Replace(sym::kRvaLuaPushBoolean, &lua_pushboolean);
  fake::Replace(sym::kRvaLuaToNumberX, &lua_tonumberx);
  fake::Replace(sym::kRvaLuaGetTop, &lua_gettop);
  fake::Replace(sym::kRvaLuaPCallK, &lua_pcallk);
  fake::Replace(sym::kRvaLuaSetTop, &lua_settop);
  fake::Replace(sym::kRvaLuaToLString, &lua_tolstring);
  fake::Replace(sym::kRvaLuaLoadFileX, &luaL_loadfilex);
  fake::Replace(sym::kRvaLuaLoadString, &luaL_loadstring);
  // what follows PlayMovie's copied first instructions: undo them, return 42
  static const uint8_t rest[] = {0x48, 0x83, 0xC4, 0x18, 0x5B, 0x5D, 0x41, 0x5C, 0x41, 0x5D, 0xB8, 42, 0, 0, 0, 0xC3};
  std::memcpy(Va(sym::kRvaPlayMovie) + sizeof sym::kPlayMovieBytes, rest, sizeof rest);
}

std::string Eval(lua_State* L, const std::string& expr) {
  if (luaL_dostring(L, ("return " + expr).c_str()) != 0) return std::string("error: ") + lua_tostring(L, -1);
  const char* s = lua_tostring(L, -1);
  const std::string out = s ? s : lua_toboolean(L, -1) ? "true" : "nil";
  lua_settop(L, 0);
  return out;
}

// Every key of the shipped ini at 0 (tools\with_ini.ps1 -AllOff): a key left out means its default, which is often on.
IniMap AllOff() {
  IniMap ini = ParseIni(plat::EmbeddedIni());
  for (auto& [key, value] : ini) value = "0";
  return ini;
}

// Where the mod wrote since write number `from`.
std::set<uint32_t> Sites(size_t from = 0) {
  std::set<uint32_t> out;
  for (size_t i = from; i < ImageWrites().size(); ++i) out.insert(ImageWrites()[i].first);
  return out;
}
// In with every switch off: what a switch turned on in the options window needs, and the repair of the game's own faults. The frame tick goes in once, for good.
const std::set<uint32_t> kText = {sym::kRvaCTextSetText, sym::kRvaCTextCtor};
const std::set<uint32_t> kAlways = {sym::kRvaMusicFrequencyCall, sym::kRvaMusicTellCall, sym::kRvaFrameTickCall, sym::kRvaSlotReplyCopyLen, sym::kRvaCTextSetText, sym::kRvaCTextCtor, sym::kRvaFarAddObject};

std::string Names(const std::set<uint32_t>& rvas) {  // for a failed check
  std::string out;
  for (const uint32_t r : rvas) {
    const char* name = "?";
    for (const auto& s : sym::kAll)
      if (s.rva == r) name = s.name;
    out += std::string(name) + " ";
  }
  return out;
}

bool Logged(const std::string& s) { return fake::LogText().find(s) != std::string::npos; }

int g_faulty = 0, g_after = 0, g_undone = 0;
void Faulty(uint64_t) {
  ++g_faulty;
  *reinterpret_cast<volatile int*>(static_cast<uintptr_t>(0)) = 1;
}
void Undo(uint64_t) { ++g_undone; }
void After(uint64_t) { ++g_after; }

}  // namespace

TEST_CASE("linux: the symbol table") {
  std::set<std::string> names;
  int evidence = 0;
  for (const auto& s : sym::kAll) {
    CHECK_MSG(names.insert(s.name).second, s.name);
    if (!s.bytes) {  // read in the Windows game only: nothing to compare here, nothing to hook
      ++evidence;
      continue;
    }
    CHECK_MSG(s.rva >= 0xE4000 && s.rva + s.len <= 0xE4000 + 0xABDBD5, s.name);  // the code segment
    CHECK_MSG(s.len >= 1 && s.len <= 64, s.name);
  }
  CHECK(evidence > 0 && evidence < 100);
  CHECK(sym::kVaBaldurChitin - sym::kImageBase == 0xE82A08);  // set up in the right order: base first
  fake::Fill();
  for (const auto& s : sym::kAll) CHECK_MSG(CheckSymbol(s), s.name);
  CHECK(!CheckAll({0x1234}));  // not listed
}

TEST_CASE("linux: everything off leaves the game alone") {
  const size_t writes = ImageWrites().size();
  InstallModules(AllOff());
  CHECK_MSG(Sites(writes) == kAlways, Names(Sites(writes)).c_str());
  CHECK(Logged("voice: examine voice disabled in ini"));
}

TEST_CASE("linux: one changed byte keeps the whole module out") {
  uint8_t* p = Va(sym::kRvaExamineFetchCall);
  p[1] ^= 1;
  const size_t writes = ImageWrites().size();
  IniMap ini = AllOff();
  ini["voice.examine"] = "1";
  InstallModules(ini);
  CHECK_MSG(Sites(writes) == kText, Names(Sites(writes)).c_str());
  CHECK(Logged("ExamineFetchCall at "));
  p[1] ^= 1;
}

// The two faults of the Linux game that close it (engine/engine_fixes.h). They are repaired at every start, so an earlier case may
// have done it already: the game's own bytes first.
TEST_CASE("linux: the game's own faults are repaired") {
  uint8_t* len = Va(sym::kRvaSlotReplyCopyLen);
  CHECK(len[0] == 0xBA && (len[1] == 4 || len[1] == 2));
  len[1] = 4;  // mov edx, 4: four bytes into a number of two
  const uint64_t run = reinterpret_cast<uint64_t>(Va(0x294020));  // the game's own function, in its vtable
  std::memcpy(Va(sym::kRvaColourResetRun), &run, 8);
  CHECK(engine::InstallLinuxFixes());
  uint64_t now = 0;
  std::memcpy(&now, Va(sym::kRvaColourResetRun), 8);
  CHECK(len[0] == 0xBA && len[1] == 2 && len[2] == 0 && len[3] == 0 && len[4] == 0);
  CHECK(now != 0 && now != run);
  CHECK(Logged("colour reset without an end fixed, slot reply that closes the game fixed"));

  len[1] = 8;  // not the game we know: left alone
  CHECK(!engine::InstallLinuxFixes());
  CHECK(len[1] == 8);
  len[1] = 4;
}

TEST_CASE("linux: from the start screen to a voiced examine text") {
  const std::string dir = std::string(DataDir()), script = dir + "/test_autorun.lua", cmd = dir + "/cmd.lua";
  std::ofstream(script) << "autorun_ok = PSTF_SelfTest()\n";
  std::remove(cmd.c_str());
  setenv("PSTF_AUTOLOAD", "1", 1);
  setenv("PSTF_RUN_LUA", script.c_str(), 1);
  setenv("PSTF_CMD_DIR", dir.c_str(), 1);

  BuildEngine();
  const size_t writes = ImageWrites().size();
  IniMap ini = AllOff();
  ini["voice.examine"] = ini["voice.cut"] = ini["dev.lua"] = "1";
  InstallModules(ini);
  CHECK_MSG((Sites(writes) == std::set<uint32_t>{sym::kRvaSlotReplyCopyLen, sym::kRvaExamineFetchCall, sym::kRvaLuaAutoLoadCall, sym::kRvaPlayMovie, sym::kRvaCTextSetText, sym::kRvaCTextCtor}), Names(Sites(writes)).c_str());
  ReplaceEngineFunctions();

  // The engine's Lua starts: our functions are there before luaAuto.cfg runs.
  lua_State* L = luaL_newstate();
  luaL_openlibs(L);
  fake::Put(sym::kVaGLua, L);
  const auto lua_init = fake::Site<int (*)(lua_State*, const char*, const char*)>(sym::kRvaLuaAutoLoadCall);
  CHECK(lua_init(L, "/no/such/luaAuto.cfg", nullptr) == LUA_ERRFILE);
  lua_settop(L, 0);
  CHECK(Eval(L, "type(PSTF_Examine)") == "function");
  CHECK(Eval(L, "PSTF_EngineMode()") == "3");
  CHECK(Eval(L, "PSTF_RoundLength()") == "51");
  CHECK(Eval(L, "(PSTF_WorldTime())") == "1234");
  CHECK(Eval(L, "PSTF_RoundsForSeconds(15)") == "5");
  CHECK(Eval(L, "PSTF_SelfTest()") == "ok");
  CHECK(Eval(L, "PSTF_Mem() > 0") == "true");
  uint32_t real = 0;
  CHECK(engine::RealTime(&real) && real == 777);

  // Main loop: the engine's own update runs every time; the movies before the start menu are skipped.
  const auto frame = fake::Site<void (*)(void*)>(sym::kRvaFrameTickCall);
  const auto movie = reinterpret_cast<uint64_t (*)(void*, const char*)>(Va(sym::kRvaPlayMovie));
  frame(g_chitin);
  CHECK(g_syncs == 1);
  CHECK(Eval(L, "PSTF_Screen()") == "none");
  CHECK(movie(nullptr, "BISLOGO") == 0);
  CHECK(Logged("movie: BISLOGO skipped"));

  // Start screen: Continue is pressed once. Then loading, the world, the script.
  CHECK(luaL_dostring(L, "function Infinity_IsMenuOnStack(m) return m == 'START_MAIN' end") == 0);
  Screen(g_start);
  for (int i = 0; i < 600 && !Calls("ContinueGame"); ++i) frame(g_chitin);
  usleep(60000);  // the remote looks every 50 ms
  frame(g_chitin);
  CHECK(Calls("ContinueGame") == 1);
  CHECK(Logged("dev: start menu up"));
  CHECK((movie(nullptr, "DEATH") & 0xFFFFFFFF) == 42);  // later movies play: the engine's own code
  Screen(g_load);
  frame(g_chitin);
  CHECK(engine::ActiveScreen() == engine::Screen::Load);
  Screen(g_world);
  for (int i = 0; i < 600 && Eval(L, "autorun_ok") == "nil"; ++i) frame(g_chitin);
  CHECK(Eval(L, "autorun_ok") == "ok");
  CHECK(Eval(L, "PSTF_Screen()") == "world");
  CHECK(Calls("ContinueGame") == 1);

  // A click on an info point: the engine's Fetch, then its sound as a voice line.
  g_calls.clear();
  alignas(16) uint8_t res[0x100] = {};
  SoundCtor(res + 8);
  const auto click = fake::Site<char (*)(void*, uint32_t, void*, int)>(sym::kRvaExamineFetchCall);
  void* tlk = reinterpret_cast<uint8_t*>(g_chitin) + sym::kOffChitinTlk;
  CHECK(click(tlk, 1, res, 0) == 1);
  CHECK((g_calls == std::vector<std::string>{"ClearChannel 0", "SetChannel VV828 0", "SetFireForget 1", "Play VV828 0"}));
  CHECK(*reinterpret_cast<char**>(res) == g_text.chars);  // the engine shows its text as before
  g_calls.clear();
  click(tlk, 1, res, 0);  // again while it is still playing
  CHECK(Calls("Play VV828 0") == 0);
  std::memset(ImpOf(res + 8)->res, 0, 8);
  click(tlk, 2, res, 0);  // no voice in the game's text table
  click(tlk, 3, res, 0);  // no text shown
  CHECK(g_calls.empty());
  CHECK(Eval(L, "PSTF_Examine(4)") == "true");
  CHECK((g_calls == std::vector<std::string>{"ClearChannel 0", "SetChannel VV856 0", "SetFireForget 1", "Play VV856 0", "~CString"}));
  SoundDtor(res + 8);

  // Dialogue: the examine voice stops as it opens, the dialogue's own as it closes.
  g_calls.clear();
  Dialogue(true);
  frame(g_chitin);
  frame(g_chitin);
  CHECK((g_calls == std::vector<std::string>{"ClearChannel 0"}));
  Dialogue(false);
  frame(g_chitin);
  frame(g_chitin);
  CHECK((g_calls == std::vector<std::string>{"ClearChannel 0", "ClearChannel 7"}));

  // The mixer's voice list: node = next, prev, voice.
  static int voices[3] = {0, 7, 0};
  alignas(8) static uint64_t nodes[3][3];
  for (int i = 0; i < 3; ++i) nodes[i][0] = i < 2 ? A(nodes[i + 1]) : 0, nodes[i][2] = A(&voices[i]);
  fake::Put(A(g_mixer_imp) + sym::kOffMixerVoiceHead, A(nodes[0]));
  CHECK(Eval(L, "PSTF_VoiceCount(0)") == "2");
  CHECK(Eval(L, "PSTF_VoiceCount(7)") == "1");
  CHECK(Eval(L, "PSTF_VoiceCount(3)") == "0");

  // Remote control: cmd.lua runs once and is gone; an error is reported.
  std::ofstream(cmd) << "remote_ran = (remote_ran or 0) + 1";
  usleep(60000);
  frame(g_chitin);
  usleep(60000);
  frame(g_chitin);
  CHECK(Eval(L, "remote_ran") == "1");
  CHECK(!std::ifstream(cmd));
  std::ofstream(cmd) << "error('oops')";
  usleep(60000);
  frame(g_chitin);
  CHECK(Logged("oops"));

  // A module that faults is switched off, the rest runs on.
  CHECK(AddTickHandler(&Faulty, "faulty", &Undo) && AddTickHandler(&After, "after"));
  const int syncs = g_syncs;
  for (int i = 0; i < 3; ++i) frame(g_chitin);
  CHECK(g_faulty == 1 && g_undone == 1 && g_after == 3 && g_syncs == syncs + 3);

  for (const char* v : {"PSTF_AUTOLOAD", "PSTF_RUN_LUA", "PSTF_CMD_DIR"}) unsetenv(v);
  std::remove(script.c_str());
  for (const auto& c : g_calls) CHECK_MSG(c.find("wrong") == std::string::npos, c.c_str());
}
