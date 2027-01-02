// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/options_catalog.h"

#include <cctype>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <set>

#include "core/text.h"
#include "core/text_en.h"

namespace pstf {
namespace {

// English, as written here. The public accessors below hand out copies with the active language's texts
// (core/text.h); CatalogTexts() names the key of every field.
const char* RawNeedNote(Need n) {
  switch (n) {
    case Need::None: return "";
    case Need::Voice:
      return "This needs the PST Revoiced EE voice pack by guoling222, a separate download on ModDB. It isn't installed, "
             "so this does nothing yet.";
    case Need::LightingData:
      return "The lighting download is not installed (no light data in pst_forever\\assets\\lighting), so this has "
             "nothing to light yet.";
    default:
      return "The HD files for this are not in pst_forever\\assets\\hires yet. The switch works, but you see the "
             "original art until you install the HD download.";
  }
}

const std::vector<Category>& RawCategories() {
  static const std::vector<Category> k = {
      {"start", "Start here", "Check your install and set up the basics."},
      {"combat", "Turn-based combat", "Fights play out one turn at a time, with a HUD to match."},
      {"gameplay", "Gameplay", "Changes to the game's rules, in real time and in turn-based fights."},
      {"hd", "HD art", "Upscaled areas, creatures, spell effects and portraits."},
      {"light", "Lighting", "Real lights and shadows on top of the painted areas."},
      {"atmosphere", "Atmosphere", "Fog, haze, rain, dust and embers."},
      {"fx", "Effects and gore", "Blood, status effects and the big spell scenes."},
      {"motion", "Smooth motion", "High frame rates and a camera that behaves."},
      {"rolls", "Rolls and dialogue", "Dice you can see for dialogue checks, locks and bashing."},
      {"party", "Party", "More than six companions at once."},
      {"mp", "Multiplayer (alpha test)", "Play the game with friends. Early days: off unless you turn it on."},
      {"sound", "Sound", "Speakers, headphones and the game's sound effects."},
      {"audio", "Voice", "Needs the PST Revoiced EE voice pack by guoling222, a separate download on ModDB."},
      {"game", "Game and controls", "Engine options and key bindings (Baldur.lua)."},
      {"advanced", "Advanced", "Testing and debugging switches. Fine-tuning for each feature sits at the bottom of its own page."},
  };
  return k;
}

const std::vector<Feature>& RawFeatures() {
  static const std::vector<Feature> k = {
      // ---- combat
      {"tbc.enabled", "combat", "Turn-based combat",
       "Fights go turn by turn: initiative order, a movement budget in feet and one action each. It all runs on the "
       "game's own rules, so scripts, spells and items work like they always did.",
       Preview::Video, "tbc_fight", Need::None, "", Rec::Default,
       {{"tbc.start_radius", "A fight starts this close", 100, 2000, 25, "px"},
        {"tbc.join_radius", "Others join this close", 100, 2500, 25, "px"},
        {"tbc.leave_radius", "A foe has left the fight past", 200, 4000, 50, "px"},
        {"tbc.move_feet", "Movement per turn", 5, 120, 1, "ft"},
        {"tbc.spell_pause_ms", "Pause after a spell or item", 0, 5000, 250, "ms"}},
       {{"tbc.turn_based", "Fights are turn-based (off: real time with pause, the HUD stays)"}},
       "When a hostile gets close to the party, the game switches to turns. Everyone in range rolls initiative and "
       "goes in that order.\n"
       "\n"
       "# Switching in play\n"
       "Not every fight needs turns. The Turn-based / Real-time combat button on top of the bar (or Home) switches to real time with pause "
       "and back, whenever you like, even in the middle of a fight. The hotbar, the hover card and the hit chance "
       "by the cursor stay in real time. Foes you were fighting keep fighting after the switch. The game remembers "
       "your choice.\n"
       "\n"
       "# On your turn\n"
       "- Walk up to your movement budget (31 ft by default). The line on the floor shows the cost before you click.\n"
       "- Take one action: attack, cast, use an item or a maneuver. A character with more than one attack per round "
       "swings them all with that action. A potion from the inventory is that action too, and only the character "
       "whose turn it is can drink one.\n"
       "- Press End (or the End Turn button) when you're done.\n"
       "\n"
       "A buff that lasts 5 rounds lasts 5 "
       "of your turns. When the last foe is down or gone, the game goes back to real time.\n"
       "\n"
       "# The sliders\n"
       "Distances are in game pixels. A party member sees about 450 px. Raise the start distance if fights begin "
       "too late, lower it if they start before you've even seen the enemy.\n"
       "The pause gives you time to see what a spell did before the turn can end. Enemy spells get it too. 0 = no pause."},
      {"tbc.hud", "combat", "Combat HUD",
       "Turn order across the top, an action and movement panel, a hotbar with every weapon, spell and item, and a "
       "card for whoever you point at.",
       Preview::Image, "tbc_hud", Need::None, "", Rec::Default,
       {{"tbc.hover_card", "Hover card: 0 never, 1 in fights, 2 always", 0, 2, 1, ""}},
       {{"tbc.bg3_layout", "Portraits on the left, hotbar in the bottom bar"},
        {"tbc.bar_keys", "Hotkeys on the hotbar buttons (F1, C-F1 = Ctrl+F1)"},
        {"tbc.bar_uses", "Uses left on the hotbar buttons"},
        {"tbc.bar_moves_only", "Classic bottom bar: only maneuvers on the combat hotbar"},
        {"tbc.realtime_hit_chance", "Hit chance by the cursor in real time too"},
        {"tbc.round_title", "\"Round 1: Morte\" under the turn order"},
        {"tbc.card_death", "Dead creatures' cards drop out of the turn order"},
        {"tbc.card_grey", "Grey cards for whoever already acted or can't act"},
        {"tbc.card_statuses", "Buffs and debuffs under the turn order cards"},
        {"tbc.hide_journal", "Journal and bestiary popups out of the way in a fight"},
        {"tbc.hover_subtitle", "Class or Hostile / Neutral under the card's name"},
        {"tbc.hover_level", "Level after the card's name"},
        {"tbc.head_text", "The game's name and health over the head when the card is hidden"}},
       "# What you get\n"
       "- Turn order along the top, with each creature's bestiary picture. It fills red as they take damage, goes grey "
       "once they've acted or while they can't, and shows their buffs and debuffs underneath. When something dies, its "
       "card drops out and the rest close up.\n"
       "- A turn strip: is your action used, attacks left, feet of movement left, and End Turn.\n"
       "- A hotbar with weapons, spells, items, abilities and maneuvers. Two rows a page, arrows for more.\n"
       "- A hover card on whoever you point at: name, health, conditions. Show it always, only in fights, or never.\n"
       "- The game's own name and health over the head is off: the card says the same. Turned on, it only shows when the "
       "card doesn't.\n"
       "- The chance to hit next to the cursor when you point at an enemy. Outside turn-based fights it's for the "
       "first party member you have selected.\n"
       "\n"
       "# Bottom bar layout\n"
       "With the layout switch on, party portraits move into a column on the left edge with their buffs next to "
       "them, and the hotbar takes their place in the bottom bar. Off keeps the game's own bar and shows the hotbar "
       "only in fights."},
      {"tbc.opportunity_attacks", "combat", "Attacks of opportunity",
       "Walk away from someone in melee and they get a free swing at you. The move preview warns you first.",
       Preview::Video, "tbc_aoo", Need::None, "", Rec::Default, {}, {},
       "# How it works\n"
       "- Starting a walk inside an enemy's melee reach and leaving it provokes. The walker stops, every enemy it "
       "leaves gets one swing, then it walks on.\n"
       "- Just passing through someone's reach later on the path doesn't count.\n"
       "- Each creature gets one of these swings until its own next turn, however many attacks it normally has.\n"
       "- Sleeping or knocked-down creatures don't react. Neither do Nordom (crossbows) or Ignus (fire).\n"
       "\n"
       "# Avoiding it\n"
       "Use Withdraw (a maneuver) before you walk away. The move preview says \"Provokes attack of opportunity\" when "
       "a path would provoke.\n"
       "A character in stealth doesn't provoke anyone."},
      {"tbc.maneuvers", "combat", "Maneuvers",
       "Run, Withdraw, Block and Trip on the hotbar. Each one uses your action. Enemies use them too.",
       Preview::Video, "maneuvers", Need::None, "", Rec::Default, {},
       {{"tbc.ground_fx", "Dust and smoke rings under Run and Withdraw"}, {"tbc.turn_undead", "Turn Undead for priests you made"}},
       "Maneuvers sit at the start of the hotbar. Each one costs your action for the turn.\n"
       "\n"
       "# Run\n"
       "Double your movement this turn. With 31 ft left you get 62.\n"
       "\n"
       "# Withdraw\n"
       "Back off safely: you keep a third of the movement you had left and walk, but nobody gets an attack of "
       "opportunity on you until your next turn. Party only.\n"
       "\n"
       "# Block\n"
       "Fighters only (not Morte or Nordom). The attacks you have left this round become blocks until your next "
       "turn. Each melee hit on you uses one: you roll a d20, and the hit is stopped if that roll would hit AC 4 "
       "with your THAC0 and comes up at least as high as the attacker's.\n"
       "\n"
       "# Trip\n"
       "Fighters only. Click it, then attack. Your first swing gets -2 to hit and does no damage. If it hits, the "
       "target saves vs. death or falls down:\n"
       "- Everyone gets +4 to hit it while it's down.\n"
       "- It gets up at the start of its next turn, and that uses its action.\n"
       "- Click Trip again before you swing to cancel it.\n"
       "\n"
       "# Turn Undead\n"
       "Priests from the character maker only. It works on the undead enemies near you that you can see. Point at the button to see how "
       "far it reaches and which ones it could affect. Each of them rolls 0 to 3 and adds its level:\n"
       "- If that isn't more than your level, it runs away, for one round per level you have.\n"
       "- If it's at least 5 less than your level, it's destroyed. An evil priest takes control of it for 12 rounds instead, and it "
       "fights for you.\n"
       "\n"
       "# Enemies\n"
       "Enemies run when they can't reach you by walking, and block when they're hurt and surrounded. Tough "
       "fighters (THAC0 15 or better) can knock you down the same way, without the -2."},
      {"tbc.shared_turns", "combat", "Party members act together",
       "Party members next to each other in the turn order share their turn. Switch between them whenever you like; the "
       "enemy goes once all of them are done.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "# Switching\n"
       "You command one character at a time. Click another one's card at the top, their portrait or the character "
       "to switch. Everyone keeps their own movement and action, and someone who is walking or attacking carries on "
       "while you command the next one.\n"
       "- You can't switch while a spell is still waiting for its next target.\n"
       "- End Turn ends the turn of the one you command, then you go on with the next one who isn't done.\n"
       "- An enemy between two party members in the order splits them up.\n"
       "\n"
       "# Multiplayer\n"
       "Players whose characters are next to each other act at the same time, each with their own character. The host's "
       "setting counts for everyone."},
      {"tbc.swarm", "combat", "Swarms act together",
       "Weak enemies of the same kind that are next to each other in the turn order take their turns "
       "at the same time, so a pack of cranium rats doesn't take all day.",
       Preview::None, "", Need::None, "", Rec::Default,
       {{"tbc.swarm_max", "At once, at most", 2, 8, 1, ""},
        {"tbc.swarm_hp", "Weak: HP up to this share of your party's average", 0, 200, 5, "%"}}, {},
       "# Who swarms\n"
       "Everyone still rolls their own initiative. When an enemy's turn comes up and the next ones in the order are "
       "the same kind, they all go at once. If a party member or a different enemy sits between two rats, those two "
       "rats act separately.\n"
       "\n"
       "# Who always acts alone\n"
       "- Anyone with mage or priest spells, like the rat that leads a pack.\n"
       "- Enemies with a lot of HP next to your party. The same thug can be a real opponent early on and part of a mob "
       "later.\n"
       "- Enemies worth a lot of XP at your strength. Some of them hit hard even with few HP.\n"
       "- Enemies too far from the first one to fit on the same screen.\n"
       "\n"
       "Each one still gets its own movement, action and attack rolls, and each can provoke its own attack of "
       "opportunity."},
      {"tbc.dice_panel", "combat", "Attack dice",
       "A d20 spins above the bar while someone swings, then lands on the real roll. Gold on a crit, red on a "
       "natural 1.",
       Preview::Video, "attack_die", Need::None, "", Rec::Default, {}, {},
       "The die shows the engine's own attack roll as \"[d20] + modifier = total\", with hit or miss under it.\n"
       "- Attacks of opportunity get it too.\n"
       "- A helpless target (asleep, held) is hit without a roll. The die stays still and says why."},
      {"tbc.initiative_dice", "combat", "Initiative dice",
       "When a fight starts, everyone's initiative d10 gets thrown across the screen. Off by default because it's a lot.",
       Preview::Video, "init_dice", Need::None, "", Rec::Default, {},
       {{"tbc.initiative_dice_sounds", "Dice sounds"}},
       "The dice come in from the edge of the screen, bounce, sometimes knock into each other, and stop on the "
       "number each creature rolled, with its name underneath.\n"
       "\n"
       "- Foes roll red dice. Each companion has a die of their own.\n"
       "- The turn order portraits show up once the dice are gone."},
      {"tbc.combat_text", "combat", "Floating combat text",
       "Damage numbers in the colour of their damage type, heals, misses, crits and status names. They stay where "
       "the creature's head was instead of floating up.",
       Preview::Video, "combat_text", Need::None, "", Rec::Default, {},
       {{"tbc.item_names", "Names of used items"}},
       "# What shows\n"
       "- Damage as a plain number: white for weapons, coloured by type for fire, cold, acid and the rest.\n"
       "- Heals in green.\n"
       "- \"Miss!\", \"Critical Miss!\" and \"Critical Hit!\".\n"
       "- A buff or debuff's name when it starts, struck through when it ends.\n"
       "- The name of the spell someone casts or the item they use.\n"
       "\n"
       "Numbers from one weapon hit add up into one. Text sits still and fades after about 2.5 seconds. Off brings "
       "back the game's rising text."},
      {"tbc.save_banner", "combat", "Saving throw banner",
       "Every saving throw, made or failed, shows over the creature with its roll and type, like \"Save Success: 18 "
       "(Death)\".",
       Preview::Video, "save_banner", Need::None, "save_success.wav|save_failed.wav", Rec::Default, {},
       {{"tbc.save_sounds", "Success and failure sounds"}, {"tbc.save_merge", "One banner per saving throw"}, {"tbc.hide_banner", "The same for hiding"}},
       "A d20 tumbles in a hexagon over the creature and turns into the result. It stays about 3 seconds, then "
       "fades.\n"
       "\n"
       "- Shows for made and failed saves. The game only told you about made ones.\n"
       "- Replaces the engine's \"Save vs. death : 18\" line.\n"
       "- Hiding gets the same die and sounds, with \"Hide Succeeded\" or \"Hide Failed\".\n"
       "- Works out of fights too."},
      {"tbc.conditions", "combat", "Conditions",
       "Paralyzed, unconscious, stunned, blinded and the rest get a name. It pops up over the creature, sits on its "
       "hover card and next to the portraits.",
       Preview::Video, "conditions", Need::None, "", Rec::Default, {},
       {{"tbc.lie_down", "Unconscious creatures fall over and get back up"},
        {"tbc.confusion_turns", "Confused creatures act on their own"}},
       "Conditions are named for what they do, whatever caused them. A hold, a sleep spell and a stun each show up "
       "as the condition they cause, so you can tell at a glance who can't act.\n"
       "\n"
       "- The name pops up when it starts and is struck through when it ends.\n"
       "- It's listed under the health bar of whoever you point at, and next to the portraits.\n"
       "- With the lie-down switch, unconscious creatures fall over and get up when they wake. In the game they "
       "sleep standing.\n"
       "- With the confusion switch, a confused creature gets one confusion roll each turn: it stands around, attacks "
       "whoever is near or wanders off. You can't give orders to a confused party member.\n"
       "\n"
       "Off lists only the spells and items on someone."},
      {"tbc.camera_follow", "combat", "Camera follows the turn",
       "The camera pans to whoever's turn it is and follows them while they move. When they attack or cast a spell, it shows their target too.",
       Preview::None, "", Need::None, "", Rec::Default, {},
       {{"tbc.camera_smooth", "Follow smoothly at your frame rate"},
        {"tbc.camera_action", "Show both attacker and target"}}},

      {"spellarea.preview", "combat", "Spell area preview",
       "Aim a spell and see the ground it covers, with a ring under everyone it will hit.",
       Preview::Video, "spell_area", Need::None, "", Rec::Default, {{"spellarea.dark", "Darkness outside the area", 10, 80, 5, "%"}},
       {{"spellarea.dim_outside", "Darken everything outside the area"},
        {"spellarea.marks", "Rings under the creatures it will reach"},
        {"spellarea.single", "Ring under the target of an attack or a single-target spell"}},
       "Works in turn-based fights and in real time, for spells, scrolls and charms.\n"
       "\n"
       "# The colours\n"
       "- Amber: it only hurts enemies.\n"
       "- Red: someone on your side is standing in it, and it will hit them too. Their ring is red.\n"
       "- Green: a blessing for you and your friends.\n"
       "\n"
       "The sizes are the ones the game uses, so what the ring says is what gets hit. Someone behind a wall or a closed "
       "door gets no ring. Swarm Curse and Blacksphere grow with the caster's level, and so does the picture. "
       "Prayer, Antimagic Shell and Globe of Invulnerability go off where the caster stands, so theirs shows during the "
       "cast.\n"
       "\n"
       "# One target\n"
       "Spells, items and attacks for one creature get a ring under whoever you point at. In a turn-based fight it stays until the "
       "attack is over. Amber is an enemy, green a friend you're helping, red a friend you're about to hurt."},

      // ---- gameplay
      {"gameplay.ghoul_paralysis", "gameplay", "Ghouls paralyze",
       "A ghoul's hit has a 25% chance to paralyze, like in Baldur's Gate 1 and 2. Whoever is hit gets a saving throw first.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "- When a ghoul hits, there's a 25% chance that its victim has to save vs. death. A failed save paralyzes them for 5 "
       "seconds. In a turn-based fight they lose 1 turn.\n"
       "- A paralyzed character can't act, and every attack on them hits.\n"
       "- It doesn't work on the undead or on anyone immune to paralysis.\n"
       "- Works in real time and in turn-based fights."},
      {"gameplay.rogue_stealth", "gameplay", "Rogues start fights hidden",
       "When a fight starts, every rogue in your party tries to hide, as if it were dark and nobody had seen them yet.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "- It's the game's own stealth roll with the best odds it gives: a d100 minus 20 against their stealth skill. A skill of 40 "
       "hides 60% of the time, 80 or more nearly always.\n"
       "- A hidden rogue can open with a backstab. Attacking shows them again, as always.\n"
       "- They stay hidden for 3 rounds. After that the game rolls again every 3 rounds by its normal rules. In turn-based fights that's at "
       "the start of their turn.\n"
       "- In turn-based fights a hidden rogue makes no attacks of opportunity, so you decide when to strike. They don't provoke any either.\n"
       "- Counts for thieves and anyone who is part thief, such as Annah, or the Nameless One while he's a thief. Works in real time and in "
       "turn-based fights."},
      {"gameplay.weapon_actions", "gameplay", "Weapon actions",
       "Each kind of weapon gets two special attacks in turn-based fights, like in Baldur's Gate 3. You can use each one twice "
       "until you rest, and enemies use them too.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "Pick one on the hotbar, then attack. It counts for the first attack of that round, and the attacks after it are normal. "
       "The number on the button shows the uses left. Each action has its own 2 uses.\n"
       "\n"
       "# Axes\n"
       "- Cleave: hits the target and up to 3 enemies close to it, for half damage each.\n"
       "- Lacerate: the target bleeds for 2 damage at the start of its next 2 rounds. A save vs. death avoids it.\n"
       "\n"
       "# Hammers\n"
       "- Mighty Strike: rolls the damage twice and takes the higher result.\n"
       "- Concussive Blow: a 2-point penalty to the target's THAC0 for 2 rounds. A save vs. death avoids it.\n"
       "\n"
       "# Clubs and maces\n"
       "- Sunder Armor: a 1-point penalty to the target's Armor Class for 2 rounds. A save vs. death avoids it.\n"
       "- Concussive Blow.\n"
       "\n"
       "# Dak'kon's blade and other swords\n"
       "- Cleave and Mighty Strike.\n"
       "\n"
       "# Daggers and punch daggers\n"
       "- Precise Strike: +2 to hit.\n"
       "- Lacerate.\n"
       "\n"
       "# Fists, fist weapons and Fall-from-Grace\n"
       "- Flurry of Blows: one more attack this round, but every attack is at -2 to hit.\n"
       "- Concussive Blow.\n"
       "\n"
       "# Ignus\n"
       "- Flare: a 1-point penalty to the target's THAC0 for 3 rounds. A save vs. spell avoids it.\n"
       "- Fire Blast: 1d4 more fire damage. A save vs. spell avoids it.\n"
       "\n"
       "# Morte\n"
       "- Chomp: 1d3 more damage.\n"
       "- Rend: the target bleeds for 1 damage at the start of its next 2 rounds. No save.\n"
       "\n"
       "# Nordom\n"
       "- Steady Shot: +2 to hit.\n"
       "- Piercing Shot: passes through up to 3 creatures on its way, for half damage each.\n"
       "\n"
       "# Creatures without weapons\n"
       "- Rend for claws, Chomp for teeth, and Brutal Slam for heavy bodies, which works like Mighty Strike. The more hit points a creature "
       "has, the more often it can: up to 3 times.\n"
       "\n"
       "Rings under your enemies show who Cleave and Piercing Shot will hit."},
      // the card draws the table of core/foe_items.h
      {"gameplay.enemy_items", "gameplay", "Enemies use items",
       "The people you fight can carry charms, bandages and tricks, and they use them. What they carry depends on "
       "their level, class and what they are.",
       Preview::None, "", Need::None, "", Rec::Default,
       {{"gameplay.enemy_items_chance", "How often they carry items", 10, 200, 10, "%"},
        {"gameplay.enemy_items_recover", "Unused items you can take", 0, 100, 5, "%"}},
       {},
       "- Only people carry items: humans, tieflings, aasimar, githzerai, githyanki, bariaur and Thokola. Ghouls and other "
       "undead, fiends, animals and constructs never do. Wererats only carry Thrice-Blind Charms.\n"
       "- Each of them carries at most one item for healing, one for protection, one for strength and one trick. "
       "The table shows how likely each one is. Dustmen have an extra roll for embalming items, githzerai for "
       "Whispering Flasks.\n"
       "- They get their items when your party first comes near, not in the middle of the fight.\n"
       "- An item they didn't use has a 25% chance to be there for you to take. You can set that from Never to 100%. Items they "
       "carry in the original game are always there.\n"
       "- Below half health they heal, and an ally hurt worse than they are gets the healing first. A caster gives a Strength "
       "charm to a fighter beside it. Dustmen embalm the undead of their side. When one of you comes close, they protect and "
       "strengthen themselves, and they use Murk on your party. Wererats use their Thrice-Blind Charms on you.\n"
       "- Using an item takes time in real time, and in a turn-based fight it takes their action.\n"
       "- Items already handed out stay in the savegame when you turn this off, but nobody uses them any more."},
      // ---- HD art
      {"hires.areas", "hd", "HD areas",
       "Every area redrawn at four times the resolution.",
       Preview::Compare, "hd_areas", Need::HdAreas, "", Rec::Default, {}, {},
       "All 123 areas were upscaled 4x.\n"
       "\n"
       "Areas without an HD version stay as they were. Needs the HD areas download."},
      {"hires.sprites", "hd", "HD creatures",
       "Upscaled creature animations. The Nameless One, the companions and most of the street, still lit and tinted "
       "by the game.",
       Preview::Compare, "hd_sprites", Need::HdSprites, "", Rec::Default, {}, {},
       "Creatures with an HD version are drawn from it, at four times the detail. Colours, tints, the day and night "
       "light, fading and wall clipping still come from the game, so a poisoned or invisible creature looks the way "
       "it should.\n"
       "\n"
       "Creatures without one stay as they are. Needs the HD creatures download."},
      {"hires.effects", "hd", "HD spell effects",
       "Spells and effects drawn at four times the detail, with the same blending and timing.",
       Preview::Compare, "hd_effects", Need::HdEffects, "", Rec::Default, {}, {},
       "Fire, lightning, missiles, hammers and the rest are drawn from HD versions, with the same blending, glow and "
       "timing as the originals. Effects without one stay as they are. Needs the HD effects download."},
      {"hires.animations", "hd", "HD area animations",
       "Candles, fires, portals and machines redrawn to match the HD areas.",
       Preview::Video, "hd_anims", Need::HdAnims, "", Rec::Default, {}, {},
       "The moving parts of the areas (flames, smoke, portals, machines, water) get HD versions too, so they don't "
       "look blurry next to the HD backgrounds. Needs the HD area animations download."},
      {"hires.portraits", "hd", "HD portraits",
       "Paperdolls, character sheet portraits and the faces on the bottom bar.",
       Preview::Compare, "hd_portraits", Need::HdPortraits, "", Rec::Default, {}, {},
       "The inventory paperdolls, the portraits on the character sheet and the animated faces on the bottom bar get "
       "sharper versions. Needs the HD portraits download."},

      // ---- lighting
      {"lighting.enabled", "light", "Dynamic lighting",
       "Torches, spells and the sky light the scene for real. Creatures get shadows, walls block light, and night "
       "looks like night. Needs the lighting download.",
       Preview::Compare, "lighting", Need::LightingData, "", Rec::Default,
       {{"lighting.light_gain", "Light strength", 0, 300, 5, "%"},
        {"lighting.ambient", "Darkness of unlit parts", 0, 300, 5, "%"},
        {"lighting.night_level", "Night brightness", 0, 100, 1, "%"}},
       {},
       "Each area comes with a height map, surface normals and the positions of its lights. From that the scene is "
       "lit every frame:\n"
       "- Lights reach up walls and stop behind them.\n"
       "- Creatures are lit by what's near them and cast shadows.\n"
       "- Night gets cool moonlight and dusk gets a warm cast, instead of a flat blue tint.\n"
       "\n"
       "# The sliders\n"
       "- Light strength: how bright torches and other lights are.\n"
       "- Darkness of unlit parts: 0 keeps the original brightness, 100 is the intended look.\n"
       "- Night brightness: how much of the day's light is left at night."},
      {"lighting.key_shadows", "light", "Creature shadows",
       "Creatures cast a shadow from the sun or moon, shaped like the creature.",
       Preview::Compare, "shadows", Need::LightingData, "", Rec::Default,
       {{"lighting.key_shadow_strength", "Strength", 0, 100, 5, "%"},
        {"lighting.key_shadow_length", "Length", 20, 300, 5, "%"}}},
      {"lighting.point_shadows", "light", "Shadows from nearby lights",
       "Torches, lamps, braziers and spell lights each throw creatures' shadows away from them. The lower the light, "
       "the longer the shadow.",
       Preview::Compare, "point_shadows", Need::LightingData, "", Rec::Default, {}},
      {"lighting.bloom", "light", "Bloom",
       "A soft glow around bright things: flames, spells, Ignus.", Preview::Compare, "bloom", Need::LightingData, "",
       Rec::Default, {{"lighting.bloom_strength", "Strength", 0, 100, 5, "%"}}},
      {"lighting.fx_lights", "light", "Spell lights",
       "Spells light up the area around them while they're on screen.", Preview::Video, "lighting_spell",
       Need::LightingData, "", Rec::Default, {{"lighting.fx_light_gain", "Strength", 0, 300, 5, "%"}}},
      {"lighting.anim_lights", "light", "Torches and orbs",
       "Animated torches, crucibles, glowing orbs and portals light the room while they burn.", Preview::Compare,
       "anim_lights", Need::LightingData, "", Rec::Default, {}, {},
       "The torches and orbs placed in an area light their surroundings as long as the game shows them. One that "
       "only burns at night only lights at night.\n"
       "\n"
       "Each one replaces the generic light baked into the area at that spot, so nothing gets lit twice."},
      {"lighting.day_night", "light", "Day and night",
       "Areas with a day cycle get moonlight at night and a warm glow at dusk instead of the game's flat blue tint.",
       Preview::None, "", Need::LightingData, "", Rec::Default, {}},
      {"lighting.night_lamps", "light", "Night torches",
       "Torches and braziers burn in the streets after dark. Only in the Hive so far.",
       Preview::None, "", Need::LightingData, "", Rec::Default, {{"lighting.torch_art", "Torch art", 0, 2, 1, ""}}, {},
       "Torch art is how the torches are drawn. Original looks like the 1999 game, HD is sharp. Auto picks HD where you have the HD areas "
       "and Original everywhere else."},
      {"atmosphere.ground_fog", "atmosphere", "Ground fog",
       "Low fog drifts over streets, crypts and caves. Your party wades through it, and torches and spells light it up.",
       Preview::Compare, "ground_fog", Need::LightingData, "", Rec::Default,
       {{"atmosphere.ground_fog_strength", "Strength", 0, 200, 5, "%"}}, {},
       "The fog lies on the floor, so it covers feet and the bottom of walls and thins out higher up. It's thicker at "
       "night, and it stands still while the game is paused.\n"
       "\n"
       "How much there is depends on the place. The Hive has some, Ravel's maze has a lot, and houses and shops have none."},
      {"atmosphere.volumetric", "atmosphere", "Volumetric fog",
       "The ground fog has depth. Torches and spells glow inside it, and walls and people cast shadows through it.",
       Preview::Compare, "volumetric_fog", Need::LightingData, "", Rec::Default,
       {{"atmosphere.volumetric_light", "Light in the fog", 0, 200, 5, "%"}}, {},
       "It only shows where there is ground fog, and most of all at night near a light.\n"
       "\n"
       "It takes some graphics card time. If the game runs slowly in foggy places, switch it off and you get the flat fog back."},
      {"atmosphere.haze", "atmosphere", "Haze",
       "A thin haze hangs in the air, a bit thicker in the distance, and glows softly around lamps and spells.",
       Preview::Compare, "haze",
       Need::LightingData, "", Rec::Default, {{"atmosphere.haze_strength", "Strength", 0, 200, 5, "%"}}},
      {"atmosphere.particles", "atmosphere", "Dust and embers",
       "Dust hangs in old rooms, ash falls in Baator, and embers rise from torches and fires.",
       Preview::Compare, "particles", Need::LightingData, "", Rec::Default,
       {{"atmosphere.particles_strength", "Amount", 0, 200, 5, "%"}}, {},
       "Every area has its own mix. There's soot over the Lower Ward, sparks in the Great Foundry, sand on the wind around Curst and "
       "spores in Ravel's maze.\n"
       "\n"
       "They're small and easy to miss, and you'll see the dust best near a light."},
      {"atmosphere.rain", "atmosphere", "Rain in Sigil",
       "Now and then it rains in the streets. Drops splash on the stone, puddles form and mirror whoever walks past, and it dries up slowly.",
       Preview::Compare, "rain", Need::LightingData, "", Rec::Default,
       {{"atmosphere.rain_strength", "Strength", 0, 150, 5, "%"},
        {"atmosphere.rain_chance", "How often", 0, 100, 5, "%"},
        {"atmosphere.rain_sound", "Volume", 0, 100, 5, "%"}}, {},
       "A shower lasts 5 to 10 minutes. By default it rains about a sixth of the time. Walls and arches keep the floor under them dry, "
       "and it only rains in Sigil's streets, never indoors.\n"
       "\n"
       "In multiplayer the host's game decides when it rains, and everyone gets the same weather."},
      {"lighting.atmosphere", "atmosphere", "Distance fade",
       "Tall walls and far backdrops fade a little into the area's haze, so the scene gets some depth.",
       Preview::None, "", Need::LightingData, "", Rec::Default,
       {{"lighting.atmosphere_strength", "Strength", 0, 200, 5, "%"}}},

      // ---- effects and gore
      {"gore.enabled", "fx", "Blood and gore",
       "Hits spray what the creature is made of: blood, bone chips, sparks, embers. It stains the floor and lingers. "
       "Crits get a bigger spray.",
       Preview::Video, "blood", Need::None, "", Rec::Default,
       {{"gore.linger", "Stains last", 5, 300, 5, "s"}, {"gore.particle_scale", "Amount", 25, 400, 25, "%"}},
       {{"gore.crits", "Bigger spray on critical hits"}},
       "What comes out depends on what the creature is made of:\n"
       "- Flesh and leather bleed. Armour over a body gives blood and sparks.\n"
       "- Vhailor and constructs spark. Morte and skeletons throw bone dust and chips.\n"
       "- Stone gives grit, spirits wisps, shadows smoke, and Ignus embers."},
      {"gore.drips", "fx", "Bleeding",
       "Creatures below 75% health drip blood where they stand. The lower their health, the faster it drips.",
       Preview::Video, "bleeding", Need::None, "", Rec::Default, {}, {},
       "From half a drop to five drops a second, depending on how hurt the creature is. Each drop leaves a stain. "
       "Bone, metal and spirits don't bleed, so Morte stays clean."},
      {"deaths.gibs", "fx", "Gibs",
       "A melee blow that does far more damage than it needs to kill tears the body to pieces, as in Baldur's Gate II.",
       Preview::Video, "gibs", Need::None, "", Rec::Default, {}, {},
       "The blow has to leave the creature below -8 hit points, which is Baldur's Gate II's own rule. Missiles and magic don't count.\n"
       "- With Blood and gore on, the pieces trail blood and leave stains where they land.\n"
       "- Skeletons, golems and other hard bodies break apart instead.\n"
       "- It never happens to your party.\n"
       "- What is left lies there until the corpse goes.\n"
       "- The HD spell effects download also has the pieces in HD."},
      {"deaths.petrify", "fx", "Petrified creatures turn to stone",
       "They turn to gray stone, stand there for a few seconds, then crack and fall to rubble. The original game just drops them like any corpse.",
       Preview::Video, "petrify", Need::None, "", Rec::Default},
      {"deaths.elements", "fx", "Elemental deaths",
       "Whoever dies from cold, fire, lightning or acid shows it.",
       Preview::Video, "elemental_deaths", Need::None, "", Rec::Default, {}, {},
       "The element only has to deal the killing blow.\n"
       "- Cold: the body freezes where it stands and shatters. You can walk through it.\n"
       "- Fire: it burns black, with embers that die down.\n"
       "- Lightning: it chars, and twitches for a while on the ground.\n"
       "- Acid: it turns green as it falls, then rots away until nothing is left.\n"
       "Party members can be raised, so they only get the burns."},
      {"statusfx.enabled", "fx", "Status effect visuals",
       "Fear, stun, blindness, poison, silence and confusion get effects of their own instead of a colour pulse.",
       Preview::Video, "statusfx", Need::None, "", Rec::Default, {{"statusfx.size", "Size", 25, 300, 5, "%"}},
       {{"statusfx.fear", "Fear: a screaming skull over the head"},
        {"statusfx.stun", "Stun: stars circling the head"},
        {"statusfx.paralysis", "Paralysis: a yellow glow"},
        {"statusfx.blind", "Blindness: glints round the head"},
        {"statusfx.poison", "Poison: venom dripping from the chest"},
        {"statusfx.silence", "Silence: white sparks"},
        {"statusfx.confusion", "Confusion: rings and stars swirling over the head"},
        {"statusfx.resist", "Spell resisted: a mantle of blue panes"},
        {"statusfx.resist_sound", "Spell resisted: a sound"}},
       "Each status gets its own effect while it lasts. Turn off the ones you don't want.\n"
       "\n"
       "- Fear and horror: a violet skull screaming over the head.\n"
       "- Stun: a burst of lightning, then stars circling the head.\n"
       "- Paralysis: a yellow glow pulsing until it can move again.\n"
       "- Blindness: glints growing round the head.\n"
       "- Poison: venom dripping down from the chest.\n"
       "- Silence: white sparks spiralling into a burst.\n"
       "- Confusion: yellow rings swirling over the head with violet stars riding them, instead of the spell's "
       "pulsing glow.\n"
       "- Magic resistance: a mantle of blue panes when a spell is resisted.\n"
       "\n"
       "When Baldur's Gate II status effects is on, horror and confusion use that game's animations "
       "instead of the effects above.\n"
       "\n"
       "Other colour glows from timed spells show for a moment and stop, so nobody stays green for a minute."},
      {"statusfx.bg2", "fx", "Baldur's Gate II status effects",
       "Horror and confusion use Baldur's Gate II's own animations and sounds instead of PST Forever's.",
       Preview::Video, "statusfx_bg2", Need::None, "", Rec::Default, {}, {},
       "- Horror: a ring over the head while the fear lasts.\n"
       "- Confusion: a ring of birds over the head.\n"
       "- These are Baldur's Gate II's frame-by-frame animations, with the sounds from its effect files.\n"
       "- Stun, blindness, silence and paralysis keep PST Forever's effects; Baldur's Gate II has no animation of its own for them.\n"
       "- With HD spell effects on, the art is drawn from a 4x upscaled version."},
      {"statusfx.damage", "fx", "Damage hit effects",
       "Fire burns, cold leaves frost, lightning crawls over the body, acid runs down. They grow with the damage.",
       Preview::Video, "damage", Need::None, "", Rec::Default, {},
       {{"statusfx.damage_light", "Each hit lights the scene for a moment"},
        {"statusfx.distortion", "Heat shimmer and frost in the air"},
        {"statusfx.spell_distortion", "The same on the game's fire and cold spells"}},
       "- Fire: a burst of flame, fire on the body, embers and smoke.\n"
       "- Magic fire: a white-hot ball and golden flames.\n"
       "- Cold: chips of ice, frost dust and mist. Magic cold adds lumps of ice.\n"
       "- Electricity: arcs crawling over the body.\n"
       "- Acid: sticks to the chest and runs down.\n"
       "- Poison: a green cloud.\n"
       "\n"
       "Weapon hits and plain magic damage show nothing extra. Under 5 damage is small, 20 or more is the full "
       "thing. Every one is gone within two seconds.\n"
       "\n"
       "When Icewind Dale hit visuals is on, fire, cold, electricity and acid use that game's animations instead "
       "of the particles above."},
      {"statusfx.damage_iwd", "fx", "Icewind Dale hit visuals",
       "Fire, cold, electricity and acid hits play Icewind Dale: Enhanced Edition's animations and sounds. Off, "
       "they use PST Forever's own particles.",
       Preview::Video, "damage_iwd", Need::None, "", Rec::Default, {}, {},
       "- Fire, cold, electricity and acid: Icewind Dale's hit animation and hit sound. Magic fire and magic cold "
       "use the fire and cold animations.\n"
       "- Poison and stunning have no Icewind Dale hit art and keep PST Forever's particles.\n"
       "- Each hit still lights the scene when [lighting] and the light option under Damage hit effects are on.\n"
       "- The HD animations follow the HD spell effects switch."},
      {"cinematic.keep_ui", "fx", "Keep the HUD in big spells",
       "The interface stays on screen while big spells like Ax of Torment play.", Preview::Video, "big_spell", Need::None, "",
       Rec::Default, {}, {},
       "PST's big spells stop the world while they play and hide the interface. With this the action bar, portraits "
       "and turn panels stay on screen. You still can't click anything until the spell is over, same as the game."},
      {"cinematic.soft_flash", "fx", "Softer screen flashes",
       "Spell flashes go see-through instead of turning the whole screen white or blue.", Preview::None, "",
       Need::None, "", Rec::Default, {{"cinematic.flash_strength", "Strength", 0, 100, 5, "%"}}, {},
       "Ax of Torment flashes blue on every blow, Call Lightning white, Bladestorm and others their own colour. In the "
       "game each flash is a solid frame. Here it's drawn over the scene instead.\n"
       "\n"
       "- 100% = solid, like the game.\n"
       "- 40% = a clear flash you can see through (the default).\n"
       "- Lower = a light tint.\n"
       "\n"
       "The white-outs of Rune of Torment, Meteor Storm and Celestial Host become a white veil over the scene too."},
      {"cinematic.no_zoom", "fx", "No zoom in big spells",
       "Spells like Rune of Torment and Power Word Kill don't zoom the camera in. A few spells painted for the zoom "
       "still use it.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "Rune of Torment, Power Word Kill, Bladestorm, Desert Hell and others zoom in while they play. With this they "
       "don't, and the camera still follows them.\n"
       "\n"
       "Deathbolt, Stygian Ice Storm, Mechanus Cannon, Celestial Host and Abyssal Fury zoom either way: their pictures "
       "are painted for the zoomed view and look cut off without it."},

      // ---- motion
      {"smooth.interpolation", "motion", "Smooth movement",
       "Creatures and projectiles glide between steps instead of hopping.",
       Preview::Video, "smooth", Need::None, "", Rec::Default,
       {{"smooth.frame_rate", "Frame rate (0 = your display)", 0, 360, 10, "fps"}}, {},
       "The game moves a walker one step every other tick, about 15 times a second. With this, frames in between "
       "are drawn at your display's rate, so everything slides instead of hopping."},
      {"smooth.key_scroll", "motion", "Even keyboard scrolling",
       "The camera scrolls at one speed in every direction, diagonals too, at any frame rate.", Preview::None, "",
       Need::None, "", Rec::Default, {}, {},
       "In the game, up and down scroll slower than left and right, diagonals slower still, and left is faster than "
       "right. Some key combinations also get dropped. With this every direction is the same speed and every key "
       "you hold counts."},
      {"smooth.edge_scroll", "motion", "Even edge scrolling",
       "The same for scrolling with the mouse at the edge of the screen.", Preview::None, "", Need::None, "",
       Rec::Default, {}},
      {"smooth.lock_camera", "motion", "Steady lock camera",
       "The scroll-lock camera keeps the creature still on screen while the world glides past.", Preview::None, "",
       Need::None, "", Rec::Default, {}},
      {"smooth.portraits", "motion", "Smooth portrait faces",
       "The animated faces on the bottom bar run at 60 frames a second. Needs the HD portraits.", Preview::None, "",
       Need::HdPortraits, "", Rec::Default, {}},
      {"smooth.effects", "motion", "Smooth spell effects",
       "Spell effects move between their pictures at your full frame rate. Needs the HD effects.", Preview::None, "",
       Need::HdEffects, "", Rec::Default, {}},

      // ---- rolls and dialogue
      {"dialogue.rolls", "rolls", "Dialogue ability rolls",
       "A reply that's hidden only because an ability is too low shows up greyed out. Click it to roll a d20 for it.",
       Preview::Video, "dialogue_roll", Need::None, "check_success.wav|check_failed.wav", Rec::Default, {}, {},
       "Some replies only show up if the Nameless One's Strength, Dexterity, Constitution, Intelligence, Wisdom or "
       "Charisma is high enough. With this they show up anyway, greyed out, with the ability they need.\n"
       "\n"
       "# The roll\n"
       "- You roll a d20 and add (ability - 10) / 2.\n"
       "- The target is (needed - 10) x 2, and never below 10.\n"
       "- A natural 20 always wins, a natural 1 always loses.\n"
       "\n"
       "# What a win does\n"
       "The replies are checked again as if your ability were high enough, for that one line of dialogue. The "
       "dialogue goes on exactly as the game would have it with the higher stat.\n"
       "\n"
       "Replies hidden for other reasons (a quest not done, a choice you made) stay hidden. Sounds play with the "
       "result."},
      {"dialogue.show_text", "rolls", "Readable locked replies",
       "Greyed out replies show what they say. Off puts dots in place of the letters, so you only see the ability and "
       "how long the reply is.",
       Preview::None, "", Need::None, "", Rec::Default, {}},
      {"dialogue.one_per_stat", "rolls", "Same reply once per ability",
       "The game often has the same reply twice, for a low and a high ability. This shows one line for it. If you fail the "
       "roll, the ordinary reply comes back. Off lists both.",
       Preview::None, "", Need::None, "", Rec::Default, {}},
      {"dialogue.show_locked", "rolls", "Show locked replies without rolls",
       "With dialogue rolls off, replies you miss an ability for still show up greyed out, but you can't pick them. "
       "Off hides them, as in the original game.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "This only matters while Dialogue ability rolls is off. With rolls on, these replies always show, and you can "
       "roll for them."},
      {"locks.rolls", "rolls", "Lock rolls",
       "Picking or bashing a lock brings up the roll panel. A natural 20 always opens it, a 1 always fails.",
       Preview::Image, "lock_roll", Need::None, "check_success.wav|check_failed.wav", Rec::Default,
       {{"locks.retry_hours", "Try again after", 0, 48, 1, "h"}}, {},
       "When a party member reaches a locked door or chest to pick or bash it, the game pauses and the roll panel "
       "comes up.\n"
       "\n"
       "# Picking\n"
       "d20 + lockpicking / 5 + luck, against 10 + the lock's difficulty / 5.\n"
       "\n"
       "# Bashing\n"
       "d20 + (Strength - 10) / 2 + luck, against 12 + difficulty / 4. 18/xx Strength adds +1 to +3.\n"
       "\n"
       "A natural 20 always opens, a 1 always fails. After a failed roll that character can try the same lock again "
       "after the hours on the slider (a rest passes 8). Locks that need a key still need it."},
      {"rolls.die_3d", "rolls", "3D die",
       "The roll panel's d20 tumbles in real 3D and lands on the rolled number. Off uses a flat, pre-drawn die.",
       Preview::Video, "die3d", Need::None, "", Rec::Default, {}},

      // ---- party
      {"party.enabled", "party", "Bigger party",
       "Up to nine party members at once, with the record, inventory, spell and map screens to match.",
       Preview::Video, "party8", Need::None, "", Rec::Default, {{"party.size", "Party size", 6, 9, 1, ""}}, {},
       "The Nameless One and all seven companions can travel together: that is eight. Nine leaves one more place for a "
       "character you make yourself. Joining, leaving, scripts, saves and portraits all use the game's own code, just with room for nine.\n"
       "\n"
       "The portraits grow to match: the column on the left, or the classic bottom bar, where the buttons move "
       "apart to make room for eight, however many you have. A ninth member makes them a bit smaller.\n"
       "\n"
       "It works in multiplayer too: the host's party size counts for everyone, and everybody needs the same version "
       "of this mod."},
      {"party.formation8", "party", "Nine-place formations",
       "Every formation gets an eighth and a ninth place, so the last members walk in line instead of wandering behind.",
       Preview::Video, "formation8", Need::None, "", Rec::Default, {}, {},
       "The game's formations have seven places. Without this, members eight and nine keep whatever spot they were in "
       "and face any which way. With it, every formation has a proper place and facing for them, turned with the rest "
       "of the party."},
      {"party.player_series", "party", "Dialogues for the whole party",
       "Scenes that do something for each party member in turn (Mebbeth's heal, the wish scroll) include members 7 "
       "to 9.",
       Preview::None, "", Need::None, "", Rec::Default, {}},

      // ---- multiplayer
      {"mp.enabled", "mp", "Multiplayer (alpha test)",
       "Turns on the game's own multiplayer, with the fixes a joining player needs. Expect rough edges.", Preview::None, "",
       Need::None, "", Rec::Optional, {}, {},
       "One player hosts a new or saved game, the others join over a direct connection and take over companions. "
       "Turn-based fights and dice rolls are shared.\n"
       "\n"
       "This is an alpha test:\n"
       "- Only two players have been tested together so far. The game has room for six.\n"
       "- Everybody needs the same version of this mod.\n"
       "- The host's settings decide the rules for everyone.\n"
       "- Things will still break. Save often, and keep your single player saves apart.\n"
       "\n"
       "The menus, lobby and crash fixes started out as PSTEE-PassCoop by prwockle. Applies the next time the game "
       "starts."},
      {"mp.character_maker", "mp", "Character maker",
       "Adds a New character button to the game's options screen, for a character of your own in the party.", Preview::None,
       "", Need::None, "", Rec::Default, {}, {},
       "Pick a class, roll the abilities, choose skills and spells, then a look, a voice and a name. The character joins "
       "the party at level 3.\n"
       "\n"
       "It works without other players too, but it's part of the multiplayer test, so that has to be on. Applies the next "
       "time the game starts."},

      // ---- voice and sound
      {"voice.examine", "audio", "Examine voice-over",
       "Click an info point in the world and its text is read aloud.", Preview::None, "",
       Need::Voice, "", Rec::Default, {}},
      {"voice.cut", "audio", "Cut old lines off",
       "A new line or a new dialogue stops the one still playing, so voices don't talk over each other.",
       Preview::None, "", Need::None, "", Rec::Default, {}},
      {"voice.speed", "audio", "Faster voices",
       "Speeds up spoken lines without making them sound high-pitched. Dialogue, examine lines, biographies and everything "
       "else that's read aloud all count.",
       Preview::None, "", Need::None, "", Rec::Optional, {{"voice.speed", "Speed", 100, 200, 5, "%"}}, {},
       "# Speed\n"
       "100% is how the lines were recorded. At 150% a line of six seconds takes four.\n"
       "\n"
       "- It counts from the next line on. The line that's playing keeps its speed.\n"
       "- Quests, the journal, the bestiary, items, spells and the read-aloud panel speed up too.\n"
       "- Battle cries, your companions' short answers when you select them, videos, music and other sounds keep their "
       "speed."},
      {"voice.quests", "audio", "Read quests aloud", "The Nameless One reads the quest entry you pick.", Preview::None,
       "", Need::Voice, "", Rec::Default, {}},
      {"voice.journal", "audio", "Read the journal aloud",
       "A speaker icon next to each journal entry. Click it and the Nameless One reads it.", Preview::None, "",
       Need::Voice, "", Rec::Default, {}},
      {"voice.bestiary", "audio", "Read the bestiary aloud", "A narrator reads the creature or companion you pick.",
       Preview::None, "", Need::Voice, "", Rec::Default, {}},
      {"voice.items", "audio", "Read item descriptions", "The narrator reads the description, not the numbers.",
       Preview::None, "", Need::Voice, "", Rec::Default, {}},
      {"voice.spells", "audio", "Read spell descriptions", "The same for spells and abilities.", Preview::None, "",
       Need::Voice, "", Rec::Default, {}},
      {"voice.biography", "audio", "Read biographies", "Each character reads their own on the character screen.",
       Preview::None, "", Need::Voice, "", Rec::Default, {}},
      {"voice.narration", "audio", "Read-aloud panel",
       "A few seconds after a new journal or bestiary entry, a small panel shows it and reads it out. It waits out "
       "fights, dialogues and menus.",
       Preview::Image, "narration", Need::Voice, "", Rec::Default,
       {{"voice.narration_delay_ms", "Wait before reading", 0, 10000, 250, "ms"}},
       {{"voice.narration_journal", "New journal entries"}, {"voice.narration_bestiary", "New bestiary entries"}},
       "The panel shows the entry's title, picture and text while it's read.\n"
       "\n"
       "- Pause it, skip to the next entry or close it.\n"
       "- Drag it wherever you like. It remembers the spot.\n"
       "- More entries wait in line (+1, +2).\n"
       "- It holds during dialogues, fights, area changes and menu screens, then picks up where it stopped."},
      // ---- sound
      {"sound.surround", "sound", "Directional sound",
       "Sounds come from where they happen, on stereo, headphones or surround speakers. On its own the game "
       "uses only the two front speakers of a 5.1 setup.",
       Preview::None, "", Need::None, "", Rec::Default,
       {{"sound.speakers", "Speakers", 0, 6, 1, ""}, {"sound.surround_depth", "Sound behind you", 0, 100, 5, "%"}}, {},
       "# Speakers\n"
       "- Auto uses what your system says you have. Start with that.\n"
       "- Headphones gives you surround sound through two ears.\n"
       "- 4.0, 5.1, 6.1 and 7.1 are surround speakers. Set them up in your system's sound settings first. If the device is "
       "set to stereo there, it stays stereo, and the game's message log tells you.\n"
       "\n"
       "# Sound behind you\n"
       "At 0% everything plays in front of you. The higher it is, the more of the lower part of the screen moves behind "
       "you. On plain stereo it makes little difference.\n"
       "\n"
       "Music and menu sounds stay in front. Turning directional sound on or off takes effect the next time the game "
       "starts, the other two at once."},
      {"sound.screen_distance", "sound", "Hear what you see",
       "How loud a sound is depends on how far it is from the middle of the screen, zoomed in or out. In the original "
       "game the edges can go silent when you zoom out.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "The original game measures distance on the map, with fixed numbers made for small screens.\n"
       "\n"
       "- Everything in the picture can be heard. Past the edges it fades out.\n"
       "- A fight in the corner of a big screen is as loud as one in the corner of a small screen."},
      {"sound.wall_muffle", "sound", "Muffled by walls",
       "A sound behind a wall or a closed door is dull and quieter. It clears up once someone in your party can see "
       "the spot it comes from.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "It uses the game's own line of sight, the one spells use.\n"
       "\n"
       "Background sounds placed on the map, like fires, machines and crowds, are left as they are."},
      {"sound.room_echo", "sound", "Room echo",
       "Sounds echo the way the area calls for: a little in small rooms, longer in halls and dungeons, not at all "
       "outside.",
       Preview::None, "", Need::None, "", Rec::Default, {{"sound.room_echo", "Echo", 0, 200, 10, "%"}}, {},
       "The original game's files say what kind of room each area is. The Enhanced Edition ignores that, and this "
       "brings it back.\n"
       "\n"
       "Steps, hits, spells and creatures echo. Dialogue voices, menus and music don't."},
      {"sound.duck", "sound", "Quieter music under voices",
       "While someone speaks, the music and background sounds go down, and they come back a moment after the line ends. "
       "Dialogue, examine lines and the journal, bestiary and biography readings all count.",
       Preview::None, "", Need::None, "", Rec::Default, {{"sound.duck", "Lower by", 0, 100, 5, "%"}}, {},
       "# Lower by\n"
       "At 60% the music and background sounds play at 40% of their volume while a voice is heard. 0% turns it off.\n"
       "\n"
       "- It goes down quickly when a line starts and comes back slowly, so the short pauses in a dialogue don't make "
       "the music jump.\n"
       "- Your volume sliders still count: move one while a voice plays and it takes effect.\n"
       "- Menu sounds, dice rolls and your companions' short answers are left as they are."},
      {"sound.cast_chants", "sound", "Spell chants",
       "Enemies and other creatures chant while they cast a spell, using Baldur's Gate II's casting voices. The chant "
       "stops when the spell goes off or gets interrupted.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "Each spell gets the chant of its school, the way Baldur's Gate II picks them. Spells that exist in both "
       "games use Baldur's Gate II's choice (all the cure spells chant necromancy there), the rest go by the "
       "school of their casting glow.\n"
       "\n"
       "- Only male and female casters chant. Spellcasting cranium rats, Many-as-One and anything else that's "
       "neither stay quiet.\n"
       "- Quick spells get the short background chant, slow ones the voiced one.\n"
       "- Script effects and innate tricks like Morte's taunts have no chant.\n"
       "- The Nameless One and his companions never chant, in your party or not.\n"
       "- Anyone who already has their own casting lines, like Ravel or Trias, keeps them instead."},
      {"sound.container_sounds", "sound", "Container sounds",
       "Opening and closing a chest, bag, barrel or other container plays a sound, using Baldur's Gate II's. The "
       "original game is silent there.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "Each kind of container gets its own sound, the way Baldur's Gate II picks them.\n"
       "\n"
       "- Bags, chests, drawers, crates, barrels and spellbooks also play a sound when you close them.\n"
       "- Piles on the ground, tables, shelves, altars and corpses only play one when you open them.\n"
       "- Takes effect the next time the game starts."},
      {"sound.needle_sound", "sound", "Needle and Thread sound",
       "You hear needle and thread at work when someone uses the Needle and Thread. The original game is silent there.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "Anyone who uses one makes the sound, enemies too. If you use it from the inventory, you hear it when you close that.\n"
       "\n"
       "- If another mod has changed the Needle and Thread, its version stays and there is no sound.\n"
       "- Takes effect the next time the game starts."},
      {"sound.footsteps", "sound", "Footsteps",
       "You hear people walk and run, and it sounds different on stone, wood, dirt, grass and water. The original game "
       "is silent there.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "The game can play footsteps by itself, it only came without the sounds. These are the ones from Icewind Dale.\n"
       "- Chain and plate armor clink with every step.\n"
       "- Whoever floats, flies or crawls makes none, such as Morte and Ignus.\n"
       "- Takes effect the next time the game starts."},
      {"lua:Game Options/Disable Foot Steps During Combat", "sound", "Disable footsteps in combat",
       "The game goes silent on footsteps as soon as a fight starts. Turn this off to hear them in fights too.",
       Preview::None, "", Need::None, "", Rec::NotRecommended, {}, {},
       "One of the engine's own options that the game's options screen doesn't show. It's on unless you change it, and it's "
       "saved in Baldur.lua.\n"
       "\n"
       "- Off: you hear footsteps all the time, in turn-based and real-time fights.\n"
       "- On: nobody makes a footstep sound until the fight is over.\n"
       "- Changing it here takes effect at once. In the options window, close the game first: it rewrites "
       "Baldur.lua when it exits."},
      {"sound.wear_off", "sound", "Sound when an effect wears off",
       "You hear it when a buff or debuff ends on anyone in your party or in the fight.",
       Preview::None, "", Need::None, "buff_wear_off.wav", Rec::Default, {}, {},
       "It plays for good and bad effects alike: Blessing, Armor, Curse, blindness, poison, paralysis and so on.\n"
       "\n"
       "- When several effects end at the same moment, you hear it once.\n"
       "- It stays quiet when a creature dies with effects still on it."},
      {"sound.paralyze", "sound", "Paralysis sound",
       "You hear it when someone gets paralyzed, friend or enemy.",
       Preview::None, "", Need::None, "paralyze.wav", Rec::Default, {}, {},
       "It doesn't matter what did it: a spell, a ghoul's touch, a trap or a script.\n"
       "\n"
       "- It plays once when the paralysis starts, not again while it lasts.\n"
       "- When several creatures are paralyzed at the same moment, you hear it once."},
      {"sound.max_voices", "sound", "Sounds at once",
       "How many sounds can play together. The game allows 12 (8 after world map travel), so big fights lose "
       "footsteps and hits.",
       Preview::None, "", Need::None, "", Rec::Default, {{"sound.max_voices", "Sounds", 0, 240, 4, ""}}, {},
       "When the game runs out of sound slots, a new sound only plays if it's more important than one already "
       "playing. In a big fight that means missing swings and footsteps.\n"
       "\n"
       "64 is plenty. 0 keeps the game's own limit. Takes effect the next time the game starts."},
      {"sound.same_sound_once", "sound", "No stacked sounds",
       "Only a few copies of the same sound play together, 3 unless you change it. When one more starts, the oldest is "
       "cut. A blessing on the whole party or a fire spell on a crowd no longer plays the same sound ten times over "
       "itself.",
       Preview::None, "", Need::None, "", Rec::Default,
       {{"sound.same_sound_copies", "Copies of one sound", 1, 3, 1, ""}}, {},
       "This only looks at the exact same sound file.\n"
       "- Different sounds still play together, up to the \"Sounds at once\" limit.\n"
       "- Looping background sounds, like two fires in one room, are left alone."},

      // ---- game and controls
      {"action:wasd", "game", "WASD camera keys",
       "W A S D scroll the camera. The keys that were on those letters move: Mage Spells to B, Character Stats to R, "
       "Attack to F, Always Run to Z. Everything else stays put.",
       Preview::None, "", Need::None, "", Rec::Recommended, {}},
      {"lua:Program Options/Disable Cosmetic Attacks", "game", "Disable cosmetic attacks",
       "Between real attacks, fighters play extra swings that roll nothing and deal nothing. With turn-based combat "
       "every swing you see should be one roll, so this keeps fights readable.",
       Preview::None, "", Need::None, "", Rec::Recommended, {}},
      {"lua:Game Options/Always Run", "game", "Always run",
       "Characters run instead of walk. Hold the toggle key (Z with the WASD keys) to flip it.", Preview::None, "",
       Need::None, "", Rec::Recommended, {}},
      {"lua:Game Options/Allow Spacebar In Dialog", "game", "Space bar in conversations",
       "Space works like the Continue button while someone's talking, so you can get through long conversations "
       "without the mouse.",
       Preview::None, "", Need::None, "", Rec::Optional, {}, {},
       "One of the engine's own options that the game's options screen doesn't show. It's saved in Baldur.lua.\n"
       "\n"
       "- Space moves the conversation on when there's only Continue to click.\n"
       "- Changing it here takes effect at once. In the options window, close the game first: it rewrites "
       "Baldur.lua when it exits."},
      {"menu.reveal_button", "game", "Reveal details button",
       "A small magnifier above the right end of the bottom bar. Click it and containers, doors and items stay lit up "
       "as if you were holding Tab. Click again to turn it off.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "It's the button from the game's tablet interface, so you don't have to keep Tab held down.\n"
       "\n"
       "- Works in and out of fights, turn-based or not.\n"
       "- Not shown with the tablet interface's own bar, which has it already."},
      {"menu.bio_picture", "game", "Picture beside the biography",
       "Open a character's Biography on the character screen and their bestiary picture sits beside the text, in "
       "a framed plate.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "- The picture is the one the journal's bestiary shows for them, so it changes when theirs does."},
      {"menu.level_up_corner", "game", "Level-up icon on the portrait",
       "The small icon that shows when someone can level up moves from the health bar to the top right corner of their "
       "portrait, where it's easier to spot.",
       Preview::None, "", Need::None, "", Rec::Optional, {}, {},
       "- Works with the portraits on the left and with the bottom bar, for every party member.\n"
       "- If you use Argent77's Level-Up Icon Tweaks, the icon stays where that mod puts it and you don't need this."},
      {"menu.save_search", "game", "Search and sort your saves",
       "A box above the list on the Load and Save screens finds a save by its name or its area as you type, capitals or "
       "not. A switch beside it shows the saves in the game's order, A to Z or newest first.",
       Preview::None, "", Need::None, "", Rec::Default, {},
       {{"menu.save_scroll", "Open the list where you left it"}},
       "- Type several words and only the saves that have all of them show.\n"
       "- Each screen remembers its last search and order, also after you quit the game.\n"
       "- The slot for a new save always stays on the Save screen."},
      {"menu.wait_instead", "game", "Wait when you can't rest",
       "When it's too dangerous to rest, or resting isn't allowed, the game still tells you why. Now you can also wait there "
       "for 1 to 4 hours.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "- Time passes, but nobody rests. You get no spells back, and nobody heals unless they regenerate, like the "
       "Nameless One does.\n"
       "- Spells and effects that run out in that time are gone.\n"
       "- You can't wait during a fight.\n"
       "- In multiplayer it's not offered to players the host hasn't allowed to rest."},
      {"locks.container_colors", "game", "Empty containers: grey and an 'Empty' hint",
        "Chests, shelves and other containers with nothing left in them get a darker grey outline, and pointing at "
        "one says so with 'Empty' next to the mouse. Ones that still hold something keep the game's own highlight "
        "tint on their items, so you can see what's worth a look.",
        Preview::None, "", Need::None, "", Rec::Default, {}, {},
        "- Works when you point at a container, hold Tab or use the Reveal details button.\n"
        "- The green outline you get with the thieving cursor stays as it is.\n"
        "- Trapped containers you've spotted still get their red outline too."},
      {"menu.title", "game", "Main menu title",
       "The title on the main menu says Torment Forever.", Preview::Image, "menu_title", Need::None, "", Rec::Default,
       {}},
      {"menu.ingame_options", "game", "Options inside the game",
       "A Planescape: Torment Forever button on the game's options screen and in the main menu's Options list. It opens a panel where "
       "you can switch features and change their numbers while you play.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "# Where\n"
       "- In a game: Esc (or the options button), then Planescape: Torment Forever at the bottom right.\n"
       "- At the main menu: Options, then Planescape: Torment Forever.\n"
       "\n"
       "# What applies when\n"
       "Most changes take effect at once. Ones marked with * need a restart of the game, because they decide what "
       "the mod hooks into while the game starts. The panel tells you when a restart is waiting.\n"
       "\n"
       "Everything is saved to pst_forever.ini, the same file this window edits. The Advanced rows are only here, "
       "in this window."},
      {"text.world_size", "game", "World text the size of the interface text",
       "The text you get when you click a \"?\" spot is smaller than the dialogue and journal text. This makes it the same "
       "size, so the Font Size slider works for both.",
       Preview::None, "", Need::None, "", Rec::Default, {}, {},
       "It also counts for script messages, the pause notice and other text floating over the world."},
  };
  return k;
}

// Every ini key without a card. Label = a short name; simple = what it does and why it is set that way.
const std::vector<RowInfo>& RawRowInfos() {
  static const std::vector<RowInfo> k = {
      // combat
      {"tbc.end_turn_key", "End turn key",
       "The key that ends your turn, as a Windows key code. 0x23 is End. Change it if End is awkward on your "
       "keyboard."},
      {"tbc.mode_key", "Turn-based / real time key",
       "The key that switches fights between turn-based and real time with pause, as a Windows key code. 0x24 is "
       "Home, 0 means no key (the button on top of the bar still works)."},
      {"tbc.round_effects", "Effects tick per turn",
       "Buffs, debuffs and damage over time move on one round at the start of their owner's turn. Leave it on: "
       "without it, durations run on the clock while everyone waits, and a 5-round buff can be gone before you use "
       "it."},
      {"tbc.round_seconds", "Seconds per round",
       "How much game time one round is. 5 is the game's own round. Leave it."},
      {"tbc.run", "Everyone runs in a fight",
       "Fights go faster when nobody strolls. Movement in feet is the same either way."},
      {"tbc.run_scale", "Run speed for walkers",
       "How fast creatures without a run animation move when everyone runs. 11 matches the others."},
      {"tbc.hover_engine_hits", "Hit chance from the real roll",
       "The % to hit next to the cursor comes from the game's own attack roll, so armour against your weapon type, "
       "luck and range all count. Leave it on, the other way is a rough guess from THAC0 and AC."},
      {"tbc.click_through", "Click through text over the world",
       "Health bars, damage numbers and other text don't block your clicks, so you can still pick the creature "
       "under them."},
      {"tbc.combat_sight", "See everyone in the fight",
       "Foes out of your party's view stay visible until the fight ends, so you can see who you're waiting for."},
      {"tbc.sight_radius", "Fog lifted round each foe",
       "In pixels. 448 is how far a party member sees."},
      {"tbc.attack_ends_turn", "Acting ends the turn",
       "Once your attack, spell, ability or item is over, the turn ends by itself if walking away would provoke an attack of "
       "opportunity. If no foe could hit you for it, say because you just killed the only one near, you keep your movement "
       "and end the turn yourself. Turn it off to always do that. Run and Withdraw never end it."},
      {"tbc.quick_attacks", "Attacks start at once",
       "In real time a slow weapon waits longer before each swing. In turns that is just waiting, so everyone swings as "
       "soon as they're in reach. Hit chance, damage and attacks per round stay the same."},
      {"tbc.select_voice", "Voice line at turn start",
       "A party member says their selection line when their turn starts, like when you click their portrait."},
      {"tbc.no_bored", "No bored lines in fights",
       "Stops \"I'm bored\" lines while everyone waits for their turn, which would otherwise happen a lot."},
      {"tbc.mop_shots", "Missile of Patience shots",
       "How many shots the hovering Missile of Patience gets in a fight. The turn waits while it hovers. 0 = "
       "unlimited until it runs out, like real time, which can stall a turn."},
      {"tbc.path_glow", "Glowing move line",
       "The move preview on your turn is drawn as light on the floor, under the creatures. Off draws plain lines on "
       "top of everything."},
      {"tbc.too_far", "\"Too far!\" warning",
       "Aim at someone you can't reach with the feet you have left and the line turns red with \"Too far!\", and the "
       "click costs nothing. Without it the order just waits, because the game won't walk you past your budget."},
      {"tbc.turn_lock", "No orders out of turn",
       "Someone who is scared, confused, stunned or otherwise out of your control shows no hotbar, no End Turn and no move "
       "line. They do their thing and the turn ends by itself. End Turn and new orders also wait until an attack or spell "
       "is completely over. Off, you can end a turn while missiles are still flying."},
      {"tbc.battle_music", "Keep the battle music going",
       "The battle theme plays for the whole fight instead of dropping out between turns."},
      {"tbc.no_push", "No pushing in fights",
       "Walkers never push someone in the fight aside. Turns stand still, so pushing would make people run in "
       "place."},
      {"tbc.smart_paths", "Walk around people",
       "A path through creatures that won't step aside goes round them instead. Without it walkers can wiggle on "
       "the spot."},
      {"tbc.attack_spots", "Pick good attack spots",
       "Someone who has to go around the crowd takes the closest spot they can hit from, avoids opportunity attacks if "
       "they can, and stops once they're in reach. Archers keep their distance. Without it they walk right up to the "
       "target."},
      {"tbc.rat_pass", "Cranium rats climb over each other",
       "In turn-based fights a pack of cranium rats isn't stuck behind its own front row. They never stop on top of "
       "each other, and nobody else can walk through anyone."},
      {"tbc.keep_queue", "Keep script queues",
       "What a creature's script planned after its turn ended (a spell, a variable it sets) runs on its next turn. "
       "Leave it on: dropping it can break scripted fights."},
      {"tbc.instant_free", "Instant actions are free",
       "Script actions that take no time in real time (messages, rewards, doors, a puff of smoke) don't use up a "
       "creature's turn. Leave it on so scripted foes still attack."},
      {"tbc.stranded_end", "End turns out of movement",
       "A creature out of feet that still wants to walk ends its turn after a moment, instead of standing there "
       "for about 12 seconds."},
      {"tbc.neutral_stands", "Neutrals stand",
       "A neutral pulled into a fight whose script does nothing just stands, like in real time, instead of "
       "attacking you."},
      {"tbc.nudge_sees", "Idle foes skip the invisible",
       "A foe whose script does nothing is sent at the nearest party member it can actually see, so invisibility "
       "still protects you."},
      {"tbc.ice_knife", "Missed Ice Knives lie for one round",
       "An Ice Knife that misses stays on the ground for 5 seconds, or until its caster's next turn in a turn-based "
       "fight. Anyone who comes near sets it off, your side too. Off uses the game's own time, 3 seconds per caster level."},
      {"tbc.ai_missiles", "Foes throw all their missiles",
       "Ice Knife, Force Missiles and Elemental Strike have more missiles at higher levels, but in the original game foes "
       "only ever throw the first one. With this on they throw them all on their turn, so casters like Hezobol hit harder. "
       "Turn-based fights only."},
      {"tbc.handback_attack", "Foes keep fighting in real time",
       "When you switch to real time mid-fight, foes with nothing to do attack the nearest party member they can see, "
       "so they don't just stand there."},
      {"tbc.inventory_items", "Inventory potions use your action",
       "In a turn-based fight, drinking a potion from the inventory uses that character's action, and only the "
       "character whose turn it is can do it."},
      {"tbc.start_sees", "Fights start on sight",
       "A foe starts a fight only if your party can see it. Leave it on, otherwise guards behind a closed door can "
       "start a fight."},
      {"tbc.cutscene_handback", "Cutscenes end fights",
       "A cutscene ends a running fight and no fight starts until it's over. Cutscenes move creatures around and "
       "need real time."},
      {"tbc.script_timers", "Script timers per round",
       "Creature script timers run one round per round, like effects. Off, a 30-second timer lasts about twice as "
       "many rounds."},
      {"tbc.stalemate_rounds", "End stuck fights after",
       "Rounds in which nobody walks, swings, casts or gets hurt before a fight ends on its own (a foe behind a "
       "wall). 0 = never."},
      {"tbc.auto_party", "Party plays itself",
       "In turn-based fights your party plays its own turns and tries to play them well. It picks targets, casts, "
       "heals, trips and uses the quick slots. You just watch. You can turn it off at any time."},
      // HD
      {"hires.cache_mb", "Memory for HD art (0 = Auto)",
       "How much memory HD creatures and effects can use, in MB. Leave it at 0 and the mod picks a size from your free "
       "RAM and graphics memory each time the game starts. A number you type is used as is. Too big a number on a 16 GB "
       "PC or one with integrated graphics can make the game close by itself."},
      {"hires.preload_area", "Preload the area",
       "Loads every creature on the map in the background when you arrive, so nothing loads from disk mid-fight. "
       "Leave it on unless you're short on memory."},
      {"hires.preload_effects", "Preload spell effects",
       "Loads every HD effect and area animation in the background after you enter the game, about 3.7 GB. It "
       "stops when the HD memory is 85% full, so it stays inside what Auto picked."},
      {"hires.preload_pages", "Preload area pictures",
       "Reads an area's HD pictures from disk in the background when you arrive, so the map doesn't stutter the first "
       "time you open it there."},
      // motion
      {"smooth.screen_effects", "Screen shakes at normal length",
       "Screen shakes, Deathbolt's lightning and menu fades last as long as they do at 30 fps. The game counts them "
       "in frames, so at 120 fps they'd be over four times too fast."},
      // lighting
      {"lighting.creature_shadows", "Shadows on other creatures",
       "Shadows fall across creatures standing in them, not just the floor. Leave it off: in a crowd it looks "
       "glitchy."},
      {"lighting.baked_lights", "Area lights",
       "The fires, magic and light pools placed in each area. They're most of the lighting, leave them on."},
      {"lighting.night_light_gain", "Lights at night", "How much stronger lights are at night, in percent."},
      {"lighting.dusk_warmth", "Dusk warmth", "How warm the light gets at dusk and dawn, in percent."},
      {"lighting.lightmap_night", "Painted light pools at night",
       "How much the area's painted pools of light glow at night, in percent."},
      {"lighting.night_tint_luma", "Full night point",
       "Where the game's night tint counts as full night. Leave it unless nights look off."},
      {"lighting.height_map", "Walls block light",
       "Uses the area's height map so light climbs walls and stops behind them. Without it light goes through "
       "walls."},
      {"lighting.occlusion", "Light blocking", "Whether walls cast light shadows at all. Leave it on."},
      {"lighting.occlusion_steps", "Light blocking quality",
       "Steps per light ray, 4 to 32. Lower is faster, higher catches thin walls."},
      {"lighting.area_normals", "Surface shape", "Light picks out the shape of walls and floors."},
      {"lighting.normal_strength", "Surface shape strength", "0 to 100. How strongly the shape shows."},
      {"lighting.key_light", "Area light colour", "Tints the ambient light with the area's own main light colour."},
      {"lighting.max_light", "Brightest light", "Cap on how bright a pixel can get, in percent."},
      {"lighting.highlight_keep", "Keep highlights",
       "How much of very bright pixels skips the darkening, so painted highlights don't go dull."},
      {"lighting.emissive", "Glowing effects keep their brightness",
       "Fires and spells aren't darkened at night or in shade. Leave it on."},
      {"lighting.emissive_keep", "Glow brightness", "How much of their own brightness glowing effects keep, in percent."},
      {"lighting.bloom_threshold", "Bloom threshold", "How bright something must be before it blooms."},
      {"lighting.fx_light_saturation", "Spell light colour",
       "How strongly spell lights show their colour. White-hot cores look pale at 100."},
      {"lighting.fx_budget", "Spell lights at once", "Most spell lights per frame. Lower it if big fights slow down."},
      {"lighting.fx_soften", "Soft spell edges",
       "Effects drawn as solid paint use a screen blend, so their dark parts let the scene through and they read "
       "as light."},
      {"lighting.untinted_fx", "Spells keep their colour at night",
       "Spell effects the game draws untinted stay that way. Off, spells turn blue at night."},
      {"lighting.self_lit", "Ignus glows at night", "Ignus keeps his daytime brightness at night, since he's on fire. So do fire elementals from other mods. "
       "It goes out when they're down."},
      {"lighting.fx_boost", "Glow boost", "How far glowing pixels shine past their own colour, in percent."},
      {"lighting.fx_fringe", "Glow fringe", "Colour fringe of the glow halo, in pixels. 0 = off."},
      {"lighting.bloom_passes", "Bloom width", "1 = a tight halo, 3 = a wide soft one."},
      {"lighting.hand_lights", "Creature lights", "Lights carried by certain creatures and effects, like Ignus."},
      {"lighting.hand_light_gain", "Creature light strength", "In percent."},
      {"lighting.buff_lights", "Buff lights",
       "A creature glowing from a buff carries a light of that colour."},
      {"lighting.buff_light_gain", "Buff light strength", "In percent."},
      {"lighting.weapon_glow_gain", "Magic weapon glow",
       "Glowing weapons (Annah's daggers) give off a small light. Percent of the buff light strength, 0 = none."},
      {"lighting.weapon_glow_radius", "Magic weapon glow size", "In pixels."},
      {"lighting.sprite_lighting", "Light on creatures",
       "Creatures are lit by the lights near them and get shape from depth maps. Leave it on."},
      {"lighting.sprite_normal_strength", "Creature shape strength", "How much depth shows on lit creatures."},
      {"lighting.sprite_light_gain", "Light on creatures strength", "In percent."},
      {"lighting.sprite_occlusion", "Creatures block light", "Creatures block torches and spell lights behind them."},
      {"lighting.wall_block", "Walls block creature light",
       "Ignus or a glowing creature behind a wall or under an arch does not light the side of it you see."},
      {"lighting.key_shadow_blur", "Shadow softness",
       "0 = a hard pixel edge. 100 = soft, sharper at the feet than at the head."},
      {"lighting.shadow_feet", "Shadows start at the feet", "Shadows follow each foot instead of hanging from one point."},
      {"lighting.shadow_fall", "Shadows when falling", "The shadow slides under the body when someone falls, and back when they get up."},
      {"lighting.shadow_jump", "Shadows when leaping", "The shadow stays on the floor when someone jumps, like Annah's flip."},
      {"lighting.shadow_burning", "Ignus casts a shadow", "From his body inside the flames. The same for fire elementals from other mods."},
      {"lighting.shadow_burning_strength", "Ignus' shadow darkness",
       "Against the light of his own fire. 0 = washed out, 100 = black."},
      {"lighting.shadow_fill", "Lights fill shadows",
       "Torches and spells light up the inside of a shadow instead of being darkened by it."},
      {"lighting.sprite_shadow_strength", "Torch shadow darkness", "100 = fully blocked."},
      {"lighting.contact_shadows", "Contact shadows", "A soft dark patch at the feet of creatures that have no proper shadow."},
      {"lighting.contact_shadow_strength", "Contact shadow darkness", "In percent."},
      {"lighting.contact_shadow_size", "Contact shadow size", "Radius in pixels."},
      {"lighting.contact_shadow_flat", "Contact shadow shape", "Height as a percent of width."},
      {"lighting.bam_shadows", "Old blob shadows",
       "The round blobs baked into the creature art. Off by default: the new shadows replace them."},
      {"lighting.sprite_ao", "Creatures in corners",
       "A creature under an arch or in a corner loses this much of its ambient light, in percent. 0 = off."},
      {"lighting.painted_glow", "Painted lamps glow", "Lamps and braziers painted in the background art glow like real ones."},
      {"lighting.painted_glow_gain", "Painted glow strength", "In percent."},
      {"lighting.painted_glow_size", "Painted glow size", "The glowing core as a percent of the light's radius."},
      {"lighting.area_lights", "Hand-placed lights", "Extra lights placed by hand where the generated data missed one."},
      {"lighting.light_budget", "Area lights at once", "Most area lights drawn per frame. Lower it if a big area slows down."},
      {"lighting.debug", "Debug view", "Shows the lighting's inner buffers. 0 = normal picture. For development only."},
      // audio
      {"sound.listen_guard", "Map screen crash fix",
       "Stops a crash in the game itself: with the map open it could read past the end of the area's fog of war. "
       "Leave it on."},
      // effects
      {"gore.custom_blood", "New hit effects",
       "Off keeps the game's own blood animations while gore stays on. Only useful for comparing."},
      {"gore.max_particles", "Particle limit", "Most blood and debris particles at once. Lower it if big fights slow down."},
      {"statusfx.glow_seconds", "Colour glows last",
       "Seconds the colour glow of a timed spell stays on a creature. 0 = as long as the game draws it, which can "
       "be a minute."},
      {"statusfx.repeat", "Repeat every",
       "Blindness, poison and silence play their effect again every this many seconds while they last. 0 = once."},
      {"cinematic.fit_zoom", "Fit zoomed spells to the screen",
       "Spells that zoom in fill a wide screen instead of leaving black bars, and the camera goes back to your zoom "
       "after."},
      {"cinematic.tint_end", "Spell tints always fade",
       "Fixes an Infernal Orb at night leaving the screen orange for good."},
      {"cinematic.floor_light", "Light spot under missiles",
       "The grey spot on the floor under Magic Missile and a few others. 2 = none (the default, the spell lights "
       "look better), 1 = the missile's colour, 0 = the game's grey."},
      // the menus
      {"menu.start_choice", "Show the start choice again",
       "The first time the game starts with this mod, a small window asks how you want to play: Vanilla with enhanced "
       "graphics or Recommended, and whether you want the bigger party. It shows only once. Turn this on to see it "
       "again the next time the game starts."},
      // text
      {"text.language", "Language of this mod's texts",
       "auto follows the game's own language when a translation for it is installed (pst_forever\\lang). A code such "
       "as de_DE or fr_FR picks one by hand. English is built in. Applies the next time the game or this window "
       "starts."},
      // dev
      {"dev.lua", "Lua probes",
       "Adds PSTF_* functions to the game's console for testing. They only read, so it's harmless."},
      {"dev.autoload", "Load a save at start", "Skips the start screen and loads the last save. For testing."},
      {"dev.autorun", "Lua file to run", "Runs this Lua file once the world is up. For testing."},
      {"dev.starting_gear", "Weapons for new characters",
       "A character from the character maker starts with one of each weapon its class can use. For testing: normally "
       "they start with nothing. Applies the next time the game starts."},
  };
  return k;
}

// The key part for an id: lower case, anything but letters, digits, '_', '.', '-' as '_'
// ("lua:Game Options/Allow Spacebar In Dialog" -> "lua_game_options_allow_spacebar_in_dialog").
std::string KeyPart(std::string_view id) {
  std::string k;
  for (char c : id) {
    const unsigned char u = static_cast<unsigned char>(c);
    k += (std::isalnum(u) || c == '_' || c == '.' || c == '-') ? static_cast<char>(std::tolower(u)) : '_';
  }
  return k;
}

std::string UnitKey(std::string_view unit) {
  for (char c : unit)
    if (!std::isalpha(static_cast<unsigned char>(c))) return "";
  return unit.empty() ? "" : "unit." + KeyPart(unit);
}

const char* NeedKey(Need n) {
  switch (n) {
    case Need::None: return "";
    case Need::Voice: return "need.voice";
    case Need::LightingData: return "need.lighting";
    default: return "need.hd";
  }
}

struct Localized {
  std::vector<Category> cats;
  std::vector<Feature> features;
  std::vector<RowInfo> rows;
  uint32_t gen = ~0u;
};

// Built again (in place, element addresses kept) when the active language changes: once at the start.
const Localized& Loc() {
  static std::mutex mu;
  static Localized l;
  std::lock_guard<std::mutex> lock(mu);
  if (l.gen == TextGeneration()) return l;
  l.cats = RawCategories();
  for (Category& c : l.cats) {
    const std::string k = "cat." + KeyPart(c.id);
    c.title = Tr(k + ".title", c.title);
    c.blurb = Tr(k + ".blurb", c.blurb);
  }
  l.features = RawFeatures();
  for (Feature& f : l.features) {
    const std::string k = "opt." + KeyPart(f.id);
    f.title = Tr(k + ".title", f.title);
    f.blurb = Tr(k + ".blurb", f.blurb);
    if (*f.details) f.details = Tr(k + ".details", f.details);
    for (TuneKey& t : f.tune) {
      t.label = Tr(k + ".tune." + KeyPart(t.id), t.label);
      if (const std::string u = UnitKey(t.unit); !u.empty()) t.unit = Tr(u, t.unit);
    }
    for (SubKey& sub : f.subs) sub.label = Tr(k + ".sub." + KeyPart(sub.id), sub.label);
  }
  l.rows = RawRowInfos();
  for (RowInfo& r : l.rows) {
    const std::string k = "row." + KeyPart(r.id);
    r.label = Tr(k + ".label", r.label);
    if (*r.simple) r.simple = Tr(k + ".text", r.simple);
  }
  l.gen = TextGeneration();
  return l;
}

}  // namespace

void CatalogTexts(std::vector<TextDef>* out) {
  for (const Category& c : RawCategories()) {
    const std::string k = "cat." + KeyPart(c.id);
    out->push_back({k + ".title", c.title});
    out->push_back({k + ".blurb", c.blurb});
  }
  std::vector<TextDef> units;
  std::set<std::string> unit_keys;
  for (const Feature& f : RawFeatures()) {
    const std::string k = "opt." + KeyPart(f.id);
    out->push_back({k + ".title", f.title});
    out->push_back({k + ".blurb", f.blurb});
    if (*f.details) out->push_back({k + ".details", f.details});
    for (const TuneKey& t : f.tune) {
      out->push_back({k + ".tune." + KeyPart(t.id), t.label});
      if (const std::string u = UnitKey(t.unit); !u.empty() && unit_keys.insert(u).second) units.push_back({u, t.unit});
    }
    for (const SubKey& sub : f.subs) out->push_back({k + ".sub." + KeyPart(sub.id), sub.label});
  }
  out->insert(out->end(), units.begin(), units.end());
  for (const RowInfo& r : RawRowInfos()) {
    const std::string k = "row." + KeyPart(r.id);
    out->push_back({k + ".label", r.label});
    if (*r.simple) out->push_back({k + ".text", r.simple});
  }
  for (Need n : {Need::Voice, Need::LightingData, Need::HdAreas}) out->push_back({NeedKey(n), RawNeedNote(n)});
}

const std::vector<Category>& Categories() { return Loc().cats; }
const std::vector<Feature>& Features() { return Loc().features; }
const std::vector<RowInfo>& RowInfos() { return Loc().rows; }
const char* NeedNote(Need n) { return n == Need::None ? "" : Tr(NeedKey(n), RawNeedNote(n)); }

std::vector<const Feature*> FeaturesOf(std::string_view category) {
  std::vector<const Feature*> out;
  for (const Feature& f : Features())
    if (category == f.category) out.push_back(&f);
  return out;
}

const Feature* FindFeature(std::string_view id) {
  for (const Feature& f : Features())
    if (id == f.id) return &f;
  return nullptr;
}

const std::vector<Dependency>& Dependencies() {
  // From what each module's install and draw code checks: a switch is listed here only when the code needs the parent.
  static const std::vector<Dependency> kDeps = {
      {"lua:Game Options/Disable Foot Steps During Combat", {"sound.footsteps"}},
      {"mp.character_maker", {"mp.enabled"}},
      {"dev.starting_gear", {"mp.character_maker"}},
      {"tbc.end_turn_key", {"tbc.enabled"}},
      {"tbc.turn_based", {"tbc.enabled"}},
      {"tbc.mode_key", {"tbc.enabled"}},
      {"tbc.realtime_hit_chance", {"tbc.enabled"}},
      {"tbc.start_radius", {"tbc.enabled"}},
      {"tbc.join_radius", {"tbc.enabled"}},
      {"tbc.leave_radius", {"tbc.enabled"}},
      {"tbc.auto_party", {"tbc.enabled"}},
      {"tbc.move_feet", {"tbc.enabled"}},
      {"tbc.spell_pause_ms", {"tbc.enabled"}},
      {"tbc.hud", {"tbc.enabled"}},
      {"tbc.dice_panel", {"tbc.enabled"}},
      {"tbc.initiative_dice", {"tbc.enabled"}},
      {"tbc.save_sounds", {"tbc.enabled"}},
      {"tbc.save_banner", {"tbc.enabled"}},
      {"tbc.hide_banner", {"tbc.save_banner"}},
      {"tbc.save_merge", {"tbc.save_banner"}},
      {"tbc.combat_text", {"tbc.enabled"}},
      {"tbc.conditions", {"tbc.enabled"}},
      {"tbc.lie_down", {"tbc.enabled"}},
      {"tbc.round_effects", {"tbc.enabled"}},
      {"tbc.run", {"tbc.enabled"}},
      {"tbc.battle_music", {"tbc.enabled"}},
      {"tbc.camera_follow", {"tbc.enabled"}},
      {"tbc.hover_engine_hits", {"tbc.enabled"}},
      {"tbc.too_far", {"tbc.enabled"}},
      {"tbc.turn_lock", {"tbc.enabled"}},
      {"tbc.click_through", {"tbc.enabled"}},
      {"tbc.path_glow", {"tbc.enabled"}},
      {"tbc.combat_sight", {"tbc.enabled"}},
      {"tbc.attack_ends_turn", {"tbc.enabled"}},
      {"tbc.quick_attacks", {"tbc.enabled"}},
      {"tbc.select_voice", {"tbc.enabled"}},
      {"tbc.no_bored", {"tbc.enabled"}},
      {"tbc.bg3_layout", {"tbc.enabled"}},
      {"tbc.maneuvers", {"tbc.enabled"}},
      {"tbc.ground_fx", {"tbc.enabled"}},
      {"tbc.opportunity_attacks", {"tbc.enabled"}},
      {"tbc.turn_undead", {"tbc.enabled"}},
      {"tbc.mop_shots", {"tbc.enabled"}},
      {"tbc.no_push", {"tbc.enabled"}},
      {"tbc.smart_paths", {"tbc.enabled"}},
      {"tbc.attack_spots", {"tbc.smart_paths"}},
      {"tbc.rat_pass", {"tbc.smart_paths"}},
      {"tbc.keep_queue", {"tbc.enabled"}},
      {"tbc.instant_free", {"tbc.enabled"}},
      {"tbc.stranded_end", {"tbc.enabled"}},
      {"tbc.neutral_stands", {"tbc.enabled"}},
      {"tbc.nudge_sees", {"tbc.enabled"}},
      {"tbc.confusion_turns", {"tbc.enabled"}},
      {"tbc.ice_knife", {"tbc.enabled"}},
      {"tbc.ai_missiles", {"tbc.enabled"}},
      {"tbc.handback_attack", {"tbc.enabled"}},
      {"tbc.inventory_items", {"tbc.enabled"}},
      {"tbc.start_sees", {"tbc.enabled"}},
      {"tbc.cutscene_handback", {"tbc.enabled"}},
      {"tbc.script_timers", {"tbc.enabled"}},
      {"tbc.stalemate_rounds", {"tbc.enabled"}},
      {"tbc.shared_turns", {"tbc.enabled"}},
      {"tbc.swarm", {"tbc.enabled"}},
      {"tbc.realtime_hit_chance", {"tbc.hud"}},
      {"tbc.hover_card", {"tbc.hud"}},
      {"tbc.head_text", {"tbc.hud"}},
      {"tbc.hover_subtitle", {"tbc.hud"}},
      {"tbc.hover_level", {"tbc.hud"}},
      {"tbc.round_title", {"tbc.hud"}},
  {"tbc.card_death", {"tbc.hud"}},
  {"tbc.card_grey", {"tbc.hud"}},
  {"tbc.card_statuses", {"tbc.hud"}},
  {"tbc.hide_journal", {"tbc.hud"}},
      {"tbc.dice_panel", {"tbc.hud"}},
      {"tbc.initiative_dice", {"tbc.hud"}},
      {"tbc.save_banner", {"tbc.hud"}},
      {"tbc.combat_text", {"tbc.hud"}},
      {"tbc.conditions", {"tbc.hud"}},
      {"tbc.bg3_layout", {"tbc.hud"}},
      {"tbc.bar_moves_only", {"tbc.hud"}},
      {"tbc.bar_keys", {"tbc.hud"}},
      {"tbc.bar_uses", {"tbc.hud"}},
      {"tbc.hover_engine_hits", {"tbc.hud"}},
      {"tbc.click_through", {"tbc.hud"}},
      {"tbc.path_glow", {"tbc.hud"}},
      {"tbc.ground_fx", {"tbc.hud"}},
      {"tbc.opportunity_attacks", {"tbc.maneuvers"}},
      {"tbc.attack_ends_turn", {"tbc.opportunity_attacks"}},
      {"tbc.ground_fx", {"tbc.maneuvers"}},
      {"tbc.turn_undead", {"tbc.maneuvers"}},
      {"tbc.initiative_dice_sounds", {"tbc.initiative_dice"}},
      {"tbc.item_names", {"tbc.combat_text"}},
      {"menu.save_scroll", {"menu.save_search"}},
      {"tbc.round_seconds", {"tbc.round_effects"}},
      {"tbc.run_scale", {"tbc.run"}},
      {"tbc.sight_radius", {"tbc.combat_sight"}},
      {"tbc.swarm_max", {"tbc.swarm"}},
      {"tbc.swarm_hp", {"tbc.swarm"}},
      {"tbc.camera_smooth", {"tbc.camera_follow"}},
      {"tbc.camera_smooth", {"smooth.interpolation"}},
      {"tbc.camera_action", {"tbc.camera_follow"}},
      {"voice.narration_journal", {"voice.narration"}},
      {"voice.narration_bestiary", {"voice.narration"}},
      {"voice.narration_delay_ms", {"voice.narration"}},
      {"sound.same_sound_copies", {"sound.same_sound_once"}},
      {"sound.wear_off", {"tbc.enabled"}},
      {"sound.paralyze", {"tbc.enabled"}},
      {"sound.speakers", {"sound.surround"}},
      {"sound.surround_depth", {"sound.surround"}},
      {"sound.screen_distance", {"sound.surround"}},
      {"sound.wall_muffle", {"sound.surround"}},
      {"sound.room_echo", {"sound.surround"}},
      {"lighting.baked_lights", {"lighting.enabled"}},
      {"lighting.ambient", {"lighting.enabled"}},
      {"lighting.day_night", {"lighting.enabled"}},
      {"lighting.height_map", {"lighting.enabled"}},
      {"lighting.area_normals", {"lighting.enabled"}},
      {"lighting.key_light", {"lighting.enabled"}},
      {"lighting.max_light", {"lighting.enabled"}},
      {"lighting.highlight_keep", {"lighting.enabled"}},
      {"lighting.emissive", {"lighting.enabled"}},
      {"lighting.bloom", {"lighting.enabled"}},
      {"lighting.fx_lights", {"lighting.enabled"}},
      {"lighting.fx_soften", {"lighting.enabled"}},
      {"lighting.hand_lights", {"lighting.enabled"}},
      {"lighting.buff_lights", {"lighting.enabled"}},
      {"lighting.sprite_lighting", {"lighting.enabled"}},
      {"lighting.contact_shadows", {"lighting.enabled"}},
      {"lighting.bam_shadows", {"lighting.enabled"}},
      {"lighting.sprite_ao", {"lighting.enabled"}},
      {"lighting.painted_glow", {"lighting.enabled"}},
      {"lighting.area_lights", {"lighting.enabled"}},
      {"lighting.anim_lights", {"lighting.enabled"}},
      {"lighting.night_lamps", {"lighting.day_night"}},
      {"lighting.torch_art", {"lighting.night_lamps"}},
      {"lighting.light_budget", {"lighting.enabled"}},
      {"lighting.atmosphere", {"lighting.enabled"}},
      {"atmosphere.haze", {"lighting.enabled"}},
      {"atmosphere.rain", {"lighting.enabled"}},
      {"atmosphere.ground_fog", {"lighting.enabled"}},
      {"atmosphere.particles", {"lighting.enabled"}},
      {"atmosphere.volumetric", {"atmosphere.ground_fog"}},
      {"lighting.debug", {"lighting.enabled"}},
      {"lighting.light_gain", {"lighting.baked_lights"}},
      {"lighting.night_level", {"lighting.day_night"}},
      {"lighting.night_light_gain", {"lighting.day_night"}},
      {"lighting.dusk_warmth", {"lighting.day_night"}},
      {"lighting.lightmap_night", {"lighting.day_night"}},
      {"lighting.night_tint_luma", {"lighting.day_night"}},
      {"lighting.untinted_fx", {"lighting.day_night"}},
      {"lighting.occlusion", {"lighting.height_map"}},
      {"lighting.occlusion_steps", {"lighting.occlusion"}},
      {"lighting.normal_strength", {"lighting.area_normals"}},
      {"lighting.emissive_keep", {"lighting.emissive"}},
      {"lighting.fx_boost", {"lighting.emissive"}},
      {"lighting.bloom_strength", {"lighting.bloom"}},
      {"lighting.bloom_threshold", {"lighting.bloom"}},
      {"lighting.bloom_passes", {"lighting.bloom"}},
      {"lighting.fx_fringe", {"lighting.bloom"}},
      {"lighting.fx_light_gain", {"lighting.fx_lights"}},
      {"lighting.fx_light_saturation", {"lighting.fx_lights"}},
      {"lighting.fx_budget", {"lighting.fx_lights"}},
      {"lighting.hand_light_gain", {"lighting.hand_lights"}},
      {"lighting.buff_light_gain", {"lighting.buff_lights"}},
      {"lighting.weapon_glow_gain", {"lighting.buff_lights"}},
      {"lighting.weapon_glow_radius", {"lighting.buff_lights"}},
      {"lighting.painted_glow", {"lighting.baked_lights"}},
      {"lighting.painted_glow", {"lighting.emissive", "lighting.bloom"}},
      {"lighting.painted_glow_gain", {"lighting.painted_glow"}},
      {"lighting.painted_glow_size", {"lighting.painted_glow"}},
      {"lighting.sprite_normal_strength", {"lighting.sprite_lighting"}},
      {"lighting.sprite_light_gain", {"lighting.sprite_lighting"}},
      {"lighting.sprite_occlusion", {"lighting.sprite_lighting"}},
      {"lighting.key_shadows", {"lighting.sprite_lighting"}},
      {"lighting.shadow_feet", {"lighting.sprite_lighting"}},
      {"lighting.shadow_burning", {"lighting.sprite_lighting"}},
      {"lighting.point_shadows", {"lighting.sprite_occlusion"}},
      {"lighting.sprite_shadow_strength", {"lighting.sprite_occlusion"}},
      {"lighting.key_shadow_strength", {"lighting.key_shadows"}},
      {"lighting.key_shadow_length", {"lighting.key_shadows"}},
      {"lighting.key_shadow_blur", {"lighting.key_shadows"}},
      {"lighting.creature_shadows", {"lighting.key_shadows"}},
      {"lighting.shadow_fall", {"lighting.shadow_feet"}},
      {"lighting.shadow_jump", {"lighting.shadow_feet"}},
      {"lighting.shadow_burning_strength", {"lighting.shadow_burning"}},
      {"lighting.shadow_fill", {"lighting.sprite_lighting"}},
      {"lighting.contact_shadow_strength", {"lighting.contact_shadows"}},
      {"lighting.contact_shadow_size", {"lighting.contact_shadows"}},
      {"lighting.contact_shadow_flat", {"lighting.contact_shadows"}},
      {"lighting.atmosphere_strength", {"lighting.atmosphere"}},
      {"atmosphere.haze_strength", {"atmosphere.haze"}},
      {"atmosphere.ground_fog_strength", {"atmosphere.ground_fog"}},
      {"atmosphere.volumetric_light", {"atmosphere.volumetric"}},
      {"atmosphere.particles_strength", {"atmosphere.particles"}},
      {"gore.custom_blood", {"gore.enabled"}},
      {"gore.drips", {"gore.enabled"}},
      {"gore.linger", {"gore.enabled"}},
      {"gore.particle_scale", {"gore.enabled"}},
      {"gore.max_particles", {"gore.enabled"}},
      {"gore.crits", {"gore.custom_blood"}},
      {"statusfx.fear", {"statusfx.enabled"}},
      {"statusfx.stun", {"statusfx.enabled"}},
      {"statusfx.paralysis", {"statusfx.enabled"}},
      {"statusfx.blind", {"statusfx.enabled"}},
      {"statusfx.poison", {"statusfx.enabled"}},
      {"statusfx.silence", {"statusfx.enabled"}},
      {"statusfx.confusion", {"statusfx.enabled"}},
      {"statusfx.bg2", {"statusfx.enabled"}},
      {"statusfx.damage", {"statusfx.enabled"}},
      {"statusfx.damage_iwd", {"statusfx.damage"}},
      {"statusfx.resist", {"statusfx.enabled"}},
      {"statusfx.distortion", {"statusfx.enabled"}},
      {"statusfx.spell_distortion", {"statusfx.enabled"}},
      {"statusfx.glow_seconds", {"statusfx.enabled"}},
      {"statusfx.repeat", {"statusfx.enabled"}},
      {"statusfx.size", {"statusfx.enabled"}},
      {"statusfx.damage_light", {"statusfx.damage"}},
      {"statusfx.damage_light", {"lighting.enabled"}},
      {"statusfx.spell_distortion", {"statusfx.distortion"}},
      {"statusfx.spell_distortion", {"lighting.enabled"}},
      {"statusfx.resist_sound", {"statusfx.resist"}},
      {"spellarea.dim_outside", {"spellarea.preview"}},
      {"spellarea.marks", {"spellarea.preview"}},
      {"spellarea.single", {"spellarea.preview"}},
      {"spellarea.dark", {"spellarea.preview"}},
      {"spellarea.dark", {"spellarea.dim_outside"}},
      {"cinematic.flash_strength", {"cinematic.soft_flash"}},
      {"smooth.edge_scroll", {"smooth.key_scroll"}},
      {"smooth.lock_camera", {"smooth.interpolation"}},
      {"smooth.screen_effects", {"smooth.interpolation"}},
      {"smooth.frame_rate", {"smooth.interpolation"}},
      {"smooth.effects", {"smooth.interpolation"}},
      {"smooth.effects", {"hires.effects"}},
      {"smooth.portraits", {"hires.portraits"}},
      {"hires.cache_mb", {"hires.sprites", "hires.effects", "hires.animations"}},
      {"hires.preload_area", {"hires.sprites"}},
      {"hires.preload_effects", {"hires.effects", "hires.animations"}},
      {"hires.preload_pages", {"hires.areas"}},
      {"locks.retry_hours", {"locks.rolls"}},
      {"gameplay.weapon_actions", {"tbc.maneuvers"}},
      {"gameplay.enemy_items_chance", {"gameplay.enemy_items"}},
      {"gameplay.enemy_items_recover", {"gameplay.enemy_items"}},
      {"rolls.die_3d", {"dialogue.rolls", "locks.rolls"}},
      {"dialogue.show_text", {"dialogue.rolls", "dialogue.show_locked"}},
      {"dialogue.one_per_stat", {"dialogue.rolls", "dialogue.show_locked"}},
      {"party.size", {"party.enabled"}},
      {"party.formation8", {"party.enabled"}},
      {"party.player_series", {"party.enabled"}},
      {"party.formation8", {"party.size"}, 8},
      {"party.player_series", {"party.size"}, 7},
  };
  return kDeps;
}

std::string OptionName(std::string_view id) {
  if (const Feature* f = FindFeature(id)) return f->title;
  if (const RowInfo* r = FindRowInfo(id)) return r->label;
  for (const Feature& f : Features()) {
    for (const SubKey& s : f.subs)
      if (id == s.id) return std::string(s.label).substr(0, std::string_view(s.label).find(':'));
    for (const TuneKey& t : f.tune)
      if (id == t.id) return t.label;
  }
  return std::string(id);
}

Blocker BlockedBy(std::string_view id, const std::function<int(const std::string&)>& get) {
  for (const Dependency& d : Dependencies()) {
    if (id != d.id) continue;
    // a parent counts when it is on and nothing is in its own way
    bool held = false;
    for (const char* p : d.any) held |= get(p) >= d.min && BlockedBy(p, get).id.empty();
    if (held) continue;
    if (Blocker up = BlockedBy(d.any[0], get); !up.id.empty()) return up;
    std::string names = OptionName(d.any[0]);
    for (size_t i = 1; i < d.any.size(); ++i) names = Txf(T::req_either, {names, OptionName(d.any[i])});
    if (d.min > 1) names = Txf(T::req_at_least, {names, std::to_string(d.min)});
    return {d.any[0], Txf(T::req_requires, {names})};
  }
  return {};
}

const RowInfo* FindRowInfo(std::string_view id) {
  for (const RowInfo& r : RowInfos())
    if (id == r.id) return &r;
  return nullptr;
}

std::vector<std::string> UnclaimedIds(const std::vector<IniEntry>& entries) {
  std::set<std::string, std::less<>> claimed;
  for (const Feature& f : Features()) {
    claimed.insert(f.id);
    for (const TuneKey& t : f.tune) claimed.insert(t.id);
    for (const SubKey& s : f.subs) claimed.insert(s.id);
  }
  std::vector<std::string> out;
  for (const IniEntry& e : entries)
    if (!claimed.count(e.Id())) out.push_back(e.Id());
  return out;
}

std::string OptionValueName(std::string_view id, int value) {
  static constexpr T kSpeakers[] = {T::value_speakers_auto, T::value_speakers_headphones, T::value_speakers_stereo, T::value_speakers_quad,
                                    T::value_speakers_51, T::value_speakers_61, T::value_speakers_71};
  if (id == "sound.speakers" && value >= 0 && value < static_cast<int>(std::size(kSpeakers))) return Tx(kSpeakers[value]);
  static constexpr T kTorch[] = {T::value_torch_auto, T::value_torch_original, T::value_torch_hd};
  if (id == "gameplay.enemy_items_recover" && value == 0) return Tx(T::value_never);
  if (id == "lighting.torch_art" && value >= 0 && value < static_cast<int>(std::size(kTorch))) return Tx(kTorch[value]);
  return "";
}

std::string AdvancedCategory(std::string_view id) {
  if (id == "tbc.auto_party" || id == "lighting.debug") return "advanced";
  const std::string_view sec = id.substr(0, id.find('.'));
  if (sec == "tbc" || sec == "spellarea") return "combat";
  if (sec == "gameplay") return "gameplay";
  if (sec == "hires") return "hd";
  if (id.substr(0, 19) == "lighting.atmosphere" || sec == "atmosphere") return "atmosphere";
  if (sec == "lighting") return "light";
  if (sec == "gore" || sec == "deaths" || sec == "statusfx" || sec == "cinematic") return "fx";
  if (sec == "smooth") return "motion";
  if (sec == "rolls" || sec == "dialogue" || sec == "locks") return "rolls";
  if (sec == "party") return "party";
  if (sec == "mp") return "mp";
  if (sec == "sound") return "sound";
  if (sec == "voice") return "audio";
  if (sec == "menu" || id == "text.language") return "game";
  return "advanced";
}

Badge BadgeFor(Rec rec, std::string_view def) {
  switch (rec) {
    case Rec::Recommended: return Badge::Recommended;
    case Rec::Optional: return Badge::Optional;
    case Rec::NotRecommended: return Badge::NotRecommended;
    case Rec::Default: break;
  }
  return def == "0" ? Badge::Optional : Badge::Recommended;
}

const char* BadgeText(Badge b) {
  switch (b) {
    case Badge::Recommended: return Tx(T::badge_recommended);
    case Badge::Optional: return Tx(T::badge_optional);
    case Badge::NotRecommended: return Tx(T::badge_not_recommended);
  }
  return "";
}

}  // namespace pstf
