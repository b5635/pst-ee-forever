// SPDX-License-Identifier: GPL-2.0-or-later
// Turn-based combat in the running game.
//
// How it works (see docs/TBC_RESEARCH.md §8):
// - A fight starts when a hostile (EA >= 200) comes within `start_radius` of a party member
//   (census.h). Party members, allies and hostiles near the party join; the Director rolls
//   initiative once.
// - Only the creature whose turn it is runs its CGameSprite::ProcessAI (scripts + actions) and
//   AIUpdateWalk. Every other combatant is held: the vtable slot for ProcessAI and the two walk calls
//   in AIUpdate skip it. Its animation, effects and incoming triggers keep running, and creatures
//   outside the fight are untouched (the world keeps running).
// - The active creature acts with the engine's own rules and timing for one round of its own
//   activity (turn_clock.h): ROUND_LENGTH ticks of busy time; AI turns end when the creature goes idle;
//   party turns wait for orders and end on the budget or the End Turn key.
// - At the end of its turn a creature is stopped cleanly with the engine's ClearAI(0) + DropPath, so
//   nothing it was doing leaks into others' turns; triggers raised while it waits survive.
// - The fight ends when one side is gone (dead, fled beyond `leave_radius`, left the area), on an
//   area change, or when the world screen goes away; then nobody is held.
#include "modules/chargen/chargen_body.h"
#include "modules/gameplay/foe_items_module.h"
#include "modules/gameplay/gameplay_module.h"
#include "modules/gameplay/rogue_stealth.h"
#include "modules/tbc/tbc_module.h"
#include "modules/net/net_bus.h"
#include "modules/tbc/turn_sync.h"


#include <algorithm>
#include <chrono>
#include <cmath>
#include <climits>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <deque>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "core/bleeding.h"
#include "core/config.h"
#include "core/flash_lights.h"
#include "core/foe_items.h"
#include "core/hit_fx.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/patch.h"
#include "core/shot.h"
#include "core/tick.h"
#include "engine/area_search.h"
#include "engine/combat.h"
#include "engine/dialog.h"
#include "engine/die_draw.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/input.h"
#include "engine/lua.h"
#include "engine/menu.h"
#include "engine/party.h"
#include "engine/locks.h"
#include "engine/regions.h"
#include "engine/reach.h"
#include "engine/render.h"
#include "engine/occlusion.h"
#include "engine/soft_draw.h"
#include "engine/screens.h"
#include "engine/sprites.h"
#include "engine/stealth.h"
#include "engine/turning.h"
#include "engine/symbols.h"
#include "engine/ui_point.h"
#include "engine/world.h"
#include "modules/dev/lua_bridge.h"
#include "modules/spellarea/foot_rings.h"
#include "modules/tbc/camera_logic.h"
#include "modules/tbc/card_fx.h"
#include "modules/tbc/census.h"
#include "modules/tbc/combat_log.h"
#include "modules/tbc/director.h"
#include "modules/tbc/economy.h"
#include "modules/tbc/region_rules.h"
#include "modules/tbc/hud.h"
#include "modules/tbc/bar_uses.h"
#include "modules/tbc/hover.h"
#include "modules/tbc/attack_die.h"
#include "modules/tbc/block_fx.h"
#include "modules/tbc/strike_fx.h"
#include "modules/tbc/ground_fx.h"
#include "modules/tbc/maneuvers.h"
#include "modules/tbc/turn_undead.h"
#include "modules/sound/cast_chant.h"  // MadeCharacter
#include "modules/tbc/status.h"
#include "modules/tbc/swarm.h"
#include "modules/tbc/missile_volley.h"
#include "modules/tbc/party_ai.h"
#include "modules/tbc/swing_skip.h"
#include "core/gameres.h"
#include "modules/tbc/round_rules.h"
#include "modules/tbc/save_banner.h"
#include "modules/tbc/init_dice.h"
#include "engine/sound.h"
#include "modules/tbc/combat_text.h"
#include "modules/tbc/conditions.h"
#include "modules/tbc/approach.h"
#include "modules/tbc/attack_spot.h"
#include "modules/tbc/path_line.h"
#include "modules/tbc/order_watch.h"
#include "modules/tbc/walk_log.h"
#include "modules/tbc/path_preview.h"
#include "modules/tbc/walk_watch.h"
#include "modules/tbc/weapon_actions.h"
#include "modules/tbc/turn_clock.h"
#include "modules/tbc/turn_control.h"
#include "modules/tbc/ui_layout.h"
#include "core/text_en.h"
#include "modules/sound/ui_sounds.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::tbc {
namespace {

using SpriteFn = void(__fastcall*)(void*);
SpriteFn g_process_ai = nullptr;
using PendingFn = uint64_t(__fastcall*)(void*, int);
PendingFn g_pending = nullptr;
SpriteFn g_walk = nullptr;

// [tbc] smart_paths: the walk round the crowd in one creature's turn (SmartWalk).
struct WalkCounts {  // PSTF_WalkLog
  int walks = 0, bad = 0, stops = 0, longest = 0, back = 0, off = 0;
  std::string last;
} g_walks;
struct SmartWalkState {
  int32_t id = -1;
  Detour detour;
  uint16_t action = 0;    // the action it walked for (an attack is ordered again at the detour's end)
  int32_t target = -1;
  size_t checked = 0;     // signature of the engine path already checked
  bool gave_up = false;   // no nearer spot it can reach: no more re-routing this turn
  bool short_legs = false;  // the engine's search cut through someone on a leg: one cell per leg until it is past
  Pt block{0, 0}, cell_from{0, 0};  // whom it cut through, where its last leg of one cell began
  int reroutes = 0;
  Pt goal{0, 0};          // where the walk was meant to go (an attack: its target stands there)
  bool up = false;        // this turn it walked up to the crowd (CrowdWalk::Up): no way round it any more
  int no_path = 0;        // ticks its attack has been out of reach with no path and no search running
  bool ordered = false;   // we ordered something this tick: what the sprite showed before it is not its choice
  bool cut = false;       // a rat's way over the others, cut where its feet end (CutAtFeet)
  double whole_ft = 0;    // that way before it was cut
  bool off = false;       // it is only getting off another rat (StepOff), then its walk is over
  int grace = 0;          // ticks past its feet for that
  std::vector<Pt> follow;  // the shown line's points still to come (FollowShown), while its legs are walked
  int followed = -1;       // the click (g.clicks) whose line it follows
  bool leg_free = false;  // this leg's engine path was free when it was checked (blocked later = a mate stopped in it)
};

// Everything that belongs to one creature's turn. `g` is the turn at hand (State derives from it); while a swarm acts
// (swarm.h), the turns of its other members wait in g.mates and ActAs swaps one in for the code that runs for it.
struct Turn {
  int32_t current = -1;           // whose ProcessAI may run
  TurnClock clock;                // kept for the log line format (busy ticks)
  Economy econ;                   // its action + movement
  bool hold_current = false;      // its movement is spent: no AIUpdateWalk
  int last_x = 0, last_y = 0;     // its position last frame
  int order_ticks = 0;            // ticks its order has waited to start (no walk yet, not the action yet)
  std::pair<int, int> order_checked{-1, -1};  // the end of the order's walk that was checked for "Too far!"
  bool end_requested = false;
  // [tbc] turn_lock (turn_control.h): what the player may do on a party member's turn, worked out every tick.
  bool stealth_due = false;       // it began in stealth: roll again once its 3 rounds of invisibility are up
  bool unsettled = false;         // it could not be commanded as the turn began: decided once its state is fresh (lose_check)
  Control control = Control::Player;
  Hold hold = Hold::None;
  bool aiming = false;            // the next missile of its spell waits for a target
  bool end_asked = false;         // the player pressed End Turn: taken or refused this tick
  uint32_t stuck = 0;             // ticks with an order in hand and no step made
  SpellHoldClock spell_hold;
  SettleClock settle;             // the pause after its spell ([tbc] spell_pause_ms)
  int turn_casts = 0;             // its cast count seen so far this turn
  int start_casts = 0;            // its cast count when its turn began
  int32_t nudged = -1;            // AI creature we ordered this turn (its interrupt is restored)
  uint16_t nudge_action = 0xFFFF;  // ... the action and path last logged for it
  bool nudge_path = false;
  uint32_t turn_w0 = 0;           // world tick the turn started at
  uint16_t clog_action = 0xFFFF;  // its last action (combat log)
  uint16_t prev_action = 0xFFFF;  // the action before clog_action (a Spell that just ended)
  uint32_t resolve_ticks = 0;     // world ticks the turn has waited for its spell to land
  uint32_t since_action = 1000;   // world ticks since its action stopped running
  SpellWait resolving_why = SpellWait::None;  // what the turn's end last waited for (logged on a change)
  bool resolving_capped = false;  // the spell hold cap fired this turn (logged once)
  std::string turn_cast_res;      // the spell it cast this turn (orphan effects' parent)
  uint32_t turn_cast_flags = 0;
  std::string cast_logged;        // the spell being cast that was last logged
  uint32_t since_flying = 1000;   // ticks since its last projectile was in the air
  LoseTurnCheck lose_check;       // the "turn lost" check, a few ticks into the turn
  bool confused = false;          // the engine's confusion runs this turn: no orders, ours or the player's
  bool confusion_rolled = false;  // its confusion die was rolled this turn
  bool steady_ai = false;         // the AI walker of this turn got SetInterrupt(FALSE) (walks in one go)
  int apr_halves = 0;             // its APR x2 (0: unknown) for the HUD
  int refunds = 0;                // spent Spells handed back this turn
  int lead_skips = 0;             // Waits skipped before its action this turn
  bool freeze_ai = false;         // the AI's turn is over (spell still landing): no ProcessAI
  uint32_t script_ticks = 0;      // ticks of this turn its script (and so its script timers) ran: not while freeze_ai
  bool keep_current = false;      // its turn ended at a second action: that action and the queue wait for its next turn
  bool cast_live = false;         // its spell is being cast (CurrentSpell set)
  bool cast_done = false;         // an AI's spell went off this turn: one cast per turn
  int aoo_trace = 0;              // env PSTF_AOO_TRACE=N: log the first N reach checks of each turn
  int ai_path_wait = 0;           // ticks the directed AI waited for its attack's walk path
  bool foe_item_done = false;     // [gameplay] enemy_items: this enemy has thought about its items this turn
  int foe_item_wait = 0;          // ticks it waited for the items it is only now given
  std::vector<int32_t> aoo_queue;  // reactors still to swing before it walks (one after the other)
  Volley volley;                  // an AI's missiles after the first ([tbc] ai_missiles)
  AttackEnd attack_end;           // its attack over: does the turn end ([tbc] attack_ends_turn)
  bool aoo_walk_checked = false;  // this walk (its destination) was checked as it started
  std::pair<int, int> aoo_walk_dest{-1, -1};
  std::map<int32_t, bool> aoo_was_in;  // this turn: it stood in this foe's reach last tick
  int swing_from = kSwingUnseen;  // where its attack round stood as the turn began (SwingBegan)
  bool takedown_swung = false;    // the armed takedown's or weapon action's swing came: the first of the round
  bool flurry = false;            // Flurry of Blows: every swing of this round is part of it
  bool ai_moved = false;          // the directed AI chose its maneuver this turn
  bool ai_path_late = false;      // it chose before its walk's path was known: looks at that path once more
  uint32_t dust_t = 0;            // last dust/smoke puff under it as a runner or withdrawer
  SwingPace trip_pace;            // the armed swing (takedown or weapon action): slow wind-up, quick follow-through
  SmartWalkState smart_walk;
  ActionShot shot;                // [tbc] camera_action: what the camera was last asked to show
  WalkWatch walk_watch;
  WalkLog walk_log;               // how smooth its walk is and whether it keeps to its way (log only)
  OrderWatch order_watch;         // the player's last click against what the creature does (log only)
  // Multiplayer (tbc_net.inl)
  bool remote = false;            // another PC runs this creature: its turn is only shown here
  bool handed = false;            // a guest's creature: its turn is over, the host has not moved on yet
  uint32_t handed_at = 0;         // GetTickCount when we said so
  uint32_t turn_ms = 0;           // GetTickCount when the turn began here
  NetBudget net_budget;           // last sent
  uint32_t net_budget_at = 0;
};

struct State : Turn {
  std::vector<Turn> mates;        // the others that act at the same time: the rest of a swarm, or of the party's group
  // [tbc] shared_turns: party members next to each other in the order act together. The player commands one at a time, the
  // one whose turn is in `g` outside ActAs (`focus`); each PC of a multiplayer game has its own.
  bool shared = true;
  int32_t focus = -1;
  int32_t switch_to = -1;         // asked for by a click on a card or portrait (PSTF_TurnSwitch), taken on the tick
  int groups = 0, group_largest = 0, switches = 0;  // since install (probe PSTF_SharedTurns)
  uint32_t turn_gen = 0;          // counts changes of who acts: an ActAs open across one does not swap back
  bool swarm = false;             // [tbc] swarm (experimental, off by default)
  int swarm_max = kSwarmMax;      // [tbc] swarm_max
  int swarm_hp = kSwarmHpPercent;  // [tbc] swarm_hp
  int swarms = 0, swarm_turns = 0, swarm_largest = 0;  // since install (probe PSTF_Swarm)
  bool running = false;
  std::unique_ptr<Director> dir;
  std::vector<int32_t> in;        // ids in the fight
  std::vector<int32_t> party;     // party ids (last scan)
  double move_feet = 31.0;        // [tbc] move_feet
  bool hud = false;               // [tbc] hud: the menu was added to UI.MENU
  std::vector<Pt> line;           // movement line in world pixels: creature, then path points
  bool line_preview = false;      // hover preview (not yet ordered) vs the engine's own path
  Pt preview_goal{-1, -1}, preview_start{-1, -1};  // cells of the cached preview
  std::vector<Pt> preview_way;
  bool draw = false;              // the world overlay hook is installed
  Pt preview_at{-1, -1};          // test probe PSTF_PreviewAt: use this world point as the cursor
  bool unreachable = false;       // the hovered spot cannot be walked to: a red cross there
  Pt cursor{0, 0};
  bool logged_preview = false;
  bool too_far = true;            // [tbc] too_far: orders out of reach are refused, the walk into reach is previewed
  bool click_through = true;      // [tbc] click_through: the mouse goes through the health bar and the numbers
  bool path_glow = true;          // [tbc] path_glow: the movement line as a ribbon on the floor (engine/soft_draw.h)
  bool line_far = false;          // the line leads to something out of reach this turn
  Pt aim_at{-1, -1};              // what the walker will cast at / use it on from the line's end (-1: nothing)
  uint32_t line_t0 = 0;           // GetTickCount when the line appeared
  std::string notice;             // HUD notice and when it expires (world ticks)
  uint32_t notice_until = 0;
  uint32_t last_time = 0;
  bool have_time = false;
  uint64_t area = 0;              // party area identity (compare only)
  uint32_t round_ticks = kRoundTicksPst;
  Radii radii;
  int end_turn_vk = plat::kVkEnd;
  bool key_down = false;
  bool auto_party = false;        // party turns play themselves
  bool smart_party = true;        // ... with a plan (party_ai.inl); false: attack the nearest enemy, end when idle (tests)
  bool turn_lock = true;          // [tbc] turn_lock
  uint32_t spell_pause_ms = 2000; // [tbc] spell_pause_ms: a turn goes on this long after its spell is over
  uint32_t tick_at = 0, tick_ms = 0;  // GetTickCount at the last fight tick; real ms it took (100 at most: pauses do not count)
  uint32_t lock_engine = 0, lock_lost = 0, lock_refused = 0;  // probe PSTF_TurnLock: turns the engine took, lost, End Turn refused
  uint32_t fights = 0;
  // Effects advance one round at their owner's turn start ([tbc] round_effects, round_seconds).
  bool round_effects = true;
  uint32_t effect_round_ticks = 75;  // 5 s x 15 ticks
  bool cast_feedback = false;          // FeedBack hook on: casts counted (engine::SpellCasts)
  bool run = true;                   // [tbc] run: everyone runs in a fight
  uint8_t run_scale_other = 11;      // move scale for animations without a run sequence
  bool music = true;                 // [tbc] battle_music: keep the battle song for the whole fight
  bool camera = true;                // [tbc] camera_follow: centre on whoever's turn it is
  Pt cam_from{0, 0}, cam_to{0, 0};
  uint32_t cam_t0 = 0;               // GetTickCount at the pan start; 0 = no pan
  bool cursor_action = true;         // no attack cursor and no chance once the action is used (PSTF_AttackCursor, the A/B)
  int cursor_hidden = 0;
  bool hover_engine = true;          // [tbc] hover_engine_hits: the chance to hit comes from the engine's own Hit
  int hit_checks = 0, hit_wrong = 0; // swings whose verdict was compared with the dry run before them
  bool cam_smooth = true;            // [tbc] camera_smooth: follow the DRAWN position, once per frame
  bool cam_pre = false;              // the camera runs in the draw pass (true) or on ticks (false)
  CameraEase cam_ease;               // eased view centre (camera_logic.h)
  double cam_last = 0.0;             // CamNowMs of the previous camera step; 0 = first
  bool cam_both = true;              // [tbc] camera_action: an attack or spell shows both ends of it
  std::vector<ViewRect> view_hud;    // UI px: the HUD's pieces on the screen (same)
  ViewRect view_die;                 // the attack die's box
  ViewRect view_free;                // UI px no HUD covers (Lua pstfFreeView); empty until the HUD was laid out
  int shots_moved = 0, shots_clear = 0;  // probe PSTF_CameraShot: views moved, both seen already
  int32_t shot_actor = -1, shot_target = -1;
  int shot_x = 0, shot_y = 0;
  uint64_t cam_steps = 0;            // camera follow steps since install (probe PSTF_CameraSteps)
  int32_t step_logged = -1;
  bool test_tick = false;            // env PSTF_TEST_TICK=1: call Lua pstfTestTick() every frame
  bool installed = false;
  bool no_fight = false;             // env PSTF_TBC_NOFIGHT=1: probes only, fights stay real time
  // [tbc] turn_based: the player's choice, switched in play by the HUD button or mode_key (0 = real time with pause:
  // no fight starts, everything else of the module stays). Saved to the ini so it lasts.
  bool turn_based = true;
  int mode_vk = plat::kVkHome;             // [tbc] mode_key (0 = none)
  // Multiplayer (tbc_net.inl): the host's order, what we last told the others, what they told us.
  struct Net {
    bool have = false;               // guest: a snapshot arrived
    NetSnapshot snap;
    uint32_t fight = 0;              // guest: the host's number of the running fight
    size_t found = 0;
    std::string sent;                // host: the last snapshot
    uint32_t sent_at = 0;
    std::string why;                 // host: why the last fight ended
    bool borrowed = false;           // guest: the host's rules are in, `own` has ours
    struct Rules {
      bool turn_based = true, maneuvers = true, opportunity = true, run = true;
      double move_feet = 31;
      uint32_t effect_ticks = 75;
    } own;
    bool mode_click = false;         // guest: our HUD button asked the host for the other mode (its sound plays when it comes)
    bool can_maneuver = false;       // the maneuver hooks are in on this PC
    std::map<int32_t, NetStance> stance;  // as last sent or received
    std::map<int32_t, NetStatus> status;  // other PCs' creatures
    std::map<int32_t, std::string> status_sent;
    uint32_t status_at = 0, status_all_at = 0;
    std::set<int32_t> walkers;       // acting creatures of other PCs that moved this tick (camera)
    bool aoo_wait = false;           // our mover waits for another PC's creature to swing
    uint32_t aoo_at = 0;
    bool aoo_for = false;            // our creature swings at another PC's mover
    std::vector<std::pair<NetPair, uint32_t>> aoo_asked;  // asked while another one ran (two players move at once): its turn comes
    bool showing = false;            // another PC's text or effect is being shown: not sent back
    int texts = 0, rolls = 0;        // received (probe)
  } net;
  bool aoo_did_swing = false;        // the last reaction that ended swung
  bool mode_key_down = false;
  int mode_request = -1;             // -1 none, else the mode asked for by the button/key/probe (taken on the tick)
  std::string mode_how;              // who asked (log)
  bool mode_save = true;             // a guest's wish is not saved to the host's ini
  int mode_switches = 0;             // since install (probe PSTF_CombatMode)
  int mode_sounds = 0;               // enter/exit sounds the HUD button played (probe PSTF_CombatMode, 6th value)
  std::vector<int32_t> pre_select;   // party members selected when the fight started (SelectionAfterFight)
  bool rt_hit_chance = true;         // [tbc] realtime_hit_chance: "NN%" by the cursor over a foe out of fights too
  int hover_card = kCardAlways;      // [tbc] hover_card: 0 never, 1 in fights, 2 always (hover.h HoverCardMode)
  bool head_text = false;            // [tbc] head_text: the engine's text over the head, where the card doesn't show it
  bool hover_sub = false;            // [tbc] hover_subtitle: the class / Hostile / Neutral line under the card's name
  bool hover_level = false;          // [tbc] hover_level: "Lv. N" after the card's name
  bool head_hook = false;            // the head text filter is in place (engine::InstallHeadTextFilter)
  bool round_title = false;          // [tbc] round_title: "Round N: who" under the turn order
  // Turn order cards (card_fx.h): [tbc] card_death (a dead card fills red, falls, its gap closes), card_grey (grey while
  // its turn is done or it cannot act), card_statuses (status icons under each card)
  bool card_death = true, card_grey = true, card_statuses = true;
  bool card_falls = false;           // the fall menus are in UI.MENU (made at load when the HUD is on)
  CardEntrance card_in;
  CardRow card_row;
  uint32_t card_fight = 0;           // the fight the row belongs to (g.fights)
  std::map<int32_t, HudCard> card_seen;               // each card as last built: a dead one that left the order falls as it was
  std::map<int32_t, std::string> card_grey_why;       // what the log said last per creature
  std::map<int32_t, std::vector<StatusIconView>> card_icons;  // refreshed 4 times a second
  uint32_t card_icons_t = 0;
  uint32_t card_deaths = 0, card_greys = 0;           // probe PSTF_Cards
  int32_t card_id = -1;              // the creature the hover card shows this frame (-1 = none)
  uint32_t head_shown = 0, head_hidden = 0;  // engine head text draws let through / hidden (probe PSTF_HeadText)
  int32_t head_last = -1;
  int32_t card_last = -1;            // the card's creature in the frame before
  int32_t card_prev = -1;            // the one before that changed and when: the engine's tooltip stays on it a few
  uint32_t card_t = 0;               //   frames after the mouse moves off, which flashed its text
  // Attack die (attack_die.h): spins while a combatant swings, settles on the engine's roll. Display only.
  AttackDie die;
  bool dice_panel = false;           // [tbc] dice_panel: the 3D d20 for attack rolls
  int die_draws = 0, die_fails = 0, die_rolls = 0, die_spins = 0, die_sure = 0;  // probe PSTF_AttackDie
  int die_rect[4] = {-1, -1, 0, 0};  // where the HUD placed the panel (UI px), probe
  int32_t die_seq_id = -1;           // the creature in its attack animation at the previous tick (-1 none)
  bool sight = true;                 // [tbc] combat_sight: every combatant is in view during a fight
  bool items = false;                // item use hooks installed: an instant item use takes the action
  bool save_sounds = true;           // [tbc] save_sounds: success/fail sound with the engine's "Save vs." line
  int save_sound_ms = 0;             // banner sound delay: 0 = at once (SaveSoundDue keeps the rule testable)
  bool hide_banner = true;           // [tbc] hide_banner: the same for tries to hide
  bool save_merge = true;            // [tbc] save_merge: one throw checked with several bonuses = one banner
  bool save_banner = false;          // [tbc] save_banner: icon + "Save Success: N (Death)" over every save
  bool save_menu = false, init_menu = false, ct_menu = false;  // their menus are in UI.MENU (made only at the start)
  bool save_silenced = false;        // the engine's own "Save vs." line is patched out
  struct Banner {
    int32_t id;
    bool good;
    std::string text;
    uint32_t t0;          // GetTickCount when it appeared
    bool sounded = false; // the verdict sound played
    int ax = 0, ay = 0, slot = 0;  // where it sits: its place in the creature's combat text stack
    int kind = 0, roll = 0;        // RollEvent::save_type and the natural d20
  };
  std::vector<Banner> banners;       // oldest first, at most kSaveBanners
  int banners_good = 0, banners_bad = 0;  // made since the start (test probe)
  bool ctext = false;                // [tbc] combat_text: BG3 combat text (combat_text.h) instead of rising text
  bool item_names = true;            // [tbc] item_names: the used item's name over its user, as a cast's (with combat_text)
  std::vector<std::pair<int32_t, std::string>> item_later;  // used on the inventory screen: said when the world is back
  bool item_told = false;            // the engine tells us of every item used
  int item_named = 0;                // names shown (test probe)
  CombatTextBook ct;
  std::map<int32_t, uint64_t> ct_area;  // the area each creature with lines was in (lines end when it leaves)
  StatusWatch ct_status;             // what each creature has, for the lines when it starts and ends
  bool wear_sound = true, paralyze_sound = true;  // [sound] wear_off, paralyze: from the same watch (StatusSounds)
  uint32_t wear_ms = 0;              // when the wear-off sound last started
  uint64_t wear_sounds = 0, paralyze_sounds = 0;
  std::map<int32_t, CastSaid> ct_on;    // per creature, the last spell name its status line said
  std::map<int32_t, CastSaid> ct_cast;  // per caster, the spell its last cast line named
  std::map<int, std::string> tlk;       // strref -> text (TlkText)
  bool lie_down = true;              // [tbc] lie_down: unconscious creatures lie on the ground (SpriteUpdate)
  bool hide_journal = true;          // [tbc] hide_journal: journal/bestiary popups out of a turn-based fight (hud.cpp pstfJournalWatch)
  bool moves_only = false;           // [tbc] bar_moves_only: classic layout's hotbar holds only the maneuvers (hud.cpp pstfBarCollect)
  std::set<int32_t> asleep;          // those lying for it
  bool conditions = true;            // [tbc] conditions: Paralyzed, Unconscious, ... (conditions.h) as statuses of their own
  std::map<int32_t, uint32_t> ct_no_miss;  // a takedown said "Trip: Missed" for this target: no "Miss!" too
  int ct_floaters = 0, ct_swallowed = 0, ct_added = 0;  // test probe counts
  Pt hover_at{-1, -1};               // test probe PSTF_HoverAt: this world point instead of the cursor
  bool rolls = false;                // the roll hooks are installed
  uint32_t bar_t0 = 0;               // GetTickCount of the last hotbar collection (0 = due)
  // Combat log (logs\combat.log): creature names from the TLK (registered through Lua), last HP seen,
  // the world tick the current turn started at, the active creature's last action.
  std::string clog_path;
  // The player's clicks watched (order_watch.h): what the line showed on the last tick and for whom, the last combat log
  // lines for odd_orders.log, counts for the probe PSTF_OrderWatch.
  ClickedOrder shown;
  int32_t shown_id = -1;
  std::deque<std::string> clog_last;
  int clicks = 0, odd_orders = 0;
  uint32_t click_tick = 0;  // world tick of the last one
  std::string odd_last;
  FILE* clog = nullptr;
  std::map<int32_t, std::string> names;
  std::map<int32_t, int> hp_seen;
  std::map<int32_t, int> persist_seen;  // persistent effects per combatant (a new one pulses at once)
  // Turn (its start tick turn_w0 + 1) in which each combatant last got a first pulse: at most one per creature per
  // turn. A pulse forces the effect list, which can drop and re-add a persistent effect (an op 25 poison onset):
  // the count went 0 -> 1 -> 0 -> 1 every frame and pulsed thousands of times (hang after SPWI217).
  std::map<int32_t, uint32_t> persist_pulsed;
  bool follow = false;               // the camera keeps the active creature centred while it moves
  PulseBudget pulses;                // lingering spells: one round of pulse ticks per caster round
  ProjectilePace proj_pace;          // which projectiles move (theirs in their caster's turn; born free fly on)
  GlobeRounds globes;  // Globes of Invulnerability standing in this fight
  std::map<int32_t, SwarmHits> curse_swarms;  // landed Swarm Curses (projectile id): the bites each victim still gets
  int sight_radius = 448;            // [tbc] sight_radius: px of fog lifted around each foe in the fight
  bool select_voice = true;          // [tbc] select_voice: a party member's turn plays its selection line
  bool calm_voice = true;            // those lines are no clicks: they never add up to the annoyed ones (PSTF_TurnVoice)
  int attack_ends = 0;               // turns it ended
  int attack_frees = 0;              // turns it left open: nobody could punish walking off
  bool attack_ends_turn = true;      // [tbc] attack_ends_turn: the player's attack over = the turn over beside a foe (turn_control.h)
  bool quick_attacks = true;         // [tbc] quick_attacks: no wait for the weapon-speed slot (swing_skip.h)
  bool ai_missiles = true;           // [tbc] ai_missiles: creatures outside the party throw every missile of a spell (missile_volley.h)
  int volleys = 0, volley_thrown = 0, volley_dropped = 0;  // casts with more to throw, thrown by us, lost
  int32_t volley_last = -1;          // whom our last one flew at
  int quick_skips = 0, quick_ticks = 0;  // waits passed over, ticks in them
  bool no_bored = true;              // [tbc] no_bored: no bored voice lines during a fight
  bool paused_screen = false;        // a menu screen (inventory, character...) is up: the fight waits
  // Initiative dice (init_dice.h): thrown when a fight starts (and for a joiner), display only.
  bool init_dice = false;            // [tbc] initiative_dice
  bool init_sounds = true;           // [tbc] initiative_dice_sounds
  struct IniDie {
    int32_t id = -1;
    int roll = 1, initiative = 0;
    bool foe = false;
    const InitDieStyle* style = nullptr;
  };
  std::vector<IniDie> ini_pending;   // thrown at the next drawn frame (the throw needs the UI's size)
  std::vector<IniDie> ini_dice;      // the throw's dice, in InitThrow order
  bool ini_banner = false;           // "Roll for initiative!" (a fight's start; not a joiner's die)
  bool ini_on = false;
  double ini_t0 = 0;                 // NowMs at the first drawn frame
  InitThrow ini;
  std::vector<InitSoundPick> ini_snd;  // the throw's sounds to play (PickSounds), in order
  size_t ini_snd_next = 0;
  int ini_snd_played = 0, ini_snd_failed = 0;
  int ini_throws = 0, ini_draws = 0, ini_fails = 0;
  // Floating text over creatures ("Initiative 7"), until GetTickCount passes `until`.
  struct Float {
    int32_t id;
    std::string text;
    uint32_t until;
  };
  std::vector<Float> floats;
  int party_max = 6;                 // [party] size: portrait slots (6 vanilla, 9 with the party module)
  std::unique_ptr<GameRes> res;      // game resources: icon sizes, spell icons/names (status icons)
  StatusSpans status_spans;          // first-seen length of each buff on each creature
  OrphanMap orphans;                 // parentless spell effects -> the spell they came with (status.h)
  std::vector<std::vector<StatusIconView>> status_party;
  uint32_t status_t0 = 0;            // GetTickCount of the last party status collection
  // Maneuvers (maneuvers.h): Run, Withdraw, Block, Trip/Knockdown, attacks of opportunity.
  bool maneuvers = true;             // [tbc] maneuvers
  bool opportunity = true;           // [tbc] opportunity_attacks
  bool no_push = true;               // [tbc] no_push: walkers never push combatants aside in a fight
  bool keep_queue = true;            // [tbc] keep_queue: an AI's script sequence goes on at its next turn
  bool instant_free = true;          // [tbc] instant_free: instant/cosmetic script actions never take the action (G12)
  bool stranded_end = true;          // [tbc] stranded_end: an AI out of feet re-queuing a chase ends its turn (S53)
  bool neutral_stands = true;        // [tbc] neutral_stands: a neutral combatant whose script chose nothing is not nudged (S58)
  bool confusion_turns = true;       // [tbc] confusion_turns: one confusion roll per turn, nobody commands the confused
  bool confusion_hook = false;       // the engine's confusion die goes through us
  bool ice_knife = true;             // [tbc] ice_knife: a missed Ice Knife lies for 5 s, in a fight for one round
  bool knife_hook = false;
  MissedKnives knives;
  int knives_missed = 0, knives_melted = 0, knives_shattered = 0;  // since install (probe PSTF_IceKnives)
  int knife_x = 0, knife_y = 0;
  int confusion_rolls = 0;           // since install (probe PSTF_Confusion)
  int32_t confusion_id = -1;         // ... the last one: who, and the action it picked
  uint16_t confusion_action = 0;
  bool nudge_sees = true;            // [tbc] nudge_sees: the nudge never targets a party member invisible to the AI (S142)
  bool handback_attack = true;       // [tbc] handback_attack: switching to real time orders idle foes to attack (HandBackOrders)
  bool inventory_items = true;       // [tbc] inventory_items: a potion drunk on the inventory screen is the turn's action
  int inv_used = 0, inv_refused = 0; // inventory items used / refused in fights (PSTF_InventoryUse)
  int hb_backs = 0, hb_ordered = 0, hb_busy = 0, hb_left = 0;  // last hand-back to real time (PSTF_HandBack)
  std::set<int32_t> unseen;          // hostiles left out of the census as unseen (logged once each)
  // Coverage plan phase 0 (docs/TBC_COVERAGE_PLAN.md): what the world does to a fight from outside it.
  bool cutscene_handback = true;     // [tbc] cutscene_handback: cutscene mode ends a fight and starts none (G5)
  bool cut_on = false, cut_logged = false;
  uint64_t scan_area = 0;            // compare only: the area the per-area records below belong to
  std::map<int32_t, uint32_t> first_seen;  // creature id -> world tick it was first seen in this area
  uint32_t fight_tick = 0;           // world tick the running fight started
  std::map<int32_t, int> qlen;       // combatant -> its action count last tick (a held one's growing = from outside)
  std::vector<engine::RegionInfo> regions;  // this area's trigger regions (refreshed every 30 ticks)
  uint32_t regions_at = 0;
  std::map<int32_t, int32_t> in_region;    // combatant -> region id it stands in (-1 none)
  uint32_t rt_round = 0, rt_t0 = 0, rt_last = 0, rt_n = 0, rt_sum = 0;  // world ticks per round
  bool script_timers = true;         // [tbc] script_timers: script timers run one round per round
  std::map<int32_t, TimerClock> timer_clock;
  int stalemate_rounds = 3;          // [tbc] stalemate_rounds: quiet whole rounds that end the fight (0 = never)
  Stalemate stalemate;
  StaleHold stale_hold;               // the stalemate's creatures: no new fight until one of them changed
  bool stale_logged = false;
  uint32_t revive_hold_until = 0;    // world time: no new fight while the engine moves the party after a death
  bool revive_logged = false;
  std::map<int32_t, int> timer_owed;  // whole seconds owed to its script timers at its next turn start
  engine::QueueStash aoo_stash;      // the reactor's script queue while it swings its attack of opportunity
  int aoo_trace_react = 0;           // ... and the ticks of a reaction
  std::map<int32_t, Stance> stance;  // every combatant, from its turn start to the next
  Reaction aoo;                      // the attack of opportunity in progress
  int mop_limit = 3;                 // [tbc] mop_shots: Missile of Patience shots in a turn-based fight (0 = engine's)
  bool mop_hook = false;
  std::map<uint64_t, int> mop_shots;  // hovering missile -> shots fired
  bool mop_end = false;              // the missile fired its last shot: end it (cursor off targeting)
  bool aoo_freeze = false;           // the mover (no walk path) pauses its sprite update for the swing
  bool aoo_fudge = false;            // the reactor keeps the engine's RANGE_FUDGE reach for this reaction
  bool aoo_swing = false;            // the reactor swung (TakeRolls)
  struct Trip {
    int32_t target, attacker;
    Takedown kind;
    int wait;  // ticks until the outcome is read (the save comes as the effect applies)
    int before = 0;  // its running AC effects (opcode 0) before ours
  };
  std::vector<Trip> trips, trip_checks;
  std::map<int32_t, PronePose> poses;  // knocked down: lying / getting up (die cycle, backwards to rise)
  std::map<int32_t, GuardPose> guards; // blocking and swung at: its own swing held half way (SpriteUpdate)
  std::vector<std::string> sounds;   // queued from the swing hook (no Lua inside Swing)
  // Maneuver visuals in the world overlay (Ticks32 ms): dust and smoke puffs (ground_fx.h), the block's shell
  // (block_fx.h: Shield = Block taken, a short flash of the shell; Sparks = a blow the block stopped), a weapon action's hit
  // (strike_fx.h: Strike + the WeaponAct), Turn Undead's light (turn_undead.h).
  enum class FxKind : uint8_t { RunBurst, RunTrail, Smoke, SmokeTrail, KnockDust, Shield, Sparks, TurnLight, Strike = 32, Bolt = 64 };
  bool ground_fx = false;  // ground effects drawn at the floor point (soft_draw), else over the sprites
  struct Fx {
    FxKind kind;
    int32_t id;  // follows this creature (-1: stays at x,y)
    int x, y;
    uint32_t t0;
    uint32_t seed;
    int ax = 0, ay = 0;  // Sparks, Strike: where the blow came from (its attacker's feet; 0,0 = not known)
    int height = 0;      // Strike: the creature's, px on screen
    bool elsewhere = false;  // Strike: the gore or the statusfx module shows it
    bool saved = false;      // Strike: the save held, the lasting effect did not land: half size, half the sparks
  };
  std::vector<Fx> fx;
  uint32_t rng = 0x2545F491u;
  // Counters for tests (PSTF_MoveStats): since install.
  struct MoveStats {
    int runs = 0, withdraws = 0, blocks = 0, block_tries = 0, blocked = 0, takedowns = 0, takedown_hits = 0, prone = 0;
    int aoo = 0, aoo_swung = 0, ai_moves = 0, stood = 0, late_runs = 0;
    int guards = 0, guard_drops = 0, guard_ends = 0;  // Block's guard pose: raised, dropped (hit, new order), lowered
  } ms;
} g;

void FloatText(int32_t id, const std::string& text, uint32_t ms = 1800);
void SayOver(int32_t id, const std::string& text, uint32_t ms = 1800);  // FloatText on every PC of a multiplayer game
void ThrowInitiative(const std::vector<int32_t>& ids, bool banner);
std::vector<StatusIconView> StatusIconsOf(int32_t id, int box, size_t max_icons);
std::vector<ConditionEffect> ConditionEffects(int32_t id);
std::vector<Condition> ConditionsOf(int32_t id, const std::vector<ConditionEffect>& fx);

// The creature's spell is still on its way (a projectile object it cast is in the area): its turn
// waits for flying ones (Adder's Kiss circles 60 ticks before it flies) and for lingering ones that
// still have pulse ticks this round (the round's pulse lands in the caster's turn).
constexpr double kCamTauMs = 60.0;          // camera easing time constant (CameraEase::Step): the camera
                                            // closes 63 % of the gap in 60 ms at any frame rate
constexpr double kCamLockPx = 6.0;          // this close, the camera locks onto the shown position
constexpr int kCamSnapPx = 600;             // a creature this far off the centre is centred at once
struct Pending {
  int flying = 0, lingering = 0;
};
Pending CasterProjectiles(int32_t id, uint64_t area) {
  Pending n;
  for (const auto& o : engine::AllObjects()) {
    if (o.source != id || o.area != area || o.type != 0) continue;  // CProjectile* (type 0, caster +0x68)
    if (g.ice_knife && engine::KnifeOnGround(o.id)) continue;  // it lies there for the round: nobody waits for it
    if (g.proj_pace.IsAura(o.id)) continue;  // Shroud of Shadows: it stays on its caster, no turn waits for it
    if (engine::GlobeTicks(o.id) >= 0) continue;  // it stands there for its rounds (GlobesTurn)
    if (engine::SwarmTicks(o.id) >= 0) continue;  // D2: it bites at its victims' turn starts, its caster needn't wait
    if (!engine::ProjectileLingers(o.id)) ++n.flying;
    else if (!g.pulses.Spent(o.id)) ++n.lingering;
  }
  return n;
}
std::vector<int32_t> LingeringOf(int32_t id) {
  std::vector<int32_t> v;
  for (const auto& o : engine::AllObjects()) {
    if (o.source != id || o.type != 0 || !engine::ProjectileLingers(o.id)) continue;
    if (engine::SwarmTicks(o.id) >= 0 || engine::GlobeTicks(o.id) >= 0) continue;  // BiteSwarms, GlobesTurn
    v.push_back(o.id);
  }
  return v;
}

bool Contains(const std::vector<int32_t>& v, int32_t id) {
  return std::find(v.begin(), v.end(), id) != v.end();
}

// It is this creature's turn: the current one or a member of the swarm acting with it.
bool IsActing(int32_t id) {
  if (id == -1) return false;
  if (id == g.current) return true;
  return std::any_of(g.mates.begin(), g.mates.end(), [&](const Turn& t) { return t.current == id; });
}

// Plan D1: an effect that lands on a combatant while it is not its turn covers one more of its own turns.
bool EffectGraceTarget(int32_t id) {
  return g.running && g.round_effects && Contains(g.in, id) && !IsActing(id);
}
// While it lives, `g` holds this swarm member's turn. No effect for the current creature and for anyone not acting.
// A fight that ends inside (the protagonist's death, a hook) drops the turns: nothing is swapped back then.
class ActAs {
 public:
  explicit ActAs(int32_t id) {
    if (g.mates.empty() || id == -1 || id == g.current) return;
    for (size_t i = 0; i < g.mates.size(); ++i)
      if (g.mates[i].current == id) {
        slot_ = static_cast<int>(i);
        gen_ = g.turn_gen;
        std::swap(static_cast<Turn&>(g), g.mates[i]);
        return;
      }
  }
  ~ActAs() {
    if (slot_ >= 0 && gen_ == g.turn_gen) std::swap(static_cast<Turn&>(g), g.mates[static_cast<size_t>(slot_)]);
  }
  ActAs(const ActAs&) = delete;
  ActAs& operator=(const ActAs&) = delete;

 private:
  int slot_ = -1;
  uint32_t gen_ = 0;
};
// Runs f with each acting creature's turn in `g`, the current one first; stops when who acts changes inside.
template <class F>
void ForActing(F f) {
  std::vector<int32_t> ids{g.current};
  for (const Turn& t : g.mates) ids.push_back(t.current);
  const uint32_t gen = g.turn_gen;
  for (int32_t id : ids) {
    if (id == -1) continue;
    const ActAs as(id);
    f();
    if (g.turn_gen != gen) return;
  }
}
// An attack of opportunity holds its mover, and a mover with more of them to come. The rest of a swarm goes on.
bool AooHolds(int32_t id) { return (g.aoo.Active() && g.aoo.mover == id) || !g.aoo_queue.empty(); }

// The turn at hand is the one the player sees and commands (always, but for the others of a group or swarm).
bool HasFocus() { return g.current == g.focus; }
// Several of the party's side act now ([tbc] shared_turns), not a swarm of foes.
bool PartyGroup() {
  if (g.mates.empty() || !g.dir) return false;
  const Combatant* c = g.dir->Find(g.focus);
  return c && c->r.side == Side::Party && c->r.player;
}

// Its turn is over here and the host does not know yet (a guest's creature).
bool HandedOver(int32_t id) {
  if (id == g.current) return g.handed;
  for (const Turn& t : g.mates)
    if (t.current == id) return t.handed;
  return false;
}
// Only what this PC runs is held: another PC's creature moves here as its own PC says.
bool Held(int32_t id) {
  return g.running && (!IsActing(id) || HandedOver(id)) && id != g.aoo.reactor && Contains(g.in, id) && net::Mine(id);
}

void ManeuverTurnStart(int32_t id);
bool WalkStartProvokes(int32_t cur);
void MopFinish(const char* why);
void HoldStance(int32_t id);
void ManeuverFightEnd();

std::string Who(int32_t id);
std::string Name(int32_t id);
void CLog(const char* kind, const std::string& text);

// A landed Swarm Curse in this fight (D2/D3): its bites, counted per victim as it is first seen. nullptr = real time's: another
// PC's, or neither its caster nor anyone it landed on is in the fight.
SwarmHits* FightSwarm(int32_t caster, int32_t proj) {
  const int ticks = g.running && g.dir && net::Mine(caster) ? engine::SwarmTicks(proj) : -1;
  if (ticks < 0) return nullptr;
  const auto it = g.curse_swarms.find(proj);
  if (it != g.curse_swarms.end()) return &it->second;
  const std::vector<int32_t> victims = engine::SwarmVictims(proj);
  if (!Contains(g.in, caster) &&
      std::none_of(victims.begin(), victims.end(), [](int32_t id) { return Contains(g.in, id); }))
    return nullptr;
  SwarmHits& s = g.curse_swarms[proj];
  s.Land(victims, ticks, g.dir->Round());
  std::string who;
  for (int32_t id : victims) who += (who.empty() ? "" : ", ") + Name(id);
  Log("tbc: %s's Swarm Curse %X landed on %d (%s), %d ticks: bites at their turn starts", Who(caster).c_str(),
      static_cast<unsigned>(proj), static_cast<int>(victims.size()), who.c_str(), ticks);
  CLog("SPELL", Name(caster) + ": Swarm Curse on " + (who.empty() ? "nobody" : who) + ", " +
                    std::to_string((ticks + 74) / 75) + " bites each");
  return &s;
}

bool SwarmCanBite(int32_t id) {
  engine::SpriteInfo s;
  return engine::GetSprite(id, &s) && s.alive;
}

// Projectiles move in their caster's turn; a landed cloud or swarm also stops once it has used this
// round's pulse ticks; one already flying when the fight began flies on (round_rules.h ProjectilePace).
// Casters outside the fight are not paced.
bool ProjectileRuns(int32_t caster, int32_t proj, bool lingers) {
  if (SwarmHits* s = lingers ? FightSwarm(caster, proj) : nullptr) {
    engine::SwarmSetTicks(proj, s->Ticks(&SwarmCanBite));  // this update only animates (or, at 0, flies off)
    return true;
  }
  if (!g.running || !Contains(g.in, caster) || !net::Mine(caster)) return true;
  if (const int32_t ticks = lingers ? engine::GlobeTicks(proj) : -1; ticks >= 0) {
    const bool fresh = g.globes.Fresh(proj, ticks);
    if (fresh) {
      Log("tbc: %s's Globe of Invulnerability %X stands: %d ticks, renewed at its caster's turn starts", Who(caster).c_str(),
          static_cast<unsigned>(proj), ticks);
      CLog("SPELL", Name(caster) + ": Globe of Invulnerability, " + std::to_string((ticks + 71) / 75) + " turns");
    }
    engine::GlobeHold(proj, g.globes.Left(proj), fresh);
    return true;
  }
  if (!g.proj_pace.Known(proj)) {
    std::string spell = engine::CurrentSpell(caster);
    if (spell.empty() && caster == g.current) spell = g.turn_cast_res;
    if (StaysOnCaster(spell)) {
      g.proj_pace.Aura(proj, caster);
      Log("tbc: %s's %s: projectile %X stays on its caster: a round of ticks per caster round, holds no turn (AIUpdate %llX)",
          Who(caster).c_str(), spell.c_str(), static_cast<unsigned>(proj),
          static_cast<unsigned long long>(engine::ProjectileUpdateFn(proj)));
      CLog("SPELL", Name(caster) + ": " + spell + " stays on its caster (projectile " + std::to_string(proj) + ")");
    }
  }
  return g.proj_pace.Runs(caster, proj, IsActing(caster) ? caster : g.current, lingers, &g.pulses);
}

// `next`'s turn begins: a round off each globe it cast; one that still stands protects whoever is inside again, at once.
void GlobesTurn(int32_t next) {
  for (const auto& o : engine::AllObjects()) {
    if (o.type != 0 || o.source != next || engine::GlobeTicks(o.id) < 0 || !g.globes.left.count(o.id)) continue;
    const int32_t left = g.globes.CasterTurn(o.id);
    if (left > 0) engine::GlobeProtect(o.id, left);
    else engine::GlobeHold(o.id, 0, false);
    Log("tbc: %s: Globe of Invulnerability %X %s, %d ticks left", Who(next).c_str(), static_cast<unsigned>(o.id),
        left > 0 ? "renews its protection" : "goes", left);
    CLog("SPELL", Name(next) + (left > 0 ? ": the globe renews its protection" : ": the globe goes"));
  }
}

// D2: `next`'s turn begins: the Swarm Curses on it bite it once. The bite runs at once, so the turn's own checks see it. The
// first turn of a round also bites whoever has no turns. A guest's swarm bites from the guest's PC, whoever plays the victim.
void BiteSwarms(int32_t next) {
  for (const auto& o : engine::AllObjects()) {
    if (o.type != 0) continue;
    SwarmHits* s = FightSwarm(o.source, o.id);
    if (!s) continue;
    std::vector<int32_t> bite{next};
    if (s->round != g.dir->Round()) {
      s->round = g.dir->Round();
      for (const auto& [id, n] : s->left)
        if (n > 0 && !Contains(g.in, id)) bite.push_back(id);
    }
    for (int32_t id : bite) {
      if (!SwarmCanBite(id) || !s->Take(id)) continue;
      const int to_come = s->left[id];
      const bool done = engine::SwarmBite(o.id, id);
      Log("tbc: %s: Swarm Curse %X %s, %d to come", Who(id).c_str(), static_cast<unsigned>(o.id),
          done ? "bites" : "no longer has it in its list", to_come);
      CLog("SPELL", Name(id) + ": Swarm Curse bites, " + std::to_string(to_come) + " to come");
      if (!g.running) return;  // the bite ended the fight: `s` is gone
    }
  }
}

bool Rising(int32_t id) {
  const auto it = g.poses.find(id);
  return it != g.poses.end() && it->second.phase == PronePose::Phase::Rising;
}

// [tbc] rat_pass: cranium rats walk over each other (below, "cranium rats").
bool PassesRats(int32_t id);
std::vector<int32_t> OtherRats(int32_t id);
std::vector<int32_t> StandingRats(int32_t id);

void __fastcall HookProcessAI(void* sprite) {
  const int32_t sid = engine::SpriteIdOf(sprite);
  const ActAs as(sid);
  // freeze_ai: an AI turn that is over but waits for its spell to land runs no more script (its queue is its next
  // turn's: Spell; Wait; IncrementGlobal must not do the next step in the same turn).
  if (Held(sid) || (g.running && Rising(sid)) || (g.running && g.freeze_ai && sid == g.current)) {
    // No scripts or actions while it waits, but spells cast on it land now (round clock frozen).
    if (g.round_effects) engine::HeldEffectsTick(sprite);
    return;
  }
  if (g.smart_walk.detour.Active(sid) && PassesRats(sid)) {  // our leg may end on another rat (MoveToPoint looks at the map)
    const engine::FootprintLift over(OtherRats(sid));
    return g_process_ai(sprite);
  }
  g_process_ai(sprite);
}
// CGameSprite::ProcessPendingTriggers: the other way a creature's script and actions run (a trigger such as
// AttackedBy arrives; ResolveInstants runs instant actions and the next queued action starts). Held the same as
// ProcessAI ([tbc] keep_queue): the triggers stay pending until its own turn. The dead still run theirs (Die()).
void LogBookkeeping(int32_t id, const std::vector<uint16_t>& q);
uint64_t __fastcall HookPendingTriggers(void* sprite, int a2) {
  const ActAs as(engine::SpriteIdOf(sprite));
  if (g.running && g.keep_queue) {
    const int32_t sid = engine::SpriteIdOf(sprite);
    if ((Held(sid) || (g.freeze_ai && sid == g.current)) && !(engine::SpriteState(sid) & sym::kStateDead)) return 0;
  }
  const uint64_t r = g_pending(sprite, a2);
  // The response its script just chose is queued, not run yet: bookkeeping only (Encounters' Hive casters: SetGlobal;
  // Help) is no choice, or the nudge comes before the pass that casts.
  const int32_t sid = engine::SpriteIdOf(sprite);
  if (g.running && sid == g.current && !g.econ.party && !g.remote && !g.econ.action_used && !g.econ.nudged) {
    const std::vector<uint16_t> q = engine::ActionQueue(sid);
    if (OnlyBookkeeping(q.data(), static_cast<int>(q.size())) && g.econ.ScriptBookkept()) LogBookkeeping(sid, q);
  }
  return r;
}
GoHome GoesHome(int32_t cur, const engine::SpriteInfo& s);
void __fastcall HookWalk(void* sprite) {
  const int32_t id = engine::SpriteIdOf(sprite);
  if (!net::Mine(id)) return g_walk(sprite);
  if (Held(id)) return;
  const ActAs as(id);
  if (g.running && id == g.current && AooHolds(id)) {  // attacks of opportunity first
    HoldStance(id);
    return;
  }
  if (g.running && id == g.current && (g.hold_current || Rising(id))) return;  // spent / getting up
  if (g.running && id == g.aoo.reactor) return;  // its attack of opportunity is a swing, never a chase
  if (engine::SpriteInfo s; g.running && id == g.current && !g.econ.party && engine::GetSprite(id, &s) &&
                            IsGoHomeAction(s.action) && GoesHome(id, s) != GoHome::Let) {
    HoldStance(id);  // not a step: ActingTick takes the order away (StayInFight)
    return;
  }
  if (g.running && id == g.current && WalkStartProvokes(id)) {  // its walk leaves reaches: the reactions first (OnTick)
    HoldStance(id);
    return;
  }
  if (g.running && id == g.current && g.stance[id].withdrawn) {
    engine::ForceRun(id, false, g.run_scale_other);  // Withdraw: walk animation and walking speed
  } else if (g.running && g.run && id == g.current) {
    engine::ForceRun(id, true, g.run_scale_other);
  }
  if (g.running && id == g.current && PassesRats(id)) {
    const engine::FootprintLift over(OtherRats(id));  // the step tests its next cell against the live map
    return g_walk(sprite);
  }
  g_walk(sprite);
}
// The engine's path searches of this iteration: a rat's goes over the other rats. Only when all who act are rats (they
// are one swarm or one creature), so that nobody else's search sees the gaps.
void SearchAround(void (*orig)()) {
  if (!g.running || g.current == -1 || !PassesRats(g.current)) return orig();
  for (const Turn& t : g.mates)
    if (!PassesRats(t.current)) return orig();
  // Rats that walk stay: the search takes those out of its copy itself, and once more would turn an empty cell's count
  // into a full one (SnapshotRemoveObject lin 340170 / win 1402AFDB0 does not look whether there is one).
  std::vector<int32_t> rats;
  engine::SpriteInfo s;
  for (int32_t id : StandingRats(g.current))
    if (engine::GetSprite(id, &s) && s.action != 23 && engine::SpriteSequence(id) != static_cast<int16_t>(sym::kSeqWalk))
      rats.push_back(id);
  const engine::FootprintLift over(rats);
  orig();
}

// Effect round clock: every combatant's persistent effects (DoT, regeneration) wait for its turn.
bool FrozenCombatant(int32_t id) { return g.running && g.round_effects && Contains(g.in, id) && net::Mine(id); }

void Say(const std::string& text) {
  Log("tbc: %s", text.c_str());
  const std::string err =
      engine::LuaDoString(("Infinity_DisplayString(" + engine::LuaQuote(text) + ")").c_str());
  if (!err.empty()) Log("tbc: display failed: %s", err.c_str());
}

int PartySlot(int32_t id) {
  auto it = std::find(g.party.begin(), g.party.end(), id);
  return it == g.party.end() ? -1 : static_cast<int>(it - g.party.begin());
}

// The turn at hand is a party member's with its wits about it (also with party AI: tests, demos).
bool PartyTurn() { return PartySlot(g.current) >= 0 && !g.confused && !g.remote; }
std::string Who(int32_t id) {
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  char b[64];
  const int slot = PartySlot(id);
  if (slot >= 0) {
    std::snprintf(b, sizeof b, "party member %d", slot + 1);
  } else if (c && c->r.side == Side::Party) {
    std::snprintf(b, sizeof b, "ally %X", static_cast<unsigned>(id));
  } else {
    std::snprintf(b, sizeof b, "enemy %X", static_cast<unsigned>(id));
  }
  return b;
}

// The on-screen lines' name for a creature ("Round 2: Annah's turn"); one without a name: Who() in the player's language.
std::string WhoShown(int32_t id) {
  if (const auto it = g.names.find(id); it != g.names.end() && !it->second.empty()) return it->second;
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  char hex[16];
  std::snprintf(hex, sizeof hex, "%X", static_cast<unsigned>(id));
  // Out of a fight nobody has registered names yet: a made character still has its own.
  if (engine::SpriteInfo o; engine::GetSprite(id, &o) && o.name_ref < 0)
    if (std::string own = engine::OwnName(id); !own.empty()) return own;
  const int slot = PartySlot(id);
  if (slot >= 0) return Txf(T::tbc_who_party, {std::to_string(slot + 1)});
  return Txf(c && c->r.side == Side::Party ? T::tbc_who_ally : T::tbc_who_enemy, {hex});
}

// --- combat log -------------------------------------------------------------------------------------
std::string Name(int32_t id) {
  char b[16];
  std::snprintf(b, sizeof b, " (%X)", static_cast<unsigned>(id));
  const auto it = g.names.find(id);
  return (it != g.names.end() && !it->second.empty() ? it->second : Who(id)) + b;
}

void StopKeepingScript(int32_t id, const char* why);
void CLog(const char* kind, const std::string& text) {
  if (g.clog_path.empty()) return;
  if (!g.clog) {
    g.clog = plat::OpenLogFile(g.clog_path, true);
    if (!g.clog) return;
  }
  const plat::ClockTime t = plat::LocalClock();
  const uint32_t round = g.dir ? g.dir->Round() : 0;
  const uint32_t into = g.current != -1 && g.last_time >= g.turn_w0 ? g.last_time - g.turn_w0 : 0;
  const std::string line = CombatLogLine(t.hour, t.minute, t.second, t.ms, g.last_time, round, into, kind, text);
  std::fputs(line.c_str(), g.clog);
  std::fputc('\n', g.clog);
  std::fflush(g.clog);
  g.clog_last.push_back(line);
  if (g.clog_last.size() > 100) g.clog_last.pop_front();
}
void LogBookkeeping(int32_t id, const std::vector<uint16_t>& q) {
  CLog("QUEUE", Name(id) + ": its script only did bookkeeping [" + QueueText(q.data(), static_cast<int>(q.size())) +
                    "]: its next pass chooses");
}

// Names come from the TLK through the engine's Lua (Infinity_FetchString), once per creature.
void RegisterNames(const std::vector<int32_t>& ids) {
  std::string code;
  for (int32_t id : ids) {
    if (g.names.count(id)) continue;
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    g.names[id] = "";
    // A made character has no name string: it carries its name as text (else the HUD called it "party member N").
    if (o.name_ref < 0 && !(g.names[id] = engine::OwnName(id)).empty()) Log("tbc: own name of %X: %s", id, g.names[id].c_str());
    if (o.name_ref >= 0)
      code += "PSTF_SetName(" + std::to_string(id) + ", Infinity_FetchString(" + std::to_string(o.name_ref) + ")) ";
  }
  if (!code.empty()) engine::LuaDoString(code.c_str());
}

// A TLK text through the engine's Lua, fetched once per strref.
const std::string& TlkText(int ref) {
  if (!g.tlk.count(ref)) {
    g.tlk[ref] = "";
    const std::string r = std::to_string(ref);
    engine::LuaDoString(("PSTF_SetTlk(" + r + ", Infinity_FetchString(" + r + "))").c_str());
  }
  return g.tlk[ref];
}

std::string HpText(int32_t id) {
  engine::SpriteInfo o;
  if (!engine::GetSprite(id, &o)) return "gone";
  return std::to_string(o.hp) + "/" + std::to_string(o.max_hp);
}

void MindSaw(int32_t victim, int damage);  // party_ai.inl

// Every combatant's HP change, with whose turn it happened in.
void LogHpChanges() {
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    const auto it = g.hp_seen.find(id);
    if (it != g.hp_seen.end() && it->second != o.hp) {
      if (g.smart_party && o.hp < it->second) MindSaw(id, it->second - std::max<int>(0, o.hp));
      char b[64];
      std::snprintf(b, sizeof b, " %d -> %d (%+d)", it->second, o.hp, o.hp - it->second);
      CLog(o.hp < it->second ? "DAMAGE" : "HEAL", Name(id) + b + (g.current != -1 ? ", in the turn of " + Name(g.current) + (g.mates.empty() ? "" : " and those acting with it") : ""));
    }
    g.hp_seen[id] = o.hp;
  }
}

void EndFight(const char* why) {
  g.timer_clock.clear();
  g.timer_owed.clear();
  if (!g.running) return;
  g.net.why = why;
  Log("tbc: fight %u over (%s) after %u rounds", g.fights, why, g.dir ? g.dir->Round() : 0);
  {
    std::string hps;
    for (int32_t id : g.in) hps += "\n      " + Name(id) + " hp " + HpText(id);
    CLog("END", "fight " + std::to_string(g.fights) + " over (" + why + ") after " +
                    std::to_string(g.dir ? g.dir->Round() : 0) + " rounds" + hps);
  }
  if (g.run)
    for (int32_t id : g.in)
      if (net::Mine(id)) engine::ForceRun(id, false, g.run_scale_other);
  if (g.sight && !g.party.empty()) engine::RevealCombatants(g.party[0], {}, 0);
  if (engine::ActiveScreen() == engine::Screen::World) {
    // The fight's selection lock may leave nobody selected (a foe's turn): the selection from before the fight comes back.
    const std::vector<int32_t> party = engine::PartyIds();
    std::vector<bool> alive;
    bool any = false;
    for (int32_t id : party) {
      engine::SpriteInfo o;
      alive.push_back(engine::GetSprite(id, &o) && o.alive);
      any = any || engine::IsSelected(id);
    }
    const std::vector<int32_t> sel = SelectionAfterFight(party, alive, g.pre_select, any);
    if (!sel.empty()) {
      std::string names;
      for (int32_t id : sel) names += (names.empty() ? "" : ", ") + Who(id);
      Log("tbc: nobody selected as the fight ends: selecting %s", names.c_str());
      engine::SelectSet(sel);
    }
  }
  g.nudged = -1;
  ManeuverFightEnd();  // prone combatants stand up (before g.running goes: their effects are ours)
  if (g.ini_on || !g.ini_pending.empty()) Log("tbc: initiative dice put away: the fight is over");
  g.ini_on = false;
  g.ini_pending.clear();
  g.running = false;
  engine::ForgetOnsets();
  g.pulses.Clear();
  g.proj_pace.Clear();
  g.curse_swarms.clear(), g.globes.Clear();
  g.in.clear();
  g.hp_seen.clear();
  g.persist_seen.clear();
  g.persist_pulsed.clear();
  g.mates.clear();
  ++g.turn_gen;
  g.current = g.focus = g.switch_to = -1;
  g.net.aoo_asked.clear();
  g.dir.reset();
  g.hold_current = false;
  g.line.clear();
  if (!g.auto_party || g.smart_party) {
    // Give the party its own AI scripts back if the fight turned them off.
    const std::string e = engine::LuaDoString("if pstfAiRestore then game:ToggleAI() pstfAiRestore = false end");
    if (!e.empty()) Log("tbc: party AI restore failed: %s", e.c_str());
  }
  if (g.hud) {
    const std::string err = engine::LuaDoString(
        "pstfTbc = {on=false,cards={},dots={},rdots={}} if Infinity_IsMenuOnStack('PSTF_TBC') then Infinity_PopMenu('PSTF_TBC') end");
    if (!err.empty()) Log("tbc: hud close failed: %s", err.c_str());
  }
  Say(Tx(T::tbc_over));
}

// The tbc tick handler faulted and is off (core/tick.cpp): the fight it ran would stay held forever (Held() reads
// g.running; nobody ends a turn any more). End it as a hand-back, and start no new one this session (S179).
void OnTickFault(uint64_t) {
  Log("tbc: the turn-based tick faulted: %s, no new fight this session (real time)",
      g.running ? "the fight hands back" : "no fight was running");
  g.no_fight = true;
  EndFight("the turn-based tick faulted");
}

// No new fight: the player chose real time, a test asked for none, or the tick faulted.
bool NoFights() { return g.no_fight || !g.turn_based; }

// It is a party member's turn, but not the player's ([tbc] turn_lock, turn_control.h).
bool TurnLocked() {
  return g.running && PartySlot(g.current) >= 0 &&
         (g.remote || g.handed || g.confused || (g.turn_lock && (g.unsettled || g.control != Control::Player || g.econ.engine_controlled)));
}
// The player on this PC can take over this acting creature (it may be busy right now: then orders wait).
bool Commandable(const Turn& t) {
  return PartySlot(t.current) >= 0 && !t.remote && !t.handed && !t.confused && !t.unsettled && !t.end_requested && t.econ.party &&
         !t.econ.engine_controlled && t.control == Control::Player && g.dir && Contains(g.dir->Acting(), t.current);
}
// The one who has the orders still aims: a spell with missiles left, or one that will ask for its next target as soon as
// the first is off. The target cursor is one for the whole game, so nobody else can be picked until it is done.
bool FocusAims() {
  if (g.aiming || engine::GameCursorState() != 0) return true;
  return (g.hold == Hold::Acting || g.hold == Hold::Spell) &&
         (engine::MultiFireLeft(g.current) > 0 || (g.mop_hook && engine::MopUp()) || g.turn_cast_res == "SPWI207" || g.turn_cast_res == "SPWI811");
}
// The player may give the party member whose turn it is an order now.
bool OrdersOk() {
  if (!g.turn_lock || !g.econ.party) return !TurnLocked();
  return !TurnLocked() && MayOrder(g.control, g.hold, g.aiming);
}
std::string NoOrdersWhy() {
  if (g.remote) return "another player's turn";
  if (g.handed) return "its turn is over, the host has not moved on yet";
  return TurnLocked() ? std::string("not the player's: ") + ControlWhy(engine::SpriteState(g.current)) : HoldName(g.hold);
}

// A potion drunk on the inventory screen (engine::InstallInventoryUseHook): in a fight, the turn's action of the one
// whose turn it is; anyone else is told why and nothing is drunk.
bool InventoryGate(int32_t sprite) {
  const ActAs as(sprite);  // one of the group that acts now, whoever has the orders
  const bool turn = g.running && sprite == g.current;
  if (turn && g.inventory_items && !OrdersOk()) {
    ++g.inv_refused;
    Log("tbc: %s may not use an inventory item now (%s)", Who(sprite).c_str(), NoOrdersWhy().c_str());
    CLog("ACTION", Name(sprite) + " inventory item refused: " + NoOrdersWhy());
    Say(g.control == Control::Player && !g.unsettled ? Tx(T::tbc_action_busy) : Txf(T::tbc_turn_own, {WhoShown(sprite)}));
    return false;
  }
  const InvUse u = InventoryUse(g.inventory_items, g.running, Contains(g.in, sprite), turn, turn && g.econ.action_used);
  if (u == InvUse::Free) return true;
  if (u == InvUse::Spend) {
    g.econ.SpendItem();
    ++g.inv_used;
    Log("tbc: %s drinks an item from the inventory: its action this turn", Who(sprite).c_str());
    CLog("ACTION", Name(sprite) + " uses an item from the inventory (the turn's action)");
    return true;
  }
  ++g.inv_refused;
  Log("tbc: %s may not use an inventory item now (%s)", Who(sprite).c_str(),
      u == InvUse::NotTurn ? "not its turn" : "its action is used");
  CLog("ACTION", Name(sprite) + " inventory item refused: " + (u == InvUse::NotTurn ? "not its turn" : "action used"));
  Say(u == InvUse::NotTurn ? Tx(T::tbc_item_not_turn) : Tx(T::tbc_item_action_used));
  return false;
}

// The attack order for a combatant whose own script has nothing for it (the turn nudge, the hand-back to real time).
// Hostiles go for the nearest living party member it can see (PlayerN needs no line of sight, unlike NearestEnemyOf);
// allies for the nearest enemy they can see. "" = every party member is invisible to it (`hidden` counts them).
std::string AttackOrderFor(int32_t id, const engine::SpriteInfo& s, int* hidden) {
  std::string order = "Attack(NearestEnemyOf(Myself))";
  *hidden = 0;
  const Combatant* me = g.dir ? g.dir->Find(id) : nullptr;
  if (!me || me->r.side != Side::Hostile) return order;
  long long best = -1;
  const int32_t see_inv = engine::DerivedStat(id, 81), true_sight = engine::DerivedStat(id, 118);
  for (size_t i = 0; i < g.party.size(); ++i) {
    engine::SpriteInfo p;
    if (!engine::GetSprite(g.party[i], &p) || !p.alive || p.area != s.area) continue;
    if (!NudgeTargetSeen(engine::SpriteState(g.party[i]), see_inv, true_sight, g.nudge_sees)) {
      ++*hidden;
      continue;
    }
    const long long dx = p.x - s.x, dy = p.y - s.y, d = dx * dx + dy * dy;
    if (best < 0 || d < best) best = d, order = "Attack(Player" + std::to_string(i + 1) + ")";
  }
  return best < 0 && *hidden > 0 ? std::string() : order;
}

// Its script sends it back to its post in the middle of the fight (IsGoHomeAction) although a foe is in its sight.
bool Foes(int32_t a, int32_t b);
bool g_stay_in_fight = true;  // probe PSTF_StayInFight (0 = the old way, the A/B)
int g_stayed = 0, g_stay_attacks = 0;
GoHome GoesHome(int32_t cur, const engine::SpriteInfo& s) {
  if (!g_stay_in_fight || !IsGoHomeAction(s.action) || g.confused || !NudgeAllowed(s.ea, g.neutral_stands)) return GoHome::Let;
  bool sees = false;
  const int32_t see_inv = engine::DerivedStat(cur, 81), true_sight = engine::DerivedStat(cur, 118);
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (id == cur || !Foes(id, cur) || !engine::GetSprite(id, &o) || !o.alive || o.area != s.area) continue;
    if (!NudgeTargetSeen(engine::SpriteState(id), see_inv, true_sight, g.nudge_sees)) continue;
    if ((sees = engine::SeesPoint(cur, s.x, s.y, o.x, o.y))) break;
  }
  return GoHomeInFight(g.econ.party, EngineDrivesAi(engine::SpriteState(cur)), sees, g.econ.did_something, g.econ.action_used,
                       g.econ.nudged);
}
void StayInFight(int32_t cur, engine::SpriteInfo* s) {
  const GoHome how = GoesHome(cur, *s);
  if (how == GoHome::Let) return;
  int hidden = 0;
  const std::string order = how == GoHome::Attack ? AttackOrderFor(cur, *s, &hidden) : std::string();
  const std::string was = ActionName(s->action);
  engine::ClearAI(cur);
  engine::DropPath(cur);
  engine::DropSearch(cur);
  s->action = 0, s->has_path = false;
  ++g_stayed;
  if (!order.empty() && engine::EvalAs(cur, order)) {
    ++g_stay_attacks;
    g.econ.nudged = true;
    g.econ.idle = 0;
    g.nudged = cur;
    engine::SetNoInterrupt(cur);
  }
  CLog("AI", Name(cur) + " stays in the fight: " + was + " left out" + (order.empty() ? "" : ", ordered " + order));
}

// The player switched to real time mid-fight. Each turn end cleared the AI's actions, and the turn nudge gave the
// idle ones their attack; many scripts attack only once, on a trigger (Enemy() then Attack in a dialogue), so in real
// time they would stand there for good. Each combatant that is not in the party and has nothing to do now gets the
// nudge's attack order, as the fight it was in would go on in real time ([tbc] handback_attack).
void HandBackOrders() {
  if (!g.dir) return;
  if (!g.handback_attack) {
    ++g.hb_backs, g.hb_ordered = g.hb_busy = g.hb_left = 0;
    Log("tbc: hand-back to real time: no attack orders (handback_attack=0)");
    return;
  }
  int ordered = 0, busy = 0, skipped = 0;
  for (int32_t id : g.in) {
    if (PartySlot(id) >= 0 || !net::Mine(id)) continue;
    engine::SpriteInfo s;
    if (!engine::GetSprite(id, &s)) continue;
    const int64_t state = engine::SpriteState(id);
    const bool idle = IsIdleAction(s.action) || IsWaitAction(s.action);
    const HandBack h = HandBackFor(s.alive, idle, s.has_path, EngineDrivesAi(state), NudgeAllowed(s.ea, g.neutral_stands));
    if (h == HandBack::Busy) {
      ++busy;
      CLog("MODE", Name(id) + " keeps its " + ActionName(s.action) + (s.has_path ? " (walking)" : "") + " in real time");
      continue;
    }
    if (h != HandBack::Order) {
      if (h != HandBack::Dead) ++skipped;
      if (h != HandBack::Dead)
        Log("tbc: %s: no attack ordered at the hand-back (%s)", Who(id).c_str(), HandBackName(h));
      continue;
    }
    int hidden = 0;
    const std::string order = AttackOrderFor(id, s, &hidden);
    if (order.empty()) {
      ++skipped;
      Log("tbc: %s: no attack ordered at the hand-back (%d party member(s) invisible to it)", Who(id).c_str(), hidden);
      continue;
    }
    engine::ClearAI(id);  // its script's waits would hold the order back
    const bool ok = engine::EvalAs(id, order);
    engine::SetNoInterrupt(id);  // its script must not replace it with its waits; lifted when its queue is empty
    ++ordered;
    Log("tbc: %s idle at the hand-back to real time (%s): ordered %s (%s)", Who(id).c_str(), ActionName(s.action).c_str(),
        order.c_str(), ok ? "ok" : "failed");
    CLog("MODE", Name(id) + " idle at the hand-back (" + ActionName(s.action) + "): ordered " + order);
  }
  ++g.hb_backs, g.hb_ordered = ordered, g.hb_busy = busy, g.hb_left = skipped;
  Log("tbc: hand-back to real time: %d attack order(s), %d busy with their own action, %d left standing", ordered, busy,
      skipped);
}

// The player's combat mode (button, key, options panel). Real time hands a running fight back at once, the way a
// cutscene does; turn-based lets the next scan start one if hostiles are near. The HUD reads it as Lua pstfTurnBased
// (UpdateStatusHud, every frame).
constexpr const char* kModeButton = "the HUD button";  // PSTF_CombatMode's `who` from pstfModeClick (hud.cpp)
// The HUD button's own sound (not the key, the options panel or a probe): turn_based_enter|exit.wav, played by the game's
// mixer as override\PFTBON|PFTBOFF.WAV (sound/ui_sounds.h), so the volume sliders reach it.
void ModeSound(bool on) {
  const bool ok = sound::PlayUiSound(on ? sound::UiSound::TurnBasedEnter : sound::UiSound::TurnBasedExit);
  ++g.mode_sounds;
  Log("tbc: combat mode sound %s (%s)", on ? "turn_based_enter.wav" : "turn_based_exit.wav", ok ? "playing" : "not played");
}
void SetTurnBased(bool on, const std::string& how, bool save) {
  if (net::Role() == NetRole::Guest) {
    // The host's game switches for everybody; its next snapshot brings the change here (TakeHostRules).
    if (g.net.borrowed && on == g.turn_based) return;
    net::NetWriter w(net::NetMsg::Mode);
    w.U8(on ? 1 : 0);
    const bool sent = net::Send(w.Bytes());
    g.net.mode_click = sent && how == kModeButton;
    Log("tbc: %s asked for %s: %s", how.c_str(), on ? "turn-based" : "real time", sent ? "the host is asked" : "nobody to ask");
    return;
  }
  if (on == g.turn_based) return;
  const bool was_running = g.running;
  g.turn_based = on;
  ++g.mode_switches;
  Log("tbc: combat mode: %s (%s)%s", on ? "turn-based" : "real time with pause", how.c_str(),
      !on && was_running ? ", the running fight hands back" : (on && g.no_fight ? ", but fights are off (test or fault)" : ""));
  CLog("MODE", std::string(on ? "turn-based" : "real time with pause") + " (" + how + ")");
  if (!on && was_running) {
    HandBackOrders();  // before EndFight: it needs the fight's combatants and sides
    EndFight("switched to real time");
  }
  if (save && !SaveConfigValue("tbc.turn_based", on ? "1" : "0")) Log("tbc: combat mode not saved to pst_forever.ini");
  if (g.hud) engine::LuaDoString(on ? "pstfTurnBased = true" : "pstfTurnBased = false");  // the button now, not next tick
  Say(on ? Tx(T::tbc_mode_turn) : Tx(T::tbc_mode_real));
  if (how == kModeButton) ModeSound(on);
}

// The protagonist died and gets up (engine::InstallDeathHook, after CScreenWorld::StartDeath): the engine has
// queued a party LeaveAreaLUA to the area's revival point (or the Mortuary). A held party never runs it (he got up
// in place, beside his killer, again and again: scenario S46), so the fight ends now, as the area change would,
// and none starts while the party gets there.
constexpr uint32_t kReviveHoldTicks = 90;
void OnProtagonistDeath() {
  Log("tbc: the Nameless One gets up: the engine moves the party (revival point or the Mortuary)%s",
      g.running ? ", the fight ends" : "");
  CLog("DEATH", "the Nameless One gets up; the engine moves the party");
  EndFight("the Nameless One died: the engine moves the party");
  g.revive_hold_until = g.last_time + kReviveHoldTicks;
  g.revive_logged = false;
}

// The creature's swarm kind for this fight (swarm.h FitsSwarm), 0 = it acts alone. Its name must be registered.
int32_t SwarmKindOf(int32_t id, uint8_t ea) {
  if (!g.swarm) return 0;
  std::vector<int> hps;
  for (int32_t p : g.party) {
    engine::SpriteInfo o;
    if (engine::GetSprite(p, &o)) hps.push_back(o.max_hp);
  }
  const int avg = AverageHp(hps);
  engine::SpriteInfo s;
  SwarmView v;
  const auto it = g.names.find(id);
  if (it != g.names.end()) v.name = it->second;
  v.hostile = IsHostileEa(ea);
  v.caster = engine::HasMemorizedSpells(id) != 0;  // unknown: alone
  if (engine::GetSprite(id, &s)) v.max_hp = s.max_hp;
  v.xp = engine::DerivedStat(id, 43);  // XPVALUE
  const SwarmFit f = FitsSwarm(v, avg, g.swarm_hp);
  CLog("SWARM", Name(id) + ": " + SwarmFitName(f) + " (max hp " + std::to_string(v.max_hp) + ", at most " +
                    std::to_string(SwarmHpLimit(avg, g.swarm_hp)) + "; xp " + std::to_string(v.xp) +
                    ", at most " + std::to_string(SwarmXpLimit(avg)) + ")");
  return f == SwarmFit::Yes ? SwarmKind(v.name) : 0;
}

Recruit ToRecruit(const Seen& s) {
  const bool party_side = s.party || IsFriendlyEa(s.ea) || s.ally;
  return {s.id, party_side ? Side::Party : Side::Hostile, 0, 2, 0, party_side ? 0 : SwarmKindOf(s.id, s.ea), s.party};
}
// Two swarm members in one view (swarm.h kSwarmNearPx).
bool SwarmNear(int32_t a, int32_t b) {
  engine::SpriteInfo x, y;
  return engine::GetSprite(a, &x) && engine::GetSprite(b, &y) && Near(x.x, x.y, y.x, y.y, kSwarmNearPx);
}
void ApplySwarmRule() {
  if (!g.dir) return;
  g.dir->SetSwarmRule(g.swarm ? g.swarm_max : 0, &SwarmNear);
  g.dir->SetShared(g.shared && !g.auto_party);  // party AI (tests, demos): one after the other, nobody to cooperate
}

void OpenFight(const std::vector<int32_t>& ids, uint32_t now);
void OnMouseButton(const engine::MouseEvent& e);
void StartFight(const std::vector<Seen>& join, uint32_t now) {
  // Not at the install: SDL is not initialized yet then, and SDL_AddEventWatch faults on its missing lock.
  static const bool watching = engine::WatchMouse(&OnMouseButton);
  static bool said = false;
  if (!watching && !std::exchange(said, true))
    Log("tbc: SDL_AddEventWatch differs from the manifest: the player's clicks are not in the combat log");
  std::vector<Recruit> who;
  {
    std::vector<int32_t> ids;
    for (const auto& s : join) ids.push_back(s.id);
    RegisterNames(ids);  // the swarm kinds are names
  }
  for (const auto& s : join) who.push_back(ToRecruit(s));
  g.dir = std::make_unique<Director>(plat::Ticks32() | 1u, g.round_ticks);
  g.stalemate = Stalemate{};
  ApplySwarmRule();
  g.dir->Start(who, now);
  std::vector<int32_t> ids;
  for (const auto& r : who) ids.push_back(r.id);
  for (const auto& s : join)
    if (!s.party && !IsHostileEa(s.ea) && !IsFriendlyEa(s.ea))
      Log("tbc: %s joins as a neutral fighting %s: %s side", Who(s.id).c_str(), Who(s.target).c_str(),
          s.ally ? "party" : "hostile");
  OpenFight(ids, now);
}

// g.dir has the order (ours, or a mirror of the host's): the fight begins on this PC.
void OpenFight(const std::vector<int32_t>& ids, uint32_t now) {
  g.pre_select.clear();
  for (int32_t id : engine::PartyIds())
    if (engine::IsSelected(id)) g.pre_select.push_back(id);
  g.in = ids;
  engine::SeedEffectGrace(g.in);  // D1: the buffs already on at fight start are not new landings
  for (int32_t id : ids)
    if (net::Mine(id)) engine::DropPath(id);  // nobody keeps walking into someone else's turn
  g.running = g.dir->Running();
  gameplay::TurnFightOpens();
  g.mates.clear();
  ++g.turn_gen;
  g.current = g.focus = g.switch_to = -1;
  ++g.fights;
  g.fight_tick = now;
  g.rt_round = 0, g.rt_t0 = 0;
  g.qlen.clear();
  g.in_region.clear();
  std::string order;
  for (int32_t id : g.dir->Order()) order += (order.empty() ? "" : ", ") + Who(id);
  Log("tbc: fight %u starts, %zu combatants, order: %s", g.fights, ids.size(), order.c_str());
  RegisterNames(g.dir->Order());
  g.floats.clear();
  g.ini_on = false;
  g.ini_pending.clear();
  ThrowInitiative(g.dir->Order(), true);
  {
    std::string lines;
    for (int32_t id : g.dir->Order()) {
      const Combatant* c = g.dir->Find(id);
      engine::CombatStats st;
      engine::GetCombatStats(id, &st);
      char b[96];
      std::snprintf(b, sizeof b, " %s hp %s, THAC0 %d, AC %d, initiative %d", c && c->r.side == Side::Hostile ? "foe  " : "party",
                    HpText(id).c_str(), st.thac0, st.ac, c ? c->initiative : 0);
      lines += "\n      " + Name(id) + b;
    }
    CLog("START", "fight " + std::to_string(g.fights) + ", " + std::to_string(ids.size()) + " combatants in initiative order:" + lines);
  }
  if (!g.auto_party || g.smart_party) {
    // The party's AI scripts would attack on their own (retaliation, "attack nearest") whenever their
    // turn comes: in turn-based combat the player gives every order. The engine's own Toggle AI.
    const std::string e = engine::LuaDoString(
        "pstfAiRestore = false if game:GetPartyAI() then game:ToggleAI() pstfAiRestore = true end "
        "PSTF_Note('party AI on: ' .. tostring(game:GetPartyAI()) .. ', will restore: ' .. tostring(pstfAiRestore))");
    if (!e.empty()) Log("tbc: party AI off failed: %s", e.c_str());
  }
  Say(g.mode_vk > 0 ? Txf(T::tbc_start_keys, {KeyName(g.end_turn_vk), KeyName(g.mode_vk)})
                    : Txf(T::tbc_start_key, {KeyName(g.end_turn_vk)}));
}

std::vector<StaleHold::At> StaleAt(const std::vector<Seen>& who) {
  std::vector<StaleHold::At> v;
  for (const auto& s : who) {
    engine::SpriteInfo o;
    if (engine::GetSprite(s.id, &o)) v.push_back({s.id, o.x, o.y, o.hp});
  }
  return v;
}

// Phase 0 probes while a fight runs: world ticks per round, a held combatant's queue growing (an outside script,
// a dialogue, our attack of opportunity), combatants stepping into trigger regions (combat.log TRAP/REGION).
void WatchFight(uint32_t now) {
  const uint32_t r = g.dir->Round();
  if (r != g.rt_round) {
    if (g.rt_round && g.rt_t0 && now > g.rt_t0) {
      g.rt_last = now - g.rt_t0;
      ++g.rt_n;
      g.rt_sum += g.rt_last;
      CLog("ROUND", "round " + std::to_string(g.rt_round) + " took " + std::to_string(g.rt_last) + " world ticks (" +
                        std::to_string(g.in.size()) + " combatants)");
    }
    g.rt_round = r;
    g.rt_t0 = now;
  }
  for (int32_t id : g.in) {
    const std::vector<uint16_t> q = engine::ActionQueue(id);
    int n = 0;
    for (uint16_t a : q) n += a != 0;
    const auto it = g.qlen.find(id);
    // (an attack of opportunity is our own order to a held reactor: combat.log AOO says so)
    if (!IsActing(id) && id != g.aoo.reactor && it != g.qlen.end() && n > it->second) {
      const std::string t = QueueText(q.data(), static_cast<int>(q.size()));
      Log("tbc: %s: held, queue grew [%s] (from outside its turn)", Who(id).c_str(), t.c_str());
      CLog("QUEUE", Name(id) + " held, queue grew [" + t + "] from outside its turn (in the turn of " + Name(g.current) + ")");
    }
    g.qlen[id] = n;
  }
  if (g.party.empty()) return;
  if (g.regions_at == 0 || now - g.regions_at >= 30) {
    g.regions = engine::RegionsNear(g.party[0]);
    g.regions_at = now ? now : 1;
  }
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    int32_t at = -1;
    const engine::RegionInfo* hit = nullptr;
    for (const auto& ri : g.regions) {
      std::vector<RegionPt> poly;
      for (size_t i = 0; i + 1 < ri.xy.size(); i += 2) poly.push_back({ri.xy[i], ri.xy[i + 1]});
      if (InRegion(poly, ri.l, ri.t, ri.r, ri.b, o.x, o.y)) {
        at = ri.id, hit = &ri;
        break;
      }
    }
    int32_t& was = g.in_region.emplace(id, -2).first->second;
    if (at != was && hit && was != -2) {
      const std::string text = Name(id) + " enters " + RegionKindName(hit->kind) + " region " + hit->name + " (script " +
                               (hit->script.empty() ? "-" : hit->script) + ", trapped " + (hit->trapped ? "1" : "0") +
                               ", detected " + (hit->detected ? "1" : "0") + ") " +
                               (IsActing(id) ? "in its own turn" : "while held, in the turn of " + Name(g.current));
      CLog(hit->kind == 0 ? "TRAP" : "REGION", text);
      Log("tbc: %s", text.c_str());
    }
    was = at;
  }
}

void Scan(uint32_t now) {
  g.party = engine::PartyIds();
  if (g.party.empty()) return;
  engine::SpriteInfo leader;
  if (!engine::GetSprite(g.party[0], &leader)) return;
  if (g.running && leader.area != g.area) {
    EndFight("area changed");
  }
  g.area = leader.area;
  if (g.scan_area != leader.area) {
    g.scan_area = leader.area;
    g.first_seen.clear();
    g.regions.clear();
    g.regions_at = 0;
    g.in_region.clear();
    g.unseen.clear();
  }
  // Cutscene mode (G5): a running fight hands back at once; none starts while it is on (the cutscene scripts drive
  // the creatures, CutSceneId); hostiles made during it start their fight after EndCutSceneMode.
  const bool cut = g.cutscene_handback && engine::CutsceneMode();
  if (cut != g.cut_on) {
    g.cut_on = cut;
    g.cut_logged = false;
    Log("tbc: cutscene mode %s", cut ? "on" : "off");
  }
  if (cut && g.running) {
    Log("tbc: cutscene mode: fight %u hands back", g.fights);
    EndFight("cutscene mode");
  }

  std::vector<Seen> seen;
  for (const auto& s : engine::AllSprites()) {
    if (s.area != g.area) continue;
    // A creature a script hid (SetRenderable) is out of the engine's own target searches: it starts and joins no
    // fight. One already in the fight stays in it: a spell cinematic hides its crowd for a few seconds.
    if (!s.renderable && !Contains(g.in, s.id) && !Contains(g.party, s.id)) {
      if (s.alive && IsHostileEa(s.ea)) engine::HiddenSprite(s, "turn-based fight");
      continue;
    }
    g.first_seen.emplace(s.id, now);
    seen.push_back({s.id, Contains(g.party, s.id), s.ea, s.alive, s.x, s.y, s.target,
                    IsAttackAction(s.action) || IsCastAction(s.action)});
    if (!seen.back().party && IsHostileEa(s.ea)) seen.back().seen = engine::PartyVisBits(s.id) != 0;  // -1 unreadable: seen
  }
  std::vector<int32_t> hostile_side;
  for (int32_t id : g.in)
    if (const Combatant* hc = g.dir ? g.dir->Find(id) : nullptr)
      if (hc->r.side == Side::Hostile) hostile_side.push_back(id);
  const CensusOut c = Census(seen, g.in, g.running, g.radii, hostile_side);
  // A hostile in start/join range that the party cannot see and that fights nobody of ours (behind a wall or a
  // closed door) is left out: logged once per creature and area each time it goes unseen.
  for (const auto& s : seen) {
    const bool hidden = g.radii.sees && s.alive && !s.party && IsHostileEa(s.ea) && !Contains(g.in, s.id) &&
                        NearAnyParty(s, seen, g.running ? g.radii.join : g.radii.start) && !s.seen &&
                        !Engaged(s, seen, g.in);
    if (hidden && g.unseen.insert(s.id).second)
      Log("tbc: %s is hostile and near but unseen (no party sight of its tile, engaged with nobody): %s",
          Who(s.id).c_str(), g.running ? "does not join" : "starts no fight");
    else if (!hidden && s.seen)
      g.unseen.erase(s.id);
  }
  if (!g.running) {
    if (c.start && !NoFights() && !g.stale_hold.at.empty()) {
      if (g.stale_hold.Holds(StaleAt(c.join))) {
        if (!g.stale_logged) Log("tbc: no new fight: the stalemate's creatures stand as they stood");
        g.stale_logged = true;
        return;
      }
      Log("tbc: stalemate hold over (a creature moved, was hurt or arrived)");
      g.stale_hold.at.clear();
    }
    if (c.start && !NoFights() && now < g.revive_hold_until) {
      if (!g.revive_logged) Log("tbc: no new fight: the party is on its way to the Nameless One's revival point");
      g.revive_logged = true;
      return;
    }
    if (c.start && !NoFights() && cut) {
      if (!g.cut_logged) {
        size_t n = 0;
        for (const auto& s : c.join) n += s.party ? 0 : 1;
        Log("tbc: no fight in cutscene mode (%zu hostiles seen)", n);
      }
      g.cut_logged = true;
      return;
    }
    if (c.start && !NoFights()) StartFight(c.join, now);
    return;
  }
  // A combatant whose EA crossed a cutoff (a neutral ally turned hostile by its script, a charmed foe) changes sides.
  for (const auto& s : seen) {
    const Combatant* sc = !s.party && s.alive && Contains(g.in, s.id) ? g.dir->Find(s.id) : nullptr;
    const int want = SideOfEa(s.ea);
    if (!sc || !want) continue;
    const Side side = want == 1 ? Side::Party : Side::Hostile;
    if (sc->r.side == side) continue;
    Log("tbc: %s changes sides (EA %u): now %s side", Who(s.id).c_str(), s.ea, want == 1 ? "party" : "hostile");
    CLog("SIDE", Name(s.id) + " now fights on the " + (want == 1 ? "party" : "hostile") + " side (EA " + std::to_string(s.ea) + ")");
    g.dir->SetSide(s.id, side);
    if (!g.dir->Running()) break;
    g.dir->SetSwarm(s.id, side == Side::Hostile ? SwarmKindOf(s.id, s.ea) : 0);
  }
  for (int32_t id : c.leave) {
    engine::SpriteInfo o;
    const bool there = engine::GetSprite(id, &o) && o.area == g.area;
    const bool gone = !engine::GetSprite(id, &o);  // no object any more: destroyed (DestroySelf) or its schedule
    if (gone) {
      Log("tbc: %s vanished (destroyed/schedule) mid-fight", Who(id).c_str());
      CLog("LEAVE", Name(id) + " vanished (destroyed or removed by its schedule)");
    } else {
      Log("tbc: %s leaves the fight (%s, hp %d)", Who(id).c_str(),
          !there ? "left the area" : !o.alive ? "dead" : "out of range", there ? o.hp : 0);
      CLog("LEAVE", Name(id) + (!there ? " left the area" : !o.alive ? " died" : " is out of range"));
    }
    g.qlen.erase(id);
    g.in_region.erase(id);
    g.dir->Remove(id);
    g.in.erase(std::remove(g.in.begin(), g.in.end(), id), g.in.end());
  }
  for (const auto& s : c.join) {
    if (!g.dir->Running()) break;
    RegisterNames({s.id});
    g.dir->Join(ToRecruit(s));
    g.in.push_back(s.id);
    engine::SeedEffectGrace({s.id}, true);  // D1: only the spell that drew it in is a new landing
    if (net::Mine(s.id)) engine::DropPath(s.id);
    Log("tbc: %s joins (round %u)%s", Who(s.id).c_str(), g.dir->Round(),
        IsHostileEa(s.ea) || IsFriendlyEa(s.ea) || s.party ? ""
        : s.ally ? ", a neutral fighting the party's foes: party side" : ", a neutral fighting the party's side: hostile side");
    const Combatant* jc = g.dir->Find(s.id);
    const int ini = jc ? jc->initiative : 0;
    ThrowInitiative({s.id}, false);
    const auto fs = g.first_seen.find(s.id);
    const bool spawned = fs != g.first_seen.end() && fs->second > g.fight_tick;
    if (spawned) Log("tbc: %s joins the fight (spawned at tick %u)", Who(s.id).c_str(), fs->second);
    CLog("JOIN", Name(s.id) + " hp " + HpText(s.id) + ", initiative " + std::to_string(ini) +
                     (spawned ? ", spawned at tick " + std::to_string(fs->second) : ""));
  }
  if (!g.dir->Running()) {
    EndFight("one side is gone");
    return;
  }
  WatchFight(now);
}

// The turn at hand (g) is over, or its creature has left the fight: a clean stop.
void StopTurn() {
  const int32_t prev = g.current;
  if (g.remote) return;
  if (prev != -1 && Contains(g.in, prev)) {
    // Script audit probe: what the clean stop throws away (a real-time sequence cut short, e.g. a step counter
    // queued after a Wait) and its script timers (they only count down inside its own turns).
    const std::vector<uint16_t> q = engine::ActionQueue(prev);
    if (q.size() > 1 || (!q.empty() && q[0] != 0)) {
      int lost = 0;
      const std::string t = QueueText(q.data(), static_cast<int>(q.size()), &lost);
      const Combatant* pc0 = g.dir->Find(prev);
      const bool party0 = Contains(g.party, prev) || (pc0 && pc0->r.side == Side::Party);
      if (!g.keep_current && !(g.keep_queue && !party0 && KeepCurrentAtTurnEnd(q[0])) &&
          !(g.keep_queue && !party0 && IsCastAction(q[0]) && engine::CurrentSpell(prev).empty() &&
            engine::CurrentActionDone(prev) == 0) &&
          !(g.keep_queue && KeepQueueAtTurnEnd(party0, prev == g.nudged, q.data(), static_cast<int>(q.size())))) {
        Log("tbc: %s: turn end drops queue [%s]%s", Who(prev).c_str(), t.c_str(), lost ? " (script state lost)" : "");
        CLog("QUEUE", Name(prev) + " turn end drops [" + t + "]" + (lost ? " (script state lost)" : ""));
      }
    }
    if (g.script_timers) {
      const int s = g.timer_clock[prev].Owe(g.effect_round_ticks, g.script_ticks);
      g.timer_owed[prev] += s;
    }
    const auto timers = engine::ScriptTimers(prev);
    if (!timers.empty()) {
      std::string t;
      for (const auto& tm : timers) t += (t.empty() ? "" : " ") + std::to_string(tm.first) + ":" + std::to_string(tm.second) + "s";
      CLog("TIMER", Name(prev) + " script timers " + t);
    }
    // Clean stop: no action or path carried out of its turn. An AI creature's queued script actions stay for its
    // next turn (economy.h KeepQueueAtTurnEnd): held, it runs none of them in between.
    const Combatant* pc = g.dir->Find(prev);
    const bool party = Contains(g.party, prev) || (pc && pc->r.side == Side::Party);
    // its script's bookkeeping (IncrementGlobal) became the running action as the turn ended: it has not run yet
    // (after a nudge too: our order is an Attack, a pending IncrementGlobal is its script's)
    if (g.keep_queue && !party && !q.empty() && KeepCurrentAtTurnEnd(q[0])) g.keep_current = true;
    // its next spell is the running action but not cast yet (the turn ended when the first went off)
    if (g.keep_queue && !party && !q.empty() && IsCastAction(q[0]) && engine::CurrentSpell(prev).empty() &&
        engine::CurrentActionDone(prev) == 0)
      g.keep_current = true;
    if (g.keep_current) {
      const std::string t = QueueText(q.data(), static_cast<int>(q.size()));
      Log("tbc: %s: turn end keeps its action and queue [%s] for its next turn", Who(prev).c_str(), t.c_str());
      CLog("QUEUE", Name(prev) + " keeps [" + t + "] (action and queue) for its next turn");
    } else if (g.keep_queue && KeepQueueAtTurnEnd(party, prev == g.nudged, q.data(), static_cast<int>(q.size())) &&
        engine::ClearAIKeepQueue(prev)) {
      const std::string t = QueueText(q.data() + 1, static_cast<int>(q.size()) - 1);
      Log("tbc: %s: turn end keeps queue [%s] for its next turn", Who(prev).c_str(), t.c_str());
      CLog("QUEUE", Name(prev) + " keeps [" + t + "] for its next turn");
    } else {
      engine::ClearAI(prev);
    }
    engine::DropPath(prev);
    engine::DropSearch(prev);  // a search still running would hand it a path for its next turn: it walked off on that
  }
  // a hovering Missile of Patience belongs to its caster's turn (who has the orders: FocusAims)
  if (HasFocus()) MopFinish("turn over");
  if (prev != -1 && engine::MultiFireLeft(prev) > 0) {  // so are the missiles a multi-fire spell left to aim
    Log("tbc: %s: %d missiles not aimed: dropped (turn over)", Who(prev).c_str(), engine::MultiFireLeft(prev));
    engine::MultiFireDrop(prev);
  }
  if (!HasFocus()) return;
  g.mop_shots.clear();
  g.mop_end = false;
}

// The middle of everyone who acts, as they are drawn; *walking: one of them walks on a path.
bool ActingCentre(int* x, int* y, bool* walking) {
  long long sx = 0, sy = 0;
  int n = 0;
  *walking = false;
  // a party group: the one the player commands; once theirs are done, whoever still acts
  const bool one = PartyGroup() && Commandable(g);
  for (int32_t id : one ? std::vector<int32_t>{g.current} : g.dir->Acting()) {
    engine::SpriteInfo t;
    if (!engine::GetSprite(id, &t)) continue;
    int tx = t.x, ty = t.y;
    engine::InterpDrawPos(id, &tx, &ty);  // where it is shown; integer position when interpolation is off
    sx += tx, sy += ty, ++n;
    *walking = *walking || t.has_path || g.net.walkers.count(id);
  }
  if (!n) return false;
  *x = static_cast<int>(sx / n), *y = static_cast<int>(sy / n);
  return true;
}
// The camera goes to whoever's turn begins.
void PanToActing() {
  int cx = 0, cy = 0, x = 0, y = 0;
  bool walking = false;
  if (!g.camera || !engine::ViewCenter(&cx, &cy) || !ActingCentre(&x, &y, &walking)) return;
  g.cam_from = {cx, cy};
  g.cam_to = {x, y};
  g.cam_t0 = plat::Ticks32() | 1u;
}

// What is shown now, in world px: the view, the HUD's pieces over it, and the stretch no piece reaches into, a little margin
// inside (where a move of the camera puts what it shows). die: the attack die's box counts too.
struct ShownView {
  ViewRect view, free;
  std::vector<ViewRect> hud;
};
bool ViewNow(bool die, ShownView* out) {
  int cx = 0, cy = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  if (!engine::ViewCenter(&cx, &cy) || !engine::UiToWorld(0, 0, &x0, &y0) || !engine::UiToWorld(1000, 1000, &x1, &y1)) return false;
  const double z = (x1 - x0) / 1000.0;
  if (z <= 0.0) return false;
  const ViewRect view{double(x0), double(y0), 2.0 * cx - x0, 2.0 * cy - y0};
  const double w = (view.r - view.l) / z, h = (view.b - view.t) / z;
  ViewRect ui = g.view_free;
  std::vector<ViewRect> hud = g.view_hud;
  if (!g.hud || ui.Empty()) ui = {0.0, 0.0, w, h - 85.0}, hud = {{0.0, h - 85.0, w, h}};  // the game's own bottom bar
  if (die && g.dice_panel && !g.view_die.Empty()) hud.push_back(g.view_die), ui.b = std::min(ui.b, g.view_die.t);
  const auto world = [&](const ViewRect& r) { return ViewRect{x0 + r.l * z, y0 + r.t * z, x0 + r.r * z, y0 + r.b * z}; };
  constexpr double kMarginUi = 10.0;
  const ViewRect f = world({ui.l + kMarginUi, ui.t + kMarginUi, ui.r - kMarginUi, ui.b - kMarginUi});
  out->view = view;
  out->free = {std::max(view.l, f.l), std::max(view.t, f.t), std::min(view.r, f.r), std::min(view.b, f.b)};
  out->hud.clear();
  for (const ViewRect& r : hud) out->hud.push_back(world(r));
  return !out->free.Empty();
}
ViewRect ShownBody(int32_t id, int x, int y) {
  engine::SpriteInfo o;
  if (id == -1 || !engine::GetSprite(id, &o)) return BodyRect(x, y, 0.0);
  int dx = o.x, dy = o.y;
  engine::InterpDrawPos(id, &dx, &dy);
  const int h = engine::SpriteTextHeight(id);
  return BodyRect(dx, dy, h > 0 ? h : 90);
}
// [tbc] camera_action: `actor` attacks or casts at `target` (-1: at the point x, y). A quick pan when one of them is off
// the screen or under the HUD; when both are in plain sight the view stays. attack: the attack die's box may come up.
void FrameShot(int32_t actor, int32_t target, int x, int y, bool attack) {
  int cx = 0, cy = 0;
  ShownView now;
  if (!g.camera || !g.cam_both || engine::CinematicCamera() || !engine::ViewCenter(&cx, &cy) || !ViewNow(attack, &now)) return;
  g.shot_actor = actor, g.shot_target = target, g.shot_x = x, g.shot_y = y;
  double dx = 0.0, dy = 0.0;
  const std::string who = Name(actor) + " and " + (target == -1 ? "the spot it aims at" : Name(target));
  const ViewRect a = ShownBody(actor, 0, 0), t = ShownBody(target, x, y);
  if ((InSight(a, now.view, now.hud) && InSight(t, now.view, now.hud)) || !FrameBoth(a, t, now.free, &dx, &dy)) {
    g.cam_t0 = 0;  // a pan still on its way to the actor would move them out again
    ++g.shots_clear;
    CLog("CAMERA", who + " are in view");
    return;
  }
  ++g.shots_moved;
  g.cam_from = {cx, cy};
  g.cam_to = {cx + static_cast<int>(std::lround(dx)), cy + static_cast<int>(std::lround(dy))};
  g.cam_t0 = plat::Ticks32() | 1u;
  Log("tbc: camera: %s: view %d,%d -> %d,%d", who.c_str(), cx, cy, g.cam_to.x, g.cam_to.y);
  CLog("CAMERA", "moves to show " + who);
}

// `id` is selected and says its line as its turn comes. The engine counts these lines as clicks on the portrait and after
// eight plays the annoyed ones: a turn is no click, so the count starts again with each.
void SelectForTurn(int32_t id, bool sound, bool keep_cursor = false) {
  if (sound && g.calm_voice) engine::SelectClicks(id, 0);
  engine::SelectOnly(id, sound, keep_cursor);
}

// The engine's confusion die in a fight (round_rules.h ConfusionRollDue). Called inside HookProcessAI: `g` is its turn.
bool ConfusionOn() { return g.confusion_turns && g.confusion_hook; }
engine::ConfusionDie WhenConfusionRolls(int32_t id) {
  if (!g.running || !ConfusionOn() || id != g.current) return engine::ConfusionDie::Engine;
  return ConfusionRollDue(g.confusion_rolled, g.econ.action_used, g.econ.total) ? engine::ConfusionDie::Roll
                                                                                 : engine::ConfusionDie::Wait;
}
void ConfusionRolled(int32_t id, uint16_t action) {
  g.confusion_rolled = true;
  ++g.confusion_rolls;
  g.confusion_id = id, g.confusion_action = action;
  const std::string what = action == 0 ? "stands" : action == 85 ? "the confusion ends, wanders off" : ActionName(action);
  Log("tbc: %s: confusion roll: %s", Who(id).c_str(), what.c_str());
  CLog("AI", Name(id) + " is confused, the engine rolls: " + what);
}
void SayConfused(int32_t id) {
  if (PartySlot(id) >= 0) Say(Txf(T::tbc_turn_confused, {WhoShown(id)}));
  CLog("TURN", Name(id) + " is confused: nobody commands it this turn");
}
// Confused in the middle of its own turn, or no longer confused once the turn-start step was applied.
void WatchConfusion(int32_t cur) {
  const bool now = ConfusionOn() && IsConfused(engine::SpriteState(cur));
  // What the die picked runs to the end of the turn, also the one that ends the confusion (it wanders off).
  if (now == g.confused || (g.confused && g.confusion_rolled)) return;
  g.confused = now;
  g.econ.party = PlayerCommands(PartySlot(cur) >= 0, g.auto_party, now);
  if (now) return SayConfused(cur);
  g.econ.total = 0, g.econ.idle = 0;  // it chooses only now
  if (g.econ.party && g.select_voice && HasFocus()) SelectForTurn(cur, true);
  CLog("TURN", Name(cur) + " is no longer confused: its turn is its own again");
}

// An attack of opportunity on somebody else who acts now is running: a turn that begins beside it leaves it alone.
bool OthersReaction(int32_t id) {
  return g.aoo.Active() && g.aoo.mover != id && g.dir && Contains(g.dir->Acting(), g.aoo.mover);
}

// The turn of a creature another PC runs: shown here (tbc_net.inl), played there.
void BeginRemoteTurn(int32_t next) {
  g.remote = true;
  g.clock = TurnClock(g.round_ticks, false);
  g.econ = Economy(g.move_feet, g.round_ticks, false);
  engine::SpriteInfo s;
  if (engine::GetSprite(next, &s)) g.last_x = s.x, g.last_y = s.y;
  g.bar_t0 = 0;
  g.takedown_swung = true;
  if (!OthersReaction(next)) {
    g.aoo = Reaction{};
    g.net.aoo_wait = g.net.aoo_for = false;
  }
  Log("tbc: %s: another PC plays this turn (player %d)", Who(next).c_str(), net::IdOf(next).player);
  CLog("TURN", Name(next) + " hp " + HpText(next) + ", played on another PC");
  if (g.dir->Acting().size() < 2) Say(Txf(T::tbc_turn_of, {std::to_string(g.dir->Round()), WhoShown(next)}));
}

void ActTurnStart(int32_t id);
// A creature's turn begins: `g` becomes its turn.
void BeginTurn(int32_t next) {
  static_cast<Turn&>(g) = Turn{};
  g.current = next;
  g.turn_w0 = g.last_time;
  g.turn_ms = plat::Ticks32();
  g.follow = false;
  if (!net::Mine(next)) {
    BeginRemoteTurn(next);
    if (g.round_effects) BiteSwarms(next);
    return;
  }
  // Left over from before the fight or from a turn with ai_missiles off: the next cast would add its own to them. Only a
  // click of the player's reads the count, so clearing it changes nothing with the option off.
  if (PartySlot(next) < 0 || g.auto_party) engine::MissilesClear(next);
  g.knives.CasterTurn(next);  // its missed Ice Knives have lain for their round
  if (g.round_effects) {
    for (int32_t p : LingeringOf(next)) {
      g.pulses.NewRound(p);
      CLog("SPELL", Name(next) + ": lingering spell " + std::to_string(p) + " gets this round's pulse");
    }
    for (int32_t p : g.proj_pace.AurasOf(next)) {
      g.pulses.NewRound(p);
      CLog("SPELL", Name(next) + ": " + std::to_string(p) + " on its caster gets this round's ticks");
    }
  }
  if (g.script_timers && g.timer_owed[next] > 0) {
    // its script timers run the round time its turns did not (round_rules.h TimerClock)
    const int s = g.timer_owed[next];
    g.timer_owed[next] = 0;
    const auto t0 = engine::ScriptTimers(next);
    if (!t0.empty() && engine::StepScriptTimers(next, s)) {
      std::string a, b;
      for (const auto& t : t0) a += (a.empty() ? "" : " ") + std::to_string(t.first) + ":" + std::to_string(t.second) + "s";
      for (const auto& t : engine::ScriptTimers(next)) b += (b.empty() ? "" : " ") + std::to_string(t.first) + ":" + std::to_string(t.second) + "s";
      CLog("TIMER", Name(next) + " turn start: script timers run " + std::to_string(s) + " s: " + a + " -> " + (b.empty() ? "none" : b));
    }
  }
  if (g.round_effects && engine::EffectClockInstalled()) {
    engine::SpriteInfo before;
    const bool had = engine::GetSprite(next, &before);
    engine::StepEffectClock(next, g.effect_round_ticks);
    // The casting aura counts the caster's own AI ticks, which run on its turns only: step it by the same round
    // (round_rules.h StepCastAura), or a caster could cast only every few turns.
    int16_t aura = -1;
    bool casting = false;
    if (engine::CastState(next, nullptr, &aura, &casting) && aura >= 0) {
      const int16_t after = StepCastAura(aura, g.effect_round_ticks, engine::RoundLengthTicks(), casting);
      engine::SetCastAura(next, after);
      Log("tbc: %s turn start: casting aura %d -> %d%s", Who(next).c_str(), aura, after, casting ? " (still casting)" : "");
    }
    Log("tbc: %s turn start: effects step %u ticks (hp %d, %d timed, %d persistent)", Who(next).c_str(),
        g.effect_round_ticks, had ? before.hp : -1, static_cast<int>(engine::TimedEffects(next).size()),
        engine::PersistentCount(next));
    g.stealth_due = PartySlot(next) >= 0 && engine::HoldStealthRoll(next);  // ActingTick rolls when it is due
    std::string timed;
    for (const auto& e : engine::TimedEffects(next))
      if (e.left > 0) timed += " op" + std::to_string(e.opcode) + ":" + std::to_string((e.left + 74) / 75) + "rd";
    CLog("TURN", Name(next) + " hp " + HpText(next) + ", effects stepped one round" +
                     (timed.empty() ? "" : ", timed left:" + timed) + ", " +
                     std::to_string(engine::PersistentCount(next)) + " persistent");
  }
  if (g.run) {
    const uint8_t before = engine::MoveScale(next);
    engine::ForceRun(next, true, g.run_scale_other);
    Log("tbc: %s runs: move scale %u -> %u", Who(next).c_str(), before, engine::MoveScale(next));
    CLog("RUN", Name(next) + " move scale " + std::to_string(before) + " -> " + std::to_string(engine::MoveScale(next)));
  }
  const Combatant* c = g.dir->Find(next);
  const bool party = c && c->r.side == Side::Party;
  const int slot = PartySlot(next);
  g.confused = ConfusionOn() && IsConfused(engine::SpriteState(next));
  const bool commands = PlayerCommands(slot >= 0, g.auto_party, g.confused);
  g.clock = TurnClock(g.round_ticks, commands);
  g.econ = Economy(g.move_feet, g.round_ticks, commands);
  g.econ.instant_free = g.instant_free;
  g.econ.stranded_end = g.stranded_end;
  g.turn_casts = g.cast_feedback ? engine::SpellCasts(next) : 0;
  g.start_casts = g.turn_casts;
  g.preview_goal = {-1, -1};
  // Not the player's to command (the engine's own rule): what the engine queued for it (Panic's flight) stays.
  g.unsettled = g.turn_lock && !g.confused && slot >= 0 && !g.auto_party && engine::Orderable(next) == 0;
  if (slot >= 0 && (!g.auto_party || g.smart_party) && !g.unsettled) engine::ClearAI(next);  // nothing queued while it waited: player orders only
  if (g.confused) {
    // What it was ordered or planned before the confusion is off, as the engine's die clears it in real time (an Attack
    // from before the fight ran on and spent the action before the die was asked).
    engine::ClearAI(next);
    engine::DropPath(next);
    engine::DropSearch(next);
  }
  // Attacks this round with the engine's own APR: 3/2 = 2 swings in the creature's 1st, 3rd... round,
  // 1 in the others. The engine's half-attack switch is set to match, so its round has exactly that many.
  if (c) {
    const int stat = engine::NumAttacksStat(next);
    g.apr_halves = stat >= 0 ? AprHalvesFromStat(static_cast<int16_t>(stat)) : 0;
    const int want = AttacksThisRound(g.apr_halves, c->own_rounds);
    if (g.apr_halves & 1) engine::SetHalfAttackReal(next, want > g.apr_halves / 2);
    if (g.rolls) g.econ.want_swings = want;
    CLog("APR", Name(next) + " attacks per round x2 = " + std::to_string(g.apr_halves) + ", own round " +
                    std::to_string(c->own_rounds + 1) + ": " + std::to_string(want) + " attack" + (want == 1 ? "" : "s"));
  }
  // Its selection line, as a portrait click would play it (the engine's SelectCharacter with sound).
  // In a group only the one who gets the orders (GiveFocus).
  if (commands && g.select_voice && !g.unsettled && g.dir->Acting().size() < 2) SelectForTurn(next, true);
  ManeuverTurnStart(next);  // stances of its own turn go; a prone creature stands up (its action)
  ActTurnStart(next);
  g.bar_t0 = 0;  // the hotbar is collected again for whoever acts now
  {
    engine::SpriteInfo s0;
    if (engine::GetSprite(next, &s0)) g.last_x = s0.x, g.last_y = s0.y;
  }
  if (slot >= 0 && g.auto_party && !g.smart_party && !g.confused) {
    // Party AI: the engine's own console path (CLUAConsole::Eval) queues the action on that slot.
    const std::string err = engine::LuaDoString(
        ("C:Eval('Attack(NearestEnemyOf(Myself))', " + std::to_string(slot) + ")").c_str());
    if (!err.empty()) Log("tbc: auto party order failed: %s", err.c_str());
  }
  const std::string b = Txf(commands && !g.unsettled ? T::tbc_turn_of_end : T::tbc_turn_of,
                            {std::to_string(g.dir->Round()), WhoShown(next)});
  (void)party;
  if (g.dir->Acting().size() < 2) Say(b);  // a swarm: SyncTurns says it once for all
  if (g.confused) SayConfused(next);
  g.lose_check.Start();  // after the engine has applied this step (round_rules.h LoseTurnCheck)
  if (g.round_effects) GlobesTurn(next), BiteSwarms(next);
}

// Its attack of opportunity's mover is gone (killed by it, say) while the rest of its swarm goes on: the reactor is held
// again, its script queue back. (With nobody left acting, the next turn's ManeuverTurnStart does it.)
void DropReaction() {
  if (g.net.aoo_wait) {
    g.net.aoo_wait = false;
    g.aoo = Reaction{};
    return;
  }
  engine::ClearAI(g.aoo.reactor);
  engine::DropPath(g.aoo.reactor);
  if (g.aoo_stash.held) engine::RestoreQueue(&g.aoo_stash);
  CLog("AOO", Name(g.aoo.reactor) + " is done: " + Name(g.aoo.mover) + " no longer acts");
  g.aoo = Reaction{};
}

// The turn in `g` is the player's now: selected (with its line), shown, its hotbar collected.
void ShowFocus(const char* how, bool sound) {
  g.preview_goal = {-1, -1};
  g.line.clear();
  g.bar_t0 = 0;
  g.follow = false;
  if (OrdersOk()) SelectForTurn(g.current, sound && g.select_voice);
  PanToActing();
  Log("tbc: orders go to %s (%s)", Who(g.current).c_str(), how);
  CLog("TURN", Name(g.current) + " has the player's orders now (" + how + ")");
}
// The player goes on with another member of the group: its turn into `g`, the one before waits in its place, as it is.
// Only from the tick, never inside ActAs.
bool GiveFocus(int32_t id, const char* how, bool sound) {
  for (Turn& t : g.mates)
    if (t.current == id) {
      std::swap(static_cast<Turn&>(g), t);
      ++g.turn_gen;
      g.focus = id;
      ++g.switches;
      ShowFocus(how, sound);
      return true;
    }
  return false;
}
// A click asked for one of the group: false (and why, in the log) when it cannot be.
bool SwitchByPlayer(int32_t id, const char* how, bool sound) {
  if (!PartyGroup() || id == g.current) return false;
  const auto t = std::find_if(g.mates.begin(), g.mates.end(), [&](const Turn& m) { return m.current == id; });
  if (t == g.mates.end() || !Commandable(*t)) return false;
  if (FocusAims()) {
    Log("tbc: no switch to %s: %s still aims", Who(id).c_str(), Who(g.current).c_str());
    return false;
  }
  return GiveFocus(id, how, sound);
}
// The one with the orders has none to take any more (its turn is over on this PC, it panicked, another player has it):
// the next of the group in the order that does.
void MoveFocusOn() {
  if (!PartyGroup() || g.unsettled || Commandable(g) || !Contains(g.dir->Acting(), g.current)) return;
  for (int32_t id : g.dir->Order())
    for (const Turn& t : g.mates)
      if (t.current == id && Commandable(t)) {
        GiveFocus(id, "the one before takes no orders", true);
        return;
      }
}

// The turns we hold follow the Director's: those that are over stop, new ones begin.
void SyncTurns() {
  const std::vector<int32_t> want = g.dir->Acting();
  std::vector<int32_t> have;
  if (g.current != -1) have.push_back(g.current);
  for (const Turn& t : g.mates) have.push_back(t.current);
  if (want.size() == have.size() && std::is_permutation(want.begin(), want.end(), have.begin())) return;
  ++g.turn_gen;
  const int32_t had = g.focus;
  std::vector<Turn> old;
  if (g.current != -1) old.push_back(static_cast<const Turn&>(g));
  for (Turn& t : g.mates) old.push_back(std::move(t));
  g.mates.clear();
  std::map<int32_t, Turn> keep;
  for (Turn& t : old) {
    static_cast<Turn&>(g) = std::move(t);
    const int32_t id = g.current;
    if (Contains(want, id)) {
      keep[id] = static_cast<const Turn&>(g);
      continue;
    }
    StopTurn();
    if (g.aoo.Active() && g.aoo.mover == id &&
        std::any_of(have.begin(), have.end(), [&](int32_t h) { return Contains(want, h); }))
      DropReaction();
  }
  static_cast<Turn&>(g) = Turn{};
  g.turn_w0 = g.last_time;
  if (want.empty()) {
    g.focus = -1;
    return;
  }
  const bool fresh = keep.empty();
  for (int32_t id : want) {
    if (keep.count(id)) continue;
    BeginTurn(id);
    keep[id] = static_cast<const Turn&>(g);
  }
  // Whose turn the player sees: in a party group the one they had, else the first in the order that takes their orders.
  const Combatant* lead = g.dir->Find(want[0]);
  const bool party = lead && lead->r.side == Side::Party && lead->r.player;
  int32_t focus = want[0];
  if (party) {
    const auto may = [&](int32_t id) { return keep.count(id) && Commandable(keep[id]); };
    const std::vector<int32_t> order = g.dir->Order();
    const auto next = std::find_if(order.begin(), order.end(), may);
    if (may(had)) focus = had;
    else if (next != order.end()) focus = *next;
    else if (keep.count(had)) focus = had;
  }
  static_cast<Turn&>(g) = std::move(keep[focus]);
  g.focus = focus;
  for (int32_t id : want)
    if (id != focus) g.mates.push_back(std::move(keep[id]));
  if (party && Commandable(g) && focus != had && (want.size() > 1 || !fresh)) {
    if (!fresh) ++g.switches;
    ShowFocus(fresh ? "its group's turn begins" : "the turn before it is over", true);
  }
  if (!fresh) return;
  PanToActing();
  if (want.size() < 2) return;
  if (party) {
    ++g.groups;
    g.group_largest = std::max(g.group_largest, static_cast<int>(want.size()));
    std::string who, shown;
    for (int32_t id : want) who += (who.empty() ? "" : ", ") + Name(id), shown += (shown.empty() ? "" : ", ") + WhoShown(id);
    Log("tbc: %zu of the party's side act together", want.size());
    CLog("GROUP", std::to_string(want.size()) + " act together: " + who);
    Say(Txf(T::tbc_shared_turn, {std::to_string(g.dir->Round()), shown}));
    return;
  }
  ++g.swarms;
  g.swarm_turns += static_cast<int>(want.size());
  g.swarm_largest = std::max(g.swarm_largest, static_cast<int>(want.size()));
  std::string who;
  for (int32_t id : want) who += (who.empty() ? "" : ", ") + Name(id);
  CLog("SWARM", std::to_string(want.size()) + " act together: " + who);
  const auto nm = g.names.find(want[0]);
  Say(Txf(T::tbc_swarm_turn, {std::to_string(g.dir->Round()), std::to_string(want.size()),
                               nm != g.names.end() && !nm->second.empty() ? nm->second : WhoShown(want[0])}));
}

// A creature that cannot act (asleep, stunned, helpless, frozen, stone) loses the turn, read once the engine has
// re-evaluated its state after the turn-start step.
void CheckLostTurn(uint32_t dt) {
  if (g.current == -1 || !g.lose_check.Due(dt)) return;
  const int64_t state = engine::SpriteState(g.current);
  if (!LosesTurn(state)) return;
  g.end_requested = true;
  ++g.lock_lost;
  Say(Txf(T::tbc_turn_lost, {WhoShown(g.current)}));
  CLog("TURN", Name(g.current) + " cannot act (state " + std::to_string(static_cast<long long>(state)) + "): turn lost");
}

using plat::OurWindowFocused;

// The preview search: cells from the creature at `from` to world point `to`, on the engine's own walk
// costs (A* in path_preview.h). Empty when unreachable.
// `nearest`: to the reachable cell nearest to `to` instead.
std::vector<Pt> PreviewCells(int32_t id, Pt from, Pt to, bool smooth = true, bool nearest = false) {
  const Grid grid;
  const Pt goal{to.x / grid.sx, to.y / grid.sy}, start{from.x / grid.sx, from.y / grid.sy};
  const engine::CellCoster coster = engine::CosterFor(id);
  if (!coster.ok()) return {};
  // A creature standing next to an obstacle can be "inside" it at its own size: near the start (and
  // the goal) the walkable test uses size 1, a single cell, so the search can leave.
  engine::CellCoster thin = coster;
  thin.personal_space = 1;
  auto cost = [&](int x, int y) {
    const int c = coster.SearchCost(x, y);
    if (c < kImpassable) return c;
    const bool close_by = (std::abs(x - start.x) <= 3 && std::abs(y - start.y) <= 3) ||
                          (std::abs(x - goal.x) <= 2 && std::abs(y - goal.y) <= 2);
    return close_by ? thin.Cost(x, y) : c;
  };
  int min_cost = kImpassable;
  for (int i = 0; i < 16; ++i)
    if (coster.terrain[i] > 0 && coster.terrain[i] < min_cost) min_cost = coster.terrain[i];
  // The walker itself is out of the search map while the engine searches its path (SetTarget's
  // RemoveObject): only the OTHER creatures block, as they will block the real walk.
  const engine::SearchMapLift lift(id);
  const Pt end = nearest ? NearestReachable(start, goal, cost, 20000, coster.width, coster.height) : goal;
  return FindCellPath(start, end, cost, 30000, coster.width, coster.height,
                      min_cost < kImpassable ? min_cost : 1, nullptr, smooth);
}

// World points after `from` along the preview cells, ending exactly on `to`.
std::vector<Pt> PreviewPoints(const std::vector<Pt>& cells, Pt to) {
  const Grid grid;
  std::vector<Pt> pts;
  for (size_t i = 1; i < cells.size(); ++i)
    pts.push_back({cells[i].x * grid.sx + grid.sx / 2, cells[i].y * grid.sy + grid.sy / 2});
  if (!pts.empty()) pts.back() = to;
  return pts;
}

bool g_smart_paths = true;
uint32_t NowTick() {
  uint32_t t = 0;
  engine::WorldTime(&t, nullptr);
  return t;
}
CostFn SmartCost(const engine::CellCoster& coster, Pt from_px);
// The way shown for a walk, planned as the walk itself is when it goes round somebody (SmartLegs): each piece is a line the
// walker's own pixel walk gets along, so it can be walked just as shown (FollowShown). Where that planner finds none (it
// stands inside somebody's space), or with smart_paths off, the looser search.
std::vector<Pt> PreviewWay(int32_t id, Pt from, Pt to) {
  if (g_smart_paths) {
    const Grid grid;
    const engine::CellCoster coster = engine::CosterFor(id);
    if (coster.ok()) {
      int min_cost = kImpassable;
      for (int i = 0; i < 16; ++i)
        if (coster.terrain[i] > 0 && coster.terrain[i] < min_cost) min_cost = coster.terrain[i];
      const engine::SearchMapLift lift(id);
      const std::vector<Pt> cells =
          FindCellPath({from.x / grid.sx, from.y / grid.sy}, {to.x / grid.sx, to.y / grid.sy}, SmartCost(coster, from), 30000,
                       coster.width, coster.height, min_cost < kImpassable ? min_cost : 1, nullptr, false, true);
      const std::vector<Pt> legs =
          WalkLegs(from, cells, to, [&coster](int x, int y) { return coster.Cost(x, y); }, grid.sx, grid.sy);
      if (!legs.empty()) return legs;
    }
  }
  return PreviewPoints(PreviewCells(id, from, to), to);
}

// Where the active party member would walk to the cursor (cached per start/goal cell).
std::vector<Pt> HoverPreview(const engine::SpriteInfo& me) {
  int wx = 0, wy = 0;
  g.unreachable = false;
  if (g.preview_at.x >= 0) {
    wx = g.preview_at.x, wy = g.preview_at.y;
  } else if (!engine::CursorWorld(&wx, &wy)) {
    return {};
  }
  const Grid grid;
  const Pt goal{wx / grid.sx, wy / grid.sy}, start{me.x / grid.sx, me.y / grid.sy};
  if (!(goal == g.preview_goal) || !(start == g.preview_start)) {
    g.preview_goal = goal;
    g.preview_start = start;
    g.preview_way = PreviewWay(g.current, {me.x, me.y}, {wx, wy});
  }
  std::vector<Pt> pts = g.preview_way;
  if (!pts.empty() && pts.back().x / grid.sx == goal.x && pts.back().y / grid.sy == goal.y) pts.back() = {wx, wy};
  if (pts.empty()) {
    g.unreachable = goal.x != start.x || goal.y != start.y;
    g.cursor = {wx, wy};
    return pts;
  }
  g.line_preview = true;
  if (!g.logged_preview) {
    g.logged_preview = true;
    Log("tbc: hover preview %s -> %d,%d: %zu points, %.1f ft (%.1f ft left)", Who(g.current).c_str(), wx, wy,
        pts.size(), PathFeet({me.x, me.y}, pts), g.econ.move_ft);
  }
  return pts;
}

// The movement line when the ribbon (DrawPathFloor) is off or has no GL: the engine's own lines over the world. They are
// drawn at alpha 0xAA at least (DrawLine2d), so the glow is layered colours, wide and dim to thin and bright.
struct GlowColors {
  uint32_t halo, mid, core;
};
constexpr GlowColors kGlowGold{0x1A4A8C, 0x40A8F0, 0xC8F4FF};  // 0xBBGGRR
constexpr GlowColors kGlowRed{0x101470, 0x2838E0, 0xB4C0FF};
void GlowSegment(Pt a, Pt b, const GlowColors& c, float scale) {
  engine::DrawWorldLine(a.x, a.y, b.x, b.y, c.halo, 2.6f * scale);
  engine::DrawWorldLine(a.x, a.y, b.x, b.y, c.mid, 1.3f * scale);
  engine::DrawWorldLine(a.x, a.y, b.x, b.y, c.core, 0.55f * scale);
}
void GlowRing(Pt e, const GlowColors& c) {
  constexpr int kN = 20;
  const double rx = 9.0, ry = 6.75;  // ground plane, 4:3
  for (int pass = 0; pass < 3; ++pass) {
    const uint32_t col = pass == 0 ? c.halo : pass == 1 ? c.mid : c.core;
    const float w = pass == 0 ? 2.4f : pass == 1 ? 1.2f : 0.5f;
    for (int i = 0; i < kN; ++i) {
      const double a0 = 6.283185307 * i / kN, a1 = 6.283185307 * (i + 1) / kN;
      engine::DrawWorldLine(e.x + static_cast<int>(rx * std::cos(a0)), e.y + static_cast<int>(ry * std::sin(a0)),
                            e.x + static_cast<int>(rx * std::cos(a1)), e.y + static_cast<int>(ry * std::sin(a1)), col, w);
    }
  }
}
void DrawMovementLine() {
  if (g.path_glow) return;
  if (g.running && g.unreachable && g.line.empty()) {
    const Pt c = g.cursor;
    GlowSegment({c.x - 8, c.y - 6}, {c.x + 8, c.y + 6}, kGlowRed, 1.0f);
    GlowSegment({c.x - 8, c.y + 6}, {c.x + 8, c.y - 6}, kGlowRed, 1.0f);
    return;
  }
  if (!g.running || g.line.size() < 2) return;
  const float scale = g.line_preview ? 0.9f : 1.0f;
  double left = g.econ.move_ft, total = 0;
  for (size_t i = 1; i < g.line.size(); ++i) {
    const Pt a = g.line[i - 1], b = g.line[i];
    const double seg = FeetBetween(a.x, a.y, b.x, b.y);
    total += seg;
    if (left >= seg) {
      GlowSegment(a, b, kGlowGold, scale);
    } else if (left > 0) {
      const double t = left / seg;
      const Pt m{a.x + static_cast<int>((b.x - a.x) * t), a.y + static_cast<int>((b.y - a.y) * t)};
      GlowSegment(a, m, kGlowGold, scale);
      GlowSegment(m, b, kGlowRed, scale);
    } else {
      GlowSegment(a, b, kGlowRed, scale);
    }
    left -= seg;
  }
  GlowRing(g.line.back(), total <= g.econ.move_ft + 0.01 ? kGlowGold : kGlowRed);
}

// The movement line on the floor, under the creatures: a ribbon with light running along it to where the walk ends, a turning
// mark there; past the feet left it breaks up into red dashes behind a small ring. What it will cast at from there is
// joined to the mark by faint dashes. It is a UI mark (gl_world UiMarkBegin): the lighting shows it as drawn, not lit with
// the floor (no shadows or night over it), so its colours are the same by day and by night.
void DrawPathFloorLine() {
  if (!g.path_glow || !g.running) return;
  const bool cross = g.unreachable && g.line.empty();
  if (!cross && g.line.size() < 2) {
    g.line_t0 = 0;
    return;
  }
  const float shown = engine::SceneShown(engine::WorldPassArea());
  if (shown < 0.04f) return;
  static const float kPathGold[3] = {1.0f, 0.70f, 0.30f};
  static const float kPathRed[3] = {0.90f, 0.15f, 0.09f};
  static const float kPathAim[3] = {0.80f, 0.74f, 0.62f};
  const uint32_t ms = plat::Ticks32();
  if (!g.line_t0) g.line_t0 = ms | 1u;
  const float ease = shown * std::min(1.0f, static_cast<float>(ms - g.line_t0) / 140.0f);
  const float t = static_cast<float>(ms % 3600000u) / 1000.0f;
  std::vector<engine::PathMarkDraw> marks;
  const auto mark = [&](engine::PathMark k, float x, float y, float r, const float* c, float a) {
    marks.push_back({k, x, y, r, {c[0], c[1], c[2]}, a});
  };
  bool ok = true;
  if (cross) {
    mark(engine::PathMark::Cross, float(g.cursor.x), float(g.cursor.y), 15.0f, kPathRed, ease);
  } else {
    Pt from = g.line.front();
    engine::InterpDrawPos(g.current, &from.x, &from.y);  // where it is drawn, between two ticks too
    const std::vector<LinePt> l = SmoothLine(from, std::vector<Pt>(g.line.begin() + 1, g.line.end()));
    if (l.size() < 2) return;
    const float total = l.back().px;
    const double left = g.econ.move_ft;
    const bool ends_short = l.back().feet > left + 0.5;
    const auto fade = [&](float s) {  // out from under its feet, and up to the mark's ring
      return std::clamp((s - 8.0f) / 22.0f, 0.0f, 1.0f) * std::clamp((total - 11.0f - s) / 8.0f, 0.0f, 1.0f);
    };
    std::vector<engine::PathPt> pts;
    bool notch = false;
    for (const LinePt& p : l) {
      const bool past = ends_short && p.feet > left;
      const float* c = past ? kPathRed : kPathGold;
      if (past && !notch) {
        notch = true;
        if (p.px > 24.0f) mark(engine::PathMark::Notch, p.x, p.y, 9.0f, kPathGold, 0.9f * ease);
        if (!pts.empty()) {  // a hard change of colour at the limit
          engine::PathPt q = pts.back();
          q.broken = 1.0f, q.rgb[0] = c[0], q.rgb[1] = c[1], q.rgb[2] = c[2];
          pts.push_back(q);
        }
      }
      pts.push_back({p.x, p.y, p.px, {c[0], c[1], c[2]}, fade(p.px) * ease * (past ? 0.85f : 1.0f), past ? 1.0f : 0.0f});
    }
    ok = engine::DrawPathRibbon(pts.data(), static_cast<int>(pts.size()), t);
    if (ok && g.aim_at.x >= 0 && !g.line_far) {
      const std::vector<LinePt> a = SmoothLine({int(l.back().x), int(l.back().y)}, {g.aim_at});
      std::vector<engine::PathPt> d;
      for (const LinePt& p : a)
        d.push_back({p.x, p.y, p.px, {kPathAim[0], kPathAim[1], kPathAim[2]},
                     0.5f * ease * std::clamp((p.px - 14.0f) / 12.0f, 0.0f, 1.0f) * std::clamp((a.back().px - 12.0f - p.px) / 12.0f, 0.0f, 1.0f),
                     1.0f});
      if (d.size() > 1) engine::DrawPathRibbon(d.data(), static_cast<int>(d.size()), t);
    }
    mark(engine::PathMark::Ring, l.back().x, l.back().y, 19.0f, ends_short || g.line_far ? kPathRed : kPathGold, ease);
  }
  ok = ok && engine::DrawPathMarks(marks.data(), static_cast<int>(marks.size()), t);
  if (!ok) {
    g.path_glow = false;
    Log("tbc: the movement line's shader is not available; the engine's own lines instead");
  }
}
void DrawPathFloor() {
  if (!g.path_glow || !g.running) return;
  if (!(g.unreachable && g.line.empty()) && g.line.size() < 2) {
    g.line_t0 = 0;
    return;
  }
  const bool mark = engine::UiMarkBegin(nullptr);
  DrawPathFloorLine();
  if (mark) engine::UiMarkEnd();
}

// --- maneuvers: Run, Withdraw, Block, Trip/Knockdown, attacks of opportunity (maneuvers.h) -------------
uint32_t Rand() {
  g.rng ^= g.rng << 13, g.rng ^= g.rng >> 17, g.rng ^= g.rng << 5;
  return g.rng;
}
int D20() { return static_cast<int>(Rand() % 20) + 1; }
void SendSound(const std::string& res);  // to the other PCs of a multiplayer game (tbc_net.inl)
void SendText(int32_t id, CtKind kind, const CtSeg& s);
void SendFx(State::FxKind kind, int32_t id, int x, int y, bool saved);
void SendRoll(const engine::RollEvent& e, bool quiet);
void AskReaction(int32_t reactor, int32_t mover, bool fudge);
bool WaitReaction();
void QueueSound(const char* res) {
  g.sounds.push_back(res);
  SendSound(res);
}
// Did the maneuvers' and weapon actions' sounds really play? Each one asked for is looked for in the mixer: started since, and heard
// (combat.log SOUND, probe PSTF_ActSounds). Not looked for when the mixer isn't watched.
struct SoundCheck {
  std::string res;
  uint32_t starts = 0;
  int ticks = 0;
};
std::vector<SoundCheck> g_sound_checks;
std::map<std::string, std::pair<int, int>> g_sound_count;  // asked for, heard
constexpr int kSoundCheckTicks = 8;
void CheckSounds() {
  for (auto it = g_sound_checks.begin(); it != g_sound_checks.end();) {
    const bool heard = engine::SoundStarts(it->res.c_str()) > it->starts && engine::CopiesPlaying(it->res.c_str()) > 0;
    if (!heard && ++it->ticks < kSoundCheckTicks) {
      ++it;
      continue;
    }
    g_sound_count[it->res].second += heard;
    CLog("SOUND", it->res + (heard ? " plays" : " did not play"));
    it = g_sound_checks.erase(it);
  }
}
void FlushSounds() {
  CheckSounds();
  if (g.sounds.empty()) return;
  std::string code;
  for (const auto& s : g.sounds) {
    if (EndsWindup(s.c_str()) && engine::StopCopies(kSoundWindup)) CLog("SOUND", std::string(kSoundWindup) + " cut off by " + s);
    code += "Infinity_PlaySound('" + s + "') ";
    ++g_sound_count[s].first;
    if (engine::CopiesPlaying(s.c_str()) >= 0) g_sound_checks.push_back({s, engine::SoundStarts(s.c_str()), 0});
  }
  g.sounds.clear();
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) Log("tbc: maneuver sound failed: %s", err.c_str());
  CheckSounds();
}
// PSTF_ActSounds() -> "PFSNDCLV:2:2;.." = each of these sounds: asked for, heard.
int __cdecl LuaActSounds(engine::LuaState* L) {
  std::string out;
  for (const auto& [res, n] : g_sound_count) out += res + ":" + std::to_string(n.first) + ":" + std::to_string(n.second) + ";";
  engine::LuaPushString(L, out.c_str());
  return 1;
}
// A combat text line over a creature (combat_text.h): at its head as drawn now, then fixed there.
const CtLine* CtAdd(int32_t id, CtKind kind, CtSeg seg) {
  engine::SpriteInfo o;
  if (!engine::GetSprite(id, &o)) return nullptr;
  int wx = o.x, wy = o.y;
  engine::InterpDrawPos(id, &wx, &wy);
  const int hgt = engine::SpriteTextHeight(id);
  const uint32_t now = plat::Ticks32();
  for (const CtLine& l : g.ct.Lines())  // a creature that left the area starts a new stack where it is now
    if (l.id == id && g.ct_area[id] != o.area) {
      g.ct.Clear();
      break;
    }
  g.ct_area[id] = o.area;
  ++g.ct_added;
  const int head = hgt > 0 ? hgt : 90;
  // every name over a creature, for tools/status_audit.py (a save's empty slot and the numbers have lines of their own)
  if (!CombatTextBook::IsNumber(kind) && !seg.text.empty())
    Log("tbc: name over %X %s: \"%s\"", static_cast<unsigned>(id), kind == CtKind::StatusOff ? "ends" : "shown",
        seg.text[0] == '@' ? TlkText(std::atoi(seg.text.c_str() + 1)).c_str() : seg.text.c_str());
  // numbers start at the middle of the body and glide out (combat_text.h kCtFan); text sits over the head
  const int y = CombatTextBook::IsNumber(kind) ? wy - head / 2 : wy - head - kCtAboveHeadPx;
  return &g.ct.Add(id, wx, y, kind, std::move(seg), now);
}
void FloatText(int32_t id, const std::string& text, uint32_t ms) {
  if (g.ctext) {
    CtAdd(id, CtKind::Text, {text, kCtWhite});
    if (text.compare(0, 11, "Initiative:") != 0) Log("tbc: text over %s: %s", Who(id).c_str(), text.c_str());
    return;
  }
  g.floats.push_back({id, text, plat::Ticks32() + ms});
}
void SayOver(int32_t id, const std::string& text, uint32_t ms) {
  SendText(id, CtKind::Text, {text, kCtWhite});
  FloatText(id, text, ms);
}
// --- initiative dice (init_dice.h) -----------------------------------------------------------------
using plat::NowMs;
// A die for each of `ids` (up to kInitDiceMax), thrown at the next drawn frame; the rest, or everyone while dice are
// still out or with the option off, get "Initiative: N" over them as before.
void ThrowInitiative(const std::vector<int32_t>& ids, bool banner) {
  auto texts = [&](size_t from) {
    for (size_t i = from; i < ids.size(); ++i)
      if (const Combatant* c = g.dir ? g.dir->Find(ids[i]) : nullptr) FloatText(ids[i], Txf(T::tbc_initiative, {std::to_string(c->initiative)}), 3500);
  };
  if (!g.init_dice || !g.hud || !g.dir) return texts(0);
  if (g.ini_on || !g.ini_pending.empty()) {
    Log("tbc: initiative dice still out: %zu newcomer(s) get the floating text", ids.size());
    return texts(0);
  }
  const std::vector<int32_t> party = engine::PartyIds();
  const int32_t tno = party.empty() ? -1 : party[0];
  size_t n = 0;
  for (; n < ids.size() && n < static_cast<size_t>(kInitDiceMax); ++n) {
    const Combatant* c = g.dir->Find(ids[n]);
    if (!c) continue;
    State::IniDie d;
    d.id = ids[n];
    d.roll = c->roll;
    d.initiative = c->initiative;
    d.foe = c->r.side == Side::Hostile;
    d.style = &InitStyleFor(engine::ScriptName(ids[n]), ids[n] == tno, d.foe);
    g.ini_pending.push_back(d);
  }
  texts(n);
  g.ini_banner = banner;
}
// The throw itself, at the first drawn frame (it needs the UI's size): rest spots beside each creature, the whole
// throw simulated, the sounds picked.
void StartInitThrow(double sw, double sh) {
  const double r = InitDieRadius(sh);
  const uint32_t rs = plat::Ticks32() | 1u;
  // scattered over the screen as in the clip, clear of the banner, the portrait column and the bottom bar
  const std::vector<InitRect> avoid = {{sw / 2 - 250, sh * 0.24 - 40, sw / 2 + 250, sh * 0.24 + 40},
                                       {0, 0, 64, sh}, {0, sh * 0.86, sw, sh}};
  const std::vector<InitSpot> spots = InitScatterSpots(g.ini_pending.size(), sw, sh, r, rs, avoid);
  std::vector<InitDieSpec> specs;
  for (size_t i = 0; i < g.ini_pending.size(); ++i)
    specs.push_back({g.ini_pending[i].id, g.ini_pending[i].roll, spots[i].x, spots[i].y, rs + uint32_t(i) * 7919u});
  g.ini.Simulate(specs, sw, sh, r, rs);
  g.ini_snd = PickSounds(g.ini.Sounds());
  g.ini_snd_next = 0;
  g.ini_dice = g.ini_pending;
  g.ini_pending.clear();
  g.ini_on = true;
  g.ini_t0 = NowMs();
  ++g.ini_throws;
  std::string who;
  for (const auto& d : g.ini_dice)
    who += "\n      " + Name(d.id) + ": d10 " + std::to_string(d.roll) + ", initiative " + std::to_string(d.initiative) + ", " +
           (d.style ? d.style->name : "?") + " die";
  Log("tbc: initiative dice: %zu thrown%s, radius %.0f px, still after %.0f ms, %d knocks, %zu of %zu sounds", g.ini_dice.size(),
      g.ini_banner ? " with the banner" : "", r, g.ini.SettleMs(), g.ini.Knocks(), g.ini_snd.size(), g.ini.Sounds().size());
  CLog("INIT", std::to_string(g.ini_dice.size()) + " initiative dice" + who);
}
// The throw's sounds that are due by `t` (ms into it), on the GUI channel. Late ones (a long frame) are dropped.
void PlayInitSounds(double t) {
  const auto& all = g.ini.Sounds();
  while (g.ini_snd_next < g.ini_snd.size() && all[g.ini_snd[g.ini_snd_next].i].ms <= t) {
    const InitSoundPick pk = g.ini_snd[g.ini_snd_next++];
    if (!g.init_sounds || t - all[pk.i].ms > 150) continue;
    const std::string res = InitSoundRes(pk.kind, static_cast<uint32_t>((pk.i + 1) * 2654435761u >> 9));
    if (engine::PlaySoundFile(res.c_str(), sym::kChannelGui)) ++g.ini_snd_played;
    else if (g.ini_snd_failed++ == 0) Log("tbc: initiative dice sound %s did not play (no such WAV in override, or no voice free)", res.c_str());
  }
}
double IniMs() { return NowMs() - g.ini_t0; }

State::FxKind StrikeKind(WeaponAct a) { return static_cast<State::FxKind>(static_cast<int>(State::FxKind::Strike) + static_cast<int>(a)); }
const StrikeLook* StrikeOf(State::FxKind k) {
  const int n = static_cast<int>(k) - static_cast<int>(State::FxKind::Strike);
  return n > 0 ? StrikeLookOf(static_cast<WeaponAct>(n)) : nullptr;
}
const BoltLook* BoltOf(State::FxKind k) {  // Nordom's shot in flight
  const int n = static_cast<int>(k) - static_cast<int>(State::FxKind::Bolt);
  return n > 0 ? BoltLookOf(static_cast<WeaponAct>(n)) : nullptr;
}
bool KnownFx(uint32_t k) {
  return k <= static_cast<uint32_t>(State::FxKind::TurnLight) ||
         (k < 256 && (StrikeOf(static_cast<State::FxKind>(k)) || BoltOf(static_cast<State::FxKind>(k))));
}
// A weapon action's hit begins to show: the blood or the fire of the modules that have it, else our burst and the light it casts.
void StartStrike(State::Fx* f, const StrikeLook& l) {
  f->height = engine::SpriteTextHeight(f->id);
  if (f->height <= 0) f->height = 70;
  const float strength = f->saved ? kStrikeSavedScale : 1.0f;
  if (l.by == StrikeBy::Blood)
    f->elsewhere = g_spray_blood && g_spray_blood(f->id, StrikeAngle(f->x, f->y, f->ax, f->ay), StrikeCuts(l), strength);
  if (l.by == StrikeBy::Fire) f->elsewhere = g_show_fire && g_show_fire(f->id, l.act == WeaponAct::FireBlast, strength);
  if (f->elsewhere) return;
  const StrikeTone& tone = *l.tone;
  FlashLight light;
  light.x = static_cast<float>(f->x), light.y = static_cast<float>(f->y), light.z = StrikeLift(f->height);
  light.radius = 2.4f * l.radius * StrikeScale(f->height) * strength;
  light.r = tone.glow[0] * 0.8f, light.g = tone.glow[1] * 0.8f, light.b = tone.glow[2] * 0.8f;
  light.t0 = static_cast<double>(plat::TickMs()) / 1000.0;
  light.attack = 0.03f, light.decay = l.ms / 1000.0f * 0.8f;
  PushFlash(light);
}
// id != -1: it follows that creature; then x,y (if not 0,0) is the point it is aimed from (Sparks, Strike: the attacker).
void AddFx(State::FxKind kind, int32_t id, int x = 0, int y = 0, bool saved = false) {
  SendFx(kind, id, x, y, saved);
  engine::SpriteInfo o;
  const int ax = x, ay = y;
  if (id != -1 && engine::GetSprite(id, &o)) x = o.x, y = o.y;
  g.fx.push_back({kind, id, x, y, plat::Ticks32(), Rand(), id != -1 ? ax : 0, id != -1 ? ay : 0, 0, false, saved});
  if (const StrikeLook* l = id == -1 ? nullptr : StrikeOf(kind)) StartStrike(&g.fx.back(), *l);
  else if (id != -1 && BoltOf(kind)) g.fx.back().height = std::max(engine::SpriteTextHeight(id), 1);
  if (g.fx.size() > 96) g.fx.erase(g.fx.begin());
}
// The hit of a weapon action on `target`, seen on every PC. `saved`: the save held (half size, fewer sparks).
void ShowStrike(int32_t attacker, int32_t target, WeaponAct a, bool saved = false) {
  engine::SpriteInfo at;
  if (engine::GetSprite(attacker, &at)) AddFx(StrikeKind(a), target, at.x, at.y, saved);
  else AddFx(StrikeKind(a), target, 0, 0, saved);
}
// Nordom's shot leaves for `target`, hit or miss.
void ShowBolt(int32_t attacker, int32_t target, WeaponAct a) {
  engine::SpriteInfo at;
  if (BoltLookOf(a) && engine::GetSprite(attacker, &at))
    AddFx(static_cast<State::FxKind>(static_cast<int>(State::FxKind::Bolt) + static_cast<int>(a)), target, at.x, at.y);
}
// An effect left on the ground where the creature is now drawn (it does not follow it).
void AddFxAtFeet(State::FxKind kind, int32_t id, int dx = 0, int dy = 0) {
  engine::SpriteInfo o;
  if (!engine::GetSprite(id, &o)) return;
  int x = o.x, y = o.y;
  engine::InterpDrawPos(id, &x, &y);
  AddFx(kind, -1, x + dx, y + dy);
}
bool Foes(int32_t a, int32_t b) {
  const Combatant* ca = g.dir ? g.dir->Find(a) : nullptr;
  const Combatant* cb = g.dir ? g.dir->Find(b) : nullptr;
  return ca && cb && ca->r.side != cb->r.side;
}
int PersonalSpace(int32_t id) {
  const engine::CellCoster c = engine::CosterFor(id);
  return c.ok() && c.personal_space ? c.personal_space : 3;
}
bool ClassOf(int32_t id, uint8_t* cls, uint8_t* spec) {
  *cls = *spec = 0;
  return engine::SpriteClass(id, cls, spec);
}
bool MayTripId(int32_t id) {
  uint8_t c, s;
  return ClassOf(id, &c, &s) && MayTrip(c, s);
}
bool MayBlockId(int32_t id) {
  uint8_t c, s;
  return ClassOf(id, &c, &s) && MayBlock(c, s);
}
bool MayOpportunityId(int32_t id) {
  uint8_t c, s;
  return !ClassOf(id, &c, &s) || MayOpportunity(s);
}
bool MayKnockdownId(int32_t id) {
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  engine::CombatStats st;
  return c && c->r.side == Side::Hostile && engine::GetCombatStats(id, &st) && MayKnockdown(false, st.thac0);
}
int AttacksForBlock() { return g.econ.want_swings > 0 ? g.econ.SwingsLeft() : 1; }

// engine::OnsetSyncFn: delayed effects that arrived together (round_rules.h SyncSpellOnsets).
void OnsetSync(const int32_t* left, const int* opcode, const uint64_t* source, int* kinds, int n) {
  std::vector<OnsetSeen> v(n);
  for (int i = 0; i < n; ++i) v[i] = {left[i], opcode[i], source[i], kinds[i]};
  SyncSpellOnsets(v.data(), n);
  for (int i = 0; i < n; ++i) kinds[i] = v[i].kind;
}

// It is this creature's turn and it takes orders (ours or the player's).
bool MayManeuver(int32_t id) {
  if (!g.running || !g.maneuvers || id != g.current || g.remote || g.handed || AooHolds(id)) return false;
  return PartySlot(id) < 0 || OrdersOk();
}
bool FloorPoint();

#include "modules/tbc/weapon_actions.inl"
#include "modules/tbc/turn_undead.inl"

// The current creature takes a maneuver (button, Lua or the directed AI). False = not allowed now.
bool UseManeuver(int32_t id, AiMove m) {
  if (!MayManeuver(id)) return false;
  Stance& st = g.stance[id];
  bool ok = false;
  const char* what = "";
  switch (m) {
    case AiMove::Run:
      ok = ApplyRun(&g.econ, &st), what = "runs";
      if (ok) {
        engine::ForceRun(id, true, g.run_scale_other);
        QueueSound("PFSNDRUN");
        AddFxAtFeet(State::FxKind::RunBurst, id);
        SayOver(id, Tx(T::tbc_run));
      }
      break;
    case AiMove::Withdraw: {
      const Combatant* me = g.dir ? g.dir->Find(id) : nullptr;
      if (!me || me->r.side != Side::Party) break;  // enemies never withdraw
      ok = ApplyWithdraw(&g.econ, &st), what = "withdraws";
      if (ok) {
        engine::ForceRun(id, false, g.run_scale_other);
        QueueSound("PFSNDWDR");
        AddFxAtFeet(State::FxKind::Smoke, id);
        SayOver(id, Tx(T::tbc_withdraw));
      }
      break;
    }
    case AiMove::Block:
      ok = ApplyBlock(&g.econ, &st, MayBlockId(id), AttacksForBlock()), what = "prepares to block";
      if (ok) {
        engine::ClearAI(id);  // its swings are the blocks now
        engine::DropPath(id);
        QueueSound("PFSNDBLK");
        AddFx(State::FxKind::Shield, id);
        g.guards[id].StartFlourish();  // a half swing and straight back (GuardUpdate)
        SayOver(id, Tx(T::tbc_block));
      }
      break;
    case AiMove::Trip:
      ok = ToggleTrip(g.econ, &st, MayTripId(id));
      what = st.takedown == Takedown::Trip ? "will trip with its first attack" : "cancels the trip";
      break;
    case AiMove::Knockdown:
      ok = ArmKnockdown(g.econ, &st, MayKnockdownId(id)), what = "will knock down with its first attack";
      break;
    case AiMove::TurnUndead:
      ok = DoTurnUndead(id, &st), what = "turns undead";
      break;
    case AiMove::None:
      break;
  }
  if (!ok) return false;
  if (m == AiMove::Run) ++g.ms.runs;
  if (m == AiMove::Run && !g.econ.party && !MayStillRun(g.econ.walked_ft)) ++g.ms.late_runs;
  if (m == AiMove::Withdraw) ++g.ms.withdraws;
  if (m == AiMove::Block) ++g.ms.blocks;
  char b[96];
  std::snprintf(b, sizeof b, " %s (%.1f/%.1f ft, %d block stacks)", what, g.econ.move_ft, g.econ.max_ft, st.block_stacks);
  CLog("MOVE", Name(id) + b);
  Log("tbc: %s%s", Who(id).c_str(), b);
  g.bar_t0 = 0;
  return true;
}

// The filters of Swing's attack rolls, inside the engine's Swing: no Lua here, only our state. What the first roll of an armed
// swing gets on its THAC0 (the hover's chance asks here too, engine::HitNeeds).
int HitThac0(int32_t attacker, int32_t /*target*/) {
  const ActAs as(attacker);
  if (!g.running || attacker != g.current) return 0;
  const auto it = g.stance.find(attacker);
  const int trip = it == g.stance.end() || g.takedown_swung || it->second.takedown == Takedown::None || IsShooter(attacker)
                       ? 0 : TakedownThac0(it->second.takedown);
  return trip + ActToHit(attacker);
}
bool TryBlock(int32_t attacker, int32_t target, int roll);
uint8_t HitOutcome(int32_t attacker, int32_t target, const engine::HitRoll& r) {
  const ActAs as(attacker);
  if (!g.running || !Contains(g.in, target)) return 0;
  const bool hit = r.hit, own = attacker == g.current && !r.extra;
  if (own && !g.takedown_swung && !r.ranged) {
    Stance& a = g.stance[attacker];
    if (a.takedown != Takedown::None) {
      const Takedown k = a.takedown;
      a.takedown = Takedown::None;
      g.takedown_swung = true;
      ++g.ms.takedowns;
      g.trip_pace.Resolved();  // the rest of the swing plays quicker
      if (!hit) {
        SayOver(target, TakedownText(TakedownLabel(k), TakedownResult::Missed));
        g.ct_no_miss[target] = plat::Ticks32();
        CLog("MOVE", Name(attacker) + " " + TakedownName(k) + " misses " + Name(target));
        return 0;
      }
      ++g.ms.takedown_hits;
      g.trips.push_back({target, attacker, k, 0, 0});
      return 2;  // a hit with no damage: the target saves or falls
    }
  }
  const bool blocked = hit && !r.ranged && TryBlock(attacker, target, r.roll);
  if (own && !g.takedown_swung && g.stance[attacker].act != WeaponAct::None) SettleAct(attacker, target, r, hit && !blocked);
  else if (own && g.flurry && hit && !blocked) QueueSound(kSoundMighty), ShowStrike(attacker, target, WeaponAct::Flurry);
  return blocked ? 1 : 0;
}
// The target spends one of its blocks on a blow that would hit. True: the blow is stopped.
bool TryBlock(int32_t attacker, int32_t target, int roll) {
  auto it = g.stance.find(target);
  if (it == g.stance.end() || it->second.block_stacks <= 0) return false;
  --it->second.block_stacks;
  ++g.ms.block_tries;
  engine::CombatStats d;
  const int thac0 = engine::GetCombatStats(target, &d) ? d.thac0 : 20;
  const int block = D20();
  const bool stopped = BlockStops(block, thac0, roll);
  char b[128];
  std::snprintf(b, sizeof b, " blocks: d20 %d + AC %d vs THAC0 %d, attack d20 %d -> %s (%d stacks left)", block, kBlockAc,
                thac0, roll, stopped ? "BLOCKED" : "not blocked", it->second.block_stacks);
  CLog("MOVE", Name(target) + b);
  Log("tbc: %s%s", Who(target).c_str(), b);
  if (!stopped) return false;
  ++g.ms.blocked;
  QueueSound("PFSNDPRY");
  engine::SpriteInfo at;
  if (engine::GetSprite(attacker, &at)) AddFx(State::FxKind::Sparks, target, at.x, at.y);
  else AddFx(State::FxKind::Sparks, target);
  SayOver(target, Tx(T::die_blocked));
  return true;
}

// Knocked down: a save vs death against opcode 0 (AC -4 for kProneSeconds of its own round clock: +4 to hit
// it), from the attacker, the engine's own roll. A hit, saved or not, plays the armour hit sound and the
// target's pain (its damage sequence, with its own sound); a failed save knocks it down (die cycle, held).
void ApplyTrips() {
  for (auto tr : g.trips) {
    if (!net::Mine(tr.target)) {  // its own PC rolls the save and knocks it down
      net::Send(NetPair{net::IdOf(tr.target), net::IdOf(tr.attacker), static_cast<uint32_t>(tr.kind)}.Pack(NetMsg::Trip));
      continue;
    }
    engine::PlayArmorHitSound(tr.target, sym::kHitSoundCrushing);  // a trip is a blunt blow
    engine::SetSpriteSequence(tr.target, sym::kSeqDamage);
    engine::EffectSpec e;
    e.opcode = 0;  // Stat: AC vs. Damage Type Modifier
    e.param1 = static_cast<uint32_t>(-kProneAcPenalty);
    e.param2 = 0;  // all weapons
    e.timing = 0;  // duration in seconds
    e.duration = kProneSeconds;
    e.save_type = 4;  // save vs death
    tr.before = RunningEffects(tr.target, e.opcode, -kProneAcPenalty);
    const bool ok = engine::ApplyEffect(tr.target, tr.attacker, e);
    CLog("MOVE", Name(tr.attacker) + " " + TakedownName(tr.kind) + " hits " + Name(tr.target) +
                     (ok ? ": save vs death or knocked down" : ": effect could not be applied"));
    tr.wait = 2;
    if (ok) g.trip_checks.push_back(tr);
  }
  g.trips.clear();
  for (auto it = g.trip_checks.begin(); it != g.trip_checks.end();) {
    if (--it->wait > 0) {
      ++it;
      continue;
    }
    const bool down = RunningEffects(it->target, kOpAc, -kProneAcPenalty) > it->before;
    g.stance[it->target].prone = down;
    if (down) {
      ++g.ms.prone;
      if (!g.asleep.count(it->target)) g.poses[it->target].Fall();  // the unconscious lie there already
      AddFxAtFeet(State::FxKind::KnockDust, it->target);  // dust thrown up when the body lands
      StopKeepingScript(it->target, "knocked down");
      engine::DropPath(it->target);
    }
    SayOver(it->target, TakedownText(TakedownLabel(it->kind), down ? TakedownResult::Success : TakedownResult::Failed));
    CLog("MOVE", Name(it->target) + (down ? " is knocked down until its next turn (+4 to hit it)" : " keeps its footing (saved)"));
    Log("tbc: %s: %s %s", Who(it->target).c_str(), TakedownName(it->kind), down ? "success, knocked down" : "failure (saved)");
    it = g.trip_checks.erase(it);
  }
}
// Gets up: the die cycle backwards (its AC penalty ends with its round clock at this turn start).
// Stops a creature outside its own turn (knocked down) the way a turn end does: an AI's script sequence that
// has not run yet (its kept queue, a pending IncrementGlobal) stays for its next turn.
void StopKeepingScript(int32_t id, const char* why) {
  const std::vector<uint16_t> q = engine::ActionQueue(id);
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  const bool party = Contains(g.party, id) || (c && c->r.side == Side::Party);
  const int n = static_cast<int>(q.size());
  if (g.keep_queue && !party && n && KeepCurrentAtTurnEnd(q[0])) {
    CLog("QUEUE", Name(id) + " " + why + ": keeps [" + QueueText(q.data(), n) + "]");
  } else if (g.keep_queue && KeepQueueAtTurnEnd(party, false, q.data(), n) && engine::ClearAIKeepQueue(id)) {
    CLog("QUEUE", Name(id) + " " + why + ": keeps [" + QueueText(q.data() + 1, n - 1) + "]");
  } else {
    engine::ClearAI(id);
  }
}

void StandUp(int32_t id) {
  g.stance[id].prone = false;
  if (g.asleep.count(id)) return;  // knocked down and unconscious: stays down
  auto it = g.poses.find(id);
  if (it != g.poses.end()) it->second.Rise();
}

// Unconscious: falls over as a knocked down one does, lies there and gets up when it wakes. The pose only: what it can do and
// what hits it stay the engine's (STATE_HELPLESS).
void UnconsciousPose(int32_t id) {
  if (!net::Mine(id)) return;  // its own PC knows why it is helpless and says so (NetStance)
  const int64_t state = engine::SpriteState(id);
  const bool was = g.asleep.count(id) != 0;
  if (state < 0 || (state & sym::kStateDead)) {
    if (was) g.asleep.erase(id);
    return;
  }
  const bool is = (state & kCondHelpless) && IsUnconscious(static_cast<uint32_t>(state), ConditionEffects(id));
  if (is == was) return;
  const auto st = g.stance.find(id);
  const bool prone = st != g.stance.end() && st->second.prone;  // already on the ground, or staying there
  if (is) {
    g.asleep.insert(id);
    if (!prone) g.poses[id].Fall();
  } else {
    g.asleep.erase(id);
    const auto it = g.poses.find(id);
    if (it != g.poses.end() && !prone) it->second.Rise();
  }
  Log("tbc: %s %s", Who(id).c_str(), is ? "is unconscious: lies down" : "wakes: gets up");
}

// A foe swings at it now: the creature whose turn it is, or one taking its attack of opportunity, in an attack
// sequence with it as the target.
bool SwungAt(int32_t id) {
  const auto at = [&](int32_t a) {
    if (a == -1 || a == id || !Foes(a, id)) return false;
    engine::SpriteInfo s;
    return engine::GetSprite(a, &s) && s.target == id && engine::IsAttackSequence(engine::SpriteSequence(a));
  };
  if (at(g.current) || (g.aoo.Active() && at(g.aoo.reactor))) return true;
  if (g.dir)
    for (int32_t a : g.dir->Acting())  // those who act together
      if (at(a)) return true;
  return false;
}
// Back to standing after the guard pose: the animation's standing cycle set on the animation itself first. The sprite's own
// SetSequence alone is not enough: its sequence word is still the standing one (the pose only changed the animation),
// so the engine left the animation on the attack cycle, which then stood on its last frame for good.
void StandFromGuard(int32_t id) {
  engine::PoseSwing(id, sym::kSeqReady, 0, true);
  engine::SetSpriteSequence(id, sym::kSeqReady);
}
// Block's guard pose (maneuvers.h GuardPose): swung at while it blocks, it swings too, stops half way and holds there
// until the swing at it is over; a hit that gets through (or any damage) lets the engine play its pain.
void GuardUpdate(int32_t id) {
  const auto st = g.stance.find(id);
  const bool blocking = g.running && st != g.stance.end() && st->second.block_stacks > 0;
  auto it = g.guards.find(id);
  if (!blocking && (it == g.guards.end() || !it->second.On())) {
    if (it != g.guards.end()) g.guards.erase(it);
    return;
  }
  GuardPose& p = it != g.guards.end() ? it->second : g.guards[id];
  engine::SpriteInfo me;
  const int64_t state = engine::SpriteState(id);
  const int16_t seq = engine::SpriteSequence(id);
  const int hp = engine::GetSprite(id, &me) ? me.hp : -1;
  GuardSeen v;
  v.blocking = blocking;
  v.own_turn = id == g.current;
  v.lying = state < 0 || (state & sym::kStateDead) || g.poses.count(id) || g.asleep.count(id) ||
            (st != g.stance.end() && st->second.prone);
  v.attacked = SwungAt(id);
  v.hurt = (p.On() && p.hp >= 0 && hp >= 0 && hp < p.hp) || seq == sym::kSeqDamage || seq == sym::kSeqDie;
  v.idle = StandingSequence(seq);
  const bool pained = seq == sym::kSeqDamage || seq == sym::kSeqDie;
  switch (p.Step(v)) {
    case GuardDo::Start: {
      const int len = engine::PoseSwing(id, sym::kSeqAttack, 0, true);
      if (len <= 0) {  // not a PST character animation: no pose
        p.phase = GuardPose::Phase::None, p.flourish = false;
        break;
      }
      p.cycle = engine::AnimCycle(id), p.hp = hp;
      p.Tick(len);
      ++g.ms.guards;
      CLog("MOVE", Name(id) + (p.flourish ? " takes its guard (swing to frame " : " raises its guard (swing held at frame ") +
                       std::to_string(p.Mid()) + " of " + std::to_string(len) + (p.flourish ? " and back)" : ")"));
      break;
    }
    case GuardDo::Hold: {
      // An idle twitch or the like set another cycle: the swing again, at the same frame.
      const bool again = engine::AnimCycle(id) != p.cycle;
      const int len = engine::PoseSwing(id, sym::kSeqAttack, p.Frame(), again);
      if (again) p.cycle = engine::AnimCycle(id);
      p.hp = hp;
      p.Tick(len);
      break;
    }
    case GuardDo::End:
      StandFromGuard(id);
      ++g.ms.guard_ends;
      CLog("MOVE", Name(id) + " lowers its guard");
      break;
    case GuardDo::Drop:
      // Hurt with no pain of the engine's own (it plays it on most hits): ours, so the swing does not stay frozen.
      if (v.hurt && !pained && !v.lying) engine::SetSpriteSequence(id, sym::kSeqDamage);
      ++g.ms.guard_drops;
      CLog("MOVE", Name(id) + (v.hurt ? " is hit through its guard" : " leaves its guard"));
      break;
    case GuardDo::None:
      break;
  }
  if (!blocking && !p.On()) g.guards.erase(id);
}

// [tbc] quick_attacks: the creature whose turn it is stands in reach with an attack in hand and swings left, and its attack
// round is at a tick where it only stands: on to the next swing. One that still shows is left to finish.
void QuickAttack(int32_t id) {
  if (!g.running || !g.quick_attacks || !IsActing(id) || !net::Mine(id) || g.aoo.Active()) return;
  engine::SpriteInfo s;
  if (!engine::GetSprite(id, &s) || !s.alive || s.has_path || !IsAttackAction(s.action)) return;
  if (g.econ.AttackSpent()) return;  // it ran up: no swing left to hurry to (the order is stopped in a moment)
  if (g.econ.want_swings > 0 ? g.econ.SwingsLeft() == 0 : g.econ.swings > 0) return;
  const int pos = engine::AttackRoundPos(id);
  if (const int seq = engine::SpriteSequence(id); engine::IsAttackSequence(seq)) {
    // An attack animation with no swing of this turn behind it: the turn before ended in it, it plays out first.
    if (g.econ.swings == 0 && g.econ.act_ticks == 2 && !StartsSwing(engine::AttackCell(id, pos)))
      CLog("SWING", Name(id) + " still shows an attack animation (sequence " + std::to_string(seq) + ") at tick " +
                        std::to_string(pos) + " of its attack round");
    return;
  }
  const int to = SkipToSwing(pos, engine::RoundLengthTicks(), [&](int p) { return engine::AttackCell(id, p); });
  if (to == pos) return;
  engine::SetAttackRoundPos(id, to);
  const int skipped = to < 0 ? 0 : to - pos;
  ++g.quick_skips, g.quick_ticks += skipped;
  const bool cut = MidSwing(engine::AttackCell(id, pos), engine::AttackCell(id, pos + 1));
  if (cut) CLog("SWING", Name(id) + " stands at tick " + std::to_string(pos) + " of its attack round, inside a swing that was cut off");
  CLog("SWING", Name(id) + (to < 0 ? " has no swing left in its attack round at tick " + std::to_string(pos) + ": a new one"
                                   : " swings now: " + std::to_string(skipped) + " ticks of waiting left out (tick " +
                                         std::to_string(pos) + " -> " + std::to_string(to) + " of its attack round)"));
}

// Every sprite's per-tick update (CGameSprite::AIUpdate): the armed swing's pace and the prone poses.
void SpriteUpdate(void* sprite, int32_t id, void (*orig)(void*)) {
  const ActAs as(id);
  QuickAttack(id);
  int n = 1;
  if (g.trip_pace.Active() && id == g.trip_pace.id) {
    const int ph = static_cast<int>(g.trip_pace.phase);
    n = g.trip_pace.Updates(engine::IsAttackSequence(engine::SpriteSequence(id)));
    CLog("PACE", Name(id) + " phase " + std::to_string(ph) + " n " + std::to_string(n) + " anim " + engine::AnimProbe(id));
  }
  // A mover caught one tick late (it floats: no walk path to hold) waits where it is for the swing.
  if (g.aoo_freeze && g.aoo.Active() && id == g.aoo.mover) n = 0;
  // The reactor's attack round runs at kReactionPace until it swings: its swing slot (weapon speed, rolled at the
  // round start) may be late in the round, and a reaction must not hold the mover for a whole round.
  if (g.aoo.Active() && id == g.aoo.reactor && !g.aoo.swung) n = kReactionPace;
  for (int i = 0; i < n; ++i) orig(sprite);
  if (g.lie_down) UnconsciousPose(id);
  if (g.maneuvers && (!g.guards.empty() || !g.stance.empty())) GuardUpdate(id);
  if (g.poses.empty()) return;
  const auto it = g.poses.find(id);
  if (it == g.poses.end()) return;
  PronePose& p = it->second;
  const int64_t state = engine::SpriteState(id);
  if (state < 0 || (state & sym::kStateDead)) {  // died on the ground: the engine's own death pose stays
    g.poses.erase(it);
    return;
  }
  const int back = p.Back();
  if (back < 0) {
    engine::SetSpriteSequence(id, sym::kSeqReady);
    g.poses.erase(it);
    return;
  }
  p.Tick(engine::PoseLying(id, back));
}

// A Missile of Patience shot (its TransferEffects): counted per missile in a fight; after the last one it ends.
bool MopShot(uint64_t missile) {
  if (!g.running || g.mop_limit <= 0) return true;
  int& n = g.mop_shots[missile];
  if (n >= g.mop_limit) return false;
  ++n;
  CLog("SPELL", Name(g.focus) + ": Missile of Patience shot " + std::to_string(n) + " of " + std::to_string(g.mop_limit));
  Log("tbc: Missile of Patience shot %d of %d", n, g.mop_limit);
  if (n >= g.mop_limit) g.mop_end = true;
  return true;
}
// The hovering missile waits for the player's target (the cursor in its mode).
bool MopWaiting() { return g.mop_hook && engine::MopUp() && engine::GameCursorMode() == sym::kCursorModeTarget; }
// It ends itself on its next update once the cursor leaves the targeting mode (AIUpdate -> RemoveSelf).
void MopFinish(const char* why) {
  if (!MopWaiting()) return;
  engine::SetCursorMode(0);
  Log("tbc: Missile of Patience ends (%s)", why);
}

bool BumpGuard(int32_t id) { return g.running && g.no_push && Contains(g.in, id); }

void ManeuverTurnStart(int32_t id) {
  static const int trace = std::atoi(plat::EnvVar("PSTF_AOO_TRACE").c_str());
  g.aoo_trace = trace;
  g.aoo_trace_react = trace ? 80 : 0;
  g.aoo_was_in.clear();
  g.aoo_queue.clear();
  g.aoo_walk_checked = false;
  g.takedown_swung = false;
  g.swing_from = kSwingUnseen;
  g.trip_pace.Stop();
  g.ai_moved = g.ai_path_late = false;
  g.ai_path_wait = 0;
  if (!OthersReaction(id)) {
    if (g.aoo_stash.held) engine::RestoreQueue(&g.aoo_stash);  // a reaction cut short
    g.aoo = Reaction{};
  }
  if (!g.maneuvers) return;
  Stance& st = g.stance[id];
  const bool prone = st.prone;
  NewTurn(&st);
  if (prone) {
    StandUp(id);
    g.econ.action_used = true;  // standing up is this turn's action
    ++g.ms.stood;  // no text over it: the get-up animation says it
    CLog("MOVE", Name(id) + " stands up and loses its action");
    Log("tbc: %s stands up (its action this turn)", Who(id).c_str());
  }
}

void ManeuverFightEnd() {
  for (auto& kv : g.stance)
    if (kv.second.prone) StandUp(kv.first);
  g.stance.clear();
  g.trips.clear();
  g.trip_checks.clear();
  g.fx.clear();  // before ActFightEnd: a hit still waiting for its save may show its one effect
  ActFightEnd();
  g.trip_pace.Stop();
  if (g.aoo_stash.held) engine::RestoreQueue(&g.aoo_stash);  // a reaction cut short
  g.aoo = Reaction{};
  g.aoo_queue.clear();
  for (auto& kv : g.guards)
    if (kv.second.On()) StandFromGuard(kv.first);
  g.guards.clear();
}

// Start an attack of opportunity: the mover waits at the edge of the reach, the reactor swings once.
void StartReaction(int32_t reactor, int32_t mover, bool fudge) {
  g.stance[reactor].reaction_used = true;
  ++g.ms.aoo;
  g.aoo = Reaction{};
  g.aoo.reactor = reactor, g.aoo.mover = mover;
  g.aoo_swing = false;
  if (!net::Mine(reactor)) {
    g.aoo_freeze = fudge;
    CLog("AOO", Name(reactor) + " gets an attack of opportunity on " + Name(mover) + ": its player's PC is asked");
    return AskReaction(reactor, mover, fudge);
  }
  std::string order = "Attack(NearestEnemyOf(Myself))";
  const int slot = PartySlot(mover);
  if (slot >= 0) order = "Attack(Player" + std::to_string(slot + 1) + ")";
  // ClearAI (SetCurrAction) clears the engine's attack-round flag: the reach it had when the mover left stays.
  const bool engaged = engine::InAttackRound(reactor);
  if (g.keep_queue && !Contains(g.party, reactor)) {
    // its script sequence (kept for its next turn) waits out the swing; a kept running action does not
    const std::vector<uint16_t> q = engine::ActionQueue(reactor);
    if (!q.empty() && q[0] != 0)
      CLog("QUEUE", Name(reactor) + " attack of opportunity drops its running " + ActionName(q[0]));
    if (q.size() > 1 && engine::StashQueue(reactor, &g.aoo_stash))
      CLog("QUEUE", Name(reactor) + " attack of opportunity: [" + QueueText(q.data() + 1, static_cast<int>(q.size()) - 1) + "] waits");
  }
  engine::ClearAI(reactor);
  const bool ok = engine::EvalAs(reactor, order);
  if (engaged || fudge) engine::KeepAttackRound(reactor);
  engine::NewAttackRound(reactor);  // a reaction swings now, not at its next round's slot
  g.aoo_freeze = fudge;
  g.aoo_fudge = engaged || fudge;  // its reach included RANGE_FUDGE: kept until it swings
  engine::SetNoInterrupt(reactor);
  SayOver(reactor, Tx(T::tbc_aoo_float), 2200);
  CLog("AOO", Name(reactor) + " gets an attack of opportunity on " + Name(mover) + " (" + order + (ok ? ")" : ", failed)"));
  Log("tbc: %s: attack of opportunity on %s (%s)", Who(reactor).c_str(), Who(mover).c_str(), ok ? "ordered" : "order failed");
}

// The mover waits for its attacks of opportunity: standing (ready stance, turned toward its way), not walking in place.
void HoldStance(int32_t id) {
  if (engine::SpriteSequence(id) == static_cast<int16_t>(sym::kSeqWalk) && !g.poses.count(id))
    engine::SetSpriteSequence(id, sym::kSeqReady);
}

// Hidden (in stealth mode, or still invisible after it) it slips away: nobody gets an attack of opportunity on it, as after Withdraw.
bool IsHidden(int32_t id) {
  const int64_t state = engine::SpriteState(id);
  return Unseen(engine::ModalState(id) == engine::kModalStealth, state < 0 ? 0 : static_cast<uint32_t>(state));
}
bool SlipsAway(int32_t id) {
  const auto it = g.stance.find(id);
  return (it != g.stance.end() && it->second.withdrawn) || IsHidden(id);
}

// A foe that may react to `mover` now: alive, able, its reaction unused, standing, and not in a turn of its own (a
// swarm member whose neighbour was charmed in the middle of it).
bool MayReact(int32_t id, int32_t mover, const engine::SpriteInfo& me, engine::SpriteInfo* o) {
  if (id == mover || IsActing(id) || !Foes(id, mover) || !MayOpportunityId(id)) return false;
  if (!engine::GetSprite(id, o) || !o->alive || o->area != me.area || !CanReact(engine::SpriteState(id))) return false;
  if (gameplay::LiesInWait(id)) return false;  // the swing would show it and waste its backstab
  const auto st = g.stance.find(id);
  return st == g.stance.end() || (!st->second.reaction_used && !st->second.prone);
}

// A foe whose reach `cur` stands in and that would swing if it walked off (same rule as WalkStartProvokes), -1 = none.
int32_t WouldPunishWalk(int32_t cur, const engine::SpriteInfo& me) {
  if (!g.opportunity || !g.maneuvers) return -1;
  if (SlipsAway(cur)) return -1;
  const int ps_me = PersonalSpace(cur);
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (MayReact(id, cur, me, &o) && InReach(o.x, o.y, me.x, me.y, ReachCells(kMeleeRangeField, PersonalSpace(id), ps_me)))
      return id;
  }
  return -1;
}

// The walk about to start (HookWalk, before the engine moves it): every foe whose reach it stands in and that
// its path leaves anywhere swings first, one after the other (queued, OnTick starts them); the mover turns
// toward its way and waits. Checked once per walk (its destination); a reach entered later on the way provokes
// nothing.
bool WalkStartProvokes(int32_t cur) {
  if (!g.running || !g.opportunity || !g.maneuvers) return false;
  if (AooHolds(cur)) return true;
  engine::SpriteInfo me;
  if (!engine::GetSprite(cur, &me) || !me.has_path) return false;
  const auto path = engine::PathPoints(cur);
  if (path.empty()) return false;
  if (g.aoo_walk_checked && path.back() == g.aoo_walk_dest) return false;
  g.aoo_walk_checked = true;
  g.aoo_walk_dest = path.back();
  const int ps_me = PersonalSpace(cur);
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (!MayReact(id, cur, me, &o)) continue;
    const int reach = ReachCells(kMeleeRangeField, PersonalSpace(id), ps_me);
    if (PathLeavesReach(o.x, o.y, me.x, me.y, path, reach)) g.aoo_queue.push_back(id);
  }
  if (!g.aoo_queue.empty() && SlipsAway(cur)) {
    if (IsHidden(cur))
      CLog("AOO", Name(cur) + " is hidden and walks off: no attack of opportunity from " + std::to_string(g.aoo_queue.size()));
    g.aoo_queue.clear();
  }
  if (g.aoo_queue.empty()) return false;
  engine::SetSpriteDirection(cur, Direction16(path[0].first - me.x, path[0].second - me.y));
  CLog("AOO", Name(cur) + " starts to move away: " + std::to_string(g.aoo_queue.size()) +
                  " attack(s) of opportunity before it walks");
  return true;
}

// The move preview (the hover path before a click): would that walk provoke? Same rule as WalkStartProvokes
// (foes that may react, path leaves their reach, Withdraw immune). -> the foes it would provoke.
std::vector<int32_t> PreviewProvokes(int32_t cur, const engine::SpriteInfo& me, const std::vector<Pt>& nodes) {
  std::vector<int32_t> out;
  if (!g.running || !g.opportunity || !g.maneuvers || nodes.empty()) return out;
  if (SlipsAway(cur)) return out;
  std::vector<std::pair<int, int>> path;
  for (const Pt& p : nodes) path.emplace_back(p.x, p.y);
  const int ps_me = PersonalSpace(cur);
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (!MayReact(id, cur, me, &o)) continue;
    if (PathLeavesReach(o.x, o.y, me.x, me.y, path, ReachCells(kMeleeRangeField, PersonalSpace(id), ps_me))) out.push_back(id);
  }
  return out;
}

// Per tick while the current creature walks: who did it just walk out of reach of?
void CheckOpportunity(int32_t cur, const engine::SpriteInfo& me) {
  if (!g.opportunity || !g.maneuvers) return;
  // Walkers: the reactions queued as the walk started (WalkStartProvokes), one after the other, the mover
  // standing in their reach. Re-checked as each starts (one may have died or fallen meanwhile).
  while (!g.aoo.Active() && !g.aoo_queue.empty()) {
    const int32_t id = g.aoo_queue.front();
    g.aoo_queue.erase(g.aoo_queue.begin());
    engine::SpriteInfo o;
    if (MayReact(id, cur, me, &o) && !SlipsAway(cur)) StartReaction(id, cur, false);
  }
  if (g.aoo.Active() || me.has_path) return;  // one reaction at a time: another swarm member's may be running
  // Creatures that move without a walk path (Ignus floats: AIUpdateFly) are caught one tick late: in reach
  // last tick, just outside it now.
  const std::vector<std::pair<int, int>> path;
  const bool withdrawn = SlipsAway(cur);
  const int ps_me = PersonalSpace(cur);
  for (int32_t id : g.in) {
    if (id == cur || IsActing(id) || !Foes(id, cur) || !MayOpportunityId(id)) continue;
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o) || !o.alive || o.area != me.area) continue;
    const int64_t state = engine::SpriteState(id);
    if (!CanReact(state)) {
      continue;
    }
    // The engine's plain reach: its swing re-checks range at the hit frame without RANGE_FUDGE (Swing clears it).
    const int reach = ReachCells(kMeleeRangeField, PersonalSpace(id), ps_me);
    const bool in = InReach(o.x, o.y, me.x, me.y, reach);
    const bool leaves = false;
    bool& was = g.aoo_was_in[id];
    const bool late = path.empty() && LeftReachLate(was, in, InReach(o.x, o.y, me.x, me.y, reach + kRangeFudge));
    was = in;
    if (g.aoo_trace > 0) {
      --g.aoo_trace;
      Log("tbc: aoo check %X at %d,%d vs %X at %d,%d: reach %d, d2 %d, in %d, leaves %d, path %zu (%d,%d), withdrawn %d, used %d",
          static_cast<unsigned>(cur), me.x, me.y, static_cast<unsigned>(id), o.x, o.y, reach, CellDist2(o.x, o.y, me.x, me.y), in,
          leaves, path.size(), path.empty() ? -1 : path[0].first, path.empty() ? -1 : path[0].second, withdrawn,
          g.stance[id].reaction_used);
    }
    if (late && !withdrawn && !g.stance[id].reaction_used && !g.stance[id].prone) {
      StartReaction(id, cur, true);  // one cell out: the engine's RANGE_FUDGE lets it swing from there
      return;
    }
  }
}

// One tick of a reaction in progress; true while the turn waits for it.
bool ReactionTick(uint32_t dt) {
  if (!g.aoo.Active()) return false;
  if (g.net.aoo_wait) return WaitReaction();
  engine::SpriteInfo r;
  const bool alive = engine::GetSprite(g.aoo.reactor, &r) && r.alive;
  if (alive && r.has_path) engine::DropPath(g.aoo.reactor);  // out of reach now: no chase
  // Reach with the engine's RANGE_FUDGE (engaged, or caught a cell late): SetCurrAction clears it as the Attack starts.
  if (alive && g.aoo_fudge && !g.aoo.swung) engine::KeepAttackRound(g.aoo.reactor);
  const bool swung = g.aoo_swing;
  g.aoo_swing = false;
  if (g.aoo_trace_react > 0 && alive) {
    --g.aoo_trace_react;
    engine::SpriteInfo m;
    engine::GetSprite(g.aoo.mover, &m);
    Log("tbc: aoo react %X: action %u path %d seq %d round %d fudge %d, mover at %d,%d d2 %d reach %d", static_cast<unsigned>(g.aoo.reactor),
        r.action, r.has_path ? 1 : 0, engine::SpriteSequence(g.aoo.reactor), engine::AttackRoundPos(g.aoo.reactor),
        engine::InAttackRound(g.aoo.reactor) ? 1 : 0, m.x, m.y, CellDist2(r.x, r.y, m.x, m.y),
        ReachCells(kMeleeRangeField, PersonalSpace(g.aoo.reactor), PersonalSpace(g.aoo.mover)));
  }
  if (alive && !g.aoo.Feed(dt, swung)) return true;
  engine::ClearAI(g.aoo.reactor);
  engine::DropPath(g.aoo.reactor);
  if (g.aoo_stash.held && engine::RestoreQueue(&g.aoo_stash))
    CLog("QUEUE", Name(g.aoo.reactor) + " gets its queue back after the attack of opportunity");
  if (g.aoo.swung) ++g.ms.aoo_swung;
  if (!g.aoo.swung)
    Log("tbc: %s: no attack of opportunity swing (action %u, path %d, state %llX)", Who(g.aoo.reactor).c_str(), alive ? r.action : 0,
        alive && r.has_path ? 1 : 0, static_cast<long long>(engine::SpriteState(g.aoo.reactor)));
  g.aoo_did_swing = g.aoo.swung;
  CLog("AOO", Name(g.aoo.reactor) + (g.aoo.swung ? " swung; " : " could not swing; ") + Name(g.aoo.mover) + " walks on");
  g.aoo = Reaction{};
  return false;
}

// A walker with a path that gets nowhere (walk_watch.h): why, in the log (its next step, who stands there, the
// bump flags and search-map bytes the engine's blocked-step code reads).
WalkWatch& g_walk_watch = g.walk_watch;  // of the turn at hand
int g_walk_stuck_reports = 0;
std::string WalkProbeText(int32_t id) {
  engine::WalkProbe w;
  if (!engine::GetWalkProbe(id, &w)) return "-";
  char b[96];
  const engine::CellCoster c = engine::CosterFor(id);
  std::snprintf(b, sizeof b, "bump %d back %d wait %d map %d ps %d terrain8 %d", w.bumpable, w.bump_back, w.wait, w.in_map,
                c.personal_space, c.terrain ? c.terrain[8] : -1);
  return b;
}
WalkStuck WatchWalk(int32_t cur, const engine::SpriteInfo& s, bool held = false) {
  const WalkStuck st = g_walk_watch.Feed(cur, s.x, s.y, s.has_path && !held);
  if (!st.now && g_walk_watch.Stuck() && st.ticks <= kWalkStuckTicks + 24) {
    // The ticks after the report, one line each: what the engine's blocked-step code does with it.
    const auto path = engine::PathPoints(cur);
    CLog("WALK", Name(cur) + " at " + std::to_string(s.x) + "," + std::to_string(s.y) + " seq " +
                     std::to_string(engine::SpriteSequence(cur)) + " " + WalkProbeText(cur) + ", " +
                     std::to_string(path.size()) + " path points" +
                     (path.empty() ? std::string() : " to " + std::to_string(path.back().first) + "," + std::to_string(path.back().second)));
  }
  if (!st.now) return st;
  ++g_walk_stuck_reports;
  const auto path = engine::PathPoints(cur);
  std::string pts;
  for (size_t i = 0; i < path.size() && i < 8; ++i)
    pts += std::to_string(path[i].first) + "," + std::to_string(path[i].second) + " ";
  // The cell of its next step: one cell toward its next path point.
  int nx = s.x, ny = s.y;
  if (!path.empty()) {
    const double dx = path[0].first - s.x, dy = path[0].second - s.y, len = std::sqrt(dx * dx + dy * dy);
    if (len > 1) nx = s.x + static_cast<int>(dx / len * 16), ny = s.y + static_cast<int>(dy / len * 12);
  }
  std::string around;
  for (const int32_t oid : g.in) {
    if (oid == cur) continue;
    engine::SpriteInfo t;
    if (!engine::GetSprite(oid, &t) || !t.alive || t.area != s.area) continue;
    if (std::abs(t.x - nx) > 80 || std::abs(t.y - ny) > 60) continue;
    around += " " + Name(oid) + " (" + WalkProbeText(oid) +
            ", byte " + std::to_string(engine::SearchMapByte(cur, t.x / 16, t.y / 12)) + " at " + std::to_string(t.x) +
            "," + std::to_string(t.y) + ")";
  }
  char b[256];
  std::snprintf(b, sizeof b, " stuck walking: %d ticks within %d px of %d,%d (%d px back and forth), action %s; own %s; "
                "next step %d,%d byte %d; path ",
                st.ticks, kWalkFreePx, st.at.x, st.at.y, st.wiggle_px, ActionName(s.action).c_str(), WalkProbeText(cur).c_str(),
                nx, ny, engine::SearchMapByte(cur, nx / 16, ny / 12));
  const std::string line = Name(cur) + b + pts + "| near:" + (around.empty() ? " nobody" : around);
  CLog("WALK", line);
  Log("tbc: %s", line.c_str());
  return st;
}

// [tbc] smart_paths: the engine's path is checked against the creatures standing in the fight (the live search map,
// where a standing, unpushable creature's cells are walls to this walker; a party walker's own search ignores the
// other party members, as it would bump them in real time); a path through one is walked round them instead
// (walk_watch.h Detour: our A* legs in the engine's pixel geometry, each an engine MoveToPoint, each planned from where
// the walker stands), and a spot nobody can reach becomes the reachable cell nearest to it. A stuck report (WatchWalk)
// does the same for whatever the check missed.
SmartWalkState& g_sw = g.smart_walk;  // of the turn at hand
int g_ways_laid = 0, g_ways_legs = 0;  // ways put into the engine's path, ways walked leg by leg (PSTF_SmartPath)
int g_smart_reroutes = 0, g_smart_endwalks = 0, g_smart_arrived = 0;  // probe PSTF_SmartPath

std::string Pts(const std::vector<Pt>& v) {
  std::string out;
  for (const Pt& p : v) out += std::to_string(p.x) + "," + std::to_string(p.y) + " ";
  return out;
}
size_t PathSig(const std::vector<std::pair<int, int>>& path) {
  return path.empty() ? 0
                      : path.size() * 1000003u + static_cast<size_t>(path.back().first) * 4099u + path.back().second +
                            static_cast<size_t>(path.front().first) * 31u + path.front().second;
}

// [tbc] attack_spots: can it hit that creature from the middle of a cell, with the weapon in its hand (reach and line of
// sight, without the cell of grace the engine gives it in an attack round)?
bool g_attack_spots = true;
int g_spots_chosen = 0, g_spots_early = 0;  // probe PSTF_AttackSpots
CellFn HitTest(int32_t cur, int32_t target);

// --- cranium rats ([tbc] rat_pass) --------------------------------------------------------------------------------
// The only creatures that walk over each other, in a turn-based fight and on the enemy's side: the other rats are out of
// the search map for a rat's path search, its steps and our planning (FootprintLift). Everyone else is a wall to a rat,
// and a rat is a wall to everyone else. No rat stops on another one: spots under a rat are never chosen (Covered), a way
// longer than its feet is cut before the rat it would end on (CutAtFeet), and one that is caught on a rat all the same
// gets off it first (StepOff).
bool g_rat_pass = true, g_rat_hook = false;
int g_rat_over = 0, g_rat_offs = 0, g_rat_stacked = 0;  // probe PSTF_RatPass
bool PassesRats(int32_t id) {
  if (!g.running || !g_rat_pass || !g_rat_hook || !g_smart_paths || !engine::IsCraniumRat(id)) return false;
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  return c && c->r.side == Side::Hostile;
}
std::vector<int32_t> OtherRats(int32_t id) {
  std::vector<int32_t> out;
  engine::SpriteInfo me, s;
  if (!engine::GetSprite(id, &me)) return out;
  for (int32_t o : g.in)
    if (o != id && PassesRats(o) && engine::GetSprite(o, &s) && s.alive && s.area == me.area) out.push_back(o);
  return out;
}
bool MateWalks(const Turn& t, const engine::SpriteInfo& s);
// The rats that stand (a swarm mate on its way is MatesLift's and MateSpots' business).
std::vector<int32_t> StandingRats(int32_t id) {
  std::vector<int32_t> out;
  if (!PassesRats(id)) return out;
  for (int32_t o : OtherRats(id)) {
    const auto walks = [&](const Turn& t) {
      engine::SpriteInfo s;
      return t.current == o && engine::GetSprite(o, &s) && MateWalks(t, s);
    };
    if (std::none_of(g.mates.begin(), g.mates.end(), walks)) out.push_back(o);
  }
  return out;
}
std::vector<Spot> SpotsOf(const std::vector<int32_t>& ids) {
  const Grid grid;
  std::vector<Spot> out;
  engine::SpriteInfo s;
  for (int32_t id : ids)
    if (engine::GetSprite(id, &s)) out.push_back({{s.x / grid.sx, s.y / grid.sy}, PersonalSpace(id)});
  return out;
}
bool OnRat(int32_t cur) {
  const Grid grid;
  engine::SpriteInfo s;
  return PassesRats(cur) && engine::GetSprite(cur, &s) &&
         Covered(SpotsOf(StandingRats(cur)), {s.x / grid.sx, s.y / grid.sy});
}

// The others of its swarm that are on their way: no walls, they will be gone (without this a mate crossing its path
// turned a walker round, and it ran back the way it came until its feet were spent). One that stands, is out of feet or
// is held by an attack of opportunity stays in the map.
bool MateWalks(const Turn& t, const engine::SpriteInfo& s) {
  if (!s.alive || t.hold_current || !t.econ.MoveLeft() || AooHolds(t.current)) return false;
  return s.has_path || t.smart_walk.detour.Active(t.current) || engine::PathPending(t.current);
}
// Takes them out of the search map while we plan; back in reverse order (a lift restores whole bytes).
class MatesLift {
 public:
  MatesLift() {
    for (const Turn& t : g.mates) {
      engine::SpriteInfo s;
      if (engine::GetSprite(t.current, &s) && MateWalks(t, s))
        lifts_.push_back(std::make_unique<engine::SearchMapLift>(t.current));
    }
  }
  ~MatesLift() {
    while (!lifts_.empty()) lifts_.pop_back();
  }
  MatesLift(const MatesLift&) = delete;
  MatesLift& operator=(const MatesLift&) = delete;

 private:
  std::vector<std::unique_ptr<engine::SearchMapLift>> lifts_;
};
// Where the walking ones will stop: the end of their way round, or of their path (an attack stops in reach of its target).
std::vector<Spot> MateSpots(int32_t area_of) {
  std::vector<Spot> out;
  const Grid grid;
  engine::SpriteInfo me;
  if (g.mates.empty() || !engine::GetSprite(area_of, &me)) return out;
  for (const Turn& t : g.mates) {
    engine::SpriteInfo s, f;
    if (!engine::GetSprite(t.current, &s) || s.area != me.area || !MateWalks(t, s)) continue;
    const int ps = PersonalSpace(t.current);
    Pt end{-1, -1};
    if (t.smart_walk.detour.Active(t.current)) {
      end = t.smart_walk.detour.Dest();
    } else {
      const auto path = engine::PathPoints(t.current);
      if (path.empty()) continue;
      end = {path.back().first, path.back().second};
      if (IsAttackAction(s.action) && s.target != -1 && engine::GetSprite(s.target, &f)) {
        std::vector<Pt> pts;
        for (const auto& q : path) pts.push_back({q.first, q.second});
        const CellFn hits = HitTest(t.current, s.target);
        const Pt in = FirstBlocked({s.x, s.y}, pts, grid.sx, grid.sy, [&](int x, int y) { return hits(x, y); },
                                   [](Pt) { return false; });
        if (in.x >= 0) end = in;
      }
    }
    out.push_back({{end.x / grid.sx, end.y / grid.sy}, ps});
  }
  return out;
}
// Which mates stand where: a change (one stopped) has the walk checked again.
size_t StandingSig() {
  size_t sig = 0;
  for (const Turn& t : g.mates) {
    engine::SpriteInfo s;
    if (engine::GetSprite(t.current, &s) && s.alive && !MateWalks(t, s))
      sig = sig * 1000003u + static_cast<size_t>(s.x) * 4099u + static_cast<size_t>(s.y) + 1;
  }
  return sig;
}

// The first point (px) along the walk (from its position through the engine path) whose cell a creature standing there
// closes to it: a footprint byte with 0x01/0x70 set (standing, unpushable; CSearchBitmap::AddObject) where the walker's
// own GetCost says impassable (its terrain[8] = 255). For an attack only up to 2 cells from its target (it stops in
// reach). {-1,-1}: free.
// With attack_spots the attack's stop is where it first hits from (an archer's is far from the target, a big target's
// own body no obstacle). `over`: a rat's leg, the standing rats are no walls.
Pt BlockedCell(int32_t cur, const engine::SpriteInfo& s, const std::vector<std::pair<int, int>>& path, int32_t target,
               Pt target_at, bool over = false) {
  const Grid grid;
  const engine::CellCoster coster = engine::CosterFor(cur);
  if (!coster.ok() || path.empty()) return {-1, -1};
  const MatesLift mates;
  const engine::FootprintLift rats(over ? StandingRats(cur) : std::vector<int32_t>{});
  const engine::SearchMapLift lift(cur);
  const Pt tc{target_at.x / grid.sx, target_at.y / grid.sy};
  const CellFn hits = target != -1 && g_attack_spots ? HitTest(cur, target) : CellFn{};
  const auto blocked = [&](int x, int y) {
    const int b = engine::SearchMapByte(cur, x, y);
    return b > 0 && (b & 0x71) && coster.Cost(x, y) >= kImpassable;
  };
  std::vector<Pt> pts;
  for (const auto& p : path) pts.push_back({p.first, p.second});
  return FirstBlocked(
      {s.x, s.y}, pts, grid.sx, grid.sy,
      blocked,
      [&](Pt c) {
        if (target == -1) return false;
        if (hits) return !blocked(c.x, c.y) && hits(c.x, c.y);
        return std::max(std::abs(c.x - tc.x), std::abs(c.y - tc.y)) <= 2;
      });
}
// The pre-walk check's view of an engine path (combat.log, once per new path): free, or the blocked point.
void LogPathCheck(int32_t cur, const engine::SpriteInfo& s, const std::vector<std::pair<int, int>>& path, Pt b) {
  std::string pts;
  for (size_t i = 0; i < path.size() && i < 4; ++i) pts += std::to_string(path[i].first) + "," + std::to_string(path[i].second) + " ";
  CLog("WALK", Name(cur) + " path check from " + std::to_string(s.x) + "," + std::to_string(s.y) + " via " + pts + "-> " +
                   (b.x < 0 ? std::string("free") : "blocked at " + std::to_string(b.x) + "," + std::to_string(b.y)) +
                   " (next cell byte " + std::to_string(path.empty() ? -1 : engine::SearchMapByte(cur, s.x / 16, s.y / 12)) + " own)");
}

void SmartOrder(int32_t cur, const std::string& order) {
  engine::ClearAI(cur);
  engine::EvalAs(cur, order);
  g_sw.ordered = true;
  if (!g.econ.party) engine::SetNoInterrupt(cur);  // its script must not replace the order with its waits
}
void SmartMove(int32_t cur, Pt to, bool same = false, bool cell = false) {
  g_sw.detour.Ordered(to, same, cell);
  if (engine::SpriteInfo s; engine::GetSprite(cur, &s)) {
    g.walk_log.Replanned({s.x, s.y});
    g_sw.cell_from = {s.x, s.y};
  }
  g_sw.leg_free = false;
  SmartOrder(cur, "MoveToPoint([" + std::to_string(to.x) + "." + std::to_string(to.y) + "])");
}

// "Attack(..)" on that creature: party slot or script name; "" = it can only be named as the nearest enemy.
std::string AttackOrderAt(int32_t target) {
  const int slot = PartySlot(target);
  const std::string name = engine::ScriptName(target);
  if (slot >= 0) return "Attack(Player" + std::to_string(slot + 1) + ")";
  if (!name.empty() && name != "None") return "Attack(\"" + name + "\")";
  return "";
}
// It can hit that creature from where it stands, with the weapon in its hand (AttackWant, CanFrom below).
bool HitsFromHere(int32_t cur, const engine::SpriteInfo& s, int32_t target);
constexpr int kNoPathTicks = 10;  // an attack out of reach, no path, no search running: this long, then we look for a way

// An AI whose walk to a foe is over (arrived, or nowhere to go): it attacks the one it wanted, else (that one is out
// of reach behind the crowd) the nearest foe it can hit from here. It has not swung yet (it only walked): its action is
// still there (as an attack that only walked, economy.h). `stuck`: no more walking, only a foe in reach will do.
void SmartReattack(int32_t cur, bool stuck) {
  engine::SpriteInfo s, t;
  if (g_sw.target == -1 || !engine::GetSprite(cur, &s)) return;
  int32_t target = engine::GetSprite(g_sw.target, &t) && t.alive ? g_sw.target : -1;
  if (!g.econ.party && !g.confused && (target == -1 || !HitsFromHere(cur, s, target))) {  // the confused: whom the die gave them
    int best = -1;
    for (int32_t id : g.in) {
      engine::SpriteInfo o;
      if (id == cur || !Foes(id, cur) || !HitsFromHere(cur, s, id) || !engine::GetSprite(id, &o)) continue;
      if (!NudgeTargetSeen(engine::SpriteState(id), engine::DerivedStat(cur, 81), engine::DerivedStat(cur, 118), g.nudge_sees)) continue;
      const int d = CellDist2(s.x, s.y, o.x, o.y);
      if (best < 0 || d < best) best = d, target = id;
    }
    if (best < 0 && stuck) return;
  }
  if (target == -1 || (stuck && !HitsFromHere(cur, s, target))) return;
  if (!g.econ.GiveBackWalk()) {
    if (g.econ.swings == 0) {
      engine::ClearAI(cur);
      CLog("WALK", Name(cur) + " is there, but its action is used (" + (g.econ.walk_only ? "it ran" : ActionName(g.econ.act_action)) + "): no attack");
    }
    return;
  }
  // At that very creature, as a click: a script name is shared by a whole pack ("Cran_Rat"), and the engine took the first
  // one in its list, across the map (the player's odd_orders.log, 2026-12-30).
  engine::ClearAI(cur);
  std::string order = "Attack at " + Name(target);
  if (!engine::OrderAt(cur, "Attack(NearestEnemyOf(Myself))", target)) {
    order = AttackOrderAt(target);
    if (order.empty()) order = "Attack(NearestEnemyOf(Myself))";
    engine::EvalAs(cur, order);
  }
  if (!g.econ.party || (g.auto_party && g.smart_party && PartySlot(cur) >= 0)) engine::SetNoInterrupt(cur);
  g_sw.ordered = true;
  Log("tbc: %s: %s: %s", Who(cur).c_str(), stuck ? "no way on, attacks from here" : "round the crowd, attacks again", order.c_str());
  CLog("WALK", Name(cur) + (stuck ? " no way on, attacks from here: " : " round the crowd: ") + order);
}

// On another rat where its walk ends: the nearest cell no one holds, past its feet if need be. True: it is on its way.
bool StepOff(int32_t cur) {
  engine::SpriteInfo s;
  if (g_sw.off || !OnRat(cur) || !engine::GetSprite(cur, &s)) return false;
  const Grid grid;
  const engine::CellCoster coster = engine::CosterFor(cur);
  if (!coster.ok()) return false;
  const std::vector<int32_t> ids = StandingRats(cur);
  const std::vector<Spot> stood = SpotsOf(ids), spots = MateSpots(cur);
  const MatesLift mates;
  const engine::FootprintLift rats(ids);
  const engine::SearchMapLift lift(cur);
  SpotQuery q;
  q.start = {s.x / grid.sx, s.y / grid.sy};
  q.cost = [&](int x, int y) { return coster.Cost(x, y); };
  q.width = coster.width, q.height = coster.height, q.max_expand = 2000;
  q.can = [&](int x, int y) { return !Covered(stood, {x, y}) && !SpotTaken(spots, {x, y}, coster.personal_space); };
  const AttackSpot a = ChooseAttackSpot(q);
  if (!a.ok) return false;
  const Pt to{a.cell.x * grid.sx + grid.sx / 2, a.cell.y * grid.sy + grid.sy / 2};
  const std::vector<Pt> legs = WalkLegs({s.x, s.y}, a.cells, to, q.cost, grid.sx, grid.sy);
  if (legs.empty()) return false;
  ++g_rat_offs;
  CLog("WALK", Name(cur) + " stands on another rat at " + std::to_string(s.x) + "," + std::to_string(s.y) +
                   ": gets off it, to " + std::to_string(to.x) + "," + std::to_string(to.y));
  engine::DropPath(cur);
  engine::DropSearch(cur);
  g_sw.off = true, g_sw.cut = false, g_sw.grace = 0, g_sw.goal = to;
  g_sw.detour.Start(cur, to);
  SmartMove(cur, legs[0]);
  return true;
}

void SmartEndWalk(int32_t cur, const std::string& why) {
  if (StepOff(cur)) return;
  engine::ClearAI(cur);
  engine::DropPath(cur);
  engine::DropSearch(cur);
  g_sw.gave_up = true;
  g_sw.detour.Cancel();
  ++g_smart_endwalks;
  if (!g.econ.party) g.econ.move_ft = 0;  // an AI does not try the same walk again and again
  Log("tbc: %s: the walk ends where it stands (%s)", Who(cur).c_str(), why.c_str());
  CLog("WALK", Name(cur) + " walk ends where it stands: " + why);
  if (!g.econ.party) SmartReattack(cur, true);
}

// Cost of a cell for the re-route (the walker lifted): the engine's search cost (path_preview.h; creatures that cannot
// be pushed are walls); a cell next to the walker only when the pixel line from where it stands gets there (from a cell
// edge, the first step west is already the next column).
CostFn SmartCost(const engine::CellCoster& coster, Pt from_px) {
  const Grid grid;
  const Pt start{from_px.x / grid.sx, from_px.y / grid.sy};
  return [coster, from_px, start, grid](int x, int y) {
    const int c = coster.SearchCost(x, y);
    if (c >= kImpassable || std::max(std::abs(x - start.x), std::abs(y - start.y)) != 1) return c;
    auto plain = [&coster](int cx, int cy) { return coster.Cost(cx, cy); };
    return PixelLineFree(from_px, {x * grid.sx + grid.sx / 2, y * grid.sy + grid.sy / 2}, plain, grid.sx, grid.sy)
               ? c
               : kImpassable;
  };
}

// Legs from where it stands to `goal` (an attack: its target's side): the goal itself when a way round exists, else
// the reachable cell nearest to it (*dest). Empty: nowhere nearer.
std::vector<Pt> SmartLegs(int32_t cur, Pt from, Pt goal, bool to_target, bool one_cell, Pt* dest) {
  const Grid grid;
  const engine::CellCoster coster = engine::CosterFor(cur);
  *dest = goal;
  if (!coster.ok()) return {};
  const Pt start{from.x / grid.sx, from.y / grid.sy}, goal_cell{goal.x / grid.sx, goal.y / grid.sy};
  const std::vector<Spot> spots = MateSpots(cur);
  const MatesLift mates;                  // a swarm's walking mates are no walls, but where they will stop is taken
  const std::vector<int32_t> rat_ids = StandingRats(cur);  // empty for all but cranium rats
  const std::vector<Spot> stood = SpotsOf(rat_ids);
  const engine::FootprintLift rats(rat_ids);
  const engine::SearchMapLift lift(cur);  // only the OTHER creatures block
  const CellFn taken = [&](int x, int y) {
    return SpotTaken(spots, {x, y}, coster.personal_space) || Covered(stood, {x, y});
  };
  const CostFn cost = SmartCost(coster, from);
  int min_cost = kImpassable;
  for (int i = 0; i < 16; ++i)
    if (coster.terrain[i] > 0 && coster.terrain[i] < min_cost) min_cost = coster.terrain[i];
  if (min_cost >= kImpassable) min_cost = 1;
  std::vector<Pt> cells;
  if (to_target && g_attack_spots && g_sw.target != -1) {
    SpotQuery q;
    q.start = start, q.cost = cost, q.min_cost = min_cost, q.width = coster.width, q.height = coster.height;
    q.can = HitTest(cur, g_sw.target), q.taken = taken;
    // Those on its side round the target, and where its mates will stop.
    std::vector<Spot> allies = spots;
    struct Reactor {
      Pt at;
      int reach;
    };
    std::vector<Reactor> reactors;
    engine::SpriteInfo me, o;
    const bool swings = g.opportunity && g.maneuvers && !g.stance[cur].withdrawn && engine::GetSprite(cur, &me);
    for (int32_t id : g.in) {
      if (id == cur || id == g_sw.target || !engine::GetSprite(id, &o) || !o.alive) continue;
      if (!Foes(id, cur) && CellDist({o.x / grid.sx, o.y / grid.sy}, goal_cell) <= 80)
        allies.push_back({{o.x / grid.sx, o.y / grid.sy}, PersonalSpace(id)});
    }
    if (swings)
      for (int32_t id : g.in)
        if (MayReact(id, cur, me, &o))
          reactors.push_back({{o.x, o.y}, ReachCells(kMeleeRangeField, PersonalSpace(id), coster.personal_space)});
    q.extra = [&](Pt c) { return GapCost(allies, c, coster.personal_space); };
    q.leaves = [&](Pt a, Pt b) {
      int n = 0;
      for (const Reactor& r : reactors)
        n += InReach(r.at.x, r.at.y, a.x * grid.sx, a.y * grid.sy, r.reach) &&
             !InReach(r.at.x, r.at.y, b.x * grid.sx, b.y * grid.sy, r.reach);
      return n;
    };
    AttackSpot a = ChooseAttackSpot(q);
    if (!a.ok && !g.econ.party && !g.confused) {
      // Everything round its target is taken: an AI goes for another foe it can get at this turn (SmartReattack does the
      // same for one it can hit from where it stands).
      std::vector<std::pair<int32_t, CellFn>> others;
      for (int32_t id : g.in)
        if (id != cur && id != g_sw.target && Foes(id, cur) && engine::GetSprite(id, &o) && o.alive &&
            NudgeTargetSeen(engine::SpriteState(id), engine::DerivedStat(cur, 81), engine::DerivedStat(cur, 118), g.nudge_sees))
          others.emplace_back(id, HitTest(cur, id));
      const auto whom = [&](int x, int y) {
        for (const auto& f : others)
          if (f.second(x, y)) return f.first;
        return -1;
      };
      q.can = [&](int x, int y) { return whom(x, y) != -1; };
      if (!others.empty()) a = ChooseAttackSpot(q);
      if (a.ok) {
        double ft = 0;
        for (size_t i = 1; i < a.cells.size(); ++i)
          ft += FeetBetween(a.cells[i - 1].x * grid.sx, a.cells[i - 1].y * grid.sy, a.cells[i].x * grid.sx, a.cells[i].y * grid.sy);
        a.ok = ft <= g.econ.move_ft - 1.0;
      }
      if (a.ok) {
        const int32_t foe = whom(a.cell.x, a.cell.y);
        CLog("WALK", Name(cur) + " no free spot round " + Name(g_sw.target) + ": goes for " + Name(foe));
        g_sw.target = foe;
        if (engine::GetSprite(foe, &o)) g_sw.goal = {o.x, o.y};
      }
    }
    if (a.ok) {
      ++g_spots_chosen;
      cells = std::move(a.cells);
      *dest = {a.cell.x * grid.sx + grid.sx / 2, a.cell.y * grid.sy + grid.sy / 2};
      CLog("WALK", Name(cur) + " attack spot " + std::to_string(dest->x) + "," + std::to_string(dest->y) + " for " +
                       Name(g_sw.target) + " (" + std::to_string(cells.size() - 1) + " cells away, " +
                       std::to_string(a.expanded) + " looked at)");
    }
  }
  if (!to_target && cost(goal_cell.x, goal_cell.y) < kImpassable && !Covered(stood, goal_cell))
    cells = FindCellPath(start, goal_cell, cost, 30000, coster.width, coster.height, min_cost, nullptr, false, true);
  if (cells.size() < 2) {
    const Pt near_cell = NearestReachable(start, goal_cell, cost, 20000, coster.width, coster.height, taken, true);
    if (CellDist(near_cell, goal_cell) >= CellDist(start, goal_cell) - 10 && !(to_target && near_cell.x != start.x))
      return {};
    if (near_cell.x == start.x && near_cell.y == start.y) return {};
    *dest = {near_cell.x * grid.sx + grid.sx / 2, near_cell.y * grid.sy + grid.sy / 2};
    cells = FindCellPath(start, near_cell, cost, 30000, coster.width, coster.height, min_cost, nullptr, false, true);
  }
  if (cells.size() < 2) return {};
  if (!stood.empty() && !g_sw.off) {
    const size_t whole = cells.size();
    g_sw.whole_ft = 0;
    for (size_t i = 1; i < whole; ++i)
      g_sw.whole_ft += FeetBetween(cells[i - 1].x * grid.sx, cells[i - 1].y * grid.sy, cells[i].x * grid.sx, cells[i].y * grid.sy);
    cells = CutAtFeet(cells, g.econ.move_ft - 1.0, [&](int x, int y) { return !taken(x, y); }, grid.sx, grid.sy);
    if (cells.size() < 2) return {};
    const int over = static_cast<int>(std::count_if(cells.begin() + 1, cells.end(), [&](Pt c) { return Covered(stood, c); }));
    if (cells.size() < whole) {
      g_sw.cut = true;
      *dest = {cells.back().x * grid.sx + grid.sx / 2, cells.back().y * grid.sy + grid.sy / 2};
    }
    if (over) {
      ++g_rat_over;
      CLog("WALK", Name(cur) + " goes over other rats (" + std::to_string(over) + " cells)" +
                       (g_sw.cut ? ", cut where its feet end: " + std::to_string(dest->x) + "," + std::to_string(dest->y) : ""));
    }
  }
  if (one_cell) return {{cells[1].x * grid.sx + grid.sx / 2, cells[1].y * grid.sy + grid.sy / 2}};
  auto plain = [&coster](int x, int y) { return coster.Cost(x, y); };
  std::vector<Pt> legs = WalkLegs(from, cells, *dest, plain, grid.sx, grid.sy);
  if (!legs.empty()) {
    // What the planner saw on its first leg (walker lifted): cell, occupancy byte, cost.
    std::string seen = "cells " + Pts(std::vector<Pt>(cells.begin(), cells.begin() + std::min<size_t>(cells.size(), 6))) + "| leg 1:";
    Pt last{-1, -1};
    const int n = std::max(1, std::max(std::abs(legs[0].x - from.x), std::abs(legs[0].y - from.y)) / 2);
    for (int i = 1; i <= n; ++i) {
      const Pt c{(from.x + (legs[0].x - from.x) * i / n) / grid.sx, (from.y + (legs[0].y - from.y) * i / n) / grid.sy};
      if (c.x == last.x && c.y == last.y) continue;
      last = c;
      seen += " " + std::to_string(c.x) + "," + std::to_string(c.y) + "=" + std::to_string(engine::SearchMapByte(cur, c.x, c.y)) +
              "/" + std::to_string(coster.Cost(c.x, c.y));
    }
    engine::WalkProbe w;
    engine::GetWalkProbe(cur, &w);
    CLog("WALK", Name(cur) + " plan from " + std::to_string(from.x) + "," + std::to_string(from.y) + " (own bump " +
                     std::to_string(w.bumpable) + "): " + seen);
  }
  return legs;
}

// The next leg of a walk under way: to the spot it chose, while that is free and can be reached; a mate has stopped there
// meanwhile: the best spot that is left round its goal (the target may have moved too).
std::vector<Pt> SmartNextLegs(int32_t cur, Pt from, bool one_cell) {
  const Pt was = g_sw.detour.Dest();
  Pt dest;
  std::vector<Pt> legs = SmartLegs(cur, from, was, false, one_cell, &dest);
  if (!legs.empty() && dest.x == was.x && dest.y == was.y) return legs;
  engine::SpriteInfo t;
  const bool to_target = g_sw.target != -1 && !g_sw.up && !g_sw.off;
  if (to_target && engine::GetSprite(g_sw.target, &t) && t.alive) g_sw.goal = {t.x, t.y};
  legs = SmartLegs(cur, from, g_sw.goal, to_target, one_cell, &dest);
  if (legs.empty()) return legs;
  g_sw.detour.Retarget(dest);
  CLog("WALK", Name(cur) + " its spot " + std::to_string(was.x) + "," + std::to_string(was.y) + " is taken: goes to " +
                   std::to_string(dest.x) + "," + std::to_string(dest.y));
  return legs;
}

// MoveToObject and its kin at a foe, with nothing queued behind it: many scripts walk up first and pick their Attack on
// the next pass (the Starved Dogs). Our legs replace that action, so it counts as the walk of an attack: the foe at its
// path's end. -1: some other walk.
int32_t ChasedFoe(int32_t cur, const engine::SpriteInfo& s, Pt end) {
  if (g.econ.party || !(s.action == 22 || s.action == 180 || s.action == 208 || s.action == 396 || s.action == 397)) return -1;
  const std::vector<uint16_t> q = engine::ActionQueue(cur);
  if (g_stay_in_fight ? !WalksToAttack(q.data(), static_cast<int>(q.size()))
                      : std::any_of(q.begin() + std::min<size_t>(1, q.size()), q.end(), [](uint16_t a) { return a != 0; }))
    return -1;
  for (int32_t id : g.in) {
    engine::SpriteInfo t;
    if (id == cur || !Foes(id, cur) || !engine::GetSprite(id, &t) || !t.alive || t.area != s.area) continue;
    if (std::abs(t.x - end.x) <= 32 && std::abs(t.y - end.y) <= 24) return id;
  }
  return -1;
}

// How far its engine path goes before the first creature in it (LastFree; walking mates are no walls).
Pt StraightUp(int32_t cur, const engine::SpriteInfo& s, const std::vector<std::pair<int, int>>& path) {
  const Grid grid;
  const engine::CellCoster coster = engine::CosterFor(cur);
  if (!coster.ok()) return {-1, -1};
  std::vector<Pt> pts;
  for (const auto& p : path) pts.push_back({p.first, p.second});
  const std::vector<Spot> spots = MateSpots(cur);
  const MatesLift mates;
  const std::vector<int32_t> rat_ids = StandingRats(cur);
  const std::vector<Spot> stood = SpotsOf(rat_ids);
  const engine::FootprintLift rats(rat_ids);
  const engine::SearchMapLift lift(cur);
  return LastFree({s.x, s.y}, pts, grid.sx, grid.sy, [&](int x, int y) { return coster.Cost(x, y) >= kImpassable; },
                  [&](int x, int y) {
                    return SpotTaken(spots, {x, y}, coster.personal_space) || Covered(stood, {x, y});
                  });
}

bool SmartParty(int32_t id);
// An AI about to set off on a way of `ft` feet round the crowd: does it run? Only before its first steps.
bool RunsBeforeWalk(int32_t cur, double ft, double up_ft) {
  if (!g.maneuvers || g.econ.party || SmartParty(cur) || g.confused || EngineDrivesAi(engine::SpriteState(cur))) return false;
  if (!MayStillRun(g.econ.walked_ft) || g.stance[cur].ran || !RunsRoundCrowd(ft, g.econ.move_ft, g.econ.max_ft, up_ft))
    return false;
  if (!ActionFree(g.econ) && !g.econ.GiveBackWalk()) return false;  // its attack that has not swung is no action yet
  char b[96];
  std::snprintf(b, sizeof b, " runs from the start: %.1f ft to go round the crowd, %.1f left", ft, g.econ.move_ft);
  if (!UseManeuver(cur, AiMove::Run)) return false;
  g.ai_moved = true;
  g.econ.defer_act = false;
  ++g.ms.ai_moves;
  CLog("AI", Name(cur) + b);
  return true;
}

// Plans the walk round the creatures and starts it; why = what was wrong with the engine's path.
// The way goes into the engine's path (engine::LayPath): one walk, no new search and no stop at its corners. Not when the
// point it is walking to is off that way already, not in a multiplayer game (the other PCs were sent the engine's path).
bool g_follow_line = true;  // probe PSTF_SmartPath(-1, 0): off = the engine's own way, round somebody leg by leg (the A/B)
bool LayWay(int32_t cur, const engine::SpriteInfo& s, std::vector<Pt> legs) {
  if (!g_follow_line || !s.has_path || net::Online() || !engine::ReachAvailable()) return false;
  const auto ahead = engine::PathPoints(cur, true);
  std::vector<Pt> way{{s.x, s.y}};
  way.insert(way.end(), legs.begin(), legs.end());
  if (ahead.empty() || FeetFromWay(way, {ahead[0].first, ahead[0].second}) > 1.5) return false;
  // It first gets to that point; from there the first piece may clip somebody the way was planned round.
  std::vector<std::pair<int, int>> pts;
  const auto free = [&] {
    pts.assign(1, ahead[0]);
    for (const Pt& p : legs) pts.emplace_back(p.x, p.y);
    return BlockedCell(cur, s, pts, -1, {0, 0}).x < 0;
  };
  if (!free()) {
    Pt dest;
    const Pt end = legs.back();
    legs = SmartLegs(cur, {ahead[0].first, ahead[0].second}, end, false, false, &dest);
    if (legs.empty() || dest.x != end.x || dest.y != end.y || !free()) return false;
  }
  pts.erase(pts.begin());
  if (!engine::LayPath(cur, pts)) return false;
  engine::DropSearch(cur);  // the engine plans a long walk in parts: the next one would lead on from its own way
  ++g_ways_laid;
  g.walk_log.Replanned({s.x, s.y});
  CLog("WALK", Name(cur) + " way laid into its path: " + Pts(legs));
  return true;
}

// The player saw a line and clicked: the walk goes along that line, not along the way the engine's own search prefers (it
// may pass the other side of somebody). True: it is on its way along the line.
constexpr double kFollowFt = 1.0;
bool FollowShown(int32_t cur, const engine::SpriteInfo& s, const std::vector<std::pair<int, int>>& path) {
  const OrderWatch& w = g.order_watch;
  if (!g_follow_line || !g.econ.party || !w.On() || g_sw.followed == g.clicks || NowTick() - g.click_tick < 2) return false;
  const ClickedOrder& o = w.Order();
  if (!o.shown || o.far || o.line.empty() || OrderKindOf(s.action) != o.kind) return false;
  if (o.kind != OrderKind::Move && (o.kind != OrderKind::Attack || s.target != o.target)) return false;
  double off = 0;
  for (const auto& p : path) off = std::max(off, FeetOffLine(o, {p.first, p.second}));
  if (off <= kFollowFt) return false;
  g_sw.followed = g.clicks;
  CLog("WALK", Name(cur) + " the engine's way leaves the line shown by " + std::to_string(static_cast<int>(off + 0.5)) +
                   " ft: follows the line, " + Pts(o.line));
  std::vector<Pt> line = o.line;
  if (o.kind == OrderKind::Move) {
    // The order's own point may be in the cell beside the line's end (a click on the border of two): ending there, the
    // engine would add a walk of one cell.
    Pt to;
    engine::OrderedPoint(cur, &to.x, &to.y);
    if (FeetBetween(to.x, to.y, line.back().x, line.back().y) <= 2.0) line.back() = to;
  }
  if (LayWay(cur, s, line)) return true;
  ++g_ways_legs;
  g_sw.action = s.action;
  g_sw.target = o.kind == OrderKind::Attack ? o.target : -1;
  g_sw.goal = o.kind == OrderKind::Attack ? o.at : line.back();
  g_sw.short_legs = g_sw.cut = g_sw.off = g_sw.up = false;
  g_sw.follow.assign(line.begin() + 1, line.end());
  g_sw.detour.Start(cur, line.back());
  SmartMove(cur, line[0]);
  return true;
}

void SmartReroute(int32_t cur, const engine::SpriteInfo& s, const std::vector<std::pair<int, int>>& path,
                  const std::string& why) {
  g_sw.action = s.action;
  g_sw.target = -1;
  g_sw.short_legs = false;
  g_sw.cut = g_sw.off = false;
  g_sw.follow.clear();
  if (!IsAttackAction(s.action) && !IsMoveAction(s.action)) {
    // Our legs replace its action with MoveToPoint and only an attack is ordered again at their end: anything else
    // (a touch spell's walk to its target, S187: Grace walked round the crowd and stood there, the cast gone) keeps
    // the engine's own path, as in real time. (A cast on its way has no spell resref yet to order it again by.)
    Log("tbc: %s: %s; keeps the engine's path (action %u is not ordered again after a detour)", Who(cur).c_str(),
        why.c_str(), s.action);
    CLog("WALK", Name(cur) + " " + why + "; keeps the engine's path: action " + std::to_string(s.action) +
                     " is not ordered again after a detour");
    g_sw.gave_up = true;
    return;
  }
  Pt goal{path.empty() ? s.x : path.back().first, path.empty() ? s.y : path.back().second};
  engine::SpriteInfo t;
  if (IsAttackAction(s.action) && s.target != -1 && s.target != cur && engine::GetSprite(s.target, &t) && t.alive &&
      t.area == s.area) {
    g_sw.target = s.target;
    goal = {t.x, t.y};
  } else if (const int32_t foe = path.empty() ? -1 : ChasedFoe(cur, s, goal); foe != -1 && engine::GetSprite(foe, &t)) {
    g_sw.target = foe;
    goal = {t.x, t.y};
  }
  g_sw.goal = goal;
  if (++g_sw.reroutes > 3) return SmartEndWalk(cur, why + "; re-routed 3 times this turn already");
  Pt dest;
  std::vector<Pt> legs = SmartLegs(cur, {s.x, s.y}, goal, g_sw.target != -1, false, &dest);
  if (legs.empty())
    return SmartEndWalk(cur, why + "; no cell nearer to " + std::to_string(goal.x) + "," + std::to_string(goal.y) +
                                 " it can reach");
  if (!g.econ.party && g_sw.target != -1) {
    const auto length = [&s](const std::vector<Pt>& way) {
      double ft = 0;
      Pt at{s.x, s.y};
      for (const Pt& l : way) ft += FeetBetween(at.x, at.y, l.x, l.y), at = l;
      return ft;
    };
    double round_ft = length(legs);
    const Pt up = path.empty() ? Pt{-1, -1} : StraightUp(cur, s, path);
    const double up_ft = up.x < 0 ? 0 : FeetBetween(s.x, s.y, up.x, up.y);
    // A way cut where its feet end (rats) is longer than its legs.
    if (RunsBeforeWalk(cur, g_sw.cut ? g_sw.whole_ft : round_ft, up_ft)) {
      if (g_sw.cut) {
        g_sw.cut = false;
        std::vector<Pt> farther = SmartLegs(cur, {s.x, s.y}, g_sw.goal, true, false, &dest);
        if (farther.empty()) return SmartEndWalk(cur, why + "; no way left after the run");
        legs = std::move(farther);
        round_ft = length(legs);
      }
    }
    CrowdWalk w = CrowdWalkFor(round_ft, g.econ.move_ft, g.econ.max_ft, up_ft);
    if (w != CrowdWalk::Round || round_ft > g.econ.move_ft)
      if (g_sw.up) w = CrowdWalk::Wait;  // up to it and back round it in one turn is the running about we avoid
    char b[160];
    std::snprintf(b, sizeof b, "%.1f ft round the crowd, %.1f left, %.1f straight up to it", round_ft, g.econ.move_ft, up_ft);
    if (w == CrowdWalk::Wait) return SmartEndWalk(cur, why + "; " + b + ": waits behind it");
    if (w == CrowdWalk::Up) {
      const std::vector<Pt> straight = SmartLegs(cur, {s.x, s.y}, up, false, false, &dest);
      if (!straight.empty()) {
        CLog("WALK", Name(cur) + " " + why + "; " + b + ": walks up to it, " + Pts(straight));
        ++g_smart_reroutes;
        g_sw.goal = up;
        g_sw.up = true;
        g_sw.detour.Start(cur, dest);
        return SmartMove(cur, straight[0]);
      }
    }
  }
  ++g_smart_reroutes;
  const char* kind = dest.x == goal.x && dest.y == goal.y ? "walks round" : "goes as near as it can";
  Log("tbc: %s: %s; %s to %d,%d (goal %d,%d), legs: %s", Who(cur).c_str(), why.c_str(), kind, dest.x, dest.y, goal.x,
      goal.y, Pts(legs).c_str());
  CLog("WALK", Name(cur) + " " + why + "; " + kind + " to " + std::to_string(dest.x) + "," + std::to_string(dest.y) +
                   ", legs " + Pts(legs));
  // Its order stays as it is and the way goes into the path it walks: no stop at the corners. Not for a way that ends
  // short, or an attack that now goes for somebody else.
  const bool same_order = g_sw.target != -1 ? IsAttackAction(s.action) && s.target == g_sw.target
                                             : IsMoveAction(s.action) && dest.x == goal.x && dest.y == goal.y;
  if (same_order && !g_sw.cut && LayWay(cur, s, legs)) return;
  ++g_ways_legs;
  g_sw.detour.Start(cur, dest);
  SmartMove(cur, legs[0]);
}

void SmartWalk(int32_t cur, const engine::SpriteInfo& s) {
  // Held on purpose (an attack of opportunity swings at it, the economy holds its walk): standing is no sign of a
  // block; the watch starts again when it walks.
  const bool held = AooHolds(cur) || g.hold_current;
  const WalkStuck stuck = WatchWalk(cur, s, held);
  if (!g_smart_paths) return;
  if (g_sw.id != cur) {
    g_sw = SmartWalkState{};
    g_sw.id = cur;
  }
  if (g_sw.detour.Active(cur)) {
    if (stuck.now) return SmartEndWalk(cur, "stuck on its way round as well");
    // In reach already (a leg may pass a spot as good as the one it chose, or the weapon reaches farther): it stops there.
    const bool to_spot = g_attack_spots && g_sw.target != -1 && !g_sw.up && !g_sw.off;
    if (to_spot && !OnRat(cur)) {
      const Grid grid;
      const Pt at{s.x / grid.sx, s.y / grid.sy};
      if (HitTest(cur, g_sw.target)(at.x, at.y) && !SpotTaken(MateSpots(cur), at, PersonalSpace(cur))) {
        ++g_smart_arrived, ++g_spots_early;
        g_sw.detour.Cancel();
        engine::DropPath(cur);
        engine::DropSearch(cur);
        Log("tbc: %s: got round at %d,%d (%d legs), in reach", Who(cur).c_str(), s.x, s.y, g_sw.detour.Legs());
        CLog("WALK", Name(cur) + " got round at " + std::to_string(s.x) + "," + std::to_string(s.y) + " in " +
                         std::to_string(g_sw.detour.Legs()) + " legs: in reach");
        return SmartReattack(cur, false);
      }
    }
    if (s.has_path) {
      // The engine's path for this leg: its search may still cut through someone (a party walker's ignores the
      // party); then the leg is one cell, which it cannot cut.
      const auto path = engine::PathPoints(cur);
      const size_t sig = PathSig(path) ^ (StandingSig() * 31u);
      if (sig != g_sw.checked) {
        g_sw.checked = sig;
        const Pt b = BlockedCell(cur, s, path, -1, {0, 0}, true);
        if (b.x < 0) {
          g_sw.leg_free = true;
        } else if (g_sw.leg_free && !g.mates.empty()) {
          // It was free when the leg began: a mate has stopped in it. A new leg from here.
          const auto legs = SmartNextLegs(cur, {s.x, s.y}, false);
          if (legs.empty()) return SmartEndWalk(cur, "a mate stopped in its way and there is no other");
          CLog("WALK", Name(cur) + " a mate stopped in its way at " + std::to_string(b.x) + "," + std::to_string(b.y));
          SmartMove(cur, legs[0]);
          return;
        } else if (LayWay(cur, s, {g_sw.detour.LegEnd()})) {
          // Our own way to the end of this leg goes into the engine's path: it walks on without a stop.
          CLog("WALK", Name(cur) + " leg path runs through a creature at " + std::to_string(b.x) + "," +
                           std::to_string(b.y) + ": our way laid into it");
        } else {
          const auto one = SmartNextLegs(cur, {s.x, s.y}, true);
          if (one.empty()) return SmartEndWalk(cur, "its leg runs through a creature and no cell beside it is free");
          g_sw.short_legs = true;
          g_sw.block = b;
          CLog("WALK", Name(cur) + " leg path runs through a creature at " + std::to_string(b.x) + "," +
                           std::to_string(b.y) + ": one cell, to " + std::to_string(one[0].x) + "," + std::to_string(one[0].y));
          SmartMove(cur, one[0], true, true);
        }
      }
    }
    const DetourStep st = g_sw.detour.Tick(cur, {s.x, s.y}, s.has_path, to_spot || PassesRats(cur));
    if (st.kind == DetourKind::NeedLeg) {
      const bool same = !Detour::Near({s.x, s.y}, g_sw.detour.LegEnd());
      if (!same && !g_sw.short_legs && !g_sw.follow.empty()) {  // the next corner of the line shown
        const Pt next = g_sw.follow.front();
        g_sw.follow.erase(g_sw.follow.begin());
        SmartMove(cur, next);
        return;
      }
      g_sw.follow.clear();
      if (g_sw.short_legs && PastBlock(g_sw.cell_from, {s.x, s.y}, g_sw.block)) g_sw.short_legs = false;
      const auto legs = SmartNextLegs(cur, {s.x, s.y}, g_sw.short_legs);
      if (legs.empty()) return SmartEndWalk(cur, "no way on from " + std::to_string(s.x) + "," + std::to_string(s.y));
      SmartMove(cur, legs[0], same, g_sw.short_legs);
    } else if (st.kind == DetourKind::Arrived && g_sw.off) {
      SmartEndWalk(cur, "off the other rat");
    } else if (st.kind == DetourKind::Arrived && g_sw.cut) {
      SmartEndWalk(cur, "as far as its feet go without stopping on another rat");
    } else if (st.kind == DetourKind::Arrived) {
      if (StepOff(cur)) return;
      ++g_smart_arrived;
      Log("tbc: %s: got round at %d,%d (%d legs)", Who(cur).c_str(), s.x, s.y, g_sw.detour.Legs());
      CLog("WALK", Name(cur) + " got round at " + std::to_string(s.x) + "," + std::to_string(s.y) + " in " +
                       std::to_string(g_sw.detour.Legs()) + " legs");
      SmartReattack(cur, false);
    } else if (st.kind == DetourKind::Abort) {
      SmartEndWalk(cur, "its way round got nowhere (" + std::to_string(g_sw.detour.Legs()) + " legs)");
    }
    return;
  }
  if (g_sw.gave_up) return;
  if (!s.has_path) {
    // Its attack is out of reach and the engine's search came back empty (the crowd closes the way): in real time it asks
    // again until someone moves; here it would stand for the whole round. As near as it can get.
    engine::SpriteInfo t;
    const bool waits = !g.econ.party && !held && IsAttackAction(s.action) && s.target != -1 && g.econ.swings == 0 &&
                       g.econ.MoveLeft() && !engine::PathPending(cur) && engine::GetSprite(s.target, &t) && t.alive &&
                       !HitsFromHere(cur, s, s.target);
    g_sw.no_path = waits ? g_sw.no_path + 1 : 0;
    if (g_sw.no_path < kNoPathTicks) return;
    g_sw.no_path = 0;
    return SmartReroute(cur, s, {}, "the engine finds no path to its target");
  }
  g_sw.no_path = 0;
  const auto path = engine::PathPoints(cur);
  if (path.empty()) return;
  const size_t sig = PathSig(path) ^ (StandingSig() * 31u);
  if (!stuck.now && sig == g_sw.checked) return;
  g_sw.checked = sig;
  engine::SpriteInfo t;
  const bool attack = IsAttackAction(s.action) && s.target != -1 && engine::GetSprite(s.target, &t) && t.alive;
  const Pt b = BlockedCell(cur, s, path, attack ? s.target : -1, attack ? Pt{t.x, t.y} : Pt{0, 0});
  LogPathCheck(cur, s, path, b);
  if (!stuck.now && FollowShown(cur, s, path)) return;
  if (!stuck.now && b.x < 0) return;
  char why[160];
  if (stuck.now)
    std::snprintf(why, sizeof why, "stuck %d ticks (%d px back and forth)", stuck.ticks, stuck.wiggle_px);
  else
    std::snprintf(why, sizeof why, "its engine path runs through a creature at %d,%d (byte %d)", b.x, b.y,
                  engine::SearchMapByte(cur, b.x / 16, b.y / 12));
  SmartReroute(cur, s, path, why);
}

// The directed AI: once per AI turn, when its script shows its intent (an attack or a flight).
constexpr int kAiPathWaitTicks = 10;
// The path of its attack's walk came after the directed AI had to choose by the straight gap: longer than its feet, it runs
// after all, as long as it has not set off.
void LatePath(int32_t cur, const engine::SpriteInfo& s) {
  const auto path = engine::PathPoints(cur);
  engine::SpriteInfo t;
  if (path.empty()) return;
  g.ai_path_late = false;
  if (!IsAttackAction(s.action) || s.target == -1 || !engine::GetSprite(s.target, &t) || !MayStillRun(g.econ.walked_ft) ||
      g.stance[cur].ran || g.confused || EngineDrivesAi(engine::SpriteState(cur)))
    return;
  const int reach = ReachCells(kMeleeRangeField, PersonalSpace(cur), PersonalSpace(s.target));
  const double ft = PathFeet(s.x, s.y, path) + FeetBetween(path.back().first, path.back().second, t.x, t.y) - (reach - 1);
  if (ft <= g.econ.move_ft || (!ActionFree(g.econ) && !g.econ.GiveBackWalk())) return;
  char b[96];
  std::snprintf(b, sizeof b, " runs from the start: %.1f ft to its foe, %.1f left", ft, g.econ.move_ft);
  if (!UseManeuver(cur, AiMove::Run)) return;
  ++g.ms.ai_moves;
  CLog("AI", Name(cur) + b);
}
void DirectedAi(int32_t cur, const engine::SpriteInfo& s) {
  if (g.ai_path_late && s.has_path) return LatePath(cur, s);
  if (!g.maneuvers || g.econ.party || g.ai_moved || !ActionFree(g.econ)) return;
  if (g.confused || EngineDrivesAi(engine::SpriteState(cur))) return;  // confused, panicked, berserk: the engine's choice stands
  const bool attack = IsAttackAction(s.action), flee = IsFleeAction(s.action);
  if (!attack && !flee) {
    g.econ.defer_act = false;
    // Its script walks up to a foe first and picks its attack there: too far to walk, it runs from the start.
    if (!s.has_path || !MayStillRun(g.econ.walked_ft)) return;
    const auto path = engine::PathPoints(cur);
    if (path.empty() || ChasedFoe(cur, s, {path.back().first, path.back().second}) == -1) return;
    const double ft = PathFeet(s.x, s.y, path) - 1.0;
    if (ft <= g.econ.move_ft) return;
    char b[96];
    std::snprintf(b, sizeof b, " runs from the start: %.1f ft to its foe, %.1f left", ft, g.econ.move_ft);
    if (!UseManeuver(cur, AiMove::Run)) return;
    g.ai_moved = true;
    ++g.ms.ai_moves;
    CLog("AI", Name(cur) + b);
    return;
  }
  AiView v;
  v.melee_intent = attack, v.flee_intent = flee;
  v.move_ft = g.econ.move_ft, v.walked_ft = g.econ.walked_ft;
  v.hp = s.hp, v.max_hp = s.max_hp > 0 ? s.max_hp : 1;
  v.may_trip = MayTripId(cur), v.may_block = MayBlockId(cur), v.may_knockdown = MayKnockdownId(cur);
  {
    const Combatant* me = g.dir ? g.dir->Find(cur) : nullptr;
    v.may_withdraw = me && me->r.side == Side::Party;  // enemies never withdraw
  }
  v.attacks = AttacksForBlock();
  v.roll100 = static_cast<int>(Rand() % 100) + 1;
  const int ps_me = PersonalSpace(cur);
  int best = -1, fx = s.x, fy = s.y;
  int32_t nearest = -1;
  for (int32_t id : g.in) {
    if (id == cur || !Foes(id, cur)) continue;
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o) || !o.alive || o.area != s.area) continue;
    const int reach = ReachCells(kMeleeRangeField, ps_me, PersonalSpace(id));
    const int d2 = CellDist2(s.x, s.y, o.x, o.y);
    if (reach * reach >= d2) ++v.adjacent_foes;
    if (best < 0 || d2 < best) best = d2, nearest = id, v.reach_cells = reach, fx = o.x, fy = o.y;
  }
  if (best < 0) return;
  v.gap_cells = static_cast<int>(std::sqrt(static_cast<double>(best)));
  // Out of reach: decide once it walks, by the path it took (a straight gap of 19 cells can be 40 ft around walls).
  // The economy holds its action meanwhile (defer_act), at most kAiPathWaitTicks: no path by then, the straight gap.
  // The engine may plan a long walk in parts: the rest from the path's end to the foe counts too.
  if (attack && v.gap_cells > v.reach_cells) {
    const auto path = s.has_path ? engine::PathPoints(cur) : std::vector<std::pair<int, int>>{};
    if (path.empty() && ++g.ai_path_wait <= kAiPathWaitTicks) {
      g.econ.defer_act = true;
      return;
    }
    g.ai_path_late = path.empty();
    if (!path.empty()) v.path_ft = PathFeet(s.x, s.y, path) + FeetBetween(path.back().first, path.back().second, fx, fy);
  }
  g.econ.defer_act = false;
  g.ai_moved = true;
  const AiMove m = ChooseAiMove(v);
  static const char* kNames[] = {"none", "run", "withdraw", "block", "trip", "knockdown"};
  char pf[32];
  std::snprintf(pf, sizeof pf, ", path %.1f ft of %.1f", v.path_ft, v.move_ft);
  char wf[32];
  std::snprintf(wf, sizeof wf, ", %.1f ft walked", v.walked_ft);
  CLog("AI", Name(cur) + " maneuver: " + kNames[static_cast<int>(m)] + " (gap " + std::to_string(v.gap_cells) + " cells" +
                 (v.path_ft > 0 ? pf : "") + (v.walked_ft > 0 ? wf : "") + ", reach " + std::to_string(v.reach_cells) + ", " + std::to_string(v.adjacent_foes) +
                 " foes in reach, d100 " + std::to_string(v.roll100) + ")");
  if (m != AiMove::None && UseManeuver(cur, m)) ++g.ms.ai_moves;
  // An ordinary attack it gets to this turn: a weapon action first, if one is worth a use against that foe.
  if (m == AiMove::None && attack && (v.gap_cells <= v.reach_cells || (v.path_ft > 0 && v.path_ft <= v.move_ft)))
    ArmBestAct(cur, s.target != -1 && Foes(s.target, cur) ? s.target : nearest);
}

// [gameplay] enemy_items: an enemy who carries something worth using now uses it as its turn's action. Asked once, before its
// script's own choice counts. True: it waits for its items or has been given the order, nothing else decides this tick.
constexpr int kFoeItemWaitTicks = 8;
bool FoeItemTick(int32_t cur, const engine::SpriteInfo& s) {
  if (g.foe_item_done || g.econ.party || !ActionFree(g.econ) || !g.dir) return false;
  if (g.confused || EngineDrivesAi(engine::SpriteState(cur)) || LosesTurn(engine::SpriteState(cur))) return false;
  if (const Combatant* me = g.dir->Find(cur); !me || me->r.side == Side::Party) {
    g.foe_item_done = true;
    return false;
  }
  if (foe::StockForTurn(cur) && ++g.foe_item_wait <= kFoeItemWaitTicks) {
    g.econ.defer_act = true;  // an attack its script begins meanwhile isn't the action yet
    return true;
  }
  g.econ.defer_act = false;
  g.foe_item_done = true;
  const std::vector<uint16_t> q = engine::ActionQueue(cur);
  if (QueueHoldsScriptState(q.data(), static_cast<int>(q.size())) || IsCastAction(s.action)) return false;  // its plot goes first
  bool near = false;
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (near || id == cur || !Foes(id, cur) || !engine::GetSprite(id, &o) || !o.alive || o.area != s.area) continue;
    near = FeetBetween(s.x, s.y, o.x, o.y) <= foe::kBuffFeet &&
           NudgeTargetSeen(engine::SpriteState(id), engine::DerivedStat(cur, 81), engine::DerivedStat(cur, 118), g.nudge_sees) &&
           engine::SeesPoint(cur, s.x, s.y, o.x, o.y);
  }
  const foe::Order order = foe::TurnUse(cur, near);
  if (order.res.empty()) return false;
  engine::ClearAI(cur);
  engine::DropPath(cur);
  const std::string use = "UseItem(\"" + order.res + "\",Myself)";
  const bool aimed = order.target >= 0 && order.target != cur;
  const bool ok = aimed ? engine::OrderAt(cur, use, order.target) : engine::EvalAs(cur, use);
  engine::SetNoInterrupt(cur);
  g.nudged = cur;
  foe::Ordered(cur, order.res, order.target);
  Log("tbc: %s (%s hp) uses its %s%s as its action (%s)", Who(cur).c_str(), HpText(cur).c_str(), order.res.c_str(),
      aimed ? (std::string(" on ") + Who(order.target)).c_str() : "", ok ? "ok" : "failed");
  CLog("AI", Name(cur) + " (" + HpText(cur) + " hp) uses its " + order.res +
                 (aimed ? " on " + Name(order.target) : ""));
  return ok;
}

// Dust under a runner's feet (smoke wisps under a withdrawer's) while it walks, left behind on the ground.
void RunDust(int32_t cur, double moved) {
  const auto it = g.stance.find(cur);
  if (it == g.stance.end() || moved <= 0 || !(it->second.ran || it->second.withdrawn)) return;
  const uint32_t now = plat::Ticks32();
  if (now - g.dust_t < (it->second.ran ? 110u : 170u)) return;
  g.dust_t = now;
  AddFxAtFeet(it->second.ran ? State::FxKind::RunTrail : State::FxKind::SmokeTrail, cur,
              static_cast<int>(Rand() % 9) - 4, static_cast<int>(Rand() % 5) - 2);
}

void Ellipse(int cx, int cy, double r, uint32_t col, float w, double wave, double phase, int n = 28) {
  for (int i = 0; i < n; ++i) {
    const double a0 = 6.283185307 * i / n, a1 = 6.283185307 * (i + 1) / n;
    const double r0 = r * (1.0 + wave * std::sin(6.0 * a0 + phase)), r1 = r * (1.0 + wave * std::sin(6.0 * a1 + phase));
    engine::DrawWorldLine(cx + static_cast<int>(r0 * std::cos(a0)), cy + static_cast<int>(r0 * 0.75 * std::sin(a0)),
                          cx + static_cast<int>(r1 * std::cos(a1)), cy + static_cast<int>(r1 * 0.75 * std::sin(a1)), col, w);
  }
}
uint32_t Dim(uint32_t c, double k) {
  const auto ch = [&](int s) { return static_cast<uint32_t>(((c >> s) & 0xFF) * k) << s; };
  return ch(0) | ch(8) | ch(16);
}
// Ground effects of the maneuvers (dust and smoke puffs, ground_fx.h): soft filled noisy blobs drawn at the
// floor point, under every creature and lit like the ground (engine/soft_draw.h). Without the floor hook
// they fall back to the engine's lines over the sprites, dimmer.
bool PuffKind(State::FxKind k, PuffFx* out) {
  switch (k) {
    case State::FxKind::RunBurst: *out = PuffFx::RunBurst; return true;
    case State::FxKind::RunTrail: *out = PuffFx::RunTrail; return true;
    case State::FxKind::Smoke: *out = PuffFx::Smoke; return true;
    case State::FxKind::SmokeTrail: *out = PuffFx::SmokeTrail; return true;
    case State::FxKind::KnockDust: *out = PuffFx::KnockDust; return true;
    default: return false;
  }
}
bool IsGroundFx(State::FxKind k) {
  PuffFx p;
  return PuffKind(k, &p);
}
void GroundFxPuffs(const State::Fx& f, int x, int y, double ms, std::vector<Puff>* out) {
  PuffFx k;
  if (PuffKind(f.kind, &k)) PuffsFor(k, f.seed, ms, x, y, out);
}
// false: its creature is not drawn just now.
bool FxPos(const State::Fx& f, int* x, int* y) {
  *x = f.x, *y = f.y;
  if (f.id != -1) {
    engine::SpriteInfo o;
    if (engine::GetSprite(f.id, &o) && engine::HiddenSprite(o, "ground effects")) return false;
    if (engine::GetSprite(f.id, &o)) *x = o.x, *y = o.y, engine::InterpDrawPos(f.id, x, y);
  }
  return true;
}
void DrawGroundFx() {  // floor draw point (gl_world.h InstallWorldFloor)
  if (g.fx.empty() || engine::SceneShown(engine::WorldPassArea()) < 0.04f) return;
  const uint32_t now = plat::Ticks32();
  std::vector<Puff> puffs;
  std::vector<engine::SoftPuff> soft;
  for (const auto& f : g.fx) {
    if (!IsGroundFx(f.kind)) continue;
    int x, y;
    if (!FxPos(f, &x, &y)) continue;
    puffs.clear();
    GroundFxPuffs(f, x, y, now - f.t0, &puffs);
    for (const Puff& p : puffs)  // the creature's feet: a wall in front of it hides its dust too
      soft.push_back({p.x, p.y, p.rx, p.ry, p.bgr, p.alpha, p.seed, float(x), float(y)});
  }
  if (!soft.empty() && !engine::DrawSoftPuffs(soft.data(), static_cast<int>(soft.size()))) g.ground_fx = false;
}
void FxPreDraw() { engine::ArmWorldComposite(); }  // the floor point runs only on armed frames

// The block's ward (block_fx.h): soft additive strips of light; without our GL program, the engine's lines (the cores).
// owners: whose they are, with the first glow that is not theirs: creatures and walls in front of the owner hide them.
struct GlowOwner {
  int32_t id;
  int x, y;
  size_t end;
};
void DrawGlows(const std::vector<Glow>& glows, const std::vector<GlowOwner>& owners) {
  if (glows.empty()) return;
  std::vector<engine::SoftSeg> segs;
  segs.reserve(glows.size());
  engine::OcclusionWant();
  for (const GlowOwner& o : owners) {
    const int slot = engine::CreatureDrawSlot(o.id);
    for (size_t i = segs.size(); i < o.end; ++i) {
      const Glow& q = glows[i];
      segs.push_back({q.x1, q.y1, q.x2, q.y2, q.bgr, q.alpha, q.half_width, slot, true, float(o.x), float(o.y)});
    }
  }
  if (engine::DrawSoftSegments(segs.data(), static_cast<int>(segs.size()), true)) return;
  for (const Glow& q : glows)
    if (q.half_width < 1.5f && q.alpha > 0.25f)
      engine::DrawWorldLine(static_cast<int>(q.x1), static_cast<int>(q.y1), static_cast<int>(q.x2), static_cast<int>(q.y2),
                            Dim(q.bgr, std::min(1.0f, q.alpha)), 1.0f);
}
// A weapon action's hit at x,y (the creature's feet now): its burst, and its sparks among the glows. A save that held
// keeps the look at half size with half the sparks.
void StrikeFx(const State::Fx& f, const StrikeLook& l, double ms, int x, int y, std::vector<engine::Burst>* bursts, std::vector<Glow>* glows) {
  const StrikeLook view = f.saved ? SavedStrikeLook(l) : l;
  const float scale = StrikeScale(f.height) * (f.saved ? kStrikeSavedScale : 1.0f), angle = StrikeAngle(f.x, f.y, f.ax, f.ay);
  const StrikeTone& tone = *view.tone;
  float dx, dy;
  StrikeOffset(view.act, f.seed, scale, &dx, &dy);
  const float cx = static_cast<float>(x) + dx, cy = static_cast<float>(y) - StrikeLift(f.height) + dy;
  if (const double at = BurstMs(view, ms); at >= 0 && at < view.ms) {
    const StrikeBurst s = BurstOf(view, at, f.seed, angle);
    engine::Burst b{};
    b.x = cx, b.y = cy, b.radius = view.radius * scale;
    std::copy(s.a, s.a + 4, b.a), std::copy(s.b, s.b + 4, b.b), std::copy(s.c, s.c + 4, b.c), std::copy(s.t, s.t + 4, b.t);
    std::copy(tone.hot, tone.hot + 3, b.hot), std::copy(tone.glow, tone.glow + 3, b.glow), std::copy(tone.deep, tone.deep + 3, b.deep);
    b.slot = engine::CreatureDrawSlot(f.id);
    b.feet_x = static_cast<float>(x), b.feet_y = static_cast<float>(y);
    bursts->push_back(b);
  }
  StrikeSparks(view, tone, f.seed, ms, cx, cy, angle, scale, glows);
}
void DrawManeuverFx() {
  const uint32_t now = plat::Ticks32();
  g.fx.erase(std::remove_if(g.fx.begin(), g.fx.end(), [&](const State::Fx& f) { return now - f.t0 > 2000; }), g.fx.end());
  std::vector<Glow> glows;
  std::vector<GlowOwner> owners;
  std::vector<engine::Burst> bursts;
  for (auto& f : g.fx) {
    int x, y;
    if (!FxPos(f, &x, &y)) continue;
    const double ms = now - f.t0;
    if (IsGroundFx(f.kind)) {
      if (g.ground_fx) continue;  // drawn at the floor point, under the creatures
      std::vector<Puff> puffs;
      GroundFxPuffs(f, x, y, ms, &puffs);
      for (const auto& q : puffs)  // fallback: the engine's lines over the sprites, dimmed by the alpha
        Ellipse(static_cast<int>(q.x), static_cast<int>(q.y), q.rx * 0.6, Dim(q.bgr, q.alpha), 1.0f, 0.15, q.seed, 10);
      continue;
    }
    switch (f.kind) {
      case State::FxKind::Shield:
        BlockRaiseFx(f.seed, ms, x, y, &glows);
        break;
      case State::FxKind::Sparks: {
        const bool aimed = f.ax != 0 || f.ay != 0;
        BlockDeflectFx(f.seed, ms, x, y, aimed ? WardAngleTowards(x, y, f.ax, f.ay) : WardAngleTowards(0, 0, 0, 0), &glows);
        break;
      }
      case State::FxKind::TurnLight:
        TurnUndeadFx(f.seed, ms, x, y, engine::TurnReachPx(f.id) / kPxPerFootX, &glows);
        break;
      default:
        break;
    }
    if (const BoltLook* l = BoltOf(f.kind)) BoltFlight(*l, ms, f.ax, f.ay - StrikeLift(70), x, y - StrikeLift(f.height > 1 ? f.height : 70), &glows);
    if (const StrikeLook* l = f.elsewhere ? nullptr : StrikeOf(f.kind)) StrikeFx(f, *l, ms, x, y, &bursts, &glows);
    owners.push_back({f.id, x, y, glows.size()});
  }
  if (!bursts.empty()) {
    engine::OcclusionWant();
    engine::DrawBursts(bursts.data(), static_cast<int>(bursts.size()));
  }
  DrawGlows(glows, owners);
}
// The hotbar's maneuver buttons: usable now, which takedown is armed, block stacks.
// Whose maneuvers the hotbar lists: the party member whose turn it is; out of a fight the one selected (-1: nobody, or several).
int32_t BarOwner() {
  if (g.running) return PartySlot(g.current) >= 0 ? g.current : -1;
  int32_t one = -1;
  for (int32_t id : engine::PartyIds()) {
    if (id == -1 || !engine::IsSelected(id)) continue;
    if (one != -1) return -1;
    one = id;
  }
  return one;
}
std::string ManeuverLua() {
  const int32_t who = BarOwner();
  const bool on = g.running && g.maneuvers && PartyTurn() && !g.aoo.Active() && OrdersOk();
  Stance none;
  const Stance& st = on ? g.stance[g.current] : none;
  const auto b = [](bool v) { return v ? "true" : "false"; };
  std::string s = "pstfMv = {on=";
  s += b(g.maneuvers && (g.running || g.turn_based));  // out of a fight they show greyed out, in real time mode not at all
  s += ",run=";
  s += b(on && CanRun(g.econ));
  s += ",withdraw=";
  s += b(on && CanWithdraw(g.econ));
  s += ",trip=";
  s += b(on && CanTrip(g.econ, st, MayTripId(g.current)));
  s += ",block=";
  s += b(on && CanBlock(g.econ, st, MayBlockId(g.current), AttacksForBlock()));
  s += ",armed=";
  s += b(on && st.takedown == Takedown::Trip);
  s += ",stacks=" + std::to_string(st.block_stacks);
  s += ActsLua(on, who);
  // who may trip / block at all (the hotbar hides the button otherwise)
  if (who != -1) {
    s += ",mayTrip=";
    s += b(MayTripId(who));
    s += ",mayBlock=";
    s += b(MayBlockId(who));
    const bool turn = MayTurnUndeadId(who);
    s += ",mayTurn=";
    s += b(turn);
    if (turn) {
      const int n = static_cast<int>(UndeadInReach(who).size());
      s += ",undead=" + std::to_string(n) + ",turn=";
      s += b(on && CanTurnUndead(g.econ, st, turn, n));
    }
  }
  s += "}";
  return s;
}
// PSTF_MovesNow(): pstfMv out of a fight, as the hotbar is collected (in one UpdateHud sets it).
int __cdecl LuaMovesNow(engine::LuaState*) {
  if (g.running) return 0;
  const std::string err = engine::LuaDoString(ManeuverLua().c_str());
  static int told = 0;
  if (!err.empty() && told++ < 3) Log("tbc: hotbar out of a fight: %s", err.c_str());
  return 0;
}


// --- dice panel and hover card --------------------------------------------------------------------

void PlayResultSound(bool good) {  // the game's mixer, interface channel (sound/ui_sounds.h)
  const bool ok = sound::PlayUiSound(good ? sound::UiSound::SaveSuccess : sound::UiSound::SaveFailed);
  Log("tbc: save sound %s (%s)", good ? "success" : "failed", ok ? "playing" : "not played");
}

bool HideBannerOn() { return g.save_banner && g.hide_banner; }
// A save shown over the creature that rolled (save_banner.h); the sound plays at once.
void AddSaveBanner(const engine::RollEvent& e) {
  const uint32_t now = plat::Ticks32();
  const std::string text = e.save_type == engine::kHideRoll ? HideBannerText(e.success) : SaveBannerText(e.success, e.total, e.save_type);
  for (auto& b : g.banners)
    if (b.id == e.actor && SaveBannerSameRoll(now - b.t0, b.text == text)) return;  // another effect of the same spell
  for (auto& b : g.banners) {
    if (b.id != e.actor) continue;
    const auto m = MergeSave(g.save_merge && e.save_type != engine::kHideRoll, now - b.t0, b.kind == e.save_type, b.roll == e.roll, b.good, e.success);
    if (m == SaveMerge::New) continue;
    Log("tbc: save banner %s: %s goes with %s: the same throw (d20 %d)", Who(e.actor).c_str(), text.c_str(), b.text.c_str(), e.roll);
    if (m == SaveMerge::TurnFailed) b.good = false, b.text = text, --g.banners_good, ++g.banners_bad;
    return;
  }
  // A banner of an older save gives way; two different saves at once stay, one above the other (combat text slots).
  g.banners.erase(std::remove_if(g.banners.begin(), g.banners.end(), [&](const State::Banner& b) {
                    return b.id == e.actor && (!g.ctext || now - b.t0 >= kSaveMergeMs);
                  }), g.banners.end());
  if (static_cast<int>(g.banners.size()) >= kSaveBanners) g.banners.erase(g.banners.begin());
  g.banners.push_back({e.actor, e.success, text, now});
  g.banners.back().kind = e.save_type, g.banners.back().roll = e.roll;
  if (g.ctext) {  // it takes a slot in the creature's combat text stack and sits there
    if (const CtLine* l = CtAdd(e.actor, CtKind::Text, {"", kCtWhite})) {
      g.banners.back().ax = l->ax, g.banners.back().ay = l->ay, g.banners.back().slot = l->slot;
    } else {
      g.banners.back().slot = -1;
    }
  } else {
    g.banners.back().slot = -1;
  }
  ++(e.success ? g.banners_good : g.banners_bad);
  engine::SpriteInfo o;
  const bool at = engine::GetSprite(e.actor, &o);
  Log("tbc: save banner %s: %s (feet %d,%d, text height %d)", Who(e.actor).c_str(), g.banners.back().text.c_str(),
      at ? o.x : -1, at ? o.y : -1, engine::SpriteTextHeight(e.actor));
}

// Every tick: the verdict sound (once per tick, the newest verdict wins) and expired banners.
void SaveBannerTick() {
  if (g.banners.empty()) return;
  const uint32_t now = plat::Ticks32();
  int sound = -1;
  for (auto& b : g.banners)
    if (!b.sounded && SaveSoundDue(now - b.t0, g.save_sound_ms)) {
      b.sounded = true;
      sound = b.good ? 1 : 0;
    }
  if (sound >= 0 && g.save_sounds) PlayResultSound(sound == 1);
  g.banners.erase(std::remove_if(g.banners.begin(), g.banners.end(),
                                 [&](const State::Banner& b) { return now - b.t0 >= kSaveLifeMs; }),
                  g.banners.end());
}

// Healing of anybody but the party: the engine says nothing (a thug's Bandages), we show its number too if the party sees it.
void OnHeal(int32_t id, int amount) {
  engine::SpriteInfo o;
  if (!g.ctext || !engine::GetSprite(id, &o) || !HealNumberShows(o.ea, engine::PartyVisBits(id), net::Mine(id))) return;
  if (engine::HiddenSprite(o, "heal number")) return;
  const CtSeg s{std::to_string(amount), kCtHeal, amount, false};
  SendText(id, CtKind::Heal, s);
  if (const CtLine* l = CtAdd(id, CtKind::Heal, s)) Log("tbc: number \"%s\" over %s (heal, not the engine's)", l->segs[0].text.c_str(), Who(id).c_str());
}

// The engine's rising text (engine::InstallFloaterHook): over a creature, it becomes combat text that sits still;
// "Damage: 7" a bare number in its damage type's colour, "Heal: 3" a green one. The engine's own crit line gives way
// to ours (from the roll). Messages at a world point (no creature) stay the engine's.
bool OnFloater(const engine::FloaterInfo& f) {
  ++g.ct_floaters;
  static int logged = 0;
  if (logged < 80) {
    ++logged;
    Log("tbc: floater \"%s\" owner %X type %u colour %06X caller %X%s parent %u %s", f.text.c_str(),
        static_cast<unsigned>(f.owner), f.type, f.color, f.caller_rva, f.in_damage ? " (damage effect)" : "",
        f.damage_parent_type, f.damage_parent_res.c_str());
  }
  if (f.in_hide && HideBannerOn()) return ++g.ct_swallowed, true;  // the banner says it
  if (!g.ctext || f.type == 5) return false;  // 5: a creature's own words (CGameAIBase::FloatMessage) stay the engine's
  const int32_t id = f.owner != -1 ? f.owner : f.damage_target;
  engine::SpriteInfo o;
  if (id == -1 || !engine::GetSprite(id, &o)) return false;
  const FloaterParse p = ParseFloater(f.text, f.in_damage);
  if (p.kind == CtKind::Damage || p.kind == CtKind::Heal) {
    const uint32_t colour = p.kind == CtKind::Heal ? kCtHeal : DamageColor(f.damage_bits);
    // floater type 3 = a weapon hit's damage (its base damage and the weapon's own extra damage effects); spells
    // and scripts post type 2, heals type 0 (log of combat_text.lua: Swing 3, SPWI107 2, op 17 0)
    const bool weapon = p.kind == CtKind::Damage && f.type == kFloaterWeaponHit;
    SendText(id, p.kind, {std::to_string(p.value), colour, p.value, weapon});
    const CtLine* l = CtAdd(id, p.kind, {std::to_string(p.value), colour, p.value, weapon});
    if (l && g.ct.Merged()) {
      Log("tbc: text over %s: %d added to the same damage type's weapon number (now \"%s\")", Who(id).c_str(), p.value,
          l->segs[0].text.c_str());
    } else if (l) {
      Log("tbc: number \"%s\" over %s (%s) glides %+d,%+d from the body's middle", l->segs[0].text.c_str(), Who(id).c_str(),
          weapon ? "weapon" : p.kind == CtKind::Heal ? "heal" : "spell/script, never added up", l->ex, l->ey);
    }
  } else if (g.rolls && f.text.compare(0, 8, "Critical") == 0) {
    // AttackCombatText says it
  } else if (g.conditions && !f.text.empty() && g.names.count(-kConfusionNoticeRef) && f.text == g.names[-kConfusionNoticeRef]) {
    // WatchStatuses says "Confused"
    } else {
    bool cast = false;
    const std::string t = CleanFloaterText(f.text, &cast);
    const auto on = g.ct_on.find(id);
    const bool said = cast && on != g.ct_on.end() && on->second.Covers(t, plat::Ticks32(), kCtStatusSaidMs);
    if (said) Log("tbc: %s: cast line \"%s\" left out, its status or item line just said it", Who(id).c_str(), t.c_str());
    if (!t.empty() && !said) SendText(id, CtKind::Text, {t, kCtWhite});
    if (!t.empty() && (said || CtAdd(id, CtKind::Text, {t, kCtWhite})) && cast) g.ct_cast[id] = {t, plat::Ticks32()};
  }
  ++g.ct_swallowed;
  return true;
}

// The name of an item over the one who used it. The engine has a line for a cast ("Casts Shield"), none for an item. A
// status or a spell of the same name that comes from it says nothing more (ct_cast, ct_on).
void SayItem(int32_t id, const std::string& name) {
  SendText(id, CtKind::Text, {name, kCtWhite});
  if (!CtAdd(id, CtKind::Text, {name, kCtWhite})) return;
  g.ct_cast[id] = g.ct_on[id] = {name, plat::Ticks32()};
  ++g.item_named;
}
void OnItemUse(const engine::ItemUse& u) {
  if (!g.ctext || !g.item_names || !g.res) return;
  const ItemFacts* f = g.res->Item(u.res);
  const int ref = !f ? -1 : u.identified ? f->name : f->name_unidentified;
  const std::string name = ref >= 0 ? TlkText(ref) : "";
  Log("tbc: %s used %s%s: \"%s\"%s", Who(u.id).c_str(), u.res.c_str(), u.identified ? "" : " (unidentified)", name.c_str(),
      name.empty() ? " (no name to show)" : u.inventory ? ", said when the inventory closes" : "");
  if (name.empty()) return;
  if (u.inventory) {
    if (g.item_later.size() < 8) g.item_later.push_back({u.id, name});
  } else {
    SayItem(u.id, name);
  }
}

// A buff, debuff or condition that starts shows its name over the creature; one that ends shows it struck through. The party,
// everyone in the fight and whoever the party sees, 4 times a second (StatusWatch: what a creature had when we met it is no news).
// The wear-off and paralysis sounds come from the same events, with or without the lines.
void WatchStatuses() {
  static uint32_t t0 = 0;
  const uint32_t ms = plat::Ticks32();
  if (!g.res || ms - t0 < 250) return;
  t0 = ms;
  if (!g.ctext && !g.wear_sound && !g.paralyze_sound) {
    g.ct_status = {};  // switched on again later: what ended in between is no news
    return;
  }
  StatusSounds sounds;
  if (g.ctext && !g.names.count(-kConfusionNoticeRef)) {
    g.names[-kConfusionNoticeRef] = "";
    const std::string ref = std::to_string(kConfusionNoticeRef);
    engine::LuaDoString(("PSTF_SetName(-" + ref + ", Infinity_FetchString(" + ref + "))").c_str());
  }
  uint32_t now = 0;
  bool running = false;
  engine::WorldTime(&now, &running);
  std::vector<int32_t> ids = engine::PartyIds();
  if (g.running)
    for (int32_t id : g.in)
      if (!Contains(ids, id)) ids.push_back(id);
  const size_t known = ids.size();
  if (g.conditions || g.paralyze_sound)
    for (const engine::SpriteInfo& s : engine::AllSprites())
      if (s.area == g.area && s.alive && s.renderable && !Contains(ids, s.id) && engine::PartyVisBits(s.id) > 0) ids.push_back(s.id);
  for (size_t i = 0; i < ids.size(); ++i) {
    const int32_t id = ids[i];
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o) || !o.alive) continue;
    std::map<std::string, std::string> have;
    std::set<std::string> quiet;
    for (const StatusIconView& v : StatusIconsOf(id, kStatusHoverPx, 24))
      if (v.name_ref >= 0) have[v.parent] = "@" + std::to_string(v.name_ref);
    if (g.conditions) {
      const std::vector<ConditionEffect> fx = ConditionEffects(id);
      quiet = ConditionSources(fx);
      for (const Condition& c : ConditionsOf(id, fx))
        have[std::string("#") + c.def->name] = c.def->name_ref >= 0 ? "@" + std::to_string(c.def->name_ref) : c.def->name;
    } else if (g.paralyze_sound && RemoteParalyzed(id)) {
      have["#Paralyzed"] = "Paralyzed";  // for the sound only
    }
    if (i >= known)  // a bystander: its conditions are news, the spells on it are not (until it joins a fight)
      for (const auto& [key, label] : have)
        if (key[0] != '#') quiet.insert(key);
    for (const StatusEvent& e : g.ct_status.Step(id, now, have, quiet)) {
      sounds.Add(e);
      const bool cond = e.key[0] == '#';
      if (!g.ctext || (cond && !g.conditions)) continue;
      const auto cast = g.ct_cast.find(id);
      const bool said = e.on && !cond && cast != g.ct_cast.end() && e.label[0] == '@' &&
                        cast->second.Covers(TlkText(std::atoi(e.label.c_str() + 1)), plat::Ticks32());
      if (!said) CtAdd(id, e.on ? CtKind::StatusOn : CtKind::StatusOff, {e.label, kCtWhite});
      if (e.on && !cond && !said && e.label[0] == '@') g.ct_on[id] = {TlkText(std::atoi(e.label.c_str() + 1)), plat::Ticks32()};
      Log("tbc: %s: %s %s %s%s", Who(id).c_str(), cond ? "condition" : "status", e.key.c_str() + (cond ? 1 : 0), e.on ? "on" : "off",
          said ? " (its own cast's line said the name: no second one)" : "");
    }
  }
  g.ct_status.EndLook();
  if (sounds.paralyzed && g.paralyze_sound) {
    ++g.paralyze_sounds;
    Log("tbc: paralysis sound (%s)", sound::PlayUiSound(sound::UiSound::Paralyze) ? "playing" : "not played");
  }
  if (sounds.wore_off && g.wear_sound && (!g.wear_ms || ms - g.wear_ms >= kWearOffGapMs)) {
    g.wear_ms = ms;
    ++g.wear_sounds;
    Log("tbc: wear-off sound (%s)", sound::PlayUiSound(sound::UiSound::WearOff) ? "playing" : "not played");
  }
}

// "Miss!" / "Critical Miss!" / "Critical Hit!" over the target of an attack roll (combat_text.h).
void AttackCombatText(const engine::RollEvent& e) {
  const char* t = AttackText(e.success, e.crit, e.roll, e.outcome);
  if (!*t || e.target == -1) return;
  const auto nm = g.ct_no_miss.find(e.target);
  if (!e.success && nm != g.ct_no_miss.end() && plat::Ticks32() - nm->second < 500) return;  // "Trip: Missed" said it
  const CtKind k = AttackKind(t);
  CtAdd(e.target, k, {t, k == CtKind::Crit ? kCtRed : kCtWhite});
}

// The attack die spins from the moment a combatant's attack animation begins (its sprite sequence turns to an
// attack one, engine::IsAttackSequence) while it holds an attack action: the creature whose turn it is, with swings
// left, or an attack of opportunity's reactor. Walking or running up with an attack order never spins it.
// Never waits for anything.
void DieSwingTick() {
  const uint32_t now = plat::Ticks32();
  int32_t who = -1, at = -1;
  int16_t seq = -1;
  if (g.running) {
    auto swinging = [&seq](int32_t id, int32_t* target) {
      engine::SpriteInfo s;
      if (id == -1 || !engine::GetSprite(id, &s) || !s.alive || !IsAttackAction(s.action) || s.target == -1) return false;
      const int16_t q = engine::SpriteSequence(id);
      if (!engine::IsAttackSequence(q)) return false;
      *target = s.target;
      seq = q;
      return true;
    };
    // only a swing that will roll: an AoO not swung yet, or the active creature with swings left this round (unknown
    // APR = no spin, the roll then settles at once)
    if (g.aoo.reactor != -1 && !g.aoo.swung && swinging(g.aoo.reactor, &at)) who = g.aoo.reactor;
    else
      ForActing([&] {  // a swarm: the one the die already spins for, else the first that swings
        int32_t t = -1;
        if (who != -1 && g.current != g.die.actor) return;
        if (Contains(g.in, g.current) && g.econ.want_swings > 0 && g.econ.SwingsLeft() > 0 && swinging(g.current, &t))
          who = g.current, at = t;
      });
  }
  // its attack animation began this tick: it was not in one at the previous tick (or another creature was)
  const bool starting = who != -1 && who != g.die_seq_id;
  g.die_seq_id = who;
  if (who != -1) {  // at a helpless target the engine hits without a roll: nothing to spin for
    const int64_t state = engine::SpriteState(at);
    if (state >= 0 && (state & kCondHelpless)) {
      if (starting) g.die.Sure(now, who, at, true);
      who = -1;
    }
  }
  const bool was = g.die.phase == AttackDie::Spin && !g.die.fade_t;
  g.die.Swinging(now, who, at, starting);
  if (!was && g.die.phase == AttackDie::Spin && !g.die.fade_t) {
    ++g.die_spins;
    Log("tbc: attack die spins: %s's attack animation began (sequence %d) at %s", Who(who).c_str(), seq, Who(at).c_str());
  } else if (starting && g.die.armed == who) {
    Log("tbc: attack die: %s's attack animation began (sequence %d) while the last result shows: spins when it is free",
        Who(who).c_str(), seq);
  }
}

// The attack die takes a roll.
void ShowAttackDie(const engine::RollEvent& e) {
  if (!g.dice_panel || e.kind != engine::RollEvent::Attack) return;
  if (e.sure) {
    g.die.Sure(plat::Ticks32(), e.actor, e.target, e.helpless);
    ++g.die_sure;
    Log("tbc: attack die: %s -> %s: no roll, %s %s", Who(e.actor).c_str(), Who(e.target).c_str(), "Guaranteed hit", e.helpless ? "due to helplessness" : "no roll needed");
    return;
  }
  const bool spun = g.die.phase == AttackDie::Spin && !g.die.fade_t;
  g.die.Rolled(plat::Ticks32(), e.actor, e.target, e.roll, e.total, e.needs, e.success, e.crit, e.outcome);
  ++g.die_rolls;
  Log("tbc: attack die: %s -> %s: d20 %d %s, %s (%s)", Who(e.actor).c_str(), Who(e.target).c_str(), e.roll,
      DieEquation(e.roll, e.total).c_str(), DieVerdict(e.roll, e.success, e.crit, e.outcome, e.needs).c_str(),
      spun ? "was spinning since the swing began" : "no swing seen: settles at once");
}
void ShowHide(const engine::RollEvent& e) {
  if (HideBannerOn()) AddSaveBanner(e);
  if (g.running && Contains(g.in, e.actor)) CLog("HIDE", Name(e.actor) + (e.success ? " hides" : " fails to hide"));
}
// A roll another PC made: the words, the banner and the die, no rules (tbc_net.inl).
void ShowRoll(const engine::RollEvent& e, const std::string& who) {
  if (e.kind == engine::RollEvent::Save && e.save_type == engine::kHideRoll) return ShowHide(e);
  if (e.kind == engine::RollEvent::Save) {
    if (g.save_banner) AddSaveBanner(e);
    else if (g.save_sounds) PlayResultSound(e.success);
  } else if (g.ctext) {
    AttackCombatText(e);
  }
  if (!g.running || !Contains(g.in, e.actor)) return;
  CLog("ROLL", who + (e.kind == engine::RollEvent::Save ? " saving throw" : " attacks " + Name(e.target)) + ": d20 " + std::to_string(e.roll) +
                   ", total " + std::to_string(e.total) + " -> " + (e.success ? "success" : "failure"));
  if (!e.extra) ShowAttackDie(e);
}
void SayOdd(int32_t cur, const std::vector<OddNote>& odd);
// New rolls from the engine hooks: an attack roll of a combatant settles the attack die.
void TakeRolls() {
  bool sound = false, sound_good = false;
  for (const auto& e : engine::TakeRollEvents()) {
    {
      const auto nm = g.ct_no_miss.find(e.target);
      SendRoll(e, !e.success && nm != g.ct_no_miss.end() && plat::Ticks32() - nm->second < 500);
    }
    if (e.kind == engine::RollEvent::Save && e.save_type == engine::kHideRoll) {
      ShowHide(e);
      continue;
    }
    // CheckSave posts its "Save vs. ...: N" feedback line in the same call that queued this event:
    // the sound goes with that line, this frame (the last save of the frame wins).
    if (e.kind == engine::RollEvent::Save)
      Log("tbc: %s: save vs %s: roll %d (arg %d) %+d = %d, %s", Who(e.actor).c_str(), SaveTypeName(e.save_type), e.roll,
          e.save_arg, e.total - e.roll, e.total, e.success ? "saved" : "failed");
    if (e.kind == engine::RollEvent::Save) NoteActSave(e.actor, e.success);
    if (e.kind == engine::RollEvent::Save && g.save_banner) AddSaveBanner(e);
    else if (e.kind == engine::RollEvent::Save && g.save_sounds) sound = true, sound_good = e.success;
    if (e.kind == engine::RollEvent::Attack && g.ctext) AttackCombatText(e);
    if (!g.running || !Contains(g.in, e.actor)) continue;
    if (e.kind == engine::RollEvent::Attack && !e.extra && IsActing(e.actor)) {
      const ActAs as(e.actor);
      g.econ.Swing();
      engine::SpriteInfo a;
      std::vector<OddNote> odd;
      if (engine::GetSprite(e.actor, &a)) g.order_watch.Swing(e.target, {a.x, a.y}, &odd);
      SayOdd(e.actor, odd);
    }
    if (e.kind == engine::RollEvent::Attack && e.actor == g.aoo.reactor) g.aoo_swing = true;
    Log("tbc: roll: %s %s d20 %d total %d needs %d (site %d) -> %s", Who(e.actor).c_str(),
        e.kind == engine::RollEvent::Attack ? ("attacks " + Who(e.target)).c_str() : "saves", e.roll, e.total, e.needs, e.site,
        e.success ? (e.kind == engine::RollEvent::Attack ? "hit" : "saved") : (e.kind == engine::RollEvent::Attack ? "miss" : "failed"));
    {
      char b[128];
      if (e.sure)
        std::snprintf(b, sizeof b, " attacks %s: no roll, sure hit%s%s", Name(e.target).c_str(), e.helpless ? " (helpless)" : "",
                      e.outcome == 1 ? ", BLOCKED" : e.outcome == 2 ? ", takedown (no damage)" : "");
      else if (e.kind == engine::RollEvent::Attack)
        std::snprintf(b, sizeof b, " attacks %s: d20 %d, total %d, needs %d, natural %d+ -> %s", Name(e.target).c_str(), e.roll,
                      e.total, e.needs, e.natural, e.outcome == 1 ? "hit, BLOCKED" : e.outcome == 2 ? "hit, takedown (no damage)" : e.success ? "HIT" : "miss");
      else
        std::snprintf(b, sizeof b, " saving throw: d20 %d, total %d -> %s", e.roll, e.total, e.success ? "SAVED" : "failed");
      CLog("ROLL", Name(e.actor) + b);
    }
    if (e.kind == engine::RollEvent::Attack && e.natural) {
      ++g.hit_checks;
      if (!e.foreseen) {
        ++g.hit_wrong;
        Log("tbc: HITCHK %s attacks %s: the dry run said natural %d+ hits, the roll of %d did not agree", Who(e.actor).c_str(),
            Who(e.target).c_str(), e.natural, e.roll);
        CLog("HITCHK", Name(e.actor) + ": natural " + std::to_string(e.natural) + "+ foreseen, rolled " + std::to_string(e.roll));
      }
    }
    if (!e.extra) ShowAttackDie(e);  // the die stays with the swing's own target
  }
  if (sound) PlayResultSound(sound_good);
  if (g.dice_panel) DieSwingTick();
}

void FillDice(HudView* v) {
  const uint32_t now = plat::Ticks32();
  const AttackDie& d = g.die;
  if (!g.dice_panel || !d.Visible()) return;
  v->dice = true;
  engine::SpriteInfo a, t;
  if (engine::GetSprite(d.actor, &a)) v->dice_actor_ref = a.name_ref;
  if (engine::GetSprite(d.target, &t)) v->dice_target_ref = t.name_ref;
  v->dice_actor = Who(d.actor);
  v->dice_target = Who(d.target);
  v->dice_landed = d.Settled(now);
  v->dice_look = static_cast<int>(d.Look(now));
  v->dice_good = d.success;
  v->dice_alpha = d.Alpha(now);
  if (v->dice_landed) {
    v->dice_sum = d.sure ? SureText() : DieEquation(d.roll, d.total);
    v->dice_result = d.sure ? SureReason(d.sure_helpless) : DieVerdict(d.roll, d.success, d.crit, d.outcome, d.needs);
  }
}

// A creature's status sources: its effects with their parent, and its PST attached spell objects
// (parentless: AttributeOrphans gives them the spell seen on its way, e.g. Guardian Mantle).
std::vector<StatusEffect> StatusSources(int32_t id) {
  std::vector<StatusEffect> fx;
  if (!net::Mine(id)) {  // as its own PC last told us (tbc_net.inl OnStatus)
    const auto it = g.net.status.find(id);
    uint64_t key = 0;
    if (it != g.net.status.end())
      for (const NetStatus::Fx& f : it->second.fx) fx.push_back({f.parent_type, f.parent, f.flags, f.left, true, f.delayed, ++key, f.opcode});
    return fx;
  }
  for (const auto& e : engine::ParentEffects(id))
    fx.push_back({e.parent_type, e.parent, e.parent_flags, e.left, e.timed, e.delayed, e.key, e.opcode});
  for (const auto& a : engine::AttachedObjects(id)) fx.push_back({0, "", 0, a.left, true, false, a.key});
  return fx;
}

// Casts since the last call, in and out of a fight: whose effects come without a name. Asked before every look, else an effect
// that is there at once goes to the spell before (Antimagic Shell's object to Black-Barbed Shield).
void NoteSpellCasts(uint32_t now) {
  for (const engine::SpellCast& c : engine::TakeSpellCasts())
    if (const SpellFacts* f = g.res && !c.res.empty() ? g.res->Spell(c.res) : nullptr) g.orphans.NoteCast(c.res, f->flags, now, true);
}

// An effect without a spell has no icon and no name: say why, once per creature and reason.
void LogUnnamed(int32_t id) {
  static std::map<int32_t, std::string> last;
  const std::string& why = g.orphans.unnamed;
  if (why.empty() || last[id] == why) return;
  last[id] = why;
  Log("tbc: %s: effects without a spell: %s(last cast %s)", Who(id).c_str(), why.c_str(), g.orphans.cast.res.c_str());
}

// Parentless spell effects get the spell seen on its way to the creature (status.h AttributeOrphans).
void TrackOrphans(int32_t id) {
  std::vector<StatusEffect> fx = StatusSources(id);
  uint32_t now = 0;
  bool running = false;
  engine::WorldTime(&now, &running);
  NoteSpellCasts(now);
  AttributeOrphans(id, &fx, now, &g.orphans);
  LogUnnamed(id);
}

// Status icons (buffs/debuffs) of a creature: one per spell or item with timed effects on it.
std::vector<StatusIconView> StatusIconsOf(int32_t id, int box, size_t max_icons) {
  std::vector<StatusIconView> out;
  if (!g.res) return out;
  std::vector<StatusEffect> fx = StatusSources(id);
  uint32_t now = 0;
  bool running = false;
  engine::WorldTime(&now, &running);
  NoteSpellCasts(now);
  AttributeOrphans(id, &fx, now, &g.orphans, !g.running);
  LogUnnamed(id);
  // rounds of effect time: the round clock steps g.effect_round_ticks (75) per turn start, not ROUND_LENGTH (51)
  const int round = static_cast<int>(g.effect_round_ticks);
  for (const StatusIcon& s : CollectStatus(id, fx, now, round, &g.status_spans, max_icons * 2)) {
    std::string bam;
    int32_t name = -1;
    if (s.parent_type == 1) {
      if (const SpellFacts* f = g.res->Spell(s.parent)) bam = f->icon, name = f->name;
    } else if (const ItemFacts* f = g.res->Item(s.parent)) {
      bam = f->icon, name = f->name;
    }
    if (bam.empty()) continue;  // no icon to show (helper spells)
    const auto size = g.res->BamSize(bam);
    if (size.first <= 0) continue;
    out.push_back(MakeIconView(s, bam, name, size.first, size.second, box));
    if (out.size() >= max_icons) break;
  }
  return out;
}

// An effect the engine built itself has no parent (Hold Undead's hold comes from its projectile): it takes the one
// AttributeOrphans gave it, so call this after StatusIconsOf.
std::vector<ConditionEffect> ConditionEffects(int32_t id) {
  std::vector<ConditionEffect> fx;
  if (!net::Mine(id)) {
    const auto it = g.net.status.find(id);
    if (it != g.net.status.end())
      for (const NetStatus::Cond& c : it->second.conditions) fx.push_back({c.opcode, c.type, c.left, c.parent});
    return fx;
  }
  const auto given = g.orphans.given.find(id);
  for (const engine::EffectEntry& e : engine::EffectEntries(id)) {
    ConditionEffect c{e.opcode, e.type, e.left, e.parent};
    if (c.parent.empty() && given != g.orphans.given.end())
      if (const auto it = given->second.find(e.key); it != given->second.end() && it->second.op == e.opcode) c.parent = it->second.res;
    fx.push_back(std::move(c));
  }
  return fx;
}
std::vector<Condition> ConditionsOf(int32_t id, const std::vector<ConditionEffect>& fx) {
  const int64_t state = engine::SpriteState(id);
  return state < 0 ? std::vector<Condition>{} : FindConditions(static_cast<uint32_t>(state), fx);
}

// What the player sees on the hover card and next to the portraits: the conditions first, then the spells and items with
// timed effects, without those whose condition is already there.
std::vector<StatusIconView> ShownStatuses(int32_t id, int box, size_t max_icons) {
  if (!g.conditions || !g.res) {
    std::vector<StatusIconView> plain;
    AddActIcons(id, box, max_icons, &plain);
    for (StatusIconView& v : StatusIconsOf(id, box, max_icons))
      if (plain.size() < max_icons) plain.push_back(std::move(v));
    return plain;
  }
  std::vector<StatusIconView> out, spells = StatusIconsOf(id, box, max_icons + 8);  // first: it names the parentless effects
  std::set<std::string> covered;
  const int round = std::max(1, static_cast<int>(g.effect_round_ticks));
  for (const Condition& c : ConditionsOf(id, ConditionEffects(id))) {
    std::string bam;
    const auto usable = [&](const std::string& b) {
      if (bam.empty() && !b.empty() && g.res->BamSize(b).first > 0) bam = b;
    };
    const auto spell = [&](const std::string& res) {
      if (const SpellFacts* f = bam.empty() && !res.empty() ? g.res->Spell(res) : nullptr) usable(f->icon);
    };
    spell(c.def->icon);
    for (const std::string& src : c.sources) {
      covered.insert(src);
      spell(src);
      if (const ItemFacts* f = bam.empty() ? g.res->Item(src) : nullptr) usable(f->icon);
    }
    spell(kConditionIconSpell);
    if (bam.empty()) continue;
    StatusIcon s;
    s.parent = std::string("#") + c.def->name;
    s.debuff = true;
    s.rounds = RoundsShown(c.left, round);
    if (c.left > 0) {  // the frame drains over its length, as CollectStatus
      auto& span = g.status_spans.spans[{id, s.parent}];
      if (StatusSpans::Recast(span, c.left)) span.length = c.left;
      span.last_left = c.left;
      s.share = std::clamp(double(c.left) / double(span.length), 0.0, 1.0);
    }
    const auto size = g.res->BamSize(bam);
    StatusIconView v = MakeIconView(s, bam, c.def->name_ref, size.first, size.second, box);
    if (c.def->name_ref < 0) v.label = ConditionLabel(*c.def);
    if (out.size() < max_icons) out.push_back(std::move(v));
  }
  AddActIcons(id, box, max_icons, &out);
  for (StatusIconView& v : spells)
    if (out.size() < max_icons && !covered.count(v.parent)) out.push_back(std::move(v));
  return out;
}

// The creature under the cursor (anyone alive in the leader's area; combatants only in a fight), its
// status icons and, for a foe in a fight, the chance that the active party member (or the leader) hits it
// with the engine's own THAC0 and AC.
// Real time: the party member an attack click would send first (the first selected, in party order); -1 = none selected.
int32_t RealTimeAttacker() {
  for (int32_t id : engine::PartyIds())
    if (engine::IsSelected(id)) return id;
  return -1;
}

// The engine's own name/health text over the creature under the mouse (engine::InstallHeadTextFilter).
bool HeadTextFilter(int32_t id) {
  const bool lingers = id == g.card_prev && plat::Ticks32() - g.card_t < kCardLingerMs;
  const bool show = HeadTextShows(g.head_text, id, g.card_id) && !lingers;
  ++(show ? g.head_shown : g.head_hidden);
  g.head_last = id;
  static int32_t logged = -2;
  static bool logged_show = true;
  if (id != logged || show != logged_show) {
    logged = id, logged_show = show;
    Log("tbc: head text over %s: %s", Who(id).c_str(),
        show ? "the engine's" : !g.head_text ? "hidden (head_text 0)" : "hidden, the hover card shows it");
  }
  return show;
}

// engine::InstallAttackCursorFilter: the axe over this creature?
bool AttackCursorOver(int32_t id) {
  if (!g.cursor_action || AttackCursorShows(g.running, PartyTurn(), g.econ.action_used)) return true;
  const Combatant* c = g.dir ? g.dir->Find(id) : nullptr;
  if (!c || c->r.side != Side::Hostile) return true;
  ++g.cursor_hidden;
  static int32_t logged = -1, logged_me = -1;
  if (logged != id || logged_me != g.current) {
    logged = id, logged_me = g.current;
    Log("tbc: no attack cursor over %s: %s has used its action", Who(id).c_str(), Who(g.current).c_str());
  }
  return false;
}

void FillHover(HoverView* v) {
  int wx = 0, wy = 0;
  if (g.hover_at.x >= 0) {
    wx = g.hover_at.x, wy = g.hover_at.y;  // test probe PSTF_HoverAt
  } else if (!engine::CursorWorld(&wx, &wy)) {
    return;
  }
  std::vector<int32_t> cand;
  if (g.running) {
    for (int32_t id : g.in) {
      engine::SpriteInfo o;
      if (engine::GetSprite(id, &o) && o.alive && o.renderable) cand.push_back(id);
    }
  } else {
    for (const auto& s : engine::AllSprites())
      if (s.area == g.area && s.alive && s.renderable) cand.push_back(s.id);
  }
  // Whom a click would select or attack: the engine's pick (inside the selection circle). The probe point asks
  // the engine's own hit test (CGameSprite::IsOver) of each candidate instead.
  int32_t picked = -1;
  if (g.hover_at.x >= 0) {
    for (int32_t c : cand)
      if (engine::SpriteIsOver(c, wx, wy)) {
        picked = c;
        break;
      }
  } else {
    picked = engine::PickedId();
  }
  const int32_t id = HoverPick(cand, picked);
  {
    static int32_t last = -2;
    if (id != last) {
      last = id;
      Log("tbc: hover card: %s (%s pick %X at %d,%d)", id == -1 ? "none" : Who(id).c_str(),
          g.hover_at.x >= 0 ? "probe IsOver" : "engine", static_cast<unsigned>(picked), wx, wy);
    }
  }
  if (id == -1) return;
  engine::SpriteInfo o;
  if (!engine::GetSprite(id, &o)) return;
  v->on = true;
  v->fight = g.running;
  v->card = HoverCardShows(g.hover_card, g.running);
  if (v->card) g.card_id = id;
  v->name_ref = o.name_ref;
  v->name = o.name_ref < 0 ? WhoShown(id) : Who(id);  // no string: the card shows this text (a made character: its own name)
  v->hp = o.hp;
  v->max_hp = o.max_hp;
  v->icons = ShownStatuses(id, kStatusHoverPx, kHoverIcons);
  v->level = HoverLevel(engine::DerivedStat(id, 34), engine::DerivedStat(id, 68), engine::DerivedStat(id, 69));  // LEVEL, LEVEL2, LEVEL3
  if (v->level < 0 || v->level > 99 || !g.hover_level) v->level = 0;  // 0 = not shown
  uint8_t cls = 0, spec = 0;
  engine::SpriteClass(id, &cls, &spec);
  if (g.hover_sub) v->sub = HoverSubtitle(cls, o.ea, PartySlot(id) >= 0);
  // Who would swing: in a fight the party member whose turn it is (else the leader, for the chance on the card); in real
  // time the first selected party member (with none selected nobody would attack: no chance shown).
  int32_t me = -1;
  if (g.running) {
    const Combatant* c = g.dir->Find(id);
    v->foe = c && c->r.side == Side::Hostile;
    me = PartyTurn() ? g.current : (g.party.empty() ? -1 : g.party[0]);
  } else {
    v->foe = o.alive && IsHostileEa(o.ea) && PartySlot(id) < 0;
    me = RealTimeAttacker();
  }
  engine::CombatStats a, t;
  if (v->foe && me != -1 && engine::GetCombatStats(me, &a) && engine::GetCombatStats(id, &t)) {
    const int armed = HitThac0(me, id);  // Trip, or a weapon action: its first roll
    a.thac0 += armed;
    v->ac = t.ac;
    v->needs = NeedsToHit(a.thac0, t.ac);
    v->chance = HitChancePercent(a.thac0, t.ac);
    // The engine's own answer (a dry run of its Hit), asked again when the pair changes or every quarter second.
    static int32_t hit_me = -1, hit_id = -1;
    static uint32_t hit_t0 = 0;
    static int hit_natural = 0, hit_armed = 0;
    const uint32_t hit_now = plat::Ticks32();
    if (g.hover_engine && (me != hit_me || id != hit_id || armed != hit_armed || hit_now - hit_t0 >= 250)) {
      hit_natural = engine::HitNeeds(me, id);
      hit_me = me, hit_id = id, hit_armed = armed, hit_t0 = hit_now;
    }
    const int natural = g.hover_engine ? hit_natural : 0;
    if (natural) v->chance = HitChanceNatural(natural);
    const int64_t target_state = engine::SpriteState(id);
    if (target_state >= 0 && (target_state & kCondHelpless)) v->chance = 100;  // Hit: no roll (combat.h RollEvent::sure)
    // BG3: "80%" next to the attack cursor while no spell/item is being aimed: on a party member's own turn in a fight,
    // for the selected party member in real time ([tbc] realtime_hit_chance)
    const bool who_ok = (g.running ? PartyTurn() && OrdersOk() : g.rt_hit_chance) &&
                        (!g.cursor_action || AttackCursorShows(g.running, PartyTurn(), g.econ.action_used));
    v->aim = who_ok && HitChanceCursor(engine::GameCursorState(), engine::GameCursorMode()) &&
             engine::WorldToUi(wx, wy, &v->cur_x, &v->cur_y);
    if (v->aim) v->px_w = GameClientWidth();
    static int32_t logged = -1, logged_me = -1;
    if (v->aim && (logged != id || logged_me != me)) {
      logged = id, logged_me = me;
      Log("tbc: hover %s: %d%% to hit for %s%s (natural %d+ by the engine's Hit; THAC0 %d vs AC %d alone needs %d, %d%%)",
          Who(id).c_str(), v->chance, Who(me).c_str(), g.running ? "" : " (real time, selected)", natural, a.thac0, t.ac,
          v->needs, HitChancePercent(a.thac0, t.ac));
    }
  }
}

// Every frame (all screens): our menus on the stack where they belong; on the world screen and the menu
// screens, the status icons next to the portraits (4 times a second) and the hover card (world only).
void UpdateStatusHud(engine::Screen scr) {
  if (!g.hud) return;
  std::string code = std::string(g.turn_based ? "pstfTurnBased = true" : "pstfTurnBased = false") +
                     (g.round_title ? " pstfRoundTitle = true" : " pstfRoundTitle = false") +
                     " if pstfHudGuard then pstfHudGuard() end";
  if (!g.running) code += g.maneuvers ? " if pstfMv then pstfMv.on = true pstfMv.acts = nil end" : " if pstfMv then pstfMv.on = false pstfMv.acts = nil end";
  const bool world = scr == engine::Screen::World;
  if (world || scr == engine::Screen::Other) {
    const uint32_t ms = plat::Ticks32();
    if (ms - g.status_t0 >= 250 || g.status_t0 == 0 || world) {
      if (ms - g.status_t0 >= 250 || g.status_t0 == 0) {
        g.status_t0 = ms | 1u;
        g.status_party.clear();
        for (int32_t id : engine::PartyIds()) g.status_party.push_back(ShownStatuses(id, kStatusPortraitPx, kStatusIcons));
      }
      HoverView h;
      g.card_id = -1;
      if (world) FillHover(&h);
      if (g.card_id != g.card_last) g.card_prev = g.card_last, g.card_t = plat::Ticks32(), g.card_last = g.card_id;
      code += " " + BuildStatusLua(g.status_party, h) + " pstfStatusLayout()";
    }
  }
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) {
    static int reported = 0;
    if (reported++ < 5) Log("tbc: status hud update failed: %s", err.c_str());
  }
}

void DrawOverlay() {
  if (engine::SceneShown(engine::WorldPassArea()) < 0.04f) return;  // a spell has turned the world black
  DrawMovementLine();
  DrawManeuverFx();
}

// --- walking into reach (approach.h): what the cursor points at, or the running order ------------------------------
struct Want {
  bool on = false;
  Reach reach;
  Pt at;                  // what it is about: a creature's feet or a point
  int32_t target = -1;    // that creature
  bool use = false;       // a spell or an item (else an attack)
  std::string what;       // log
};
Want UseWant(int32_t cur, const engine::AimedUse& u, int32_t target, Pt at) {
  Want w;
  if (!g.res || u.kind == engine::AimedUse::None || at.x < 0) return w;
  int range = -1, kind = 0;
  if (u.kind == engine::AimedUse::Spell) {
    // The first ability's range: the few spells whose range grows with the level start at 30 or more, and the line of
    // sight ends at 28 cells (CheckLOS: 448 px) anyway.
    const SpellFacts* f = g.res->Spell(u.res);
    if (f) range = f->range, kind = f->target;
    w.reach = SpellReach(range);
  } else {
    const ItemFacts* f = g.res->Item(u.res);
    if (f && u.ability < static_cast<int>(f->abilities.size()))
      range = f->abilities[static_cast<size_t>(u.ability)].range, kind = f->abilities[static_cast<size_t>(u.ability)].target;
    w.reach = ItemReach(range, PersonalSpace(cur), target != -1 ? PersonalSpace(target) : 0);
  }
  if (range < 0 || kind == 5 || kind == 7) return w;             // unknown, or on itself
  if ((kind == 1 || kind == 3) && target == -1) return w;        // it needs a creature
  w.on = true, w.use = true, w.at = at, w.target = target, w.what = u.res;
  return w;
}
Want AttackWant(int32_t cur, int32_t target) {
  Want w;
  engine::SpriteInfo t;
  if (!g.res || target == -1 || target == cur || !engine::GetSprite(target, &t)) return w;
  int range = kMeleeRangeField, ability = 0;
  bool ranged = false;
  std::string res;
  if (engine::SelectedWeapon(cur, &res, &ability)) {
    const ItemFacts* f = g.res->Item(res);
    if (f && ability < static_cast<int>(f->abilities.size())) {
      range = f->abilities[static_cast<size_t>(ability)].range;
      ranged = f->abilities[static_cast<size_t>(ability)].type == 2;
    }
  }
  w.reach = AttackReach(range, ranged, PersonalSpace(cur), PersonalSpace(target), engine::InAttackRound(cur));
  w.on = true, w.at = {t.x, t.y}, w.target = target, w.what = "attack";
  return w;
}
bool CanFrom(int32_t cur, const Want& w, Pt p) {
  return WithinReach(w.reach, p, w.at) && (!w.reach.sight || engine::SeesPoint(cur, p.x, p.y, w.at.x, w.at.y));
}
CellFn HitTest(int32_t cur, int32_t target) {
  Want w = AttackWant(cur, target);
  engine::SpriteInfo t;
  if (!w.on) {  // no item data: a melee weapon's reach
    if (!engine::GetSprite(target, &t)) return [](int, int) { return false; };
    w.reach = AttackReach(kMeleeRangeField, false, PersonalSpace(cur), PersonalSpace(target), false);
    w.at = {t.x, t.y};
  } else if (engine::InAttackRound(cur)) {
    w.reach.cells -= kRangeFudge;
  }
  const Grid grid;
  return [cur, w, grid](int x, int y) {
    return CanFrom(cur, w, {x * grid.sx + grid.sx / 2, y * grid.sy + grid.sy / 2});
  };
}
bool HitsFromHere(int32_t cur, const engine::SpriteInfo& s, int32_t target) {
  engine::SpriteInfo t;
  if (!engine::GetSprite(target, &t) || !t.alive || t.area != s.area) return false;
  const Want w = AttackWant(cur, target);
  if (w.on) return CanFrom(cur, w, {s.x, s.y});
  return InReach(s.x, s.y, t.x, t.y, ReachCells(kMeleeRangeField, PersonalSpace(cur), PersonalSpace(target)));
}
// The order it runs now.
Want OrderWant(int32_t cur, const engine::SpriteInfo& me) {
  engine::SpriteInfo t;
  const int32_t target = me.target != -1 && engine::GetSprite(me.target, &t) ? me.target : -1;
  if (IsAttackAction(me.action)) return AttackWant(cur, target);
  const engine::AimedUse u = engine::OrderedUseOf(cur);
  if (u.kind == engine::AimedUse::None) return {};
  if (me.action == 95 || me.action == 192 || me.action == 97) {  // SpellPoint, SpellPointNoDec, UseItemPoint
    Pt p;
    engine::OrderedPoint(cur, &p.x, &p.y);
    return UseWant(cur, u, -1, p);
  }
  return target == -1 ? Want{} : UseWant(cur, u, target, {t.x, t.y});
}
constexpr int kModeAttack = 12, kModeTalk = 18, kModePick = 24, kModeThief = 28;  // CGameSprite::OnActionButton win 1403D52D0
// What a click would do now: use the spell or item in hand there, attack the foe there. *creature: it points at someone.
Want HoverWant(int32_t cur, bool* creature) {
  Pt at;
  int32_t picked = -1;
  if (g.preview_at.x >= 0) {  // test probe PSTF_PreviewAt
    at = g.preview_at;
    for (int32_t id : g.in)
      if (id != cur && engine::SpriteIsOver(id, at.x, at.y)) {
        picked = id;
        break;
      }
  } else {
    if (!engine::CursorWorld(&at.x, &at.y)) return {};
    picked = engine::PickedId();
  }
  engine::SpriteInfo t;
  if (picked == -1 || !engine::GetSprite(picked, &t)) picked = -1;
  *creature = picked != -1;
  if (g.econ.action_used) return {};
  const int mode = engine::GameCursorMode();
  if (engine::GameCursorState() == 0) {
    const Combatant* c = picked != -1 && g.dir ? g.dir->Find(picked) : nullptr;
    return c && c->r.side == Side::Hostile && t.alive ? AttackWant(cur, picked) : Want{};
  }
  if (mode == kModeAttack) return AttackWant(cur, picked);
  if (mode == kModeTalk || mode == kModePick || mode == kModeThief) return {};
  const engine::AimedUse u = engine::AimedUseOf(cur);
  const Want w = UseWant(cur, u, picked, picked != -1 ? Pt{t.x, t.y} : at);
  static std::string logged;
  const std::string say = "aims " + (u.res.empty() ? std::string("nothing known") : u.res) + " (button type " + std::to_string(u.type) +
                          ", cursor mode " + std::to_string(mode) + ") at " + (picked == -1 ? "the ground" : Who(picked)) +
                          (w.on ? ": range " + std::to_string(w.reach.limit ? w.reach.cells : -1) : ": no range to show");
  if (say != logged) {
    logged = say;
    Log("tbc: %s %s", Who(cur).c_str(), say.c_str());
  }
  return w;
}
// The walk from where it stands until it can do it (cached until it, the target or the order changes).
const Approach& PlanApproach(int32_t cur, const engine::SpriteInfo& me, const Want& w) {
  static std::string key;
  static Approach plan;
  char b[96];
  std::snprintf(b, sizeof b, "%X %d,%d %X %d,%d %d %d ", static_cast<unsigned>(cur), me.x, me.y, static_cast<unsigned>(w.target),
                w.at.x / 8, w.at.y / 6, w.reach.cells, g.preview_goal.x);
  if (key == b + w.what) return plan;
  key = b + w.what;
  const auto can = [&](Pt p) { return CanFrom(cur, w, p); };
  plan = WalkIntoReach({me.x, me.y}, {}, can);
  if (!plan.reached) {
    const engine::SearchMapLift lift(w.target);  // the target itself is no obstacle on the way to it
    std::vector<Pt> pts = PreviewWay(cur, {me.x, me.y}, w.at);
    if (pts.empty()) {  // a point nobody can stand on (a pit, a wall): as near as it gets
      const std::vector<Pt> cells = PreviewCells(cur, {me.x, me.y}, w.at, true, true);
      if (cells.size() > 1) pts = PreviewPoints(cells, {cells.back().x * 16 + 8, cells.back().y * 12 + 6});
    }
    plan = WalkIntoReach({me.x, me.y}, pts, can);
  }
  static std::string logged;  // once per target and answer, not for every px of the mouse
  const std::string say = Who(cur) + w.what + std::to_string(w.target) + (TooFar(plan, g.econ.move_ft) ? "f" : plan.pts.empty() ? "r" : "w");
  if (say == logged) return plan;
  logged = say;
  Log("tbc: %s: %s at %d,%d (%s): reach %d cells, %s, %.1f ft to walk, %.1f ft left%s", Who(cur).c_str(), w.what.c_str(), w.at.x,
      w.at.y, w.target == -1 ? "point" : Who(w.target).c_str(), w.reach.limit ? w.reach.cells : -1,
      plan.reached ? (plan.pts.empty() ? "in reach" : "walks into reach") : "no way into reach", plan.feet, g.econ.move_ft,
      TooFar(plan, g.econ.move_ft) ? ": too far" : "");
  return plan;
}
// A party member's cast or item use starts its walk: would it get into reach with the feet it has? Asked once per walk. An
// attack walks as near as it can instead.
bool OrderTooFar(int32_t cur, const engine::SpriteInfo& s) {
  if (!s.has_path || !(IsCastAction(s.action) || IsUseItemAction(s.action))) {
    g.order_checked = {-1, -1};
    return false;
  }
  const auto path = engine::PathPoints(cur);
  if (path.empty() || path.back() == g.order_checked) return false;
  g.order_checked = path.back();
  const Want w = OrderWant(cur, s);
  if (!w.on) return false;
  std::vector<Pt> pts;
  for (const auto& p : path) pts.push_back({p.first, p.second});
  const Approach a = WalkIntoReach({s.x, s.y}, pts, [&](Pt p) { return CanFrom(cur, w, p); });
  const bool too = TooFar(a, g.econ.move_ft);
  Log("tbc: %s: order %s at %d,%d: %.1f ft to walk into reach (%d cells), %.1f ft left: %s", Who(cur).c_str(), w.what.c_str(),
      w.at.x, w.at.y, a.feet, w.reach.limit ? w.reach.cells : -1, g.econ.move_ft, too ? "too far" : "walks");
  return too;
}

// --- the player's click against what comes of it (order_watch.h) ----------------------------------------------------
// combat.log: CLICK = what was clicked and the line shown for it, WALKED = what came of it, ODD = the two do not agree.
// An odd one also goes to logs\odd_orders.log, which a new game start does not empty: the last lines of the combat log and
// where everybody stood.
std::string PtText(Pt p) { return std::to_string(p.x) + "," + std::to_string(p.y); }
std::string PtsFew(const std::vector<Pt>& v, size_t most = 12) {
  std::string out;
  const size_t step = v.size() > most ? (v.size() + most - 1) / most : 1;
  for (size_t i = 0; i < v.size(); i += step) out += PtText(v[i]) + " ";
  if (!v.empty() && (v.size() - 1) % step) out += PtText(v.back()) + " ";
  return out;
}
std::string OrderText(const ClickedOrder& o) {
  return std::string(OrderKindName(o.kind)) + (o.target != -1 ? " " + Name(o.target) : "") + " at " + PtText(o.at);
}
void SayOdd(int32_t cur, const std::vector<OddNote>& odd) {
  for (const OddNote& n : odd) {
    std::string t = Name(cur) + ": " + OddName(n.what);
    char ft[48];
    std::snprintf(ft, sizeof ft, " (%.1f ft)", n.feet);
    if (n.feet > 0) t += ft;
    if (n.what == Odd::OtherTarget || n.what == Odd::OtherOrder)
      t += std::string(": ") + OrderKindName(n.kind) + (n.target != -1 ? " " + Name(n.target) : "");
    t += ", at " + PtText(n.at) + "; clicked: " + OrderText(g.order_watch.Order());
    ++g.odd_orders;
    g.odd_last = t;
    CLog("ODD", t);
    Log("tbc: odd order: %s", t.c_str());
  }
}
void WriteOddBlock(int32_t cur);
void FinishOrder(int32_t cur) {
  const OrderWatch& w = g.order_watch;
  char b[128];
  std::snprintf(b, sizeof b, " walked %.1f ft (shown %.1f), at most %.1f ft off the line, %s; way ", w.Walked(),
                w.Order().shown ? w.Order().feet : -1.0, w.Farthest(),
                w.Struck() ? "struck" : w.Started() ? "no blow struck" : "nothing started");
  CLog("WALKED", Name(cur) + b + PtsFew(w.Trace(), 20) + "| clicked: " + OrderText(w.Order()));
  if (w.AnyOdd()) WriteOddBlock(cur);
}
// logs\odd_orders.log: what led up to it and where everybody stood.
void WriteOddBlock(int32_t cur) {
  FILE* f = plat::OpenLogFile(plat::Local(plat::ExeDir() + "\\pst_forever\\logs\\odd_orders.log").string(), true);
  if (!f) return;
  const std::time_t now = std::time(nullptr);
  char day[32] = "";
#ifdef _MSC_VER
#pragma warning(suppress : 4996)  // localtime: game thread only
#endif
  std::strftime(day, sizeof day, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
  std::fprintf(f, "=== %s, area %s, %s\n", day, engine::ActorAreaRes(cur).c_str(), Name(cur).c_str());
  for (const std::string& l : g.clog_last) std::fprintf(f, "%s\n", l.c_str());
  std::fprintf(f, "line shown: %s\n", PtsFew(g.order_watch.Order().line, 40).c_str());
  for (int32_t id : g.in) {
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    std::fprintf(f, "  %s at %d,%d hp %d/%d script name %s%s\n", Name(id).c_str(), o.x, o.y, o.hp, o.max_hp,
                 engine::ScriptName(id).c_str(), PartySlot(id) >= 0 ? " party" : "");
  }
  std::fputc('\n', f);
  std::fclose(f);
}
void WatchOrder(int32_t cur, const engine::SpriteInfo& s, double moved) {
  OrderWatch& w = g.order_watch;
  if (!w.On()) return;
  if (!g.econ.party || TurnLocked() || !s.alive) w.Excuse();
  engine::SpriteInfo t;
  std::vector<Pt> way;
  if (s.has_path)
    for (const auto& p : engine::PathPoints(cur)) way.push_back({p.first, p.second});
  OrderWatch::In in;
  in.at = {s.x, s.y};
  in.moved = moved;
  in.kind = OrderKindOf(s.action);
  in.target = IsPointAction(s.action) ? -1 : s.target;
  in.path = s.has_path || engine::PathPending(cur);
  in.acted = g.econ.action_used;
  in.detour = g_sw.detour.Active(cur);
  in.target_alive = w.Order().target == -1 || (engine::GetSprite(w.Order().target, &t) && t.alive);
  in.way = &way;
  std::vector<OddNote> odd;
  const bool over = w.Step(in, &odd);
  SayOdd(cur, odd);
  if (over) FinishOrder(cur);
}
// Every walk in a turn (walk_log.h): combat.log WAY = one that went as it should, STUTTER = it stopped on the way, turned
// round or took another way than it set off on. A player's own one of these goes to odd_orders.log as well.
void SayWalk(int32_t cur, const WalkLog::Report& r) {
  if (r.feet < 1.0) return;
  ++g_walks.walks;
  char b[160];
  std::snprintf(b, sizeof b, " walked %.1f ft in %d ticks", r.feet, r.ticks);
  std::string t = Name(cur) + b + " (" + std::to_string(r.stood) + " without a step" +
                  (r.held ? ", " + std::to_string(r.held) + " held by an attack of opportunity)" : ")");
  if (r.Smooth()) return CLog("WAY", t + ": no stops, at most " + std::to_string(static_cast<int>(r.off_ft + 0.5)) + " ft off its way");
  for (const WalkLog::Pause& p : r.pauses) {
    ++g_walks.stops;
    g_walks.longest = std::max(g_walks.longest, p.ticks);
    t += "; stood " + std::to_string(p.ticks) + " ticks at " + PtText(p.at) + " (" + WalkLog::WhyName(p.why) + ")";
  }
  if (r.Slow()) t += "; many short stops";
  if (r.turned_back) {
    g_walks.back += r.turned_back;
    t += "; turned round " + std::to_string(r.turned_back) + "x, last at " + PtText(r.back_at);
  }
  if (r.off_ft > kOffWayFt) {
    ++g_walks.off;
    std::snprintf(b, sizeof b, "; left its way by %.1f ft at %d,%d (%d new paths)", r.off_ft, r.off_at.x, r.off_at.y, r.ways);
    t += b;
  }
  ++g_walks.bad;
  g_walks.last = t;
  CLog("STUTTER", t);
  Log("tbc: walk: %s", t.c_str());
  if (g.econ.party && !TurnLocked()) WriteOddBlock(cur);
}
void WatchWay(int32_t cur, const engine::SpriteInfo& s, int dt, double moved) {
  std::vector<Pt> way;
  if (s.has_path)
    for (const auto& p : engine::PathPoints(cur)) way.push_back({p.first, p.second});
  WalkLog::In in;
  in.at = {s.x, s.y}, in.ticks = dt, in.moved = moved;
  in.path = s.has_path, in.pending = engine::PathPending(cur);
  in.detour = g_sw.id == cur && g_sw.detour.Active(cur);
  in.held = AooHolds(cur) || g.hold_current;
  in.way = &way;
  WalkLog::Report r;
  if (g.walk_log.Step(in, &r)) SayWalk(cur, r);
}
void EndWalkLog(int32_t cur) {
  WalkLog::Report r;
  if (g.walk_log.End(&r)) SayWalk(cur, r);
}
void EndOrderWatch(int32_t cur) {
  if (g.order_watch.End()) FinishOrder(cur);
}
// The left button as SDL delivers it, before the engine takes the click: its pick is the one the click will use.
void OnMouseButton(const engine::MouseEvent& e) {
  if (e.kind != 2 || e.button != 1 || !g.running || g.remote || !g.econ.party || !HasFocus()) return;
  if (engine::ActiveScreen() != engine::Screen::World) return;
  if (engine::CursorOverUi()) return g.order_watch.Excuse();  // a slot of the hotbar may be an order of its own
  engine::SpriteInfo me, t;
  if (!OrdersOk() || g.aiming || !engine::GetSprite(g.current, &me)) return;
  ClickedOrder o;
  if (!engine::CursorWorld(&o.at.x, &o.at.y)) return;
  o.from = {me.x, me.y};
  const int32_t picked = engine::PickedId();
  const bool creature = picked != -1 && engine::GetSprite(picked, &t);
  const int mode = engine::GameCursorMode();
  if (engine::GameCursorState() == 0) {
    if (picked == -1) {
      o.kind = OrderKind::Move;
    } else {
      const Combatant* c = creature && g.dir ? g.dir->Find(picked) : nullptr;
      if (!c || c->r.side != Side::Hostile || !t.alive) return;  // selects, talks, opens
      o.kind = OrderKind::Attack;
    }
  } else if (mode == kModeAttack) {
    if (!creature) return;
    o.kind = OrderKind::Attack;
  } else if (mode == kModeTalk || mode == kModePick || mode == kModeThief) {
    return;
  } else {
    o.kind = OrderKind::Use;
  }
  if (creature) o.target = picked, o.at = {t.x, t.y};
  std::string showed = "no line shown";
  if (g.shown_id == g.current) {
    const ClickedOrder& w = g.shown;
    const bool same = w.kind == o.kind && (o.kind == OrderKind::Move || w.target == -1 ? FeetBetween(w.at.x, w.at.y, o.at.x, o.at.y) < 3.0
                                                                                       : w.target == o.target);
    char b[64];
    std::snprintf(b, sizeof b, "%.1f ft shown%s: ", w.feet, w.far ? ", too far" : "");
    if (same) o.shown = true, o.line = w.line, o.feet = w.feet, o.far = w.far, showed = b + PtsFew(w.line);
    else showed = "the line was still for: " + OrderText(w);
  }
  EndWalkLog(g.current);
  EndOrderWatch(g.current);
  ++g.clicks;
  g.click_tick = NowTick();
  g.order_watch.Clicked(o);
  CLog("CLICK", Name(g.current) + " at " + PtText(o.from) + ": " + OrderText(o) + "; " + showed);
}
// PSTF_WalkLog([reset]) -> walks, how many were not smooth, stops, longest stop in ticks, turned round, left their way, the last
// one's text.
int __cdecl LuaWalkLog(engine::LuaState* L) {
  if (engine::LuaNumberArg(L, 1, 0) != 0) g_walks = {};
  for (int v : {g_walks.walks, g_walks.bad, g_walks.stops, g_walks.longest, g_walks.back, g_walks.off}) engine::LuaPushNumber(L, v);
  engine::LuaPushString(L, g_walks.last.c_str());
  return 7;
}
// PSTF_OrderWatch() -> clicks watched, odd ones, the last odd one's text, 1 while an order is watched.
int __cdecl LuaOrderWatch(engine::LuaState* L) {
  engine::LuaPushNumber(L, g.clicks);
  engine::LuaPushNumber(L, g.odd_orders);
  engine::LuaPushString(L, g.odd_last.c_str());
  engine::LuaPushNumber(L, g.order_watch.On() ? 1 : 0);
  return 4;
}

// Only the party member whose turn it is may be selected (none on other turns): the engine's own
// selection calls, every frame, undo a click on another portrait or creature. Nobody while the player may give no orders
// (TurnLocked, or an action still running): with an empty selection the engine itself drops every click, hotbar slot and key.
// In a party group a click on another member (its portrait, its body, the engine's own keys) gives it the orders.
void LockSelection() {
  if (PartyGroup() && !engine::IsSelected(g.current)) {
    const auto hit = std::find_if(g.party.begin(), g.party.end(), [](int32_t id) { return engine::IsSelected(id); });
    if (hit != g.party.end()) SwitchByPlayer(*hit, "selected", false);
  }
  const int32_t allowed = PartyTurn() && OrdersOk() ? g.current : -1;
  for (int32_t id : g.party) {
    if (engine::IsSelected(id) != (id == allowed)) {
      Log("tbc: selection locked to %s", allowed == -1 ? "nobody" : Who(allowed).c_str());
      // the target cursor of a spell with missiles left came up while nobody was selected: it stays
      engine::SelectOnly(allowed, false, allowed != -1 && g.aiming);
      g.bar_t0 = 0;  // the hotbar is collected again
      return;
    }
  }
}

// The turn order cards (card_fx.h): each combatant's card in the order, grey while its turn is done or it cannot act,
// its statuses under it; a dead one fills red, falls and fades, then its gap closes (CardRow keeps it that long).
void FillCards(HudView* v, uint32_t now) {
  if (g.card_fight != g.fights) {
    g.card_fight = g.fights;
    g.card_row.Reset();
    g.card_in.Reset();
    g.card_seen.clear();
    g.card_grey_why.clear();
    g.card_icons.clear();
    g.card_icons_t = 0;
  }
  const bool icons_due = g.card_statuses && (g.card_icons_t == 0 || now - g.card_icons_t >= 250);
  if (icons_due) g.card_icons_t = now | 1u, g.card_icons.clear();
  std::vector<int32_t> ids;
  std::vector<double> want;
  std::vector<bool> dead, active;
  const bool group = PartyGroup();  // the one with the orders has the big card, the others who act a bronze rim
  for (int32_t id : g.dir->Order()) {
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    const Combatant* c = g.dir->Find(id);
    HudCard card;
    card.id = id;
    card.bestiary = o.bestiary;
    card.picture = chargen::CardPicture(engine::SpriteAnimId(id));
    card.name_ref = o.name_ref;
    card.name = Who(id);
    card.hp = o.hp;
    card.max_hp = o.max_hp;
    card.foe = c && c->r.side == Side::Hostile;
    const bool acts = IsActing(id);
    card.ready = acts && group && id != g.focus;
    card.active = acts && !card.ready;
    if (card.ready)
      for (const Turn& t : g.mates) card.can_switch = card.can_switch || (t.current == id && Commandable(t));
    card.done = c && c->done_this_round;
    const int64_t state = engine::SpriteState(id);
    const bool is_dead = !o.alive || o.hp <= 0 || (state >= 0 && (state & kCondDead));
    if (g.card_grey) {
      const std::string why = is_dead ? "" : CardGreyWhy(acts, card.done, state, g.poses.count(id) > 0 || g.asleep.count(id) > 0);
      card.grey = !why.empty();
      auto& said = g.card_grey_why[id];
      if (why != said) {
        if (!why.empty()) ++g.card_greys;
        Log("tbc: turn order card of %s: %s", Who(id).c_str(), why.empty() ? "in colour" : ("grey, " + why).c_str());
        said = why;
      }
    } else {
      card.dim = card.done && !acts;
    }
    if (g.card_statuses && !is_dead) {
      auto it = g.card_icons.find(id);
      if (it == g.card_icons.end()) it = g.card_icons.emplace(id, ShownStatuses(id, kCardIconPx, kCardIcons)).first;
      card.icons = it->second;
    }
    double lost = card.max_hp > 0 ? 1.0 - std::clamp(double(card.hp) / card.max_hp, 0.0, 1.0) : 0.0;
    if (is_dead) lost = 1.0;
    ids.push_back(id);
    want.push_back(lost);
    dead.push_back(is_dead);
    active.push_back(card.active && !is_dead);
    g.card_seen[id] = card;
  }
  const bool animate = g.card_death && g.card_falls;
  if (animate) {
    for (int32_t id : g.card_row.Shown()) {
      if (std::find(ids.begin(), ids.end(), id) != ids.end()) continue;
      engine::SpriteInfo o;
      const int64_t state = engine::SpriteState(id);
      if (engine::GetSprite(id, &o) && (!o.alive || o.hp <= 0 || (state >= 0 && (state & kCondDead)))) g.card_row.Died(id, now);
    }
  }
  for (const CardShown& s : g.card_row.Step(ids, want, dead, now, animate, active)) {
    const auto seen = g.card_seen.find(s.id);
    if (seen == g.card_seen.end()) continue;
    HudCard card = seen->second;
    card.big = s.big;
    if (s.dying) {
      card.dying = true;
      card.red = s.look.red, card.fall = s.look.fall, card.alpha = s.look.alpha, card.slot = s.look.slot;
      card.grey = card.dim = false;
      card.icons.clear();
    } else {
      card.red = s.red;
    }
    v->cards.push_back(std::move(card));
  }
  const bool dice = g.ini_banner && (g.ini_on || !g.ini_pending.empty());  // the row waits for the initiative dice
  if (!dice) {
    std::vector<int32_t> row;
    for (const HudCard& c : v->cards) row.push_back(c.id);
    // without the in-between frames a frame lasts a whole tick and has the time
    const std::vector<bool> in = g.card_in.Step(row, engine::InterpActive() ? 1 : 0);
    for (size_t i = 0; i < in.size(); ++i) v->cards[i].wait = !in[i];
  }
  for (int32_t id : g.card_row.TakeStarted()) {
    ++g.card_deaths;
    Log("tbc: turn order card of %s: dies, fills red, falls at +%u ms, its place closes by +%u ms", Who(id).c_str(),
        kCardDeadHoldMs, kCardDeathMs);
  }
  if (g.card_seen.size() > 64) {  // keep only what the row may still show
    for (auto it = g.card_seen.begin(); it != g.card_seen.end();)
      it = std::find_if(v->cards.begin(), v->cards.end(), [&](const HudCard& c) { return c.id == it->first; }) == v->cards.end()
               ? g.card_seen.erase(it)
               : std::next(it);
  }
}

void UpdateHud(uint32_t now) {
  if (!g.hud || !g.running) return;
  HudView v;
  v.on = true;
  v.hide_journal = g.hide_journal;
  v.moves_only = g.moves_only;
  v.round = g.dir->Round();
  FillCards(&v, plat::Ticks32());  // the card clock is wall time: CardFrame runs between the ticks
  const bool locked = TurnLocked();
  const bool orders = OrdersOk();
  v.party_turn = PartySlot(g.current) >= 0 && !locked;  // also with party AI (tests, demos)
  v.locked = locked;
  v.busy = v.party_turn && !orders;
  v.can_end = !TurnLocked() && (!g.turn_lock || !g.econ.party || MayEndTurn(g.control, g.hold));
  v.init_roll = g.ini_banner && (g.ini_on || !g.ini_pending.empty());
  FillDice(&v);
  v.slot = PartySlot(g.current);
  if (PartyGroup())
    for (const Turn& t : g.mates)
      if (Commandable(t)) v.switch_to.push_back(PartySlot(t.current));
  v.move_ft = g.econ.move_ft;
  v.max_ft = g.econ.max_ft;
  v.action_used = g.econ.action_used;
  v.acting = g.econ.acting;
  v.attacks_left = g.econ.want_swings > 0 ? g.econ.SwingsLeft() : -1;
  v.attacks_round = g.econ.want_swings;
  {
    const uint32_t ms = plat::Ticks32();
    g.floats.erase(std::remove_if(g.floats.begin(), g.floats.end(), [&](const State::Float& f) {
                     return static_cast<int32_t>(f.until - ms) <= 0;
                   }), g.floats.end());
    for (const auto& f : g.floats) {
      engine::SpriteInfo o;
      if (!engine::GetSprite(f.id, &o)) continue;
      int wx = o.x, wy = o.y, ux = 0, uy = 0;
      engine::InterpDrawPos(f.id, &wx, &wy);
      if (!engine::WorldToUi(wx, wy - 90, &ux, &uy)) continue;  // above its head
      v.floats.push_back({ux, uy, f.text});
    }
  }
  if (now < g.notice_until) v.msg = g.notice;
  else if (g.remote && PartySlot(g.current) >= 0)
    v.msg = Txf(T::tbc_turn_player, {WhoShown(g.current)});
  else if (g.confused && PartySlot(g.current) >= 0)
    v.msg = Txf(T::tbc_turn_confused, {WhoShown(g.current)});
  else if (locked && !g.unsettled && !g.handed)
    v.msg = Txf(g.control == Control::Helpless ? T::tbc_turn_lost : T::tbc_turn_own, {WhoShown(g.current)});
  engine::SpriteInfo me;
  if (g.current != -1 && engine::GetSprite(g.current, &me)) {
    std::vector<Pt> nodes;
    for (const auto& p : engine::PathPoints(g.current)) nodes.push_back({p.first, p.second});
    g.line_preview = false;
    g.unreachable = false;
    const bool show = ShowPathLine(v.party_turn, me.action);
    g.aim_at = {-1, -1};
    g.line_far = false;
    Want order;
    if (g.too_far && g.econ.party && !locked && !nodes.empty()) order = OrderWant(g.current, me);
    if (order.on) {  // walking up to cast, use or attack: the line ends where it will stop
      nodes = WalkIntoReach({me.x, me.y}, nodes, [&](Pt p) { return CanFrom(g.current, order, p); }).pts;
      if (order.use) g.aim_at = order.at;
    } else if (!show) {
      nodes.clear();  // enemies' and allies' paths, and a caster's (path_line.h ShowPathLine)
    }
    // Aiming a spell, ability or item: no hover line (the engine's own path shows once the order
    // needs a walk, e.g. a touch spell out of reach).
    // Casting (spell or item, the spell still going off, its projectile in the air): no hover line until the
    // creature can do something again (path_line.h ShowMovePreview).
    PreviewGate gate;
    gate.show_line = show;
    gate.party = g.econ.party;
    gate.locked = !orders;
    gate.move_left = g.econ.MoveLeft();
    gate.acting = g.econ.acting;
    gate.cast_live = g.cast_live;
    gate.aiming = engine::GameCursorState() != 0;
    gate.since_flying = g.since_flying;
    Want want;
    gate.over_ui = g.econ.party && g.preview_at.x < 0 && engine::CursorOverUi();
    if (g.too_far && g.econ.party && orders && !gate.over_ui) {
      want = HoverWant(g.current, &gate.creature);
      gate.approach = want.on;
    }
    {  // logged when the reason changes on a party turn
      static std::string logged = "?";
      const std::string why = v.party_turn ? PreviewBlock(gate) : "-";
      v.preview_block = why;
      if (why != logged) {
        logged = why;
        if (v.party_turn)
          Log("tbc: hover preview for %s: %s (action %u)", Who(g.current).c_str(), why.empty() ? "on" : why.c_str(),
              static_cast<unsigned>(me.action));
      }
    }
    bool preview = false;
    g.shown_id = -1;
    if (nodes.empty() && ShowMovePreview(gate)) {
      if (want.on) {
        const Approach& plan = PlanApproach(g.current, me, want);
        nodes = plan.pts;
        v.too_far = g.line_far = TooFar(plan, g.econ.move_ft);
        g.line_preview = true;
        if (nodes.empty() && v.too_far) g.unreachable = true, g.cursor = want.at;
        if (want.use && !nodes.empty()) g.aim_at = want.at;
        if (v.too_far) engine::WorldToUi(want.at.x, want.at.y, &v.label_x, &v.label_y);
      } else {
        nodes = HoverPreview(me);
      }
      preview = !nodes.empty();
      if (want.on || preview) {  // what a click now is measured against (order_watch.h)
        g.shown_id = g.current;
        g.shown = ClickedOrder{};
        g.shown.kind = !want.on ? OrderKind::Move : want.use ? OrderKind::Use : OrderKind::Attack;
        g.shown.target = want.target;
        g.shown.from = {me.x, me.y};
        g.shown.at = want.on ? want.at : nodes.back();
        g.shown.line = nodes;
        g.shown.shown = true;
        g.shown.feet = PathFeet(g.shown.from, nodes);
        g.shown.far = v.too_far;
      }
    }
    // the walk under the cursor would leave a foe's reach: say so under the distance (BG3)
    const std::vector<int32_t> prov = preview ? PreviewProvokes(g.current, me, nodes) : std::vector<int32_t>{};
    v.provokes = !prov.empty();
    if (preview) {  // logged when the walker or the foes it would provoke change
      static std::string logged;
      std::string who;
      for (int32_t r : prov) who += (who.empty() ? "" : ", ") + Who(r);
      const std::string key = Who(g.current) + "|" + who;
      if (key != logged) {
        logged = key;
        Log("tbc: preview: %s walking to %d,%d %s", Who(g.current).c_str(), nodes.back().x, nodes.back().y,
            v.provokes ? ("provokes attacks of opportunity from " + who).c_str() : "provokes nothing");
      }
    }
    const Pt from{me.x, me.y};
    g.line.clear();
    if (!nodes.empty()) {
      g.line.push_back(from);
      g.line.insert(g.line.end(), nodes.begin(), nodes.end());
      v.path_ft = static_cast<int>(PathFeet(from, nodes) + 0.5);
      if (!v.too_far) engine::WorldToUi(nodes.back().x, nodes.back().y, &v.label_x, &v.label_y);
    }
  }
  // BG3 hotbar: every weapon, spell, quick item and ability of the active party member, collected from
  // the engine's own action bar states (selection is locked to it) at the turn start and every 1.5 s.
  std::string bar;
  if (v.party_turn && !v.busy && (g.bar_t0 == 0 || plat::Ticks32() - g.bar_t0 > 1500)) {
    g.bar_t0 = plat::Ticks32() | 1u;
    bar = " pstfBarCollect()";
  }
  if (!v.party_turn) bar = " pstfBar = {}";
  const std::string code = BuildHudLua(v) + " " + ManeuverLua() + bar +
                           " pstfTbcLayout()";
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) {
    static int reported = 0;
    if (reported++ < 5) Log("tbc: hud update failed: %s", err.c_str());
  }
}

void TestTick() {
  if (!g.test_tick) return;
  // Test scripts count these calls as "frames". With sub-tick interpolation the loop runs faster than
  // the world, so the test tick stays on the iterations that actually advanced the world.
  if (!engine::InterpTickFrame()) return;
  const std::string e = engine::LuaDoString("if pstfTestTick then pstfTestTick() end");
  if (!e.empty()) {
    Log("tbc: test tick error: %s", e.c_str());
    engine::LuaDoString("pstfTestTick = nil");
  }
}

// The duration audit's vanilla mode (-AllOff) drives a Lua test driver with combat off, where the combat
// OnTick that usually calls TestTick is not installed: give PSTF_TEST_TICK its own tick handler so the
// driver still gets a callback on every iteration that advances the world (TestTick checks that). Only the
// env var turns it on, which no player game sets, so an all-off game still behaves exactly like vanilla.
void TestTickCombatOff(uint64_t) { TestTick(); }

// Per world tick for a creature that acts: its lost turn, its projectiles, the spell it is casting.
void WatchCast(uint32_t dt, uint32_t now) {
  CheckLostTurn(dt);
  if (g.current != -1) {  // when the current creature's last projectile went (its effects arrive just after)
    engine::SpriteInfo cs;
    const bool up = engine::GetSprite(g.current, &cs) && CasterProjectiles(g.current, cs.area).flying > 0;
    g.since_flying = up ? 0 : std::min<uint32_t>(g.since_flying + dt, 1000);
  }
  if (g.current != -1 && g.keep_queue && !g.econ.party && !g.cast_done && g.current != g.nudged &&
      IsCastAction(g.clog_action)) {
    // A Spell its script queued after a spent one waits a whole casting aura (a round of its own ticks) before the
    // engine finds it spent too: Shilandra's list of five took four turns of nothing. The turn already limits it to
    // one cast, so the aura does not wait inside its turn: a spent spell fails at once, the next in the list goes.
    int32_t in_progress = 0;
    int16_t counter = -1;
    if (engine::CastState(g.current, &in_progress, &counter, nullptr) && !in_progress && counter >= 0 &&
        engine::CurrentSpell(g.current).empty()) {
      engine::SetCastAura(g.current, -1);
      CLog("QUEUE", Name(g.current) + ": casting aura " + std::to_string(counter) + " -> -1 (no cast yet this turn)");
    }
  }
  if (g.current != -1 && !g.cast_live && g.econ.action_used && IsCastAction(g.clog_action) &&
      !engine::CurrentSpell(g.current).empty())
    g.cast_live = true;  // a cast after another action took the turn's action (its patrol's first step)
  // The spell being cast now: parentless effects its projectile builds take it for their icon (status.h NoteCast).
  if (g.current != -1 && g.res &&
      ((g.econ.acting && IsCastAction(g.econ.act_action)) || g.cast_live)) {  // +0x47F8 outlives the cast
    const std::string res = engine::CurrentSpell(g.current);
    std::string& last_cast = g.cast_logged;
    if (res != last_cast) {
      Log("tbc: %s: spell being cast %s (parentless effects' fallback parent)", Who(g.current).c_str(),
          res.empty() ? "none" : res.c_str());
      last_cast = res;
    }
    if (!res.empty()) {
      g.cast_live = true;
    } else if (g.cast_live) {
      // Its spell went off. An AI's script may queue the next one at once (Spell; Spell; Spell with no Wait): one
      // cast per turn, the rest is its next turns' (the casting aura would start the next in about 2 s).
      g.cast_live = false;
      if (g.keep_queue && !g.econ.party && g.current != g.nudged && !g.cast_done) {
        g.cast_done = true;
        g.freeze_ai = true;
        CLog("QUEUE", Name(g.current) + ": its spell went off: its script waits for its next turn");
      }
    }
    if (!res.empty()) {
      const SpellFacts* f = g.res->Spell(res);
      g.orphans.NoteCast(res, f ? f->flags : 0, now);
      g.turn_cast_res = res, g.turn_cast_flags = f ? f->flags : 0;
    }
  } else if (g.current != -1 && !g.turn_cast_res.empty()) {
    // its projectile still on the way (Howl of Pandemonium's wind stuns the far ones seconds after the cast): what it
    // builds belongs to that spell too, until the projectile is gone
    engine::SpriteInfo cs;
    if (engine::GetSprite(g.current, &cs) && CasterProjectiles(g.current, cs.area).flying > 0)
      g.orphans.NoteCast(g.turn_cast_res, g.turn_cast_flags, now);
  }
}

#include "modules/tbc/party_ai.inl"

void ActingTick(uint32_t dt, uint32_t now);
void TurnOver(int32_t id, bool walked, bool swung, bool cast);

#include "modules/tbc/tbc_net.inl"

// The draw-only iterations between world ticks ([smooth] interpolation): the turn order cards move on (a dead card's
// fall, the red fills), nothing else.
void CardFrame() {
  if (!g.hud || !g.running || engine::ActiveScreen() != engine::Screen::World) return;
  HudView v;
  FillCards(&v, plat::Ticks32());
  const std::string code = "if pstfTbc.on then pstfTbc.cards = " + BuildCardsLua(v.cards) + " pstfTbcLayout() end";
  const std::string err = engine::LuaDoString(code.c_str());
  if (!err.empty()) {
    static int reported = 0;
    if (reported++ < 5) Log("tbc: turn order cards update failed: %s", err.c_str());
  }
}

// Effect round clock: nobody's timed effects or natural regeneration move with world time. Pausing takes a tick or two back
// (round_rules.h): they go back with the clock, as they moved on with it.
void HoldEffectClocks(uint32_t before, uint32_t now) {
  const int32_t step = HeldClockStep(before, now, net::Role() == NetRole::Guest);
  if (!step || !g.running || !g.round_effects || !engine::EffectClockInstalled()) return;
  for (int32_t id : g.in)
    if (net::Mine(id)) engine::ShiftEffectClock(id, step);
}

// A menu screen in a single player fight: the world stands still. The map screen starts the clock again by itself
// (CScreenMap::EngineActivated, lin 401860), and every change from one screen to the next takes a tick off it: nine of
// them looked like a loaded game and ended the fight. So the clock is followed here too, tick by tick.
void MenuTick() {
  if (!g.running) return;
  if (engine::HoldWorldTime()) Log("tbc: the world ran behind the menu screen: stopped");
  uint32_t now = 0;
  bool running = false;
  if (!engine::WorldTime(&now, &running) || (g.have_time && ClockSaysLoaded(g.last_time, now))) return;
  if (g.have_time) HoldEffectClocks(g.last_time, now);
  g.last_time = now;
  g.have_time = true;
}

void OnTick(uint64_t frame) {
  // With sub-tick interpolation the loop runs faster than the world: turn decisions, scans and the test
  // tick belong to the iterations that advanced the world, not to the extra draw-only ones.
  if (!engine::InterpTickFrame()) {
    CardFrame();
    return;
  }
  if (!g.running) TestTick();
  if (!g.running && g.rolls) TakeRolls();  // in a fight the turn code takes them
  SaveBannerTick();
  WatchStatuses();
  g.ct.Expire(plat::Ticks32());
  const engine::Screen scr = engine::ActiveScreen();
  UpdateStatusHud(scr);
  if (scr == engine::Screen::World && !g.item_later.empty()) {
    for (const auto& [id, name] : g.item_later)
      if (g.ctext && g.item_names) SayItem(id, name);
    g.item_later.clear();
  }
  // In multiplayer the world goes on behind a menu screen, so the fight does too; only the HUD waits.
  const bool menu = scr == engine::Screen::Other;
  if (menu && !net::Online()) {
    // Inventory, character sheet, journal, map...: the fight waits as it is (same turn, same order).
    if (g.running && !g.paused_screen) Log("tbc: fight waits while a menu screen is up");
    g.paused_screen = g.running;
    MenuTick();
    if (g.running) TestTick();  // tests drive the screens too
    return;
  }
  if (scr != engine::Screen::World && !menu) {
    EndFight("left the world screen");
    g.have_time = false;
    g.paused_screen = false;
    return;
  }
  if (g.paused_screen) {
    g.paused_screen = false;
    Log("tbc: back on the world screen, the fight goes on");
  }
  // Combat mode key (edge, world screen, our window focused) and the HUD button's request.
  {
    const bool down = !menu && g.mode_vk > 0 && plat::KeyDown(g.mode_vk) && OurWindowFocused();
    if (down && !g.mode_key_down) g.mode_request = g.turn_based ? 0 : 1, g.mode_how = "the combat mode key";
    g.mode_key_down = down;
    if (g.mode_request >= 0) {
      const bool on = g.mode_request == 1;
      g.mode_request = -1;
      SetTurnBased(on, g.mode_how, g.mode_save);
      g.mode_save = true;
    }
  }
  uint32_t now = 0;
  bool running = false;
  if (!engine::WorldTime(&now, &running)) return;
  const bool guest = net::Role() == NetRole::Guest;
  if (g.have_time && ClockSaysLoaded(g.last_time, now, guest)) {
    // what the creatures of the game before had on them (the ids are the same ones after a load)
    Log("tbc: world clock %u -> %u: a game was loaded, spells seen on creatures forgotten", g.last_time, now);
    g.orphans = {}, g.status_spans = {};
  }
  NoteSpellCasts(now);
  if (g.running && g.have_time && ClockSaysLoaded(g.last_time, now, guest)) {
    // A game was loaded (S177): the world clock never goes back that far otherwise. Loading the same area can give its
    // CGameArea the same address, so Scan's area check alone kept the old fight (and its held creatures) running.
    Log("tbc: the world clock went back from %u to %u: a game was loaded", g.last_time, now);
    EndFight("game loaded");
  }
  const uint32_t dt = g.have_time && now >= g.last_time ? now - g.last_time : 0;
  const uint32_t before = g.have_time ? g.last_time : now;
  g.last_time = now;
  g.have_time = true;
  ActClock(now);
  g.round_ticks = engine::RoundLengthTicks() ? engine::RoundLengthTicks() : kRoundTicksPst;

  if (net::Role() == NetRole::Guest) FollowHost(now);
  else if (frame % 4 == 0 || g.running) Scan(now);
  if (!g.running) return NetTick();

  HoldEffectClocks(before, now);
  ForActing([&] {
    if (!g.remote) WatchCast(dt, now);
  });
  // A persistent effect added in a fight (Prayer's aura, Detect Evil) is frozen with its owner until the owner's next
  // turn start; real time would run its first update on the next tick: run it now, in the turn it was cast.
  if (g.round_effects && engine::EffectClockInstalled())
    for (int32_t id : g.in) {
      if (!net::Mine(id)) continue;
      const int n = engine::PersistentCount(id);
      const auto it = g.persist_seen.find(id);
      uint32_t& pulsed = g.persist_pulsed[id];
      const bool fresh = it != g.persist_seen.end() && n > it->second;
      if (FirstPulseNow(fresh, IsActing(id)) && pulsed != g.turn_w0 + 1) {
        pulsed = g.turn_w0 + 1;
        engine::PulsePersistent(id);
        Log("tbc: %s: new persistent effect (%d -> %d): first pulse now", Who(id).c_str(), it->second, n);
      } else if (fresh && !IsActing(id)) {
        Log("tbc: %s: new persistent effect (%d -> %d): waits for its owner's turn", Who(id).c_str(), it->second, n);
      }
      g.persist_seen[id] = engine::PersistentCount(id);
    }
  if (g.music && !g.party.empty()) engine::KeepBattleMusic(g.party[0], 150);
  if (g.sight && !g.party.empty()) {
    std::vector<int32_t> foes;
    for (int32_t id : g.in) {
      const Combatant* fc = g.dir->Find(id);
      if (PartySlot(id) < 0 && fc && fc->r.side == Side::Hostile) foes.push_back(id);
    }
    // The party sees every foe in the fight: the fog lifts around it as around a party member, and it
    // is drawn wherever it stands (as Clairvoyance shows creatures).
    engine::RevealCombatants(g.party[0], foes, g.sight_radius);
    engine::KeepVisible(foes);
  }
  if (g.no_bored) engine::ResetBoredTimer();
  // A waiting combatant is never pushed aside (BumpGuard); should it still walk (a path or the walk
  // sequence left over), it stops: no walking in place.
  for (int32_t id : g.in) {
    TrackOrphans(id);
    if (!Held(id)) continue;
    engine::SpriteInfo o;
    if (!engine::GetSprite(id, &o)) continue;
    if (o.has_path) {
      engine::DropPath(id);
      CLog("PUSH", Name(id) + " was pushed while waiting: path dropped");
    } else if (engine::SpriteSequence(id) == sym::kSeqWalk && !g.poses.count(id)) {
      engine::SetSpriteSequence(id, sym::kSeqReady);
      CLog("PUSH", Name(id) + " walked in place while waiting: back to its ready stance");
    }
  }
  if (g.round_effects) engine::WatchProjectiles();
  TestTick();  // after the clock shift: tests read the same remaining ticks the engine compares
  TurnUndeadTick();  // also as the last foe's destruction ends the fight
  if (!g.running) return;

  SyncTurns();
  if (g.current == -1) return NetTick();
  if (g.maneuvers) ApplyTrips();
  if (g_act.on) ActsTick();
  {
    const uint32_t ms = plat::Ticks32();
    g.tick_ms = std::min<uint32_t>(ms - g.tick_at, 100);
    g.tick_at = ms;
  }
  ForActing([&] { ActingTick(dt, now); });
  if (g.items) engine::ForgetItemActions();
  ReactForOther(dt);
  NetTick();
  if (!g.running) return;
  MoveFocusOn();
  if (g.switch_to != -1) SwitchByPlayer(std::exchange(g.switch_to, -1), "clicked", true);
  if (!menu) LockSelection();
  if (g.rolls) TakeRolls();
  LogHpChanges();
  FlushSounds();
  if (!menu) UpdateHud(now);
}

// What the creature's spell still has to do before its turn can end.
SpellWaitIn SpellInHand(int32_t cur, uint64_t area, uint32_t waited) {
  const Pending pend = CasterProjectiles(cur, area);
  SpellWaitIn in;
  in.casting = g.econ.acting && IsCastAction(g.econ.act_action);
  in.cast_this_turn = g.econ.action_used && g.econ.act_action != 3;  // a melee swing has no projectile
  in.since_action = g.since_action;
  in.flying = pend.flying;
  in.lingering = pend.lingering;
  // while others act too, their spells' effects are theirs to wait for
  if (g.mates.empty() || in.cast_this_turn)
    for (int32_t id : g.in) in.onsets += engine::ResolvingOnsets(id);
  in.waited = waited;
  in.since_flying = g.since_flying;
  in.settle_ms = g.settle.Left(g.spell_pause_ms);
  const int32_t owner = engine::GameFreezeOwner();
  if (owner != -1)
    for (const auto& o : engine::AllObjects())
      if (o.id == owner && o.source == cur) in.cinematic = true;
  return in;
}

// The pause after its spell or item: the clock starts again as long as something of it still runs.
void WatchSettle(int32_t cur, uint64_t area) {
  const bool spell = g.econ.action_used && (IsCastAction(g.econ.act_action) || IsUseItemAction(g.econ.act_action));
  SpellWait now = SpellWait::None;
  if (spell) {
    SpellWaitIn in = SpellInHand(cur, area, 0);
    in.settle_ms = 0;
    now = TurnWaitsForSpell(in);
  }
  g.settle.Feed(spell, g.econ.acting, now, g.tick_ms);
}

// Who commands the party member whose turn it is (turn_control.h): the engine's own answer, asked every tick, so a
// condition that lands or ends in the middle of the turn counts at once.
void TakeControl(int32_t cur, const engine::SpriteInfo& s) {
  if (PartySlot(cur) < 0) return;
  const int64_t state = engine::SpriteState(cur);
  const Control was = g.control;
  g.control = g.turn_lock ? WhoControls(engine::Orderable(cur) != 0, state) : Control::Player;
  if (!g.turn_lock) g.unsettled = false;
  if (!g.econ.party) return;  // party AI: the AI's own turn rules
  if (!s.alive || (state >= 0 && (state & kCondDead))) return;  // dead: the fight takes it out of the order
  if (g.lose_check.armed && g.unsettled) return;  // its state may still be last round's: decided in a tick or two
  if (g.unsettled) {
    g.unsettled = false;
    if (g.control == Control::Player) {
      // What held it ran out as its turn began: a whole turn for the player.
      engine::ClearAI(cur);
      engine::DropPath(cur);
      g.econ.action_used = g.econ.acting = g.econ.did_something = false;
      g.econ.move_ft = g.econ.max_ft;
      g.econ.walked_ft = 0;
      if (g.select_voice && HasFocus()) SelectForTurn(cur, true);
      Log("tbc: %s can be commanded again: the player's turn", Who(cur).c_str());
      CLog("TURN", Name(cur) + " can be commanded again as its turn begins");
    }
  }
  if (g.control == Control::Helpless && !g.end_requested && !g.lose_check.armed) {
    g.end_requested = true;  // struck down in the middle of its turn
    ++g.lock_lost;
    Say(Txf(T::tbc_turn_lost, {WhoShown(cur)}));
    Log("tbc: %s cannot act any more: its turn is over", Who(cur).c_str());
    CLog("TURN", Name(cur) + " cannot act any more (state " + std::to_string(static_cast<long long>(state)) + "): turn over");
  } else if (g.control == Control::Engine && !g.econ.engine_controlled) {
    g.econ.EngineTakes();
    ++g.lock_engine;
    Say(Txf(T::tbc_turn_own, {WhoShown(cur)}));
    Log("tbc: %s is %s: the engine moves it, no player orders, the turn ends by itself", Who(cur).c_str(), ControlWhy(state));
    CLog("TURN", Name(cur) + " is " + ControlWhy(state) + ": the engine takes its turn");
  } else if (g.control == Control::Player && g.econ.engine_controlled && !g.econ.acting && !s.has_path) {
    g.econ.engine_controlled = false;
    engine::ClearAI(cur);  // nothing of the engine's choice is left over
    Log("tbc: %s can be commanded again: the rest of the turn is the player's (action %s, %.1f ft left)", Who(cur).c_str(),
        g.econ.action_used ? "used" : "free", g.econ.move_ft);
    CLog("TURN", Name(cur) + " can be commanded again: the player has the rest of the turn");
  }
  if (g.control != was) g.bar_t0 = 0;
}

// What the turn still has in progress (turn_control.h WhatHolds): no End Turn, and past an order still walking up no orders.
void WatchHold(int32_t cur, const engine::SpriteInfo& s, double moved, uint32_t dt) {
  if (!g.turn_lock || !g.econ.party || TurnLocked()) {
    g.hold = Hold::None;
    g.aiming = false;
    g.stuck = 0;
    return;
  }
  HoldIn in;
  in.acting = g.econ.acting;
  const auto is_order = [](uint16_t a) { return !IsIdleAction(a) && !IsMoveAction(a); };
  in.order = is_order(s.action);
  for (uint16_t a : engine::ActionQueue(cur)) in.order = in.order || is_order(a);
  const bool waits = s.has_path || (in.order && !g.econ.acting);
  g.stuck = waits && moved <= 0 ? g.stuck + dt : 0;
  in.stuck = g.stuck;
  in.hovering = HasFocus() && MopWaiting();
  in.aiming = HasFocus() && engine::MultiFireLeft(cur) > 0 && engine::GameCursorMode() == sym::kCursorModeTarget;
  const SpellWaitIn sp = SpellInHand(cur, s.area, g.spell_hold.ticks);
  in.flying = sp.flying;
  in.spell = TurnWaitsForSpell(sp);
  g.spell_hold.Feed(in.spell, dt);
  g.aiming = in.aiming || in.hovering;
  const Hold h = WhatHolds(in);
  if (h == g.hold) return;
  Log("tbc: %s: %s", Who(cur).c_str(), h == Hold::None ? "nothing in progress: orders and End Turn are free"
                                                      : (std::string("End Turn waits: ") + HoldName(h)).c_str());
  g.hold = h;
}

bool EndTurnFree() { return !g.turn_lock || (!TurnLocked() && MayEndTurn(g.control, g.hold)); }
void RefuseEndTurn(uint32_t now) {
  ++g.lock_refused;
  if (!TurnLocked()) g.notice = Tx(T::tbc_action_busy), g.notice_until = now + 45;
  Log("tbc: %s: End Turn refused (%s)", Who(g.current).c_str(), NoOrdersWhy().c_str());
  CLog("TURN", Name(g.current) + ": End Turn refused (" + NoOrdersWhy() + ")");
}
// The player pressed End Turn (key or button). A press on the grey button is refused there and then, it never counts later.
bool AskEndTurn(uint32_t now) {
  if (EndTurnFree()) g.end_asked = true;
  else RefuseEndTurn(now);
  return g.end_asked;
}
// This tick may have found something in progress since the press (an order given just before it).
void TakeEndTurn(uint32_t now) {
  if (!g.end_asked) return;
  g.end_asked = false;
  if (EndTurnFree()) g.end_requested = true;
  else RefuseEndTurn(now);
}

// Whom the next missile flies at: the spell's own target while it lives, else the nearest foe the caster sees in range.
int32_t VolleyTarget(int32_t cur, const engine::SpriteInfo& s) {
  engine::SpriteInfo o;
  if (g.volley.target != -1 && engine::GetSprite(g.volley.target, &o) && o.alive && o.area == s.area) return g.volley.target;
  int32_t best = -1;
  double feet = kVolleyFeet;
  for (int32_t id : g.in) {
    if (id == cur || !Foes(id, cur) || !engine::GetSprite(id, &o) || !o.alive || o.area != s.area) continue;
    if (!NudgeTargetSeen(engine::SpriteState(id), engine::DerivedStat(cur, 81), engine::DerivedStat(cur, 118), g.nudge_sees)) continue;
    const double d = FeetBetween(s.x, s.y, o.x, o.y);
    if (d <= feet && engine::SeesPoint(cur, s.x, s.y, o.x, o.y)) feet = d, best = id;
  }
  return best;
}
// [tbc] ai_missiles: a creature outside the party throws the missiles its spell left to aim. True: the turn stays open.
bool VolleyTick(int32_t cur, const engine::SpriteInfo& s, uint32_t dt) {
  const bool ours = SmartParty(cur);  // through the player's own click: the target cursor goes when the last is thrown
  if (!ours && (!g.ai_missiles || PartySlot(cur) >= 0)) return false;
  int left = 0, spell = 0;
  engine::MultiFireRaw(cur, &left, &spell);
  if (left <= 0) return false;
  if (!g.volley.spell) {
    // The cast's own missile has just been fired. A ForceSpell never says which spell it is, its knife does.
    for (const auto& o : engine::AllObjects()) {
      if (o.source != cur || o.area != s.area || o.type != 0) continue;
      const int number = o.vtable == sym::kVaIceKnifeVtbl ? 2207 : MissileSpell(g.turn_cast_res);
      if (number) g.volley.Start(number, o.target != -1 ? o.target : s.target);
      if (number) break;
    }
    if (!g.volley.spell) return false;
    ++g.volleys;
    Log("tbc: %s: spell %d: %d more missiles to throw, the first at %s", Who(cur).c_str(), g.volley.spell, left, Who(g.volley.target).c_str());
  }
  const bool able = s.alive && !LosesTurn(engine::SpriteState(cur));
  const int32_t was = g.volley.target, at = VolleyTarget(cur, s);
  VolleyStep step = g.volley.Step(left, able && !g.end_requested, at != -1, dt);
  if (step == VolleyStep::Throw) {
    if (ours ? engine::MultiFire(cur, at, g.volley.spell) : engine::ThrowMissile(cur, at, g.volley.spell)) {
      g.volley.Thrown(at);
      ++g.volley_thrown, g.volley_last = at;
      if (at != was && HasFocus()) SendShot(cur, at, -1, -1), FrameShot(cur, at, -1, -1, false);
      Log("tbc: %s: missile %d at %s%s, %d left", Who(cur).c_str(), g.volley.thrown + 1, Who(at).c_str(),
          at != was ? " (the one before is gone)" : "", left - 1);
      CLog("SPELL", Name(cur) + " throws missile " + std::to_string(g.volley.thrown + 1) + " at " + Name(at));
    } else {
      step = VolleyStep::Drop;
    }
  }
  if (step == VolleyStep::Drop) {
    g.volley_dropped += left;
    Log("tbc: %s: %d missiles not thrown: %s", Who(cur).c_str(), left,
        !able ? "it can't act" : g.end_requested ? "its turn is over" : at == -1 ? "no foe in sight" : "the engine made none");
    if (ours) engine::MultiFireDrop(cur);
    engine::MissilesClear(cur);
    return false;
  }
  return step == VolleyStep::Wait || step == VolleyStep::Throw;
}

// [tbc] camera_action: the attack, spell or item use of the creature whose turn it is starts where it stands (a walk into
// reach comes first, and the camera follows that).
void WatchShot(int32_t cur, const engine::SpriteInfo& s) {
  const bool attack = IsAttackAction(s.action);
  if (!HasFocus() || !(attack || IsCastAction(s.action) || IsUseItemAction(s.action))) return;
  if (s.has_path || engine::PathPending(cur) || g.volley.spell) return;  // VolleyTick shows the missiles after the first
  int32_t target = -1;
  int x = -1, y = -1;
  if (IsPointAction(s.action)) {
    engine::OrderedPoint(cur, &x, &y);
    if (x < 0 || y < 0) return;
  } else {
    engine::SpriteInfo t;
    if (s.target == -1 || s.target == cur || !engine::GetSprite(s.target, &t) || t.area != s.area) return;
    target = s.target;
  }
  const Want w = OrderWant(cur, s);
  if (w.on ? !CanFrom(cur, w, {s.x, s.y}) : attack) return;
  if (!g.shot.Due(s.action, target, x, y)) return;
  g.shot.done = true;
  SendShot(cur, target, x, y);
  FrameShot(cur, target, x, y, attack);
}

// One world tick of the turn at hand.
void ActingTick(uint32_t dt, uint32_t now) {
  const int32_t cur = g.current;
  if (g.remote == net::Mine(cur)) {  // it changed hands (its player left or came back, the host gave it to someone)
    Log("tbc: %s changes hands in its turn: %s", Who(cur).c_str(), g.remote ? "ours now" : "another PC's now");
    const bool fx = g.round_effects, timers = g.script_timers;
    g.round_effects = g.script_timers = false;  // this round's step was made
    BeginTurn(cur);
    g.round_effects = fx, g.script_timers = timers;
  }
  if (g.remote) return RemoteTurnTick(cur);
  if (g.handed) {
    if (plat::Ticks32() - g.handed_at >= kEndTurnAgainMs) SayTurnOver(cur);
    return;
  }

  if (g.stealth_due && now - g.turn_w0 >= kStealthSettleTicks) {
    g.stealth_due = false;
    const bool unseen = (engine::SpriteState(cur) & gameplay::kInvisible) != 0;
    if (StealthRollDue(engine::ModalState(cur) == engine::kModalStealth, unseen, now - g.turn_w0) &&
        engine::RollStealth(cur, engine::RoundLengthTicks())) {
      const bool hidden = engine::ModalState(cur) == engine::kModalStealth;
      Log("tbc: %s: its 3 rounds of stealth are up: rolled again, %s", Who(cur).c_str(), hidden ? "still hidden" : "seen");
      CLog("HIDE", Name(cur) + "'s 3 rounds of stealth are up: rolls again");
    }
  }
  // The engine counts the rounds to the next roll in ticks of its AI, which runs all through its turn: a player who thinks for
  // 15 seconds had it rolled again, and again. In a fight the roll at the turn's start is the only one.
  if (!g.stealth_due && PartySlot(cur) >= 0) engine::HoldStealthRoll(cur);

  // End Turn key (edge), only for party turns and only when the game window has focus.
  if (HasFocus()) {
    const bool down = plat::KeyDown(g.end_turn_vk) && OurWindowFocused() && engine::ActiveScreen() == engine::Screen::World;
    if (down && !g.key_down && g.econ.party) AskEndTurn(now);
    g.key_down = down;
  }

  engine::SpriteInfo s;
  if (!engine::GetSprite(cur, &s)) {
    if (net::Role() != NetRole::Guest) g.dir->Remove(cur);  // a guest: the host's order says so
    return;
  }
  if (net::Online()) SendBudget(cur);
  if (cur == g.nudged) {
    if (s.action != g.nudge_action || s.has_path != g.nudge_path)
      Log("tbc: %s after the order: action %u path %d at %d,%d", Who(cur).c_str(), s.action, s.has_path ? 1 : 0, s.x, s.y);
    g.nudge_action = s.action, g.nudge_path = s.has_path;
  }
  WatchConfusion(cur);
  double moved = FeetBetween(g.last_x, g.last_y, s.x, s.y);
  if (IsJump(moved, dt)) {  // JumpToPoint and the like: it was put there, no foot of it was walked
    CLog("WALK", Name(cur) + " was moved " + std::to_string(static_cast<int>(moved)) + " ft at once: not walked");
    moved = 0;
  }
  g.last_x = s.x, g.last_y = s.y;
  StayInFight(cur, &s);
  WatchWay(cur, s, dt, moved);
  SmartWalk(cur, s);
  if (g_sw.ordered) {
    // Our order replaced its action this tick: `s` still shows the old one (a wait there ended the turn at once, and the
    // attack ordered from a blocked way never ran).
    g_sw.ordered = false;
    s.action = 0, s.has_path = false;
    g.econ.idle = 0;
  }
  if (s.action != g.clog_action) {
    CLog("ACTION", Name(cur) + " " + ActionName(s.action) + (s.has_path ? " (walking)" : "") +
                       (IsG12Action(s.action) ? (g.instant_free ? " (instant/cosmetic: not the turn's action)"
                                                                : " (instant_free=0: the turn's action)")
                                              : ""));
    g.prev_action = g.clog_action;
    g.clog_action = s.action;
  }
  if (g.swing_from == kSwingUnseen) g.swing_from = engine::AttackRoundPos(cur);
  if (g.maneuvers) {
    const auto sit = g.stance.find(cur);
    if (sit != g.stance.end() && sit->second.Armed() && !g.takedown_swung && !g.trip_pace.Active() &&
        engine::IsAttackSequence(engine::SpriteSequence(cur)) &&
        SwingBegan(g.swing_from, engine::AttackRoundPos(cur), [&](int p) { return engine::AttackCell(cur, p); }))
      ArmedSwingStarts(cur);
  }
  // An attack of opportunity: the mover waits at the edge of the reach, its turn does not run.
  if (g.aoo.Active() && g.aoo.mover == cur) {
    g.hold = Hold::Reaction;
    TakeEndTurn(now);
    if (ReactionTick(dt)) return;
  }
  WatchOrder(cur, s, moved);
  if (SmartParty(cur)) {
    PartyMindTick(cur, s, dt);
  } else if (FoeItemTick(cur, s)) {
    if (g.foe_item_done) s.action = 0, s.has_path = false, g.econ.idle = g.econ.total = 0;  // the order replaced its action this tick
  } else {
    DirectedAi(cur, s);  // before the economy sees its attack: a run, block or takedown comes first
  }
  WatchShot(cur, s);
  // The follow camera is not here: it follows the DRAWN position on every loop iteration (CameraTick), not the
  // position this tick recorded.
  g.clock.Feed(dt, s.busy);  // busy-tick count for the log only
  // A quick item used between two frames still takes the action (UseItem = 34).
  const bool item_done = g.items && engine::TookItemAction(cur);
  uint16_t fed = item_done && IsIdleAction(s.action) ? 34 : s.action;
  // The wait before a walk that is in somebody's way is not its script's: PartyMindTick decides when the turn is over.
  if (SmartParty(cur) && g_mind.ordered && !g_mind.over && IsWaitAction(fed)) fed = 0;
  if (!g.econ.party) g.econ.engine_driven = g.confused || EngineDrivesAi(engine::SpriteState(cur));
  TakeControl(cur, s);
  // A spell of its own went off this turn. A ForceSpell never sets CurrentSpell, so cast_live misses it; its count may
  // have gone up while the action still ran (turn_casts has it by then), so compare with the turn's start.
  const bool cast_seen = g.cast_feedback && engine::SpellCasts(cur) > g.start_casts;
  if (cast_seen && g.keep_queue && !g.econ.party && cur != g.nudged && g.econ.action_used && !g.cast_done &&
      IsCastAction(g.econ.act_action) && !IsCastAction(s.action)) {
    g.cast_done = true;
    g.freeze_ai = true;
    CLog("QUEUE", Name(cur) + ": its spell went off: its script waits for its next turn");
  }
  // A Spell that ended without a cast (spent): its action comes back (economy.h Refund).
  if (g.keep_queue && !g.econ.party && cur != g.nudged && g.econ.action_used && !g.cast_done && !g.cast_live &&
      IsCastAction(g.econ.act_action) && IsCastAction(g.prev_action) && g.clog_action == s.action &&
      !IsCastAction(s.action) && g.prev_action != 0xFFFF && !cast_seen && g.refunds < 8) {
    ++g.refunds;
    g.econ.Refund();
    CLog("QUEUE", Name(cur) + ": its " + ActionName(g.prev_action) + " ended without a cast (spent): the action is not used");
    g.prev_action = 0xFFFF;
  }
  if (g.keep_queue && !g.econ.party && !g.econ.action_used && !g.econ.engine_driven && cur != g.nudged &&
      IsWaitAction(s.action) && g.lead_skips < 8 && !g.cast_done &&
      !(g.cast_feedback && engine::SpellCasts(cur) > g.turn_casts)) {  // an instant cast this tick is its action
    // Its script waits before its action (Wait(1); Spell(...)): the wait is skipped, not replaced by an attack.
    const std::vector<uint16_t> q = engine::ActionQueue(cur);
    if (SkipLeadWait(q.data(), static_cast<int>(q.size())) && engine::EndCurrentAction(cur)) {
      ++g.lead_skips;
      const std::string t = QueueText(q.data(), static_cast<int>(q.size()));
      Log("tbc: %s: skips its script's %s before its action [%s]", Who(cur).c_str(), ActionName(s.action).c_str(), t.c_str());
      CLog("QUEUE", Name(cur) + " skips " + ActionName(s.action) + " before its action [" + t + "]");
      fed = 0;
      g.econ.total = 0;  // its script picks its action now: the think time starts again
    }
  }
  // Its walk is still being searched (party only: the AI's turns have their own caps). An order that is out of reach
  // ends here, with the action kept.
  const bool ordered = g.too_far && g.econ.party && !TurnLocked();  // the player's order (the engine's own go as they are)
  bool pending = ordered && engine::PathPending(cur);
  if (ordered) {
    // The engine first turns to the target and only then asks for a path: until it stands in reach the order is a walk
    // (with no feet left: refused). Its target id is the running action's from the second tick on.
    const bool order = !g.econ.acting && !g.econ.action_used && !s.has_path &&
                       (IsAttackAction(s.action) || IsCastAction(s.action) || IsUseItemAction(s.action));
    g.order_ticks = order ? g.order_ticks + 1 : 0;
    g.econ.defer_act = g.order_ticks == 1;
    if (g.order_ticks > 1 && !pending) {
      const Want w = OrderWant(cur, s);
      pending = w.on && !CanFrom(cur, w, {s.x, s.y});
    }
  }
  // A runner that has its target in reach is there: its order stops now, not after the ticks a gap in a path gets, in which
  // the engine would begin a swing.
  if (g.econ.walk_only && !s.has_path && IsAttackAction(s.action) && s.target != -1 && HitsFromHere(cur, s, s.target))
    g.econ.pathless = Economy::kWalkOnlyTicks;
  const bool refuse = ordered && !g.econ.acting && !g.econ.action_used && OrderTooFar(cur, s);
  if (!g.freeze_ai) g.script_ticks += dt;
  EconomyStep st = g.econ.Feed(dt, moved, s.has_path, fed, pending);
  if (refuse) st.stop = Stop::OutOfMove;
  if (g_smart_paths && g_sw.detour.Active(cur) && !g.end_requested) {
    // On its way round the crowd (SmartWalk): the economy sees an attack that never swung and an order it did not
    // give; the walk goes on while it has feet left (no stop, hold, nudge or turn end clears the order).
    // Out of feet on top of another rat: it may get off it.
    const bool off = !g.econ.MoveLeft() && PassesRats(cur) && (g_sw.off || StepOff(cur)) && ++g_sw.grace <= 60;
    if (off) st.stop = Stop::None;
    if (g.econ.MoveLeft() || off) {
      if (st.stop != Stop::OutOfMove) st.stop = Stop::None;
      st.end_turn = st.hold_walk = st.nudge = false;
    } else {
      g_sw.detour.Cancel();
      CLog("WALK", Name(cur) + " out of movement on its way round");
      if (!g.econ.party) {
        engine::DropPath(cur);
        SmartReattack(cur, true);  // a foe in reach of where it got to
        if (g_sw.ordered) st = EconomyStep{};
      }
    }
  }
  if (item_done && g.econ.SawItem()) {
    g.since_action = 0;
    Log("tbc: %s: used an item at the end of its walk (%.1f ft): the action is used%s", Who(cur).c_str(), g.econ.walked_ft,
        s.has_path ? ", the rest of the path dropped" : "");
    CLog("ACTION", Name(cur) + " used an item as it came into reach: the action is used");
    if (s.has_path && IsIdleAction(s.action)) engine::DropPath(cur);  // it stood in reach: nothing left to walk to
  }
  if (g.cast_feedback) {
    const int casts = engine::SpellCasts(cur);
    if (casts > g.turn_casts && g.econ.SawCast()) {
      g.since_action = 0;
      Log("tbc: %s: a cast the action economy did not see (no casting time) takes the action", Who(cur).c_str());
      CLog("ACTION", Name(cur) + " casts at once: the action is used");
    }
    g.turn_casts = casts;
  }
  if (!g.econ.party && s.has_path && !g.steady_ai) {
    // Sure of itself: its script does not re-plan the walk every pass (stop-and-go); it walks there in
    // one go, then acts. The engine lifts SetInterrupt(FALSE) when its action queue runs empty.
    g.steady_ai = true;
    engine::SetNoInterrupt(cur);
  }
  g.hold_current = st.hold_walk;
  if (g.maneuvers) {
    RunDust(cur, moved);
    CheckOpportunity(cur, s);
    if (AooHolds(cur)) {
      g.hold_current = true;
      HoldStance(cur);
      return;
    }
  }
  if (st.nudge && (g.confused || EngineDrivesAi(engine::SpriteState(cur)))) {
    // confused / panicked / berserk: standing still is the engine's choice too; the turn ends on the idle wait
    CLog("AI", Name(cur) + " is confused, panicked or berserk: its own choice stands (no attack ordered)");
    st.nudge = false;
  }
  if (st.nudge && !g.econ.party && !NudgeAllowed(s.ea, g.neutral_stands)) {
    // A neutral (EA 31..199) pulled in because it was fought or targeted: its script chose nothing, and in real
    // time it would stand there too (S58: Mantuok, targeted for one tick by an order the party AI replaced, was
    // ordered to attack the party every turn). No attack is ordered; the turn ends on the idle rule.
    Log("tbc: %s: a neutral (EA %u) whose script chose nothing: it stands (no attack ordered)", Who(cur).c_str(), s.ea);
    CLog("AI", Name(cur) + " is neutral (EA " + std::to_string(s.ea) + ") and chose nothing: it stands");
    st.nudge = false;
  }
  if (st.nudge && g.keep_queue && !g.econ.party) {
    const std::vector<uint16_t> q = engine::ActionQueue(cur);
    if (QueueHoldsScriptState(q.data(), static_cast<int>(q.size()))) {
      const std::string t = QueueText(q.data(), static_cast<int>(q.size()));
      Log("tbc: %s: not nudged: its script still sets a variable behind its %s [%s]; the turn ends on the wait",
          Who(cur).c_str(), ActionName(s.action).c_str(), t.c_str());
      CLog("QUEUE", Name(cur) + " not nudged: script state waits behind " + ActionName(s.action) + " [" + t + "]");
      st.nudge = false;
      st.end_turn = true;  // no Stop: a stop clears the AI; the turn end keeps the queue (keep_queue)
    }
  }
  if (st.nudge) {
    // Its own script picked nothing (many creatures only wait or wander): the engine's attack on the
    // nearest enemy it can see, as a real-time fight would have it retaliate.
    int hidden = 0;
    const std::string order = AttackOrderFor(cur, s, &hidden);
    if (order.empty() && hidden > 0) {
      // Every party member it could go for is invisible to it: real time its script's See() finds none either.
      Log("tbc: %s idle on its turn: %d party member(s) invisible to it, no attack ordered", Who(cur).c_str(), hidden);
      CLog("AI", Name(cur) + " chose nothing: " + std::to_string(hidden) + " party member(s) invisible to it, it stands");
    }
    if (order.empty()) {
      st.nudge = false;
    } else {
      engine::ClearAI(cur);  // its script's WaitRandom would hold the order back
      g.nudged = cur;
      const bool ok = engine::EvalAs(cur, order);
      // Its own script must not replace the order with its waits (SetInterrupt(FALSE), set directly:
      // a queued SetInterrupt would itself be replaced). The engine lifts it when the queue is empty.
      engine::SetNoInterrupt(cur);
      Log("tbc: %s idle on its turn: ordered %s (%s)", Who(cur).c_str(), order.c_str(), ok ? "ok" : "failed");
      CLog("AI", Name(cur) + (s.action ? " only waits (" + ActionName(s.action) + ", ignored)" : " chose nothing") +
                     ": ordered " + order);
    }
  }
  if (g.cast_done && !st.end_turn) {
    g.econ.acting = false;
    st.stop = Stop::None;
    st.end_turn = true;  // its one cast this turn went off
  }
  if (st.stop == Stop::NoAction && g.keep_queue && !g.econ.party && cur != g.nudged && !g.econ.engine_driven) {
    // Its script's next action after the one this turn had (Spell; Spell; Attack): the turn ends here and that
    // action starts its next turn (real time would run it next as well), instead of the rest being thrown away.
    if (!g.keep_current)
      CLog("STOP", Name(cur) + ": No action left this turn: " + ActionName(s.action) + " waits for its next turn");
    st.stop = Stop::None;
    st.end_turn = true;
    g.keep_current = true;
    g.freeze_ai = true;
  }
  if (st.stop != Stop::None) {
    g.order_watch.Excuse();  // the player is told why
    const bool reach = g.too_far && g.econ.party && !IsMoveAction(s.action) && !IsIdleAction(s.action);
    const char* kStop[] = {"", reach ? "Too far!" : "Can't get there this turn: no movement left",
                           "No action left this turn", "Attack round done"};
    CLog("STOP", Name(cur) + ": " + kStop[static_cast<int>(st.stop)]);
    Log("tbc: %s: stop (%s), action %u, %.1f/%.1f ft left", Who(cur).c_str(),
        kStop[static_cast<int>(st.stop)], s.action, g.econ.move_ft, g.econ.max_ft);
    engine::ClearAI(cur);
    engine::DropPath(cur);
    if (g.too_far && g.econ.party) engine::DropSearch(cur);
    if (g.econ.party && !TurnLocked() && st.stop != Stop::RoundDone) {
      const T kStopShown[] = {T::tbc_too_far, reach ? T::tbc_too_far : T::tbc_stop_no_move, T::tbc_stop_no_action,
                              T::tbc_stop_round_done};
      g.notice = Tx(kStopShown[static_cast<int>(st.stop)]);
      g.notice_until = now + 45;
    }
  }
  g.since_action = g.econ.acting ? 0 : g.since_action + dt;
  WatchSettle(cur, s.area);
  WatchHold(cur, s, moved, dt);
  TakeEndTurn(now);
  int32_t threat = -1;
  const bool was_free = g.attack_end.free;
  const bool more_targets = engine::MultiFireLeft(cur) > 0 && engine::GameCursorMode() == sym::kCursorModeTarget;
  const bool attacked = g.attack_end.Step(
      AttackOver(g.attack_ends_turn, g.econ, g.control, g.hold, s.has_path) ||
          ActionOver(g.attack_ends_turn, g.econ, g.control, g.hold, s.has_path, more_targets || MopWaiting()),
      [&] { return (threat = WouldPunishWalk(cur, s)) != -1; });
  const char* const over_what = IsAttackAction(g.econ.act_action)    ? "attack"
                                : IsUseItemAction(g.econ.act_action) ? "item use"
                                : g.econ.act_action == kBlockAction  ? "block"
                                : g.econ.act_action == kTurnUndeadAction ? "Turn Undead"
                                                                     : "spell";
  if (g.attack_end.free && !was_free && g.econ.MoveLeft()) {
    ++g.attack_frees;
    char b[96];
    std::snprintf(b, sizeof b, "%.1f ft left", g.econ.move_ft);
    CLog("FREE", Name(cur) + "'s " + over_what + " is over, no foe could punish walking off: the turn stays open, " + b);
    Log("tbc: %s: %s over, no foe could punish walking off: the turn stays open (%s)", Who(cur).c_str(), over_what, b);
  }
  if (attacked && !st.end_turn) st.end_turn = true, ++g.attack_ends;
  // Missile of Patience: the turn waits while it hovers for its target (End Turn ends it), its last shot ends it.
  if (g.mop_end && HasFocus()) {
    g.mop_end = false;
    MopFinish("last shot");
  }
  if (HasFocus() && MopWaiting()) {
    if (g.end_requested) MopFinish("End Turn");
    else st.end_turn = false;
  }
  // Force Missiles, Elemental Strike, Ice Knife: the player aims each missile after the first (the engine's target
  // cursor); the turn waits for those clicks, End Turn drops the rest. Party AI never aims them (as in real time).
  if (HasFocus() && !g.auto_party && !TurnLocked() && engine::MultiFireLeft(cur) > 0 && engine::GameCursorMode() == sym::kCursorModeTarget) {
    if (g.end_requested) {
      Log("tbc: %s: %d missiles not aimed: dropped (End Turn)", Who(cur).c_str(), engine::MultiFireLeft(cur));
      engine::MultiFireDrop(cur);
    } else {
      st.end_turn = false;
    }
  }
  if (VolleyTick(cur, s, dt)) st.end_turn = false;
  bool wait_spell = false;
  if (st.end_turn || g.end_requested) {
    // The turn does not end before its spell has finished for this round (economy.h TurnWaitsForSpell).
    // A spell that hung long before the end was asked is not waited for a second time.
    const uint32_t held = g.spell_hold.ticks;
    const SpellWaitIn in = SpellInHand(cur, s.area, held >= kSpellHoldCapTicks ? std::max(held, g.resolve_ticks) : g.resolve_ticks);
    const SpellWait w = TurnWaitsForSpell(in);
    if (w == SpellWait::Capped && !g.resolving_capped) {
      g.resolving_capped = true;
      int32_t cip = 0;
      int16_t aura = 0;
      bool crun = false;
      engine::CastState(cur, &cip, &aura, &crun);
      const std::string res = engine::CurrentSpell(cur);
      Log("tbc: %s: WARNING spell hold cap: turn ends after %u ticks (spell %s, action %d, cast flag %d, aura %d, running %d; "
          "casting %d, %d flying, %d pulsing, %d onsets)", Who(cur).c_str(), g.resolve_ticks, res.empty() ? "-" : res.c_str(),
          s.action, cip, aura, crun ? 1 : 0, in.casting ? 1 : 0, in.flying, in.lingering, in.onsets);
      CLog("SPELL", Name(cur) + ": spell " + (res.empty() ? std::string("-") : res) +
                        " still not finished after 4 rounds: turn ends anyway (aura " + std::to_string(aura) + ")");
      for (const auto& o : engine::AllObjects())
        if (o.source == cur && o.area == s.area && o.type == 0)
          Log("tbc: %s: still up: projectile %X (AIUpdate %llX): %s", Who(cur).c_str(), static_cast<unsigned>(o.id),
              static_cast<unsigned long long>(engine::ProjectileUpdateFn(o.id)), engine::CinematicProbe(o.id).c_str());
    }
    if (w != SpellWait::None && w != SpellWait::Capped) {
      wait_spell = true;
      if (g.keep_queue && !g.econ.party && st.end_turn && !in.casting && cur != g.nudged && !g.freeze_ai) {
        g.freeze_ai = true;
        CLog("QUEUE", Name(cur) + ": turn over, its script waits while its spell lands");
      }
      g.resolve_ticks += dt;
      if (w != g.resolving_why) {
        g.resolving_why = w;
        if (w != SpellWait::Appearing) {
          const std::string res = engine::CurrentSpell(cur);
          Log("tbc: %s: turn waits for its spell %s (%s: casting %d, %d flying, %d pulsing, %d onsets)", Who(cur).c_str(),
              res.empty() ? "-" : res.c_str(), SpellWaitName(w), in.casting ? 1 : 0, in.flying, in.lingering, in.onsets);
          CLog("SPELL", Name(cur) + ": turn waits for its spell " + (res.empty() ? std::string("-") : res) + " (" +
                            SpellWaitName(w) + ")");
        }
      }
    }
  }
  if ((st.end_turn || g.end_requested) && !wait_spell) {
    EndWalkLog(cur);
    EndOrderWatch(cur);
    std::string hps;
    for (int32_t id : g.in) {
      engine::SpriteInfo o;
      if (engine::GetSprite(id, &o)) hps += " " + Who(id) + "=" + std::to_string(o.hp);
    }
    {
      char b[160];
      if (attacked) CLog("END", Name(cur) + ": walking off would provoke " + Name(threat));
      const std::string over = std::string("its ") + over_what + " is over (attack_ends_turn)";
      const char* why = g.control == Control::Helpless && g.econ.party ? "it cannot act"
                        : g.end_requested ? "End Turn"
                        : g.econ.engine_controlled ? "what the engine chose is over"
                        : (!g.econ.party && IsWaitAction(s.action)) ? "its script only waits (ignored)"
                        : g.econ.action_used && !g.econ.MoveLeft() ? "action and movement spent"
                        : attacked ? over.c_str()
                        : g.econ.action_used ? "acted" : "nothing to do";
      std::snprintf(b, sizeof b, " ends turn: %s; action %s, %.1f of %.1f ft walked, %u ticks", why,
                    g.econ.action_used ? "used" : "unused", g.econ.walked_ft, g.econ.max_ft, g.econ.total);
      CLog("END", Name(cur) + b);
      if (OnRat(cur)) {
        ++g_rat_stacked;
        CLog("WALK", Name(cur) + " ends its turn on another rat");
        Log("tbc: %s ends its turn on another rat at %d,%d", Who(cur).c_str(), s.x, s.y);
      }
    }
    Log("tbc: %s ends turn (%s, action %s, %.1f/%.1f ft left, busy %u ticks, total %u) hp:%s",
        Who(cur).c_str(), g.end_requested ? "End Turn" : "economy",
        g.econ.action_used ? "used" : "unused", g.econ.move_ft, g.econ.max_ft, g.clock.busy,
        g.econ.total, hps.c_str());
    if (net::Role() == NetRole::Guest) return SayTurnOver(cur);
    TurnOver(cur, g.econ.walked_ft >= 1.0, g.econ.swings > 0, g.cast_feedback && engine::SpellCasts(cur) > g.turn_casts);
  }
}

// The turn of `id` is over (on the host, also for the creature of another PC): the order moves on.
void TurnOver(int32_t id, bool walked, bool swung, bool cast) {
  int64_t hp_total = 0;
  for (int32_t i : g.in) {
    engine::SpriteInfo o;
    if (engine::GetSprite(i, &o)) hp_total += o.hp;
  }
  g.stalemate.Turn(walked, swung, cast, hp_total, static_cast<uint32_t>(g.in.size()));
  g.dir->EndTurn(id);
  if (!g.dir->Running()) return EndFight("one side is gone");
  if (!g.stalemate.Round(g.dir->Round(), static_cast<uint32_t>(g.stalemate_rounds > 0 ? g.stalemate_rounds : 0))) return;
  char why[96];
  std::snprintf(why, sizeof why, "stalemate: %u whole rounds with no walk, swing, cast or HP change", g.stalemate.quiet);
  g.stale_hold.at.clear();
  for (int32_t i : g.in) {
    engine::SpriteInfo o;
    if (engine::GetSprite(i, &o)) g.stale_hold.at.push_back({i, o.x, o.y, o.hp});
  }
  g.stale_logged = false;
  EndFight(why);
}

double CamNowMs() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The camera runs inside the DRAW pass (render.h InstallWorldPreDraw), not on world ticks: with
// [smooth] interpolation movers are drawn gliding between ticks, so a tick-rate camera jumps by one
// whole tick step while the creature slides — jaggy running whenever the camera is centred on them.
// Easing by real time (camera_logic.h) gives the same feel at any frame rate. With interpolation off the
// draw pass runs at EE's own rate, so this is exactly the old behaviour.
void CameraStep() {
  if (!g.camera || !g.running) return;
  if (!g.cam_smooth && !engine::InterpTickFrame()) return;  // camera_smooth=0: the old tick-rate camera
  if (engine::ActiveScreen() != engine::Screen::World) return;
  if (engine::CinematicCamera()) {  // the spell moves the view: no follow, no pan until it is done
    g.cam_t0 = 0;
    g.cam_ease.locked = false;
    g.cam_last = 0.0;
    return;
  }
  int sx = 0, sy = 0;
  bool walking = false;
  if (!ActingCentre(&sx, &sy, &walking)) return;

  // Real time at sub-millisecond resolution: GetTickCount moves in 15.6 ms steps, so at 60 draws/s
  // most frames would see dt = 0 and the camera would stand still, then lurch.
  const double now = CamNowMs();
  const double dt = g.cam_last > 0.0 && now >= g.cam_last ? now - g.cam_last : 0.0;
  g.cam_last = now;

  if (g.cam_t0) {
    // A quick pan (about a quarter second, eased) to whoever's turn it is.
    const uint32_t ms = plat::Ticks32();
    const double t = std::min(1.0, static_cast<double>(ms - g.cam_t0) / 260.0);
    const double e = t * t * (3.0 - 2.0 * t);
    engine::CenterView(g.cam_from.x + static_cast<int>(static_cast<double>(g.cam_to.x - g.cam_from.x) * e),
                       g.cam_from.y + static_cast<int>(static_cast<double>(g.cam_to.y - g.cam_from.y) * e));
    if (t >= 1.0) g.cam_t0 = 0;
    g.cam_ease.locked = false;
    return;
  }

  // Standing still, the player scrolls freely: only a creature walking on a path pulls the camera.
  if (!walking) {
    g.cam_ease.locked = false;
    return;
  }

  int cx = 0, cy = 0;
  if (!engine::ViewCenter(&cx, &cy)) return;
  // The view moved under us (the player scrolled, the engine centred): ease from where it is now.
  if (std::abs(cx - g.cam_ease.X()) > 1 || std::abs(cy - g.cam_ease.Y()) > 1) g.cam_ease.Reset(cx, cy);
  if (g.cam_ease.Distant(sx, sy, kCamSnapPx)) {
    g.cam_ease.Reset(sx, sy);  // an area away: show it at once, no easing across the whole area
    g.cam_ease.locked = true;
  } else {
    g.cam_ease.Step(sx, sy, dt, kCamTauMs, kCamLockPx);
  }
  engine::CenterView(g.cam_ease.X(), g.cam_ease.Y());
  if (!g.follow) {
    CLog("CAMERA", "follows " + Name(g.current) + (g.dir->Acting().size() > 1 && !PartyGroup() ? " and its swarm" : ""));
    g.follow = true;
  }
  ++g.cam_steps;
}

// Fallback when the draw-pass hook could not be installed: follow once per tick, as before.
void CameraTick(uint64_t /*frame*/) { CameraStep(); }

// --- Lua probes -------------------------------------------------------------------------------
int __cdecl LuaState(engine::LuaState* L) {
  std::string s = g.running ? "running" : "idle";
  if (g.running) {
    char b[160];
    std::snprintf(b, sizeof b, " fight=%u round=%u current=%s busy=%u/%u order=", g.fights,
                  g.dir->Round(), Who(g.current).c_str(), g.clock.busy, g.clock.budget);
    s += b;
    for (int32_t id : g.dir->Order()) s += Who(id) + ";";
  } else {
    s += " fights=" + std::to_string(g.fights);
  }
  Log("lua: PSTF_TbcState -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// The End Turn button: as the key. -> false when it was refused (something in progress, or not the player's turn).
int __cdecl LuaPlayerEndTurn(engine::LuaState* L) {
  uint32_t now = 0;
  bool clock = false;
  const bool ok = g.running && g.econ.party && engine::WorldTime(&now, &clock) && AskEndTurn(now);
  Log("lua: PSTF_PlayerEndTurn -> %d", ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_TurnLock([on[, quiet]]) -> [tbc] turn_lock on, locked (not the player's turn), orders allowed, End Turn allowed, control
// (0 player, 1 engine, 2 helpless), hold (0 none, 1 order, 2 acting, 3 spell, 4 reaction), turns the engine took, turns lost,
// End Turns refused, ms left of the pause after its spell.
int __cdecl LuaTurnLock(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) g.turn_lock = on == 1;
  const bool party = g.running && PartySlot(g.current) >= 0;
  const int v[] = {g.turn_lock, party && TurnLocked(), party && OrdersOk(),
                   party && g.econ.party && (!g.turn_lock || (!TurnLocked() && MayEndTurn(g.control, g.hold))),
                   static_cast<int>(g.control), static_cast<int>(g.hold), static_cast<int>(g.lock_engine),
                   static_cast<int>(g.lock_lost), static_cast<int>(g.lock_refused),
                   static_cast<int>(party ? g.settle.Left(g.spell_pause_ms) : 0)};
  std::string t;
  for (int x : v) engine::LuaPushNumber(L, x), t += " " + std::to_string(x);
  if (!engine::LuaNumberArg(L, 2, 0)) Log("lua: PSTF_TurnLock ->%s", t.c_str());
  return static_cast<int>(std::size(v));
}
// Test driver: asks for the turn's end whatever runs; it comes once the spell is over (the button and the key are
// PSTF_PlayerEndTurn's rule). Not on a turn the player has no say in.
int __cdecl LuaEndTurn(engine::LuaState* L) {
  const bool ok = g.running && g.econ.party && !TurnLocked();
  if (ok) g.end_requested = true;
  Log("lua: PSTF_EndTurn -> %d", ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_CombatMode([mode[, who]]): mode 1 turn-based, 0 real time, -1 the other one (the HUD button); the switch is
// made on the next tick on the world screen. -> "turn_based running fights switches pending button_sounds".
int __cdecl LuaCombatMode(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) {
    const int m = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
    g.mode_request = m < 0 ? (g.turn_based ? 0 : 1) : (m != 0 ? 1 : 0);
    const std::string who = engine::LuaStringArg(L, 2);
    g.mode_how = who.empty() ? "PSTF_CombatMode" : who;
  }
  char b[96];
  std::snprintf(b, sizeof b, "%d %d %u %d %d %d", g.turn_based ? 1 : 0, g.running ? 1 : 0, g.fights, g.mode_switches,
                g.mode_request, g.mode_sounds);
  Log("lua: PSTF_CombatMode -> %s", b);
  engine::LuaPushString(L, b);
  return 1;
}
// Test helper: the nearest living non-party creature in the party's area becomes an enemy through
// the engine's own Enemy() action function. Returns its id (or -1).
int __cdecl LuaMakeEnemyNearest(engine::LuaState* L) {
  const auto party = engine::PartyIds();
  engine::SpriteInfo me;
  int32_t best = -1;
  long long best_d = -1;
  if (!party.empty() && engine::GetSprite(party[0], &me)) {
    for (const auto& s : engine::AllSprites()) {
      if (s.area != me.area || !s.alive || Contains(party, s.id)) continue;
      const long long dx = s.x - me.x, dy = s.y - me.y, d = dx * dx + dy * dy;
      if (best_d < 0 || d < best_d) best_d = d, best = s.id;
    }
  }
  const bool ok = best != -1 && engine::MakeEnemy(best);
  Log("lua: PSTF_MakeEnemyNearest -> %X (%s)", static_cast<unsigned>(best), ok ? "ok" : "none");
  engine::LuaPushNumber(L, ok ? best : -1);
  return 1;
}

// PSTF_SpritePos(id[, quiet]) -> x, y, hp, ea, name ref, walking (or -1 if no such creature).
// "walking" = the creature has a path, which is what the follow camera uses; the engine's own position
// can advance only every other tick, so tests must not decide "moving" from position deltas alone.
int __cdecl LuaSpritePos(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  const bool ok = engine::GetSprite(id, &s);
  if (engine::LuaNumberArg(L, 2, 0) == 0)
    Log("lua: PSTF_SpritePos(%X) -> %d,%d hp %d ea %u path %d", static_cast<unsigned>(id), s.x, s.y, s.hp, s.ea,
        s.has_path ? 1 : 0);
  engine::LuaPushNumber(L, ok ? s.x : -1);
  engine::LuaPushNumber(L, ok ? s.y : -1);
  engine::LuaPushNumber(L, ok ? s.hp : -1);
  engine::LuaPushNumber(L, ok ? s.ea : -1);
  engine::LuaPushNumber(L, ok ? s.name_ref : -1);  // TLK name (Infinity_FetchString)
  engine::LuaPushNumber(L, ok && s.has_path ? 1 : 0);
  return 6;
}

// PSTF_ViewCenter() -> x, y: the point the viewport is centred on (-1, -1 when no camera). Test probe
// for the camera follow: with interpolation it must change on iterations that did not advance the world.
int __cdecl LuaViewCenter(engine::LuaState* L) {
  int x = 0, y = 0;
  const bool ok = engine::ViewCenter(&x, &y);
  Log("lua: PSTF_ViewCenter -> %d,%d", ok ? x : -1, ok ? y : -1);
  engine::LuaPushNumber(L, ok ? x : -1);
  engine::LuaPushNumber(L, ok ? y : -1);
  return 2;
}

// PSTF_CameraSteps() -> camera follow steps since install, and 1 while the quick pan to a new turn is
// running (a pan is not a follow step). With [tbc] camera_smooth=1 and interpolation on the steps count
// drawn frames, so they grow faster than PSTF_SmoothTicks().
int __cdecl LuaCameraSteps(engine::LuaState* L) {
  Log("lua: PSTF_CameraSteps -> %llu (pan %d)", static_cast<unsigned long long>(g.cam_steps), g.cam_t0 ? 1 : 0);
  engine::LuaPushNumber(L, static_cast<double>(g.cam_steps));
  engine::LuaPushNumber(L, g.cam_t0 ? 1 : 0);
  return 2;
}

// PSTF_FreeView(left, top, right, bottom, die x, y, w, h, x, y, w, h, ..): the HUD's own layout tells what it leaves of the
// screen, where the attack die's box goes and where its pieces are (hud.cpp pstfFreeView).
int __cdecl LuaFreeView(engine::LuaState* L) {
  g.view_free = {engine::LuaNumberArg(L, 1, 0), engine::LuaNumberArg(L, 2, 0), engine::LuaNumberArg(L, 3, 0), engine::LuaNumberArg(L, 4, 0)};
  const auto rect = [L](int i) {  // x, y, w, h
    const double x = engine::LuaNumberArg(L, i, 0), y = engine::LuaNumberArg(L, i + 1, 0);
    return ViewRect{x, y, x + engine::LuaNumberArg(L, i + 2, 0), y + engine::LuaNumberArg(L, i + 3, 0)};
  };
  g.view_die = rect(5);
  g.view_hud.clear();
  for (int i = 9; i < 9 + 4 * 12; i += 4)
    if (const ViewRect r = rect(i); !r.Empty()) g.view_hud.push_back(r);
  return 0;
}
// PSTF_CameraShot([on]) -> [tbc] camera_action on, views moved, times both were in sight, actor, target (-1: a point), and
// where those two are on the screen now: "l,t,r,b;l,t,r,b" in UI px ("" before the first).
int __cdecl LuaCameraShot(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.cam_both = on != 0;
  std::string at;
  if (g.shot_actor != -1)
    for (const ViewRect& r : {ShownBody(g.shot_actor, 0, 0), ShownBody(g.shot_target, g.shot_x, g.shot_y)}) {
      int l = 0, t = 0, rr = 0, b = 0;
      engine::WorldToUi(static_cast<int>(r.l), static_cast<int>(r.t), &l, &t);
      engine::WorldToUi(static_cast<int>(r.r), static_cast<int>(r.b), &rr, &b);
      at += (at.empty() ? "" : ";") + std::to_string(l) + "," + std::to_string(t) + "," + std::to_string(rr) + "," + std::to_string(b);
    }
  for (int v : {g.cam_both ? 1 : 0, g.shots_moved, g.shots_clear, static_cast<int>(g.shot_actor), static_cast<int>(g.shot_target)})
    engine::LuaPushNumber(L, v);
  engine::LuaPushString(L, at.c_str());
  return 6;
}

// Test probe: PSTF_PreviewAt(x, y) makes the hover preview use this world point instead of the
// cursor (PSTF_PreviewAt(-1, -1) = cursor again).
int __cdecl LuaPreviewAt(engine::LuaState* L) {
  g.preview_at = {static_cast<int>(engine::LuaNumberArg(L, 1, -1)), static_cast<int>(engine::LuaNumberArg(L, 2, -1))};
  g.preview_goal = {-1, -1};
  g.logged_preview = false;
  Log("lua: PSTF_PreviewAt -> %d,%d", g.preview_at.x, g.preview_at.y);
  return 0;
}

// PSTF_OverUi(x, y) -> plain, through: is UI point x,y on a menu item, as the engine counts them and with the text the
// mouse goes through left out ([tbc] click_through). No arguments: the mouse.
int __cdecl LuaOverUi(engine::LuaState* L) {
  bool plain = false;
  const int x = static_cast<int>(engine::LuaNumberArg(L, 1, -1)), y = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  const bool through = x < 0 ? engine::CursorOverUi(&plain) : engine::PointOverUi(x, y, &plain);
  Log("lua: PSTF_OverUi(%d, %d) -> %d, %d", x, y, plain ? 1 : 0, through ? 1 : 0);
  engine::LuaPushNumber(L, plain ? 1 : 0);
  engine::LuaPushNumber(L, through ? 1 : 0);
  return 2;
}

// PSTF_PathFt(x, y) -> feet of the preview path of the party leader to world point x,y, or -1 when
// it cannot get there (same search as the hover preview).
int __cdecl LuaPathFt(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const Pt to{static_cast<int>(engine::LuaNumberArg(L, 1, -1)), static_cast<int>(engine::LuaNumberArg(L, 2, -1))};
  double ft = -1;
  engine::SpriteInfo me;
  if (!ids.empty() && engine::GetSprite(ids[0], &me)) {
    const auto pts = PreviewWay(ids[0], {me.x, me.y}, to);
    if (!pts.empty()) ft = PathFeet({me.x, me.y}, pts);
  }
  Log("lua: PSTF_PathFt(%d,%d) -> %.1f", to.x, to.y, ft);
  engine::LuaPushNumber(L, ft);
  return 1;
}

// Probes: PSTF_PartyId(slot) -> creature id; PSTF_WalkCost(x, y) -> the party leader's engine walk cost
// of the cell under world point x,y (0xFF = impassable).
int __cdecl LuaPartyId(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const int slot = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  engine::LuaPushNumber(L, slot >= 0 && slot < static_cast<int>(ids.size()) ? ids[slot] : -1);
  return 1;
}
int __cdecl LuaWalkCost(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const int x = static_cast<int>(engine::LuaNumberArg(L, 1, -1)), y = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  int c = 0xFF;
  bool ground = false;  // second value: walkable ground, whoever stands on it
  if (!ids.empty()) {
    const engine::CellCoster coster = engine::CosterFor(ids[0]);
    c = coster.Cost(x / 16, y / 12);
    ground = coster.Walkable(x / 16, y / 12);
  }
  Log("lua: PSTF_WalkCost(%d,%d) -> %d, ground %d", x, y, c, ground);
  engine::LuaPushNumber(L, c);
  engine::LuaPushNumber(L, ground);
  return 2;
}


// PSTF_Fog([how]) -> cells, explored ones (32 px): how 0 = cover the map again but what the party sees now, 1 = uncover all.
int __cdecl LuaFog(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const int how = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  engine::FogState f;
  const bool ok = !ids.empty() && engine::Fog(ids[0], how, &f);
  Log("lua: PSTF_Fog(%d) -> %d cells, %d explored%s", how, f.cells, f.explored, ok ? "" : " (no area)");
  engine::LuaPushNumber(L, f.cells);
  engine::LuaPushNumber(L, f.explored);
  return 2;
}
// PSTF_FogGoal(min_px) -> x, y: the nearest unexplored walkable ground at least that far to walk for the first party member
// (-1 = none left): where a player who explores goes next.
int __cdecl LuaFogGoal(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const int least = static_cast<int>(engine::LuaNumberArg(L, 1, 400)) / 16;
  engine::FogState f;
  engine::SpriteInfo me;
  int gx = -1, gy = -1;
  if (!ids.empty() && engine::GetSprite(ids[0], &me) && engine::Fog(ids[0], -1, &f)) {
    const engine::CellCoster coster = engine::CosterFor(ids[0]);
    const int w = f.w * 2, h = f.h * 32 / 12;
    std::vector<int> dist(size_t(w) * h, -1);
    std::deque<int> open;
    const int start = std::clamp(me.y / 12, 0, h - 1) * w + std::clamp(me.x / 16, 0, w - 1);
    dist[size_t(start)] = 0;
    open.push_back(start);
    while (!open.empty()) {
      const int at = open.front(), cx = at % w, cy = at / w;
      open.pop_front();
      if (dist[size_t(at)] >= least && !f.Known(cx * 16 + 8, cy * 12 + 6)) {
        gx = cx * 16 + 8, gy = cy * 12 + 6;
        break;
      }
      for (const auto& d : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
        const int nx = cx + d.first, ny = cy + d.second;
        if (nx < 0 || ny < 0 || nx >= w || ny >= h || dist[size_t(ny) * w + nx] >= 0 || !coster.Walkable(nx, ny)) continue;
        dist[size_t(ny) * w + nx] = dist[size_t(at)] + 1;
        open.push_back(ny * w + nx);
      }
    }
  }
  Log("lua: PSTF_FogGoal(%d) -> %d,%d", least * 16, gx, gy);
  engine::LuaPushNumber(L, gx);
  engine::LuaPushNumber(L, gy);
  return 2;
}

// --- effect / roll / action bar probes (tests) -------------------------------------------------
// PSTF_Effects(id) -> "op:type:left;..." of its timed and equipped effects (left = ticks to expiry).
int __cdecl LuaEffects(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string s;
  for (const auto& e : engine::TimedEffects(id)) {
    char b[48];
    std::snprintf(b, sizeof b, "%d:%u:%d;", e.opcode, e.type, e.left);
    s += b;
  }
  Log("lua: PSTF_Effects(%X) -> %s persistent=%d", static_cast<unsigned>(id), s.c_str(), engine::PersistentCount(id));
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// PSTF_HasEffect(id, opcode) -> ticks left of the such effect with the most time left (-1: none, 0: not timed).
int __cdecl LuaHasEffect(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int op = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  int left = -1;
  for (const auto& e : engine::TimedEffects(id))
    if (e.opcode == op && e.left > left) left = e.left;
  if (engine::LuaNumberArg(L, 3, 0) == 0) Log("lua: PSTF_HasEffect(%X, %d) -> %d", static_cast<unsigned>(id), op, left);
  engine::LuaPushNumber(L, left);
  return 1;
}
// PSTF_Objects([source]) -> number of non-creature objects (of that caster); logs each.
int __cdecl LuaObjects(engine::LuaState* L) {
  const auto src = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -2));
  auto objs = engine::AllObjects();
  if (src == -3) {
    // new kinds only: not the area's doors, containers, regions, spawn points... seen at load
    static const uint8_t kStatic[] = {16, 17, 33, 64, 65, 97, 113};
    objs.erase(std::remove_if(objs.begin(), objs.end(), [&](const engine::ObjectInfo& o) {
                 return std::find(std::begin(kStatic), std::end(kStatic), o.type) != std::end(kStatic);
               }), objs.end());
  } else if (src != -2) {
    objs.erase(std::remove_if(objs.begin(), objs.end(), [&](const engine::ObjectInfo& o) { return o.source != src; }), objs.end());
  }
  if (engine::LuaNumberArg(L, 2, 0) == 0) for (const auto& o : objs) {  // 1 = quiet
    std::string raw;
    for (int k = 0; k < 16; ++k) {
      char b[12];
      std::snprintf(b, sizeof b, " %X", static_cast<unsigned>(o.raw[k]));
      raw += b;
    }
    Log("lua: object %X type %u vtbl %llX src %X tgt %X at %d,%d raw+50:%s", static_cast<unsigned>(o.id), o.type,
        static_cast<unsigned long long>(o.vtable), static_cast<unsigned>(o.source), static_cast<unsigned>(o.target),
        o.x, o.y, raw.c_str());
  }
  engine::LuaPushNumber(L, static_cast<double>(objs.size()));
  return 1;
}
// PSTF_TbcCurrent() -> id whose turn it is (-1), round, party turn, action used, acting, feet left.
int __cdecl LuaTbcCurrent(engine::LuaState* L) {
  engine::LuaPushNumber(L, g.running ? g.current : -1);
  engine::LuaPushNumber(L, g.running && g.dir ? g.dir->Round() : 0);
  engine::LuaPushBool(L, g.running && g.econ.party);
  engine::LuaPushBool(L, g.running && g.econ.action_used);
  engine::LuaPushBool(L, g.running && g.econ.acting);
  engine::LuaPushNumber(L, g.running ? g.econ.move_ft : 0);
  engine::LuaPushNumber(L, g.running ? g.econ.act_action : 0);  // the action that took the turn's action (G12)
  return 7;
}
// PSTF_Swarm([on[, max]]) -> "id,id,..." whose turn it is (one id: no swarm), [tbc] swarm on, max, swarms formed, turns
// taken in them, the largest. on = 0/1 switches the option (from the next turn; kinds are given as a creature joins).
int __cdecl LuaSwarm(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1)), max = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  if (on == 0 || on == 1) g.swarm = on == 1;
  if (max >= 2) g.swarm_max = std::min(max, kSwarmMaxLimit);
  if (on >= 0 || max >= 0) {
    ApplySwarmRule();
    Log("tbc: swarms %s, at most %d (probe)", g.swarm ? "on" : "off", g.swarm_max);
  }
  std::string ids;
  if (g.running && g.current != -1) {
    ids = std::to_string(g.current);
    for (const Turn& t : g.mates) ids += "," + std::to_string(t.current);
  }
  engine::LuaPushString(L, ids.c_str());
  engine::LuaPushNumber(L, g.swarm ? 1 : 0);
  engine::LuaPushNumber(L, g.swarm_max);
  engine::LuaPushNumber(L, g.swarms);
  engine::LuaPushNumber(L, g.swarm_turns);
  engine::LuaPushNumber(L, g.swarm_largest);
  return 6;
}
// PSTF_TurnSwitch(id): the player's orders go to that member of the party group that acts now (a click on its card or
// portrait). -> false when it cannot: not in the group, not this player's, or the one with the orders still aims.
int __cdecl LuaTurnSwitch(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  bool ok = g.running && PartyGroup() && id != g.current && !FocusAims();
  ok = ok && std::any_of(g.mates.begin(), g.mates.end(), [&](const Turn& t) { return t.current == id && Commandable(t); });
  if (ok) g.switch_to = id;  // on the tick
  Log("lua: PSTF_TurnSwitch(%X) -> %d", static_cast<unsigned>(id), ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_SharedTurns([on]) -> "id,id,.." of the party group that acts now, the one with the orders first ("" = no group),
// "id:feet:action used:hold;.." of each, [tbc] shared_turns on, groups so far, the largest, switches, "id,.." of the selected party members.
int __cdecl LuaSharedTurns(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) g.shared = on == 1, ApplySwarmRule();
  std::string ids, each;
  if (g.running && PartyGroup())
    ForActing([&] {
      ids += (ids.empty() ? "" : ",") + std::to_string(g.current);
      char b[80];
      std::snprintf(b, sizeof b, "%d:%.1f:%d:%d;", g.current, g.econ.move_ft, g.econ.action_used ? 1 : 0, static_cast<int>(g.hold));
      each += b;
    });
  engine::LuaPushString(L, ids.c_str());
  engine::LuaPushString(L, each.c_str());
  engine::LuaPushNumber(L, g.shared ? 1 : 0);
  engine::LuaPushNumber(L, g.groups);
  engine::LuaPushNumber(L, g.group_largest);
  engine::LuaPushNumber(L, g.switches);
  std::string sel;
  for (int32_t id : g.party)
    if (engine::IsSelected(id)) sel += (sel.empty() ? "" : ",") + std::to_string(id);
  engine::LuaPushString(L, sel.c_str());
  return 7;
}
// PSTF_SetInitiative(id, n): tests set the order up (from the next turn on; higher or lower first as in InitBefore).
int __cdecl LuaSetInitiative(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int n = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  const bool ok = g.running && g.dir && g.dir->SetInitiative(id, n);
  Log("lua: PSTF_SetInitiative(%X, %d) -> %d", static_cast<unsigned>(id), n, ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_Regions([radius px]) -> "id:kind:trapped:detected:name:script:x,y;..." trigger regions (kind trap|info|travel,
// x,y = a point inside it), doors and containers (door|box: trapped/detected -1, script -) near the party leader.
int __cdecl LuaRegions(engine::LuaState* L) {
  const int radius = static_cast<int>(engine::LuaNumberArg(L, 1, 100000));
  const std::vector<int32_t> party = engine::PartyIds();
  std::string out;
  engine::SpriteInfo me;
  if (!party.empty() && engine::GetSprite(party[0], &me)) {
    for (const auto& ri : engine::RegionsNear(party[0])) {
      std::vector<RegionPt> poly;
      for (size_t i = 0; i + 1 < ri.xy.size(); i += 2) poly.push_back({ri.xy[i], ri.xy[i + 1]});
      const RegionPt c = InsidePoint(poly, ri.l, ri.t, ri.r, ri.b);
      const double dx = c.x - me.x, dy = c.y - me.y;
      if (dx * dx + dy * dy > static_cast<double>(radius) * radius) continue;
      char b[200];
      std::snprintf(b, sizeof b, "%d:%s:%d:%d:%s:%s:%d,%d;", ri.id, RegionKindName(ri.kind), ri.trapped ? 1 : 0,
                    ri.detected ? 1 : 0, ri.name.c_str(), ri.script.empty() ? "-" : ri.script.c_str(), c.x, c.y);
      out += b;
    }
    // doors/boxes: LockObjects gives "id:door|box:locked:difficulty:x,y:name;"
    const std::string lk = engine::LockObjects(party[0], radius);
    size_t p = 0;
    while (p < lk.size()) {
      const size_t e = lk.find(';', p);
      const std::string item = lk.substr(p, e == std::string::npos ? std::string::npos : e - p);
      p = e == std::string::npos ? lk.size() : e + 1;
      std::vector<std::string> f;
      size_t q = 0;
      while (f.size() < 5) {
        const size_t c2 = item.find(':', q);
        if (c2 == std::string::npos || f.size() == 4) {
          f.push_back(item.substr(q));
          break;
        }
        f.push_back(item.substr(q, c2 - q));
        q = c2 + 1;
      }
      // f: id, kind, locked, difficulty, "x,y:name"
      if (f.size() == 5) {
        const size_t c3 = f[4].find(':');
        const std::string xy = f[4].substr(0, c3), name = c3 == std::string::npos ? "" : f[4].substr(c3 + 1);
        bool tr = false, de = false;
        const bool box = f[1] == "box" && engine::ContainerTrap(static_cast<int32_t>(std::strtol(f[0].c_str(), nullptr, 10)), &tr, &de);
        out += f[0] + ":" + f[1] + (box ? std::string(":") + (tr ? "1" : "0") + ":" + (de ? "1" : "0") : std::string(":-1:-1")) +
               ":" + name + ":-:" + xy + ";";
      }
    }
  }
  Log("lua: PSTF_Regions -> %s", out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}
// PSTF_RegionEnter(actor, region id) -> x, y: the actor walks to a point inside the region (MoveToPoint, its queue
// taken over: a ground click); -1, -1 when there is no such region.
int __cdecl LuaRegionEnter(engine::LuaState* L) {
  const auto actor = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const auto rid = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  RegionPt c{-1, -1};
  for (const auto& ri : engine::RegionsNear(actor)) {
    if (ri.id != rid) continue;
    std::vector<RegionPt> poly;
    for (size_t i = 0; i + 1 < ri.xy.size(); i += 2) poly.push_back({ri.xy[i], ri.xy[i + 1]});
    c = InsidePoint(poly, ri.l, ri.t, ri.r, ri.b);
  }
  if (c.x >= 0) {
    engine::ClearAI(actor);
    engine::EvalAs(actor, "MoveToPoint([" + std::to_string(c.x) + "." + std::to_string(c.y) + "])");
  }
  Log("lua: PSTF_RegionEnter(%X, %X) -> %d,%d", static_cast<unsigned>(actor), static_cast<unsigned>(rid), c.x, c.y);
  engine::LuaPushNumber(L, c.x);
  engine::LuaPushNumber(L, c.y);
  return 2;
}
// PSTF_SetTrap(region or container id, trapped, detected) -> its flags (-1: none such). Test probe: arms or
// disarms a trap region (a walkthrough save's traps are often sprung already).
int __cdecl LuaSetTrap(engine::LuaState* L) {
  const auto rid = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool tr = engine::LuaNumberArg(L, 2, 1) != 0, de = engine::LuaNumberArg(L, 3, 0) != 0;
  const int64_t f = engine::SetRegionTrap(rid, tr, de);
  Log("lua: PSTF_SetTrap(%X, %d, %d) -> flags %llX", static_cast<unsigned>(rid), tr ? 1 : 0, de ? 1 : 0, static_cast<long long>(f));
  engine::LuaPushNumber(L, static_cast<double>(f));
  return 1;
}
// PSTF_RoundTicks() -> world ticks of the last whole round, rounds measured, mean (this fight).
int __cdecl LuaRoundTicks(engine::LuaState* L) {
  const double mean = g.rt_n ? static_cast<double>(g.rt_sum) / g.rt_n : 0.0;
  Log("lua: PSTF_RoundTicks -> last %u, rounds %u, mean %.1f", g.rt_last, g.rt_n, mean);
  engine::LuaPushNumber(L, g.rt_last);
  engine::LuaPushNumber(L, g.rt_n);
  engine::LuaPushNumber(L, mean);
  return 3;
}
// PSTF_AreaRes([id]) -> the area resref of id's area (party leader by default): area-scoped variables use it.
int __cdecl LuaAreaRes(engine::LuaState* L) {
  const std::vector<int32_t> party = engine::PartyIds();
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, party.empty() ? -1 : party[0]));
  const std::string r = engine::ActorAreaRes(id);
  engine::LuaPushString(L, r.c_str());
  return 1;
}
// PSTF_Clocks() -> world timer ticks (CInfGame +0x7820: effects, SetGlobalTimerRandom, area Waits), real-time ticks
// (+0xCE14: PST SetGlobalTimer / RealSetGlobalTimer and their GlobalTimer* triggers; CBaldurEngine::TimerUpdate).
int __cdecl LuaClocks(engine::LuaState* L) {
  uint32_t w = 0, r = 0;
  engine::WorldTime(&w, nullptr);
  engine::RealTime(&r);
  engine::LuaPushNumber(L, w);
  engine::LuaPushNumber(L, r);
  return 2;
}
// PSTF_Cutscene() -> 1 while the engine is in cutscene mode.
int __cdecl LuaCutscene(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::CutsceneMode() ? 1 : 0);
  return 1;
}
// PSTF_FightId(i) -> id of the i-th combatant (1-based, initiative order), -1 past the end.
int __cdecl LuaFightId(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  int32_t id = -1;
  if (g.running && g.dir) {
    const auto order = g.dir->Order();
    if (i >= 1 && i <= static_cast<int>(order.size())) id = order[i - 1];
  }
  engine::LuaPushNumber(L, id);
  return 1;
}
// PSTF_Side(id[, quiet]) -> its fight side (0 not in the fight, 1 party side, 2 hostile side), its current
// action's target id (-1 none), its action id, its EA, its script name.
int __cdecl LuaSide(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool quiet = engine::LuaNumberArg(L, 2, 0) != 0;
  const Combatant* c = g.running && g.dir ? g.dir->Find(id) : nullptr;
  const int side = c ? (c->r.side == Side::Hostile ? 2 : 1) : 0;
  engine::SpriteInfo s;
  const bool ok = engine::GetSprite(id, &s);
  if (!quiet)
    Log("lua: PSTF_Side(%X) -> side %d, target %X, action %u, ea %u", static_cast<unsigned>(id), side,
        static_cast<unsigned>(ok ? s.target : -1), ok ? s.action : 0, ok ? s.ea : 0);
  engine::LuaPushNumber(L, side);
  engine::LuaPushNumber(L, ok ? s.target : -1);
  engine::LuaPushNumber(L, ok ? s.action : 0);
  engine::LuaPushNumber(L, ok ? s.ea : -1);
  engine::LuaPushString(L, engine::ScriptName(id).c_str());
  return 5;
}
// PSTF_Seen(id) -> the party's vis bits on its tile (0 unseen, -1 unreadable), engaged (1/0): the census's sight rule.
int __cdecl LuaSeen(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int bits = engine::PartyVisBits(id);
  std::vector<Seen> all;
  for (const auto& s : engine::AllSprites())
    all.push_back({s.id, Contains(g.party, s.id), s.ea, s.alive, s.x, s.y, s.target,
                   IsAttackAction(s.action) || IsCastAction(s.action)});
  bool engaged = false;
  for (const auto& s : all)
    if (s.id == id) engaged = Engaged(s, all, g.in);
  Log("lua: PSTF_Seen(%X) -> vis %X, engaged %d", static_cast<unsigned>(id), static_cast<unsigned>(bits), engaged ? 1 : 0);
  engine::LuaPushNumber(L, bits);
  engine::LuaPushNumber(L, engaged ? 1 : 0);
  return 2;
}
// PSTF_MakeEnemy(id) -> the engine's Enemy() on that creature.
// PSTF_GroundFx(kind, id) -> 1: plays a maneuver ground effect at the creature's feet (0 run burst, 1 run trail,
// 2 withdraw smoke, 3 withdraw trail, 4 knock-down dust, 5 block, 6 sparks, 7 Turn Undead's light), as UseManeuver/RunDust/ApplyTrips do. For screenshots.
int __cdecl LuaGroundFx(engine::LuaState* L) {
  const int k = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  static const State::FxKind kinds[] = {State::FxKind::RunBurst, State::FxKind::RunTrail, State::FxKind::Smoke,
                                        State::FxKind::SmokeTrail, State::FxKind::KnockDust, State::FxKind::Shield, State::FxKind::Sparks,
                                        State::FxKind::TurnLight};
  const bool ok = k >= 0 && k < 8;
  if (ok && k >= 5) AddFx(kinds[k], id, 0, 0);  // block's: they move with their creature
  else if (ok) AddFxAtFeet(kinds[k], id);
  Log("lua: PSTF_GroundFx(%d, %X) -> %d (ground_fx %d)", k, static_cast<unsigned>(id), ok ? 1 : 0, g.ground_fx ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
int __cdecl LuaMakeEnemy(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool ok = engine::MakeEnemy(id);
  Log("lua: PSTF_MakeEnemy(%X) -> %d", static_cast<unsigned>(id), ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_EvalAs(id, bcs[, takeover]) -> queues BCS actions on any creature (engine console path, engine/sprites.h).
int __cdecl LuaEvalAs(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string text = engine::LuaStringArg(L, 2);
  const bool takeover = engine::LuaNumberArg(L, 3, 0) != 0;  // clear its actions first, scripts wait
  if (takeover) engine::ClearAI(id);
  const bool ok = engine::EvalAs(id, text);
  if (takeover) engine::SetNoInterrupt(id);
  Log("lua: PSTF_EvalAs(%X, %s) -> %d", static_cast<unsigned>(id), text.c_str(), ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_SetHp(id, hp[, max]): test helper (keeps a target alive across a spell suite) -> 1 when the engine took it.
// The engine clamps current HP to max HP when it re-evaluates effects: max (> 0) sets the base max HP too.
int __cdecl LuaSetHp(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int hp = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  const int max_hp = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  const bool ok = engine::SetHpForTest(id, hp, max_hp);
  Log("lua: PSTF_SetHp(%X, %d, max %d) -> %d", static_cast<unsigned>(id), hp, max_hp, ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}
// PSTF_CursorWorld() -> world x, y under the real cursor, its screen x, y (game window px), the engine's picked
// object id; -1s when the cursor is off the world view. Showcase recordings aim the real mouse with it (screen = world - (wx - sx)).
int __cdecl LuaCursorWorld(engine::LuaState* L) {
  int wx = -1, wy = -1, sx = -1, sy = -1;
  if (!engine::CursorWorld(&wx, &wy, &sx, &sy)) wx = wy = sx = sy = -1;
  for (int v : {wx, wy, sx, sy}) engine::LuaPushNumber(L, v);
  engine::LuaPushNumber(L, engine::PickedId());
  return 5;
}
// PSTF_BarShift(slot, on) -> 1 when that slot needed the engine's right-click entry put right (ActionBarShiftSlot11).
int __cdecl LuaBarShift(engine::LuaState* L) {
  const int slot = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  const bool on = engine::LuaNumberArg(L, 2, 0) != 0;
  const bool did = engine::ActionBarShiftSlot11(slot, on);
  if (did && on) Log("tbc: bar slot 11 right-click: list entry 11 asked for instead of 22");
  engine::LuaPushNumber(L, did ? 1 : 0);
  return 1;
}
// PSTF_HitNeeds(attacker, target) -> lowest natural d20 that hits with the selected weapon (0 unknown), the chance in %,
// the THAC0 - AC chance in %, swings checked against their dry run so far, wrong ones.
int __cdecl LuaHitNeeds(engine::LuaState* L) {
  const int32_t a = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)), t = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  const int n = engine::HitNeeds(a, t);
  engine::CombatStats sa, st;
  const int plain = engine::GetCombatStats(a, &sa) && engine::GetCombatStats(t, &st) ? HitChancePercent(sa.thac0, st.ac) : -1;
  Log("lua: PSTF_HitNeeds(%s, %s) -> natural %d+, %d%% (THAC0 - AC: %d%%), %d swings checked, %d wrong", Who(a).c_str(),
      Who(t).c_str(), n, HitChanceNatural(n), plain, g.hit_checks, g.hit_wrong);
  for (int v : {n, HitChanceNatural(n), plain, g.hit_checks, g.hit_wrong}) engine::LuaPushNumber(L, v);
  return 5;
}
// PSTF_Renderable(id[, quiet]) -> 1 drawn by the engine / 0 hidden / -1 no creature, how often something of ours was left out
// for a hidden creature, 1 while a spell cinematic drives the camera.
int __cdecl LuaRenderable(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  const int r = engine::GetSprite(id, &s) ? (s.renderable ? 1 : 0) : -1;
  const int cam = engine::CinematicCamera() ? 1 : 0;
  if (engine::LuaNumberArg(L, 2, 0) == 0)
    Log("lua: PSTF_Renderable(%s) -> %d, skips %llu, cinematic camera %d", Who(id).c_str(), r,
        static_cast<unsigned long long>(engine::HiddenSkips()), cam);
  engine::LuaPushNumber(L, r);
  engine::LuaPushNumber(L, static_cast<double>(engine::HiddenSkips()));
  engine::LuaPushNumber(L, cam);
  return 3;
}
// PSTF_HoverAt(x, y): the hover card uses this world point instead of the cursor (-1,-1: cursor).
// PSTF_HeadText([reset]) -> hook in place, engine head texts drawn, hidden, last creature, hover card's creature, mode.
int __cdecl LuaHeadText(engine::LuaState* L) {
  if (engine::LuaNumberArg(L, 1, 0) != 0) g.head_shown = g.head_hidden = 0, g.head_last = -1;
  engine::LuaPushNumber(L, g.head_hook ? 1 : 0);
  engine::LuaPushNumber(L, g.head_shown);
  engine::LuaPushNumber(L, g.head_hidden);
  engine::LuaPushNumber(L, g.head_last);
  engine::LuaPushNumber(L, g.card_id);
  engine::LuaPushNumber(L, g.head_text ? 1 : 0);
  Log("lua: PSTF_HeadText -> hook %d shown %u hidden %u last %X card %X mode %d", g.head_hook ? 1 : 0, g.head_shown,
      g.head_hidden, static_cast<unsigned>(g.head_last), static_cast<unsigned>(g.card_id), g.head_text ? 1 : 0);
  return 6;
}
// PSTF_Cards([quiet]) -> deaths animated, greys, dying now, fall menus loaded (0/1), "ID:look:icons;.." of the row
// as last shown (look = colour | grey <why> | dying)
int __cdecl LuaCards(engine::LuaState* L) {
  std::string list;
  for (int32_t id : g.card_row.Shown()) {
    char b[96];
    const auto why = g.card_grey_why.find(id);
    const auto ic = g.card_icons.find(id);
    const bool dying = g.card_row.IsDying(id);
    std::snprintf(b, sizeof b, "%X:%s:%zu;", static_cast<unsigned>(id),
                  dying ? "dying" : why == g.card_grey_why.end() || why->second.empty() ? "colour" : ("grey " + why->second).c_str(),
                  ic == g.card_icons.end() ? size_t{0} : ic->second.size());
    list += b;
  }
  engine::LuaPushNumber(L, g.card_deaths);
  engine::LuaPushNumber(L, g.card_greys);
  engine::LuaPushNumber(L, static_cast<double>(g.card_row.Dying()));
  engine::LuaPushNumber(L, g.card_falls ? 1 : 0);
  engine::LuaPushString(L, list.c_str());
  if (engine::LuaNumberArg(L, 1, 0) == 0)
    Log("lua: PSTF_Cards -> deaths %u greys %u dying %zu falls %d %s", g.card_deaths, g.card_greys, g.card_row.Dying(),
        g.card_falls ? 1 : 0, list.c_str());
  return 5;
}
int __cdecl LuaHoverAt(engine::LuaState* L) {
  g.hover_at = {static_cast<int>(engine::LuaNumberArg(L, 1, -1)), static_cast<int>(engine::LuaNumberArg(L, 2, -1))};
  return 0;
}
// PSTF_DiceRect(sw, sh, bg3, bar_top) -> x, y, w, h, die box, die centre x, y, text x: the attack die panel above the
// bar's left end, clear of the portrait column, and its inner layout (attack_die.h DiePanelRect, kDie*).
int __cdecl LuaDiceRect(engine::LuaState* L) {
  auto n = [L](int i) { return static_cast<int>(engine::LuaNumberArg(L, i, 0)); };
  const DieRect r = DiePanelRect(n(1), n(2), n(3) != 0, kStatusPortraitPx, kStatusIcons / 2, n(4));
  g.die_rect[0] = r.x, g.die_rect[1] = r.y, g.die_rect[2] = r.w, g.die_rect[3] = r.h;
  for (int v : {r.x, r.y, r.w, r.h, kDieBox, r.x + kDieCx, r.y + kDieCy, r.x + kDieTextX}) engine::LuaPushNumber(L, v);
  return 8;
}
// PSTF_AttackDieDraw(cx, cy, box, ui_w, ui_h) -> 1 drawn (GL), 0 (the BAM shows). From the die item's frame lua.
int __cdecl LuaAttackDieDraw(engine::LuaState* L) {
  auto n = [L](int i) { return float(engine::LuaNumberArg(L, i, 0)); };
  const uint32_t now = plat::Ticks32();
  bool drawn = false;
  if (g.dice_panel && g.die.Visible()) {
    drawn = engine::DrawDie(g.die.FrameAt(now), n(1), n(2), n(3), n(4), n(5), &DieColorsOf(g.die.Look(now)),
                            float(g.die.Alpha(now)));
    ++(drawn ? g.die_draws : g.die_fails);
  }
  engine::LuaPushNumber(L, drawn ? 1 : 0);
  return 1;
}
// PSTF_InitOn() -> 1 while initiative dice are out or about to be thrown (the menu PSTF_INIT is up).
int __cdecl LuaInitOn(engine::LuaState* L) {
  engine::LuaPushNumber(L, (g.ini_on || !g.ini_pending.empty()) && g.running ? 1 : 0);
  return 1;
}
// PSTF_InitTick(sw, sh) -> on, alpha, banner alpha, banner scale: once per drawn frame from the menu (throws pending
// dice, follows the view, plays the sounds that are due, ends the throw).
int __cdecl LuaInitTick(engine::LuaState* L) {
  const double sw = engine::LuaNumberArg(L, 1, 0), sh = engine::LuaNumberArg(L, 2, 0);
  if (!g.ini_pending.empty() && sw > 0 && sh > 0 && g.running) StartInitThrow(sw, sh);
  double t = g.ini_on ? IniMs() : 0;
  if (g.ini_on && t >= g.ini.EndMs()) {
    g.ini_on = false;
    Log("tbc: initiative dice put away after %.0f ms (%d sounds played)%s", t, g.ini_snd_played,
        g.ini_banner ? ": the portraits show" : "");
  }
  if (!g.ini_on) {
    engine::LuaPushNumber(L, 0);
    engine::LuaPushNumber(L, 0);
    engine::LuaPushNumber(L, 0);
    engine::LuaPushNumber(L, 1);
    return 4;
  }
  PlayInitSounds(t);
  engine::LuaPushNumber(L, 1);
  engine::LuaPushNumber(L, g.ini.Alpha(t));
  engine::LuaPushNumber(L, g.ini_banner ? BannerAlpha(t, g.ini.FadeStartMs()) : 0.0);
  engine::LuaPushNumber(L, BannerScale(t));
  return 4;
}
// PSTF_InitDraw(sw, sh): every die, shadows first, then the dice lowest first (from the full-screen item's frame).
int __cdecl LuaInitDraw(engine::LuaState* L) {
  const float sw = static_cast<float>(engine::LuaNumberArg(L, 1, 0)), sh = static_cast<float>(engine::LuaNumberArg(L, 2, 0));
  int drawn = 0;
  if (g.ini_on) {
    const double t = IniMs(), alpha = g.ini.Alpha(t), r = g.ini.Radius();
    std::vector<std::pair<double, size_t>> order;
    std::vector<InitDieAt> at;
    for (size_t i = 0; i < g.ini_dice.size() && i < g.ini.Dice().size(); ++i) {
      at.push_back(g.ini.At(i, t));
      order.push_back({at.back().z, i});
    }
    std::sort(order.begin(), order.end());
    auto lookOf = [&](size_t i, int shadow, double a) {
      const InitDieStyle& st = g.ini_dice[i].style ? *g.ini_dice[i].style : InitStyleFor("", false, g.ini_dice[i].foe);
      engine::D10Look look;
      look.colors = &st.c;
      look.mat = static_cast<int>(st.mat);
      for (int k = 0; k < 3; ++k) look.accent[k] = st.accent[k];
      look.speck = static_cast<float>(st.speck);
      look.shadow = shadow;
      look.alpha = static_cast<float>(a);
      return look;
    };
    // soft shadows on the floor first, then each die (lowest first) over its own dark rim
    for (const auto& o : order) {
      const size_t i = o.second;
      if (!g.ini.Started(i, t)) continue;
      const InitDieAt& a = at[i];
      const InitLift lift = LiftAt(a.z, r);
      if (engine::DrawD10(a.pose, float(a.x + lift.shadow_dx), float(a.y + lift.shadow_dy), float(r * lift.shadow_size), sw, sh,
                          lookOf(i, 2, alpha * lift.shadow_alpha))) ++drawn;
      else ++g.ini_fails;
    }
    for (const auto& o : order) {
      const size_t i = o.second;
      if (!g.ini.Started(i, t)) continue;
      const InitDieAt& a = at[i];
      const double size = r * LiftAt(a.z, r).scale;
      engine::DrawD10(a.pose, float(a.x), float(a.y), float(size + std::max(1.5, size * 0.045)), sw, sh, lookOf(i, 1, alpha * 0.9));
      if (engine::DrawD10(a.pose, float(a.x), float(a.y), float(size), sw, sh, lookOf(i, 0, alpha))) ++drawn;
      else ++g.ini_fails;
    }
    ++g.ini_draws;
  }
  engine::LuaPushNumber(L, drawn);
  return 1;
}
// PSTF_InitIcon(cx, cy, r, sw, sh): the banner's die, a white d10 turning once as the banner pops, then swaying.
int __cdecl LuaInitIcon(engine::LuaState* L) {
  if (!g.ini_on) return 0;
  const double t = IniMs();
  const float cx = float(engine::LuaNumberArg(L, 1, 0)), cy = float(engine::LuaNumberArg(L, 2, 0)), r = float(engine::LuaNumberArg(L, 3, 20));
  const float sw = float(engine::LuaNumberArg(L, 4, 0)), sh = float(engine::LuaNumberArg(L, 5, 0));
  const double turn = t < 500 ? (1 - t / 500) * (1 - t / 500) * 6.283185307179586 : 0;
  const ad::M3 pose = ad::Mul(ad::Mul(ad::AxisAngle({0, 1, 0}, turn + 0.12 * std::sin(t * 0.0021)),
                                      ad::AxisAngle({1, 0, 0}, 0.08 * std::sin(t * 0.0017 + 1.1))),
                              d10::RestPose(10));
  engine::D10Look look;
  // white with dark numbers and edges, as the clip's banner die
  static const ad::Colors white{{232, 230, 224}, {255, 255, 255}, {250, 250, 248}, {26, 24, 22}, {70, 66, 60}};
  look.colors = &white;
  look.alpha = static_cast<float>(g.ini_banner ? BannerAlpha(t, g.ini.FadeStartMs()) : 0.0);
  engine::DrawD10(pose, cx, cy, r, sw, sh, look);
  return 0;
}
// PSTF_InitLabel(i) -> on, x, y, its owner's name: under die i once it lies still (the dice are scattered, as in the clip).
int __cdecl LuaInitLabel(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, 0)) - 1;
  bool on = g.ini_on && i >= 0 && i < static_cast<int>(g.ini_dice.size()) && i < static_cast<int>(g.ini.Dice().size());
  double x = 0, y = 0;
  std::string text;
  if (on) {
    const double t = IniMs();
    const InitSimDie& d = g.ini.Dice()[i];
    on = t >= d.stop_ms + kLabelDelayMs;
    if (on) {
      const InitDieAt a = g.ini.At(i, t);
      x = a.x, y = a.y + g.ini.Radius() * 1.05 + 10;
      const auto nm = g.names.find(g.ini_dice[i].id);
      text = nm != g.names.end() && !nm->second.empty() ? nm->second : (g.ini_dice[i].foe ? "Foe" : "Ally");
    }
  }
  engine::LuaPushNumber(L, on ? 1 : 0);
  engine::LuaPushNumber(L, x);
  engine::LuaPushNumber(L, y);
  engine::LuaPushString(L, text.c_str());
  return 4;
}
// PSTF_InitDice([quiet]) -> on, dice, throws, ms into the throw, ms when all lie still, end ms, dice showing their roll,
// knocks, sounds played, draws, failed draws, portraits hidden (probe; logged unless quiet).
int __cdecl LuaInitDice(engine::LuaState* L) {
  const bool quiet = engine::LuaNumberArg(L, 1, 0) != 0;
  int match = 0;
  for (size_t i = 0; i < g.ini_dice.size() && i < g.ini.Dice().size(); ++i) {
    const InitDieAt a = g.ini.At(i, 1e9);
    if (d10::D10().num[d10::FrontFace(a.pose)] == g.ini_dice[i].roll) ++match;
  }
  const double t = g.ini_on ? IniMs() : -1;
  const bool hidden = g.ini_banner && (g.ini_on || !g.ini_pending.empty());
  engine::LuaPushNumber(L, g.ini_on ? 1 : (g.ini_pending.empty() ? 0 : 2));
  engine::LuaPushNumber(L, static_cast<double>(g.ini_dice.size()));
  engine::LuaPushNumber(L, g.ini_throws);
  engine::LuaPushNumber(L, t);
  engine::LuaPushNumber(L, g.ini.SettleMs());
  engine::LuaPushNumber(L, g.ini.EndMs());
  engine::LuaPushNumber(L, match);
  engine::LuaPushNumber(L, g.ini.Knocks());
  engine::LuaPushNumber(L, g.ini_snd_played);
  engine::LuaPushNumber(L, g.ini_draws);
  engine::LuaPushNumber(L, g.ini_fails);
  engine::LuaPushNumber(L, hidden ? 1 : 0);
  if (!quiet)
    Log("lua: PSTF_InitDice -> %s, %zu dice, %d throws, t %.0f, still at %.0f, end %.0f, %d showing their roll, %d knocks, "
        "%d sounds, %d draws, %d failed, portraits %s",
        g.ini_on ? "on" : g.ini_pending.empty() ? "off" : "pending", g.ini_dice.size(), g.ini_throws, t, g.ini.SettleMs(),
        g.ini.EndMs(), match, g.ini.Knocks(), g.ini_snd_played, g.ini_draws, g.ini_fails, hidden ? "hidden" : "shown");
  return 12;
}
// PSTF_AttackDieFrame() -> the PFD20 BAM frame when GL is unavailable (33 + n = n at rest, 0..23 tumbling).
int __cdecl LuaAttackDieFrame(engine::LuaState* L) {
  const uint32_t now = plat::Ticks32();
  const int f = g.die.sure ? 1 : g.die.Settled(now) ? 33 + g.die.roll : static_cast<int>((now - g.die.spin_t0) / 40 % 24);
  engine::LuaPushNumber(L, f);
  return 1;
}
// PSTF_AttackDie() -> "phase roll total look settled alpha spins rolls draws fails x,y,w,h" (probe).
int __cdecl LuaAttackDie(engine::LuaState* L) {
  const uint32_t now = plat::Ticks32();
  const AttackDie& d = g.die;
  char b[192];
  std::snprintf(b, sizeof b, "%s %d %d %s %d %.2f %d %d %d %d %d,%d,%d,%d",
                d.phase == AttackDie::Idle ? "idle" : d.phase == AttackDie::Spin ? "spin" : "result", d.roll, d.total,
                d.Look(now) == DieLook::CritHit ? "crit" : d.Look(now) == DieLook::CritMiss ? "fumble" : "plain",
                d.Settled(now) ? 1 : 0, d.Alpha(now), g.die_spins, g.die_rolls, g.die_draws, g.die_fails, g.die_rect[0],
                g.die_rect[1], g.die_rect[2], g.die_rect[3]);
  // tests call it every tick: logged when something but the draw count changed
  char key[96];
  std::snprintf(key, sizeof key, "%d %d %d %d %d %d %d %d", int(d.phase), d.roll, d.total, int(d.Look(now)),
                d.Settled(now) ? 1 : 0, g.die_spins, g.die_rolls, g.die_fails);
  static std::string last;
  if (last != key) Log("lua: PSTF_AttackDie -> %s", b);
  last = key;
  engine::LuaPushString(L, b);
  return 1;
}
// PSTF_RollProbe(kind, success, roll[, crit]): test probe. kind 0: an attack roll of the active creature on the
// attack die (as if the engine had rolled it, total = roll + 2, needs 12); kind 1: the save result sound.
int __cdecl LuaRollProbe(engine::LuaState* L) {
  const int kind = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const bool ok = engine::LuaNumberArg(L, 2, 0) != 0;
  const int roll = static_cast<int>(engine::LuaNumberArg(L, 3, 10));
  if (kind == 1) {
    PlayResultSound(ok);
    Log("lua: PSTF_RollProbe -> save sound");
    return 0;
  }
  const bool shown = g.running && g.dice_panel;
  if (shown) {
    g.die.Rolled(plat::Ticks32(), g.current, g.party.empty() ? -1 : g.party[0], roll, roll + 2, 12, ok,
                 engine::LuaNumberArg(L, 4, 0) != 0, 0);
    ++g.die_rolls;
  }
  Log("lua: PSTF_RollProbe -> %s", shown ? "shown" : "no fight or dice_panel off");
  return 0;
}
// PSTF_SaveTest(target, save_bits[, bonus]): a harmless effect (AC +0 for 1 s) with that save (1 spell, 2 breath,
// 4 death, 8 wands, 16 polymorph), added the way a trip's knock-down is.
int __cdecl LuaSaveTest(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::EffectSpec e;
  e.duration = 1;
  e.save_type = static_cast<uint32_t>(engine::LuaNumberArg(L, 2, 1));
  e.save_bonus = static_cast<int32_t>(engine::LuaNumberArg(L, 3, 0));
  const bool ok = engine::ApplyEffect(id, id, e);
  Log("lua: PSTF_SaveTest(%s, 0x%X, %+d) -> %d", Who(id).c_str(), e.save_type, e.save_bonus, ok ? 1 : 0);
  engine::LuaPushNumber(L, ok ? 1 : 0);
  return 1;
}
// PSTF_SaveRolls(id) -> "death,wands,poly,breath,spell,resist,prob,wildlevel,wildsurge": the roll bytes the next effect
// pass rolls again (so a save's own roll is in the log line of that save, not here).
int __cdecl LuaSaveRolls(engine::LuaState* L) {
  const std::string s = engine::SaveRollBytes(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)));
  Log("lua: PSTF_SaveRolls -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// PSTF_SetName(id, name): the HUD's Lua tells the combat log a creature's TLK name.
int __cdecl LuaSetName(engine::LuaState* L) {
  g.names[static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1))] = engine::LuaStringArg(L, 2);
  return 0;
}
// PSTF_SetTlk(strref, text): the answer to TlkText.
int __cdecl LuaSetTlk(engine::LuaState* L) {
  g.tlk[static_cast<int>(engine::LuaNumberArg(L, 1, -1))] = engine::LuaStringArg(L, 2);
  return 0;
}
// PSTF_WorldTicks() -> the world clock.
int __cdecl LuaWorldTicks(engine::LuaState* L) {
  uint32_t t = 0;
  bool r = false;
  engine::WorldTime(&t, &r);
  engine::LuaPushNumber(L, t);
  return 1;
}
// PSTF_Near(radius) -> logs every creature within radius px of the party leader (id, ea, hp, pos, name).
int __cdecl LuaNear(engine::LuaState* L) {
  const double r = engine::LuaNumberArg(L, 1, 1500);
  const auto party = engine::PartyIds();
  engine::SpriteInfo me;
  int n = 0;
  if (!party.empty() && engine::GetSprite(party[0], &me)) {
    for (const auto& s : engine::AllSprites()) {
      if (s.area != me.area) continue;
      const double dx = s.x - me.x, dy = s.y - me.y;
      if (dx * dx + dy * dy > r * r) continue;
      ++n;
      Log("lua: near %X ea %u hp %d/%d alive %d at %d,%d name %d best %d", static_cast<unsigned>(s.id), s.ea, s.hp,
          s.max_hp, s.alive ? 1 : 0, s.x, s.y, s.name_ref, s.bestiary);
    }
  }
  engine::LuaPushNumber(L, n);
  return 1;
}
// PSTF_Stats(id) -> thac0, ac, hp, maxhp
int __cdecl LuaStats(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::CombatStats c;
  const bool ok = engine::GetCombatStats(id, &c);
  Log("lua: PSTF_Stats(%X) -> thac0 %d ac %d hp %d/%d move %u active %s", static_cast<unsigned>(id), c.thac0, c.ac, c.hp,
      c.max_hp, engine::MoveScale(id), engine::ActiveFlags(id).c_str());
  engine::LuaPushNumber(L, ok ? c.thac0 : -1);
  engine::LuaPushNumber(L, ok ? c.ac : -1);
  engine::LuaPushNumber(L, ok ? c.hp : -1);
  engine::LuaPushNumber(L, ok ? c.max_hp : -1);
  return 4;
}
// PSTF_Bar() -> logs the 12 action bar slots as the engine has them now.
// PSTF_SaveBanner(i) -> on (0/1), ui x, ui y (above the head), icon frame, opacity, good (0/1), text: banner i
// (1-based) for the UI menu PSTF_SAVE<i>, at the creature's drawn position (called every drawn frame).
// PSTF_SaveBanner() -> shown, made success, made failed, engine line (0 = the engine's "Save vs." line is off).
int __cdecl LuaSaveBanner(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  if (i <= 0) {
    engine::LuaPushNumber(L, static_cast<double>(g.banners.size()));
    engine::LuaPushNumber(L, g.banners_good);
    engine::LuaPushNumber(L, g.banners_bad);
    engine::LuaPushNumber(L, g.save_silenced ? 0 : 1);
    Log("lua: PSTF_SaveBanner() -> shown %zu, success %d, failed %d, engine line %s", g.banners.size(), g.banners_good,
        g.banners_bad, g.save_silenced ? "off" : "on");
    return 4;
  }
  const uint32_t now = plat::Ticks32();
  const State::Banner* b = i <= static_cast<int>(g.banners.size()) ? &g.banners[i - 1] : nullptr;
  engine::SpriteInfo o;
  int ux = 0, uy = 0;
  bool on = b && now - b->t0 < kSaveLifeMs && engine::GetSprite(b->id, &o) && !engine::HiddenSprite(o, "save banner");
  if (on && b->slot >= 0) {  // its place in the combat text stack
    on = engine::WorldToUi(b->ax, b->ay, &ux, &uy);
    uy -= b->slot * kCtLinePx;  // slots stack upward from just above the head
  } else if (on) {
    int wx = o.x, wy = o.y;
    engine::InterpDrawPos(b->id, &wx, &wy);
    const int hgt = engine::SpriteTextHeight(b->id);
    on = engine::WorldToUi(wx, wy - (hgt > 0 ? hgt : 90) - kSaveAboveHeadPx, &ux, &uy);
  }
  engine::LuaPushNumber(L, on ? 1 : 0);
  engine::LuaPushNumber(L, ux);
  engine::LuaPushNumber(L, uy);
  engine::LuaPushNumber(L, on ? SaveIconFrame(now - b->t0) : 0);
  engine::LuaPushNumber(L, on ? SaveBannerAlpha(now - b->t0) : 0.0);
  engine::LuaPushNumber(L, on && b->good ? 1 : 0);
  engine::LuaPushString(L, on ? b->text.c_str() : "");
  return 7;
}

// PSTF_CombatText(i) -> on, ui x, ui y (the line's middle), opacity, strike share, kind, n, text1, colour1 .. text4,
// colour4, creature id, slot: combat text line i (1-based) for the UI menu PSTF_CT<i>, at its fixed world point (every drawn frame).
// PSTF_CombatText() -> lines, engine floaters seen, floaters taken over, lines added.
int __cdecl LuaCombatText(engine::LuaState* L) {
  const int i = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  if (i <= 0) {
    engine::LuaPushNumber(L, static_cast<double>(g.ct.Lines().size()));
    engine::LuaPushNumber(L, g.ct_floaters);
    engine::LuaPushNumber(L, g.ct_swallowed);
    engine::LuaPushNumber(L, g.ct_added);
    Log("lua: PSTF_CombatText() -> lines %zu, floaters %d, taken %d, added %d", g.ct.Lines().size(), g.ct_floaters,
        g.ct_swallowed, g.ct_added);
    return 4;
  }
  const uint32_t now = plat::Ticks32();
  const auto& ls = g.ct.Lines();
  const CtLine* l = i <= static_cast<int>(ls.size()) ? &ls[i - 1] : nullptr;
  bool on = l && now - l->t0 < kCtLifeMs && !l->segs.empty() && !l->segs[0].text.empty();
  int ux = 0, uy = 0;
  if (on) {
    engine::SpriteInfo o;
    const auto a = g.ct_area.find(l->id);
    int px = 0, py = 0;
    CombatTextBook::Position(*l, now, &px, &py);  // a number glides out from the body, then sits
    on = engine::GetSprite(l->id, &o) && !engine::HiddenSprite(o, "combat text") && a != g.ct_area.end() &&
         a->second == o.area && engine::WorldToUi(px, py, &ux, &uy);
    if (!CombatTextBook::IsNumber(l->kind)) uy -= l->slot * kCtLinePx;  // text slots stack upward from just above the head
  }
  engine::LuaPushNumber(L, on ? 1 : 0);
  engine::LuaPushNumber(L, ux);
  engine::LuaPushNumber(L, uy);
  engine::LuaPushNumber(L, on ? CtAlpha(now - l->t0) : 0.0);
  engine::LuaPushNumber(L, on && l->kind == CtKind::StatusOff ? CtStrike(now - l->t0) : 0.0);
  engine::LuaPushNumber(L, on ? static_cast<int>(l->kind) : 0);
  const int n = on ? static_cast<int>(l->segs.size()) : 0;
  engine::LuaPushNumber(L, n);
  for (int k = 0; k < kCtSegs; ++k) {
    engine::LuaPushString(L, k < n ? l->segs[k].text.c_str() : "");
    engine::LuaPushNumber(L, k < n ? l->segs[k].color : 0);
  }
  engine::LuaPushNumber(L, on ? l->id : -1);
  engine::LuaPushNumber(L, on ? l->slot : -1);
  engine::LuaPushNumber(L, on ? static_cast<double>(l->t0) : -1.0);  // when it appeared: tells two equal lines apart
  return 10 + 2 * kCtSegs;
}

int __cdecl LuaBar(engine::LuaState* L) {
  std::string s;
  for (const auto& b : engine::ActionBarButtons()) s += b.icon + (b.disabled ? "(x) " : " ");
  Log("lua: PSTF_Bar -> %s", s.c_str());
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// PSTF_BarHex(slot): logs the 0x2A0 bytes of an action bar slot (probe).
int __cdecl LuaBarHex(engine::LuaState* L) {
  const int slot = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  (void)slot;
  Log("lua: bar strings: %s", engine::ScanBarStrings().c_str());
  return 0;
}
// PSTF_BarSlots() -> "ICON:1;ICON:0;:0;..." the 12 slots after a SetState (1 = usable), for the HUD bar.
int __cdecl LuaBarSlots(engine::LuaState* L) {
  std::string s;
  for (const auto& b : engine::ActionBarButtons()) s += b.icon + (b.disabled ? ":0;" : ":1;");
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_BarUses(row) -> "2;-1;.." the number each of the 12 slots shows (bar_uses.h; row = pstfBarRows, -1 none), and as the engine
// has them "count,charges;..". PSTF_BarUses(0) clears the engine's numbers before a SetState.
int __cdecl LuaBarUses(engine::LuaState* L) {
  const int row = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  if (row == 0) {
    engine::ActionBarClearCounts();
    return 0;
  }
  std::string s, raw;
  for (const auto& b : engine::ActionBarButtons()) {
    s += std::to_string(ButtonUses(row, b.count, b.charges, b.disabled)) + ";";
    raw += std::to_string(b.count) + "," + std::to_string(b.charges) + ";";
  }
  engine::LuaPushString(L, s.c_str());
  engine::LuaPushString(L, raw.c_str());
  return 2;
}
// PSTF_BarWho() -> the selected party members "id,id,..": whom the hotbar out of a fight belongs to.
int __cdecl LuaBarWho(engine::LuaState* L) {
  std::string s;
  for (int32_t id : engine::PartyIds())
    if (id != -1 && engine::IsSelected(id)) s += std::to_string(id) + ",";
  engine::LuaPushString(L, s.c_str());
  return 1;
}

// PSTF_BarState() -> state, scroll index of the engine's button array (its popup and our hotbar share it).
int __cdecl LuaBarState(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::ActionBarStateId());
  engine::LuaPushNumber(L, engine::ActionBarScrollIndex());
  return 2;
}
// PSTF_BarKeyFree(n, ctrl) -> 1 when F<n> (with Ctrl) is bound to nothing: not in the player's keymap, not our own keys.
int __cdecl LuaBarKeyFree(engine::LuaState* L) {
  const int n = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const bool ctrl = engine::LuaNumberArg(L, 2, 0) != 0;
  const int vk = plat::kVkF1 + n - 1;
  constexpr int32_t kSdlF1 = 0x4000003A;
  const bool free = n >= 1 && n <= 12 && vk != g.mode_vk && vk != g.end_turn_vk && !engine::KeymapHas(kSdlF1 + n - 1, ctrl);
  engine::LuaPushNumber(L, free ? 1 : 0);
  return 1;
}
// PSTF_KeyMods() -> alt, ctrl, shift held (0/1).
int __cdecl LuaKeyMods(engine::LuaState* L) {
  for (const int vk : {plat::kVkAlt, plat::kVkControl, plat::kVkShift}) engine::LuaPushNumber(L, plat::KeyDown(vk) ? 1 : 0);
  return 3;
}

// PSTF_Cursor() -> the game's cursor mode (20: a hovering Missile of Patience waits for a target).
int __cdecl LuaCursor(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::GameCursorMode());
  return 1;
}
// PSTF_AreaLists(id) -> "front,back": how often the creature is in its area's front / back object lists (probe).
int __cdecl LuaAreaLists(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  int f = 0, b = 0;
  engine::AreaListCount(id, &f, &b);
  char buf[32];
  std::snprintf(buf, sizeof buf, "%d,%d", f, b);
  Log("lua: PSTF_AreaLists(%X) -> %s", static_cast<unsigned>(id), buf);
  engine::LuaPushString(L, buf);
  return 1;
}
// PSTF_ProjectilesOf(caster) -> "id AIUpdate: stage ...;" for each of its projectiles (cinematic spell probe).
int __cdecl LuaProjectilesOf(engine::LuaState* L) {
  const auto c = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string out;
  for (const auto& o : engine::AllObjects()) {
    if (o.source != c || o.type != 0) continue;
    char b[64];
    std::snprintf(b, sizeof b, "%X %llX: ", static_cast<unsigned>(o.id),
                  static_cast<unsigned long long>(engine::ProjectileUpdateFn(o.id)));
    out += b + engine::CinematicProbe(o.id) + ";";
  }
  Log("lua: PSTF_ProjectilesOf(%X) -> %s", static_cast<unsigned>(c), out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}
// PSTF_MultiLeft(caster) -> missiles of Force Missiles / Elemental Strike / Ice Knife still to aim (test probe).
int __cdecl LuaMultiLeft(engine::LuaState* L) {
  const auto c = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  int left = 0, spell = 0;
  engine::MultiFireRaw(c, &left, &spell);
  engine::LuaPushNumber(L, engine::MultiFireLeft(c));
  engine::LuaPushNumber(L, left);
  engine::LuaPushNumber(L, spell);
  return 3;
}
// PSTF_MultiFire(caster, target[, spell]) -> true: one aimed missile, as the player's click on the target (test
// probe; spell = 2207/2405/2410 sets the readied spell number a bar cast would have).
int __cdecl LuaMultiFire(engine::LuaState* L) {
  const auto c = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)), t = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  const int before = engine::MultiFireLeft(c);
  const bool ok = engine::MultiFire(c, t, static_cast<int>(engine::LuaNumberArg(L, 3, 0)));
  Log("lua: PSTF_MultiFire(%X, %X) -> %d (left %d -> %d, cursor %d)", static_cast<unsigned>(c), static_cast<unsigned>(t),
      ok ? 1 : 0, before, engine::MultiFireLeft(c), engine::GameCursorMode());
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_MopFire(caster, target) -> true: a target click for the caster's hovering Missile of Patience (test probe).
int __cdecl LuaMopFire(engine::LuaState* L) {
  const auto c = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1)), t = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  const bool ok = engine::MopClickTarget(c, t);
  Log("lua: PSTF_MopFire(%X, %X) -> %d (cursor %d)", static_cast<unsigned>(c), static_cast<unsigned>(t), ok ? 1 : 0, engine::GameCursorMode());
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_BarCount() -> entries in the engine's list behind the bar (after a SetState; more than 12 = it scrolls).
int __cdecl LuaBarCount(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::ActionBarListCount());
  return 1;
}
// PSTF_BarScroll(index) -> first, last slot (0-based) that hold list entries index.. after the engine's
// UpdateButtons refilled the bar there (a long list: slots 1..10, 2..10 in states 113/114); -1, -1 if not.
int __cdecl LuaBarScroll(engine::LuaState* L) {
  const int index = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  const int state = engine::ActionBarStateId();
  const bool ok = engine::ActionBarScroll(index);
  const int first = !ok ? -1 : (state == 113 || state == 114) ? 2 : 1;
  engine::LuaPushNumber(L, first);
  engine::LuaPushNumber(L, ok ? 10 : -1);
  return 2;
}

// PSTF_Maneuver(name) -> true if the current creature took it: 'run', 'withdraw', 'block', 'trip' (toggles),
// 'knockdown', 'turn' (Turn Undead), or a weapon action by its name in weapon_actions.h ('cleave', toggles). The hotbar's buttons call it.
int __cdecl LuaManeuver(engine::LuaState* L) {
  const std::string n = engine::LuaStringArg(L, 1);
  const AiMove m = n == "run" ? AiMove::Run : n == "withdraw" ? AiMove::Withdraw : n == "block" ? AiMove::Block
                   : n == "trip" ? AiMove::Trip : n == "knockdown" ? AiMove::Knockdown
                   : n == "turn" ? AiMove::TurnUndead : AiMove::None;
  const WeaponAct a = ActNamed(n);
  const bool ok = a != WeaponAct::None ? UseAct(g.current, a) : UseManeuver(g.current, m);
  Log("lua: PSTF_Maneuver(%s) -> %d", n.c_str(), ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_Stance(id) -> "ran withdrawn stacks takedown prone reaction_used" (0/1, stacks, 0 none 1 trip 2 knockdown).
int __cdecl LuaStance(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.current));
  const auto it = g.stance.find(id);
  const Stance s = it == g.stance.end() ? Stance{} : it->second;
  char b[64];
  std::snprintf(b, sizeof b, "%d %d %d %d %d %d", s.ran, s.withdrawn, s.block_stacks, static_cast<int>(s.takedown), s.prone,
                s.reaction_used);
  Log("lua: PSTF_Stance(%X) -> %s", static_cast<unsigned>(id), b);
  engine::LuaPushString(L, b);
  return 1;
}
// PSTF_MoveStats() -> "runs withdraws blocks block_tries blocked takedowns takedown_hits prone aoo aoo_swung ai_moves stood
// late_runs" (late_runs: an AI ran after it had walked; must stay 0).
int __cdecl LuaMoveStats(engine::LuaState* L) {
  const auto& m = g.ms;
  char b[160];
  std::snprintf(b, sizeof b, "%d %d %d %d %d %d %d %d %d %d %d %d %d", m.runs, m.withdraws, m.blocks, m.block_tries, m.blocked,
                m.takedowns, m.takedown_hits, m.prone, m.aoo, m.aoo_swung, m.ai_moves, m.stood, m.late_runs);
  engine::LuaPushString(L, b);
  return 1;
}
// PSTF_Guard(id) -> "phase frame len raised dropped lowered": Block's guard pose of the creature (phase 0 none,
// 1 raising, 2 held, 3 going back down: the flourish of taking Block; the frame it shows of its attack cycle of len
// frames) and the counters since install (guards raised, dropped by a hit or an order, lowered when the block ended).
int __cdecl LuaGuard(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const auto it = g.guards.find(id);
  const GuardPose p = it != g.guards.end() ? it->second : GuardPose{};
  char b[96];
  std::snprintf(b, sizeof b, "%d %d %d %d %d %d", static_cast<int>(p.phase), p.Frame(), p.len, g.ms.guards,
                g.ms.guard_drops, g.ms.guard_ends);
  engine::LuaPushString(L, b);
  return 1;
}
// PSTF_AnimProbe(id) -> "run_flag cycle frame sequence" of a PST character animation (-1s otherwise).
int __cdecl LuaAnimProbe(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string s = engine::AnimProbe(id);
  engine::LuaPushString(L, s.c_str());
  return 1;
}
// PSTF_StatusSounds([wear_off[, paralyze]]) -> wear_off, paralyze ([sound], 0/1 sets them for this session), how often each played.
int __cdecl LuaStatusSounds(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) g.wear_sound = engine::LuaNumberArg(L, 1, 1) != 0;
  if (engine::LuaTop(L) >= 2) g.paralyze_sound = engine::LuaNumberArg(L, 2, 1) != 0;
  engine::LuaPushNumber(L, g.wear_sound ? 1 : 0);
  engine::LuaPushNumber(L, g.paralyze_sound ? 1 : 0);
  engine::LuaPushNumber(L, static_cast<double>(g.wear_sounds));
  engine::LuaPushNumber(L, static_cast<double>(g.paralyze_sounds));
  return 4;
}
// PSTF_ItemNames([on]) -> on, item names shown so far, names that wait for the inventory to close.
int __cdecl LuaItemNames(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) g.item_names = engine::LuaNumberArg(L, 1, 1) != 0;
  engine::LuaPushNumber(L, g.item_names ? 1 : 0);
  engine::LuaPushNumber(L, g.item_named);
  engine::LuaPushNumber(L, static_cast<double>(g.item_later.size()));
  return 3;
}
// PSTF_InventoryUse([on]) -> "used refused on action_used": potions drunk on the inventory screen in fights (the turn's
// action) and refused (not the drinker's turn, or its action used), [tbc] inventory_items, the current turn's action.
// on = 0/1 sets inventory_items for this session (the toggle check; the options window has it as an Advanced row).
int __cdecl LuaInventoryUse(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) g.inventory_items = on == 1;
  char b[64];
  std::snprintf(b, sizeof b, "%d %d %d %d", g.inv_used, g.inv_refused, g.inventory_items ? 1 : 0,
                g.running && g.econ.action_used ? 1 : 0);
  engine::LuaPushString(L, b);
  Log("lua: PSTF_InventoryUse -> %s", b);
  return 1;
}
// PSTF_HandBack([on]) -> "on backs ordered busy left": [tbc] handback_attack and the last switch to real time mid-fight
// (attack orders given, combatants busy with their own action, left standing). on = 0/1 sets it for this session.
int __cdecl LuaHandBack(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) g.handback_attack = on == 1;
  char b[64];
  std::snprintf(b, sizeof b, "%d %d %d %d %d", g.handback_attack ? 1 : 0, g.hb_backs, g.hb_ordered, g.hb_busy, g.hb_left);
  engine::LuaPushString(L, b);
  Log("lua: PSTF_HandBack -> %s", b);
  return 1;
}
// PSTF_FindActor(scriptName[, nth]) -> id of the nth (1-based) creature in the party's area with that script name
// (case-insensitive; CreateCreature gives a spawn its CRE's), living ones only, -1 none. Scenario tests find their actors with it.
int __cdecl LuaFindActor(engine::LuaState* L) {
  std::string want = engine::LuaStringArg(L, 1);
  const int nth = static_cast<int>(engine::LuaNumberArg(L, 2, 1));
  for (auto& c : want) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
  engine::SpriteInfo me;
  const auto party = engine::PartyIds();
  const bool have = !party.empty() && engine::GetSprite(party[0], &me);
  int seen = 0;
  int32_t found = -1;
  for (const auto& s : engine::AllSprites()) {
    if ((have && s.area != me.area) || !s.alive) continue;  // a corpse keeps its script name
    std::string n = engine::ScriptName(s.id);
    for (auto& c : n) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    if (n == want && ++seen == nth) { found = s.id; break; }
  }
  Log("lua: PSTF_FindActor(%s, %d) -> %X", want.c_str(), nth, static_cast<unsigned>(found));
  engine::LuaPushNumber(L, found);
  return 1;
}
// PSTF_ActorRefs() -> "id,nameStrref;id,nameStrref;..." for every living creature in the party's area (Lua S.find
// matches Infinity_FetchString(strref) against a creature's shown name when no script name fits).
int __cdecl LuaActorRefs(engine::LuaState* L) {
  engine::SpriteInfo me;
  const auto party = engine::PartyIds();
  const bool have = !party.empty() && engine::GetSprite(party[0], &me);
  std::string t;
  for (const auto& s : engine::AllSprites()) {
    if ((have && s.area != me.area) || !s.alive) continue;
    t += std::to_string(s.id) + "," + std::to_string(s.name_ref) + ";";
  }
  engine::LuaPushString(L, t.c_str());
  return 1;
}
// PSTF_Actors([radius]) -> count; logs every creature in the party's area (within radius px of the protagonist, 0 = all):
// id, script name, EA, hp, position, action, fight side. For picking a scenario's actors in a new save.
int __cdecl LuaActors(engine::LuaState* L) {
  const double r = engine::LuaNumberArg(L, 1, 0);
  engine::SpriteInfo me;
  const auto party = engine::PartyIds();
  const bool have = !party.empty() && engine::GetSprite(party[0], &me);
  int n = 0;
  std::string list;  // second value: "id,x,y;.."
  for (const auto& s : engine::AllSprites()) {
    if (have && s.area != me.area) continue;
    if (have && r > 0 && std::hypot(double(s.x - me.x), double(s.y - me.y)) > r) continue;
    const Combatant* c = g.dir ? g.dir->Find(s.id) : nullptr;
    Log("lua: actor %X %-12s ea %3u hp %4d at %5d,%5d action %-14s %s%s", static_cast<unsigned>(s.id),
        engine::ScriptName(s.id).c_str(), s.ea, s.hp, s.x, s.y, ActionName(s.action).c_str(), s.alive ? "" : "dead ",
        c ? (c->r.side == Side::Hostile ? "fight:hostile" : "fight:party") : "");
    ++n;
    list += std::to_string(s.id) + ',' + std::to_string(s.x) + ',' + std::to_string(s.y) + ';';
  }
  engine::LuaPushNumber(L, n);
  engine::LuaPushString(L, list.c_str());
  return 2;
}
// PSTF_InDialog() -> 1 while a dialogue runs (a party banter holds the world: scenario tests step it closed).
int __cdecl LuaInDialog(engine::LuaState* L) {
  engine::LuaPushNumber(L, engine::DialogActive() ? 1 : 0);
  return 1;
}
// PSTF_AnimId(id) -> the creature's animation id (a polymorph changes it: Vhailor, Soego), -1 none.
int __cdecl LuaAnimId(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int a = engine::SpriteAnimId(id);
  if (engine::LuaNumberArg(L, 2, 0) == 0) Log("lua: PSTF_AnimId(%X) -> %d", static_cast<unsigned>(id), a);
  engine::LuaPushNumber(L, a);
  return 1;
}
// PSTF_Queue(id) -> "Spell, Wait, IncrementGlobal" (current action first; "" = none), queued count, state actions in it.
int __cdecl LuaQueue(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::vector<uint16_t> q = engine::ActionQueue(id);
  int lost = 0;
  const std::string t = q.empty() ? "" : QueueText(q.data(), static_cast<int>(q.size()), &lost);
  if (engine::LuaNumberArg(L, 2, 0) == 0) Log("lua: PSTF_Queue(%X) -> [%s] state %d", static_cast<unsigned>(id), t.c_str(), lost);
  engine::LuaPushString(L, t.c_str());
  engine::LuaPushNumber(L, q.empty() ? 0 : static_cast<double>(q.size() - 1));
  engine::LuaPushNumber(L, lost);
  return 3;
}
// PSTF_Timers(id) -> "1:12 3:5" (script timer id:seconds left; StartTimer/StartRandomTimer), count.
int __cdecl LuaTimers(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string t;
  const auto timers = engine::ScriptTimers(id);
  for (const auto& tm : timers) t += (t.empty() ? "" : " ") + std::to_string(tm.first) + ":" + std::to_string(tm.second);
  if (engine::LuaNumberArg(L, 2, 0) == 0) Log("lua: PSTF_Timers(%X) -> %s", static_cast<unsigned>(id), t.c_str());
  engine::LuaPushString(L, t.c_str());
  engine::LuaPushNumber(L, static_cast<double>(timers.size()));
  return 2;
}
// PSTF_Action(id) -> current action id (ACTION.IDS), 1 when it has a current or queued action, 1 with a walk path
// (the log line adds SpellPST's cast-in-progress flag and counter; a second argument 1 = no log line).
int __cdecl LuaAction(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo o;
  const bool ok = engine::GetSprite(id, &o);
  int32_t cast = -1;
  int16_t counter = -1;
  engine::CastState(id, &cast, &counter);  // counter = the casting aura (-1: may cast)
  if (engine::LuaNumberArg(L, 2, 0) == 0)  // PSTF_Action(id, 1): quiet (a per-frame poll)
    Log("lua: PSTF_Action(%X) -> %d busy %d path %d cast %d counter %d", static_cast<unsigned>(id), ok ? o.action : -1, ok && o.busy,
        ok && o.has_path, cast, counter);
  engine::LuaPushNumber(L, ok ? o.action : -1);
  engine::LuaPushNumber(L, ok && o.busy ? 1 : 0);
  engine::LuaPushNumber(L, ok && o.has_path ? 1 : 0);
  return 3;
}
// PSTF_Casts(id) -> spells the engine really cast for it (its "casts <spell>" feedback; env PSTF_FEEDBACK_LOG=1, else -1).
int __cdecl LuaCasts(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::LuaPushNumber(L, engine::SpellCasts(id));
  return 1;
}
// PSTF_Unapply(id, res) -> effects of spell `res` removed from it (engine UnapplySpell), then its attached spell
// objects end (-> also their count): the all-spells suite gives every spell a clean caster.
int __cdecl LuaUnapply(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string res = engine::LuaStringArg(L, 2);
  const int n = engine::UnapplySpell(id, res.c_str());
  const int a = engine::EndAttached(id);
  const int o = engine::ExpireOrphans(id);
  Log("lua: PSTF_Unapply(%X, %s) -> %d effects, %d attached, %d parentless", static_cast<unsigned>(id), res.c_str(), n,
      a, o);
  engine::LuaPushNumber(L, n);
  engine::LuaPushNumber(L, a);
  return 2;
}
// PSTF_Attached(id[, quiet]) -> number of PST attached spell objects, ticks to the first one's end, "kind:ticks;.." of all
// (kind 255 = a plain picture, 0 ticks = no end of its own); logs ticks to each one's end.
int __cdecl LuaAttached(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::vector<int32_t> left;
  const int n = engine::AttachedLeft(id, &left);
  std::string t;
  for (int32_t v : left) t += " " + std::to_string(v);
  if (engine::LuaNumberArg(L, 2, 0) == 0) Log("lua: PSTF_Attached(%X) -> %d:%s", static_cast<unsigned>(id), n, t.c_str());
  engine::LuaPushNumber(L, n);
  engine::LuaPushNumber(L, left.empty() ? 0 : left[0]);
  engine::LuaPushString(L, engine::AttachedText(id).c_str());
  return 3;
}
// PSTF_Pose(id) -> phase (0 standing, 1 falling, 2 down, 3 rising), frames back from the last die frame.
int __cdecl LuaPose(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const auto it = g.poses.find(id);
  engine::LuaPushNumber(L, it == g.poses.end() ? 0 : static_cast<int>(it->second.phase));
  engine::LuaPushNumber(L, it == g.poses.end() ? -1 : it->second.Back());
  return 2;
}
// PSTF_State(id[, quiet]) -> general state of its derived stats (STATE.IDS bits), -1 none.
int __cdecl LuaSpriteState(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const int64_t s = engine::SpriteState(id);
  if (engine::LuaNumberArg(L, 2, 0) == 0)  // 1 = quiet
    Log("lua: PSTF_State(%X) -> %llX", static_cast<unsigned>(id), static_cast<long long>(s));
  engine::LuaPushNumber(L, static_cast<double>(s));
  return 1;
}
// PSTF_Aoo() -> reactor id, mover id of the attack of opportunity in progress (-1, -1 none).
int __cdecl LuaAoo(engine::LuaState* L) {
  engine::LuaPushNumber(L, g.aoo.reactor);
  engine::LuaPushNumber(L, g.aoo.mover);
  return 2;
}
// PSTF_Class(id) -> CLASS.IDS, SPECIFIC.IDS of a creature (-1 unknown).
int __cdecl LuaClass(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  uint8_t c = 0, s = 0;
  const bool ok = engine::SpriteClass(id, &c, &s);
  Log("lua: PSTF_Class(%X) -> %d %d", static_cast<unsigned>(id), ok ? c : -1, ok ? s : -1);
  engine::LuaPushNumber(L, ok ? c : -1);
  engine::LuaPushNumber(L, ok ? s : -1);
  return 2;
}

// PSTF_CenterOn(id): the initiative card click: the camera centres on that combatant (where it is drawn).
int __cdecl LuaCenterOn(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo o;
  const bool ok = engine::GetSprite(id, &o);
  if (ok) {
    int x = o.x, y = o.y;
    engine::InterpDrawPos(id, &x, &y);
    g.cam_t0 = 0;  // a pan to the turn owner in progress gives way
    engine::CenterView(x, y);
  }
  Log("lua: PSTF_CenterOn(%X) -> %d", static_cast<unsigned>(id), ok ? 1 : 0);
  engine::LuaPushBool(L, ok);
  return 1;
}
// PSTF_CenterAt(x, y): centre the view on world point x,y (showcase recordings: a point to click on).
int __cdecl LuaCenterAt(engine::LuaState* L) {
  g.cam_t0 = 0;
  engine::CenterView(static_cast<int>(engine::LuaNumberArg(L, 1, 0)), static_cast<int>(engine::LuaNumberArg(L, 2, 0)));
  return 0;
}
// PSTF_AttackEndsTurn([on]) -> on, turns ended because the attack was over, turns left open (nobody could punish a walk).
int __cdecl LuaAttackEndsTurn(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.attack_ends_turn = on != 0;
  engine::LuaPushNumber(L, g.attack_ends_turn ? 1 : 0);
  engine::LuaPushNumber(L, g.attack_ends);
  engine::LuaPushNumber(L, g.attack_frees);
  return 3;
}
// PSTF_AiMissiles([on]) -> on, casts with more missiles to throw, missiles we threw, missiles lost, the last one's target.
int __cdecl LuaAiMissiles(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.ai_missiles = on != 0;
  engine::LuaPushNumber(L, g.ai_missiles ? 1 : 0);
  engine::LuaPushNumber(L, g.volleys);
  engine::LuaPushNumber(L, g.volley_thrown);
  engine::LuaPushNumber(L, g.volley_dropped);
  engine::LuaPushNumber(L, g.volley_last);
  return 5;
}

// Probe: PSTF_StayInFight([on]) -> on, walks back to a post left out, attacks ordered in their place.
int __cdecl LuaStayInFight(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) g_stay_in_fight = engine::LuaNumberArg(L, 1, 1) != 0;
  engine::LuaPushNumber(L, g_stay_in_fight ? 1 : 0);
  engine::LuaPushNumber(L, g_stayed);
  engine::LuaPushNumber(L, g_stay_attacks);
  return 3;
}

// PSTF_AttackCursor([on]) -> on, times the axe was left out, the cursor's shape now (12 = the axe), chance shown by the cursor.
int __cdecl LuaAttackCursor(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.cursor_action = on != 0;
  HoverView h;
  FillHover(&h);
  engine::LuaPushNumber(L, g.cursor_action ? 1 : 0);
  engine::LuaPushNumber(L, g.cursor_hidden);
  engine::LuaPushNumber(L, engine::CursorShape());
  engine::LuaPushNumber(L, h.on && h.foe && h.aim ? h.chance : -1);
  return 4;
}
// PSTF_QuickAttacks([on]) -> on, waits passed over, ticks in them.
int __cdecl LuaQuickAttacks(engine::LuaState* L) {
  if (const double on = engine::LuaNumberArg(L, 1, -1); on >= 0) g.quick_attacks = on != 0;
  engine::LuaPushNumber(L, g.quick_attacks ? 1 : 0);
  engine::LuaPushNumber(L, g.quick_skips);
  engine::LuaPushNumber(L, g.quick_ticks);
  return 3;
}
// PSTF_TurnVoice(id[, calm]) -> selection lines the engine counted for it (over 8 = annoyed next), calm (0 = the old way).
int __cdecl LuaTurnVoice(engine::LuaState* L) {
  if (const double calm = engine::LuaNumberArg(L, 2, -1); calm >= 0) g.calm_voice = calm != 0;
  engine::LuaPushNumber(L, engine::SelectClicks(static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1))));
  engine::LuaPushNumber(L, g.calm_voice ? 1 : 0);
  return 2;
}
// PSTF_TbcAttacks() -> attacks this round (0: unknown), swings so far, APR x2 of the active creature.
int __cdecl LuaTbcAttacks(engine::LuaState* L) {
  engine::LuaPushNumber(L, g.running ? g.econ.want_swings : 0);
  engine::LuaPushNumber(L, g.running ? g.econ.swings : 0);
  engine::LuaPushNumber(L, g.running ? g.apr_halves : 0);
  return 3;
}
// PSTF_SearchByte(x, y[, id]) -> occupancy byte of the search-map cell under world point x,y (probe).
int __cdecl LuaSearchByte(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const int x = static_cast<int>(engine::LuaNumberArg(L, 1, -1)), y = static_cast<int>(engine::LuaNumberArg(L, 2, -1));
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 3, ids.empty() ? -1 : ids[0]));
  const int b = engine::SearchMapByte(id, x / 16, y / 12);
  Log("lua: PSTF_SearchByte(%d,%d) -> %d", x, y, b);
  engine::LuaPushNumber(L, b);
  return 1;
}
// PSTF_WalkProbe(id) -> "bump F back N wait W map M" (bumping state, symbols.h kOffSpriteBumpable) and the byte
// under it; PSTF_WalkStuck() -> ticks without headway of the walker whose turn it is (walk_watch.h), stuck reports.
int __cdecl LuaWalkProbe(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  std::string out = WalkProbeText(id);
  if (engine::GetSprite(id, &s)) out += " byte " + std::to_string(engine::SearchMapByte(id, s.x / 16, s.y / 12));
  Log("lua: PSTF_WalkProbe(%X) -> %s", static_cast<unsigned>(id), out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}
// PSTF_LiftProbe(id) -> "dx,dy:before>lifted;..." for the occupied cells of the 5x5 round it (engine::SearchMapLift check).
int __cdecl LuaLiftProbe(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  engine::SpriteInfo s;
  std::string out;
  if (engine::GetSprite(id, &s)) {
    const int cx = s.x / 16, cy = s.y / 12;
    int before[5][5];
    for (int dy = -2; dy <= 2; ++dy)
      for (int dx = -2; dx <= 2; ++dx) before[dy + 2][dx + 2] = engine::SearchMapByte(id, cx + dx, cy + dy);
    const engine::SearchMapLift lift(id);
    for (int dy = -2; dy <= 2; ++dy)
      for (int dx = -2; dx <= 2; ++dx) {
        const int after = engine::SearchMapByte(id, cx + dx, cy + dy), b = before[dy + 2][dx + 2];
        if (b || after)  // occupied cells only (the log line is short)
          out += std::to_string(dx) + "," + std::to_string(dy) + ":" + std::to_string(b) + ">" + std::to_string(after) + ";";
      }
    out = WalkProbeText(id) + " | " + out;
  }
  Log("lua: PSTF_LiftProbe(%X) -> %s", static_cast<unsigned>(id), out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}
int __cdecl LuaWalkStuck(engine::LuaState* L) {
  engine::LuaPushNumber(L, g_walk_watch.Ticks());
  engine::LuaPushNumber(L, g_walk_stuck_reports);
  return 2;
}
// PSTF_SmartPath([on[, follow the line shown]]) -> on, re-routes, walks ended where they stood, detours that arrived, ways laid into the engine's path,
// ways walked leg by leg (this game session);
// on = 0/1 switches [tbc] smart_paths (the test's toggle check).
int __cdecl LuaSmartPath(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) {
    g_smart_paths = on == 1;
    g_sw.detour.Cancel();
    Log("tbc: smart paths %s (probe)", g_smart_paths ? "on" : "off");
  }
  if (const int f = static_cast<int>(engine::LuaNumberArg(L, 2, -1)); f == 0 || f == 1) {
    g_follow_line = f == 1;
    Log("tbc: walks follow the line shown: %s (probe)", f ? "on" : "off");
  }
  engine::LuaPushNumber(L, g_smart_paths ? 1 : 0);
  engine::LuaPushNumber(L, g_smart_reroutes);
  engine::LuaPushNumber(L, g_smart_endwalks);
  engine::LuaPushNumber(L, g_smart_arrived);
  engine::LuaPushNumber(L, g_ways_laid);
  engine::LuaPushNumber(L, g_ways_legs);
  return 6;
}
// PSTF_AttackSpots([on]) -> on, spots chosen, walks ended early in reach; [tbc] attack_spots.
int __cdecl LuaAttackSpots(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  if (on == 0 || on == 1) g_attack_spots = on == 1;
  engine::LuaPushNumber(L, g_attack_spots ? 1 : 0);
  engine::LuaPushNumber(L, g_spots_chosen);
  engine::LuaPushNumber(L, g_spots_early);
  return 3;
}
// PSTF_RatPass([on]) -> on and hooked, ways planned over other rats, rats that had to get off one, turns ended on one;
// PSTF_RatPass(-1, id) adds: passes rats, stands on one now.
int __cdecl LuaRatPass(engine::LuaState* L) {
  const int on = static_cast<int>(engine::LuaNumberArg(L, 1, -1));
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 2, -1));
  if (on == 0 || on == 1) g_rat_pass = on == 1;
  engine::LuaPushNumber(L, g_rat_pass && g_rat_hook ? 1 : 0);
  engine::LuaPushNumber(L, g_rat_over);
  engine::LuaPushNumber(L, g_rat_offs);
  engine::LuaPushNumber(L, g_rat_stacked);
  engine::LuaPushNumber(L, id != -1 && PassesRats(id) ? 1 : 0);
  engine::LuaPushNumber(L, id != -1 && OnRat(id) ? 1 : 0);
  return 6;
}
// PSTF_Confusion([quiet]) -> confusion rolls in fights since the start, the last one's creature and picked action, the
// turn at hand is a confused one, the die hook is in.
int __cdecl LuaConfusion(engine::LuaState* L) {
  if (engine::LuaNumberArg(L, 1, 0) == 0)
    Log("lua: PSTF_Confusion -> %d rolls, last %X action %u, confused turn %d, hook %d", g.confusion_rolls,
        static_cast<unsigned>(g.confusion_id), g.confusion_action, g.running && g.confused ? 1 : 0, g.confusion_hook ? 1 : 0);
  engine::LuaPushNumber(L, g.confusion_rolls);
  engine::LuaPushNumber(L, g.confusion_id);
  engine::LuaPushNumber(L, g.confusion_action);
  engine::LuaPushBool(L, g.running && g.confused);
  engine::LuaPushBool(L, g.confusion_hook);
  return 5;
}
// A missed Ice Knife's update (round_rules.h MissedKnives).
bool KnifeTick(engine::MissedKnife* k) {
  if (!g.ice_knife) return false;
  g.knife_x = k->x, g.knife_y = k->y;
  uint32_t now = 0;
  if (!engine::WorldTime(&now, nullptr)) return false;
  const bool fight = g.running && Contains(g.in, k->caster);
  if (g.knives.Tick(k->id, k->caster, k->on_ground, fight, now, &k->left)) {
    ++g.knives_missed;
    const std::string until = fight ? "until the caster's next turn" : "for 5 s";
    Log("tbc: %s: Ice Knife %X missed: it lies near %d,%d %s", Who(k->caster).c_str(), static_cast<unsigned>(k->id), k->x, k->y,
        until.c_str());
    if (fight) CLog("SPELL", Name(k->caster) + ": the Ice Knife missed and lies on the ground " + until);
  }
  return true;
}
void KnifeGone(int32_t id) {
  const auto it = g.knives.knives.find(id);
  if (it == g.knives.knives.end()) return;
  const MissedKnives::Knife k = it->second;
  g.knives.knives.erase(it);
  ++(k.melted ? g.knives_melted : g.knives_shattered);
  const std::string how = !k.melted ? "shattered: somebody came near" : k.round_over ? "melted: its round is over" : "melted after 5 s";
  Log("tbc: %s: Ice Knife %X on the ground %s", Who(k.caster).c_str(), static_cast<unsigned>(id), how.c_str());
  if (g.running) CLog("SPELL", Name(k.caster) + ": the Ice Knife on the ground " + how);
}
// PSTF_IceKnives([quiet]) -> on, on the ground or falling now, missed, melted, shattered since the start, hook in, x, y of
// the last one to miss.
int __cdecl LuaIceKnives(engine::LuaState* L) {
  const int now = static_cast<int>(g.knives.knives.size());
  if (engine::LuaNumberArg(L, 1, 0) == 0)
    Log("lua: PSTF_IceKnives -> on %d, now %d, missed %d, melted %d, shattered %d, hook %d", g.ice_knife ? 1 : 0, now,
        g.knives_missed, g.knives_melted, g.knives_shattered, g.knife_hook ? 1 : 0);
  engine::LuaPushBool(L, g.ice_knife);
  for (int v : {now, g.knives_missed, g.knives_melted, g.knives_shattered}) engine::LuaPushNumber(L, v);
  engine::LuaPushBool(L, g.knife_hook);
  engine::LuaPushNumber(L, g.knife_x);
  engine::LuaPushNumber(L, g.knife_y);
  return 8;
}
// PSTF_PreviewPts(x, y) -> "x,y;x,y;..." of the leader's preview path to world point x,y (probe), and
// PSTF_EnginePath(id) -> the same for the engine's current walk path of that creature.
int __cdecl LuaPreviewPts(engine::LuaState* L) {
  const auto ids = engine::PartyIds();
  const Pt to{static_cast<int>(engine::LuaNumberArg(L, 1, -1)), static_cast<int>(engine::LuaNumberArg(L, 2, -1))};
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 3, ids.empty() ? -1 : ids[0]));
  std::string out;
  engine::SpriteInfo me;
  if (engine::GetSprite(id, &me))
    for (const Pt& p : PreviewWay(id, {me.x, me.y}, to))
      out += std::to_string(p.x) + "," + std::to_string(p.y) + ";";
  Log("lua: PSTF_PreviewPts(%d,%d) -> %s", to.x, to.y, out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}
int __cdecl LuaEnginePath(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string out;
  for (const auto& p : engine::PathPoints(id)) out += std::to_string(p.first) + "," + std::to_string(p.second) + ";";
  Log("lua: PSTF_EnginePath(%X) -> %s", static_cast<unsigned>(id), out.c_str());
  engine::LuaPushString(L, out.c_str());
  return 1;
}

// PSTF_IconSize(bam) -> w, h of its first frame (0, 0 when unknown): hotbar icons keep their aspect.
int __cdecl LuaIconSize(engine::LuaState* L) {
  const std::string name = engine::LuaStringArg(L, 1);
  const auto s = g.res ? g.res->BamSize(name) : std::pair<int, int>{0, 0};
  engine::LuaPushNumber(L, s.first);
  engine::LuaPushNumber(L, s.second);
  return 2;
}

// PSTF_Status(id) -> number of status icons, the icon string, and the raw timed parent effects
// ("type:parent:flags:left ... attached:left ..."; type 1 spell, 2 item). The raw list is what tells a driver which
// effects are its own spell's (parent resref); added 2026-12 for the duration audit driver (runbook section 2).
// Logs "BAM name rounds buff|debuff frame-rects;..." and the raw list.
int __cdecl LuaStatus(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string raw;
  for (const auto& e : engine::ParentEffects(id))
    raw += std::to_string(e.parent_type) + ":" + e.parent + ":" + std::to_string(e.parent_flags) + ":" + std::to_string(e.left) + " ";
  for (const auto& a : engine::AttachedObjects(id)) raw += "attached:" + std::to_string(a.left) + " ";
  const auto icons = StatusIconsOf(id, kStatusPortraitPx, kStatusIcons);
  std::string out;
  for (const auto& v : icons)
    out += v.parent + " " + v.bam + " " + std::to_string(v.name_ref) + " r" + std::to_string(v.rounds) + (v.debuff ? " debuff" : " buff") +
           " frame" + std::to_string(v.frame.size()) + ";";
  if (engine::LuaNumberArg(L, 2, 0) == 0)  // 1 = quiet
    Log("lua: PSTF_Status(%X) -> %zu: %s | effects %s", static_cast<unsigned>(id), icons.size(), out.c_str(), raw.c_str());
  engine::LuaPushNumber(L, static_cast<double>(icons.size()));
  engine::LuaPushString(L, out.c_str());  // "RES BAM strref rN buff|debuff frameK;" per icon
  engine::LuaPushString(L, raw.c_str());  // "type:parent:flags:left ... attached:left ..." (additive 3rd value)
  return 3;
}

// PSTF_Conditions(id) -> "Paralyzed BAM strref rN;..." as the hover card shows them (conditions first, then the spells and
// items not covered by one); logs it.
int __cdecl LuaConditions(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string out;
  for (const StatusIconView& v : ShownStatuses(id, kStatusHoverPx, kHoverIcons))
    out += v.parent + " " + v.bam + " " + std::to_string(v.name_ref) + " r" + std::to_string(v.rounds) + ";";
  Log("lua: PSTF_Conditions(%X) -> %s (state %llX)", static_cast<unsigned>(id), out.c_str(), static_cast<long long>(engine::SpriteState(id)));
  engine::LuaPushString(L, out.c_str());
  return 1;
}

// PSTF_Stat(id, stat[, stat...]) -> one string "v1,v2,..." of the derived stats (STATS.IDS number: 2 AC, 7 THAC0,
// 9..13 saves, 32 LUCK, 36 STR, 42 CHR, ...) as the engine reads them (CDerivedStats::GetAtOffset), effects included;
// -32768 = no such creature. One string, not one value per stat: a C function may push only LUA_MINSTACK (20)
// values without lua_checkstack (27 corrupted the heap). Quiet (no log line): the spell suite reads it every frame.
int __cdecl LuaStat(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string out;
  for (int i = 2; i < 66; ++i) {
    const int st = static_cast<int>(engine::LuaNumberArg(L, i, 0));
    if (st <= 0) break;
    const int32_t v = engine::DerivedStat(id, st);
    if (!out.empty()) out += ',';
    out += std::to_string(v == INT32_MIN ? -32768 : v);
  }
  engine::LuaPushString(L, out.c_str());
  return 1;
}

// Before the layout, which takes the buttons away.
std::string ExtraListsTransform(const std::string& ui) {
  const std::string lua = ExtraBarLists(ui);
  if (!lua.empty()) Log("tbc: another mod's bottom bar buttons open more lists, the hotbar shows them too: %s", lua.substr(3, lua.size() - 6).c_str());
  return ui + lua;
}

std::string Bg3Transform(const std::string& ui) {
  std::string why;
  std::string out = Bg3Layout(ui, &why, g.party_max);
  if (why.empty()) Log("tbc: BG3 layout: %d portraits on the left edge, hotbar in the bottom bar", g.party_max);
  else Log("tbc: BG3 layout not applied: %s", why.c_str());
  return out;
}

int IniInt(const IniMap& ini, const char* key, int fallback) {
  auto it = ini.find(key);
  if (it == ini.end() || it->second.empty()) return fallback;
  try {
    return std::stoi(it->second, nullptr, 0);
  } catch (...) {
    return fallback;
  }
}

// Parts with a hook of their own: it goes in the first time the part is on, at the start or from the options panel, and
// stays; the flag decides after that. False = the hook does not fit this game.
void CameraPart(bool on) {
  static bool in = false;
  g.camera = on;
  if (!on || in) return;
  in = true;
  // Presentation, so it belongs to the draw pass, not to world ticks (CameraStep). If that hook cannot be
  // installed, the camera still follows, just once per tick.
  g.cam_pre = engine::InstallWorldPreDraw(&CameraStep);
  if (!g.cam_pre) AddTickHandler(&CameraTick, "tbc camera");
}
bool FloorPoint() {  // the draws under the creatures share one pre-draw
  static const bool ok = engine::InstallWorldPreDraw(&FxPreDraw);
  return ok;
}
bool GroundFxPart(bool on) {
  static bool in = false;
  if (on && !in) in = g.draw && FloorPoint() && engine::InstallWorldFloor(&DrawGroundFx);
  g.ground_fx = on && in;
  return !on || in;
}
bool RatPart(bool on) {
  if (on && !g_rat_hook) g_rat_hook = engine::InstallSearchAround(&SearchAround);
  g_rat_pass = on;
  return !on || g_rat_hook;
}
bool SaveBannerPart(bool on) {  // on: the engine's own "Save vs." line is patched out, off: it is back
  g.save_banner = on && g.rolls;
  if (g.save_banner) g.save_silenced = engine::SilenceSaveFeedback();
  else if (g.save_silenced) g.save_silenced = !engine::RestoreSaveFeedback();
  if (g.save_banner && g.hide_banner) engine::InstallFloaterHook(&OnFloater);  // takes the engine's own "Hide Succeeded" away
  return !on || g.save_banner;
}
bool CombatTextPart(bool on) {
  const bool ok = !on || engine::InstallFloaterHook(&OnFloater);
  if (on && ok) engine::InstallHealListener(&OnHeal);
  g.ctext = on && ok;
  if (!g.ctext) g.ct.Clear();
  return ok;
}

// The in-game options panel: [tbc] keys the module reads at each use, and the parts above.
void LiveTbc(std::string_view id, int v) {
  const bool on = v != 0;
  bool ok = true;
  if (id == "tbc.start_radius") g.radii.start = v;
  else if (id == "tbc.join_radius") g.radii.join = v;
  else if (id == "tbc.leave_radius") g.radii.leave = v;
  else if (id == "tbc.move_feet") g.move_feet = v > 0 ? v : 31;  // from the next turn
  else if (id == "tbc.stalemate_rounds") g.stalemate_rounds = v;
  else if (id == "tbc.shared_turns") g.shared = on, ApplySwarmRule();  // from the next turn
  else if (id == "tbc.swarm") g.swarm = on, ApplySwarmRule();  // a fight's kinds are given as a creature joins it
  else if (id == "tbc.swarm_max") g.swarm_max = std::clamp(v, 2, kSwarmMaxLimit), ApplySwarmRule();
  else if (id == "tbc.swarm_hp") g.swarm_hp = std::clamp(v, 0, 1000);  // from the next creature that joins
  else if (id == "tbc.dice_panel") g.dice_panel = on;
  else if (id == "tbc.initiative_dice") g.init_dice = on;  // from the next throw
  else if (id == "tbc.initiative_dice_sounds") g.init_sounds = on;
  else if (id == "tbc.save_banner") ok = SaveBannerPart(on);
  else if (id == "tbc.save_merge") g.save_merge = on;
  else if (id == "tbc.hide_banner") g.hide_banner = on, ok = SaveBannerPart(g.save_banner);
  else if (id == "tbc.combat_text") ok = CombatTextPart(on);
  else if (id == "tbc.item_names") g.item_names = on;
  else if (id == "tbc.save_sounds") g.save_sounds = on;
  else if (id == "tbc.conditions") g.conditions = on, g.ct_status = {};  // the ones it stops watching have not ended
  else if (id == "sound.wear_off") g.wear_sound = on;
  else if (id == "sound.paralyze") g.paralyze_sound = on, g.ct_status = {};
  else if (id == "tbc.lie_down") g.lie_down = on, ok = !on || engine::InstallSpriteUpdate(&SpriteUpdate);
  else if (id == "tbc.opportunity_attacks") g.opportunity = on;
  else if (id == "tbc.turn_undead") g_tu.on = on && engine::InstallTurning(), ok = g_tu.on == on, g.bar_t0 = 0;  // the hotbar is collected again at once
  else if (id == "tbc.camera_follow") CameraPart(on);
  else if (id == "tbc.camera_smooth") g.cam_smooth = on;
  else if (id == "tbc.camera_action") g.cam_both = on;
  else if (id == "tbc.ground_fx") ok = GroundFxPart(on);
  else if (id == "tbc.turn_based") g.mode_request = on ? 1 : 0, g.mode_how = "the options panel";  // saved by the panel
  else if (id == "tbc.mode_key") {
    g.mode_vk = v;
    if (g.hud) engine::LuaDoString(("PSTF_MODE_KEY = '" + KeyName(v) + "'").c_str());  // the button's tooltip
  }
  else if (id == "tbc.realtime_hit_chance") g.rt_hit_chance = on;
  else if (id == "tbc.hover_card") g.hover_card = std::clamp(v, 0, 2);
  else if (id == "tbc.head_text") g.head_text = on;
  else if (id == "tbc.hover_subtitle") g.hover_sub = on;
  else if (id == "tbc.hover_level") g.hover_level = on;
  else if (id == "tbc.round_title") g.round_title = on;
  else if (id == "tbc.card_death") g.card_death = on;
  else if (id == "tbc.card_grey") g.card_grey = on, g.card_grey_why.clear();
  else if (id == "tbc.card_statuses") g.card_statuses = on, g.card_icons.clear();
  else if (id == "tbc.handback_attack") g.handback_attack = on;
  else if (id == "tbc.smart_paths") g_smart_paths = on;
  else if (id == "tbc.attack_spots") g_attack_spots = on;
  else if (id == "tbc.rat_pass") ok = RatPart(on);
  else if (id == "tbc.inventory_items") g.inventory_items = on;  // the hook stays; it lets every use through when off
  else if (id == "tbc.hide_journal") g.hide_journal = on;
  else if (id == kKeyWeaponActions) ok = ActsPart(on);
  else if (id == "tbc.bar_moves_only") g.moves_only = on, g.bar_t0 = 0;  // the hotbar is collected again at once
  else if (id == "tbc.bar_keys") engine::LuaDoString(on ? "pstfBarKeyTags = true" : "pstfBarKeyTags = false");
  else if (id == "tbc.bar_uses") engine::LuaDoString(on ? "pstfBarUses = true" : "pstfBarUses = false");
  else if (id == "tbc.confusion_turns") g.confusion_turns = on;
  else if (id == "tbc.ice_knife") g.ice_knife = on;
  else if (id == "tbc.turn_lock") g.turn_lock = on;
  else if (id == "tbc.attack_ends_turn") g.attack_ends_turn = on;
  else if (id == "tbc.ai_missiles") g.ai_missiles = on;
  else if (id == "tbc.quick_attacks") g.quick_attacks = on, ok = !on || engine::InstallSpriteUpdate(&SpriteUpdate);
  else if (id == "tbc.spell_pause_ms") g.spell_pause_ms = static_cast<uint32_t>(std::clamp(v, 0, kSettleMaxMs));
  Log("tbc: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
  if (!ok) LiveFailed();
}

void RegisterLiveTbc() {
  for (const char* id : {"tbc.start_radius", "tbc.join_radius", "tbc.leave_radius", "tbc.move_feet", "tbc.stalemate_rounds",
                         "tbc.dice_panel", "tbc.initiative_dice_sounds", "tbc.save_sounds", "tbc.conditions", "sound.wear_off", "sound.paralyze",
                         "tbc.opportunity_attacks", "tbc.turn_undead", "tbc.turn_based", "tbc.mode_key", "tbc.realtime_hit_chance",
                         "tbc.handback_attack", "tbc.smart_paths", "tbc.attack_spots", "tbc.shared_turns", "tbc.swarm", "tbc.swarm_max", "tbc.swarm_hp",
                         "tbc.hide_journal", "tbc.turn_lock", "tbc.attack_ends_turn", "tbc.spell_pause_ms", "tbc.ai_missiles"})
    RegisterLive(id, &LiveTbc);
  for (const char* id : {"tbc.camera_follow", "tbc.camera_smooth", "tbc.camera_action", "tbc.lie_down", "tbc.quick_attacks", "tbc.rat_pass"}) RegisterLive(id, &LiveTbc);
  // menus of their own: made at the start, on or off, when the options panel is there to switch them
  if (g.save_menu) RegisterLive("tbc.save_banner", &LiveTbc), RegisterLive("tbc.hide_banner", &LiveTbc), RegisterLive("tbc.save_merge", &LiveTbc);
  if (g.init_menu) RegisterLive("tbc.initiative_dice", &LiveTbc);
  if (g.ct_menu) RegisterLive("tbc.combat_text", &LiveTbc);
  if (g.ct_menu && g.item_told) RegisterLive("tbc.item_names", &LiveTbc);
  if (g.confusion_hook) RegisterLive("tbc.confusion_turns", &LiveTbc);
  if (g.knife_hook) RegisterLive("tbc.ice_knife", &LiveTbc);
  g.installed = true;
  if (g.draw) RegisterLive("tbc.ground_fx", &LiveTbc);
  if (g.hud)
    RegisterLive("tbc.hover_card", &LiveTbc), RegisterLive("tbc.round_title", &LiveTbc), RegisterLive("tbc.hover_subtitle", &LiveTbc),
    RegisterLive("tbc.hover_level", &LiveTbc), RegisterLive("tbc.card_death", &LiveTbc), RegisterLive("tbc.card_grey", &LiveTbc),
    RegisterLive("tbc.card_statuses", &LiveTbc), RegisterLive("tbc.bar_moves_only", &LiveTbc),
    RegisterLive("tbc.bar_keys", &LiveTbc);
    RegisterLive("tbc.bar_uses", &LiveTbc);
  if (g.head_hook) RegisterLive("tbc.head_text", &LiveTbc);
}

}  // namespace

bool FightRunning() { return g.running; }
// Whom an attack would hit: the foe under the mouse for a click on it now, or in a fight the one the attack is on its way to.
int32_t AttackAim() {
  if (!g.installed || !engine::HudAvailable()) return -1;
  const bool turn = g.running && PartyTurn();
  if (g.running && !turn) return -1;
  if (turn) {
    const ActRule* r = RuleOf(ArmedAct(g.current));
    if (r && r->others && !g.takedown_swung) return -1;  // DrawActRings marks it with the others
  }
  engine::SpriteInfo s;
  const bool may = g.running ? OrdersOk() && AttackCursorShows(true, true, g.econ.action_used) : RealTimeAttacker() != -1;
  if (may && HitChanceCursor(engine::GameCursorState(), engine::GameCursorMode()) && !engine::CursorOverUi()) {
    const int32_t id = engine::PickedId();
    if (id != -1 && engine::GetSprite(id, &s) && s.alive && (g.running ? Foes(id, g.current) : IsHostileEa(s.ea) && PartySlot(id) < 0)) return id;
  }
  if (turn && engine::GetSprite(g.current, &s) && IsAttackAction(s.action) && Foes(s.target, g.current)) return s.target;
  return -1;
}
TurnAim TurnUndeadAim() {
  TurnAim a;
  if (!g.installed || !TurnHovered()) return a;
  a.priest = g.current, a.reach = engine::TurnReachPx(g.current);
  for (int32_t u : UndeadInReach(g.current))
    if (CanBeTurned(TurnLevelOf(g.current), UndeadLevelOf(u))) a.takes.push_back(u);
  return a;
}
bool TurnBasedMode() { return g.running || (g.installed && !NoFights()); }

std::vector<std::string> RunningSpells(int32_t id) {
  std::vector<std::string> out;
  if (!g.res) return out;
  TrackOrphans(id);
  for (const StatusEffect& e : StatusSources(id))
    if (!e.parent.empty()) out.push_back(e.parent);
  if (const auto it = g.orphans.given.find(id); it != g.orphans.given.end())
    for (const auto& [key, p] : it->second)
      if (!p.res.empty()) out.push_back(p.res);
  return out;
}

bool RemoteParalyzed(int32_t id) {
  const int64_t st = engine::SpriteState(id);
  return st >= 0 && IsParalyzed(static_cast<uint32_t>(st), ConditionEffects(id));
}

bool InstallTbc(const IniMap& ini) {
  if (!IniBool(ini, "tbc.enabled", false)) {
    Log("tbc: turn-based combat disabled in ini");
    // PSTF_TEST_TICK is test infrastructure, not a combat feature: the duration audit's vanilla mode
    // (-AllOff) still drives a Lua test driver, so keep the per-tick callback alive with combat off.
    if (const std::string v = plat::EnvVar("PSTF_TEST_TICK"); !v.empty() && v[0] == '1') {
      g.test_tick = true;
      if (!AddTickHandler(&TestTickCombatOff, "tbc test tick (combat off)"))
        Log("tbc: combat off and no tick handler: a PSTF_TEST_TICK driver gets no tick");
      // What such a driver needs to stage a cast and read the outcome. All of it goes through src/engine (checked against
      // the manifest) and needs none of the hooks or state set up below; PSTF_Status has no icons here (no GameRes).
      dev::AddLuaFunction("PSTF_PartyId", &LuaPartyId);
      dev::AddLuaFunction("PSTF_SpritePos", &LuaSpritePos);
      dev::AddLuaFunction("PSTF_WorldTicks", &LuaWorldTicks);
      dev::AddLuaFunction("PSTF_Status", &LuaStatus);
      dev::AddLuaFunction("PSTF_Stat", &LuaStat);
      dev::AddLuaFunction("PSTF_Effects", &LuaEffects);
      dev::AddLuaFunction("PSTF_EvalAs", &LuaEvalAs);
      dev::AddLuaFunction("PSTF_MakeEnemy", &LuaMakeEnemy);
      dev::AddLuaFunction("PSTF_SetHp", &LuaSetHp);
    }
    return false;
  }
  g.radii.start = IniInt(ini, "tbc.start_radius", g.radii.start);
  g.radii.join = IniInt(ini, "tbc.join_radius", g.radii.join);
  g.radii.leave = IniInt(ini, "tbc.leave_radius", g.radii.leave);
  g.end_turn_vk = IniInt(ini, "tbc.end_turn_key", plat::kVkEnd);
  g.turn_based = IniBool(ini, "tbc.turn_based", true);
  g.mode_vk = IniInt(ini, "tbc.mode_key", plat::kVkHome);
  g.rt_hit_chance = IniBool(ini, "tbc.realtime_hit_chance", true);
  g.hover_card = std::clamp(IniInt(ini, "tbc.hover_card", kCardAlways), 0, 2);
  g.head_text = IniBool(ini, "tbc.head_text", false);
  g.hover_sub = IniBool(ini, "tbc.hover_subtitle", false);
  g.hover_level = IniBool(ini, "tbc.hover_level", false);
  g.round_title = IniBool(ini, "tbc.round_title", false);
  g.card_death = IniBool(ini, "tbc.card_death", true);
  g.card_grey = IniBool(ini, "tbc.card_grey", true);
  g.card_statuses = IniBool(ini, "tbc.card_statuses", true);
  g.auto_party = IniBool(ini, "tbc.auto_party", false);
  g.round_effects = IniBool(ini, "tbc.round_effects", true);
  {
    const int secs = IniInt(ini, "tbc.round_seconds", 5);
    g.effect_round_ticks = static_cast<uint32_t>(secs > 0 ? secs : 5) * 15u;
  }
  g.run = IniBool(ini, "tbc.run", true);
  g.run_scale_other = static_cast<uint8_t>(IniInt(ini, "tbc.run_scale", 11));
  g.music = IniBool(ini, "tbc.battle_music", true);
  g.camera = IniBool(ini, "tbc.camera_follow", true);
  g.cam_smooth = IniBool(ini, "tbc.camera_smooth", true);
  g.cam_both = IniBool(ini, "tbc.camera_action", true);
  g.hover_engine = IniBool(ini, "tbc.hover_engine_hits", true);
  g.too_far = IniBool(ini, "tbc.too_far", true);
  g.click_through = IniBool(ini, "tbc.click_through", true);
  g.path_glow = IniBool(ini, "tbc.path_glow", true);
  g.ct.Seed(plat::Ticks32());
  g.conditions = IniBool(ini, "tbc.conditions", true);
  g.lie_down = IniBool(ini, "tbc.lie_down", true);
  g.hide_journal = IniBool(ini, "tbc.hide_journal", true);
  g.moves_only = IniBool(ini, "tbc.bar_moves_only", false);
  g.turn_lock = IniBool(ini, "tbc.turn_lock", true);
  g.attack_ends_turn = IniBool(ini, "tbc.attack_ends_turn", true);
  g.ai_missiles = IniBool(ini, "tbc.ai_missiles", true);
  g.quick_attacks = IniBool(ini, "tbc.quick_attacks", true);
  g.spell_pause_ms = static_cast<uint32_t>(std::clamp(IniInt(ini, "tbc.spell_pause_ms", 2000), 0, kSettleMaxMs));
  g.dice_panel = IniBool(ini, "tbc.dice_panel", false);
  g.init_dice = IniBool(ini, "tbc.initiative_dice", false);  // off unless asked for
  g.init_sounds = IniBool(ini, "tbc.initiative_dice_sounds", true);
  g.save_sounds = IniBool(ini, "tbc.save_sounds", true);
  g.save_banner = IniBool(ini, "tbc.save_banner", true);
  g.hide_banner = IniBool(ini, "tbc.hide_banner", true);
  g.save_merge = IniBool(ini, "tbc.save_merge", true);
  g.wear_sound = IniBool(ini, "sound.wear_off", true);
  g.paralyze_sound = IniBool(ini, "sound.paralyze", true);
  g.item_names = IniBool(ini, "tbc.item_names", true);
  g.save_sound_ms = 0;  // the save sound plays as the banner appears (the delay key is gone)
  g.sight = IniBool(ini, "tbc.combat_sight", true);
  g.sight_radius = IniInt(ini, "tbc.sight_radius", g.sight_radius);
  g.select_voice = IniBool(ini, "tbc.select_voice", true);
  g.no_bored = IniBool(ini, "tbc.no_bored", true);
  g.maneuvers = IniBool(ini, "tbc.maneuvers", true);
  g.opportunity = IniBool(ini, "tbc.opportunity_attacks", true);
  g_tu.on = IniBool(ini, "tbc.turn_undead", true) && IniBool(ini, "tbc.maneuvers", true) && engine::InstallTurning();
  g.no_push = IniBool(ini, "tbc.no_push", true);
  g_smart_paths = IniBool(ini, "tbc.smart_paths", true);
  g_attack_spots = IniBool(ini, "tbc.attack_spots", true);
  g_rat_pass = IniBool(ini, "tbc.rat_pass", true);
  g.keep_queue = IniBool(ini, "tbc.keep_queue", true);
  g.instant_free = IniBool(ini, "tbc.instant_free", true);
  g.stranded_end = IniBool(ini, "tbc.stranded_end", true);
  g.neutral_stands = IniBool(ini, "tbc.neutral_stands", true);
  g.confusion_turns = IniBool(ini, "tbc.confusion_turns", true);
  g.ice_knife = IniBool(ini, "tbc.ice_knife", true);
  g.nudge_sees = IniBool(ini, "tbc.nudge_sees", true);
  g.handback_attack = IniBool(ini, "tbc.handback_attack", true);
  g.inventory_items = IniBool(ini, "tbc.inventory_items", true);
  g.radii.sees = IniBool(ini, "tbc.start_sees", true);
  g.cutscene_handback = IniBool(ini, "tbc.cutscene_handback", true);
  g.script_timers = IniBool(ini, "tbc.script_timers", true);
  g.stalemate_rounds = IniInt(ini, "tbc.stalemate_rounds", 3);
  g.mop_limit = IniInt(ini, "tbc.mop_shots", 3);
  g.shared = IniBool(ini, "tbc.shared_turns", true);
  g.swarm = IniBool(ini, "tbc.swarm", true);
  g.swarm_max = std::clamp(IniInt(ini, "tbc.swarm_max", kSwarmMax), 2, kSwarmMaxLimit);
  g.swarm_hp = std::clamp(IniInt(ini, "tbc.swarm_hp", kSwarmHpPercent), 0, 1000);
  g.party_max = engine::Party().max;  // the party module went in first
  {
    const int feet = IniInt(ini, "tbc.move_feet", 31);
    g.move_feet = feet > 0 ? feet : 31;
  }
  {
    auto env = [](const char* name, bool* to) {
      if (const std::string v = plat::EnvVar(name); !v.empty()) *to = v[0] == '1';
    };
    env("PSTF_TBC_AUTOPARTY", &g.auto_party);  // 1: they just attack the nearest (tests), 2: as auto_party=1
    if (const std::string v = plat::EnvVar("PSTF_TBC_AUTOPARTY"); !v.empty()) g.smart_party = v[0] != '1', g.auto_party = v[0] == '1' || v[0] == '2';
    env("PSTF_TEST_TICK", &g.test_tick);
    env("PSTF_TBC_NOFIGHT", &g.no_fight);
  }
  {
    const std::wstring dir = plat::GameDir().wstring() + L"\\";
    engine::SetDieAtlasPath(dir + L"pst_forever\\assets\\dice\\d20_numbers.bin");  // the attack die's numbers
    g.res = std::make_unique<GameRes>(dir.substr(0, dir.size() - 1));
    g.clog_path = plat::Local(plat::ExeDir() + "\\pst_forever\\logs\\combat.log").string();
    plat::MoveOver(g.clog_path, plat::Local(plat::ExeDir() + "\\pst_forever\\logs\\combat_prev.log").string());  // the last game's
    if (FILE* f = std::fopen(g.clog_path.c_str(), "w")) {  // fresh each game start
      std::fputs("# pst_forever combat log: wall clock, world tick, round, ticks into the turn | event\n", f);
      std::fclose(f);
    }
  }
  if (!engine::SpritesAvailable() || !engine::ScreensAvailable() || !engine::WorldApiAvailable()) {
    Log("tbc: engine functions differ from the manifest; turn-based combat off");
    return false;
  }
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaProcessAI && !CheckSymbol(s)) return false;

  // All-or-nothing: verify every site before patching any.
  const sym::Symbol* slot = nullptr;
  const sym::Symbol* w1 = nullptr;
  const sym::Symbol* w2 = nullptr;
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaSlotProcessAI) slot = &s;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaWalkCall1) w1 = &s;
    if (s.rva == sym::kRvaWalkCall2) w2 = &s;
  }
  if (!slot || !w1 || !w2 || !CheckSymbol(*slot) || !CheckSymbol(*w1) || !CheckSymbol(*w2)) {
    Log("tbc: hook sites differ from the manifest; turn-based combat off");
    return false;
  }
  const uint64_t walk1 = RedirectCall(*w1, reinterpret_cast<void*>(&HookWalk));
  const uint64_t walk2 = RedirectCall(*w2, reinterpret_cast<void*>(&HookWalk));
  const uint64_t pai = ReplacePointer(*slot, reinterpret_cast<void*>(&HookProcessAI));
  if (walk1 != sym::kVaAIUpdateWalk || walk2 != sym::kVaAIUpdateWalk ||
      pai != sym::kImageBase + sym::kRvaProcessAI) {
    Log("tbc: FAILED to install hooks (walk %llX/%llX, ProcessAI %llX)",
        static_cast<unsigned long long>(walk1), static_cast<unsigned long long>(walk2),
        static_cast<unsigned long long>(pai));
    return false;
  }
  g_walk = reinterpret_cast<SpriteFn>(walk1);
  g_process_ai = reinterpret_cast<SpriteFn>(pai);
  for (const auto& s : sym::kData)
    if (s.rva == sym::kRvaSlotPendingTriggers && CheckSymbol(s)) {
      const uint64_t ppt = ReplacePointer(s, reinterpret_cast<void*>(&HookPendingTriggers));
      if (ppt == sym::kImageBase + sym::kRvaPendingTriggers) g_pending = reinterpret_cast<PendingFn>(ppt);
      else if (ppt) ReplacePointer(s, reinterpret_cast<void*>(ppt));
    }
  if (!g_pending) {
    Log("tbc: ProcessPendingTriggers slot differs from the manifest: held creatures' triggers run at once");
  }
  if (!AddTickHandler(&OnTick, "tbc", &OnTickFault)) return false;
  CameraPart(g.camera);
  if (g.round_effects && !engine::InstallEffectClock(&FrozenCombatant)) g.round_effects = false;
  if (g.round_effects) engine::SetOnsetRule(&OnsetKind), engine::SetOnsetSync(&OnsetSync);
  engine::SetEffectGraceFn(&EffectGraceTarget);
  // A spell's projectile (a flying knife, a cloud) moves only in its caster's turn.
  if (g.round_effects) engine::SetProjectileGate(&ProjectileRuns);
  g.knife_hook = engine::InstallMissedKnives(&KnifeTick, &KnifeGone);
  if (!g.knife_hook) Log("tbc: Ice Knife code differs from the manifest: missed knives stay as the game has them");
  g.items = engine::InstallItemUseHooks();
  g.item_told = engine::AddItemUseListener(&OnItemUse);
  if (!g.item_told) Log("tbc: item use functions differ: no item names over creatures");
  if (engine::InstallInventoryUseHook(&InventoryGate)) RegisterLive("tbc.inventory_items", &LiveTbc);
  else Log("tbc: inventory potion hook differs: potions drunk on the inventory screen take no action");
  g.mop_hook = g.mop_limit > 0 && engine::InstallMopShotHook(&MopShot);
  {
    const bool log = plat::EnvVar("PSTF_FEEDBACK_LOG").rfind("1", 0) == 0;
    // casts the economy cannot see (no casting time) still spend the action: count the engine's cast feedback
    g.cast_feedback = engine::InstallFeedbackHook(log);
  }
  if (IniBool(ini, "tbc.hud", true)) {
    if (engine::HudAvailable() && engine::InstallMenuHook()) {
      const bool bg3 = IniBool(ini, "tbc.bg3_layout", true);
      if (g.moves_only)
        Log(bg3 ? "tbc: bar_moves_only does nothing with the BG3 layout (its hotbar is the only way to pick a weapon or spell)"
                : "tbc: classic hotbar: maneuvers only (weapons, spells, items and abilities stay on the engine's bar)");
      engine::AddMenuText(BuildHudMenu(bg3, g.party_max, KeyName(g.mode_vk), IniBool(ini, "tbc.bar_keys", true),
                                       IniBool(ini, "tbc.bar_uses", true)));
      engine::AddMenuText(BuildCardFallMenu());  // made even with card_death 0 at the start, so the switch is live
      g.card_falls = true;
      engine::AddMenuTransform(&ExtraListsTransform);
      if (bg3) engine::AddMenuTransform(&Bg3Transform);
      g.hud = true;
      g.draw = engine::InstallWorldDraw(&DrawOverlay);
      // the engine's name/health over the head says what the hover card says, and is drawn over the HUD
      {
        g.head_hook = engine::InstallHeadTextFilter(&HeadTextFilter);
        if (!g.head_hook) Log("tbc: the engine's tooltip call differs from the manifest; the text over the head stays");
      }
      // maneuver ground effects under the creatures ([tbc] ground_fx=0: over them, engine lines)
      GroundFxPart(IniBool(ini, "tbc.ground_fx", true));
      g.path_glow = g.path_glow && g.draw && FloorPoint() && engine::InstallWorldFloor(&DrawPathFloor);
      if (g.too_far && !engine::ReachAvailable()) {
        g.too_far = false;
        Log("tbc: the engine's range fields differ from the manifest; no \"Too far!\"");
      }
      if (g.click_through && !engine::InstallClickThrough()) Log("tbc: uiIsPointOverMenu differs; the HUD's text blocks the mouse");
      g.rolls = engine::InstallRollHooks();
      if (g.hover_engine && !(g.rolls && engine::InstallHitDryRun())) {
        g.hover_engine = false;
        Log("tbc: the engine's attack roll differs from the manifest; the hover chance falls back to THAC0 - AC");
      }
      const bool panel = IniBool(ini, "menu.ingame_options", false);
      if ((g.save_banner || panel) && g.rolls) {
        engine::AddMenuText(BuildSaveBannerMenu());
        g.save_menu = true;
      }
      SaveBannerPart(g.save_banner);
      if (g.init_dice || panel) {
        engine::AddMenuText(BuildInitDiceMenu());
        g.init_menu = true;
      }
      if (g.init_dice) {
        Log("tbc: initiative dice on (a d10 per combatant at a fight's start%s)", g.init_sounds ? ", with sounds" : "");
      }
      const bool ctext = IniBool(ini, "tbc.combat_text", true);
      if ((CombatTextPart(ctext) && ctext) || panel) {
        engine::AddMenuText(BuildCombatTextMenu());
        g.ct_menu = true;
      }
      if (g.ctext) Log("tbc: combat text on (BG3: still lines, numbers by damage type, statuses)");
      if (!g.draw) Log("tbc: world overlay not installed; no movement line");
    } else {
      Log("tbc: HUD functions differ from the manifest; turn-based HUD off (combat still on)");
    }
  }
  if (!engine::InstallAttackCursorFilter(&AttackCursorOver)) Log("tbc: CGameSprite::SetCursor differs; the attack cursor shows with the action used too");
  if (g.quick_attacks && !engine::InstallSpriteUpdate(&SpriteUpdate)) Log("tbc: sprite update hook differs; attacks wait for their weapon-speed slot");
  if (g.lie_down && !engine::InstallSpriteUpdate(&SpriteUpdate)) Log("tbc: sprite update hook differs; unconscious creatures stay on their feet");
  if (g.maneuvers) {
    // Trip, knockdown and block live in the engine's melee swing; knocked down = opcode 0 AC -4 (+4 to hit it).
    if (!g.rolls) g.rolls = engine::InstallRollHooks();
    if (g.rolls && engine::EffectsAvailable()) {
      engine::SetHitFilter(&HitThac0, &HitOutcome);
      // The armed swing's pace and the knocked-down poses live in every sprite's per-tick update.
      if (!engine::InstallSpriteUpdate(&SpriteUpdate)) Log("tbc: sprite update hook differs; trip pacing and prone poses off");
    } else {
      Log("tbc: maneuver hooks differ from the manifest (rolls %d, effects %d); maneuvers off", g.rolls ? 1 : 0,
          engine::EffectsAvailable() ? 1 : 0);
      g.maneuvers = false;
    }
  }
  if (IniBool(ini, kKeyWeaponActions, false)) {
    ActsPart(true);
    Log("tbc: weapon actions %s", g_act.on ? "on" : "off: they need the maneuvers");
  }
  if (g.maneuvers) RegisterLive(kKeyWeaponActions, &LiveTbc);
  engine::InstallDeathHook(&OnProtagonistDeath);
  if (g.no_push && !engine::InstallBumpGuard(&BumpGuard)) Log("tbc: bump calls differ from the manifest; pushing stays on");
  g.confusion_hook = engine::InstallConfusionDie(&WhenConfusionRolls, &ConfusionRolled);
  if (!g.confusion_hook) Log("tbc: confusion die call differs from the manifest; confused creatures keep the engine's clock");
  if (!RatPart(g_rat_pass)) Log("tbc: path search call differs from the manifest; cranium rats stay walls to each other");
  dev::AddLuaFunction("PSTF_Maneuver", &LuaManeuver);
  dev::AddLuaFunction("PSTF_ActUses", &LuaActUses);
  dev::AddLuaFunction("PSTF_WeaponActs", &LuaWeaponActs);
  dev::AddLuaFunction("PSTF_MovesNow", &LuaMovesNow);
  dev::AddLuaFunction("PSTF_ActTargets", &LuaActTargets);
  dev::AddLuaFunction("PSTF_ActSounds", &LuaActSounds);
  dev::AddLuaFunction("PSTF_StrikeFx", &LuaStrikeFx);
  dev::AddLuaFunction("PSTF_BleedSound", &LuaBleedSound);
  dev::AddLuaFunction("PSTF_TurnUndead", &LuaTurnUndead);
  dev::AddLuaFunction("PSTF_TurnHover", &LuaTurnHover);
  dev::AddLuaFunction("PSTF_AnimProbe", &LuaAnimProbe);
  dev::AddLuaFunction("PSTF_Guard", &LuaGuard);
  dev::AddLuaFunction("PSTF_InventoryUse", &LuaInventoryUse);
  dev::AddLuaFunction("PSTF_HandBack", &LuaHandBack);
  dev::AddLuaFunction("PSTF_Action", &LuaAction);
  dev::AddLuaFunction("PSTF_Queue", &LuaQueue);
  dev::AddLuaFunction("PSTF_AnimId", &LuaAnimId);
  dev::AddLuaFunction("PSTF_InDialog", &LuaInDialog);
  dev::AddLuaFunction("PSTF_FindActor", &LuaFindActor);
  dev::AddLuaFunction("PSTF_Actors", &LuaActors);
  dev::AddLuaFunction("PSTF_ActorRefs", &LuaActorRefs);
  dev::AddLuaFunction("PSTF_Timers", &LuaTimers);
  dev::AddLuaFunction("PSTF_Casts", &LuaCasts);
  dev::AddLuaFunction("PSTF_Unapply", &LuaUnapply);
  dev::AddLuaFunction("PSTF_Attached", &LuaAttached);
  dev::AddLuaFunction("PSTF_Pose", &LuaPose);
  dev::AddLuaFunction("PSTF_WalkLog", &LuaWalkLog);
  dev::AddLuaFunction("PSTF_Stance", &LuaStance);
  dev::AddLuaFunction("PSTF_Aoo", &LuaAoo);
  dev::AddLuaFunction("PSTF_State", &LuaSpriteState);
  dev::AddLuaFunction("PSTF_MoveStats", &LuaMoveStats);
  dev::AddLuaFunction("PSTF_Class", &LuaClass);
  dev::AddLuaFunction("PSTF_TbcState", &LuaState);
  dev::AddLuaFunction("PSTF_EndTurn", &LuaEndTurn);
  dev::AddLuaFunction("PSTF_PlayerEndTurn", &LuaPlayerEndTurn);
  dev::AddLuaFunction("PSTF_TurnSwitch", &LuaTurnSwitch);
  dev::AddLuaFunction("PSTF_SharedTurns", &LuaSharedTurns);
  dev::AddLuaFunction("PSTF_SetInitiative", &LuaSetInitiative);
  dev::AddLuaFunction("PSTF_TurnLock", &LuaTurnLock);
  dev::AddLuaFunction("PSTF_CombatMode", &LuaCombatMode);
  dev::AddLuaFunction("PSTF_MakeEnemyNearest", &LuaMakeEnemyNearest);
  dev::AddLuaFunction("PSTF_SpritePos", &LuaSpritePos);
  dev::AddLuaFunction("PSTF_ViewCenter", &LuaViewCenter);
  dev::AddLuaFunction("PSTF_CameraSteps", &LuaCameraSteps);
  dev::AddLuaFunction("PSTF_CameraShot", &LuaCameraShot);
  dev::AddLuaFunction("PSTF_FreeView", &LuaFreeView);
  dev::AddLuaFunction("PSTF_PreviewAt", &LuaPreviewAt);
  dev::AddLuaFunction("PSTF_OrderWatch", &LuaOrderWatch);
  dev::AddLuaFunction("PSTF_OverUi", &LuaOverUi);
  dev::AddLuaFunction("PSTF_PartyId", &LuaPartyId);
  dev::AddLuaFunction("PSTF_PathFt", &LuaPathFt);
  dev::AddLuaFunction("PSTF_WalkCost", &LuaWalkCost);
  dev::AddLuaFunction("PSTF_Fog", &LuaFog);
  dev::AddLuaFunction("PSTF_FogGoal", &LuaFogGoal);
  dev::AddLuaFunction("PSTF_Effects", &LuaEffects);
  dev::AddLuaFunction("PSTF_HasEffect", &LuaHasEffect);
  dev::AddLuaFunction("PSTF_Objects", &LuaObjects);
  dev::AddLuaFunction("PSTF_Stats", &LuaStats);
  dev::AddLuaFunction("PSTF_Stat", &LuaStat);
  dev::AddLuaFunction("PSTF_Bar", &LuaBar);
  dev::AddLuaFunction("PSTF_SaveBanner", &LuaSaveBanner);
  dev::AddLuaFunction("PSTF_SaveTest", &LuaSaveTest);
  dev::AddLuaFunction("PSTF_SaveRolls", &LuaSaveRolls);
  dev::AddLuaFunction("PSTF_CombatText", &LuaCombatText);
  dev::AddLuaFunction("PSTF_ItemNames", &LuaItemNames);
  dev::AddLuaFunction("PSTF_StatusSounds", &LuaStatusSounds);
  dev::AddLuaFunction("PSTF_Near", &LuaNear);
  dev::AddLuaFunction("PSTF_BarSlots", &LuaBarSlots);
  dev::AddLuaFunction("PSTF_BarUses", &LuaBarUses);
  dev::AddLuaFunction("PSTF_BarWho", &LuaBarWho);
  dev::AddLuaFunction("PSTF_BarCount", &LuaBarCount);
  dev::AddLuaFunction("PSTF_Cursor", &LuaCursor);
  dev::AddLuaFunction("PSTF_MopFire", &LuaMopFire);
  dev::AddLuaFunction("PSTF_MultiLeft", &LuaMultiLeft);
  dev::AddLuaFunction("PSTF_ProjectilesOf", &LuaProjectilesOf);
  dev::AddLuaFunction("PSTF_AreaLists", &LuaAreaLists);
  dev::AddLuaFunction("PSTF_MultiFire", &LuaMultiFire);
  dev::AddLuaFunction("PSTF_BarScroll", &LuaBarScroll);
  dev::AddLuaFunction("PSTF_BarState", &LuaBarState);
  dev::AddLuaFunction("PSTF_BarKeyFree", &LuaBarKeyFree);
  dev::AddLuaFunction("PSTF_KeyMods", &LuaKeyMods);
  dev::AddLuaFunction("PSTF_BarHex", &LuaBarHex);
  dev::AddLuaFunction("PSTF_TbcCurrent", &LuaTbcCurrent);
  dev::AddLuaFunction("PSTF_Swarm", &LuaSwarm);
  dev::AddLuaFunction("PSTF_MakeEnemy", &LuaMakeEnemy);
  dev::AddLuaFunction("PSTF_GroundFx", &LuaGroundFx);
  dev::AddLuaFunction("PSTF_WorldTicks", &LuaWorldTicks);
  dev::AddLuaFunction("PSTF_SetName", &LuaSetName);
  dev::AddLuaFunction("PSTF_SetTlk", &LuaSetTlk);
  dev::AddLuaFunction("PSTF_EvalAs", &LuaEvalAs);
  dev::AddLuaFunction("PSTF_Regions", &LuaRegions);
  dev::AddLuaFunction("PSTF_RegionEnter", &LuaRegionEnter);
  dev::AddLuaFunction("PSTF_SetTrap", &LuaSetTrap);
  dev::AddLuaFunction("PSTF_RoundTicks", &LuaRoundTicks);
  dev::AddLuaFunction("PSTF_AreaRes", &LuaAreaRes);
  dev::AddLuaFunction("PSTF_Cutscene", &LuaCutscene);
  dev::AddLuaFunction("PSTF_Clocks", &LuaClocks);
  dev::AddLuaFunction("PSTF_FightId", &LuaFightId);
  dev::AddLuaFunction("PSTF_Side", &LuaSide);
  dev::AddLuaFunction("PSTF_Seen", &LuaSeen);
  dev::AddLuaFunction("PSTF_Conditions", &LuaConditions);
  dev::AddLuaFunction("PSTF_SetHp", &LuaSetHp);
  dev::AddLuaFunction("PSTF_DiceRect", &LuaDiceRect);
  dev::AddLuaFunction("PSTF_AttackDieDraw", &LuaAttackDieDraw);
  dev::AddLuaFunction("PSTF_AttackDieFrame", &LuaAttackDieFrame);
  dev::AddLuaFunction("PSTF_AttackDie", &LuaAttackDie);
  dev::AddLuaFunction("PSTF_InitOn", &LuaInitOn);
  dev::AddLuaFunction("PSTF_InitTick", &LuaInitTick);
  dev::AddLuaFunction("PSTF_InitDraw", &LuaInitDraw);
  dev::AddLuaFunction("PSTF_InitIcon", &LuaInitIcon);
  dev::AddLuaFunction("PSTF_InitLabel", &LuaInitLabel);
  dev::AddLuaFunction("PSTF_InitDice", &LuaInitDice);
  dev::AddLuaFunction("PSTF_HoverAt", &LuaHoverAt);
  dev::AddLuaFunction("PSTF_HeadText", &LuaHeadText);
  dev::AddLuaFunction("PSTF_Cards", &LuaCards);
  dev::AddLuaFunction("PSTF_Renderable", &LuaRenderable);
  dev::AddLuaFunction("PSTF_HitNeeds", &LuaHitNeeds);
  dev::AddLuaFunction("PSTF_BarShift", &LuaBarShift);
  dev::AddLuaFunction("PSTF_CursorWorld", &LuaCursorWorld);
  dev::AddLuaFunction("PSTF_RollProbe", &LuaRollProbe);
  dev::AddLuaFunction("PSTF_CenterOn", &LuaCenterOn);
  dev::AddLuaFunction("PSTF_CenterAt", &LuaCenterAt);
  dev::AddLuaFunction("PSTF_IconSize", &LuaIconSize);
  dev::AddLuaFunction("PSTF_Status", &LuaStatus);
  dev::AddLuaFunction("PSTF_TbcAttacks", &LuaTbcAttacks);
  dev::AddLuaFunction("PSTF_SearchByte", &LuaSearchByte);
  dev::AddLuaFunction("PSTF_WalkProbe", &LuaWalkProbe);
  dev::AddLuaFunction("PSTF_WalkStuck", &LuaWalkStuck);
  dev::AddLuaFunction("PSTF_LiftProbe", &LuaLiftProbe);
  dev::AddLuaFunction("PSTF_SmartPath", &LuaSmartPath);
  dev::AddLuaFunction("PSTF_AttackSpots", &LuaAttackSpots);
  dev::AddLuaFunction("PSTF_AttackEndsTurn", &LuaAttackEndsTurn);
  dev::AddLuaFunction("PSTF_AiMissiles", &LuaAiMissiles);
  dev::AddLuaFunction("PSTF_QuickAttacks", &LuaQuickAttacks);
  dev::AddLuaFunction("PSTF_AttackCursor", &LuaAttackCursor);
  dev::AddLuaFunction("PSTF_StayInFight", &LuaStayInFight);
  dev::AddLuaFunction("PSTF_TurnVoice", &LuaTurnVoice);
  dev::AddLuaFunction("PSTF_RatPass", &LuaRatPass);
  dev::AddLuaFunction("PSTF_Confusion", &LuaConfusion);
  dev::AddLuaFunction("PSTF_IceKnives", &LuaIceKnives);
  dev::AddLuaFunction("PSTF_PreviewPts", &LuaPreviewPts);
  dev::AddLuaFunction("PSTF_EnginePath", &LuaEnginePath);
  g.net.can_maneuver = g.maneuvers;
  InstallTbcNet();
  dev::AddLuaFunction("PSTF_TbcNet", &LuaTbcNet);
  RegisterLiveTbc();
  Log("tbc: installed (ProcessAI slot, 2 walk calls, tick); %s, mode key %X, radii %d/%d/%d, end turn key %X%s, "
      "move %.0f ft, hud %s, camera %s, maneuvers %s",
      g.turn_based ? "fights turn-based" : "fights in real time (turn_based=0)", g.mode_vk,
      g.radii.start, g.radii.join, g.radii.leave, g.end_turn_vk, g.auto_party ? ", auto party" : "",
      g.move_feet, g.hud ? "on" : "off",
      !g.camera ? "off" : (!g.cam_pre ? "tick handler" : (g.cam_smooth ? "eased in draw pass" : "tick rate")),
      !g.maneuvers ? "off" : g.opportunity ? "on, attacks of opportunity" : "on");
  return true;
}

}  // namespace pstf::tbc
