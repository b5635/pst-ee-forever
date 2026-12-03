# EEex-Torment: what it tells us about our engine

Reference notes from reviewing the EEex port for Planescape: Torment EE (reviewed 2026-12-01). The work it implies
is in `docs/EEEX_PLAN.md`.

## 1. The source

- Folder: `resources/EEex-Torment-main/` (git-ignored; upstream https://github.com/sad0/EEex-Torment). A port of Bubb's EEex v1.3.1 to PST:EE 3.2.2.0 by sad0:
  InfinityLoader pattern database, struct layouts for Torment, EEex.dll and the EEex Lua layer, WeiDU installer.
- Same executable as ours. Its installer checks for `Torment.exe` of 8028040 bytes (the Steam build); our GOG
  `Torment.exe` has that size, and every address we compared agrees (`CChitin::ProcessEvents` 1404A5100, the Lua API,
  `CGameEffect::CheckSave` 1401EC460, ...), so the Steam and GOG 3.2.2.0 binaries look identical (hashes not compared).
- License: the folder has no license file, and most of it derives from upstream EEex/InfinityLoader, which have none. We read and cite it; we copy no code.
- No binaries in the folder (`poc/*.exe`, `*.dll` are git-ignored there). Testing EEex itself needs the release zip.

Files worth opening, cheapest first:

| File | What it holds |
|---|---|
| `AUDIT.md` | Every EEex.dll function compared BG2EE vs Torment, Torment rewrites, the game-session battery, vanilla bugs they hit |
| `PATTERNS.md` | 821 engine labels with Torment RVAs, method and confidence; the 13 labels Torment does not have |
| `eeexlua/notes/*.md` | One review per EEex Lua file: every hook site with Torment registers, frame slots, restore sizes |
| `eeexlua/notes/uiItem_layout.md` | uiItem/uiMenu layout for Torment (0x3B0 / 0x98) |
| `bindings/in/Torment-v3.2.2.0.h` + `packing_pt.txt` | Struct layouts for Torment (IDA style; proven fields named, unproven bytes `_ptpad_<offset>`) |
| `tools/gen_report.json` | The pattern port as data: label -> Torment RVA, method, confidence |
| `poc/InfinityLoader.db`, `poc/extra_pattern_dbs/pstee.db` | The byte patterns InfinityLoader resolves at start |
| `poc/profiler/function_names.db` | 10,500 BG names mapped onto Torment functions (low trust, see §4) |
| `eeexdll/patch_sources.py`, `eeexdll/source/pstee_engine.hpp` | Torment-only engine functions and the to-hit rules they found |

## 2. Audits against our code (all pass)

Tool: `tools/eeex_audit.py` (`tests/tools/test_eeex_audit.py` guards the result).

- **Struct layouts.** A layout calculator over EEex's header (MSVC x64 rules) reproduces every `_ptpad_<offset>`
  anchor in the structs we use, and the sizes EEex asserts: CGameSprite 0x52C8, CGameEffect 0x160, CAIAction 0x80,
  uiMenu 0x98, CBaldurChitin 0x1910, CInfGame 0xD140, CGameArea 0x1180, CInfinity 0x460, CScreenWorld 0xCA8.
- **Our offsets.** All ~200 `kOff*` constants in `src/engine` land on a matching field. No contradictions; some of
  our names are less precise than the engine's (table below). Ours that fall in EEex's unproven bytes, so we are the
  only evidence: CInfinity +0x280/+0x298 (tint override), CGameDoor +0x5E8 (name), CGameSprite +0x50D0/+0x5120/+0x5124/
  +0x5128 (attached spell objects, Missile of Patience target, multi-spell), the dialogue reply fields.
- **Shared addresses.** 51 of our `kRva*`/`kVa*` are also EEex labels; all 51 agree (Lua API, CString, CSound,
  CTlkTable::Fetch, SetZoom, FeedBack, GetAtOffset, DecodeEffect, CheckSave, the view functions, the globals).

| Our constant | Offset | Engine field (EEex) |
|---|---|---|
| `kOffSpriteActionDone` | sprite +0x3E8 | `CGameAIBase::m_interrupt` |
| `kOffSpriteStatsSel`, `kOffEffSpriteSel` | sprite +0x4BBC | `m_bAllowEffectListCall` (GetActiveStats: derived stats if set, else temp stats) |
| `kOffSpriteAttackFudge` | +0x49BC | `m_startedSwing` |
| `kOffSpriteAttackRound` | +0x48B2 | `m_attackFrame` |
| `kOffSpriteColorRefresh` | +0x48CC | `m_hasColorEffects` |
| `kOffSpriteForceEffects` | +0x48BC | `m_newEffect` |
| `kOffSpriteBumpBack` / `BumpWait` / `Bumpable` | +0x4648 / +0x4658 / +0x4644 | `m_bBumped` / `m_nBlockedTick` / `m_bBumpable` |
| `kOffSpriteLastPos`, `kOffSpriteWalkAcc*` | +0x442C | `m_posExact` |
| `kOffSpriteWalkStep*` | +0x4434 | `m_posDelta` |
| `kOffGameCursorMode` | game +0x78B8 | `m_iconIndex` (byte) |
| `kOffGameCutscene` | game +0xB558 | `m_gameSave.m_inputMode` (0x1016E = cutscene) |
| `kOffGamePartyIds` | game +0xA200 | `m_charactersPortrait[6]` |
| `kOffInfAddTint` / `WeatherTint` / `TodTint` | CInfinity +0x2E0 / +0x2E4 / +0x2EC | lightning / overcast / time-of-day global lighting |
| `kOffInfMoved` | CInfinity +0x2F4 | `m_updateListenPosition` |
| `kOffInfView` | CInfinity +0x60 | `nNewX` (`nCurrentX` is +0xC0) |
| `kOffChitinTlk` | +0x1180 | inside `m_cTlkTable` (its token map) |

## 3. Bugs and gaps in our code this exposed

- **Save banner rolls swapped** (fixed, plan phase 1: `src/engine/save_rolls.h`). CheckSave's roll arguments are (death, wands, poly, breath, spell,
  magic resistance); lin 1FBED0 L318/L341/L361 tie bits 0x04/0x08/0x10 to `a3`/`a4`/`a5` and to stats +0x14/+0x16/
  +0x18. Our `HookCheckSave` named them (poly, wand, death, ...), so death and polymorph saves showed the wrong save
  name when made and the wrong number when failed.
- **Hover chance to hit** is THAC0 - AC only (plan phase 2). Torment's Hit adds luck, the target's AC modifier for
  the weapon's damage type, the HitMod stat, weapon/proficiency/strength/hand bonuses and three Torment-only terms:
  +3 needed against PCs while the party carries NTOKEN, +4 for undead attacking PCs during the Mortuary truce
  (`Dead_Truce`), +3 to the roll with Fist of Iron (op 382).
- **ARCHITECTURE.md §7 said EEex-PSTEE could not run on 3.2.2** (corrected). It can; coexistence is plan phase 3.
- **Name map**: see §4.

## 4. Our name map against EEex's labels

EEex resolved 345 function labels by pattern and calls them at run time, so they are high trust. Against
`resources/re/win/dump/names_win.tsv`: 220 agree, 65 disagree, 60 have no name of ours. (Repaired on 2026-12-02: 342 agree now, plan phase 5.) Where they disagree ours is
wrong in every case checked: 1404843C0 is `CString::~CString` (ours `_Unwind_Resume`), 1401656B0 is
`CGameAIBase::EvaluateStatusTrigger` (ours a CRT `strtox` helper), the Lua API block (`lua_getfield` 1400E46D0,
`lua_gettable` 1400E46A0, `lua_settable` 1400E49B0, `luaL_newmetatable` 1400E62B0, ...), `eventMenu` 1404525F0,
`CAIAction` copy constructor 140124370 and `operator=` 140124990, `CVariableHash::AddKey`/`FindKey`, `CSpell`/`CSound`
constructors, `CObList::AddTail`/`Find`. EEex also confirms our hand findings in TBC_RESEARCH.md §3.5.

Our map has two more known errors: 14061BAE0 "`CAIAction::~CAIAction`" is an unwind stub. Torment has no
out-of-line CAIAction destructor (it is inlined as five CString destructors; EEex's port corrupted the heap through a
"destructor" label that resolved to `CString::~CString`).

EEex's `function_names.db` (10,500 names, BG names carried over by link order) is not reliable on its own: 1339
disagree with ours, and in the samples checked the error is on both sides (twins such as `UseItem`/`UseItemPoint`,
`IncrHeightDynamic`/`DecrHeightDynamic`, `GetNumPriestSpells`/`GetNumMageSpells`). 140437B90 is `UseItemPoint`
(EEex's own projectile notes place UseItemPoint's DecodeProjectile return at 0x437BCC), which `function_names.db` calls
`UseItem`. Use it as a hint, confirm with `re.py code`.

Wrong labels EEex itself found and fixed: `CChitin::ProcessEvents` (now 0x4A5100), `eventMenu` (0x4525F0),
`CGameEffectDamage::ApplyEffect()-OnDone` (was in the disintegrate effect), ForceSpellPoint's DecodeProjectile return
(0x1823F1 is 2 bytes late, the return is 0x1823EF), DecodeEffect's Success/Fail joins (no exact counterpart; Torment's
join is 0x2030A6).

## 5. Where EEex and we touch the same code

24 functions hold both an EEex hook and one of our sites:
CBaldurChitin::Init, GetAtOffset, EvaluateStatusTrigger, CGameArea::OnMouseMove, RenderZoomed,
CGameEffectDamage::ApplyEffect, DecodeEffect, CInfButtonArray::UpdateButtons, CInfGame::DestroyGame,
AdjustViewPosition, FitViewPosition, SetScrollDest, CScreenWorld::AsynchronousUpdate, CGameSprite::IsOver, Render,
RenderMarkers, CGameSprite::ExecuteAction, Hit, ProcessAI, ProcessEffectList, Swing, uiDrawMenu,
CChitin::SynchronousUpdate, CChitin::Update. Most are different instructions in the same function and can coexist.

Byte-level overlaps from the static check (`python -I tools/eeex_audit.py compat`; our side = the manifest's checked bytes,
EEex's side = pattern windows found in the exe and approximate write lengths; what we really write:
`compat --patches LOG`, 8 overlaps, listed in plan step 3.2):
- EEex writes over bytes we check: `CDerivedStats::GetAtOffset` (EEex `OutOfBoundsJmp` at 0x15F1FE, our check
  0x15F1F0-0x15F200), `AdjustViewPosition` (0x302090), `FitViewPosition` (0x304C20). Uncap FPS also replaces
  `SetScrollDest`, `SynchronousUpdate`, `CChitin::Update`, `uiDrawMenuStack` whole.
- Our checked bytes sit inside EEex pattern windows for 35 of our symbols (Lua API, CheckSave, FeedBack, SetZoom,
  SelectCharacter, UnselectAll, CTlkTable::Fetch, CSound ctor, ...). Only the ones we write matter (CheckSave and
  FeedBack prologues are inline hooks of ours): if we patch first, InfinityLoader cannot resolve those patterns.

Load order is unknown: InfinityLoader starts the game itself; our `version.dll` proxy patches the exe entry point
from `DllMain` (`src/loader/version_proxy.cpp`) and installs hooks before the CRT runs. Plan phase 3 measures it.

## 6. Engine facts (verified here unless marked "EEex only")

Objects and flags
- **Sprite +0x3910, renderable (PST only).** Written by `CMessageSetRenderable::Run` (lin 292C20, win 140238B10).
  `CGameSprite::Render` returns at once in PST mode when it is 0 (win 1403DD820 L194); `CFloatMessage::Render` checks
  it; target searches skip such sprites (`CGameArea::GetNearest`, `GetAllInRange`, `GetAllInPoly(Back)`,
  `GetAllTypeInArea`, `GetNearestDialogItemHost`, `GetNearestTransitionPoint`, `CInfGame::GetCharacterCriteria`,
  `CGameSprite::Spell`, `GroupAttack`). The cinematic spells read and write it (`CPsSpellAbyssalFury`,
  `CPsSpellCelestialHost`, `CPsSpellConflagration`, `CPsSpellDeathBolt` AIUpdate). It sits after `m_active` +0x3904,
  `m_activeAI` +0x3908, `m_activeImprisonment` +0x390C; `m_bSelected` is +0x3914.
- **CInfinity +0x45C**: set while a cinematic spell drives the camera; `CInfinity::SetScrollDest` skips clamping then
  (win 140309478 `cmp dword ptr [rcx+45Ch], 0`).
- **Per-sprite stagger**: `CGameSprite::AIUpdate` runs some work when `(worldTime & 7) == (id & 7)` (win 1403B4330
  L403) and some every 16 ticks (L1006). The mask byte (7) is at 0x14062C8AB (read at 1403BE3A8); BG2EE uses 1.
  CheckIfVisible keeps a sprite seen for (mask + 1) * 4 = 32 ticks (our `kVisibleCount`).
- **Roll bytes** at sprite +0x49A0..+0x49A8: save vs death, wands, poly, breath, spell, magic resistance,
  probability, wild mage level, wild surge. `ProcessEffectList` (L173), `AIUpdate` (L230) and `QuickLoad` (L254)
  re-roll them; CheckSave reads them through its arguments.
- CGameEffect is 0x160 (Torment adds a CResRef at +0x154); CAIAction 0x80 (no `m_source`); uiItem 0x3B0.
- CGameArea holds two CMemINI: +0x1080 (the area INI) and +0x10C8 (Torment only). EEex only.
- CGameSpriteEquipment is pointer based (`CItem** m_items`, slot count from ITMSLOTS.2DA) at sprite +0xFB8; slot 9 is
  TATTOO3 (no off hand). EEex only.
- CDerivedStatsTemplate: 12 bytes inserted after `m_nCHR` (0x5A) compared with BG; no `m_disableSpells` (op 145 knows
  only the three spell-type flags, `m_disabledSpellTypes` +0xB68). GetAtOffset accepts stats 1..202. EEex only.

Rules
- **CheckSave argument order** (death, wands, poly, breath, spell, magic resistance): see §3.
- **Hit** (lin 4C29F0, win 1404147B0): threshold THAC0 - AC (+3 NTOKEN, +4 Dead_Truce, L171-L190); roll d20 + luck
  clamped 1..20; + damage-type AC modifier of the target (L200-L266); + HitMod (stats +0x200); more terms from L275;
  total halved when sprite byte +0x48B0 is set (L613); hit when total >= threshold (L565);
  `FeedBack(4, total, hit, roll, ...)` at L638 (no threshold). Torment skips BG's attack-of-opportunity bonus and does
  not count state bit 22 as invisible (EEex only).
- **Scripted rest**: `RestParty()` and `RestPartyEx(Gold,HpBonus,DisableMovie)` are both action 230
  (ACTION.IDS). `CGameAIBase::ExecuteAction` case 0xE6 (lin 197460 L1536) passes `HpBonus + (ENGINE_MODE != 3)`, so
  in PST a bare `RestParty()` heals 0 per pass. With a party member hurt past what memorised healing covers and
  "heal party on rest" on, `CInfGame::RestPartyPrivate`'s heal loop never ends (EEex reproduced it in vanilla; root
  cause in their AUDIT.md). The game's inn dialogues use `RestPartyEx(0,10,FALSE)`.
- **op 146**: Torment uses `special != 0` for ForceSpellRESNoFeedback (action 466, our economy class Cast). Op 326's
  SPLPROT EA rows go through an EA-category helper (PT 0x12B770), not the raw EA. EEex only.
- Effect opcodes 0..383 in Torment (BG 0..367); 113/118/121/313/338/360 share one disabled class; 125/142/149/150/319
  share one class; 127/218/331/359/377 are the base class. EEex only.

UI and input
- **Hotbar right-click quirk**: `CInfButtonArray::OnRButtonPressed` (lin 35F620 L165, L213) sends list slot 11 (button
  type 56) to the list branch with index `type + start - 34` = start + 22. The 12th entry of a 12-entry list shows no
  description. Button types 34..44 are list slots 0..10; 46/47 the page arrows; 70 Torment's character abilities;
  21..25 quick items (24, 25 Torment only), 26..28 quick spells, 29..33 quick weapons (33 Torment only). Full table in
  EEex `eeexlua/notes/EEex_Actionbar.md`.
- `drawItem` keeps the uiItem in r13 (BG r15); Torment draws menus inside its UI rect (`CChitin::GetUIRect` PT
  0x4A3180, inset by CChitin +0x1F4). EEex only.
- SDL_Event in `CChitin::ProcessEvents` lives at [rbp-0x49]. Torment's WinMain sets `SDL_WINDOWS_NO_CLOSE_ON_ALT_F4`;
  Maximum Frame Rate defaults to 40, valid 10..90. EEex only.

Signatures Torment changed (EEex `AUDIT.md`): `CInfinity::SetZoom` has a third argument `bForce` (ours already uses it),
`CAIObjectType::GetShare` (+r9), `CGameAIBase::GetTargetShare` (+rdx), `GetTargetShareType` (+r8),
`CGameSprite::ReadyOffInternalList` (+rdx), `CProjectile::DecodeProjectile` (+r8w nLevel), `CVidFont::GetStringHeight`/
`GetStringLength` (+r9b), `CAIScript::Construct` (no player-script flag; player scripts are re-read with
`CAIScript::Read(res, 1)`). CProjectile::AddEffect is virtual (+0xC8) with three bodies. We call none of the changed
ones today.

Vanilla crashes and hangs they found (EEex only)
- Scripted `RestParty()` with a hurt party (above).
- A dialogue started with a party member between areas (`m_pArea` null) crashes `CScreenWorld::StartDialog` (PT 0x3658A1).
- Runtime-parsed script strings (ParseConditionalString / ParseResponseString) lose spaces and most punctuation;
  compiled BCS keep them.
- Before the Mortuary escape, companions added by script stop obeying once apart from the party.

Camera paths EEex's Uncap FPS rewrote for Torment (plan phase 7): AdjustViewPosition speed = scroll speed x
(15 - delay) / 15 / (MAXZOOM_OUT + 1 - zoom), no movement while `m_scrollLockId` != -1; FitViewPosition PT 0x304C20;
middle-mouse drag converted window -> screen (CVidMode PT 0x4A7FE0) at a short `je` 0x35BA0A; screen shake moved
into helpers PT 0x3078C0 / 0x307A50 (CInfinity +0x424.., saved position +0x454/+0x458); edge scroll after
`CGameArea::OnMouseMove` 0x19E032; ZoomToMap and ResetZoom read "Disable Area Map Zoom" (CGameOptions +0x274,
inverted); EndDialog re-applies "Zoom Lock"; the transition fade in `drawTop` 0x4521F3.
