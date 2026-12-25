// SPDX-License-Identifier: GPL-2.0-or-later
// The story with a guest playing a companion (pure; docs/MULTIPLAYER_PLAN.md "Story audit"). Engine side: engine/story_travel.*.
//
// 1. Some exits lead somewhere else than they say (the Lady's Maze, the foundry after the sabotage). In a multiplayer game the engine
//    works that out and then goes where the exit says. The area text of its own travel message is not used on arrival, so the real
//    destination travels in it: "AR1900|mazeentr", or with a point "AR0400|MAZESPECIAL|812|1430".
// 2. A companion that leaves the party goes back to the host for good. The host remembers who played it and gives it back.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace pstf::mp {

constexpr char kMazePoint[] = "MAZESPECIAL";  // the engine's entry name for "the point Maze_Exit_Xpos, Maze_Exit_Ypos"

struct Dest {
  std::string area, entry;
  bool point = false;
  int x = 0, y = 0;
};

inline std::string PackDest(const Dest& d) {
  std::string s = d.area + "|" + d.entry;
  if (d.point) s += "|" + std::to_string(d.x) + "|" + std::to_string(d.y);
  return s;
}

// False: a plain area name (the exit's own destination), or something broken.
inline bool ParseDest(const std::string& s, Dest* d) {
  std::vector<std::string> p(1);
  for (const char c : s) {
    if (c == '|') p.emplace_back();
    else p.back() += c;
  }
  if ((p.size() != 2 && p.size() != 4) || p[0].empty() || p[0].size() > 8 || p[1].empty() || p[1].size() > 32) return false;
  *d = Dest{p[0], p[1]};
  if (p.size() == 4) d->point = true, d->x = std::atoi(p[2].c_str()), d->y = std::atoi(p[3].c_str());
  return true;
}

// The variables the engine's special exits write on one PC only (CPlanescape::PlanescapeLeaveAreaName, lin 5AAB00).
inline constexpr const char* kStoryVars[] = {
    "Maze_Exit_Location", "Maze_Exit_Xpos", "Maze_Exit_Ypos", "Modron_Cube", "Played_Shadow_Movie", "Game_Over",
    "Fortress_Party_Alive", "Fortress_Party_Roof", "Fortress_Death_Counter", "Fortress_Party", "Fortress_Annah", "Fortress_Ignus",
    "Fortress_Grace", "Fortress_Nordom", "Fortress_Vhailor", "Fortress_Morte", "Fortress_Dakkon"};

// Cutscene mode: the engine broadcasts it, but a cutscene that starts from a talk (the Dreambuilder's dream) left the guests free to walk
// about, and the Nameless One's getting up (CGameArea::HandleNamelessDeath) took only the host out of it. So the host's game says when its
// mode went on and when it stays off, and each guest's game follows if the engine has not done it already.
class CutsceneTold {  // the host's side; Step once a tick -> 1 say on, 0 say off, -1 nothing to say
 public:
  static constexpr int kOn = 2;     // ticks: the engine's own message goes first
  static constexpr int kQuiet = 8;  // ticks: an area's script may start the next cutscene as the party arrives

  int Step(bool on) {
    same_ = on == was_ ? same_ + 1 : 1;
    was_ = on;
    if (on) return same_ == kOn ? told_ = true, 1 : -1;  // every time it begins: a short talk in between ended it for the guests
    if (!told_ || same_ < kQuiet) return -1;
    told_ = false;
    return 0;
  }

 private:
  bool was_ = false, told_ = false;
  int same_ = 0;
};
constexpr uint32_t kModePlay = 0xFFFFFFFF, kModeCutscene = 0x1016E;
class CutsceneHeard {  // a guest's side; each word counts once, and "on" waits until the talk on this screen has closed
 public:
  void Hear(bool on) { want_ = on; }
  int Step(uint32_t mode) {  // -> 1 enter, 0 leave, -1 nothing
    if (want_ < 0) return -1;
    const bool in = mode == kModeCutscene;
    if (want_ == 1 && !in && mode != kModePlay) return -1;
    const int w = want_;
    want_ = -1;
    return (w == 1) == in ? -1 : w;
  }

 private:
  int want_ = -1;
};

// Who plays which companion, on the host. Step() once per tick with the party as it is.
class CompanionKeeper {
 public:
  struct Member {
    std::string name;    // script name
    int32_t id = -1, player = 0;
    int slot = 0;
  };
  struct Orders {
    std::vector<int32_t> take;   // left the party: the host runs it again, like everyone who is not in the party
    std::vector<Member> give;    // back in the party (player = who had it)
  };
  static constexpr int kSettle = 15;  // ticks in the party before it is handed over: the engine's own messages go first

  Orders Step(const std::vector<Member>& now, int32_t host, bool (*here)(int32_t player)) {
    Orders o;
    if (now.empty()) return o;  // no game, or one being loaded
    for (const auto& was : last_) {
      if (was.player == host || was.player <= 0 || was.name.empty() || Has(now, was.name)) continue;
      had_[was.name] = was.player;
      o.take.push_back(was.id);
    }
    for (const auto& m : now) {
      const auto it = had_.find(m.name);
      if (it == had_.end()) continue;
      if (m.player != host) {  // handed out by hand in the meantime
        joined_.erase(m.name), had_.erase(it);
        continue;
      }
      if (++joined_[m.name] < kSettle || !here(it->second)) continue;
      Member g = m;
      g.player = it->second;
      o.give.push_back(g);
      joined_.erase(m.name), had_.erase(it);
    }
    for (auto it = joined_.begin(); it != joined_.end();) it = Has(now, it->first) ? std::next(it) : joined_.erase(it);
    last_ = now;
    return o;
  }
  void Clear() { *this = CompanionKeeper{}; }
  size_t Waiting() const { return had_.size(); }

 private:
  static bool Has(const std::vector<Member>& v, const std::string& name) {
    for (const auto& m : v)
      if (m.name == name) return true;
    return false;
  }
  std::vector<Member> last_;
  std::map<std::string, int32_t> had_;
  std::map<std::string, int> joined_;
};

}  // namespace pstf::mp
