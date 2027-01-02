// SPDX-License-Identifier: GPL-2.0-or-later
// Symbol manifest for Torment.exe GOG 3.2.2.0 (x64, base 0x140000000, no ASLR).
// Every engine address the DLL touches lives here, with the bytes we expect at it.
// pstf_verify checks them against the on-disk exe; the core checks them in memory
// before any module patches or calls anything. On a mismatch the module stays off.
#pragma once
#include <cstddef>
#include <cstdint>

#include "engine/symbol.h"

#ifdef PSTF_LINUX_GAME  // the library for the native Linux game: the same names, that binary's addresses
#include "engine/symbols_linux.h"
#else

namespace pstf::sym {

constexpr uint64_t kImageBase = 0x140000000ull;
constexpr const char* kExeName = "Torment.exe";
constexpr const char* kExeSha256 =
    "99ae15860cfdbcdaad0f48e005eee21444046b21de848c1deab9367e8246a3c5";

// --- exe entry point (loader patch site) -------------------------------------
// mainCRTStartup: sub rsp,28h; call __security_init_cookie; add rsp,28h; jmp ...
inline constexpr uint8_t kEntryBytes[] = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x97, 0x03,
                                          0x00, 0x00, 0x48, 0x83, 0xC4, 0x28, 0xE9};
constexpr uint32_t kEntryRva = 0x580AA0;  // PE AddressOfEntryPoint

// --- engine functions we call ------------------------------------------------
// CTlkTable::Fetch(uint strref, STR_RES& out, int noStrrefPrefix)
//   lin 673C70, win 1404A0840 (prologue unique at 15 bytes)
inline constexpr uint8_t kTlkFetchBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
                                             0x55, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x40};
// CSound::SetChannel(int channel, CGameArea* area)  lin 669E10, win 140495460
inline constexpr uint8_t kSetChannelBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                               0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20,
                                               0x48, 0x8B, 0x79, 0x18};
// CSound::SetFireForget(int)  lin 669B50, win 140495610
inline constexpr uint8_t kSetFireForgetBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                  0xEC, 0x20, 0x48, 0x8B, 0x59, 0x18, 0x8B, 0xFA};
// CSound::Play(int)  lin 66C620; win 140494BD0 is the wrapper "mov rcx,[rcx+18h]; jmp imp_Play"
// (ported name CGameAnimationType::PickSound is wrong; confirmed by CMessagePlaySoundRef::Run
//  win 140236F93 and the body at 140494BF0 matching Linux Play: mixer check, active area, resref).
inline constexpr uint8_t kPlayBytes[] = {0x48, 0x8B, 0x49, 0x18, 0xE9, 0x17, 0x00, 0x00, 0x00};
// CSound::GetPlayTime(void) -> ms   lin 669BD0, win 1404949D0
inline constexpr uint8_t kGetPlayTimeBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48,
                                                0x8B, 0x59, 0x18, 0x48, 0x8B, 0x4B};

// --- call sites we redirect ----------------------------------------------------
// CGameTrigger::OnActionButton (lin 26A680, win 140218DD0), info-point branch:
//   1402196BE cmp [r14+57Ch], -1 ; 1402196FC call CTlkTable::Fetch ; then DisplayText + CGameText.
// The engine fetches STR_RES (text + CSound) but never plays the sound.
// (1402193DB is the travel-region Fetch; left alone.)
inline constexpr uint8_t kExamineFetchCallBytes[] = {0xE8, 0x3F, 0x71, 0x28, 0x00};

constexpr uint32_t kRvaTlkFetch = 0x4A0840;
constexpr uint32_t kRvaSetChannel = 0x495460;
constexpr uint32_t kRvaSetFireForget = 0x495610;
constexpr uint32_t kRvaPlay = 0x494BD0;
constexpr uint32_t kRvaGetPlayTime = 0x4949D0;
constexpr uint32_t kRvaExamineFetchCall = 0x2196FC;

// --- world text size ([text] world_size) ------------------------------------------------------
// CGameText::SetText (lin 2667C0, win 140215B00) sets the world font's ZOOM from the game's FontZoom field
// (win 140215B33 `mov edx,[rdx+0B8E8h]`: game+0xB8E8, the Font Size slider's value through CGameOptions::SetOption
// option 22), but the font's own base size (win 140215B1F `add rcx,68h` before the SetZoom call: the embedded
// CVidFont is at CGameText+0x68; its size field is CVidFont+0x20, zoom +0x24, win CVidFont::GetFontHeight
// 14049B880 `imul ecx,[rdi+20h]` / 14049B888 `mov ecx,[rdi+24h]`) keeps the engine's world-text size: set in
// CVidFont::SetResRef from options.Fonts or the font default, and fontGetDefaultSize (lin 71E790) always
// returns 10. The interface texts (dialogues, journal, tooltips: GUI items) draw at their own base size, 14
// (uiDrawTooltip lin 587790 hardcodes `14 * zoom/100`; measured on a player screenshot: the dialogue caps 21 px
// against 15 px for the world text at the same zoom = 14/10), scaled by the same zoom. So at every slider
// position the world text stays 10/14 of the interface text and the two never match. The module rewrites the
// size field in a detour on SetText, before the engine reads it for the heights and positions.
inline constexpr uint8_t kCTextSetTextBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57,
                                                 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30};
constexpr uint32_t kRvaCTextSetText = 0x215B00;
// CGameTrigger's STR_REF (win CGameTrigger::OnActionButton 1402196BE `cmp [r14+57Ch], -1`, then
// 1402196FC CTlkTable::Fetch with the same field, pseudocode `if (*(_DWORD *)(a1 + 1404) == -1)
// goto LABEL_15`): -1 = the "?" click shows no text (a switch or a trap, not an info point).
constexpr uint32_t kOffTrigStrRef = 0x57C;
constexpr uint32_t kOffCTextFontSize = 0x88;    // CVidFont+0x20: the base point size
constexpr uint32_t kOffCTextFontZoom = 0x8C;    // CVidFont+0x24: the zoom percent the engine sets
constexpr int kGuiTextBaseSize = 14;            // the interface text base size (evidence above)
constexpr int kWorldTextVanillaSize = 10;       // fontGetDefaultSize's 10: what the engine writes
// CGameText::CGameText (lin 266990, win 140215140) is the other birth path of a world text: the info point
// branch of CGameTrigger::OnActionButton constructs a fresh text with the fetched string (win 1402198C6
// `call CGameText__CGameText`, after the GetShare at 1402197A3) and never calls SetText, while the reuse
// branch calls SetText (win 1402197DD). Measured in game: the first click on an info point shows the text
// (screenshot) yet CGameText::SetText is not called at all, so the constructor has to be hooked too. The
// constructor sets the font's base size through SetResRef (10); the detour rewrites it after the original
// returns. Prologue: eight pushes + `sub rsp,58h` = 17 bytes (whole instructions, the hook length) then
// `mov rax, cs:__security_cookie` (48 8B 05 80 3E 51 00, rip target 140728FD8).
inline constexpr uint8_t kCTextCtorBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
                                              0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC,
                                              0x58, 0x48, 0x8B, 0x05, 0x80, 0x3E, 0x51, 0x00};
constexpr uint32_t kRvaCTextCtor = 0x215140;
constexpr uint32_t kCTextCtorHookLen = 17;      // the pushes and `sub rsp,58h`: whole instructions

// --- voice cut-offs (examine voice on NARRATIO 0, dialogue voice on channel 7) ---------------------
// CSoundMixer::ClearChannel(int)  lin 66E390, win 140495FD0 (ported name ClearMusicPositions is wrong):
//   both walk the mixer's voice list (*this +0x27A8 CPtrList, head +0x27B0), CVoice::GetChannel == ch ->
//   RemoveAt + virtual delete. Called by CSound::Play for channel type 3 (win 140494D91, lin 66C620).
inline constexpr uint8_t kClearChannelBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C,
                                                 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20};
// CVoice::GetChannel(void)  lin 693C30, win 1404B1190 (sound ? sound->GetChannel : [this+18h]).
inline constexpr uint8_t kVoiceGetChannelBytes[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x85, 0xC0, 0x74,
                                                    0x08, 0x48, 0x8B, 0xC8};
// CSoundImp::m_pMixer (CSoundMixer*) at 1407CAE88: CSound::Play body 140494D8A "mov rcx,[1407CAE88]"
// before the ClearChannel call.
inline constexpr uint8_t kPlayMixerLoadBytes[] = {0x48, 0x8B, 0x0D, 0xF7, 0x60, 0x33, 0x00};
// STR_RES as OnActionButton builds it (win 1402196CC..140219822): CString = afxPchNil (loaded from
// 1407210B0), CSound::CSound(void) 140493FE0 at +8; TLK = chitin +0x1180; after use
// CSound::~CSound 1404941A0 and CString::~CString 1404843C0 (refcount at data-12, afxPchNil data-12 skipped).
inline constexpr uint8_t kPchNilLoadBytes[] = {0x48, 0x8B, 0x05, 0xDD, 0x79, 0x50, 0x00};
inline constexpr uint8_t kSoundCtorBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C,
                                              0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83};
inline constexpr uint8_t kSoundDtorBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D,
                                              0x05, 0x3B, 0x88, 0x1C, 0x00, 0x48, 0x8B, 0xD9};
// CSound::SetResRef(CResRef const&, int, int)  lin 669960, win 140495840 "mov rcx,[rcx+18h]; add rcx,8; jmp": called
//   by CLUAConsole::PlaySound (win 14022657B) between the constructor and SetFireForget.
inline constexpr uint8_t kSoundSetResRefBytes[] = {0x48, 0x8B, 0x49, 0x18, 0x48, 0x83, 0xC1, 0x08, 0xE9, 0x13, 0xFF, 0xFF, 0xFF};
constexpr uint32_t kRvaSoundSetResRef = 0x495840;
inline constexpr uint8_t kCStringDtorBytes[] = {0x48, 0x8B, 0x11, 0x48, 0x83, 0xC2, 0xF4, 0x48,
                                                0x3B, 0x15, 0xFA, 0xCC};
constexpr uint32_t kRvaClearChannel = 0x495FD0, kRvaVoiceGetChannel = 0x4B1190,
                   kRvaPlayMixerLoad = 0x494D8A, kRvaPchNilLoad = 0x2196CC, kRvaSoundCtor = 0x493FE0,
                   kRvaSoundDtor = 0x4941A0, kRvaCStringDtor = 0x4843C0;
constexpr uint64_t kVaSoundMixer = 0x1407CAE88ull, kVaPchNil = 0x1407210B0ull;
constexpr uint32_t kOffChitinTlk = 0x1180;          // win 1402196F2 "add rcx,1180h"
constexpr uint32_t kOffMixerVoiceHead = 0x27B0;     // win 140495FE6
// --- sound listener vs. the visibility map ([sound] listen_guard) ----------------------------------------------
// CGameArea::SetListenPosition(void)  lin 1B0E90, win 1401A0490 (ported name right; callers CInfinity::AIUpdate
// 140301D43, every frame, and CGameArea::OnActivation 14019D0B4): view centre = area+0x638/+0x63C (CInfinity at
// area+0x5D8, view +0x60/+0x64) + half the rect area+0x650 (kOffAreaRect); reads the CVisibilityMap at area+0xB88
// (+0 tiles, +8 width, +0xA height: CVisibilityMap::Init lin 349C40, width = w/32+1, height = h/32+1) with no bound,
// then tail-jumps (1401A0625) to CSoundMixer::SetListenPosition(int,int,int) lin 66E110 / win 140496790 with the
// mixer [g_pBaldurChitin]+0x120 (1401A05F7). Prologue: three `mov [rsp+N], reg` (15 bytes, no RIP operand).
inline constexpr uint8_t kSetListenBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
                                              0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
inline constexpr uint8_t kSetListenMixerBytes[] = {0x48, 0x8B, 0x05, 0x7A, 0xBC, 0x58, 0x00, 0x45, 0x33, 0xC9, 0x44,
                                                   0x8B, 0xC5, 0x8B, 0xD6, 0x48, 0x8B, 0x88, 0x20, 0x01, 0x00, 0x00};
inline constexpr uint8_t kSetListenJmpBytes[] = {0xE9, 0x66, 0x61, 0x2F, 0x00};  // jmp 140496790
inline constexpr uint8_t kMixerSetListenBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x19, 0xB9};
constexpr uint32_t kRvaSetListen = 0x1A0490, kRvaSetListenMixer = 0x1A05F7, kRvaSetListenJmp = 0x1A0625,
                   kRvaMixerSetListen = 0x496790;
constexpr size_t kSetListenCopy = 15;
constexpr uint32_t kOffChitinMixer = 0x120, kOffAreaViewX = 0x638, kOffAreaViewY = 0x63C, kOffVisWidth = 8,
                   kOffVisHeight = 0xA;
// --- how many sounds play at once ([sound] max_voices) ---------------------------------------------------------
// CSoundMixer::Initialize(int voices, int channels)  lin 670DA0, win 1404961C0: "mov [rbx+27A4h], edx"; the only
// writer. Two callers: CChitin::InitializeServices (lin 65C7C0, win 1404A3729 "mov edx, 0Ch") at start and
// CChitin::InitSound (lin 65DEF0, win 1404A3504 "mov edx, 8") after UninitSound in CScreenWorldMap::OnAreaMouseClick
// (lin 444B70 L347) and CInfGame::LeaveAreaLuaMultiplayer. CSoundMixerImp::UpdateSoundList(int priority) (lin 66FD10,
// win 140497150) compares it with the voice list's count (+0x27C0).
inline constexpr uint8_t kStartVoicesBytes[] = {0xBA, 0x0C, 0x00, 0x00, 0x00, 0x44, 0x0F, 0xB6, 0xC0};
inline constexpr uint8_t kRestartVoicesBytes[] = {0xBA, 0x08, 0x00, 0x00, 0x00, 0x44, 0x0F, 0xB6, 0xC0};
inline constexpr uint8_t kInitSoundBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0xB9,
                                              0x40, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xD9};
constexpr uint32_t kRvaStartVoices = 0x4A3729, kRvaRestartVoices = 0x4A3504, kRvaInitSound = 0x4A34D0,
                   kRvaUninitSound = 0x4A62C0;  // same prologue bytes as InitSound
constexpr uint32_t kOffMixerMaxVoices = 0x27A4, kOffMixerVoiceCount = 0x27C0;
// --- one copy of each sound ([sound] same_sound_once) -----------------------------------------------------------
// CSoundMixerImp::AddSound(CSound*)  lin 66F010, win 140495DB0 (mixer, sound): a new voice joins the mixer's list. The
// only caller is CSoundImp::ExclusivePlay (lin 66AAF0, win 140494829), once the sound is audible, has a free voice and
// its buffer, right before alSourcePlay. A sound already in the list plays again without it. Prologue: mov [rsp+10h],rsi;
// push rdi; sub rsp,20h (10 bytes). CSoundImp: looping flag +0x58 (win CSound::GetLooping 1404949C4), CResRef +0x10,
// source +0x68, buffer +0x6C. When a fire-and-forget CSound is destroyed its voice keeps only source and buffer
// (CSoundMixerImp::TransferBuffer lin 66F070: SetSound(0), SetBuffer), so the name has to be read here.
inline constexpr uint8_t kMixerAddSoundBytes[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                  0xEC, 0x20, 0x48, 0x8B, 0x39, 0x48, 0x8B, 0xF2};
constexpr uint32_t kRvaMixerAddSound = 0x495DB0;
constexpr size_t kMixerAddSoundCopy = 10;
constexpr uint32_t kOffSoundImpLooping = 0x58;
// --- how far sounds are heard ([sound] screen_distance) ----------------------------------------------------------
// CSoundImp::Play(x, y, z, loop)  lin 66B980, win 140494E10 (CSound::Play(x,y,z) win 140494BE0 jumps to it; on Linux that one
// has the body inlined, so both are hooked there). It takes the listener's place, the range at +0x30 (win 140494F89) and
// starts nothing when dist^2 >= range^2; full volume inside half the range. The constructor (lin 66D260) sets the range to
// max(768, SCREENHEIGHT) world px, whatever the zoom; ambients and big spells set their own. The kept bytes are two
// `mov [rsp+N],reg` (10). CSoundMixer::SetListenPosition hands OpenAL a fixed height (z = -200): `push rbx; sub rsp,20h;
// mov rbx,[rcx]` (9 bytes) move.
inline constexpr uint8_t kImpPlayAtBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x57, 0x41, 0x56};
constexpr uint32_t kRvaImpPlayAt = 0x494E10;
constexpr size_t kImpPlayAtCopy = 10, kMixerSetListenCopy = 9;
constexpr int kChannelNarration = 0, kChannelDialog = 7;  // lin CGameDialogEntry::Display SetChannel(7)
constexpr int kChannelGui = 6;  // lin CBaldurEngine::PlayGUISound SetChannel(6, 0) (Infinity_PlaySound, win 140447AD0)


// --- Lua 5.2 API (engine's own state; console + .menu UI) --------------------------------------
// Confirmed against Linux bodies (lin 6A1A10, 6A2240, 6A1760, 6A1850, 6A1AC0, 6A0BF0, 69FE20).
// NOTE: the ported names lua_createtable (1400E49E0) and lua_setfield (1400E47D0) are WRONG
// (1400E49E0 strlen's a key = lua_setfield); not used.
inline constexpr uint8_t kLuaPushCClosureBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                    0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x49};
inline constexpr uint8_t kLuaSetGlobalBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48};
inline constexpr uint8_t kLuaPushNumberBytes[] = {0x48, 0x8B, 0x41, 0x10, 0xF2, 0x0F, 0x11, 0x08,
                                                  0xC7, 0x40, 0x08, 0x03, 0x00, 0x00, 0x00, 0x48};
inline constexpr uint8_t kLuaPushStringBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                  0xEC, 0x20, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9};
inline constexpr uint8_t kLuaPushBooleanBytes[] = {0x4C, 0x8B, 0x41, 0x10, 0x33, 0xC0, 0x85, 0xD2,
                                                   0x0F, 0x95, 0xC0, 0x41, 0x89, 0x00, 0x41, 0xC7};
inline constexpr uint8_t kLuaToNumberXBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B,
                                                 0x05, 0x3B, 0x51, 0x64, 0x00, 0x48, 0x33, 0xC4};
inline constexpr uint8_t kLuaGetTopBytes[] = {0x48, 0x8B, 0x41, 0x20, 0x48, 0x8B, 0x51, 0x10,
                                              0x48, 0x2B, 0x10, 0x48, 0x8D, 0x42, 0xF0, 0x48};
constexpr uint32_t kRvaLuaPushCClosure = 0x0E44C0;
constexpr uint32_t kRvaLuaSetGlobal = 0x0E4920;
constexpr uint32_t kRvaLuaPushNumber = 0x0E4290;
constexpr uint32_t kRvaLuaPushString = 0x0E4350;
constexpr uint32_t kRvaLuaPushBoolean = 0x0E45D0;
constexpr uint32_t kRvaLuaToNumberX = 0x0E3E90;
constexpr uint32_t kRvaLuaGetTop = 0x0E3B30;
// CLUAConsole::LuaInit (lin 27AAB0, win 140226220): after tolua_BaldurLUA_open and
// "C = CLUAConsole:new()", 14022627A `call luaL_loadfilex(g_lua, "luaAuto.cfg", 0)`
// (callee 1400E6CA0 unported; Linux luaL_loadfilex 6A5320). We register PSTF_* there.
inline constexpr uint8_t kLuaAutoLoadCallBytes[] = {0xE8, 0x21, 0x0A, 0xEC, 0xFF};
constexpr uint32_t kRvaLuaAutoLoadCall = 0x22627A;
constexpr uint64_t kVaLuaLoadFileX = 0x1400E6CA0ull;

// --- combat-round length -----------------------------------------------------------------------
// CInfGame::LoadOptions (lin 3679E0, win 1402E6680):
//   1402E775C cmp cs:ENGINE_MODE(1407CB718), 3 ; 1402E776A mov eax,33h ; cmovz ebp,eax (ebp=64h)
//   1402E7775 call BGGetPrivateProfileInt("Game Options","Round Length", ebp)
//   1402E777D mov cs:ROUND_LENGTH(14071F5FC), eax
inline constexpr uint8_t kRoundModeCmpBytes[] = {0x83, 0x3D, 0xB5, 0x3F, 0x4E, 0x00, 0x03};
inline constexpr uint8_t kRoundDefaultBytes[] = {0xB8, 0x33, 0x00, 0x00, 0x00, 0x0F, 0x44, 0xE8};
inline constexpr uint8_t kRoundStoreBytes[] = {0x89, 0x05, 0x79, 0x7E, 0x43, 0x00};
constexpr uint32_t kRvaRoundModeCmp = 0x2E775C;
constexpr uint32_t kRvaRoundDefault = 0x2E776A;
constexpr uint32_t kRvaRoundStore = 0x2E777D;
constexpr uint64_t kVaEngineMode = 0x1407CB718ull;   // CChitin::ENGINE_MODE (bss, 3 for PST:EE)
constexpr uint64_t kVaRoundLength = 0x14071F5FCull;  // CGameAnimationType::ROUND_LENGTH (.data = 100)

// --- world clock -------------------------------------------------------------------------------
// CScreenWorld::AsynchronousUpdate (lin 4308B0, win 140353B20) at 14035432E:
//   mov rax,[g_pBaldurChitin 14072C278]; xor edx,edx; mov rcx,[rax+10C8h] (m_pObjectGame);
//   add rcx,7820h (CInfGame::m_worldTime); call CTimerWorld::UpdateTime (1402B3490).
// Linux uses chitin+0x1118 for the game pointer: the CBaldurChitin layout DIFFERS (Windows -0x50).
// CTimerWorld: +0 u32 game time in ticks, +4 u8 running (UpdateTime advances only if set).
inline constexpr uint8_t kWorldTimeChainBytes[] = {
    0x48, 0x8B, 0x05, 0x43, 0x7F, 0x3D, 0x00, 0x33, 0xD2, 0x48, 0x8B, 0x88, 0xC8, 0x10,
    0x00, 0x00, 0x48, 0x81, 0xC1, 0x20, 0x78, 0x00, 0x00, 0xE8, 0x46, 0xF1, 0xF5, 0xFF};
constexpr uint32_t kRvaWorldTimeChain = 0x35432E;
constexpr uint64_t kVaBaldurChitin = 0x14072C278ull;
constexpr uint32_t kOffChitinGame = 0x10C8;
constexpr uint32_t kOffGameWorldTimer = 0x7820;
// Baldur.lua "Allow Spacebar In Dialog" (engine/game_options.*): CInfGame +0xBB2C, set by CInfGame::LoadOptions (lin
// 3679E0 L334-336 dword 11979 / win 1402E6680) and only read there; win CScreenWorld::OnKeyDown 14035C809 `cmp
// [rcx+0BB2Ch], r13d` before space -> Lua onDialogButtonClick. SaveOptions does not write it back.
constexpr uint32_t kOffGameSpacebarDialog = 0xBB2C;
// Baldur.lua "Disable Foot Steps During Combat": CInfGame +0xB9FC, LoadOptions (lin 368036 / win 1402E6DEF), 1 unless set. While it is
// on, AIUpdateWalk (lin 51FFA0 L636 / win 1403B6D20) plays no step in an area whose battle counter (+0xFC4) is above 0.
constexpr uint32_t kOffGameNoCombatSteps = 0xB9FC;
// Real-time ticks: CInfGame +0xCE14 (lin +13189 dwords), ++ in CBaldurEngine::TimerUpdate (lin 15BE80); in PST (engine
// mode 3) CGameAIBase::SetGlobalTimer (lin 6129C0 / win 140188AF0) sets value = it + 15 * seconds, as does
// RealSetGlobalTimer; SetGlobalTimerRandom uses the world timer +0x7820. Loaded from the save (CInfGame::Unmarshal).
constexpr uint32_t kOffGameRealTime = 0xCE14;
constexpr uint64_t kVaTimerUpdateTime = 0x1402B3490ull;

// --- more Lua: run a file later (dev autorun) ----------------------------------------------------
// lua_pcallk(L,nargs,nres,errfunc,ctx,k): lin 6A2B50, win 1400E4EF0 (LuaInit calls it at 140226264).
// lua_settop: lin 69FE40, win 1400E3B50 (LuaInit tail `jmp` at 1402262CB with edx=-2).
// lua_tolstring: lin 6A1050, win 1400E40E0 (index2addr, type 4 fast path, luaV_tostring).
// g_lua: win 14072C8C8 (LuaInit 140226226 `mov rcx,[g_lua]`).
inline constexpr uint8_t kLuaPCallKBytes[] = {0x40, 0x53, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83,
                                              0xEC, 0x68, 0x48, 0x8B, 0x05, 0xD7, 0x40, 0x64};
inline constexpr uint8_t kLuaSetTopBytes[] = {0x85, 0xD2, 0x78, 0x34, 0x48, 0x8B, 0x41, 0x20,
                                              0x48, 0x63, 0xD2, 0x48, 0xFF, 0xC2, 0x48, 0xC1};
inline constexpr uint8_t kLuaToLStringBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x49};
inline constexpr uint8_t kLuaLoadFileXBytes[] = {0x40, 0x55, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41,
                                                 0x57, 0x48, 0x8D, 0xAC, 0x24, 0xA0, 0xFE, 0xFF};
inline constexpr uint8_t kGLuaLoadBytes[] = {0x48, 0x8B, 0x0D, 0x9B, 0x66, 0x50, 0x00};
constexpr uint32_t kRvaLuaPCallK = 0x0E4EF0;
constexpr uint32_t kRvaLuaSetTop = 0x0E3B50;
constexpr uint32_t kRvaLuaToLString = 0x0E40E0;
constexpr uint32_t kRvaLuaLoadFileX = 0x0E6CA0;
constexpr uint32_t kRvaGLuaLoad = 0x226226;
constexpr uint64_t kVaGLua = 0x14072C8C8ull;

// --- frame tick ----------------------------------------------------------------------------------
// CBaldurChitin::SynchronousUpdate (lin 15BE60; win 140144250, ported name __acrt_uninitialize_tmpfile
// is wrong): `sub rsp,28h; call CChitin::SynchronousUpdate (1404A6120); add rsp,28h; jmp chWriteInifile`.
// Called once per main-loop iteration by CChitin::Update on the main (game) thread.
inline constexpr uint8_t kFrameTickCallBytes[] = {0xE8, 0xC7, 0x1E, 0x36, 0x00};
constexpr uint32_t kRvaFrameTickCall = 0x144254;
constexpr uint64_t kVaChitinSyncUpdate = 0x1404A6120ull;
// DrawFlip_GL (lin 63C8E0, win 1404B5150) calls SDL_GL_SwapWindow: timed for the hitch lines (the driver can wait there).
inline constexpr uint8_t kSwapCallBytes[] = {0xE8, 0x70, 0x02, 0x02, 0x00};
constexpr uint32_t kRvaSwapCall = 0x4B517B;
constexpr uint64_t kVaSwapWindow = 0x1404D53F0ull;
// CSoundImp::CopyData (lin 66A460; win inlined in ExclusivePlay 140494650) has the samples of a sound decoded into a fresh
// block: its only call of CResWave::CopyWaveData(uchar*) (lin 64DDD0, win 14047D620). Read there: file size +48, ogg flag
// +5C (lin +58), pcm size +60 (lin +5C), file bytes +68.
inline constexpr uint8_t kCopyWaveCallBytes[] = {0xE8, 0x34, 0x8E, 0xFE, 0xFF};
inline constexpr uint8_t kCopyWaveDataBytes[] = {0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x00, 0x04, 0x00, 0x00};
constexpr uint32_t kRvaCopyWaveCall = 0x4947E7, kRvaCopyWaveData = 0x47D620;
// The music's two questions about the file it plays: musicGetFrequency (win 140477590, lin 6DEC70) for a filled buffer, and the stream's
// position (win 140478880, lin 6DC700). Each loads the file's number and calls the getter (audioFrequency win 14047A220, audioTell win
// 14047AA70), which reads table[number - 1] with no check for 0 = no file. The other three users of the number ask for 0 first.
inline constexpr uint8_t kMusicFrequencyCallBytes[] = {0xE9, 0x85, 0x2C, 0x00, 0x00};
inline constexpr uint8_t kMusicTellCallBytes[] = {0xE9, 0xE5, 0x21, 0x00, 0x00};
constexpr uint32_t kRvaMusicFrequencyCall = 0x477596, kRvaMusicTellCall = 0x478886;
constexpr uint32_t kOffWaveFileSize = 0x48, kOffWaveOgg = 0x5C, kOffWavePcmSize = 0x60, kOffWaveData = 0x68;

// --- screens (engines) ---------------------------------------------------------------------------
// CChitin::pActiveEngine at chitin+0x260 (lin CChitin::SynchronousUpdate `this+76` qword;
//   win 1404A6135 `cmp qword [rcx+260h],0`). Screens hang off CBaldurChitin, Windows = Linux - 0x50:
//   start +0x1138 (tolua GetEngineStart win 14045F7BE; lin 0x1188), world +0x1148 (GetEngineWorld
//   win 14045F9CE; lin 0x1198), load +0x1110 (OnContinueGame win 1403459C5; lin 0x1160).
// CScreenStart::OnContinueGame(this) -> bool: lin 40F4C0, win 1403459A0: loads the save named by
//   Baldur.lua 'Game Options','Last Save PST' (GetContinueSaveGameName, "Last Save %s" + campaign).
inline constexpr uint8_t kActiveEngineCmpBytes[] = {0x48, 0x83, 0xB9, 0x60, 0x02, 0x00, 0x00, 0x00};
inline constexpr uint8_t kGetEngineStartBytes[] = {0x48, 0x8B, 0x97, 0x38, 0x11, 0x00, 0x00};
inline constexpr uint8_t kGetEngineWorldBytes[] = {0x48, 0x8B, 0x97, 0x48, 0x11, 0x00, 0x00};
inline constexpr uint8_t kContinueLoadScreenBytes[] = {0x48, 0x8B, 0x0D, 0xAC, 0x68, 0x3E, 0x00, 0x33,
                                                       0xD2, 0x48, 0x8B, 0x89, 0x10, 0x11, 0x00, 0x00};
inline constexpr uint8_t kOnContinueGameBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D,
                                                   0x54, 0x24, 0x38, 0xE8, 0x60, 0xFC, 0xFF, 0xFF};
constexpr uint32_t kRvaActiveEngineCmp = 0x4A6135;
constexpr uint32_t kRvaGetEngineStart = 0x45F7BE;
constexpr uint32_t kRvaGetEngineWorld = 0x45F9CE;
constexpr uint32_t kRvaContinueLoadScreen = 0x3459C5;
constexpr uint32_t kRvaOnContinueGame = 0x3459A0;
constexpr uint32_t kOffChitinActiveEngine = 0x260;
// The multiplayer screens' TimerAsynchronousUpdate, used to tell them by their vtable: slot +0x1A0, which
//   CChitin::AsynchronousUpdate calls (win 1404A3020 `[rax+1A0h]`; vtable of CScreenConnection at 14063DC28; lin slot +0x1A8).
//   CScreenConnection: lin 3C2830, win 140315AE0. CScreenMultiPlayer: lin 409020, win 140340EE0.
inline constexpr uint8_t kConnectionAsyncBytes[] = {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x40,
                                                    0x33, 0xF6, 0x48, 0x8B, 0xD9, 0x39, 0xB1, 0x00, 0x07, 0x00, 0x00};
inline constexpr uint8_t kLobbyAsyncBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x48,
                                               0x83, 0xEC, 0x40, 0x48, 0x8B, 0x05, 0x86, 0xB3, 0x3E, 0x00};
constexpr uint32_t kRvaConnectionAsync = 0x315AE0;
constexpr uint32_t kRvaLobbyAsync = 0x340EE0;
constexpr uint32_t kOffEngineVtAsync = 0x1A0;
constexpr uint32_t kOffChitinStartScreen = 0x1138;
constexpr uint32_t kOffChitinWorldScreen = 0x1148;
constexpr uint32_t kOffChitinLoadScreen = 0x1110;

// --- creatures (turn-based combat) ---------------------------------------------------------------
// Object array (lin CGameObjectArray::GetDeny 362B80): 16-byte entries {u16 seq, pad, CGameObject* at +8},
// id = (index << 16) | seq. Windows (CInfGame::CanRestParty win 1402D28B0): m_pArray 14072D860
// (1402D2910 lea r8), m_maxArrayIndex i16 14072D854 (1402D2965), m_nextObjectId i16 14072D858 (1402D297B).
// Party: CInfGame +0xA200 i32 ids[6], +0xA218 i16 count (1402D294C, 1402D2917).
// Sprite (Windows offsets; the CGameSprite layout DRIFTS from Linux past ~0x1000):
//   +0x0C/+0x10 pos x,y and +0x18 CGameArea* (1402D29CF/1402D29AA); +0x38 EA (CGameSprite::Enemy
//   140408B14); +0x48 id (140408BED); +0x348 queued-action count (GetNextAction 140172D31);
//   +0x3F0 current action id, 0 = none (ClearAI 140404BC6..); alive = !(state & 0x800) where
//   state = *(u32*)(sprite + (*(i32*)(sprite+0x4BBC) ? 0xFE8 : 0x1C98)) (CGameSprite::Animate 1403FB520).
inline constexpr uint8_t kObjArrayLeaBytes[] = {0x4C, 0x8D, 0x05, 0x49, 0xAF, 0x45, 0x00};
inline constexpr uint8_t kObjMaxCmpBytes[] = {0x66, 0x39, 0x05, 0xE8, 0xAE, 0x45, 0x00};
inline constexpr uint8_t kObjNextCmpBytes[] = {0x66, 0x39, 0x0D, 0xD6, 0xAE, 0x45, 0x00};
inline constexpr uint8_t kPartyCountBytes[] = {0x41, 0x0F, 0xB7, 0x8C, 0x24, 0x18, 0xA2, 0x00, 0x00};
inline constexpr uint8_t kPartyIdsBytes[] = {0x41, 0x8B, 0x8C, 0x84, 0x00, 0xA2, 0x00, 0x00};
inline constexpr uint8_t kSpriteAreaBytes[] = {0x49, 0x8B, 0x46, 0x18};
inline constexpr uint8_t kSpritePosBytes[] = {0x4D, 0x8B, 0x66, 0x0C};
inline constexpr uint8_t kAnimateBytes[] = {0x83, 0xB9, 0xBC, 0x4B, 0x00, 0x00, 0x00, 0xB8, 0xE8, 0x0F, 0x00,
                                            0x00, 0xBA, 0x98, 0x1C, 0x00, 0x00, 0x0F, 0x44, 0xC2, 0x8B, 0x04,
                                            0x08, 0xC1, 0xE8, 0x0B, 0xF7, 0xD0, 0x83, 0xE0, 0x01, 0xC3};
inline constexpr uint8_t kEnemyEaBytes[] = {0x0F, 0xB6, 0x05, 0x57, 0x67, 0x21, 0x00, 0x48, 0x8B, 0xF9, 0x88, 0x41, 0x38};
inline constexpr uint8_t kEnemyIdBytes[] = {0x8B, 0x57, 0x48};
inline constexpr uint8_t kQueueCountBytes[] = {0x44, 0x39, 0xA1, 0x48, 0x03, 0x00, 0x00};
inline constexpr uint8_t kClearAICurActionBytes[] = {0x0F, 0xB7, 0x05, 0xD3, 0x75, 0x32, 0x00, 0x48, 0x8D, 0x8F, 0xF8,
                                                     0x03, 0x00, 0x00, 0x66, 0x89, 0x87, 0xF0, 0x03, 0x00, 0x00};
constexpr uint32_t kRvaObjArrayLea = 0x2D2910, kRvaObjMaxCmp = 0x2D2965, kRvaObjNextCmp = 0x2D297B;
constexpr uint32_t kRvaPartyCount = 0x2D2917, kRvaPartyIds = 0x2D294C;
constexpr uint32_t kRvaSpriteArea = 0x2D29AA, kRvaSpritePos = 0x2D29CF;
constexpr uint32_t kRvaAnimate = 0x3FB520, kRvaEnemyEa = 0x408B0A, kRvaEnemyId = 0x408BED;
constexpr uint32_t kRvaQueueCount = 0x172D31, kRvaClearAICurAction = 0x404BC6;
constexpr uint64_t kVaObjArray = 0x14072D860ull, kVaObjMax = 0x14072D854ull, kVaObjNext = 0x14072D858ull;
constexpr uint32_t kOffGamePartyIds = 0xA200, kOffGamePartyCount = 0xA218;

// --- big party (src/engine/party.cpp; sites/patches: party_sites.h) ---------------------------
// CBaldurChitin::Init 14014126E `call sub_1402CEE40` = the CInfGame ctor (lin CInfGame::CInfGame 39A030,
// only caller CBaldurChitin::Init 157800 L134): after it the new arrays get -1 (the ctor fills the old ones).
inline constexpr uint8_t kGameCtorCallBytes[] = {0xE8, 0xCD, 0xDB, 0x18, 0x00};
// CInfGame::DestroyGame (lin 385110 / win 1402D7600): clears fixed slots 0..5 with three qword stores
// (1402D7887..); we clear 6..8 after it. Prologue: 3 x mov [rsp+x], reg (15 bytes, no RIP-relative).
inline constexpr uint8_t kDestroyGameBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18,
                                                0x48, 0x89, 0x7C, 0x24, 0x20, 0x55, 0x41, 0x54};
// CMultiplayerSettings::GetCharacterControlledByPlayer (lin 2ACB20 / win 140245C20): i32[6] at +0x50;
// outside a session slots 6..8 ask for slot 0. Prologue push rbx; sub rsp,20h (6 bytes) + movsxd rax, edx.
inline constexpr uint8_t kGetControlledBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x63, 0xC2, 0x45};
constexpr uint32_t kRvaGameCtorCall = 0x14126E, kRvaDestroyGame = 0x2D7600, kRvaGetControlled = 0x245C20;
// The big party in multiplayer (engine/party_net.cpp). The party order: CBaldurMessage::CharacterPartyOrderAnnounce (win 140146670),
// ...Request (1401469F0), On...Announce (14014A620), On...Request (14014A810): all four replaced, they pack six slots by hand.
// They call SendFullSettingsToClients (140153AC0), CNetwork's typed send (1404935A0, ported name OnDialogRequestToServer: to, flags,
// two kind bytes, data, size), CGameRemoteObjectArray::Find (1402D9D10) and CInfGame::UpdateCharacterPartyOrder (1402FBED0).
// The settings: Marshal (140245F70, ported name InitializeSettings) and Unmarshal (140247160: this, message, its size in r8d).
// CScreenLoad::LoadGame's calls of 140246FA0 (every slot = the host, a copy kept) and 140246690 (the copy back).
// CBaldurChitin::Init's call of the CScreenMultiPlayer constructor (1401411BF; the object is grown by party_patches.tsv).
inline constexpr uint8_t kOrderAnnounceBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x55, 0x57, 0x41, 0x54};
inline constexpr uint8_t kOrderRequestBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
inline constexpr uint8_t kOnOrderBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B, 0x05};
inline constexpr uint8_t kSettingsReadBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr uint8_t kKeepCallBytes[] = {0xE8, 0xB5, 0xD3, 0xF0, 0xFF};
inline constexpr uint8_t kBackCallBytes[] = {0xE8, 0x8E, 0xCA, 0xF0, 0xFF};
inline constexpr uint8_t kLobbyCtorCallBytes[] = {0xE8, 0xDC, 0xC3, 0x1F, 0x00};
inline constexpr uint8_t kDemandSlotBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48};
inline constexpr uint8_t kClearSlotBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x40};
inline constexpr uint8_t kRemoteFindBytes[] = {0x41, 0x8B, 0xC0, 0x41, 0xBA, 0xFF, 0x7F, 0x00, 0x00, 0xC1, 0xF8, 0x10, 0x66, 0x41, 0x23, 0xC2};
inline constexpr uint8_t kNetSendTypedBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41};
inline constexpr uint8_t kSendFullSettingsBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0x05, 0xA3};
inline constexpr uint8_t kResetPickPartyBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x56, 0x41, 0x54, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20};
inline constexpr uint8_t kOperatorNewBytes[] = {0xE9, 0xBF, 0x02, 0x00, 0x00};
inline constexpr uint8_t kOperatorDeleteBytes[] = {0xE9, 0xDB, 0xCC, 0xF6, 0xFF};
constexpr uint32_t kRvaOrderAnnounce = 0x146670, kRvaOrderRequest = 0x1469F0, kRvaOnOrderAnnounce = 0x14A620, kRvaOnOrderRequest = 0x14A810;
constexpr uint32_t kRvaSettingsPack = 0x245F70, kRvaSettingsRead = 0x247160, kRvaKeepCall = 0x339BE6, kRvaBackCall = 0x339BFD;
constexpr uint32_t kRvaLobbyCtorCall = 0x1411BF, kRvaDemandSlot = 0x147390, kRvaClearSlot = 0x2D6D20, kRvaRemoteFind = 0x2D9D10;
constexpr uint32_t kRvaNetSendTyped = 0x4935A0, kRvaSendFullSettings = 0x153AC0, kRvaResetPickParty = 0x362F70;
constexpr uint32_t kRvaOperatorNew = 0x57FDB4, kRvaOperatorDelete = 0x4E8140, kRvaUpdatePartyOrder = 0x2FBED0;
// Message kinds 'p' 'R' 'A' (.rdata 14062D605..607), send flags (14065C7B0 everybody, 14065C7B4 must arrive), header size
// (14065C7BC = 3), CString's empty text (1407210B0): read by the four order functions above.
constexpr uint64_t kVaMsgParty = 0x14062D605, kVaMsgPartyRequest = 0x14062D606, kVaMsgPartyAnnounce = 0x14062D607;
constexpr uint64_t kVaNetToAll = 0x14065C7B0, kVaNetMustArrive = 0x14065C7B4, kVaNetHeader = 0x14065C7BC, kVaEmptyCString = 0x1407210B0;
// g_pChitin +0x438 the host's place among the players, +0x3E0 their names (CString[6]) (win 140146AE0.., 1403410FA);
// CBaldurChitin +0x1618 its CBaldurMessage (win 1403410A5).
constexpr uint32_t kOffChitinHostIndex = 0x438, kOffChitinPlayerNames = 0x3E0, kOffChitinBaldurMessage = 0x1618;
// CInfGame: +0xA0E8 CGameRemoteObjectArray, +0xA260 / +0xA268 who wants to join (8 bytes each, id first / u8 count), +0xA278 the
// same count for the Reform Party screen (win 14014A7A4); CScreenWorld +0xC54 that screen is open, +0xAF0 its list's length.
constexpr uint32_t kOffGameRemoteObjects = 0xA0E8, kOffGameJoinList = 0xA260, kOffGameJoinCount = 0xA268, kOffGamePickCount = 0xA278;
constexpr uint32_t kOffWorldPickOpen = 0xC54, kOffWorldPickCount = 0xAF0;
// CMultiplayerSettings (CInfGame +0x78D8) with nine slots: player i32 +0x50, ready +0x74, status +0x7D (the engine's six: +0x68,
// +0x6E); +0x91 / +0xC0 = a guest may ask for characters (win 14024739A..1402473AB).
constexpr uint32_t kOffGameMpSettings = 0x78D8, kOffMpControlled = 0x50, kOffMpReady = 0x74, kOffMpStatus = 0x7D;
constexpr uint32_t kOffMpStarted = 0x91, kOffMpInArea = 0xC0;
// CScreenMultiPlayer grown 0x850 -> 0x928: 27 CStrings (player, name, portrait x 9) from +0x850.
constexpr uint32_t kOffLobbyTexts = 0x850, kSizeLobby = 0x928;
// CInfGame::AddCharacterToParty's `cmp word [rbx+0A218h], limit` (win 1402D0AC2): the byte that says when the party is full.
constexpr uint32_t kRvaPartyFullByte = 0x2D0AC9;
// Trigger probe (PSTF_Trigger): CAITrigger::CAITrigger(short id, int param1) (lin 608BA0 / win 14013E7C0;
// layout from win 14013E700: +0 u16 id, +8 CAIObjectType whose +0 is the name CString, size 0x40),
// CGameAIBase::EvaluateStatusTrigger(CAITrigger const&) (lin 186C30 / win 1401656B0) and the CString
// assign the ctor uses for its strings (win 140484490, called with "" at 14013E776; null-checks rdx).
inline constexpr uint8_t kTriggerCtorBytes[] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48,
                                                0x89, 0x68, 0x10, 0x48, 0x89, 0x70, 0x18, 0x57};
inline constexpr uint8_t kEvalTriggerBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57,
                                                0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr uint8_t kCStringAssignBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B,
                                                  0xD9, 0x48, 0x85, 0xD2, 0x75, 0x15, 0x33, 0xC0};
// CInfGame::Marshal (lin 365550 / win 1402E78F0) zeroes its stack CGameSaveCharacter entries 1..5 with
// memset(entry, 0, 0x160); the last call (entry 5, 1402E799B) also zeroes entries 6..8 (frame grown,
// party_patches.tsv). Target 140583160 = memset (ported name CItem::GetMaxUsageCount is wrong).
inline constexpr uint8_t kMarshalMemsetCallBytes[] = {0xE8, 0xC0, 0xB7, 0x29, 0x00};
constexpr uint32_t kRvaMarshalMemsetCall = 0x2E799B;
// CInfGame::Marshal entry (lin 365550 / win 1402E78F0): mov [rsp+20h],rbx; push rbp/rsi/rdi/r12..r15
// (16 bytes, position independent; the frame patches start at 1402E7900). Hooked for the party save guard.
inline constexpr uint8_t kGameMarshalBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57,
                                                0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
constexpr uint32_t kRvaGameMarshal = 0x2E78F0;
// CGameDialogReply::Pick (lin 62E820 L58-59 / win 1401AE470): the reply's action text (CString +0xB8) is
// copied (win 1401AE51D) and parsed by CAIScriptFile::ParseResponseString(file, CString*) (lin 607B50 /
// win 14013A940: Clear, NewResponse(100), split on '\n'; ported name "CString::operator=" is wrong) at
// 1401AE52D. Redirected to extend Player1..6 series to the members past the 6th (party_rules.h).
inline constexpr uint8_t kPickParseCallBytes[] = {0xE8, 0x0E, 0xC4, 0xF8, 0xFF};
constexpr uint32_t kRvaPickParseCall = 0x1AE52D;
// The same function keeps the parsed actions: reply dword +0xC0 (1 = not parsed yet) is cleared after the first
// pick (lin 62E820 `*((_DWORD *)this + 48) = 0`, win 1401AE653 mov [rbx+0C0h], r14d; its only reader is
// 1401AE4F0) and stays so while the DLG is cached. NOPed with the redirect above: the members named in an
// extended list must be those of this pick. CAIResponse::Set (win 14012CCC0) empties the old list first.
inline constexpr uint8_t kPickParsedStoreBytes[] = {0x44, 0x89, 0xB3, 0xC0, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaPickParsedStore = 0x1AE653;
// Banters: CScreenWorld::HandleInteraction (lin 425E80 / win 140359350) runs when world time (+0x7820) %
// INTERACTION_FREQUENCY (.data dword 14071F5E8, 600 on disk) == 0 and rand()*100>>15 <= INTERACTION_PROBABILITY
// (14071F5EC, 10); it picks a party member by order slot below the count (win 140359503..140359530, the order
// read at 140359511 is a party site) other than the last one, kept at CScreenWorld +0xA84 (win 14035953C,
// lin this+673). Probe PSTF_Banter only.
constexpr uint64_t kVaInteractionFrequency = 0x14071F5E8, kVaInteractionProbability = 0x14071F5EC;
constexpr uint32_t kOffWorldLastInteractor = 0xA84;
// CAIGroup::GetOffsets(short formation, short angle, uchar party) (lin 5D92D0 / win 140125720): formation
// points for party moves, max(selected +0x20, 7) of them; read per party slot by area moves. Hooked to
// fill points 7 and 8 (buffer doubled by the patch at 14012577F). Prologue: mov [rsp+8],rbx; mov [rsp+10h],dx.
inline constexpr uint8_t kGetOffsetsBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x66, 0x89, 0x54,
                                               0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41};
constexpr uint32_t kRvaGetOffsets = 0x125720;
// CAIGroup::GetFacings(short formation, short angle) (lin 5D9B70 / win 140125340): int16[selected] facings,
// 7-entry tables, a member past the 7th keeps its own facing (+0x446E) + the angle. Hooked for the 8th
// ([party] formation8). Prologue: push rbx/rbp/rsi/rdi/r12/r13/r15 (11 bytes), sub rsp,30h.
inline constexpr uint8_t kGetFacingsBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
                                               0x55, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30};
constexpr uint32_t kRvaGetFacings = 0x125340;
// CAIGroup::RotateOffsets(CPoint*, short count, short angle) (lin 5D9180 / win 140128700): the rotation
// GetOffsets inlines (win 140125720 L183-199: same sqrtf/acos/cos/sin). Called for our 8th point.
inline constexpr uint8_t kRotateOffsetsBytes[] = {0x4C, 0x8B, 0xDC, 0x41, 0x56, 0x41, 0x57, 0x48,
                                                  0x81, 0xEC, 0x88, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaRotateOffsets = 0x128700;
// CAIGroup::GroupSetTarget(CPoint target, int add, short formation, CPoint drag) (lin 5DDC80 / win
// 140127320; the ground click CGameArea::OnActionButtonClickGround lin 1B4760 / win 14019BC10 calls it
// with CInfGame +0xB56C formation, drag -1). Probe PSTF_GroupMove only.
inline constexpr uint8_t kGroupSetTargetBytes[] = {0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x53, 0x56,
                                                   0x41, 0x55, 0x41, 0x57};
constexpr uint32_t kRvaGroupSetTarget = 0x127320;
constexpr uint32_t kOffGameFormation = 0xB56C;  // CInfGame i16 (Lua SetFormation lin 5D0800 / win 1404620D0)
// Save probe (PSTF_CanSave): CInfGame::CanSaveGame(uint& reason, uchar, uchar, uchar) lin 369B50 / win 1402D2EB0.
inline constexpr uint8_t kCanSaveGameBytes[] = {0x40, 0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x30,
                                                0x41, 0x0F, 0xB6, 0xF0, 0x48, 0x8B, 0xFA, 0x48};
constexpr uint32_t kRvaCanSaveGame = 0x2D2EB0;
constexpr uint32_t kRvaTriggerCtor = 0x13E7C0, kRvaEvalTrigger = 0x1656B0, kRvaCStringAssign = 0x484490;
constexpr uint32_t kOffSpritePos = 0x0C, kOffSpriteArea = 0x18, kOffSpriteEa = 0x38, kOffSpriteId = 0x48;
constexpr uint32_t kOffSpriteQueueCount = 0x348, kOffSpriteCurAction = 0x3F0;
// Action queue (PSTF_Queue, turn-end "drops queued" log): CGameAIBase's CPtrList at sprite +0x330 (GetNextAction
// lin 183B00 / win 140172D3E `lea rax,[rcx+330h]` before CPtrList::RemoveHead); MFC layout {vptr, head +0x338,
// tail +0x340, count +0x348}; node {next, prev, CAIAction* data}; data +0 = u16 action id (140172D50).
inline constexpr uint8_t kQueueListBytes[] = {0x48, 0x8D, 0x81, 0x30, 0x03, 0x00, 0x00};
// Fields and slots that differ between the two games and are read by one function each (Linux: tools/linux_symbols.tsv).
constexpr uint32_t kVtSetCurrAction = 0x120;  // CGameSprite's vtable: SetCurrAction (win 140404BC0)
constexpr uint32_t kOffSpriteActive = 0x3904;  // four dwords: the flags AIUpdate reads (probe only)
constexpr uint32_t kOffSpritePersist = 0x4770;  // a list of persistent effects (count probe)
// One of them (node +0x10): +0xC set = HandlePersistantEffects takes it out unrun (win 140413BF0, lin 4A46D0), +0x14 who put it
// there, +0x28 its ticks left, copied from its effect each time that is applied (CGameEffectPoison::ApplyEffect).
// The regenerated list (sprite +0x18D8: poison, disease) hands its own running count of calls (+0x38) to every one of its
// effects before each update, and they pulse at each 15th (win 14024EB60, 1401BC320; lin 2B94F0).
constexpr uint32_t kOffPersistRegenCount = 0x18D8 + 0x38;
constexpr uint32_t kOffPersistGone = 0xC, kOffPersistSource = 0x14, kOffPersistLeft = 0x28;
constexpr uint32_t kOffSpriteCastBusy = 0x46AC;  // SpellPST: a cast is in progress (lin 4CDDC0)
constexpr uint32_t kOffSpriteAura = 0x46A8;  // the casting aura counter, word (lin 4CDDC0)
constexpr uint32_t kOffSpriteCastRun = 0x46B0;  // a cast is running (lin 4CDDC0)
constexpr uint32_t kOffSpriteCurSpell = 0x47F8;  // the CSpell being cast (lin 4CDDC0 l.202)
constexpr uint32_t kOffProjTarget = 0x6C;  // CProjectile: target id
constexpr uint32_t kOffChitinInventory = 0x1100;  // CBaldurChitin::Init 157800: this[554]
constexpr uint32_t kOffChitinMap = 0x1118;  // CBaldurChitin::Init 157800: this[557]
constexpr uint32_t kRvaQueueList = 0x172D3E, kOffSpriteQueueHead = 0x338;
// Script timers (StartTimer / TimerActive; PSTF_Timers): CPtrList at sprite +0x3A8, head +0x3B0 (CGameAIBase::
// CheckTimers lin 1912E0 this+118*8 / win 140164C0A `mov rbx,[rcx+3B0h]`); node data {i32 seconds left, u8 timer id}.
// CheckTimers(1) runs from ProcessAI once every 15 of the creature's own AI updates: held creatures' timers stand still.
inline constexpr uint8_t kTimerListBytes[] = {0x48, 0x8B, 0x99, 0xB0, 0x03, 0x00, 0x00};
constexpr uint32_t kRvaTimerList = 0x164C0A, kOffSpriteTimerHead = 0x3B0;
// Memorised spells (engine::HasMemorizedSpells): CPtrLists of 0x38 bytes, one per spell level, the same layout as the
// action queue's (count at +0x18). Priest 7 levels at sprite +0xC00 (GetMemorizedSpellPriest lin 51A6D0 / win 1403C8B10
// `add rcx, 0C00h; imul rdx, rax, 38h`), mage 9 at +0xD88 (GetMemorizedSpellMage lin 51A710 / win 1403C8AE0), innate 1
// at +0xF80 (not read: a vargouille's kiss is no spell book).
inline constexpr uint8_t kMemPriestBytes[] = {0x48, 0x81, 0xC1, 0x00, 0x0C, 0x00, 0x00};
inline constexpr uint8_t kMemMageBytes[] = {0x48, 0x81, 0xC1, 0x88, 0x0D, 0x00, 0x00};
constexpr uint32_t kRvaMemPriest = 0x3C8B17, kRvaMemMage = 0x3C8AE7;
constexpr uint32_t kOffSpriteMemPriest = 0xC00, kOffSpriteMemMage = 0xD88, kPtrListSize = 0x38;
constexpr uint32_t kOffSpriteMemInnate = 0xF80;  // right after the mage lists (0xD88 + 9 * 0x38)
constexpr uint32_t kOffActionActee = 0x20;  // CAIAction: the CAIObjectType it acts on (OrderAt)
// CGameAIBase::CheckTimers(int seconds) itself (lin 1912E0 / win 140164BF0): every script timer -= seconds; one at
// <= 0 sets TIMEREXPIRED and is removed. ProcessAI calls it with 1 every 15 of the creature's AI updates; tbc calls it
// at a creature's turn start with the round time its turn did not run (round_rules.h TimerCatchUp).
inline constexpr uint8_t kCheckTimersBytes[] = {0x4C, 0x8B, 0xDC, 0x53, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x70};
constexpr uint32_t kRvaCheckTimers = 0x164BF0;
// CGameSprite::ClearAI win 140404BB6: `lea rdx, CAIAction::NULL_ACTION (14072C1A0); mov rcx, rdi; call [rax+120h]`
// (SetCurrAction, lin 4A54C0; ClearAI lin 4A5320 passes &CAIAction::NULL_ACTION). engine::EndCurrentAction calls the
// same slot with the same object: the running action ends, the queue stays (a Wait before a real action is skipped).
inline constexpr uint8_t kSetNullActionBytes[] = {0x48, 0x8D, 0x15, 0xE3, 0x75, 0x32, 0x00, 0x48,
                                                  0x8B, 0xCF, 0xFF, 0x90, 0x20, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaSetNullAction = 0x404BB6, kRvaNullAction = 0x72C1A0;
constexpr uint64_t kVaNullAction = 0x14072C1A0ull;  // the object itself; on Linux kRvaNullAction is an instruction that takes its address
constexpr uint32_t kOffSpriteStatsSel = 0x4BBC, kOffSpriteStatsA = 0xFE8, kOffSpriteStatsB = 0x1C98;
constexpr uint32_t kStateDead = 0x800;
// Current HP i16 at sprite+0x574 (CGameSprite::FloatingHP "%d/%d": lin this+698*2, win 14043A900).
inline constexpr uint8_t kHpBytes[] = {0x44, 0x0F, 0xBF, 0x86, 0x74, 0x05, 0x00, 0x00};
constexpr uint32_t kRvaHp = 0x43A900, kOffSpriteHp = 0x574;
// Current target id i32 at sprite+0x4940 (CGameSprite::UpdateTarget, vtable slot 28: lin 4A5180 this+4682*4 = +0x4928,
// win 140435E60 `cmp [rcx+4940h], eax`), set when an action resolves its target (CGameAIBase::GetTargetShare), -1 = none.
inline constexpr uint8_t kTargetIdBytes[] = {0x39, 0x81, 0x40, 0x49, 0x00, 0x00};
constexpr uint32_t kRvaTargetId = 0x435E78, kOffSpriteTargetId = 0x4940;

// CGameSprite vtable (win 140649328; lin _ZTV11CGameSprite E57298). Windows slot = Linux slot - 1
// around AIUpdate/ProcessAI (one MSVC deleting dtor vs two GCC dtors); slots 29..34 do NOT map 1:1.
//   slot 3 AIUpdate 1403B4330, slot 35 (+0x118, VA 140649440) ProcessAI 140421830 (lin slot 36).
constexpr uint64_t kVaSpriteVtable = 0x140649328ull;
inline constexpr uint8_t kSlotProcessAIBytes[] = {0x30, 0x18, 0x42, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotProcessAI = 0x649440;
inline constexpr uint8_t kProcessAIBytes[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55, 0x48,
                                              0x8D, 0x6C, 0x24, 0xF0, 0x48, 0x81, 0xEC, 0x10};
constexpr uint32_t kRvaProcessAI = 0x421830;
// CGameSprite::ProcessPendingTriggers(int) (lin 4A24B0 vtable slot 54 +0x1B0 / win 140425D30, slot at win 1406494D0 =
// vtbl +0x1A8): takes the next queued action when the current one is done (+0x3E8), runs instant actions
// (ResolveInstants) and the script for pending triggers, outside ProcessAI. tbc holds it like ProcessAI.
inline constexpr uint8_t kSlotPendingTriggersBytes[] = {0x30, 0x5D, 0x42, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotPendingTriggers = 0x6494D0, kRvaPendingTriggers = 0x425D30;
// Sprite +0x3E8 = "the current action is done, take the next" (ProcessPendingTriggers win 140425E55
// `cmp dword ptr [rdi+3E8h], 0` -> SetCurrAction(GetNextAction), then cleared; lin 4A24B0 this+250*4).
inline constexpr uint8_t kActionDoneBytes[] = {0x83, 0xBF, 0xE8, 0x03, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaActionDone = 0x425E55, kOffSpriteActionDone = 0x3E8;
// CGameSprite::AIUpdate calls CGameSprite::AIUpdateWalk (lin 51FFA0, win 1403B6D20) at two sites; void.
inline constexpr uint8_t kWalkCall1Bytes[] = {0xE8, 0x0A, 0x0B, 0x00, 0x00};
inline constexpr uint8_t kWalkCall2Bytes[] = {0xE8, 0x9C, 0x05, 0x00, 0x00};
constexpr uint32_t kRvaWalkCall1 = 0x3B6211, kRvaWalkCall2 = 0x3B677F;
constexpr uint64_t kVaAIUpdateWalk = 0x1403B6D20ull;
// CGameSprite::ClearAI(uchar) lin 4A5320, win 140404B90 (vtable slot 31): ClearActions(0) via +0xC8,
//   ClearTriggers, SetCurrAction(NULL_ACTION 14072C1A0) via +0x120, resets +0x3F0.
inline constexpr uint8_t kClearAIBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                            0xEC, 0x20, 0x48, 0x8B, 0x01, 0x0F, 0xB6, 0xDA};
// CGameSprite::DropPath lin 505F80, win 1403C4280: frees the path at +0x4470 (lin +0x4458).
inline constexpr uint8_t kDropPathBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B,
                                             0xD9, 0x48, 0x8B, 0x89, 0x70, 0x44, 0x00, 0x00};
// CGameSprite::Enemy (action Enemy()) lin 4AEA80, win 140408B00: EA := ENEMY the engine's way.
inline constexpr uint8_t kEnemyBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83,
                                          0xEC, 0x40, 0x0F, 0xB6, 0x05, 0x57, 0x67, 0x21};
constexpr uint32_t kRvaClearAI = 0x404B90, kRvaDropPath = 0x3C4280, kRvaEnemy = 0x408B00;
// CGameSprite::UnapplySpell(CResRef const&) lin 523AC0, win 1403ED230: removes every effect whose parent resref is
// the spell from both effect lists (CGameEffectList::RemoveAllEffectsFromSourceRes on +0x4718 and +0x46C8, each
// effect's own OnRemove). Test helper: the all-spells suite resets its caster between spells.
inline constexpr uint8_t kUnapplySpellBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                 0xEC, 0x20, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0xDA};
constexpr uint32_t kRvaUnapplySpell = 0x3ED230;
// luaL_loadstring lin 6A58A0, win 1400E7380 (LuaInit calls it at 140226240 for "C = CLUAConsole:new()").
inline constexpr uint8_t kLuaLoadStringBytes[] = {0x48, 0x83, 0xEC, 0x58, 0x48, 0x8B, 0x05, 0x4D,
                                                  0x1C, 0x64, 0x00, 0x48, 0x33, 0xC4, 0x48, 0x89};
constexpr uint32_t kRvaLuaLoadString = 0x0E7380;

// --- turn-based HUD -------------------------------------------------------------------------
// uiLoadMenu (lin 581790 uiLoadMenu(CResText*), win 140459E00; the port named it lua_type and gave
// the name uiLoadMenu to its tokenizer 140456630). After CRes::Demand it copies the UI.MENU text
// (CString at CResText+0x58) with `call 1404842C0` (CString copy ctor) at 140459EC3, takes the char*,
// releases the copy and tokenizes the text. We redirect that copy to append our menus.
inline constexpr uint8_t kMenuCopyCallBytes[] = {0xE8, 0xF8, 0xA3, 0x02, 0x00};
constexpr uint32_t kRvaMenuCopyCall = 0x459EC3;
constexpr uint64_t kVaCStringCopy = 0x1404842C0ull;
// CString::CString(char const*) lin 69BED0, win 140484330 (afxPchNil, strlen, AllocBuffer, memmove).
inline constexpr uint8_t kCStringCtorBytes[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                0xEC, 0x20, 0x48, 0x8B, 0x05, 0x6F, 0xCD, 0x29};
constexpr uint32_t kRvaCStringCtor = 0x484330;
// Bestiary index: CGameAnimationTypePlanescapeCharacter +0x1D0C (lin SetNewAnimation reads the
// animation INI key "bestiary"; Render/RenderLarge call SetBestiaryKnown(it)). Ctor win 14038042C:
// lea rax, vtbl (1406470B0) ... mov [rsi+1D0Ch], edi (-1).
inline constexpr uint8_t kAnimVtblLeaBytes[] = {0x48, 0x8D, 0x05, 0x7D, 0x6C, 0x2C, 0x00};
inline constexpr uint8_t kAnimBestiaryBytes[] = {0x89, 0xBE, 0x0C, 0x1D, 0x00, 0x00};
constexpr uint32_t kRvaAnimVtblLea = 0x38042C, kRvaAnimBestiary = 0x380487;
constexpr uint64_t kVaAnimPstVtable = 0x1406470B0ull;
constexpr uint32_t kOffAnimBestiary = 0x1D0C;
// Sprite -> animation type pointer: CGameAIBase::GetTargetShareType win 14017358E
// mov rcx,[rdi+3950h] (lin this+1831*8 = +0x3938) then vtable +192 GetPersonalSpace.
inline constexpr uint8_t kSpriteAnimBytes[] = {0x48, 0x8B, 0x8F, 0x50, 0x39, 0x00, 0x00};
constexpr uint32_t kRvaSpriteAnim = 0x17358E, kOffSpriteAnim = 0x3950;
// Max HP i16 in the derived stats (FloatingHP "%d/%d" win 14043A908: sel ? +0xFEC : +0x1C9C).
inline constexpr uint8_t kMaxHpBytes[] = {0xB9, 0x9C, 0x1C, 0x00, 0x00, 0xB8, 0xEC, 0x0F, 0x00, 0x00};
constexpr uint32_t kRvaMaxHp = 0x43A908, kOffSpriteMaxHpA = 0xFEC, kOffSpriteMaxHpB = 0x1C9C;
// Name strref (CGameSprite::GetNameRef lin 521CB0 this+342*4, win 1403C93F4 mov eax,[rcx+558h]).
inline constexpr uint8_t kNameRefBytes[] = {0x8B, 0x81, 0x58, 0x05, 0x00, 0x00, 0x83, 0xF8, 0xFF};
constexpr uint32_t kRvaNameRef = 0x3C93F4, kOffSpriteNameRef = 0x558;
// Walk path (CGameSprite::AIUpdateWalk lin 51FFA0, win 1403B6D20): int cells at +0x4470
// (1403B718E), next index i16 +0x44F0 vs count i16 +0x4478 (1403B71FA). Cell c: x = c % GRID_ACTUALX,
// y = GRID_ACTUALY - 1 - c / GRID_ACTUALX; point = (x*SX + SX/2, y*SY + SY/2) (1403B72E8..1403B732D).
inline constexpr uint8_t kPathPtrBytes[] = {0x4C, 0x8B, 0x8E, 0x70, 0x44, 0x00, 0x00};
inline constexpr uint8_t kPathIndexBytes[] = {0x0F, 0xB7, 0x8E, 0xF0, 0x44, 0x00, 0x00,
                                              0x66, 0x3B, 0x8E, 0x78, 0x44, 0x00, 0x00};
inline constexpr uint8_t kGridXBytes[] = {0x0F, 0xBF, 0x0D, 0x9D, 0x72, 0x27, 0x00};
inline constexpr uint8_t kGridYBytes[] = {0x44, 0x0F, 0xBF, 0x15, 0x99, 0x72, 0x27, 0x00};
inline constexpr uint8_t kGridSxBytes[] = {0x0F, 0xB6, 0x05, 0x82, 0x72, 0x27, 0x00};
constexpr uint32_t kRvaPathPtr = 0x3B718E, kRvaPathIndex = 0x3B71FA;
constexpr uint32_t kRvaGridX = 0x3B72E8, kRvaGridY = 0x3B72EF, kRvaGridSx = 0x3B72FF;
constexpr uint32_t kOffSpritePath = 0x4470, kOffSpritePathIndex = 0x44F0, kOffSpritePathCount = 0x4478;
// Bumping state of a sprite (CGameSprite::AIUpdate win 1403B4330 after its CheckBumpable call 1403B539B; lin 53A510
// L842..L1994, Linux +4 bytes less): +0x4644 dword = the bumpable flag its search-map footprint was added with
// (CSearchBitmap::AddObject a5: 1 = counted in the 0x0E bits, dear ground to the path search; 0 = the 0x70
// bits, terrain[8]), +0x4648 byte = bump-back counter (5 after a push, walks back), +0x4658 dword = blocked-step
// wait counter (AIUpdateWalk lin 51FFA0 L811: a party walker waits up to 24 ticks for an occupant to go),
// +0x4FF8 dword = footprint is in the search map, +0x442C = position before the last step (a blocked step goes
// back there, AIUpdateWalk L817).
constexpr uint32_t kOffSpriteBumpable = 0x4644, kOffSpriteBumpBack = 0x4648, kOffSpriteBumpWait = 0x4658;
constexpr uint32_t kOffSpriteInSearch = 0x4FF8, kOffSpriteLastPos = 0x442C;
constexpr uint64_t kVaGridActualX = 0x14062E58Cull, kVaGridActualY = 0x14062E590ull;
constexpr uint64_t kVaGridSquareX = 0x14062E588ull, kVaGridSquareY = 0x14062E589ull;
// World -> UI point, as CGameAreaNotes::UpdateButtonPositions (lin 1C1920, win 1401A5B94):
// area = game[+0xA180 + 8 * byte game[+0xA178]]; CInfinity at area+0x5D8;
// CInfinity::GetScreenCoordinates (win 140305AB0): screen = p - view(+0x60,+0x64) + rect(+0x78,+0x7C);
// ui = screen / zoom (float area+0xA14, divss at 1401A5BDD).
inline constexpr uint8_t kVisibleAreaBytes[] = {0x48, 0x8B, 0x88, 0xC8, 0x10, 0x00, 0x00, 0x0F, 0xB6, 0x81,
                                                0x78, 0xA1, 0x00, 0x00, 0x48, 0x8B, 0xBC, 0xC1, 0x80, 0xA1,
                                                0x00, 0x00, 0x48, 0x8D, 0x8F, 0xD8, 0x05, 0x00, 0x00};
inline constexpr uint8_t kScreenCoordsBytes[] = {0x44, 0x8B, 0x51, 0x78, 0x44, 0x2B, 0x51, 0x60,
                                                 0x44, 0x8B, 0x59, 0x7C, 0x45, 0x03, 0xD0, 0x49,
                                                 0xC1, 0xE8, 0x20, 0x44, 0x2B, 0x41, 0x64};
inline constexpr uint8_t kZoomBytes[] = {0xF3, 0x0F, 0x5E, 0x87, 0x14, 0x0A, 0x00, 0x00};
constexpr uint32_t kRvaVisibleArea = 0x1A5B94, kRvaScreenCoords = 0x305AB0, kRvaZoom = 0x1A5BDD;
constexpr uint32_t kOffGameVisibleIdx = 0xA178, kOffGameAreas = 0xA180, kOffAreaInfinity = 0x5D8;
constexpr uint32_t kOffAreaZoom = 0xA14, kOffInfView = 0x60, kOffInfRect = 0x78;

// Selection (turn-based: only the active party member is selected). CInfGame::OnPortraitLClick
// (lin 36E870, win 1402EA411): call UnselectAll; mov edx,[rbx+rbp*4+0A200h]; mov r8b,1; mov rcx,rbx;
// call SelectCharacter; then SelectToolbar. Selected flag: sprite +0x3914 (CGameSprite::Select win
// 1403E4CCD sets 1, Unselect 1403F0546 sets 0; lin this+3647*4 = +0x38FC).
inline constexpr uint8_t kPortraitSelectBytes[] = {0xE8, 0xAA, 0x19, 0x01, 0x00, 0x8B, 0x94, 0xAB, 0x00, 0xA2, 0x00, 0x00,
                                                   0x41, 0xB0, 0x01, 0x48, 0x8B, 0xCB, 0xE8, 0x08, 0x7E, 0x00, 0x00};
inline constexpr uint8_t kUnselectAllBytes[] = {0x40, 0x53, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC,
                                                0x30, 0x48, 0x8B, 0xD9, 0x48, 0x81, 0xC1, 0x90};
inline constexpr uint8_t kSelectCharBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C,
                                               0x24, 0x18, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
inline constexpr uint8_t kSelectToolbarBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x33, 0xC0,
                                                  0xC7, 0x81, 0x28, 0x9C, 0x00, 0x00, 0x64, 0x00};
inline constexpr uint8_t kSelectedFlagBytes[] = {0xC7, 0x81, 0x14, 0x39, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
// CGameSprite::Orderable(int): may the player command it. 0 for the dead, the sleeping, stunned, held, frozen, stone,
// panicked, confused, berserk, charmed, feebleminded, unselectable and those another's time stop holds. SelectCharacter asks
// it before it selects (lin 4A1F30, called at 36A1A0 L68).
inline constexpr uint8_t kOrderableBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x83, 0xB9, 0x08,
                                              0x39, 0x00, 0x00, 0x00, 0x0F, 0x84, 0x50, 0x01};
constexpr uint32_t kRvaOrderable = 0x41E720;
constexpr uint32_t kRvaPortraitSelect = 0x2EA411, kRvaUnselectAll = 0x2FBDC0, kRvaSelectChar = 0x2F2230;
constexpr uint32_t kRvaSelectToolbar = 0x2F24D0, kRvaSelectedFlag = 0x3E4CCD, kOffSpriteSelected = 0x3914;

// Movement line, drawn by the engine in the world pass. CGameArea::RenderZoomed (lin 1BC300, win
// 14019F8A0) brackets `call CGameArea::Render` (14019F91C) with DrawBeginScaled/DrawEndScaled; we draw
// right after Render returns, in the same (zoom-scaled) space. Line: CVidMode::DrawLine2d (lin 6774B0,
// win 14049D870; called by CGameSprite::RenderActions at 1403DF80A): (vid, x1, y1, x2, y2, CRect* clip,
// uint color, float half_width, float start_trim, float end_trim, float dash(-1 solid), float gap,
// bool textured). Draw space = world - (view at area+0x698 - rect left at area+0x650) (RenderActions
// 1403DF4F3). CVidMode = [g_pBaldurChitin]+0x268 (RenderZoomed 14019F8DD).
inline constexpr uint8_t kAreaRenderCallBytes[] = {0xE8, 0xDF, 0xEB, 0xFF, 0xFF};
inline constexpr uint8_t kDrawLine2dBytes[] = {0x48, 0x8B, 0xC4, 0x44, 0x89, 0x48, 0x20, 0x44,
                                               0x89, 0x40, 0x18, 0x89, 0x50, 0x10, 0x55, 0x41};
inline constexpr uint8_t kRenderActionsLineBytes[] = {0xE8, 0x61, 0xE0, 0x0B, 0x00};
inline constexpr uint8_t kRenderViewBytes[] = {0x44, 0x8B, 0xA9, 0x98, 0x06, 0x00, 0x00, 0x44, 0x2B, 0xA9, 0x50,
                                               0x06, 0x00, 0x00, 0x44, 0x8B, 0xA1, 0x9C, 0x06, 0x00, 0x00};
inline constexpr uint8_t kVidModeBytes[] = {0x48, 0x8B, 0xB8, 0x68, 0x02, 0x00, 0x00};
constexpr uint32_t kRvaAreaRenderCall = 0x19F91C, kRvaDrawLine2d = 0x49D870, kRvaRenderActionsLine = 0x3DF80A;
constexpr uint32_t kRvaRenderView = 0x3DF4F3, kRvaVidMode = 0x19F8DD;
constexpr uint64_t kVaAreaRender = 0x14019E500ull;
constexpr uint32_t kOffChitinVidMode = 0x268, kOffAreaRenderView = 0x698, kOffAreaRect = 0x650;
// The engine's pick: the object id under the real cursor. CGameContainer::Render (lin 1CADC0) compares the
// container's id (this+0x48) with area+0x244 (win: the same comparison at 1401AA860 + the L282 site), so the id
// there is the hover id. Also what CLAUDE.md calls the engine's own pick (the hover card probe PSTF_HoverAt).
constexpr uint32_t kOffAreaPickId = 0x244;
// Walk cost of one search-map cell, the engine's way (CGameSprite::SetTarget lin 51E5F0, win
// 1403E9376..1403E93DE): personal space = (sprite+0x3958 & 4) ? byte sprite+0x3960 : anim vtbl+0xC0();
// terrain table = sprite vtbl+0x148(); CSearchBitmap at area+0xA38; GetCost(bitmap, CPoint* cell,
// terrain, ps, short* out, int 1) (lin 33F3D0, win 1402ADAB0); COST_IMPASSABLE byte 14062E58A (0xFF).
inline constexpr uint8_t kCostPsBytes[] = {0xF6, 0x87, 0x58, 0x39, 0x00, 0x00, 0x04, 0x74, 0x0A, 0x44,
                                           0x0F, 0xB6, 0xB7, 0x60, 0x39, 0x00, 0x00, 0xEB, 0x14, 0x48,
                                           0x8B, 0x8F, 0x50, 0x39, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF,
                                           0x90, 0xC0, 0x00, 0x00, 0x00};
inline constexpr uint8_t kCostTerrainBytes[] = {0x48, 0x8B, 0x5F, 0x18, 0x48, 0x8B, 0xCF, 0x48, 0x8B,
                                                0x17, 0x48, 0x81, 0xC3, 0x38, 0x0A, 0x00, 0x00, 0xFF,
                                                0x92, 0x48, 0x01, 0x00, 0x00};
inline constexpr uint8_t kGetCostCallBytes[] = {0xE8, 0xD8, 0x46, 0xEC, 0xFF};
inline constexpr uint8_t kGetCostBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x56, 0x57, 0x41,
                                            0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC};
inline constexpr uint8_t kImpassableCmpBytes[] = {0x3A, 0x05, 0xAC, 0x51, 0x24, 0x00};
constexpr uint32_t kRvaCostPs = 0x3E9376, kRvaCostTerrain = 0x3E939D, kRvaGetCostCall = 0x3E93D3;
constexpr uint32_t kRvaGetCost = 0x2ADAB0, kRvaImpassableCmp = 0x3E93D8;
constexpr uint64_t kVaCostImpassable = 0x14062E58Aull;
constexpr uint32_t kOffSpritePsFlag = 0x3958, kOffSpritePs = 0x3960, kOffAreaSearch = 0xA38;
constexpr uint32_t kVtblAnimPersonalSpace = 0xC0, kVtblSpriteTerrain = 0x148;
// Cursor: CGameArea::OnMouseMove (lin 1B1410, win 14019D8A2) stores the mouse point at area+0x25C
// (CInfinity screen space); world = point - rect(+0x78) + view(+0x60) (CInfinity::GetWorldCoordinates).
inline constexpr uint8_t kMouseStoreBytes[] = {0x48, 0x8B, 0x0F, 0x45, 0x33, 0xE4, 0x48, 0x89, 0x8B, 0x5C, 0x02, 0x00, 0x00};
constexpr uint32_t kRvaMouseStore = 0x19D8A2, kOffAreaMouse = 0x25C;
// The object under the mouse (what a click selects or attacks): CGameArea::AIUpdate (lin 1B8840 L970-992,
// win 14018E0E0) tests each object's IsOver at the mouse point and stores the hit id at area+0x244 (int index 145;
// -1 when nothing, L1279). CGameSprite::IsOver (lin 502680 vtable +0x68, win 1403D1A60 vtable +0x60: MSVC has one
// destructor slot) = inside the selection ellipse: the animation's ellipse rect (anim vtable +0xB0) around the
// feet, dx^2 + (4dy/3)^2 <= right^2.
constexpr uint32_t kOffAreaPicked = 0x244, kVtblSpriteIsOver = 0x60;
constexpr uint64_t kVaSpriteIsOver = 0x1403D1A60ull;
// The same vtable slot (+0x60) in the other clickable objects (vtables found by the slot pointer, test probe
// PSTF_ObjectPoint only): CGameContainer::IsOver lin 1C40A0 / win 1401A8F30 (vtable 140623440: bounding rect +0x538,
// polygon), CGameDoor::IsOver lin 1CC720 / win 1401B27E0 (vtable 140623B78), CGameTrigger::IsOver lin 2672B0 /
// win 1402189F0 (vtable 14062CF38).
constexpr uint64_t kVaContainerIsOver = 0x1401A8F30ull, kVaDoorIsOver = 0x1401B27E0ull, kVaTriggerIsOver = 0x1402189F0ull;
// A left click on the picked object: CGameArea::OnActionButtonUp (lin 1B5770 L171-180, win 14019C750) calls the
// object's vtable +0x80 (lin; win +0x78) OnActionButton(click point): CGameContainer 1401A9960, CGameDoor 1401B2F10,
// CGameTrigger 140218DD0 (the examine / travel click, see kExamineFetchCall), CGameSprite 1403D52D0 (vtable slots
// read from the exe: container 1406234B8, door 140623BF0, trigger 14062CFB0, sprite 1406493A0).
constexpr uint32_t kVtblOnActionButton = 0x78;
constexpr uint64_t kVaContainerOnAction = 0x1401A9960ull, kVaDoorOnAction = 0x1401B2F10ull,
                   kVaTriggerOnAction = 0x140218DD0ull, kVaSpriteOnAction = 0x1403D52D0ull;

// --- frame interpolation -------------------------------------------------------------------------
// EE advances the world exactly once per main-loop iteration (CTimerWorld::UpdateTime win 1402B3490 /
// lin 345D00: `++tick % 100000`, called once per iteration from CScreenWorld::AsynchronousUpdate at
// 14035432E) and caps the iteration to 1000/fps ms (CChitin::Update win 1404A6350: SDL_Delay at
// 1404A65A2). Draw rate therefore equals tick rate: walk motion lands as whole-pixel steps at the tick
// rate. We keep the tick rate (game speed stays exactly vanilla) and let the loop run faster, drawing
// each mover between where it was at the start of the current tick and where it is now.
// Loop hooks, CBaldurChitin vtable (win 140620308; lin _ZTV13CBaldurChitin E44D78):
//   slot 29 (+0xE8) CBaldurChitin::AsynchronousUpdate 14013FDF0 = the world update, called at
//     1404A6494 (`call qword [r10+0E8h]`, five zero args); slot 0 (+0x00) CBaldurChitin::SynchronousUpdate
//     140144250 = the draw pass (DrawClear, engine render slots, Flip), called at 1404A64D8.
inline constexpr uint8_t kSlotChitinAsyncBytes[] = {0xF0, 0xFD, 0x13, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotChitinAsync = 0x6203F0;
constexpr uint64_t kVaChitinAsyncUpdate = 0x14013FDF0ull;
inline constexpr uint8_t kDelayCallBytes[] = {0xE8, 0x29, 0xB5, 0x02, 0x00};  // -> SDL_Delay 1404D1AD0
constexpr uint32_t kRvaDelayCall = 0x4A65A2;
constexpr uint64_t kVaSDLDelay = 0x1404D1AD0ull;
// fps = EE's tick/frame rate (runtime value from Baldur.lua; CChitin::InitInstance 1404A667D clamps
// 10..90 else 40, CGameOptions::SetOption case 71 sets max(30, 10*(opt+3))). Only the read site is
// pinned: the global's value changes at runtime, so it is never checked.
inline constexpr uint8_t kFpsReadBytes[] = {0x8B, 0x05, 0x8A, 0x9A, 0x3B, 0x00};  // mov eax,[rip+dword_1407211FC]
constexpr uint32_t kRvaFpsRead = 0x36776C;                                        // CScreenWorld::TimerSynchronousUpdate
constexpr uint64_t kVaEngineFps = 0x1407211FCull;
// The world screen's draw pass also runs game logic (music fade, pending object lists):
// CScreenWorld::TimerSynchronousUpdate 140367740 calls CInfGame::SynchronousUpdate (1402F8C40) at
// 140367824. On a draw-only iteration that call must not happen.
inline constexpr uint8_t kGameSyncCallBytes[] = {0xE8, 0x17, 0x14, 0xF9, 0xFF};
constexpr uint32_t kRvaGameSyncCall = 0x367824;
constexpr uint64_t kVaGameSyncUpdate = 0x1402F8C40ull;
// Two things advance once per DRAW (vanilla: one draw per tick), so draw-only iterations would finish them early:
//   the screen shake: CGameArea::Render calls CInfinity::RenderShakeDisplace (lin 3ADE30 / win 1403078C0) at 14019E707;
//     it shows the offset and steps it (inf+0x424 on, +0x428/+0x42C offset, +0x430/+0x434 step; SetScreenShake 1403093D0);
//     RenderShakeRestore (140307A50) puts the view back and ends the shake when both offsets are 0.
//   the fade between two menus (Infinity_TransitionMenu): drawTop (lin 58F2D0 / win 140452000, called at 14045707B) draws
//     black at the alpha in 1407B82CC and adds or takes 75 (state 1407B82C8: 1 darker, 2 lighter, 0 off); at 255 it
//     pops the old menu and pushes the new one. Any other state draws and changes nothing below 255.
inline constexpr uint8_t kShakeCallBytes[] = {0xE8, 0xB4, 0x91, 0x16, 0x00};
inline constexpr uint8_t kDrawTopCallBytes[] = {0xE8, 0x80, 0xAF, 0xFF, 0xFF};
constexpr uint32_t kRvaShakeCall = 0x19E707, kRvaDrawTopCall = 0x45707B;
constexpr uint64_t kVaShakeDisplace = 0x1403078C0ull, kVaDrawTop = 0x140452000ull, kVaMenuFade = 0x1407B82C8ull;
constexpr uint32_t kOffInfShake = 0x424;
//   the sparks of an active portal: CGameTrigger::Render (lin 26C290 / win 1402199F0, vtable slot 19: lin +0x98, win 14062CFC8)
//     counts 0..29 in the byte +0x5D0 (win 140219CA3) and asks for a spark every 6th count (+0x5D8 = 1, win 140219CC0) and for the
//     EF03TPR3 piece once a round (+0x5D4 = 1, win 140219CE6); DoAIUpdate (lin 26D570 / win 140218200) makes them and clears both.
inline constexpr uint8_t kSlotTriggerRenderBytes[] = {0xF0, 0x99, 0x21, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotTriggerRender = 0x62CFC8;
constexpr uint32_t kOffTriggerPortalCount = 0x5D0, kOffTriggerPortalPiece = 0x5D4, kOffTriggerPortalSpark = 0x5D8;
//   Deathbolt's lightning: CPsSpellDeathBolt::Render (lin 2CB210, win 140293AF0) takes the flash picture (+0x640, shown while its
//     +0x268 is 1) away again after one draw: `mov dword [rax+268h], 0` at 140293B13. AIUpdate only ever sets it to 1.
inline constexpr uint8_t kDeathBoltRenderBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83, 0xB9, 0x68, 0x02, 0x00, 0x00, 0x00};
inline constexpr uint8_t kDeathBoltFlashOffBytes[] = {0xC7, 0x80, 0x68, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaDeathBoltRender = 0x293AF0, kRvaDeathBoltFlashOff = 0x293B13;
constexpr uint32_t kOffDeathBoltFlash = 0x640, kOffProjShown = 0x268;
// Sub-tick walk position: the engine already carries the fraction a tick cannot spend, as Q10 fixed
// point per creature (CGameSprite::AIUpdateWalk lin 51FFA0 / win 1403B6D20):
//   step = (moveScale*dx << 10) / dist  -> sprite+0x4434/+0x4438 (writes 1403B7433 / 1403B7476;
//     moveScale = anim vtbl+0x88, see AnimPst::SetRunning 1403A4FA0)
//   acc += step                        -> sprite+0x442C/+0x4430 (reads 1403B76A4, add 1403B76B2)
//   pos = acc >> 10 (x); (acc_y*3)>>2>>10 (y: 12 px up/down per 16 px across) (1403B76E3, 1403B76F8)
//   the pos before the step is saved at sprite+0x4444/+0x444C (1403B76CE, 1403B76D5) and restored when
//   the step is blocked (1403B792E/1403B7935) — so acc is the creature's exact position while walking.
inline constexpr uint8_t kWalkStepXReadBytes[] = {0x48, 0x8B, 0x8E, 0x34, 0x44, 0x00, 0x00};  // mov rcx,[rsi+4434h]
inline constexpr uint8_t kWalkAccXReadBytes[] = {0x48, 0x8B, 0x9E, 0x2C, 0x44, 0x00, 0x00};   // mov rbx,[rsi+442Ch]
inline constexpr uint8_t kWalkAccYAddBytes[] = {0x01, 0x8E, 0x30, 0x44, 0x00, 0x00};          // add [rsi+4430h],ecx
inline constexpr uint8_t kWalkPosXBytes[] = {0x89, 0x7E, 0x0C};                              // mov [rsi+0Ch],edi
inline constexpr uint8_t kWalkPosYBytes[] = {0x44, 0x89, 0x5E, 0x10};                        // mov [rsi+10h],r11d
constexpr uint32_t kRvaWalkStepXRead = 0x3B769D, kRvaWalkAccXRead = 0x3B76A4, kRvaWalkAccYAdd = 0x3B76B2;
constexpr uint32_t kRvaWalkPosX = 0x3B76E3, kRvaWalkPosY = 0x3B76F8;
constexpr uint32_t kOffSpriteWalkAccX = 0x442C, kOffSpriteWalkAccY = 0x4430;
constexpr uint32_t kOffSpriteWalkStepX = 0x4434, kOffSpriteWalkStepY = 0x4438;
// Draw paths that read the object pos (+0x0C/+0x10) and can be wrapped around a temporary shift.
// Prologues are whole instructions up to the first RIP-relative one (InlineHook copy_len = len).
inline constexpr uint8_t kSpriteRenderBytes[] = {0x40, 0x55, 0x56, 0x41, 0x56, 0x48, 0x8D, 0xAC, 0x24,
                                                 0x60, 0xFF, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xA0, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaSpriteRender = 0x3DD820;  // CGameSprite::Render lin 562A10 (pos reads 0x3DD9EA/0x3DDA1F)
inline constexpr uint8_t kHealthBarRenderBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x57, 0x49, 0x8D, 0xAB,
                                                    0x48, 0xFF, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xA8, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaHealthBarRender = 0x3E1110;  // CGameSprite::RenderHealthBar (pos reads 0x3E1187/0x3E11C2)
inline constexpr uint8_t kMarkersRenderBytes[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x48,
                                                  0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B, 0x41, 0x18};
constexpr uint32_t kRvaMarkersRender = 0x3E1A50;  // CGameSprite::RenderMarkers (pos reads 0x3E1A75/0x3E1AAA)
inline constexpr uint8_t kTemporalRenderBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x56, 0x57, 0x41, 0x57,
                                                   0x49, 0x8D, 0x6B, 0xA1, 0x48, 0x81, 0xEC, 0xD8, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaTemporalRender = 0x3DF110;  // CGameTemporal::Render (projectiles draw through it; pos 0x3DF172/0x3DF15C)
// The engine's lock camera (the HUD's scroll-lock button; CScreenWorld+0xA58 = locked creature id, -1 off;
// set by CScreenWorld::LockScrollSelected lin 423090 / win 14035AA20). Once per WORLD TICK,
// CScreenWorld::AsynchronousUpdate (lin 4308B0 / win 140353B20, 140354EAF..140354FB1) sets
//   SetScrollDest(area+0x5D8, {pos.x - viewW/2, pos.y - viewH/2 - anim->vf[0x1C0]()})  call at 140354F8F
//   area+0x894 (scroll speed) = 0                                                         140354FB1
// and CGameArea::Render (win 14019E500: dest read 14019E5F2, speed read 14019E687) hands the dest to
// CInfinity::Scroll (win 1403084D0), which with speed 0 sets the view to it at once and clears it to -1.
// So the view jumps to the newest tick position while movers are drawn sliding behind it.
inline constexpr uint8_t kLockScrollDestCallBytes[] = {0xE8, 0xBC, 0x44, 0xFB, 0xFF};  // -> 140309450
inline constexpr uint8_t kLockIdReadBytes[] = {0x41, 0x8B, 0x8E, 0x58, 0x0A, 0x00, 0x00};  // mov ecx,[r14+0A58h]
inline constexpr uint8_t kLockSpeedStoreBytes[] = {0x66, 0x44, 0x89, 0xBA, 0x94, 0x08, 0x00, 0x00};
inline constexpr uint8_t kAreaDestReadBytes[] = {0x4D, 0x8B, 0x8E, 0x98, 0x08, 0x00, 0x00};  // mov r9,[r14+898h]
inline constexpr uint8_t kAreaSpeedReadBytes[] = {0x45, 0x0F, 0xB7, 0x86, 0x94, 0x08, 0x00, 0x00};
constexpr uint32_t kRvaLockScrollDestCall = 0x354F8F, kRvaLockIdRead = 0x354EAF, kRvaLockSpeedStore = 0x354FB1;
constexpr uint32_t kRvaAreaDestRead = 0x19E5F2, kRvaAreaSpeedRead = 0x19E687;
constexpr uint64_t kVaSetScrollDest = 0x140309450ull;
constexpr uint32_t kOffWorldScrollLock = 0xA58, kOffAreaScrollSpeed = 0x894;
// Keyboard scrolling. CScreenWorld::OnKeyDown/OnKeyUp (lin 4337F0 / 42E950) keep a direction 0..8 in
// area+0x234 through CGameArea::SetKeyScrollState (lin 1B3340 / win 1401A0460: 0 while the scroll lock is on;
// 1 up, 2 up-right, 3 right ... 8 up-left; the mouse edge scroll is area+0x230). CGameArea::Render (win
// 14019E500) hands it, every frame, to CInfinity::AdjustViewPosition(inf, dir) (lin 3AF5B0 / win 140302090):
//   speed = CInfGame::GetScrollSpeed (game+0xB914 with a key state, else +0xB8B8; win 1402DDCF0) [* (15-inf+0x2CC)/15]
//           * (MAXZOOM_OUT / (MAXZOOM_OUT + 1 - zoom inf+0x43C)) / MAXZOOM_OUT, TRUNCATED to int;
//   ms since inf+0x2B0 (500 cap); x step speed*ms/50, y step 0.75 of it, diagonals x 0.75 / y 0.5;
//   the view (inf+0x60/+0x64, int) is re-read every call, so the sub-pixel rest is dropped each frame
//   (left/up round away from zero, right/down toward it); then FitViewPosition(inf, &x, &y, &rect inf+0x78),
//   view = x,y, inf+0x2B4/0x2B8 = 10000*pos, inf+0x2C0 (qword) = -1, inf+0x2F4 = 1.
// Scroll lock: ENGINE_MODE 3 (always, PST:EE) and CScreenWorld+0xA58 != -1 => no key scroll.
inline constexpr uint8_t kAdjustViewBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56,
                                               0x41, 0x57, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x30};
inline constexpr uint8_t kGetScrollSpeedBytes[] = {0x0F, 0xB6, 0x81, 0x78, 0xA1, 0x00, 0x00, 0x48,
                                                   0x8B, 0x94, 0xC1, 0x80, 0xA1, 0x00, 0x00, 0x83};
inline constexpr uint8_t kFitViewBytes[] = {0x48, 0x8B, 0xC4, 0x53, 0x57, 0x48, 0x81, 0xEC};
constexpr uint32_t kRvaAdjustView = 0x302090, kRvaGetScrollSpeed = 0x2DDCF0, kRvaFitView = 0x304C20;
constexpr uint64_t kVaMaxZoomOut = 0x14071E554ull;  // CInfinity::MAXZOOM_OUT (float, 1.4)
constexpr uint32_t kOffAreaKeyScroll = 0x234, kOffAreaEdgeScroll = 0x230, kOffInfViewX = 0x60, kOffInfViewY = 0x64, kOffInfScrollSlow = 0x2CC,
                   kOffInfZoom = 0x43C, kOffInfScrollMs = 0x2B0, kOffInfFineX = 0x2B4, kOffInfFineY = 0x2B8,
                   kOffInfScrollDest = 0x2C0, kOffInfViewRect = 0x78, kOffInfMoved = 0x2F4;
// The key handlers: CChitin::ProcessEvents (win 1404A5100) calls the screen's vtable +0x168 OnKeyDown(n) /
// +0x170 OnKeyUp(n) with the n keycodes in screen+0x628. OnKeyDown matches them against the keymap
// (win 14035CB14: game+0xBB80[i] keycode, game+0xC350[i] modifier == screen+0xBC); actions 189 up, 190 right,
// 191 down, 192 left change the key-scroll direction (lin L2724..2773).
inline constexpr uint8_t kSlotWorldKeyDownBytes[] = {0x40, 0xC6, 0x35, 0x40, 0x01, 0x00, 0x00, 0x00};  // 14035C640
inline constexpr uint8_t kSlotWorldKeyUpBytes[] = {0xA0, 0x0F, 0x36, 0x40, 0x01, 0x00, 0x00, 0x00};    // 140360FA0
constexpr uint32_t kRvaSlotWorldKeyDown = 0x6427F0, kRvaSlotWorldKeyUp = 0x6427F8;
constexpr uint32_t kOffScreenKeys = 0x628, kOffScreenKeyMod = 0xBC, kOffGameKeymapKey = 0xBB80,
                   kOffGameKeymapMod = 0xC350, kKeymapEntries = 500, kKeymapScrollUp = 189;  // 189..192 = up, right, down, left

// --- HD area tiles (docs/HIRES_PLAN.md phase 1, `[hires] areas`) ----------------------------------
// CVidTile::RenderTexture(tile, texId, rect, x, y) (lin 689820 / win 1404AED20; only caller
// CInfTileSet::Render 140309E70) draws one 64x64 world quad: CRes::Demand(*(tile+0x100)), then, when the
// tileset's record size (ts+0x48) is 12 (PVRZ), u/v = table (ts+0x40)[index tile+0x100->+8].{+4,+8};
// texId 0 = DrawDisable(GL_TEXTURE_2D) + DrawColor(black); else DrawBindTexture unless -1; DrawPushState;
// DrawColorTone(*(qword 14072C270)+0x1D4 ? 8 : 0); DrawBegin(2); six TexCoord/Vertex pairs with u/v + 64
// and x/y + 64; DrawEnd; DrawPopState. TexCoords are int16 pixels of the bound page.
// CResTileSet::Parse (lin 63F430 / win 14047F7B0): a file with a "TIS V1  " header sets ts+0x58 = header
// (count +8, record size +0xC, header size +0x10, tile dimension +0x14), records at header+24; a BIF
// tileset (no header) leaves ts+0x58 = 0. An HD TIS declares tile dimension 64 * scale (IEE / BG2HD).
inline constexpr uint8_t kTileRenderBytes[] = {0x48, 0x8B, 0xC4, 0x44, 0x89, 0x48, 0x20, 0x48,
                                               0x83, 0xEC, 0x48, 0x48, 0x89, 0x58, 0x08};  // mov rax,rsp ...
inline constexpr uint8_t kCResDemandBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B};
// The Draw* wrappers: "cmp [1407CB6A0], 1; jz <GL>" (bytes differ by the rel32).
inline constexpr uint8_t kDrawBindTextureBytes[] = {0x83, 0x3D, 0x99, 0xF4, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawColorToneBytes[] = {0x83, 0x3D, 0xB9, 0xF3, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawPushStateBytes[] = {0x83, 0x3D, 0x89, 0xF1, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawBeginBytes[] = {0x83, 0x3D, 0x29, 0xF5, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawTexCoordBytes[] = {0x83, 0x3D, 0x39, 0xF0, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawVertexBytes[] = {0x83, 0x3D, 0x19, 0xF0, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawEndBytes[] = {0x83, 0x3D, 0x09, 0xF3, 0x32, 0x00, 0x01, 0x0F};
inline constexpr uint8_t kDrawPopStateBytes[] = {0x83, 0x3D, 0xA9, 0xF1, 0x32, 0x00, 0x01, 0x0F};
constexpr uint32_t kRvaTileRender = 0x4AED20, kRvaCResDemand = 0x47D9B0, kRvaDrawBindTexture = 0x49C200,
                   kRvaDrawColorTone = 0x49C2E0, kRvaDrawPushState = 0x49C510, kRvaDrawBegin = 0x49C170,
                   kRvaDrawTexCoord = 0x49C660, kRvaDrawVertex = 0x49C680, kRvaDrawEnd = 0x49C390,
                   kRvaDrawPopState = 0x49C4F0;
// dimmServiceFromFile(CRes*)  lin 654DF0 / win 140489770 (callers CRes::Demand, CResPVR::Demand): opens a loose
// (override) file with CFile::Open(path, 0x8000) = modeRead | shareCompat -> CreateFileW share mode 0 (CFile::Open
// lin 696460 / win 14048F160): exclusive, so the open fails while anyone else has the file open, and the resource
// comes back empty (a crash in the tile draw, 2026-12-10). Prologue: push rdi; sub rsp,50h; cmp qword [rcx+40h],0
// (11 bytes, no RIP operand). Hooked by the HD page read-ahead so the engine and our reader take turns.
inline constexpr uint8_t kServiceFromFileBytes[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x83, 0x79, 0x40, 0x00, 0x48, 0x8B, 0xF9};
constexpr uint32_t kRvaServiceFromFile = 0x489770;
constexpr size_t kServiceFromFileCopy = 11;
// ..and its open mode: win 140489849 `mov r8d, 8000h`. CFile::Open (win 14048F160) takes bits 0x70 for the sharing: 0x40 =
// shareDenyNone. Two games on one PC (two multiplayer windows) read the same HD files, and the one that came second got an
// empty page: a crash in CResPVR::Demand (Torment.exe+47DB5D, read of 0).
inline constexpr uint8_t kServiceFromFileModeBytes[] = {0x41, 0xB8, 0x00, 0x80, 0x00, 0x00};
inline constexpr uint8_t kServiceFromFileShared[] = {0x41, 0xB8, 0x40, 0x80, 0x00, 0x00};
constexpr uint32_t kRvaServiceFromFileMode = 0x489849;
// CResPVR::Demand (lin 650B90 / win 14047DA20) inflates a page that is not in its 128-texture cache on the game
// thread: `call CUtil::Uncompress` (lin 674CC0 / win 140486D50: (dst, u32* dst_len, src, src_len) -> zlib result, 0 =
// ok) at win 14047DB7F, then uploads it (DrawCompressedTexImage2D). Our HD area pages are 2 MB of DXT1 each, ~6 ms to
// inflate: the map screen asks for all of an area's at once. Redirected by the HD page read-ahead, which has them
// inflated already (modules/hires/page_preload.h).
inline constexpr uint8_t kPvrUncompressCallBytes[] = {0xE8, 0xCC, 0x91, 0x00, 0x00};
constexpr uint32_t kRvaPvrUncompressCall = 0x47DB7F;
constexpr uint64_t kVaTileToneGlobal = 0x14072C270ull;  // qword; +0x1D4 nonzero = tone 8
constexpr uint32_t kOffTileRes = 0x100, kOffTileIndex = 0x8, kOffTisTable = 0x40, kOffTisRecSize = 0x48,
                   kOffTisCount = 0x4C, kOffTisHeader = 0x58, kOffTisHdrTileDim = 0x14;
// Extra override folders: dimmInit (lin 6583D0 / win 14048A5B0) calls BGGetPrivateProfileSection("OVERRIDES",
// add_overrides_callback, &n) (lin 65BDD0 / win 14048FC50 -> Lua getOptionsSection over options.OVERRIDES);
// the callback (lin 651730) adds each value as a resource folder of priority 20 + n, then dimmInit scans
// them (dimmScanOverrides). We call the same callback once more with our folder: nothing reaches Baldur.lua.
inline constexpr uint8_t kGetProfileSectionBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                      0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30};
constexpr uint32_t kRvaGetProfileSection = 0x48FC50;

// --- lighting (docs/VISUALS_PLAN.md §4, phase 0) -------------------------------
// The world pass draws, in CGameArea::Render (lin 1BB560, win 14019E500): tiles (CInfinity::Render
// 14019E725), edge fade, the object lists, then (order depends on ENGINE_MODE and the highlight flag):
// CFloatMessage::Render 14019EAC7 (overhead text), CInfinity::RenderTransitions 14019EB23,
// CInfinity::RenderFog 14019EB4F, CInfinity::PostRender 14019EB95. Whichever of the four runs first
// ends the "lit" part of the frame: the lighting composite runs right before it (once per frame), so
// fog of war and overhead text are never lit. The selection circles (CGameSprite::RenderMarkers) come before it, with
// the objects: the lighting puts their pixels back unlit (gl_world.h UiMarkBegin).
inline constexpr uint8_t kFloatMsgCallBytes[] = {0xE8, 0xD4, 0x33, 0xFC, 0xFF};     // -> 140161EA0
inline constexpr uint8_t kTransitionsCallBytes[] = {0xE8, 0xF8, 0x8F, 0x16, 0x00};  // -> 140307B20
inline constexpr uint8_t kFogCallBytes[] = {0xE8, 0x4C, 0x87, 0x16, 0x00};          // -> 1403072A0
inline constexpr uint8_t kPostRenderCallBytes[] = {0xE8, 0xE6, 0x72, 0x16, 0x00};   // -> 140305E80
constexpr uint32_t kRvaFloatMsgCall = 0x19EAC7, kRvaTransitionsCall = 0x19EB23, kRvaFogCall = 0x19EB4F;
constexpr uint32_t kRvaPostRenderCall = 0x19EB95;
constexpr uint64_t kVaFloatMsgRender = 0x140161EA0ull, kVaRenderTransitions = 0x140307B20ull;
// CFloatMessage::Render's owner lookup, `call CGameObjectArray::GetShare` (id in ecx, CGameObject** in rdx; al 0 = found).
// Right after it the engine reads [object+3910h] without asking for the type (win 140161F0A): engine/floater_owner.h.
inline constexpr uint8_t kFloatMsgOwnerCallBytes[] = {0xE8, 0xCE, 0x93, 0x17, 0x00};  // -> 1402DB2D0
constexpr uint32_t kRvaFloatMsgOwnerCall = 0x161EFD, kRvaGetShare = 0x2DB2D0;
constexpr uint64_t kVaRenderFog = 0x1403072A0ull, kVaPostRender = 0x140305E80ull;
// GL layer (lin 639xxx-63Cxxx Draw*_GL). Draws are batched; sub_63A370 (win 1404B51E0, no args) flushes
// the batch (callers DrawBeginScaled_GL 1404B4405, DrawEndScaled_GL 1404B4E64, DrawFlip_GL, ReadPixels).
// World vertex transform: VPDRAW.GLSL `gl_Position.xy = aPos * uST.xy + uST.zw`; uST of the scaled pass
// is matrix slot 1 at 14601AD88 (slot array 14601AD78 + 16*i, sub_1404B6DA0; DrawBeginScaled_GL stores
// it at 1404B4394 `movups [14601AD88], xmm2` in the back-buffer branch, slot 1 via sub_1404B6DA0 in
// the FBO branch). Linux: qword_371DB98[16386].
inline constexpr uint8_t kDrawFlushBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr uint8_t kBeginScaledFlushCallBytes[] = {0xE8, 0xD6, 0x0D, 0x00, 0x00};  // -> 1404B51E0
inline constexpr uint8_t kEndScaledFlushCallBytes[] = {0xE8, 0x77, 0x03, 0x00, 0x00};    // -> 1404B51E0
inline constexpr uint8_t kWorldStStoreBytes[] = {0x0F, 0x11, 0x15, 0xED, 0x69, 0xB6, 0x05};  // -> 14601AD88
constexpr uint32_t kRvaDrawFlush = 0x4B51E0, kRvaBeginScaledFlushCall = 0x4B4405;
constexpr uint32_t kRvaEndScaledFlushCall = 0x4B4E64, kRvaWorldStStore = 0x4B4394;
constexpr uint64_t kVaWorldSt = 0x14601AD88ull;
// The draw colour (vertex colour multiplied into every textured quad) of the GL path: DrawColor(uint) win
// 14049C2C0 -> 1404B4720 (DrawColor_GL, lin 63C1F0: qword_371DB98[16397]) stores the argument as is
// (0xAABBGGRR) at dword_14601ADE0 (mov [rip], ecx at 1404B4726). Probe only (draw trace).
inline constexpr uint8_t kDrawColorStoreBytes[] = {0x89, 0x0D, 0xB4, 0x66, 0xB6, 0x05};  // -> 14601ADE0
constexpr uint32_t kRvaDrawColorStore = 0x4B4726;
constexpr uint64_t kVaDrawColor = 0x14601ADE0ull;
// Scratch surfaces (DrawLockSurface_GL lin 63B8B0 / win 1404B6BB0: lea rax, dword_14601AEC0 at 1404B6BDB;
// nearest filter at +0, linear (9729) at +48): ints [0] pitch, [2]/[3] the last locked region's x/y (what
// the next textured quad samples), [4] cursor x, [5] row y, [6] row height. Every cell draw (FXRender3d,
// Render3d) is decoded into a locked region; the flush (sub_63A370 / win 1404B51E0) uploads rows [5]+[6],
// zeroes the CPU copy and resets [2]..[6]. A second draw of the same quad after a flush therefore samples
// region (0,0): the first object of the batch (a creature inside Spiritual Hammer, an Ignus over Ignus).
// Our re-draws put [2]/[3] back for their own quad (the uploaded texture still holds the region).
inline constexpr uint8_t kScratchLeaBytes[] = {0x48, 0x8D, 0x05, 0xDE, 0x42, 0xB6, 0x05};  // -> 14601AEC0
constexpr uint32_t kRvaScratchLea = 0x4B6BDB;
constexpr uint64_t kVaScratch = 0x14601AEC0ull;
constexpr uint32_t kScratchStride = 48, kOffScratchX = 8, kOffScratchY = 12;
// The draw state dword (xmmword_14601ADC0 low dword): bits 21..29 = the texture the next queued quad samples. The flush
// sets it to each dirty surface's texture id (surface int [10]) in turn (win 1404B523E `mov eax, [14601ADC0]` ..
// `shl ecx, 15h` .. `and ecx, 3FE00000h` .. 1404B5254 `mov [14601ADC0], eax`; lin 63A370 the same): with both
// surfaces dirty the last one (the FBO surface) wins, so a quad queued again after our extra flush sampled the
// other surface (AR0202's HD torch flame vanished while a container next to it was highlighted). Our re-draws put
// the field back. Taken from the read at 1404B523E (8B 05 disp32: 6 bytes).
inline constexpr uint8_t kTexStateReadBytes[] = {0x8B, 0x05, 0x7C, 0x5B, 0xB6, 0x05};  // -> 14601ADC0
constexpr uint32_t kRvaTexStateRead = 0x4B523E, kTexStateMask = 0x3FE00000u;
constexpr uint64_t kVaTexState = 0x14601ADC0ull;
// Sprite outlines: DrawColorTone (lin 63BEF0 / win 14049C2E0) puts the tone into bits 17..19 of the same dword and the
// program slot into bits 0..3. Creature blits use 5 = fpSPRITE ("Use Sprite Outlines": the sprite blurred over 5x5 texels
// behind it, a dark rim) and 7 = fpSELECT ("Use Character Highlights": the creature under the cursor, blit flag
// 0x10000000, 3 texels of the selection colour round it). DrawSetSelectionColor (lin 63C040 / win 14049C5E0): low 3 bits
// of the next dword = the colour, an entry of 24 bytes whose first four floats are the flush's uSelectionColor
// (1404B5639 `lea rcx,[rax+rax*2]`, 1404B563D `lea r8,[rcx*8+65E710h]`, + image base). uSpriteBlurAmount = the float the
// flush reads at 1404B55AD (Baldur.lua Graphics/Sprite Blur Amount, 5.0; written by DrawBlurAmount win 14049C240).
inline constexpr uint8_t kSelectColorLeaBytes[] = {0x4C, 0x8D, 0x04, 0xCD, 0x10, 0xE7, 0x65, 0x00};
inline constexpr uint8_t kBlurAmountReadBytes[] = {0xF3, 0x0F, 0x10, 0x0D, 0xFF, 0x58, 0xB6, 0x05};  // -> 14601AEB4
constexpr uint32_t kRvaSelectColorLea = 0x4B563D, kRvaBlurAmountRead = 0x4B55AD;
constexpr uint32_t kToneMask = 0x000E000Fu, kToneSlotMask = 0xFu, kToneSprite = 5, kToneSelect = 7, kSelectColorSize = 24;
// The target of an engine `lea reg, [rip+disp32]` (REX.W 8D 05 disp32: 7 bytes) standing at `site`.
// Takes a data address from the bytes we verified at run time rather than folding a constant: a
// constant destination address can be folded into an SSE store that cannot encode it (gl_world.cpp).
constexpr uint64_t LeaTarget(uint64_t site, uint32_t disp) { return site + 7ull + disp; }
// Prologues (phase 2 replaces program handles after DrawInit_GL; listed now so a game update is caught):
// DrawInit_GL lin 63CD40 / win 1404B6080, DrawCreateProgram_GL(slot, vs, fs) lin 63C990 / win 1404B4A60,
// DrawBeginScaled_GL lin 63B330 / win 1404B4340, DrawEndScaled_GL lin 63C340 / win 1404B4E20,
// the world sprite routine sub_6873C0 / win 1404AE640 (DrawColor tint, flag 0x40000000 = glow blend).
inline constexpr uint8_t kDrawInitBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83,
                                             0xEC, 0x60, 0x48, 0x8B, 0x05, 0x47};
inline constexpr uint8_t kCreateProgramBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x56,
                                                  0x41, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0x05, 0x61};
inline constexpr uint8_t kBeginScaledBytes[] = {0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x56};
inline constexpr uint8_t kEndScaledBytes[] = {0x48, 0x83, 0xEC, 0x48, 0x80, 0x3D, 0x35, 0x60};
inline constexpr uint8_t kSpriteDrawBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x53, 0x41, 0x55, 0x41};
constexpr uint32_t kRvaDrawInit = 0x4B6080, kRvaCreateProgram = 0x4B4A60, kRvaBeginScaled = 0x4B4340;
constexpr uint32_t kRvaEndScaled = 0x4B4E20, kRvaSpriteDraw = 0x4AE640;
// Program table: DrawCreateProgram_GL `imul rdi, rax, 34h; lea rax, [1437FAE20]` (1404B4A85/1404B4A89),
// lin unk_F1DC40 + 52*slot: {GLuint program, 12 uniform locations}. Slots 0 vpDraw/fpDraw, 1 fpTone,
// 2 fpCatRom, 3/4 YUV, 5 fpSprite, 6 fpFONT, 7 fpSELECT, 8 fpSEAM.
inline constexpr uint8_t kProgramTableLeaBytes[] = {0x48, 0x8D, 0x05, 0x90, 0x63, 0x34, 0x03};
constexpr uint32_t kRvaProgramTableLea = 0x4B4A89;
constexpr uint64_t kVaProgramTable = 0x1437FAE20ull;
constexpr uint32_t kProgramEntrySize = 52;
// CVidCell (lin CVidCell::CVidCell(CResRef) 68F610 / win 1404978E0): CRes* at +0x108, CResRef at +0x110
// (lea rdi,[rbx+110h] 14049790F); FrameSet (lin 68B710 / win 140499B90) stores the frame word at +0x118,
// SequenceSet (lin 68B920 / win 14049B340) the sequence word at +0x11A.
inline constexpr uint8_t kCellFrameStoreBytes[] = {0x66, 0x89, 0x91, 0x18, 0x01, 0x00, 0x00};
inline constexpr uint8_t kCellSeqStoreBytes[] = {0x66, 0x89, 0x91, 0x1A, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaCellFrameStore = 0x499B90, kRvaCellSeqStore = 0x49B340;
constexpr uint32_t kOffCellRes = 0x108, kOffCellResRef = 0x110, kOffCellFrame = 0x118, kOffCellSeq = 0x11A;
// Current frame header pointer at +0x128 (u16 width, u16 height, i16 centre x, i16 centre y): FXRender3d
// (lin 6889E0 `v10 = this[37]; v12 = a2 - v10[2]`, win 1404AD691 `mov rcx,[r14+128h]`, then
// `movsx eax, word [rcx+4]` / `[rcx+6]`) draws the frame at (x - centre x, y - centre y) in the FX surface.
// CGameArea::GetTintColor(CPoint const&, uchar list) (lin 1AD040 / win 140196F90, confirmed: list 2 =
// LIST_FLIGHT returns white, else the LM bitmap at area+872 sampled bilinearly): the creature tint at a
// point. Read only; the lighting module calls it once per drawn creature (its LM ambient).
inline constexpr uint8_t kGetTintColorBytes[] = {0x40, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
                                                 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x48, 0x44, 0x8B, 0x12,
                                                 0x4C, 0x8B, 0xF2, 0x41};
constexpr uint32_t kRvaGetTintColor = 0x196F90;
// The light maps it reads (win 140196FFE.. / lin 1AD071..): CVidBitmap at area+268h (its CResBitmap* at +100h = area+368h) with cells of
// area+111Ch x +1120h px, and the night one, CVidBitmap* at area+388h, 16x12. CResBitmap (win 14047E810 / lin 64E1D0): +51h loaded,
// +80h BITMAPINFOHEADER* (width +4, height +8, bits +0Eh), +68h dwords per row, +70h the pixels.
constexpr uint32_t kOffAreaLightRes = 0x368, kOffAreaLightNight = 0x388, kOffAreaLightCellW = 0x111C, kOffAreaLightCellH = 0x1120;
constexpr uint32_t kOffVidBitmapRes = 0x100, kOffResBmpLoaded = 0x51, kOffResBmpHeader = 0x80, kOffResBmpRow = 0x68, kOffResBmpPixels = 0x70;
inline constexpr uint8_t kCellFrameHdrLoadBytes[] = {0x49, 0x8B, 0x8E, 0x28, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaCellFrameHdrLoad = 0x4AD691, kOffCellFrameHdr = 0x128;
// CGameArea: CGameArea::Unmarshal (lin 1BEB10 L179: `*(m128*)this = header + 8`; win 1401A1AE1
// `movups xmm0,[rsi+8]; movups [r15],xmm0`) copies the ARE header from offset 8, so the WED resref
// (ARE +0x08) is at area+0 and the area type flags (ARE +0x48) at area+0x40 (Unmarshal tests bit 0x40,
// extended night, at 1401A1E48). The loaded CResWED* is at area+0x220 (lin +544, win 1401A1E12).
inline constexpr uint8_t kAreaHeaderCopyBytes[] = {0x0F, 0x10, 0x46, 0x08, 0x41, 0x0F, 0x11, 0x07};
inline constexpr uint8_t kAreaTypeReadBytes[] = {0x45, 0x0F, 0xB7, 0x47, 0x40};  // movzx r8d, word [r15+40h]
constexpr uint32_t kRvaAreaHeaderCopy = 0x1A1AE1, kRvaAreaTypeRead = 0x1A1E48;
constexpr uint32_t kOffAreaRes = 0x204;  // the area's own file, CResRef (lin CGameArea::SetSoundEnvironment 1B33E0 "this + 516", win OnActivation 14019D19F)
constexpr uint32_t kOffAreaWed = 0x0, kOffAreaType = 0x40;
// Wall polygons: CInfinity::FXRenderClippingPolys(x, y, z, ref, rect, dither, flags) (lin 3A8A40 / win 1403040E0, both read;
// every creature, projectile and VVC calls it) cuts a sprite with the polygons in front of its feet (x, y). The site is
// its walk over the wall groups: CResWED* = inf+0x28, groups = wed+0x70 (one per 640x480 px, area size at inf+0xB0/+0xB4:
// first u16, count u16 into the lookup), polygons = wed+0x78 (18 bytes: first vertex u32, count u32, flags u8 at +8),
// vertices = wed+0x80 (u16 x, y). CResWED::Parse (win 140122850) sets them, with the file at +0x58 and the header of the
// polygon tables at +0x68; CResWED::GetScreenPolyData (win 140122500): loaded byte +0x51, lookup = file + header[+0x10].
// Flags (engine/walls.h): 1 = the first two vertices are its line on the floor, 2 = off (CTiledObject::SetPrimaryPolys, win
// 1402B2C80: a door's other position), 4 = those two are not part of the outline, 8 = convex.
inline constexpr uint8_t kWallClipBytes[] = {
    0x48, 0x8B, 0x53, 0x28, 0x41, 0x8B, 0xC2, 0x41, 0x0F, 0xAF, 0xC1, 0x44, 0x8B, 0xED, 0x03, 0xC1, 0x48, 0x98,
    0x48, 0x8D, 0x0C, 0x85, 0x00, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x42, 0x70};
constexpr uint32_t kRvaWallClip = 0x304329, kOffInfWed = 0x28, kOffInfAreaW = 0xB0, kOffInfAreaH = 0xB4;
constexpr uint32_t kOffWedLoaded = 0x51, kOffWedData = 0x58, kOffWedPolyHdr = 0x68, kOffWedGroups = 0x70, kOffWedPolys = 0x78,
                   kOffWedVerts = 0x80, kOffWedLookup = 0x10, kWedPolySize = 18;
// Global lighting of the area's CInfinity (area+0x5D8), CInfinity::GetGlobalLighting (lin 3A9100, win
// 140305600): colour = min(+0x2E4, +0x2EC) + (+0x2E0) per channel (0x00BBGGRR), then the screen fade;
// with a non-null +0x280 the colour is +0x298 instead. +0x2EC is the time-of-day tint: CInfinity::SetDay
// (lin 3AEB80) writes 0xFFFFFF, SetDusk/SetDawn (win 140308D80 / 1403089E0) the dusk/night colour, gated in
// PST by the area flag 0x400 (CGameArea +0x880, win SetDay 1401A0050). +0x2AC = dusk/dawn progress byte.
constexpr uint32_t kOffInfAddTint = 0x2E0, kOffInfWeatherTint = 0x2E4, kOffInfTodTint = 0x2EC,
                   kOffInfOverride = 0x280, kOffInfOverrideTint = 0x298, kOffInfDayness = 0x2AC;
constexpr uint32_t kOffAreaFlags = 0x880;  // CGameArea word; 0x400 = day/night cycle (PST)

// --- lighting phase 4: glow draws -------------------------------------------------------------------
// Every BAM v1 world sprite (creatures, VVCs, projectiles, area animations) ends in
// CVidCell::RenderTexture(x, y, CRect const& frame, CSize, CRect const& clip, CRect const&, uint flags)
// (lin 687BA0 / win 1404AEA60; static, x/y = frame top-left in draw space, frame = {0,0,w,h}).
// Blend from flags (win 1404AEAE0 `and eax,208h`, lin table unk_C08260 -> GL): 0 (SRC_ALPHA,1-SRC_ALPHA),
// 8 (1-DST_COLOR,ONE), 0x200 (DST_COLOR,ONE), 0x208 (SRC_COLOR,ONE); bit 29 (1404AEB21 `bt edi,1Dh`)
// then sets (DST_COLOR,1-SRC_ALPHA). Callers: CVidCell::Render3d (lin 688270 / win 1404ADDC0),
// CVidCell::FXRender3d (lin 6889E0 / win 1404AD630), FXBltToBack's wrapper 1404AECF0 (no cell).
// BAM v2 (PVRZ) frames go through sub_6873C0 instead; its 0x40000000 flag is MULTIPLY (6877C0: edi 2,
// esi 7), not a glow: VISUALS_PLAN §1 was wrong about it.
inline constexpr uint8_t kRenderTextureBytes[] = {0x4C, 0x89, 0x4C, 0x24, 0x20, 0x55, 0x53, 0x56};
inline constexpr uint8_t kRender3dBytes[] = {0x40, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
inline constexpr uint8_t kFxRender3dBytes[] = {0x40, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55};
inline constexpr uint8_t kRenderTextureBlendBytes[] = {0x25, 0x08, 0x02, 0x00, 0x00};  // and eax, 208h
constexpr uint32_t kRvaRenderTexture = 0x4AEA60, kRvaRender3d = 0x4ADDC0, kRvaFxRender3d = 0x4AD630;
constexpr uint32_t kRvaRenderTextureBlend = 0x4AEAE0;
constexpr size_t kRenderTextureCopy = 5, kRender3dCopy = 6, kFxRender3dCopy = 6;  // whole instructions
// BAM contact shadows: palette entry CVidPalette::SHADOW_ENTRY (= 1, .rdata 14065DA3A) of a cell whose
// "has shadow" byte (+0x130) is set. PST:EE realizes creature palettes without the shadow flag 4 (cdb: flags
// 0x300C0 at win 1404B7C63), so the blob's translucency is the BAM palette's own alpha byte (lin 69EA90 L421).
// Right after realizing, each cell draw path clears entry 1 (0 = invisible) unless +0x130 is set:
//   if (!cell->hasShadow) rgbTempPal[SHADOW_ENTRY] = 0 (or the colour key)
// The lighting module (`[lighting] bam_shadows=0`) NOPs those four `jnz` (75 xx -> 66 90), so entry 1 is
// always cleared: no blob. Each site: `cmp byte [cell+130h], 0; jnz skip; <clear entry 1>`.
//   CVidCell::FXRender3d (FX surface: creatures)  lin 688C90 L44 / win 1404AD91A
//   CVidCell::Render3d                            lin 688270 L87 / win 1404ADF36
//   CPSRangedTranslucentVidCell::Blt8To32TranslucentFade  lin 68E2D0 / win 14049882C
//   CVidCellFade::Blt8To32TranslucentFade         lin 68D9D0 L56 / win 140498E8E
// Creatures whose shadow is another entry (data/bamshadow.tsv): FXRender3d (win 1404AD840) realizes into the temp
// palette dword_1407CAE90 (`lea r14` at 1404AD901), clears entry 1 and calls 1404AD630, which we hook: our hook fixes
// the palette before that function decodes the cell with it.
inline constexpr uint8_t kTempPalLeaBytes[] = {0x4C, 0x8D, 0x35, 0x88, 0xD5, 0x31, 0x00};
constexpr uint32_t kRvaTempPalLea = 0x4AD901;
constexpr uint64_t kVaTempPal = 0x1407CAE90ull;
inline constexpr uint8_t kShadowKeepFxBytes[] = {0x75, 0x0B, 0x0F, 0xB6, 0x05, 0x17, 0x01, 0x1B, 0x00};
inline constexpr uint8_t kShadowKeep3dBytes[] = {0x75, 0x07, 0x0F, 0xB6, 0xC2, 0x44, 0x89, 0x24, 0x87};
inline constexpr uint8_t kShadowKeepRangedBytes[] = {0x75, 0x0B, 0x0F, 0xB6, 0x0D, 0x05, 0x52, 0x1C, 0x00};
inline constexpr uint8_t kShadowKeepFadeBytes[] = {0x75, 0x1C, 0x48, 0x8B, 0x05, 0xD9, 0x33, 0x29, 0x00};
constexpr uint32_t kRvaShadowKeepFx = 0x4AD91A, kRvaShadowKeep3d = 0x4ADF36, kRvaShadowKeepRanged = 0x49882C,
                   kRvaShadowKeepFade = 0x498E8E;

// --- Bottom bar faces (src/engine/portraits.*) -------------------------------------------------------------------------
// CGameSprite::RenderPortraitPST (lin 5661E0 / win 1403E3760) draws the WMP*.BAM cell at sprite+0x5140 (lin +0x5128) with
// CVidCell::Render and flag 0x8000 (stretched to the UI rectangle; BAM V2 blocks: lin 6873C0 / win 1404AE640).
// CGameSprite::UpdatePortraitPST (lin 5086E0 / win 1403F9210) steps it. CVidCell: frame +0x118 (FrameSet win 140499B90),
// cycle +0x11A (SequenceSet win 14049B340), res +0x108, frame entry of the next draw +0x128 (0 = look it up; Render3d win
// 1404ADDC0). CResCell: BAM V2 header +0x70, V1 header +0x68 (IsEndOfSequence win 14049A960).
inline constexpr uint8_t kRenderPortraitPstBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x70};
constexpr uint32_t kRvaRenderPortraitPst = 0x3E3760;
constexpr uint32_t kOffSpriteFaceCell = 0x5140, kOffCellCurFrame = 0x128, kOffBamV2Header = 0x70;
// The face's file is looked up only in the sprite's constructor (win 1403B273F..1403B27E7): res = FindRes(&large portrait, 0x3E8
// = BAM, 0) into the cell's +0x108, its name into +0x110, cycle 0, frame 0. FindRes (win 14048A380 = dimmGetResObject, EEex's label too) looks the file up in the
// resource table, 0 = not there.
inline constexpr uint8_t kFindResBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0xF1};
constexpr uint32_t kRvaFindRes = 0x48A380;

// --- walking into reach (turn-based orders: cast, use an item, attack) ----------------------------
// A walk path is searched on a thread: CGameSprite::SetTarget puts a CSearchRequest at sprite+0x4508 and only
// AIUpdateWalk (win 1403B6D20 L140..; lin 51FFA0) takes its result. CGameSprite::DropSearchRequest (lin 505FB0, win
// 1403C42B0: `mov rbx,[rcx+4508h]`) ends it. CGameArea::CheckLOS(from, to, sprite's visible terrain table, 0, range 0 = the
// area's view distance): lin 1A3E30, win 140190790; SpellPST passes its own spot first and sprite+0x392D (14042E7AD).
inline constexpr uint8_t kDropSearchBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48,
                                               0x8B, 0x99, 0x08, 0x45, 0x00, 0x00};
inline constexpr uint8_t kCheckLosBytes[] = {0x4C, 0x89, 0x4C, 0x24, 0x20, 0x53, 0x57, 0x41, 0x54, 0x41, 0x57,
                                             0x48, 0x83, 0xEC, 0x48, 0x0F, 0xB7, 0x84, 0x24, 0x98, 0x00, 0x00};
inline constexpr uint8_t kLosTerrainBytes[] = {0x4C, 0x8D, 0x8B, 0x2D, 0x39, 0x00, 0x00, 0x48, 0x8D, 0x53, 0x0C};
constexpr uint32_t kRvaDropSearch = 0x3C42B0, kRvaCheckLos = 0x190790, kRvaLosTerrain = 0x42E7AD;
constexpr uint32_t kOffSpriteSearch = 0x4508, kOffSpriteLosTerrain = 0x392D;
// The button the player aims with, m_currentUseButton.m_abilityId (CInfGame::UseMagicOnObject lin 385AF0: type +18772,
// slot +18774, ability +18776, resref +18778; Windows +24: CInfGame::PartyAction 140300FAB / 1403012B0, the resref in
// CGameSprite::OnActionButton 1403D5678). Type 2 item, 5 fired on the spot, 1 / 3 / 4 a spell by its
// resref (PartyAction's other cases all copy it).
inline constexpr uint8_t kUseButtonTypeBytes[] = {0x41, 0x0F, 0xBF, 0x8F, 0x6C, 0x49, 0x00, 0x00};
inline constexpr uint8_t kUseButtonItemBytes[] = {0x0F, 0xBF, 0xB7, 0x6E, 0x49, 0x00, 0x00};
inline constexpr uint8_t kUseButtonResBytes[] = {0x48, 0x8B, 0x92, 0x72, 0x49, 0x00, 0x00};
constexpr uint32_t kRvaUseButtonType = 0x300FAB, kRvaUseButtonItem = 0x3012B0, kRvaUseButtonRes = 0x3D5678;
constexpr uint32_t kOffUseButton = 0x496C;
// Equipment: kOffSpriteItems, kOffSpriteWeaponSlot and -Ability below (the hit dry run); an item's resref is at CItem+0x10
// (CItem::Demand win 14021DF60).
constexpr uint32_t kOffItemRes = 0x10;
// CItem behind its resref: ability count +0x18, uses left per ability (word) +0x1C / +0x1E / +0x20, wear +0x22, flags +0x24
// (EEex-Torment's CItem for this exe, "proven" there; the order of an ITM entry in a CRE: resref, wear, three uses, flags).
// Flag 8 = undroppable (CRE item flags, IESDP), 1 identified, 2 can't be stolen, 4 stolen. Read-checked before every write
// (engine/reach.cpp KeepItem): the uses must be what was just handed out and no unknown flag may be set.
constexpr uint32_t kOffItemUses = 0x1C, kOffItemFlags = 0x24, kItemUndroppable = 8;
constexpr uint32_t kItemIdentified = 1;
// An ITM ability (Item_ability_st, the file's 56 bytes): charges +0x22, what happens when they run out +0x24
// (CScreenInventory::ApplyItemOnSprite lin 3F82B0 a4[17], a4[18]).
constexpr uint32_t kOffAbilityCharges = 0x22, kOffAbilityWhenEmpty = 0x24;
// The running action (CAIAction at +0x3F0): specific id +0x50 and +0x54 (UseItem: slot, ability; Spell: its number),
// string 1 +0x60 (a resref), destination point +0x70 (SpellPoint). UseItem win 140436751..14043682A, SpellPoint 14042F7D6.
inline constexpr uint8_t kActionStringBytes[] = {0x48, 0x8D, 0x93, 0x50, 0x04, 0x00, 0x00};
inline constexpr uint8_t kActionSlotBytes[] = {0x48, 0x63, 0x83, 0x40, 0x04, 0x00, 0x00};
inline constexpr uint8_t kActionAbilityBytes[] = {0x8B, 0x93, 0x44, 0x04, 0x00, 0x00};
inline constexpr uint8_t kActionDestBytes[] = {0x48, 0x8B, 0x83, 0x60, 0x04, 0x00, 0x00};
constexpr uint32_t kRvaActionString = 0x436751, kRvaActionSlot = 0x436787, kRvaActionAbility = 0x43682A,
                   kRvaActionDest = 0x42F7D6;
constexpr uint32_t kOffActionId1 = 0x50, kOffActionString1 = 0x60, kOffActionDest = 0x70;

// --- mouse over the interface ---------------------------------------------------------------------
// uiIsPointOverMenu(CPoint) (lin 58C040, win 140458370): true when any enabled item of a menu on the stack covers the
// point, ignoreEvents or not. Asked by CInfinity::GetWorldCoordinates (the pick and the clicks), double click, wheel and
// keys with the mouse at CChitin+0xFD0 (140305C89).
inline constexpr uint8_t kOverMenuBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10,
                                             0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56,
                                             0x41, 0x57, 0x48, 0x83, 0xEC, 0x60};
inline constexpr uint8_t kChitinMouseBytes[] = {0x48, 0x8B, 0x0D, 0xE8, 0x65, 0x42, 0x00, 0x48, 0x8B, 0x89, 0xD0, 0x0F, 0x00, 0x00};
constexpr uint32_t kRvaOverMenu = 0x458370, kRvaChitinMouse = 0x305C89, kOffChitinMouse = 0xFD0;
constexpr size_t kOverMenuCopy = 5;

// --- menu item by name, with its click shape -------------------------------------------------------
// lin 57CAB0 / win 140453C10: uiItem* of the item called `name` (Lua table lookup), 0 if there is none; the lookup of
// Infinity_SetArea (lin 57CFC0 / win 140449370), which writes the item's area, x y w h at +0x40..+0x4C, and nothing else.
// boundingPoints (the bar's wheel buttons) become menu coordinates once, as the menu is parsed (convertPointsToCPoints lin
// 58D220 / win 14045B060: area x y + point, array of x,y at +0x398, count +0x3A0), and IsPointInBounds (lin 5825D0 / win
// 14044A500) wants the mouse inside both: a moved item must have its points moved too or it never takes a click.
inline constexpr uint8_t kUiFindItemBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8D, 0x15, 0x58, 0xA0, 0x1F, 0x00};
constexpr uint32_t kRvaUiFindItem = 0x453C10;
constexpr uint32_t kOffUiItemX = 0x40, kOffUiItemY = 0x44, kOffUiItemW = 0x48, kOffUiItemH = 0x4C, kOffUiItemPoints = 0x398,
                   kOffUiItemPointCount = 0x3A0;

// --- save list portraits ---------------------------------------------------------------------------
// CScreenLoad/CScreenSave::RefreshGameSlots (lin 3FEF10 / 40C940; win call sites below) build one CSaveGameSlot per save
// (CInfGame::BuildGameSlot lin 38F5A0 / win 1402D1860: game, CString name, CString folder, import flag; both strings are
// destroyed by it; six CResBitmap of 0x90 bytes from +0xA0 for PORTRT0..5.BMP) and push its Lua table
// (CInfGame::PushGameSlot lin 3A3FB0 / win 1402EAB50: portraitN = the bitmap's address, hasPortraitN = file there), which
// stays on top of the stack. drawItem (lin 58F620) copies the bitmap's fields at every draw.
inline constexpr uint8_t kLoadBuildSlotCallBytes[] = {0xE8, 0x18, 0x73, 0xF9, 0xFF};
inline constexpr uint8_t kLoadPushSlotCallBytes[] = {0xE8, 0xE9, 0x05, 0xFB, 0xFF};
inline constexpr uint8_t kSaveBuildSlotCallBytes[] = {0xE8, 0xC8, 0xD2, 0xF8, 0xFF};
inline constexpr uint8_t kSavePushSlotCallBytes[] = {0xE8, 0x99, 0x65, 0xFA, 0xFF};
constexpr uint32_t kRvaLoadBuildSlotCall = 0x33A543, kRvaLoadPushSlotCall = 0x33A562, kRvaSaveBuildSlotCall = 0x344593,
                   kRvaSavePushSlotCall = 0x3445B2;
// CResBitmap::CResBitmap() lin 64DFC0 / win 14047D300; dimmServiceFromFile(CRes*, path, id, default id) win 14048CAC0 (reads
// a file into the resource after freeing what it held, 0 = no such file; called by BuildGameSlot for each BMP).
inline constexpr uint8_t kResBitmapCtorBytes[] = {0x33, 0xD2, 0x66, 0xC7, 0x41, 0x50, 0x00, 0x00};
inline constexpr uint8_t kServiceFromNamedFileBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x40};
inline constexpr uint8_t kLuaPushLightUserdataBytes[] = {0x48, 0x8B, 0x41, 0x10, 0x48, 0x89, 0x10, 0xC7, 0x40, 0x08, 0x02, 0x00, 0x00, 0x00, 0x48, 0x83, 0x41, 0x10, 0x10, 0xC3};
inline constexpr uint8_t kLuaSetFieldBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x4D, 0x8B, 0xD0, 0x48, 0x8B, 0xD9};
constexpr uint32_t kRvaResBitmapCtor = 0x47D300, kRvaServiceFromNamedFile = 0x48CAC0, kRvaLuaPushLightUserdata = 0x0E45F0,
                   kRvaLuaSetField = 0x0E49E0;
constexpr size_t kSizeResBitmap = 0x90;

// --- area searches (test probe PSTF_AreaSearches; the ground truth of the spell area preview) --------------------
// CGameArea::GetAllInRange(centre, CAIObjectType filter, radius, terrain, out list, line of sight, not only creatures): dx^2 +
// (4/3 dy)^2 <= r^2 (lin 1A88B0 / win 1401930E0), the same over a given list (lin 1A7F80 / win 1401932D0), and GetAllInPoly(rect,
// points, count, filter, terrain, out list) (lin 1A9250 / win 140192DD0: Cone of Cold). The copied lengths are whole
// instructions. Filter: CAIObjectType +8 EA, +9 general, +10 race, +11 class (OfType lin 5E1470). The callers' ranges hold
// the projectile code (win 140260000..14028A000: the 30 spell AIUpdate / Fire functions `re.py xref` lists) and Prayer
// (CPersistantEffectPrayer::AIUpdate win 1401BD860).
inline constexpr uint8_t kAllInRangeBytes[] = {0x4C, 0x8B, 0xDC, 0x4D, 0x89, 0x43, 0x18, 0x49, 0x89, 0x4B, 0x08, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x50};
inline constexpr uint8_t kAllInRangeListBytes[] = {0x4C, 0x89, 0x4C, 0x24, 0x20, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr uint8_t kAllInPolyBytes[] = {0x40, 0x53, 0x55, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0xB9, 0x18, 0x0C, 0x00, 0x00};
// The caster level of a mage spell: CDerivedStats::GetWizardLevelCast(stats, class) (lin 181330 / win 140160DB0), as
// CGameSprite::GetCasterLevel (lin 4B96D0 / win 1404130F0) asks it. Called only.
inline constexpr uint8_t kWizardLevelBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB6, 0xC2, 0x48, 0x8B, 0xD9, 0xFF, 0xC8, 0x83, 0xF8, 0x14, 0x77, 0x31};
constexpr uint32_t kRvaWizardLevel = 0x160DB0;
constexpr uint32_t kRvaAllInRange = 0x1930E0, kRvaAllInRangeList = 0x1932D0, kRvaAllInPoly = 0x192DD0;
constexpr size_t kAllInRangeCopy = 7, kAllInRangeListCopy = 5, kAllInPolyCopy = 10;
constexpr uint32_t kRvaProjectilesLo = 0x260000, kRvaProjectilesHi = 0x28A000, kRvaPersistLo = 0x1BD000, kRvaPersistHi = 0x1BE000;

// --- multiplayer engine fixes (modules/mp, docs/MULTIPLAYER_PLAN.md) ------------------------------
// Ported from PSTEE-PassCoop 1.0.0 (prwockle, MIT, src/patch_exe.ps1), which patched a copy of this same exe; here
// the same bytes are written in memory. Each function was read on both sides (Linux names, Windows code) before use.
// 1) CResRef::operator==(char const*), the 8-char case-insensitive compare (whole function, 98 bytes; the head is the manifest, +0x61 is its ret).
inline constexpr uint8_t kMpResrefCompareBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x8B, 0xDA, 0x33, 0xC0, 0x48,
                                                    0x2B, 0xD9, 0x4C, 0x8B, 0xD1, 0x46, 0x0F, 0xBE, 0x04, 0x13};
// 3) CGameAnimationType::SetAnimationType, case 0xF000: its call of the CGameAnimationTypePlanescapeCharacter constructor
// (win 140380400) with no AnimColorData, when a client rebuilds an animation while the host saves (19 bytes).
inline constexpr uint8_t kMpAnimColorsSiteBytes[] = {0x48, 0x8B, 0xC8, 0x48, 0x89, 0x6C, 0x24, 0x20, 0x4C, 0x8B,
                                                     0xC6, 0x0F, 0xB7, 0xD7, 0xE8, 0xF9, 0x24, 0xFE, 0xFF};
// 4) CResRef::CResRef(char const*), the 8-char upper-casing copy (whole function + padding, 64 bytes).
inline constexpr uint8_t kMpResrefCopyBytes[] = {
    0x33, 0xC0, 0x45, 0x33, 0xC9, 0x48, 0x89, 0x01, 0x48, 0x2B, 0xD1, 0x4C, 0x8B, 0xC1, 0x66, 0x90,
    0x42, 0x0F, 0xB6, 0x04, 0x02, 0x84, 0xC0, 0x74, 0x1C, 0x41, 0x88, 0x00, 0x3C, 0x60, 0x76, 0x09,
    0x3C, 0x7B, 0x73, 0x05, 0x2C, 0x20, 0x41, 0x88, 0x00, 0x41, 0xFF, 0xC1, 0x49, 0xFF, 0xC0, 0x41,
    0x83, 0xF9, 0x08, 0x72, 0xDB, 0x48, 0x8B, 0xC1, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC};
// 5) CLUAConsole::Eval(CString,int): the virtual InsertAction call (+0x110) that queues each parsed action on the party member
// (12 bytes). Our routine runs action 388 DisplayStringHeadNoLog through CGameAIBase::DisplayString (win 14017C380) at once.
inline constexpr uint8_t kMpBarkQueueBytes[] = {0x48, 0x8B, 0x01, 0x48, 0x8B, 0xD7, 0xFF, 0x90, 0x10, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaMpResrefCompare = 0x4866E0, kRvaMpAnimColorsSite = 0x39DEF4, kRvaMpResrefCopy = 0x486420;
constexpr uint32_t kRvaMpBarkQueue = 0x225AF7;
// A glowing weapon on the other PCs (engine/weapon_glow.h). CGameEffectColorGlowPulse::ApplyEffect (lin 1D96D0 L105 / win
// 1401C4230): `mov edx,1` before the animation's SetWeaponRangeMode (vtable +0x2B8, 1401C441A); bpl goes into the colour list's
// entry at 1401C445C. CMessageColorUpdate::Run (lin 2940B0 / win 140234100) calls CColorEffects::Apply (lin 60A850 / win
// 14015AB80): node +0 next, +0x10 entry {type, range, +4 colour, +8 period}; animation vtable +0x140 ClearColorEffectsAll, +0x148 SetColorEffect.
inline constexpr uint8_t kWeaponGlowMarkBytes[] = {0xBA, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kColourListApplyBytes[] = {0xE8, 0x35, 0x6A, 0xF2, 0xFF};
constexpr uint32_t kRvaWeaponGlowMark = 0x1C440B, kRvaColourListApply = 0x234146;
constexpr uint32_t kVtAnimClearColours = 0x140, kVtAnimColourEffect = 0x148, kVtAnimWeaponGlow = 0x2B8;
// Spells on the other players' PCs (engine/far_spells.h). BG's CGameSprite::Spell sends CMessageFireProjectile (Run lin 293490 /
// win 1402360D0: DecodeProjectile(number, caster, level 1), Fire with no effects, on every PC but the owner's); PST's four
// cast functions never do. We redirect their DecodeProjectile(number, caster, level, spell) call and watch the projectile's own
// Fire (vtable +0xD0: area, caster id, target id, point, height, 0). RemoveSelf is vtable +0xE0.
inline constexpr uint8_t kDecodeSpellPSTBytes[] = {0xE8, 0xFA, 0xD1, 0xE4, 0xFF};
inline constexpr uint8_t kDecodeSpellPointPSTBytes[] = {0xE8, 0x05, 0xA2, 0xE4, 0xFF};
inline constexpr uint8_t kDecodeForceSpellPSTBytes[] = {0xE8, 0x5B, 0xB1, 0x0F, 0x00};
inline constexpr uint8_t kDecodeForceSpellPointPSTBytes[] = {0xE8, 0x5D, 0x93, 0x0F, 0x00};
inline constexpr uint8_t kVtGenericAnimationEffectBytes[] = {0x30, 0xFA, 0x1C, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kVtSpecialBytes[] = {0xA0, 0x5B, 0x1E, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kVtAddAttachedObjectBytes[] = {0xA0, 0xEA, 0x1B, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kVtLuminocityAnimationEffectBytes[] = {0x60, 0x64, 0x1D, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kVtPSTSpriteAttachedObjectVFXBytes[] = {0xF0, 0x84, 0x1D, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kVtTintScreenBytes[] = {0xE0, 0x7B, 0x1E, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kFarAddObjectBytes[] = {0x40, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x68};
inline constexpr uint8_t kFarAddMessageBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0xF6};
inline constexpr uint8_t kFarAddEffectBytes[] = {0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10, 0x41};
inline constexpr uint8_t kFarAddAttachedBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B};
inline constexpr uint8_t kAttachedUpdateCallBytes[] = {0xE8, 0xD5, 0xA6, 0xE6, 0xFF};
inline constexpr uint8_t kContainerStopTimeBytes[] = {0xE8, 0x95, 0xEF, 0xF4, 0xFF};
constexpr uint32_t kRvaDecodeSpellPST = 0x42F2A1, kRvaDecodeSpellPointPST = 0x432296, kRvaDecodeForceSpellPST = 0x181340, kRvaDecodeForceSpellPointPST = 0x18313E;
// ApplyEffect (vtable slot 2) of the effects that only show something, run on the PC that owns the creature.
constexpr uint32_t kRvaVtGenericAnimationEffect = 0x62B8A8,
                   kRvaVtSpecial = 0x62B900,
                   kRvaVtAddAttachedObject = 0x62B958,
                   kRvaVtLuminocityAnimationEffect = 0x62B850,
                   kRvaVtPSTSpriteAttachedObjectVFX = 0x62B550,
                   kRvaVtTintScreen = 0x62B290;
constexpr uint32_t kVtEffApply = 0x10;  // ApplyEffect's place in an effect's vtable
// CGameObjectArray::Add(array, id*, object, wait), CMessageHandler::AddMessage(handler, message, local), CGameSprite::AddEffect(effect,
// list, no save, now), CGameSprite::AddAttachedObject(object), UpdateSpriteEffect's call of the attached object's AIUpdate.
constexpr uint32_t kRvaFarAddObject = 0x2D0290, kRvaFarAddMessage = 0x228390, kRvaFarAddEffect = 0x3FB060, kRvaFarAddAttached = 0x3B8150,
                   kRvaAttachedUpdateCall = 0x3F9816;
// CGameObjectArray's own variables, as Add (win 1402D0290) uses them: the next running number (1402D02FB, 1402D032A; lin
// m_nextObjectId), the last place in use (1402D02D5), the first free place (1402D02AC) and the array (1402D02B3): 16 bytes a place,
// +0 int16 number (-1 = free), +8 the object. GetShare (win 1402DB2D0) refuses a number that is negative or not below the next one.
constexpr uint64_t kVaObjectNextNumber = 0x14072D858ull, kVaObjectTop = 0x14072D854ull, kVaObjectFreeHead = 0x14072D85Cull,
                   kVaObjectArray = 0x14072D860ull;
// CGameEffect: +0x10 opcode .. +0x48 (GetItemEffect win 140205400), +0x4C (the attached object's kind), +0x5C flags, +0xCC first
// application, +0xD0 the shield's points, +0x110 source id, +0x114 done. An attached object leaves when +0x428 is set.
// Sprite +0x5122 (int16): the casting time of the spell being cast (SpellPointPST win 140431790 L199, ability +0x12). AIUpdate's cast
// sequence (win 1403B4330 L1120..1170) spins the A010SPIN wheel for ROUND_LENGTH * it / 8 ticks when it is over 7. Only the PC that
// runs the caster writes it; on the others it holds whatever was in that memory, so the wheel spun for minutes there.
// CScreenWorld::StartContainer (win 140364350, lin 424720): its call of CTimerWorld::StopTime, on this PC only. The other
// screens do not stop a connected game (EngineDeactivated asks g_pChitin +809 first).
constexpr uint32_t kRvaContainerStopTime = 0x364426;
// Special exits and companions in a multiplayer game (engine/story_travel.*). Call sites: LeaveAreaName asks PlanescapeLeaveAreaName
// (14041A4E8), then SendLeaveAreaNameRequestToServer (14041A656); LeaveAreaNameMultiplayer is called when a guest hears the host's
// announcement (14014C22C), when the host hears a guest's request (14014C471) and for the host's own (1401550F9); in it area and
// entry are read from the exit (1402E1A39 / 1402E1A49) and the entry is looked up (1402E1C42).
inline constexpr uint8_t kStoryWhereBytes[] = {0xE8, 0xE3, 0xDD, 0xE3, 0xFF};
inline constexpr uint8_t kStorySendBytes[] = {0xE8, 0xE5, 0xA9, 0xD3, 0xFF};
inline constexpr uint8_t kStoryTravelHeardBytes[] = {0xE8, 0x8F, 0x54, 0x19, 0x00};
inline constexpr uint8_t kStoryTravelAskedBytes[] = {0xE8, 0x4A, 0x52, 0x19, 0x00};
inline constexpr uint8_t kStoryTravelHostBytes[] = {0xE8, 0xC2, 0xC5, 0x18, 0x00};
inline constexpr uint8_t kStoryReadAreaBytes[] = {0xE8, 0x52, 0x2A, 0x1A, 0x00};
inline constexpr uint8_t kStoryReadEntryBytes[] = {0xE8, 0xE2, 0x28, 0x1A, 0x00};
inline constexpr uint8_t kStoryFindEntryBytes[] = {0xE8, 0x69, 0x1F, 0xEB, 0xFF};
inline constexpr uint8_t kVariableGetBytes[] = {0x40, 0x55, 0x56, 0x57, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00};
inline constexpr uint8_t kNetPlayerIdBytes[] = {0x48, 0x63, 0xC2, 0x80, 0xBC, 0x08, 0xB8, 0x01, 0x00, 0x00, 0x01, 0x75, 0x08};
inline constexpr uint8_t kGiveSlotBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20};
inline constexpr uint8_t kTakeControlBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x40};
constexpr uint32_t kRvaStoryWhere = 0x41A4E8, kRvaStorySend = 0x41A656, kRvaStoryTravelHeard = 0x14C22C, kRvaStoryTravelAsked = 0x14C471,
                   kRvaStoryTravelHost = 0x1550F9, kRvaStoryReadArea = 0x2E1A39, kRvaStoryReadEntry = 0x2E1A49, kRvaStoryFindEntry = 0x2E1C42;
// CMessageCutSceneModeStatus::Run (lin 293610 / win 140234540): the switch itself, on this PC; reads only the byte at message +0x10.
inline constexpr uint8_t kCutsceneRunBytes[] = {0x48, 0x83, 0xEC, 0x38, 0x80, 0x79, 0x10, 0x00, 0x48, 0x8B, 0x0D, 0x29, 0x7D, 0x4F, 0x00};
constexpr uint32_t kRvaCutsceneRun = 0x234540;
constexpr uint32_t kRvaVariableGet = 0x2B4B80, kRvaNetPlayerId = 0x491FB0, kRvaGiveSlot = 0x246800, kRvaTakeControl = 0x149570,
                   kRvaLeaveAreaMultiplayer = 0x2E16C0;
constexpr uint32_t kOffGameVariables = 0xCB20;  // CInfGame's GLOBAL variables, CVariableHash (win 14041AA6D, lin +52000)
constexpr uint32_t kOffSpriteCastTime = 0x5122;
// Effect fields the far copies carry over as they are; EEex's names: +0x4C school, +0x5C flags, +0xCC first call, +0xD0 secondary type,
// +0x110 source id, +0x114 done.
constexpr uint32_t kVtProjFire = 0xD0, kVtProjRemove = 0xE0, kOffAttachedGone = 0x428, kOffEffFirst = 0xCC, kOffEffDone = 0x114,
                   kOffEffSourceId = 0x110, kOffEffKind = 0x4C, kOffEffPoints = 0xD0, kOffEffFlags5C = 0x5C;
// Character maker (modules/chargen). A creature's own name text: CGameSprite::GetName (lin 547A50 / win 1403C9310)
// returns the CString at +0x3620 as it is when the name string number (+0x558) is -1 (`lea rax,[rcx+3620h]` at
// 1403C9337); Marshal (win 1403D2D87) saves 32 bytes of it and Unmarshal (win 1403EE730) reads them back in that case.
// Large portrait resref: +0x58C (CRE 0x3C; CScreenWorld::GetPickPartyPortrait win 140358860 `add rbx,58Ch`, PST mode);
// the constructor loads the bottom bar face from it.
inline constexpr uint8_t kOwnNameBytes[] = {0x48, 0x8D, 0x81, 0x20, 0x36, 0x00, 0x00};
inline constexpr uint8_t kLargePortraitBytes[] = {0x48, 0x81, 0xC3, 0x8C, 0x05, 0x00, 0x00};
constexpr uint32_t kRvaOwnName = 0x3C9337, kRvaLargePortrait = 0x3588BB;
constexpr uint32_t kOffSpriteOwnName = 0x3620, kOffSpriteLargePortrait = 0x58C;
// The Customize screen writes the same base stats: the creature file's fields at file offset + 0x550 (as the large portrait 0x3C ->
// +0x58C, the voices 0xA4 -> kOffSpriteVoices 0x5F4 and the sex 0x237 -> +0x787 above). Small portrait CRE 0x34 -> +0x584; sex
// (the chant's man or woman, kOffSpriteGender's comment) CRE 0x237 -> +0x787. Marshal saves the base stats with the game.
constexpr uint32_t kOffSpriteSmallPortrait = 0x584, kOffSpriteSex = 0x787;
// The inventory's paper doll: CInfGame::RenderAppearance (lin 39C880 / win 1402EB9B0) takes the BAM name in the animation's
// current cell (vtable +2E0h, resref at cell +0x110) and draws "IVP" + its letters 5 to 7. An animation type other than
// PST's own returns no cell and the engine reads through it (crash at win 140486BFC with a BG2 body from the Encounters mod).
inline constexpr uint8_t kPaperDollCellBytes[] = {0xFF, 0x90, 0xE0, 0x02, 0x00, 0x00, 0x48, 0x8D, 0x55,
                                                  0x80, 0x48, 0x8D, 0x88, 0x10, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaPaperDollCell = 0x2EBB42, kVtblAnimCurrentCell = 0x2E0;
// The multiplayer session (engine/net_link.cpp). g_pChitin (qword 14072C270): +0x321 connected, +0x322 hosting, +0x3CC our player
// id, all read by the two functions below; CNetwork is its member at +0x270 (its own player id +0x15C = chitin +0x3CC).
// CGameObject +0x50 the owner's player id, +0x54 the object's number there (CGameRemoteObjectArray::ChangeControl).
inline constexpr uint8_t kInControlBytes[] = {0x48, 0x8B, 0x15, 0x09, 0xB4, 0x35, 0x00, 0x80, 0xBA, 0x21, 0x03, 0x00, 0x00, 0x01, 0x75, 0x0D, 0x8B, 0x41, 0x50, 0x39, 0x82, 0xCC, 0x03, 0x00, 0x00, 0x0F, 0x94, 0xC0, 0xC3, 0xB0, 0x01, 0xC3};
inline constexpr uint8_t kIsHostingBytes[] = {0x33, 0xC0, 0x80, 0xB9, 0x22, 0x03, 0x00, 0x00, 0x01, 0x0F, 0x94, 0xC0, 0xC3};
inline constexpr uint8_t kOnChatMessageBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B, 0x05, 0x2A, 0x66, 0x5D, 0x00};
inline constexpr uint8_t kNetSendMessageBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x6C, 0x24, 0x20, 0x57, 0x41, 0x54, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xE8, 0x32, 0xDB};
constexpr uint32_t kRvaInControl = 0x3D0E60, kRvaIsHosting = 0x4A3A80, kRvaOnChatMessage = 0x14AA70, kRvaNetSendMessage = 0x4934B0;
constexpr uint64_t kVaChitin = 0x14072C270ull;
constexpr uint32_t kOffChitinConnected = 0x321, kOffChitinHosting = 0x322, kOffChitinLocalPlayer = 0x3CC, kOffChitinNetwork = 0x270;
constexpr uint32_t kOffObjRemotePlayer = 0x50, kOffObjRemoteId = 0x54;
// The zero tail of .text (VirtualSize ends at 0x61BE80, its last page at 0x61C000: mapped; tests/tools/test_mp_patches.py)
// PassCoop puts its routines in (0x61BE80..0x61C000; patch 2's cave at 0x61BE80 is unused here,
// engine/floater_owner.h already guards that read).
constexpr uint32_t kRvaMpCaveColors = 0x61BF20, kRvaMpCaveBark = 0x61BFB0, kRvaMpCaveEnd = 0x61C000;

#define PSTF_SYM(n, rva, b, ev) Symbol{n, rva, b, sizeof(b), ev}
// The same for an engine function we call and never patch (CheckSymbol lets another mod's jump in it pass).
#define PSTF_FN(n, rva, b, ev) Symbol{n, rva, b, sizeof(b), ev, true}
// --- round clock for effects (turn-based: effects advance one round at their owner's turn) -------
// CGameSprite::ProcessEffectList (lin 4E21F0, win 1404231E0) runs the persistent effects (poison,
// regeneration, ...; HandlePersistantEffects inlined at 140425C36) only while the world timer runs:
//   140425C36 cmp byte [game+7824h],0 ; jz 140425CC3. We turn the cmp into a call to a stub that
// also answers "skip" (ZF=1) for combatants: their DoT/regen never advance on their own.
inline constexpr uint8_t kPersistGateBytes[] = {0x80, 0xB9, 0x24, 0x78, 0x00, 0x00, 0x00,
                                                0x0F, 0x84, 0x80, 0x00, 0x00, 0x00};
// CGameSprite::HandlePersistantEffects(int ticks) lin 4A46D0, win 140413BF0 (list sprite+0x4768, then
// CPersistantEffectListRegenerated at +0x18D8). CompressTime calls it with many ticks at once: each
// effect fires ticks/15 times (CPersistantEffectRegeneration::AIUpdate lin 2252D0 L41-97).
inline constexpr uint8_t kHandlePersistBytes[] = {0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74,
                                                  0x24, 0x18, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48};
// Natural regeneration (ProcessEffectList win 140423487): heal = (now - stamp) / rate, stamp at
// sprite+0x4B6C ("sub eax,[rsi+4B6Ch]"; "mov [rsi+4B6Ch],eax" at 140423522).
inline constexpr uint8_t kRegenStampBytes[] = {0x2B, 0x86, 0x6C, 0x4B, 0x00, 0x00};
// Effect lists checked by ProcessEffectList: timed +0x4718 (1404237D4), equipped +0x46C8 (1404237E4)
// (lin this+18176/18096: Windows +0x18). CPtrList: head +8, node {next, prev, data +0x10}.
inline constexpr uint8_t kEffListTimedBytes[] = {0x48, 0x8D, 0x8E, 0x18, 0x47, 0x00, 0x00};
inline constexpr uint8_t kEffListEquipBytes[] = {0x48, 0x8D, 0x8E, 0xC8, 0x46, 0x00, 0x00};
// CGameSprite::AIUpdate sets sprite+0x48BC = 1 before ProcessEffectList (1403B43D1): the per-second
// gate ("tick % 15 == id % 15 || [+0x48BC]", win 1404231E0 L134) lets it run at once.
inline constexpr uint8_t kForceEffectsBytes[] = {0xC7, 0x83, 0xBC, 0x48, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00};
// CGameEffect timing (ResolveEffect lin 1DFD20 / win 140209350): +0x24 duration type (4096 = absolute,
// 6/7/8 = delayed; both compared with the world time), +0x28 tick (140209436 / 14020944D).
inline constexpr uint8_t kEffTypeStoreBytes[] = {0xC7, 0x43, 0x24, 0x00, 0x10, 0x00, 0x00};
constexpr uint32_t kRvaPersistGate = 0x425C36, kRvaHandlePersist = 0x413BF0, kRvaRegenStamp = 0x423487;
constexpr uint32_t kRvaEffListTimed = 0x4237D4, kRvaEffListEquip = 0x4237E4, kRvaForceEffects = 0x3B43D1;
constexpr uint32_t kRvaEffTypeStore = 0x209436;
constexpr uint32_t kOffSpriteRegenStamp = 0x4B6C, kOffSpriteEffTimed = 0x4718, kOffSpriteEffEquip = 0x46C8;
constexpr uint32_t kOffEffDurationTemp = 0x11C;  // CGameEffect::m_durationTemp; CGameEffect ctor lin 1FB570 line 89
                                                  // sets this+0x11C = this+0x28 (the input N), EEex m_durationTemp
constexpr uint32_t kOffSpriteForceEffects = 0x48BC, kOffEffType = 0x24, kOffEffTick = 0x28;
constexpr uint32_t kOffEffOpcode = 0x10, kOffEffSpriteSel = 0x4BBC;
// CGameEffect param1/param2: the effect record follows the EFF v2 layout from +8 (opcode +0x10 = v2 0x08,
// timing +0x24 = v2 0x1C, both confirmed on Windows above), so param1 = +0x1C (v2 0x14), param2 = +0x20
// (v2 0x18). Linux CGameEffectColorGlowPulse::ApplyEffect (1D96D0) reads the colour as
// `*((int*)this + 7) >> 8` (+0x1C, 0xBBGGRR00) and the speed/location from `*((_DWORD*)this + 8)` (+0x20).
// Colour effects by opcode (CGameEffect::DecodeEffect lin 2012B0 / win 1401FE380 switch -> vtables):
// 7 ColorChange (E12610), 8 ColorGlowSolid (E12680), 9 ColorGlowPulse (E126F0), 51 ColorTintSolid
// (E12760), 52 ColorLightSolid (E127D0), 61 ColorGlowDissipate (E128B0), 353 TintScreen (E1BDC8; the buffs'
// fade in/out colour, e.g. SPWI406; colour read as bytes 0..2 of param1, CGameEffectTintScreen::ApplyEffect
// lin 1DCAB0 / win 1401E7BE0).
constexpr uint32_t kOffEffParam1 = 0x1C, kOffEffParam2 = 0x20;
// Parent resource of an effect (status icons): CGameEffect keeps the EFF v2 record at its own offsets, so
// +0x90 parent type (1 spell, 2 item), +0x94 parent resref, +0x9C the parent's SPL/ITM flags. Evidence: the
// source resref is compared at +148 in CGameEffectList::RemoveAllEffectsFromSourceRes (lin 1F6EC0 /
// win 140208710, `*(_QWORD *)(v11 + 148)`).
// The dice of an effect. A weapon's damage effect has none: CGameSprite::Damage (lin 4E8A20 / win 140405080) builds it with
// the finished number. A spell's keeps its dice, ApplyEffect rolls them (lin 21F1B0 L368 "this + 14", win 1401C7E50 L267).
constexpr uint32_t kOffEffDiceNum = 0x38, kOffEffDiceSize = 0x3C;
constexpr uint32_t kOffEffParentType = 0x90, kOffEffParentRes = 0x94, kOffEffParentFlags = 0x9C;
// Held creatures still take effects at once: CGameSprite::ProcessEffectList(int) lin 4E21F0, win 1404231E0
// (its per-tick caller is ProcessAI, which held creatures skip). Its once-a-second gate compares the
// AI tick counter sprite+0x3A0 (`mov r8d,[rsi+3A0h]` 14042338C; lin this+232*4, ++ in ProcessAI L653).
inline constexpr uint8_t kProcessEffectListBytes[] = {0x40, 0x55, 0x56, 0x48, 0x8D, 0xAC, 0x24, 0x58,
                                                      0xFE, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xA8, 0x02};
inline constexpr uint8_t kAiTickReadBytes[] = {0x44, 0x8B, 0x86, 0xA0, 0x03, 0x00, 0x00};
constexpr uint32_t kRvaProcessEffectList = 0x4231E0, kRvaAiTickRead = 0x42338C, kOffSpriteAiTick = 0x3A0;
// SetInterrupt(FALSE) (ACTION 86, CGameSprite::ExecuteAction case 86, win 14040CDA9): bit 31 of sprite
// +0x560; scripts do not interrupt while it is set, ProcessAI clears it once no action is left (lin L511).
inline constexpr uint8_t kNoInterruptBytes[] = {0x8B, 0x8F, 0x60, 0x05, 0x00, 0x00};
constexpr uint32_t kRvaNoInterrupt = 0x40CDA9, kOffSpriteFlags = 0x560, kFlagNoInterrupt = 0x80000000u;

// --- combat presentation and pacing -------------------------------------------------------------
// Running: CGameAnimationTypePlanescapeCharacter::SetRunning(int run, int) lin 474370, win 1403A4FA0,
// vtable +0x1F0 (1406472A0); flag +0x1D10, move scale bytes +0x0A/+0x0B = (int) run scale double
// +0x1CF8 (1403A5022) or walk scale +0x1CF0. Other animations: move scale byte +0x0A (GetMoveScale).
inline constexpr uint8_t kSetRunningBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x89, 0x91,
                                               0x10, 0x1D, 0x00, 0x00, 0x48, 0x8B, 0xD9, 0x83};
inline constexpr uint8_t kRunScaleBytes[] = {0xF2, 0x0F, 0x10, 0x83, 0xF8, 0x1C, 0x00, 0x00};
// Action sounds of a Planescape body (engine/engine_fixes.*): GetActionSound (lin 450B50 / win 1403929A0) takes one of `count` (4 at most)
// CResRefs at anim +0x1D18. SetSequence sets count, frame and flag (lin 47C124, 47C15C); the constructor (lin 48FCB0 / win 14038042C) does not.
inline constexpr uint8_t kSlotActionSoundExistsBytes[] = {0x70, 0x2A, 0x39, 0x40, 0x01, 0x00, 0x00, 0x00};  // 140392A70: mov eax,[rcx+1D40h]
constexpr uint32_t kRvaSlotActionSoundExists = 0x6472D0;
inline constexpr uint8_t kSlotSndWalkBytes[] = {0x80, 0x54, 0x39, 0x40, 0x01, 0x00, 0x00, 0x00};  // 140395480: GetSndWalk(name, terrain)
constexpr uint32_t kRvaSlotSndWalk = 0x647190;
// Ticks of a walk per step, the slot after it: 140395590 returns anim +0x24, which nobody sets for these bodies (-1 = every tick).
inline constexpr uint8_t kSlotSndWalkFreqBytes[] = {0x90, 0x55, 0x39, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotSndWalkFreq = 0x647198;
constexpr uint32_t kOffAnimActionSounds = 0x1D38, kOffAnimActionSoundFrame = 0x1D3C, kOffAnimActionSoundOn = 0x1D40;
constexpr int kActionSoundsMax = 4;
inline constexpr uint8_t kSlotSetRunningBytes[] = {0xA0, 0x4F, 0x3A, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSetRunning = 0x3A4FA0, kRvaRunScale = 0x3A5022, kRvaSlotSetRunning = 0x6472A0;
constexpr uint32_t kVtblAnimSetRunning = 0x1F0, kOffAnimRunFlag = 0x1D10, kOffAnimRunScale = 0x1CF8;
constexpr uint32_t kOffAnimWalkScale = 0x1CF0, kOffAnimMoveScale = 0x0A;
// Battle music: CGameArea::AIUpdate (lin 1B8840 L1335-1368, win 14018E30B) counts area+0xFC4 down per
// tick; at 0 the battle song (state word +0xFC2 = 3) ends, above 0 it starts.
inline constexpr uint8_t kBattleCounterBytes[] = {0x83, 0xBF, 0xC4, 0x0F, 0x00, 0x00, 0x1E};
constexpr uint32_t kRvaBattleCounter = 0x18E30B, kOffAreaBattleCounter = 0xFC4;
// Attack roll: CGameSprite::Hit (lin 4C29F0, win 1404147B0) ends with FeedBack(this, 4, total, hit,
// roll, -1, ...) at 140415759 (lin L639). Swing calls Hit at 140433E8A/140433F90/14043422D.
inline constexpr uint8_t kHitFeedbackCallBytes[] = {0xE8, 0xC2, 0x93, 0xFF, 0xFF};
inline constexpr uint8_t kSwingHit1Bytes[] = {0xE8, 0x21, 0x09, 0xFE, 0xFF};
inline constexpr uint8_t kSwingHit2Bytes[] = {0xE8, 0x1B, 0x08, 0xFE, 0xFF};
inline constexpr uint8_t kSwingHit3Bytes[] = {0xE8, 0x7E, 0x05, 0xFE, 0xFF};
// Dry run of Hit (engine::HitNeeds): its d20 (lin L154, CUtil::UtilRandInt(20, ..) + 1, win 1404148C2) is ours and its
// two ApplyCriticals calls (a critical hit L~620 / a critical miss, win 1404154F8 and 1404156D0 -> 1403FC470) do nothing;
// the FeedBack calls (1404153E9, 140415690, 140415759) go through our hooks, which drop them; the roll breakdown for the
// combat log ("Roll:11 +Luck:0 ...") is posted only when CInfGame +0xB990 is set (cmp at 14041542E): 0 for the call.
// Everything else in Hit only reads. The weapon: CGameSprite +0xFB8 m_equipment.m_items (CItem*[]), +0xFC0 selected
// slot (byte), +0xFC2 selected ability (word); read the same way in Swing (win 1404335F0..140433637).
inline constexpr uint8_t kHitRandBytes[] = {0xE8, 0xB9, 0x24, 0x07, 0x00};
inline constexpr uint8_t kHitCrit1Bytes[] = {0xE8, 0x73, 0x6F, 0xFE, 0xFF};
inline constexpr uint8_t kHitCrit2Bytes[] = {0xE8, 0x9B, 0x6D, 0xFE, 0xFF};
inline constexpr uint8_t kHitVerboseBytes[] = {0x83, 0xB9, 0x90, 0xB9, 0x00, 0x00, 0x00};
inline constexpr uint8_t kSwingItemsBytes[] = {0x48, 0x8B, 0x8B, 0xB8, 0x0F, 0x00, 0x00};
inline constexpr uint8_t kSwingSlotBytes[] = {0x0F, 0xB6, 0x83, 0xC0, 0x0F, 0x00, 0x00};
inline constexpr uint8_t kSwingAbilityBytes[] = {0x0F, 0xB7, 0x83, 0xC2, 0x0F, 0x00, 0x00};
constexpr uint32_t kRvaHitRand = 0x4148C2, kRvaHitCrit1 = 0x4154F8, kRvaHitCrit2 = 0x4156D0, kRvaHitVerbose = 0x41542E,
                   kRvaSwingItems = 0x4335F0, kRvaSwingSlot = 0x433629, kRvaSwingAbility = 0x433637;
constexpr uint64_t kVaApplyCriticals = 0x1403FC470ull;
constexpr uint32_t kOffGameVerboseRolls = 0xB990, kOffSpriteItems = 0xFB8, kOffSpriteWeaponSlot = 0xFC0,
                   kOffSpriteWeaponAbility = 0xFC2;
constexpr uint32_t kRvaHitFeedbackCall = 0x415759, kRvaSwingHit1 = 0x433E8A, kRvaSwingHit2 = 0x433F90;
constexpr uint32_t kRvaSwingHit3 = 0x43422D;
// Bit n set = Swing.hitN is the melee roll (maneuvers filter only these). The Windows sites are not in the
// Linux order: measured live (the roll log names the site of every attack, "tbc: roll: ... (site N)"):
// Morte, Annah, Dak'kon, the Nameless One and the Hive thugs swing through site 3, Ignus' fire through site 1.
constexpr uint32_t kMeleeHitSites = 1u << 3;
constexpr uint64_t kVaFeedBack = 0x14040EB20ull, kVaHit = 0x1404147B0ull;
// CGameSprite::FeedBack(uint type, int, int, int, uint, int, CString const&) lin 4BD4E0, win 14040EB20:
// prologue `mov [rsp+10h],rbx` (5 bytes, no RIP operand) for the debug log of every feedback type.
inline constexpr uint8_t kFeedBackBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54};
constexpr uint32_t kRvaFeedBack = 0x40EB20;
// THAC0 / AC words in the derived stats (Hit 140414888: sel ? +0xFF8 : +0x1CA8 THAC0, +0xFEE/+0x1C9E AC).
inline constexpr uint8_t kThac0AcBytes[] = {0xBA, 0x9E, 0x1C, 0x00, 0x00, 0xB8, 0xA8, 0x1C, 0x00, 0x00,
                                            0xB9, 0xF8, 0x0F, 0x00, 0x00};
constexpr uint32_t kRvaThac0Ac = 0x414888, kOffStatThac0 = 0x10, kOffStatAc = 0x06;
// Effects we apply (trip / knockdown prone, standing up): CGameEffect::DecodeEffect(Item_effect_st*,
// CPoint const& source pos, int source id, CPoint const& target pos, int) lin 2012B0, win 1401FE380
// (prologue, 16 bytes); Item_effect_st is the 0x30-byte feature block (CGameEffect::ClearItemEffect lin
// 1EE5A0 / win 1401ED360: probability +18 = 100). Added with the sprite's vtable +0xF0
// CGameSprite::AddEffect(effect, EFFECT_LIST_TIMED, noSave, 1) as CMessageAddEffect::Run does (lin 2941E0,
// win 140233232: movzx r8d, byte [1406490A8] = 1, `call [rax+0F0h]`, [rsp+20h] = 1; lin vtable slot 30).
inline constexpr uint8_t kDecodeEffectBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C,
                                                 0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83};
inline constexpr uint8_t kAddEffectCallBytes[] = {0x44, 0x0F, 0xB6, 0x05, 0x69, 0x5E, 0x41, 0x00, 0x48, 0x8B,
                                                  0x53, 0x10, 0x48, 0x8B, 0x01, 0xC7, 0x44, 0x24, 0x20, 0x01,
                                                  0x00, 0x00, 0x00, 0xFF, 0x90, 0xF0, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaDecodeEffect = 0x1FE380, kRvaAddEffectCall = 0x233237, kVtblAddEffect = 0xF0;
// Melee range fudge: CGameSprite::Attack (lin 4ED490 L354 this+4713 dword, win sub_1403FD990 at 1403FE107
// `cmp [rbx+49BCh], r14d`): set by CGameSprite::Swing (lin 4EAC10 L476/486), cleared by SetCurrAction; while
// set the attacker reaches RANGE_FUDGE (1) cell further.
inline constexpr uint8_t kAttackFudgeBytes[] = {0x44, 0x39, 0xB3, 0xBC, 0x49, 0x00, 0x00};
constexpr uint32_t kRvaAttackFudge = 0x3FE107, kOffSpriteAttackFudge = 0x49BC;
// Attack-round position: word sprite+0x48B2 (lin this+9293 word = +18586): ticks into its attack round, read with
// the weapon-speed attack-frame table to time the swing; 0xFFFF = a new round starts at the next Swing (it rolls
// its speed again). CGameSprite::Swing win 1404338D6 `cmp word [rbx+48B2h], 0FFFFh` (lin 4EAC10 L377).
inline constexpr uint8_t kAttackRoundBytes[] = {0x66, 0x83, 0xBB, 0xB2, 0x48, 0x00, 0x00, 0xFF};
constexpr uint32_t kRvaAttackRound = 0x4338D6, kOffSpriteAttackRound = 0x48B2;
// The same place reads the table: word sprite+0x4864 = the speed rolled for this round (0..10), then the animation's
// vtable +0x198 CGameAnimationType::GetAttackFrameType(attacks, speed, position) (lin 49E4E0, slot +0x1A0). Win 140433A16
// `movzx r8d, byte [rbx+4864h]` .. `sub dl, 5` (attacks over 5) .. `call [rax+198h]`, lin 4EAFCD.
inline constexpr uint8_t kAttackSpeedBytes[] = {0x44, 0x0F, 0xB6, 0x83, 0x64, 0x48, 0x00, 0x00, 0x48, 0x8B, 0x01, 0x66, 0x83,
                                                0xFA, 0x05, 0x7E, 0x03, 0x80, 0xEA, 0x05, 0xFF, 0x90, 0x98, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaAttackSpeed = 0x433A16, kOffSpriteAttackSpeed = 0x4864, kVtblAttackFrame = 0x198;
// Selection lines: word sprite+0x49AE counts them; over 8 CGameSprite::PlaySound(SOUND_SELECT) plays the annoyed ones
// (lin 5389C0 L320 this+9419, win 1403D8113 `cmp word [r13+49AEh], 8`).
inline constexpr uint8_t kSelectClicksBytes[] = {0x66, 0x41, 0x83, 0xBD, 0xAE, 0x49, 0x00, 0x00, 0x08};
constexpr uint32_t kRvaSelectClicks = 0x3D8113, kOffSpriteSelectClicks = 0x49AE;
constexpr uint8_t kEffectListTimed = 1;
// PST attached spell objects (Submerge the Will, shields, armors: opcode 375 CGameEffectAddAttachedObject lin
// 212920 / win 1401BEAA0): CGameSprite::UpdateSpriteEffect (lin 50F9C0, win 1403F97A0) walks a count byte at
// sprite+0x5120 (1403F97D2 `movzx r12d, byte [rcx+5120h]`) and CProjectilePSTSpriteAttachedObject* slots at
// sprite+0x50D0 (1403F9800 `mov r14, [r15+50D0h]`; lin +20744 / +20664). Each object ends at an absolute world
// time at +0x3FC, 0 = none (CProjectilePSTSpriteAttachedObject::AIUpdate lin 2E7070 L498 this+253, win
// 140264A0D `mov edx, [rsi+3FCh]` then `cmp [rcx+7820h], edx`); at the end it clears the sprite's spell state
// (Submerge the Will: sprite+1508 bit 0). That timer is outside the effect lists: the round clock shifts it too.
inline constexpr uint8_t kAttachedCountBytes[] = {0x44, 0x0F, 0xB6, 0xA1, 0x20, 0x51, 0x00, 0x00};
inline constexpr uint8_t kAttachedListBytes[] = {0x4D, 0x8B, 0xB7, 0xD0, 0x50, 0x00, 0x00};
inline constexpr uint8_t kAttachedEndBytes[] = {0x8B, 0x96, 0xFC, 0x03, 0x00, 0x00};
constexpr uint32_t kRvaAttachedCount = 0x3F97D2, kRvaAttachedList = 0x3F9800, kRvaAttachedEnd = 0x264A0D;
constexpr uint32_t kOffSpriteAttachedCount = 0x5120, kOffSpriteAttached = 0x50D0, kOffAttachedEnd = 0x3FC;
constexpr int kMaxAttached = 10;
// CProjectilePSTSpriteAttachedObject::AIUpdate (lin 2E7070 / win 140263EF0), run from the owner's every tick
// (CGameSprite::AIUpdate -> UpdateSpriteEffect): kind byte +0x42C (140263F72 `movzx eax, byte [rcx+42Ch]`); kinds 8
// (an aura re-applying its effects) and 0xD (Conflagration's burn: 2d6 and a spread) count the word +0x434 down by
// one per update (1402640D0 `movzx eax, word [rcx+434h]`) and act at 0, then reset it to ROUND_LENGTH.
inline constexpr uint8_t kAttachedKindBytes[] = {0x0F, 0xB6, 0x81, 0x2C, 0x04, 0x00, 0x00};
inline constexpr uint8_t kAttachedPulseBytes[] = {0x0F, 0xB7, 0x81, 0x34, 0x04, 0x00, 0x00};
constexpr uint32_t kRvaAttachedKind = 0x263F72, kRvaAttachedPulse = 0x2640D0;
constexpr uint32_t kOffAttachedKind = 0x42C, kOffAttachedPulse = 0x434;
// Kinds 5 (Shroud of Shadows) and 6 (SPWI504) have no end stamp: op 375 gives them their effect's ticks as a count (+0x40C in
// both games), one off per update (140264275 `mov eax, [rsi+40Ch]`); at 1 the closing picture plays and they go.
inline constexpr uint8_t kAttachedCountdownBytes[] = {0x8B, 0x86, 0x0C, 0x04, 0x00, 0x00};
constexpr uint32_t kRvaAttachedCountdown = 0x264275, kOffAttachedCountdown = 0x40C;
// The kind op 369 gives its object (CGameEffectLuminocityAnimationEffect::ApplyEffect, lin 1E1AA0): a picture, nothing else.
constexpr uint8_t kAttachedPicture = 0xFF;
// Bumping: CGameSprite::CheckBumpable (lin 505B10, win 1403BC870) answers whether a creature may be pushed
// aside by a walker (EA_ENEMY never is). Called from CGameSprite::AIUpdate (1403B539B) and
// CGameSprite::ClearBumpPath (lin 50B260 / win 1403BFB50, at 1403BFB82); both `call` rel32.
inline constexpr uint8_t kBumpCall1Bytes[] = {0xE8, 0xD0, 0x74, 0x00, 0x00};
inline constexpr uint8_t kBumpCall2Bytes[] = {0xE8, 0xE9, 0xCC, 0xFF, 0xFF};
constexpr uint32_t kRvaBumpCall1 = 0x3B539B, kRvaBumpCall2 = 0x3BFB82;
constexpr uint64_t kVaCheckBumpable = 0x1403BC870ull;
// Confusion: CGameSprite::ProcessAI calls CGameSprite::SpecialStateProcessing (lin 570B80, win 14043B4E0) at 140422BDD,
// `call` rel32. While STATE 0x80000000 is on the creature runs no script; in PST mode a d10 is rolled when its own AI
// tick (+0x3A0) % 75 == its id (+0x48) % 75 (14043B5BC): 0 = op 110 instead of the confusion + RandomWalk, 1-5
// RandomTurn, 6 Attack(ANYONE), 7 GroupAttack, 8 RunningAttack, 9 nothing. The pick is written to the engine's scratch
// action first (`lea rcx, 1407ADD20` at 14043B59B; its first word is the action id).
inline constexpr uint8_t kSpecialStatesCallBytes[] = {0xE8, 0xFE, 0x88, 0x01, 0x00};
inline constexpr uint8_t kConfusionTickBytes[] = {0x44, 0x8B, 0x8B, 0xA0, 0x03, 0x00, 0x00};
inline constexpr uint8_t kDoActionLeaBytes[] = {0x48, 0x8D, 0x0D, 0x7E, 0x27, 0x37, 0x00};
constexpr uint32_t kRvaSpecialStatesCall = 0x422BDD, kRvaConfusionTick = 0x43B5BC, kRvaDoActionLea = 0x43B59B;
constexpr uint64_t kVaSpecialStates = 0x14043B4E0ull;
constexpr uint32_t kStateConfused = 0x80000000u, kConfusionPeriod = 75;
// The engine's name/health text over the creature under the mouse: uiHandleTooltip (lin 588240, win 140457D40) calls
// CInfGame::RenderCharacterTooltip(int id, CString) (lin 36E750, win 1402EC680; the callee frees the CString, id -1 =
// draw nothing) at 140457DA8, `call` rel32. Drawn in the UI pass, so it lands over the HUD.
inline constexpr uint8_t kCharTooltipCallBytes[] = {0xE8, 0xD3, 0x48, 0xE9, 0xFF};
constexpr uint32_t kRvaCharTooltipCall = 0x457DA8;
constexpr uint64_t kVaRenderCharTooltip = 0x1402EC680ull;
// The path searches: CChitin::Update (lin 6603A0, win 1404A6350) calls SearchThreadMain (lin 341660, win 1402AEAB0)
// itself, on the game thread; each search copies the live search map (memmove of bitmap +288) and works on the copy.
inline constexpr uint8_t kSearchCallBytes[] = {0xE8, 0x4D, 0x86, 0xE0, 0xFF};
constexpr uint32_t kRvaSearchCall = 0x4A645E;
constexpr uint64_t kVaSearchThreadMain = 0x1402AEAB0ull;
// Per-tick sprite update: CGameSprite vtable slot 3 (+0x18, VA 140649340) = CGameSprite::AIUpdate 1403B4330
// (lin 53A510): Animate (frames), effects, walking. Turn-based pacing (Trip swing) and the prone frames hook it.
inline constexpr uint8_t kSlotAIUpdateBytes[] = {0x30, 0x43, 0x3B, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kAIUpdateBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x55, 0x41};
constexpr uint32_t kRvaSlotAIUpdate = 0x649340, kRvaAIUpdate = 0x3B4330;
// CGameSprite::SetCursor(int) (lin 5534F0, win 1403E67C0; vtable win slot 21, lin 22): the cursor over a creature. Cursor 12
// (the axe) over a hostile one in state 0 (CInfGame +0x78B0) when CInfGame +0xA2B0 (count of the selected group's members)
// is not 0 (win 1403E69D6), or in state 2 with cursor mode 12. The cursor object: CBaldurChitin +0x10C0 (win 1403E69EF, the
// name field before the game pointer; lin +0x1110), its shape CInfCursor +0x558 (win 1402CE29C, lin 3611CD).
inline constexpr uint8_t kSlotSpriteCursorBytes[] = {0xC0, 0x67, 0x3E, 0x40, 0x01, 0x00, 0x00, 0x00};
inline constexpr uint8_t kSpriteSetCursorBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57};
inline constexpr uint8_t kSpriteCursorSelBytes[] = {0x80, 0xBE, 0xB0, 0xA2, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotSpriteCursor = 0x6493D0, kRvaSpriteSetCursor = 0x3E67C0, kRvaSpriteCursorSel = 0x3E69D6;
constexpr uint32_t kOffGameSelectedCount = 0xA2B0, kOffChitinCursor = 0x10C0, kOffCursorShape = 0x558;
// CGameAnimationTypePlanescapeCharacter::SetSequence(short) lin 47C040 / win 1403AB4F0, vtable +0x170
// (140647220): picks the cycle word +0x1CE8 (walk: 4 = run cycle while IsRunning, else 5; die 1/5 -> 10..12)
// and the current CVidCell* +0xCD0 (`CVidCell::FrameSet(*(a1+3280), 0)`). The run/walk cycle is chosen here
// only: flipping SetRunning mid-walk keeps the old frames until the sequence is set again.
inline constexpr uint8_t kSlotAnimSetSeqBytes[] = {0xF0, 0xB4, 0x3A, 0x40, 0x01, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSlotAnimSetSeq = 0x647220, kVtblAnimSetSeq = 0x170, kOffAnimCycle = 0x1CE8, kOffAnimCell = 0xCD0;
constexpr int16_t kAnimCycleRun = 4, kAnimCycleWalk = 5;  // SetSequence(10): 4 while IsRunning (and a run cell), else 5
// CVidCell::FrameSet(ushort) lin 68B710 / win 140499B90 `mov [rcx+118h], dx`: frame word +0x118, sequence
// word +0x11A (CVidCell::SequenceSet); CVidCell::GetSequenceLength(ushort) lin 68B4E0 / win 14049A4E0.
inline constexpr uint8_t kFrameSetBytes[] = {0x66, 0x89, 0x91, 0x18, 0x01, 0x00, 0x00, 0xB8};
inline constexpr uint8_t kSeqLengthBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B};
constexpr uint32_t kRvaFrameSet = 0x499B90, kRvaSeqLength = 0x49A4E0;  // frame/sequence words: kOffCellFrame, kOffCellSeq above
// Sprite sequences (CGameSprite::SEQ_*): attack 0, damage 4, die 5, ready 7, shoot 8, twitch 9, walk 10,
// attack slash/backslash/jab 11/12/13 (the PST animation's SetSequence switch, win 1403AB4F0).
constexpr int16_t kSeqAttack = 0, kSeqDamage = 4, kSeqDie = 5, kSeqShoot = 8, kSeqSlash = 11, kSeqBackslash = 12, kSeqJab = 13;
// Hit sound by the target's RESDATA armour: CPlanescape::EffectDamageDecodeHitSound(uint damage type,
// CGameSprite*) lin 5AC450 / win 1402503F0 (HIT_02<A+armor> for 0x100000), called by CGameEffectDamage::ApplyEffect
// with rcx = g_PST (1401C92AB `mov rcx, cs:14072C8F0`). Damage type = op 12 param2: 0 crushing (HIT_03<A+armor>),
// 0x100000 piercing (HIT_02), 0x800000 missile (HIT_04), 0x1000000 slashing (HIT_01); lin 5AC450 branches.
inline constexpr uint8_t kHitSoundBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x48, 0x89};
inline constexpr uint8_t kHitSoundPstBytes[] = {0x48, 0x8B, 0x0D, 0x3E, 0x36, 0x56, 0x00};
constexpr uint32_t kRvaHitSound = 0x2503F0, kRvaHitSoundPst = 0x1C92AB;
// Damage-type hit visuals (the Icewind Dale look): CGameSprite::StartSpriteEffect(effect, intensity, duration)
// lin 50C680 / win 1403EC260. It reads DMGTYPES ANIMATION1/2 from CInfGame's CRuleTables: ANIMATION2 at game +
// 0x4110 and ANIMATION1 at game + 0x4190, each 16 eight-byte CResRefs in DMGTYPES row order (0 FIRE,
// 5 ELECTRICITY, 6 COLD, 8 ACID). Windows: 1403ECA32 `add r8, 4190h`, 1403ECB1F `add r8, 4110h`.
inline constexpr uint8_t kStartSpriteEffectBytes[] = {0x40, 0x55, 0x53, 0x56, 0x41, 0x56, 0x41, 0x57,
                                                      0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x40, 0x48};
constexpr uint32_t kRvaStartSpriteEffect = 0x3EC260;
constexpr uint32_t kOffGameDamageAnim2 = 0x4110, kOffGameDamageAnim1 = 0x4190;
// Sprite VVCs: CGameSprite::AddVVC(CResRef const&) lin 5228E0 / win 1403BAB60 and
// CGameSprite::RemoveVVC(CResRef const&, uchar) lin 522D70 / win 1403DD540. The uchar is the VVC/BAM
// discriminator (1 = VVC, 2 = BAM) in CVisualEffect::Remove. Used for the BG2 status rings.
inline constexpr uint8_t kAddVVCBytes[] = {0x40, 0x55, 0x56, 0x41, 0x57, 0x48, 0x8B, 0xEC,
                                           0x48, 0x83, 0xEC, 0x70, 0x48, 0x8B, 0x05, 0x65};
inline constexpr uint8_t kRemoveVVCBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83,
                                              0xEC, 0x20, 0x8B, 0x89, 0x24, 0x4C, 0x00, 0x00};
constexpr uint32_t kRvaAddVVC = 0x3BAB60, kRvaRemoveVVC = 0x3DD540;
// That call itself (lin 221042): left out for a wound's damage.
inline constexpr uint8_t kHitSoundCallBytes[] = {0xE8, 0x33, 0x71, 0x08, 0x00};
constexpr uint32_t kRvaHitSoundCall = 0x1C92B8;
constexpr uint64_t kVaPlanescape = 0x14072C8F0ull;
constexpr uint32_t kHitSoundCrushing = 0, kHitSoundPiercing = 0x100000;
// CAIObjectType of a creature at sprite +0x30 (EA +0x38 = kOffSpriteEa): EA +8, general +9, race +10, class +11
// (CAIObjectType::GetClass lin 5E4DE0), instance id dword +12, special cases +16..20, specifics +21, gender +22,
// alignment +23 (CAIObjectType::Set lin 5E1A20, FlushToString lin 5E4960). SPECIFIC.IDS: 2 Nameless One, 9 Morte;
// checked live with PSTF_Class (tests/ingame/tbc_moves.lua logs every party member's class and specifics).
constexpr uint32_t kOffSpriteClass = 0x3B, kOffSpriteSpecific = 0x45;
constexpr uint32_t kOffSpriteRace = 0x3A;       // race +10 of the same object
constexpr uint32_t kOffSpriteFacing = 0x446E;   // short, the way it faces now, 0..15 (CProjectile::GetStart win 14028DDE0; lin +0x4456)
constexpr uint32_t kOffSpriteGeneral = 0x39;    // general +9 of the same object (GENERAL.IDS 4 undead)
constexpr uint32_t kOffSpriteAlignment = 0x47;  // alignment +17h of it (ALIGNMEN.IDS; GetAlignment lin 5139C0 reads type +23)
// Faction (FACTION.IDS, 2 Dustmen): CPlanescape::PushFactionInfo lin 59C300 `*((_BYTE *)a2 + 1503)` (win 140259C50
// reads [a2+5DFh]); CGameAIBase::ExecuteAction writes it from CRE 0x8F (win 14016C8E0 `[v79+5DFh]`).
constexpr uint32_t kOffSpriteFaction = 0x5DF;
constexpr uint8_t kRaceCraniumRat = 10;         // RACE.IDS 10 Cranium_RAT
// Saving throws: CGameEffect::CheckSave(effect, sprite, u8& x6) lin 1FBED0, win 1401EC460; returns
// 0 = saved. Save flags effect +0x40 (bits 0..4), bonus +0x44 (lin L177/L226).
inline constexpr uint8_t kCheckSaveBytes[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
// The sprite's roll bytes: death, wands, polymorph, breath, spell, magic resistance, probability, wild mage level, wild
// surge. CGameSprite::ProcessEffectList (win 1404231E0 L173..) rolls all nine again on every pass, as do AIUpdate
// (1403B4330 L230) and QuickLoad (1403D8DF0 L254): effects added in one pass share rolls, across passes they do not.
constexpr uint32_t kOffSpriteRolls = 0x49A0;
// Sprite +0x3910, renderable (PST only, 1 from the constructor): 0 = CGameSprite::Render returns at once in PST mode
// (win 1403DD820 L194), CFloatMessage::Render skips its texts and the target searches skip the creature
// (GetAllInRange, Spell, GroupAttack ...). Written by the action SetRenderable(object, bool) through
// CMessageSetRenderable::Run (lin 292C20, win 140238B10 L26: mov [rax+3910h], ecx) and by the cinematic spells
// (CPsSpellAbyssalFury / CelestialHost / Conflagration / DeathBolt::AIUpdate).
inline constexpr uint8_t kRenderableStoreBytes[] = {0x89, 0x88, 0x10, 0x39, 0x00, 0x00};
constexpr uint32_t kRvaRenderableStore = 0x238B4B, kOffSpriteRenderable = 0x3910;
// CInfinity +0x45C: a spell cinematic drives the camera; CInfinity::SetScrollDest then takes a destination outside the
// area unclamped (win 140309478: cmp dword ptr [rcx+45Ch], 0; jnz). Nothing of ours moves the view while it is set.
inline constexpr uint8_t kCineCameraBytes[] = {0x83, 0xB9, 0x5C, 0x04, 0x00, 0x00, 0x00};
// CInfButtonArray +0x1FB0: button type per slot (int32). OnRButtonPressed (lin 35F620 L165/L213, win 1402C7544) sends
// list slot 11 (type 56) to the list branch with entry = type + scroll (+0x2264) - 34 = scroll + 22: no description for
// the 12th entry of a 12-entry list. Our hotbar shifts the scroll index by 22 - 11 around that one call.
constexpr uint32_t kOffBarTypes = 0x1FB0;
constexpr int32_t kBarTypeSlot11 = 56, kBarSlot11Shift = 11;
constexpr uint32_t kRvaCineCamera = 0x309478, kOffInfCineCamera = 0x45C;
constexpr uint32_t kRvaCheckSave = 0x1EC460, kOffEffSaveFlags = 0x40, kOffEffSaveBonus = 0x44;
// Magic resistance (statusfx "spell resisted"): CheckSave compares the target's derived magic resistance (word
// +0x26, win 1401EC59F `movsx eax, word [rdx+26h]`) with the resist roll (its 8th argument, r12 =
// [rbp+3Fh+arg_38]); the first effect of a spell that is resisted prints "Spell resisted" (strref 0xF00519,
// 1401EC61F) and marks the roll `or byte [r12], 80h` (1401EC713; lin 1FBED0 L179 `*a8 = v19 | 0x80`), so the
// mark appearing during one CheckSave call = that spell was resisted by that creature, once per spell.
inline constexpr uint8_t kResistMarkBytes[] = {0x41, 0x80, 0x0C, 0x24, 0x80};
constexpr uint32_t kRvaResistMark = 0x1EC713;
// The "Save vs. <type> : N" feedback of a save made: CheckSave reads the feedback options (CInfGame +0xB918, bit 1
// = message with the number, bit 8 = overhead strref) once, at win 1401ECB3A `mov eax, [rcx+0B918h]` (lin 1FBED0
// L443 `v48 = *(g_pBaldurChitin[547] + 11846)`), then posts one of the two lines (AddMessage 1401ECC59 / 1401ECD01).
// `xor eax, eax` there = neither line; the earlier "Spell resisted" read (1401EC5CD) is a separate load.
inline constexpr uint8_t kSaveFeedbackReadBytes[] = {0x8B, 0x81, 0x18, 0xB9, 0x00, 0x00};
constexpr uint32_t kRvaSaveFeedbackRead = 0x1ECB3A;
// Floating text (the rising "Damage: 7", "Heal: 3", spell names...): every CFloatMessage goes through
// CGameArea::AddToFloaterList(area, msg, replace_owner, to_combat_log) (lin 1BC4F0, win 14018FED0; callers:
// CGameEffectDamage/Heal/HealTransfer::ApplyEffect, CInfGame::FeedBack, CGameAIBase::FloatMessage/ExecuteAction...).
// Prologue push rbp / push rsi / push rdi / sub rsp,20h = 8 bytes. CFloatMessage (0x80 bytes, lin GetText/GetOwnerID/
// GetColor/GetFloatType, win 140161CF0 `mov eax,[rcx+3Ch]`, 140161CE0 `[rcx+54h]`): text CString +0x28, owner id
// +0x3C, colour +0x40, float type +0x54. A swallowed message is freed as the function's own merge path does:
// its destructor (call at 14018FFE6 -> 140161CB0) then sized operator delete(p, 0x80) (call at 14018FFF3 -> 1404E8140).
inline constexpr uint8_t kAddFloaterBytes[] = {0x40, 0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x20};
inline constexpr uint8_t kFloaterDtorCallBytes[] = {0xE8, 0xC5, 0x1C, 0xFD, 0xFF};
inline constexpr uint8_t kFloaterDeleteCallBytes[] = {0xE8, 0x48, 0x81, 0x35, 0x00};
constexpr uint32_t kRvaAddFloater = 0x18FED0, kRvaFloaterDtorCall = 0x18FFE6, kRvaFloaterDeleteCall = 0x18FFF3;
constexpr uint64_t kVaFloaterDtor = 0x140161CB0ull, kVaSizedDelete = 0x1404E8140ull;
constexpr uint32_t kOffFloatText = 0x28, kOffFloatOwner = 0x3C, kOffFloatColor = 0x40, kOffFloatType = 0x54;
// CScreenWorld::StartDeath (lin 429990, win 140364630: sets CInfGame +0x78C1 = 4, SetCursor, then
// CGameArea::HandleNamelessDeath 1401976F0 at L24; one caller, AsynchronousUpdate 140353B20): the protagonist's
// death once its reaction movie is done. Both outcomes queue a party action: HandleNamelessDeath (lin 1A04B0)
// heals him (op 17 at L207), JumpToPoint(own position), then CInfGame::PartyAction(LEAVEAREALUA to the area's
// revival point, L522) and a SET_SPRITE_SEQUENCE get-up; otherwise LEAVEAREALUA AR0202 (the Mortuary, lin L135).
// Prologue mov [rsp+10h],rbx (5 bytes, no RIP use).
inline constexpr uint8_t kStartDeathBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
constexpr uint32_t kRvaStartDeath = 0x364630;
// Resting and passing time. CInfGame::CanRestParty(uint& strref, uchar) (lin 37AD20, win 1402D28B0; the same callees: CanSaveGame,
// GetSinglePermission(6), opcode 0x152's own strref): 0 = refused, *strref the words every OnRestButtonClick shows (world:
// Lua showBottomMessage, lin 42E260; the other screens: TEXT_popup_info + POPUP_INFO, win 140335720). Prologue `mov [rsp+18h],rbx`
// (5 bytes). CTimerWorld::AddCurrentTime(ticks) (lin 345AE0, win 1402B2D90; this = CInfGame + 7820h, script action 353
// AdvanceTime at lin 197460 L2365): ignores 384h ticks and less, else world time += ticks, day/night of the area; a guest's
// goes to the host (sub_140157630), the host's to everybody.
inline constexpr uint8_t kCanRestPartyBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
inline constexpr uint8_t kAddCurrentTimeBytes[] = {0x81, 0xFA, 0x84, 0x03, 0x00, 0x00, 0x0F, 0x86, 0xA0, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaCanRestParty = 0x2D28B0, kRvaAddCurrentTime = 0x2B2D90;
constexpr size_t kCanRestCopy = 5;
constexpr uint32_t kAddTimeMin = 0x384;
// CGameEffectDamage::ApplyEffect (lin 21F1B0, win 1401C7E50; prologue push rbp / push rbx / push r12 = 5 bytes):
// its "Damage: N" floater (lin L886 strref 0x5614) carries no damage type; the effect's param2 (+0x20) high word
// does (DisplayDamageAmount lin 1FD5D0 L203 `*(this+8)` with the low word cleared; win 14020397B reads +1Ch amount).
inline constexpr uint8_t kDamageApplyBytes[] = {0x40, 0x55, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57};
constexpr uint32_t kRvaDamageApply = 0x1C7E50;
// CGameEffectHeal::ApplyEffect (opcode 17; lin 216280, win 1401D06C0; prologue mov [rsp+18h],rbx = 5 bytes, no RIP use): its
// "Heal N" floater is posted for EA 2 (the party) only (lin L257 `EA_PC == v36[8]`), so nobody else's healing was seen.
inline constexpr uint8_t kHealApplyBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
constexpr uint32_t kRvaHealApply = 0x1D06C0;
// CGameEffect resource (EFF v2 0x28) at +0x30: CGameEffectPlaySound::ApplyEffect (lin 1EE760 `this + 48`;
// win 1401D924C `lea rdx, [rcx+30h]` then CGameEffect::PlaySound). Op 369 (sticky BAM) reads its BAM there.
inline constexpr uint8_t kEffResLeaBytes[] = {0x48, 0x8D, 0x51, 0x30};
constexpr uint32_t kRvaEffResLea = 0x1D924C, kOffEffRes = 0x30;
// Colour refresh flag: the colour effects (CGameEffectColorGlowPulse/GlowSolid/TintSolid/LightSolid::ApplyEffect,
// lin 1D96D0 etc.) set sprite +0x48CC (lin this+4653*4 = 0x48B4: Windows sprite fields sit 0x18 further here, as
// the force flag 0x48BC vs lin 0x48A4); ProcessEffectList (win 1404231E0) then clears the animation's colours
// (`cmp dword [rsi+48CCh], 0` at 1404239A1, then vtable +0x140 ClearColorEffectsAll; lin L543 / +328) and the
// re-applied effects set them again. A creature held by the round clock still runs ProcessEffectList every tick
// (HeldEffectsTick) but its expiry ticks do not move, so statusfx quiets a cut glow's colour at once.
inline constexpr uint8_t kColorRefreshBytes[] = {0x83, 0xBE, 0xCC, 0x48, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaColorRefresh = 0x4239A1, kOffSpriteColorRefresh = 0x48CC;
// Overhead text height: CMessageDisplayText::Run (lin 293970 L97, win 140234960) calls the creature's
// animation CalculateFxRect(CRect&, CPoint& ref, z) (`mov rcx,[rax+3950h]; mov r9d,[rax+14h]; call
// [r10+8]`: Windows slot +8, one destructor; lin slot 2) and puts the text ref.y + z (sprite +0x14) above
// the feet. ref = the current frame's centre point (+1, or +6 for PST characters with a flag).
inline constexpr uint8_t kFxRectCallBytes[] = {0x48, 0x8B, 0x88, 0x50, 0x39, 0x00, 0x00, 0x44, 0x8B,
                                               0x48, 0x14, 0x4C, 0x8B, 0x11, 0x41, 0xFF, 0x52, 0x08};
constexpr uint32_t kRvaFxRectCall = 0x234960, kSlotCalcFxRect = 0x08, kOffSpriteZ = 0x14;
// Action bar: game:GetButtonArray() = CInfGame+0x79C0 (tolua 14046102E); 12 CButtonData of 0x2A0
// (PreRenderButton lin 3608B0: this + 672 * i); icon resref at +0 (GetQuickSlotData lin 357760).
inline constexpr uint8_t kButtonArrayBytes[] = {0x48, 0x8D, 0x97, 0xC0, 0x79, 0x00, 0x00};
constexpr uint32_t kRvaButtonArray = 0x46102E, kOffGameButtonArray = 0x79C0, kButtonDataSize = 0x2A0;
// CInfButtonArray::PostRenderButton (lin 3602F0, win 1402C8000): slot = array + 0x2A0 * i (1402C808C),
// icon CResRef at slot +0x128 (`lea rbx,[rsi+128h]` compared with "STONSPEL", 1402C82F5; count word
// +0x294 for CIcon::RenderIcon at 1402C82D9), disabled flag at slot +0x29C (1402C8097). Measured in
// game: weapons II232, spells SP093..SP096, items II175 at +0x128 + 0x2A0 * i.
inline constexpr uint8_t kBarIconBytes[] = {0x48, 0x8D, 0x9E, 0x28, 0x01, 0x00, 0x00};
inline constexpr uint8_t kBarDisabledBytes[] = {0x8B, 0x86, 0x9C, 0x02, 0x00, 0x00};
constexpr uint32_t kRvaBarIcon = 0x2C82F5, kRvaBarDisabled = 0x2C8097, kOffBarIcon = 0x128, kOffBarDisabled = 0x29C;
// Charges of an item that does not stack: UpdateButtons (lin 3588B0 L800-828, L1005) writes CItem::GetUsageCount there and 0 into
// the count; PostRenderButton (win 1402C8000) hands both words to CIcon::RenderIcon.
constexpr uint32_t kOffBarCount = 0x294, kOffBarCharges = 0x298;
// The engine's full button list (static CInfButtonArray::pList, a CPtrList: count at +0x18) and its scroll index
// (button array +0x2264): with more than 12 entries UpdateButtons (lin 3588B0 L900-960, win 1402CA5F0) shows 10
// of them from FindIndex(pList, [this+0x2264]) in slots 1..10 (2..10 in states 113/114) and puts the scroll
// arrows in slots 0 and 11 (win 1402CD29F `mov rcx,cs:qword_14072D848`, 1402CD2CC `mov edx,[r14+2264h]`).
// UpdateButtons refills the slots from the list at the index. State dword at +0x1FE4 (1402CA8FA).
inline constexpr uint8_t kBarListBytes[] = {0x48, 0x8B, 0x0D, 0xA2, 0x05, 0x46, 0x00};
inline constexpr uint8_t kBarScrollBytes[] = {0x41, 0x8B, 0x96, 0x64, 0x22, 0x00, 0x00};
inline constexpr uint8_t kUpdateButtonsBytes[] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18,
                                                  0x48, 0x89, 0x78, 0x20, 0x55, 0x41, 0x54, 0x41, 0x55};
constexpr uint32_t kRvaBarList = 0x2CD29F, kRvaBarScroll = 0x2CD2CC, kRvaUpdateButtons = 0x2CA5F0;
constexpr uint64_t kVaButtonList = 0x14072D848ull;
constexpr uint32_t kOffBarScroll = 0x2264, kOffBarState = 0x1FE4, kOffPtrListCount = 0x18;
// CGameSprite::SetDirection(short) lin 509880 / win 1403E6F90: the direction it turns to (+0x446C, the
// sprite turns there in its own update). 16 directions, 0 south, 4 west, 8 north, 12 east.
inline constexpr uint8_t kSetDirectionBytes[] = {0x44, 0x0F, 0xBF, 0x89, 0x6E, 0x44, 0x00, 0x00, 0x4C, 0x8B, 0xC1};
constexpr uint32_t kRvaSetDirection = 0x3E6F90;
// Missile of Patience (CPsSpellMissileOfPatience, caster level 11+: it hovers and waits for targets). AIUpdate lin
// 3090B0 / win 1402756D0: a player's missile ends itself (RemoveSelf, vtable +0xE0 on Windows: 140275765) once the
// game's cursor mode byte CInfGame +0x78B8 is no longer 20 (140275748 `cmp byte [rbx+78B8h],14h`); a target click
// puts the target's object id + 1 into the caster at +0x5124 (14027579D `mov ecx,[rax+5124h]`); each shot is one
// call of TransferEffects (lin 2DA020 / win 140294DA0) at 14027581B, then AIUpdate re-arms the cursor (SetState 2,
// mode 20) and clears the target (-1, 140275838).
inline constexpr uint8_t kMopCursorBytes[] = {0x80, 0xBB, 0xB8, 0x78, 0x00, 0x00, 0x14};
inline constexpr uint8_t kMopTargetBytes[] = {0x8B, 0x88, 0x24, 0x51, 0x00, 0x00};
inline constexpr uint8_t kMopShotCallBytes[] = {0xE8, 0x80, 0xF5, 0x01, 0x00};
constexpr uint32_t kRvaMopCursor = 0x275748, kRvaMopTarget = 0x27579D, kRvaMopShotCall = 0x27581B, kRvaMopTransfer = 0x294DA0;
constexpr uint32_t kOffGameCursorMode = 0x78B8, kOffSpriteMopTarget = 0x5124;
// Multi-fire spells (Ice Knife 2207, Force Missiles 2405, Elemental Strike 2410): the first missile flies with the
// cast; CPsSpellForceMissile/IceKnife::TransferEffects add the rest to the caster's count (lin sprite +0x510C, win
// +0x5124: the field Missile of Patience uses for its target) and CallBack arms the target cursor (CInfGame +0x78B8 =
// 20, SetState 2) for a party caster. A click on a creature runs CPlanescape::MultiFireSpell(g_PST, target, caster)
// (lin 5A38E0 / win 140257B10, from CGameSprite::OnActionButton): one missile, count - 1, SetState(0, 0) after the
// last. The spell number is sprite +0x5128 (win 140257B75 `mov eax,[rcx+5128h]`).
inline constexpr uint8_t kMultiFireBytes[] = {0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x08, 0x45, 0x89, 0x43, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54};
inline constexpr uint8_t kMultiFireSpellBytes[] = {0x8B, 0x81, 0x28, 0x51, 0x00, 0x00};
// CInfGame::SetState(state, arg) prologue (lin 36DA40 / win 1402F3240).
inline constexpr uint8_t kGameSetStateBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20};
// CGameArea object lists for area effects (CProjectileConeOfCold::Fire: GetAllInPoly front list area +0xC18 head, win
// 140192DD0; GetAllInPolyBack back list +0xC50 head, win 140192F60). Nodes: next +0, object id +0x10.
constexpr uint32_t kOffAreaFrontHead = 0xC18, kOffAreaBackHead = 0xC50;
constexpr uint32_t kRvaMultiFire = 0x257B10, kRvaMultiFireSpell = 0x257B75, kRvaGameSetState = 0x2F3240;
constexpr uint32_t kOffSpriteMultiLeft = 0x5124, kOffSpriteMultiSpell = 0x5128;
// "Thrown by the cast" flag of the two classes (their constructors' second argument: DecodeProjectile 1, MultiFireSpell 0). Set =
// TransferEffects adds the missiles left to the caster's count: CPsSpellIceKnife::Fire win 14028A5C0 / lin 2CC320 (a1 + 1060 in
// both), CPsSpellForceMissile::Fire win 14028A1A0 (a1 + 1044) / lin 2CC9D0 (this + 258 dwords).
constexpr uint32_t kOffIceKnifeFirst = 0x424, kOffForceMissileFirst = 0x414;
// g_PST (kVaPlanescape) +0x6B4: a hovering Missile of Patience is up (Fire sets 1, RemoveSelf 0; AIUpdate 140275758
// `mov dword [rax+6B4h], 0`).
inline constexpr uint8_t kMopFlagBytes[] = {0xC7, 0x80, 0xB4, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaMopFlag = 0x275758, kOffPstMopUp = 0x6B4;
constexpr uint8_t kCursorModeTarget = 20;
// Projectiles are objects of type 0 (CGameObject +8) with the caster at +0x68 (DeliverEffects win
// 140282F3F `mov eax,[rbx+68h]`); every projectile class has AIUpdate at vtable slot 3 (+0x18, e.g.
// CProjectileAdder::AIUpdate 140261CA0 in vtable 140631510) and CGameObject::GetObjectType
// (140173050: movzx eax, byte [rcx+8]; ret) at slot 1: the check that a vtable met at runtime is one.
inline constexpr uint8_t kGetObjectTypeBytes[] = {0x0F, 0xB6, 0x41, 0x08, 0xC3};
constexpr uint32_t kRvaGetObjectType = 0x173050, kVtblDelete = 0x00, kVtblObjGetType = 0x08, kVtblObjAIUpdate = 0x18, kOffProjSource = 0x68;
// Visibility: CGameSprite::Render (lin 562A10, win 1403DD820) takes the area's CVisibilityMap at
// area+0xB88 (1403DD9D5 `lea rbx,[rdx+0B88h]`: +0 tile words, +8 width in tiles) and draws a sprite
// only if the tile word under it has EXPLORED_FLAG 0x8000 (rdata 14063976C) and any bit of
// VISIBILITY_MASK 0x7FFF (140639770): one bit per character slot (GetCharacterId: slots 0..14), tiles
// 32 x 32 px (rdata 140639772/3). Area size in px: area+0x688 / +0x68C.
inline constexpr uint8_t kVisMapLeaBytes[] = {0x48, 0x8D, 0x9A, 0x88, 0x0B, 0x00, 0x00};
inline constexpr uint8_t kVisMaskBytes[] = {0x00, 0x80, 0x14, 0x18, 0xFF, 0x7F, 0x20, 0x20};
constexpr uint32_t kRvaVisMapLea = 0x3DD9D5, kRvaVisMasks = 0x63976C, kOffAreaVisMap = 0xB88, kOffAreaWidthPx = 0x688,
                   kOffAreaHeightPx = 0x68C;
constexpr uint16_t kVisExplored = 0x8000, kVisCombat = 0x4000;  // slot 14: no party member uses it
// A creature drawn although no party member sees it: CGameObject +0x4C is the "seen" countdown that
// CGameSprite::Render needs > 0 (lin 562A10 L204 `*((__int16 *)this + 38) > 0`). Clairvoyance sets it
// for every creature it shows: CGameArea::ShowMonstersInArea (lin 1B8460, win 1401A0F90) at 1401A108C
// `inc cx; shl cx,2; mov [rax+4Ch],cx` = (VISIBLE_DELAY 7 + 1) * 4 = 32.
inline constexpr uint8_t kShowMonstersVisBytes[] = {0x66, 0xFF, 0xC1, 0x66, 0xC1, 0xE1, 0x02, 0x66, 0x89, 0x48, 0x4C};
constexpr uint32_t kRvaShowMonstersVis = 0x1A108C, kOffObjVisible = 0x4C;
constexpr int16_t kVisibleCount = 32;
// Attacks per round: derived stats +0x12 (short, CDerivedStats::NumAttacksShortToFloat encoding; Swing
// lin 4EAC10 L423 `v23[9]`, win 1404334E0 `v37 = 7338` = stats 0x1C98 + 0x12). A half attack (1.5,
// 2.5 ...) is real on the swing slot that comes up when the sprite's half-attack counter is even:
// Swing win 140434F9B `movzx eax, byte [rbx+50C4h]` ... `(v & 1) == 0` ... 140434FCB `inc [rbx+50C4h]`
// (lin 4EAC10 L1465-1470, there +0x50AC).
inline constexpr uint8_t kHalfAttackBytes[] = {0x0F, 0xB6, 0x83, 0xC4, 0x50, 0x00, 0x00};
// Any derived stat by its STATS.IDS number: CDerivedStats::GetAtOffset(short) lin 180220 / win 14015F1F0
// (switch over 202 stats, each `movsx eax, word [rcx+N]`; test probe PSTF_Stat). Prologue, 16 bytes.
inline constexpr uint8_t kStatAtBytes[] = {0x48, 0x83, 0xEC, 0x38, 0x0F, 0xBF, 0xC2, 0xFF,
                                           0xC8, 0x3D, 0xC9, 0x00, 0x00, 0x00, 0x0F, 0x87};
constexpr uint32_t kRvaStatAt = 0x15F1F0;
constexpr uint32_t kRvaHalfAttack = 0x434F9B, kOffSpriteHalfAttack = 0x50C4, kOffStatNumAttacks = 0x12;
// Bored voice lines: CScreenWorld +0xA8 counts AsynchronousUpdate passes; above Bored Timeout a random
// party member says SOUND_BORED (lin 4308B0 L1075-1099, win 140353B20 L523 `++*(a1 + 168)` at
// 140354B28 `inc dword [r14+0A8h]`).
inline constexpr uint8_t kBoredIncBytes[] = {0x41, 0xFF, 0x86, 0xA8, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaBoredInc = 0x354B28, kOffWorldBored = 0xA8;
constexpr int kVisTile = 32;
// Stopping a walk: CMessageDropPath::Run (lin 293C30, win 1402355D0) drops the path and, if the
// sprite's sequence (+0x4428) is SEQ_WALK (10, rdata 1406490FE), sets SEQ_READY (7, rdata 1406490F6)
// through CGameSprite::SetSequence (lin 50A270, win 1403E8800); else the walk cycle keeps playing in place.
inline constexpr uint8_t kDropPathSeqBytes[] = {0x0F, 0xB6, 0x05, 0xEA, 0x3A, 0x41, 0x00, 0x66, 0x39, 0x81, 0x28, 0x44,
                                                0x00, 0x00, 0x75, 0x11, 0x0F, 0xB6, 0x15, 0xD2, 0x3A, 0x41, 0x00};
inline constexpr uint8_t kSetSequenceBytes[] = {0x40, 0x55, 0x53, 0x56, 0x41, 0x54, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC};
constexpr uint32_t kRvaDropPathSeq = 0x23560D, kRvaSetSequence = 0x3E8800, kOffSpriteSequence = 0x4428;
constexpr uint16_t kSeqCast = 2, kSeqReady = 7, kSeqWalk = 10;
// Item use: the action handlers CGameSprite::UseItem(target) (lin 4D5180, win 140436690) and
// UseItemPoint() (lin 4D6CB0, win 140437B90) run every tick the action is current; a quick item can
// start and finish between two frames. Prologues: `mov [rsp+18h|10h], rbx` (5 bytes) first.
inline constexpr uint8_t kUseItemBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
inline constexpr uint8_t kUseItemPointBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18};
constexpr uint32_t kRvaUseItem = 0x436690, kRvaUseItemPoint = 0x437B90;
// Potions drunk on the inventory screen: CScreenInventory::DrinkPotion (lin 3F86D0 L78-82, win 140331920 L42-46)
// applies an item with file flag 0x4000 and ability type 1/5 straight onto the sprite through
// CScreenInventory::ApplyItemOnSprite(this, slot, sprite id, ability, CAIObjectType&, CItem*) (lin 3F82B0,
// win 140330940; its only caller): no UseItem action, so a turn-based fight never saw it. Item charges go down inside it.
inline constexpr uint8_t kInvApplyItemBytes[] = {0x40, 0x55, 0x53, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
constexpr uint32_t kRvaInvApplyItem = 0x330940;
// Cursor mode: CInfGame::SetState(state, arg) (lin 36DA40, win 1402F3240) stores the state word at
// CInfGame+0x78B0 (1402F327A `mov [rbx+78B0h], si`): 0 = normal, other = aiming a spell/ability/item.
inline constexpr uint8_t kGameStateStoreBytes[] = {0x66, 0x89, 0xB3, 0xB0, 0x78, 0x00, 0x00};
constexpr uint32_t kRvaGameStateStore = 0x2F327A, kOffGameState = 0x78B0;
// Lingering spells: CProjectileArea::AIUpdate (lin 308680, win 140262180: clouds, Pacify, Tasha's) and
// CPsSpellSwarmCurse::AIUpdate (lin 2F8E30, win 1402783F0) fly until "arrived" (+0x3E8, both test it
// first: 140262222 / 140278422 `cmp dword [reg+3E8h], 0`), then count down one tick per AIUpdate and
// pulse their effects (area: every +0x3EC ticks; swarm: every 75 ticks of its duration counter).
inline constexpr uint8_t kAreaAIBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB7, 0x41, 0x60, 0x48, 0x8B, 0xD9};
inline constexpr uint8_t kSwarmAIBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89,
                                            0x7C, 0x24, 0x20, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr uint8_t kAreaArrivedBytes[] = {0x83, 0xBB, 0xE8, 0x03, 0x00, 0x00, 0x00};
inline constexpr uint8_t kSwarmArrivedBytes[] = {0x83, 0xB9, 0xE8, 0x03, 0x00, 0x00, 0x00};
// CPsSpellGlobeOfInvulnerability::AIUpdate (lin 302560 / win 140273030): the globe sits on its caster for the
// spell's duration and re-applies its protection to everyone inside every few ticks (AIUpdateFly + DecodeProjectile).
// It never "arrives": a lingering object from its first tick, paced like a cloud (one round of ticks per caster round).
inline constexpr uint8_t kGlobeAIBytes[] = {0x40, 0x55, 0x53, 0x57, 0x41, 0x55, 0x48, 0x8D, 0x6C, 0x24, 0xC1, 0x48};
constexpr uint32_t kRvaGlobeAI = 0x273030;
// Its time: 75 world ticks per caster level, set once in the constructor as the world time it goes at (win +0x3FC, 1402733A1
// `mov eax, [rdi+3FCh]`, `cmp [rcx+7820h], eax`; lin dword 253). An int16 (+0x420 in both, AIUpdate's first line) counts down
// from ROUND_LENGTH; at 0 everyone within 120 gets the spell's 3 s protection again.
constexpr uint32_t kOffGlobeEnd = 0x3FC, kOffGlobePulse = 0x420;
// Ice Knife's miss: CPsSpellIceKnife::OnArrival (lin 2FBD70 / win 14028FD50) sets the target (+0x6C) to -1 (14028FEBF)
// and the melt time +0x3FC = world time (CInfGame +0x7820) + 45 ticks per caster level (14028FEF2; the constructor
// leaves it 0). AIUpdate (lin 30C3C0 / win 140273DE0, vtable 140633DA0) then lets the knife fall (z +0x14 to 0) and looks
// for creatures within its reach (CheckForTargets) every tick until world time >= +0x3FC (140273F17), when it melts.
// CheckForTargets makes the cold's THAC0 penalty last the time left until +0x3FC (at a hit: 3 s per caster level).
inline constexpr uint8_t kIceKnifeAIBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x48, 0x8B, 0x05};
inline constexpr uint8_t kIceKnifeMissBytes[] = {0xC7, 0x43, 0x6C, 0xFF, 0xFF, 0xFF, 0xFF};
inline constexpr uint8_t kIceKnifeMeltSetBytes[] = {0x44, 0x89, 0x83, 0xFC, 0x03, 0x00, 0x00};
inline constexpr uint8_t kIceKnifeMeltReadBytes[] = {0x8B, 0x87, 0xFC, 0x03, 0x00, 0x00};
constexpr uint32_t kRvaIceKnifeAI = 0x273DE0, kRvaIceKnifeMiss = 0x28FEBF, kRvaIceKnifeMeltSet = 0x28FEF2,
                   kRvaIceKnifeMeltRead = 0x273F17;
constexpr uint64_t kVaIceKnifeVtbl = 0x140633DA0ull;
constexpr uint32_t kOffIceKnifeTarget = 0x6C, kOffIceKnifeZ = 0x14, kOffIceKnifeMelt = 0x3FC;
// The game freeze owner: g_PST +0x674 (sub_14025AB10 = CPlanescape::SetGameFreeze stores the projectile id, -1 none).
// PST's cinematic spells (Celestial Host, Elysium's Fires, Mechanus Cannon, Blacksphere, Blade Storm, Howl...) take it
// and freeze the world while they play: CPsSpellCelestialHost::AIUpdate 140268F1C `cmp [r10+674h], eax`.
inline constexpr uint8_t kFreezeOwnerBytes[] = {0x41, 0x39, 0x82, 0x74, 0x06, 0x00, 0x00};
constexpr uint32_t kRvaFreezeOwnerCmp = 0x268F1C, kOffPstFreezeOwner = 0x674;
constexpr uint32_t kRvaAreaAI = 0x262180, kRvaSwarmAI = 0x2783F0, kRvaAreaArrived = 0x262222,
                   kRvaSwarmArrived = 0x278422, kOffProjArrived = 0x3E8;
// Swarm Curse once landed (CPsSpellSwarmCurse::AIUpdate, win 1402783F0 / lin 2F8E30): its int16 duration counter goes down one
// per update and every victim in its list is bitten whenever the new value is a multiple of 75 (win +998, lin word 493); at 0
// the insects fly off and it removes itself. Before that an int16 delay counts down (win +1006, lin word 497). The victims =
// a CPtrList of object ids taken once, as it lands: head node at +1192 (lin +1184), node: next +0, id +0x10.
constexpr uint32_t kOffSwarmLeft = 0x3E6, kOffSwarmDelay = 0x3EE, kOffSwarmVictims = 0x4A8;

// Camera: CInfGame::CenterOnGroupLeader (lin 36D7F0, win 1402D31C0) ends with
// jmp CInfinity::SetViewPosition(inf = area+0x5D8, x - w/2, y - h/2, 1) (lin 3AE2B0, win 140309630).
inline constexpr uint8_t kSetViewPosBytes[] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x44,
                                               0x89, 0x40, 0x18, 0x89, 0x50, 0x10, 0x57, 0x48};
inline constexpr uint8_t kCenterLeaderJmpBytes[] = {0xE9, 0xC5, 0x63, 0x03, 0x00};
constexpr uint32_t kRvaSetViewPos = 0x309630, kRvaCenterLeaderJmp = 0x2D3266;

// Gore (material hit effects). CGameSprite::AddBlood(short, short dir, short type) (lin 50D8F0 / win 1403B83F0,
// confirmed: type 7 = CBlood::EXPLODING_DEATH builds a CBlood, every other type goes to StartSpriteEffect(0,
// type, 0); called from CGameEffectDamage::DisplayCriticalBam / ApplyEffect, CGameEffectDeath::ApplyEffect).
// Prologue `push rbx; push rsi; push rdi; sub rsp,60h` (8 bytes), then a RIP-relative load.
inline constexpr uint8_t kAddBloodBytes[] = {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B, 0x05, 0xD9,
                                             0x0B, 0x37, 0x00, 0x48, 0x33, 0xC4, 0x48, 0x89, 0x44, 0x24, 0x58, 0x48};
constexpr uint32_t kRvaAddBlood = 0x3B83F0;
constexpr size_t kAddBloodCopy = 8;
// Sprite position: AddBlood passes *(i32*)(sprite+12), *(i32*)(sprite+16) to CBlood::CBlood as the point;
// animation id: the u16 at anim+8 (lin CGameAnimationTypePlanescapeCharacter::Render passes it to
// AnimTypeIsTranslucent), anim = sprite+0x3950 (kOffSpriteAnim).
constexpr uint32_t kOffSpritePosX = 12, kOffSpritePosY = 16, kOffAnimId = 8;
// Which of the area's draw lists an object is in: CGameObject::GetVertListType win 140173750 (movzx eax, byte [rcx+28h]), lin 176FE0;
// LIST_BACK (drawn first, under all others): CGameSprite::MoveToBack win 1403D4F65 cmp r8b, [14062C8A8], lin 506030.
constexpr uint32_t kOffObjectVertList = 0x28;
constexpr uint64_t kVaListBack = kImageBase + 0x62C8A8;
// CGameArea::Render -> CInfinity::Render (tiles only: CInfTileSet::Render between DrawBeginSort/EndSort,
// lin 3AB3D0), before any object: the floor draw point (lin 1BB560 / win 14019E725 -> 1403062B0).
inline constexpr uint8_t kTileRenderCallBytes[] = {0xE8, 0x86, 0x7B, 0x16, 0x00};
constexpr uint32_t kRvaTileRenderCall = 0x19E725;
constexpr uint64_t kVaInfinityRender = 0x1403062B0ull;

// Dialogue ability rolls (src/engine/dialog.*). CGameDialogEntry::Display (lin 6302B0 / win 1401AC580) writes
// the NPC line and every reply whose CGameDialogReply::Hold (lin 62F530 / win 1401AE070, its only caller)
// passes; a failing reply gets number byte -1. Display prologue: `mov [rsp+20h],rbx` (5 bytes) then pushes.
inline constexpr uint8_t kDialogDisplayBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55,
                                                  0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC, 0x24, 0x70, 0xFF, 0xFF, 0xFF};
constexpr uint32_t kRvaDialogDisplay = 0x1AC580;
constexpr size_t kDialogDisplayCopy = 5;
inline constexpr uint8_t kDialogHoldBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x57, 0x41,
                                               0x56, 0x48, 0x81, 0xEC, 0x70, 0x02, 0x00, 0x00};
constexpr uint32_t kRvaDialogHold = 0x1AE070;
// CGameDialogEntry: replies CGameDialogReply** +0x08, count i32 +0x10 (Display win L220-227, lin `a1+8`/`a1+16`).
constexpr uint32_t kOffEntryReplies = 0x08, kOffEntryReplyCount = 0x10;
// CGameDialogReply: flags u32 +0 (1 has text, 2 has condition, 0x20 = listed by Display's first loop), text
// strref +4, display handle +0x98, selected +0xA0, number byte +0xA4 (-1 hidden), condition source CString
// +0xA8 and its "parse again" flag +0xB0 (Hold win 1401AE0D0/1401AE0F1, lin L20-26).
constexpr uint32_t kOffReplyFlags = 0x00, kOffReplyText = 0x04, kOffReplyNumber = 0xA4, kOffReplySelected = 0xA0,
                   kOffReplyCond = 0xA8;
// CScreenWorld (chitin +0x1148): in-dialogue byte +0xAA0, CGameDialogSprite* +0x898 (OnDialogReplyClick
// win 14035B870 / lin 427E40). CGameDialogSprite: entries +0x10, count +0x18, current entry +0x50, the reply
// number colour Display gets as its 3rd argument +0x5C (EnterDialog win 1401AD9AB..1401ADA23 / lin 631A00).
constexpr uint32_t kOffWorldInDialog = 0xAA0, kOffWorldDialogSprite = 0x898;
constexpr uint32_t kOffDlgEntries = 0x10, kOffDlgEntryCount = 0x18, kOffDlgCurrent = 0x50, kOffDlgNumColor = 0x5C;
// CGameDialogSprite +0x54: 1 while a dialogue runs (EnterDialog `+84 = 1` win 1401AD9C6; EndDialog lin 62E050 sets 0).
constexpr uint32_t kOffDlgActive = 0x54;
// CGameDialogSprite +0x4C: id of the creature speaking the node on screen (Reload lin 62C470 `a1 + 76` = the
// GetNearestDialogMatch result for the DLG it jumps to; win 1401AEED3 `mov [rsi+4Ch], ebx`).
constexpr uint32_t kOffDlgSpeaker = 0x4C;
// Stats the CheckStat triggers read: sprite + (dword +0x4BBC ? 0xFE8 : 0x1C98) (kOffSpriteStats*,
// EvaluateStatusTrigger win case 0x4045), abilities as shorts: STR +0x4E, INT +0x52, WIS +0x54, DEX +0x56,
// CON +0x58, CHR +0x5A (CDerivedStats::GetAtOffset cases 36..42, win 14015F1F0).
constexpr uint32_t kOffStatStr = 0x4E, kOffStatInt = 0x52, kOffStatWis = 0x54, kOffStatDex = 0x56, kOffStatCon = 0x58,
                   kOffStatChr = 0x5A;

// Lock rolls (src/engine/locks.*). CGameSprite::ExecuteAction (lin 4FDCC0 / win 14040BCD0) runs action 145
// PickLock (lin 4DC5D0 / win 14041EA30) at 14040D53D and 148 BashDoor (lin 4DD980 / win 1403FE480) at
// 14040D70C, both `call rel32`; each is called again every AI tick until it returns ACTION_DONE (-1).
// ACTION_NORMAL 0 / INTERRUPTABLE 1 / DONE -1 / ERROR -2 / STOPPED -3 (Linux .data BF1D82..BF1D8C).
inline constexpr uint8_t kPickLockCallBytes[] = {0xE8, 0xEE, 0x14, 0x01, 0x00};
inline constexpr uint8_t kBashDoorCallBytes[] = {0xE8, 0x6F, 0x0D, 0xFF, 0xFF};
constexpr uint32_t kRvaPickLockCall = 0x40D53D, kRvaBashDoorCall = 0x40D70C;
constexpr uint64_t kVaPickLock = 0x14041EA30ull, kVaBashDoor = 0x1403FE480ull;
// Their one random number: CUtil::UtilRandInt(10, LUCK) (lin 674E80 / win 140486D80: clamp(rand()%10 + luck,
// 0, 9)). PickLock 14041EC9C: total = it + LOCKPICKING (stats +0x36), luck stats +0x42; opens when total >
// difficulty and difficulty != 100 (win L110-158). BashDoor 1403FE7CB: total (i16) = it + STRMOD[STR
// +0x4E].BEND_BARS + STRMODEX[STREXTRA +0x50].BEND_BARS; same test (win L140-174).
inline constexpr uint8_t kPickLockRandBytes[] = {0xE8, 0xDF, 0x80, 0x06, 0x00};
inline constexpr uint8_t kBashRandBytes[] = {0xE8, 0xB0, 0x85, 0x08, 0x00};
constexpr uint32_t kRvaPickLockRand = 0x41EC9C, kRvaBashRand = 0x3FE7CB;
constexpr uint64_t kVaUtilRandInt = 0x140486D80ull;
constexpr uint32_t kOffStatLockpicking = 0x36, kOffStatLuck = 0x42, kOffStatStrExtra = 0x50;
// Hide in the best conditions (engine/stealth.*). CGameSprite::Hide (lin 4D9080 / win 140414250), script action 18: d100 (100 always
// fails) minus HIDE_DARK_BONUS 20 when CPlanescape::IsSpriteInDark (lin 5A5CE0 / win 140257570, `call` at 1404144BD) must not
// be over the stealth skill, and CGameArea::GetNearest (`call` at 14041442C) must find no enemy in sight (-1). Success: modal
// state 3, feedback 0x11, invisibility for HIDE_FREQUENCY 3 rounds. The stat that forbids it (1404144DE: +0x1B10 / +0x27C0 = the
// stats +0xB28) is opcode 144's button 0 (lin 1D4990).
// The modal state byte: CGameSprite::SetModalState(uchar, int) lin 5224E0 / win 1403E7DE0 (the port calls it IsSpriteInDark) reads it.
inline constexpr uint8_t kHideBytes[] = {0x40, 0x55, 0x56, 0x41, 0x54, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xC1};
inline constexpr uint8_t kHideNearestCallBytes[] = {0xE8, 0x7F, 0x04, 0xD8, 0xFF};
inline constexpr uint8_t kHideDarkCallBytes[] = {0xE8, 0xAE, 0x30, 0xE4, 0xFF};
inline constexpr uint8_t kModalReadBytes[] = {0x0F, 0xB6, 0x81, 0x21, 0x37, 0x00, 0x00};
constexpr uint32_t kRvaHide = 0x414250, kRvaHideNearestCall = 0x41442C, kRvaHideDarkCall = 0x4144BD, kRvaModalRead = 0x3E7DEF;
constexpr uint32_t kOffStatNoStealth = 0xB28, kOffSpriteModal = 0x3721;
// CGameSprite::TryToTurn(CGameSprite* undead) lin 4F1750 / win 140435750 (callers: CheckModal, opcode 334): its roll is one rand() call,
// (rand() & 0x7FFF) >> 13. Visual range: CGameSprite::GetVisualRange lin 22C3E0 / win 1403D0950 = 32 * byte +0x507C; turning uses half.
inline constexpr uint8_t kTryToTurnBytes[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x48, 0x8D, 0xAC, 0x24, 0x20, 0xFF, 0xFF, 0xFF};
inline constexpr uint8_t kTurnRandCallBytes[] = {0xE8, 0x8E, 0xC1, 0x15, 0x00};
constexpr uint32_t kRvaTryToTurn = 0x435750, kRvaTurnRandCall = 0x435799;
constexpr uint32_t kOffSpriteVisualRange = 0x507C;
// CGameSprite::CheckModal (lin 4F2620 / win 140401760, called by ProcessAI only): when the creature's own AI tick +0x3A4 (140401783)
// % ROUND_LENGTH == its id % ROUND_LENGTH it counts a round (+0x4B64, 1404017AD); stealth rolls when that count % HIDE_FREQUENCY 3
// is 0, with the real light and without asking who is near, as long as it hid before (+0x4B68).
inline constexpr uint8_t kCheckModalBytes[] = {0x40, 0x55, 0x53, 0x48, 0x8D, 0xAC, 0x24, 0xF8, 0xFE, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0x08, 0x02};
inline constexpr uint8_t kModalTickBytes[] = {0x8B, 0x81, 0xA4, 0x03, 0x00, 0x00};
inline constexpr uint8_t kModalRoundBytes[] = {0xFF, 0x83, 0x64, 0x4B, 0x00, 0x00};
constexpr uint32_t kRvaCheckModal = 0x401760, kRvaModalTick = 0x401783, kRvaModalRound = 0x4017AD;
constexpr uint32_t kOffSpriteModalTick = 0x3A4, kOffSpriteModalRound = 0x4B64;
// Both start with `vtbl+8` GetObjectType: 33 door, 17 container (else ACTION_ERROR). Door: flags u32 +0x564 (bit
// 2 locked), difficulty u32 +0x660, the two places to stand +0x5A4 / +0x5AC (x, y i32; CGameDoor::GetMoveDest
// win 1401B2730 picks the nearer by dx^2 + 16*dy^2/9). Container: difficulty u16 +0x952, flags u32 +0x954 (bit 1
// locked), stand at its position +0x0C. Range: (x/16, y/12) cells, dx^2+dy^2 <= 16 (pick, win L71/L80) / 9 (bash,
// win L77), else MoveToPoint.
constexpr uint8_t kObjTypeDoor = 33, kObjTypeContainer = 17;
// Area animations: CGameStatic, GetObjectType 48 (CGameObject::TYPE_STATIC; seen in game: AR0202's 20 AR0202F1 torches).
// The ctor (lin 264250 / win 1402134E2) copies the ARE animation entry (IESDP ARE V1.0 Animations, 0x4C bytes) to +92 on
// Linux, +0x60 on Windows: CGameStatic::Render win 140214370 reads flags +148 (entry +0x34) and the schedule +132 (entry
// +0x24), GetHeaderFlags win 1402142B0 = +148; then x/y +0x80/+0x82 (entry +0x20), BAM resref +0x88 (entry +0x28). The
// resource is ready while dword +0xC8 is set (Render: lin +192 / win +200). Slow-machine flags CInfGame +0xBA10 / +0xB98C
// (CScreenWorld::CheckAutomatedSpeedOptions lin 42CA90; Render hides an animation without flag 0x1000 while either is set).
constexpr uint8_t kObjTypeStatic = 48;
constexpr uint32_t kOffStaticX = 0x80, kOffStaticY = 0x82, kOffStaticSchedule = 0x84, kOffStaticBam = 0x88,
                   kOffStaticFlags = 0x94, kOffStaticReady = 0xC8;
constexpr uint32_t kOffGameSlowA = 0xBA10, kOffGameSlowB = 0xB98C;
// Closed outline: CGameDoor::IsOver (lin 1CC720 / win 1401B27E0) with flags bit 0 (open) clear tests CVidPoly::IsPtInPoly(+0x578, u16
// +0x580): CPoint (i32 x, y) each, area px (IsPtInPoly win 1404ACEF0 reads a1[2 * i]).
constexpr uint32_t kDoorOpen = 1, kOffDoorClosedPoly = 0x578, kOffDoorClosedCount = 0x580;
constexpr uint32_t kOffDoorFlags = 0x564, kOffDoorLock = 0x660, kOffDoorStand1 = 0x5A4, kOffDoorStand2 = 0x5AC;
constexpr uint32_t kOffContainerLock = 0x952, kOffContainerFlags = 0x954;
// Container trap words (ctor win 1401A6168/1401A6174: ARE +0x30 trapped -> +0x95C, ARE +0x32 detected -> +0x95E;
// lin 1C6F40 copies ARE +0x2C..+0x33 to this+2392 in one qword).
constexpr uint32_t kOffContainerTrapped = 0x95C, kOffContainerDetected = 0x95E;
// Container outline colour (engine/containers.*). CGameContainer::Render (lin 1CADC0 / win 1401AA860) outlines a
// container under the cursor or while highlighting (Tab / the highlight button: game byte +0xA2B0, lin +41648) with
// one CInfinity::OutlinePoly (lin 3A9F30 / win 140305E50) call at 1401AAED5: colour [rsp+20h] = 0xFF00 (green: the
// thieving cursor on a trapped/locked one) or 0xFFFF00 (lin L349 &unk_FFFF00: 0x00BBGGRR, cyan), rcx = area+0x5D8,
// rdx = poly points [container+0x548], r8w = count [+0x550], r9 = lea [container+0x538] (the bounding rect). The
// trap outline (255, red) is a second call at 1401AAF0E. Items: CPtrList head +0x560, a node = next +0, item +0x10
// (GetNumTrueItems lin 1C61C0 / win 1401A8E20 counts nodes with an item). Type word +0x590 (4 = a ground pile).
inline constexpr uint8_t kContainerOutlineCallBytes[] = {0xE8, 0x76, 0xAF, 0x15, 0x00};
constexpr uint32_t kRvaContainerOutlineCall = 0x1AAED5;
constexpr uint64_t kVaInfinityOutlinePoly = 0x140305E50ull;
constexpr uint32_t kOffContainerOutlineRect = 0x538, kOffContainerItems = 0x560, kOffContainerType = 0x590;
constexpr uint32_t kOutlineContainer = 0xFFFF00;
constexpr uint32_t kDoorLocked = 2, kContainerLocked = 1;
constexpr int kPickRange2 = 16, kBashRange2 = 9;
// Script name char[32] (the ARE entry's name, what scripts' object names match): container +0x478 (ctor win
// 1401A6052 `lea rcx,[r13+478h]` strncpy from the ARE entry), the same field as a creature's (party.h).
constexpr uint32_t kOffObjScriptName = 0x478;
// CGameTrigger (trap/info/travel regions; ctor lin 268C80 copies the ARE region record, offsets confirmed in win
// CGameTrigger::IsOver 1402189F0 and CGameAIBase::SetTrigger's type-65 check): GetObjectType 65; kind u16 +0x538
// (ARE +0x20: 0 trap, 1 info, 2 travel); bounding box i32 l,t,r,b +0x53C (r/b exclusive, ARE +0x22 + 1); cursor
// +0x54C; flags u32 +0x578 (ARE +0x60; 0x900 = deactivated/hidden: IsOver refuses); vertices int32 x,y pairs at
// the pointer +0x580, count u16 +0x588; region script resref +0x58C (ARE +0x7C, read into the override script);
// trap detection difficulty u16 +0x594, trapped u16 +0x598, detected u16 +0x59A. Script name +0x478 (as containers).
constexpr uint8_t kObjTypeTrigger = 65;
constexpr uint32_t kOffTrigKind = 0x538, kOffTrigBounds = 0x53C, kOffTrigCursor = 0x54C, kOffTrigFlags = 0x578,
                   kOffTrigVerts = 0x580, kOffTrigVertCount = 0x588, kOffTrigScript = 0x58C, kOffTrigTrapped = 0x598,
                   kOffTrigDetected = 0x59A;
// Cutscene mode: CBaldurChitin::CutsceneModeActive (lin 15C510 / win 140140300) = CInfGame +0xB558 == 0x1016E
// (StartCutSceneMode sets it; CGameSprite::ResolveInstants lin 56FC10 reads the same dword).
constexpr uint32_t kOffGameCutscene = 0xB558, kCutsceneModeOn = 0x1016E;
// A door's name char[32] +0x5E8 (CGameDoor ctor win 1401B06AE `lea rcx,[rsi+5E8h]` strncpy from the ARE door entry).
constexpr uint32_t kOffDoorName = 0x5E8;

// --- input injection (test probe, engine/input.*) ----------------------------------
// SDL_PushEvent (statically linked SDL2): lin A9BF70, win 1404D0960 (body: SDL_GetTicks into +4, the event
// watchers, SDL_PeepEvents ADD). CChitin::ProcessEvents (lin 65EF00 / win 1404A5100) polls it on the game thread:
// type +0, mouse `which` +0xC (-1 = touch: dropped), button byte +0x10, x/y +0x14/+0x18 in WINDOW px, converted by
// CVidMode::mouseToScreen (lin 680470 / win 1404A7FE0): sx = SCREENWIDTH*(wx - vm[+0x18C]) / vm[+0x150],
// sy = SCREENHEIGHT*(wy + 2*vm[+0x190] - vm[+0x188]) / vm[+0x154]; SCREENWIDTH/HEIGHT = words 14072120C/140721210.
// Keys: SDL_KEYDOWN 0x300, keysym.sym +0x14 (ProcessEvents `(v189 & ~4) == 0x400000E0` = LCTRL/RCTRL).
inline constexpr uint8_t kSdlPushEventBytes[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B,
                                                 0xF9, 0xE8, 0xD2, 0x11, 0x00, 0x00, 0x89, 0x47};
inline constexpr uint8_t kMouseToScreenBytes[] = {0x44, 0x2B, 0x81, 0x8C, 0x01, 0x00, 0x00, 0x4C, 0x8B, 0xDA, 0x0F,
                                                  0xB7, 0x05, 0x1B, 0x92, 0x27, 0x00, 0x4C, 0x8B, 0xD1, 0x41, 0x0F,
                                                  0xAF, 0xC0, 0x99, 0xF7, 0xB9, 0x50, 0x01, 0x00, 0x00};
constexpr uint32_t kRvaSdlPushEvent = 0x4D0960, kRvaMouseToScreen = 0x4A7FE0;
// SDL_AddEventWatch (lin A9C1B0 / win 1404D0310, same body: SDL_malloc(0x18) {fn, userdata, next} appended to the
// watcher list SDL_PushEvent calls): the in-game options window gets the mouse wheel and buttons from it.
// SDL_MouseButtonEvent: type 0x401/0x402, button byte +0x10; SDL_MouseWheelEvent: type 0x403, y int32 +0x14.
inline constexpr uint8_t kSdlAddEventWatchBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC,
                                                     0x20, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0xDA, 0xB9, 0x18};
constexpr uint32_t kRvaSdlAddEventWatch = 0x4D0310;
// CChitin::ProcessEvents' two calls of SDL_PollEvent, before its loop and at the end of it (lin 65EF3B, 65EFD9; win 1404A5139,
// 1404A5E2A -> 1404D0910): a hook on the first alone sees one event a frame. Of a mouse move the
// engine reads the window (+8), which (+0xC) and x, y (+0x14, +0x18), never the relative ones.
inline constexpr uint8_t kPollCallBytes[] = {0xE8, 0xD2, 0xB7, 0x02, 0x00};
constexpr uint32_t kRvaPollCall = 0x4A5139;
inline constexpr uint8_t kPollCall2Bytes[] = {0xE8, 0xE1, 0xAA, 0x02, 0x00};
constexpr uint32_t kRvaPollCall2 = 0x4A5E2A;
constexpr uint64_t kVaSdlPollEvent = 0x1404D0910ull;
constexpr uint64_t kVaScreenWidth = 0x14072120Cull, kVaScreenHeight = 0x140721210ull;
constexpr uint32_t kOffVidWinW = 0x150, kOffVidWinH = 0x154, kOffVidOffY = 0x188, kOffVidOffX = 0x18C,
                   kOffVidBarY = 0x190;

// --- spell cinematics ([cinematic], src/modules/cinematic/) ----------------------------------------------------
// PST's scripted spells (CPsSpell*/CPSTSpell* objects) freeze the world while they play: CPlanescape::SetGameFreeze
// (lin 5A0BE0, win 14025AB10) sets g_PST +0x670 = 1, input mode 0, the cursor, and hides the UI (uiSetHidden(1),
// call 14025AC5D; lin 58C270 / win 14045AB20 stores byte 1407B832A at 14045AB24). The hidden byte gates both
// uiDrawMenu (win 140456F60 `cmp [1407B832A],0` at 140456F73: no menus drawn on the world screen) and
// uiEventMenuStack (no UI input). CBaldurEngine::RenderUI (vtable target, lin 15C7A0 / win 1401429D0) is a bare
// `jmp uiDrawMenu`: [cinematic] keep_ui redirects that jump and draws the menus with the byte cleared while the
// freeze runs, so the UI shows and still takes no input (vanilla's blocked input stays as it is).
inline constexpr uint8_t kRenderUiJmpBytes[] = {0xE9, 0x8B, 0x45, 0x31, 0x00};  // -> 140456F60 uiDrawMenu
inline constexpr uint8_t kUiDrawHiddenBytes[] = {0x80, 0x3D, 0xB0, 0x13, 0x36, 0x00, 0x00};
inline constexpr uint8_t kUiHiddenStoreBytes[] = {0x88, 0x0D, 0x00, 0xD8, 0x35, 0x00};
inline constexpr uint8_t kFreezeHideCallBytes[] = {0xE8, 0xBE, 0xFE, 0x1F, 0x00};  // SetGameFreeze -> uiSetHidden(1)
constexpr uint32_t kRvaRenderUiJmp = 0x1429D0, kRvaUiDrawHidden = 0x456F73, kRvaUiHiddenStore = 0x45AB24,
                   kRvaFreezeHideCall = 0x25AC5D;
constexpr uint64_t kVaUiDrawMenu = 0x140456F60ull, kVaUiHidden = 0x1407B832Aull;
constexpr uint32_t kOffPstFrozen = 0x670;  // g_PST (kVaPlanescape) +0x670: SetGameFreeze's freeze flag
// CInfinity::FXLockPrepForLighting (lin 3A5FB0, win 140309990): draws GRNDGLOW (CInfinity +0x148) on the floor under a
// projectile, then locks the FX surface for the projectile itself. Argument 5 points at the spot's size: in the three
// projectile Renders (win 140290CE0, 140291180, 140291BF0 with RenderSmall 140293B30) that is the projectile's own field
// +0x244 (lin +0x23C), its CVidCell is at +0x1F8 (lin +0x1F0). Argument 6 is the intensity, the same in r, g and b. Its one
// SetTintColor call sets the light's final colour. CVEFVidCell::Render (win 1402B6CD0) passes a local: left alone.
inline constexpr uint8_t kFloorLightBytes[] = {0x4C, 0x8B, 0xDC, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x57};
inline constexpr uint8_t kFloorLightTintBytes[] = {0xE8, 0x3B, 0x1B, 0x19, 0x00};
constexpr uint32_t kRvaFloorLight = 0x309990, kRvaFloorLightTint = 0x309BC0;
constexpr size_t kFloorLightCopy = 6;  // whole instructions
constexpr uint64_t kVaProjRenderLo = 0x140290CE0, kVaProjRenderHi = 0x140294400;
constexpr uint32_t kOffProjSpotSize = 0x244, kOffProjCell = 0x1F8;
// CInfinity::SetZoom(float, bool) (lin 3AD900, win 1403096B0): the spells zoom the camera in with it while the world is
// frozen (it forces the zoom then: `cmp [g_PST+670h],0` at 1403096F3). Its spell callers all lie in the PST spell code,
// win 140261040 (CPSTSpellMechanusCannon::AIUpdate) .. 140277C70 (CPsSpellStygianIceStorm::AIUpdate); the others
// (ZoomIn 1401A40D0, SetOption 14020FB50, CScreenWorld 140353B20..1403684C0, 1402E3B30, 140302550, 140306230) are
// outside [kVaSpellCodeLo, kVaSpellCodeHi). Prologue push rbx; sub rsp,20h; movaps xmm2,xmm1 (9 bytes, no RIP use).
inline constexpr uint8_t kSetZoomBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0x28, 0xD1};
inline constexpr uint8_t kSetZoomFrozenBytes[] = {0x83, 0xB8, 0x70, 0x06, 0x00, 0x00, 0x00};
constexpr uint32_t kRvaSetZoom = 0x3096B0, kRvaSetZoomFrozen = 0x3096F3;
// Screen brightness of the frame: the draw flush (win 1404B51E0) gives every shader uBrightness = vid+0x184 (byte / 255) and uGamma =
// vid+0x180 (float); they do colour = pow(c, 1/gamma) * (1 + 32 * brightness) (FPDRAW/FPTONE.GLSL). The options' own values are
// game+0xB8E4 and game+0xB8EC / 100 (CGameArea::AIUpdate 14018E1E1, 14018E292). Rune of Torment, Meteor Storm Bombardment, Celestial
// Host, Desert Hell and Chain Lightning Storm run both up (CScreenRangeFlashBrightness lin 5ACD20 / win 1402ACD50: 0..64 = 9 x; Gamma
// lin 5ACB20 / win 1402ACE60) for a white-out. Each draw is brightened by itself, before our lighting pass, so it relit clipped white.
inline constexpr uint8_t kFlushBrightnessBytes[] = {0x0F, 0xB6, 0x81, 0x84, 0x01, 0x00, 0x00};
inline constexpr uint8_t kFlushGammaBytes[] = {0xF3, 0x0F, 0x10, 0x89, 0x80, 0x01, 0x00, 0x00};
inline constexpr uint8_t kOptGammaReadBytes[] = {0x8B, 0x88, 0xEC, 0xB8, 0x00, 0x00};
inline constexpr uint8_t kOptBrightReadBytes[] = {0x0F, 0xB6, 0x81, 0xE4, 0xB8, 0x00, 0x00};
constexpr uint32_t kRvaFlushBrightness = 0x4B55D6, kRvaFlushGamma = 0x4B560C, kRvaOptGammaRead = 0x18E1E1, kRvaOptBrightRead = 0x18E292;
constexpr uint32_t kOffVidBrightness = 0x184, kOffVidGamma = 0x180, kOffGameOptBrightness = 0xB8E4, kOffGameOptGamma = 0xB8EC;
// CBaldurProjector::PlayMovie(CResRef const&) (lin 177CA0, win 140159150): returns at once with 'Disable Movies'. Prologue
// mov [rsp+10h],rsi; push rdi; sub rsp,20h (10 bytes).
inline constexpr uint8_t kPlayMovieBytes[] = {0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20};
constexpr uint32_t kRvaPlayMovie = 0x159150;
constexpr uint64_t kVaSpellCodeLo = 0x14025F000ull, kVaSpellCodeHi = 0x140286000ull;
constexpr uint64_t kVaMaxZoomIn = 0x14071E550ull;  // CInfinity::MAXZOOM_IN (float): SetZoom's lower limit, a view 640 px wide
// The screen tint (CScreenRangeFlashTint, CInfinity +0x280; AIUpdate lin 5AD670 / win 1402ACF80) goes from +0x48 to +0x44 (the
// light before the spell, both 0x00BBGGRR) by the steps +0x38/+0x3C/+0x40 (r, g, b) per tick and is deleted there.
// RestoreTint (lin 5ACFD0, win 1402AD3C0) turns the steps round but leaves a 0 at 0, and the spells give 0 for a channel that
// equals the light's last colour: Infernal Orb (CPsChromaticOrb::OnArrival lin 2D8CE0) at night stays at 0064FF for good.
// Prologue mov [rsp+8],rcx; push rbx; push rbp; push rsi (8 bytes).
inline constexpr uint8_t kRestoreTintBytes[] = {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41,
                                                0x55, 0x41, 0x56, 0x41, 0x57, 0x8B, 0x69, 0x48, 0x0F, 0xB7, 0xC5, 0x44,
                                                0x8B, 0x79, 0x44};
constexpr uint32_t kRvaRestoreTint = 0x2AD3C0;
constexpr size_t kRestoreTintCopy = 8;
constexpr uint32_t kOffTintStep = 0x38, kOffTintLight = 0x44, kOffTintNow = 0x48;
// Screen flashes: CGameArea::SetScreenFlash(short count, short fade, uint rgb) (lin 1B3530, win 1401A0A50) stores
// area +0xFCC count, +0xFCE fade, +0xFD0 colour 0x00BBGGRR. CGameArea::Render (win 14019E572..14019E5A8) draws, while
// count > 0 and count >= fade, one frame of the colour INSTEAD of the world (CInfinity::RenderFlash -> DrawColor(c |
// 0xFF000000) + DrawQuad over the viewport: always opaque) and counts down; the Windows build has no fading branch
// (Linux 1BB560 L593 does). Ax of Torment (CPsSpellAxOfTorment::AIUpdate lin 30B4D0 L126) flashes one frame of a
// random blue (R 0..20, G 100..140, B 170..240) on each axe hit; Call Lightning, Bladestorm, Swarm Curse, Celestial
// Host, Power Word Blind, Elysium's Tears/Fires and Chromatic Orb flash too.
inline constexpr uint8_t kAreaFlashReadBytes[] = {0x41, 0x0F, 0xB7, 0x86, 0xCC, 0x0F, 0x00, 0x00, 0x66, 0x85, 0xC0,
                                                  0x7E, 0x73, 0x66, 0x41, 0x3B, 0x86, 0xCE, 0x0F, 0x00, 0x00};
constexpr uint32_t kRvaAreaFlashRead = 0x19E572;
constexpr uint32_t kOffAreaFlashCount = 0xFCC, kOffAreaFlashFade = 0xFCE, kOffAreaFlashColor = 0xFD0;

// --- spell chants ([sound] cast_chants) ------------------------------------------------------------------------------
// CGameSprite::ApplyCastingEffect(CSpell*, Spell_ability_st const*, CPoint const&, CGameSprite*) lin 4B4330 / win
// 1403FB660 (called by Spell/SpellPoint/SpellPST/SpellPointPST/Force*/Fire* when a cast starts; SpellPST sets the
// in-progress flag +0x46AC right after it, win 14042F03F). It builds "CHA_" + F (sex byte +0x787 == 2, win
// 1403FB74E) / S / M + P|M (GetCasterType == 2) + the school of graphics 9..16 and plays it on the casting CSound
// (+0x37F8, channel 5, win 1403FB8F7..1403FB94C: SetChannel(5, [sprite+18h]), SetResRef, Play(x [+0Ch], y [+10h],
// z [+14h], 0)); PST mode (ENGINE_MODE 3) and graphics 35..44 take the AURA0N branch. Casting time: win 1403FB715
// `cmp [rdi+4BBCh],0` -> derived stats at +0x1C98 (0) or +0xFE8, CDerivedStats::GetCastingTime(stats, ability speed
// [+12h]). Prologue: push rbp; push rsi; push rdi; push r13; push r14 (8 bytes), then lea rbp,[rsp-2Fh].
inline constexpr uint8_t kApplyCastingBytes[] = {0x40, 0x55, 0x56, 0x57, 0x41, 0x55, 0x41, 0x56,
                                                 0x48, 0x8D, 0x6C, 0x24, 0xD1, 0x48, 0x81, 0xEC};
constexpr size_t kApplyCastingCopy = 8;
// CGameSprite::ApplyCastingEffectPost(CSpell*, Spell_ability_st const*) lin 4B54C0 / win 1403FC2B0: the spell goes
// off (SpellPST win 14042F28E); outside PST mode it stops the casting CSound first. Prologue: mov [rsp+18h],rbx (5).
inline constexpr uint8_t kApplyCastingPostBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57};
constexpr size_t kApplyCastingPostCopy = 5;
// Called only: CDerivedStats::GetCastingTime(int) lin 181710 / win 14015FF50 (win 1403FB734), CSpell::GetAnimationType
// lin 342F30 / win 1402B0470 (SPL +0x22; win 1403FB7DB), CSpell::GetCasterType lin 342DE0 / win 1402B04C0 (SPL +0x1C;
// win 1403FB69C), CSound::Play(int x, int y, int z, int) lin 66C8F0 / win 140494BE0 "mov rcx,[rcx+18h]; jmp" (win 1403FB94C).
inline constexpr uint8_t kGetCastingTimeBytes[] = {0x89, 0x54, 0x24, 0x10, 0x48, 0x83, 0xEC, 0x28,
                                                   0x8B, 0x81, 0xD8, 0x00, 0x00, 0x00};
inline constexpr uint8_t kSpellAnimTypeBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9,
                                                  0x48, 0x8D, 0x15, 0xFD, 0x98, 0x3F, 0x00};
inline constexpr uint8_t kSpellCasterTypeBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9,
                                                    0x48, 0x8D, 0x15, 0xAD, 0x98, 0x3F, 0x00};
inline constexpr uint8_t kSoundPlayAtBytes[] = {0x48, 0x8B, 0x49, 0x18, 0xE9, 0x27, 0x02, 0x00, 0x00};
constexpr uint32_t kRvaApplyCasting = 0x3FB660, kRvaApplyCastingPost = 0x3FC2B0, kRvaGetCastingTime = 0x15FF50,
                   kRvaSpellAnimType = 0x2B0470, kRvaSpellCasterType = 0x2B04C0, kRvaSoundPlayAt = 0x494BE0;
// Gender: the engine's chant reads +0x787 = CRE "sex" (file 0x237 + 0x550: m_baseStats at +0x558 after the 8-byte
// signature), 1 for nearly every PST creature (spell-casting cranium rats SPELRAT, Nordom, Morte). We read the
// GENDER.IDS one the Gender() trigger tests: CGameObject::m_typeAI at +0x30 (EA +0x38 = kOffSpriteEa, id +0x48), its
// m_Gender at +0x16 (EEex Torment-v3.2.2.0.h CAIObjectType: name +0, EA +8, General +9, Race +A, Class +B, Instance
// +C (int), SpecialCase[5] +10, Specifics +15, Gender +16, Alignment +17) = CRE 0x275: rats/Nordom/Many-as-One 4
// (neither), zombie workers 1/2, Vrischika 2 (tests/ingame/cast_chants.lua; +0x45, Specifics, read her as 1).
// Stats: kOffSpriteStatsSel / kOffSpriteStatsA / kOffSpriteStatsB (the same pick).
constexpr uint32_t kOffSpriteGender = 0x46, kOffSpellResRef = 0x08, kOffAbilitySpeed = 0x12;
// The creature's own casting lines: in PST mode ApplyCastingEffect calls CGameSprite::PlaySound(SOUND_ATTACK = 0x0B,
// rdata 140649198) (win 1403FB8CA), which picks one of three soundset strrefs at sprite +0x630 (lin 5389C0 case 0xB
// `this + rand3 + 396` dwords; win 1403D8002 `mov edx,[r13+rax*4+630h]`) = CRE 0xE0..0xE8 (base stats +0x558 - 8).
// Ravel, Trias, Dak'kon, Grace, Ignus have them; 0 / -1 = none.
constexpr uint32_t kOffSpriteCastVoices = 0x630;
// The "selected" lines (PlaySound case 0x14, slots 26..) play from sounds the sprite loaded earlier (+0x4998, 40 bytes a slot), the
// "order given" ones (case 0x16) are fetched from the strref each time. CGameSprite::FetchCommonStrings (lin 5126B0 / win 1403C4720)
// fills those sounds from the slots at +0x5F4; the engine's own sound set change calls it too (CMessageSetSound::Run win 140238C50).
inline constexpr uint8_t kFetchCommonBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89,
                                                0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x05, 0x3D};
constexpr uint32_t kRvaFetchCommon = 0x3C4720;
constexpr uint32_t kOffSpriteVoices = 0x5F4;  // the CRE's 100 sound strrefs (lin 5389C0: dword 381 + slot; the casting three are slots 15..17)
constexpr int kChannelCasting = 5;  // the engine's own casting sound channel (win 1403FB902 "mov edx, 5")

inline constexpr Symbol kAll[] = {
    PSTF_SYM("entry", kEntryRva, kEntryBytes, "PE AddressOfEntryPoint"),
    PSTF_FN("CTlkTable::Fetch", kRvaTlkFetch, kTlkFetchBytes, "lin 673C70 / win 1404A0840"),
    PSTF_FN("CSound::SetChannel", kRvaSetChannel, kSetChannelBytes, "lin 669E10 / win 140495460"),
    PSTF_FN("CSound::SetFireForget", kRvaSetFireForget, kSetFireForgetBytes,
             "lin 669B50 / win 140495610"),
    PSTF_FN("CSound::Play", kRvaPlay, kPlayBytes, "lin 66C620 / win 140494BD0"),
    PSTF_FN("CSound::GetPlayTime", kRvaGetPlayTime, kGetPlayTimeBytes,
             "lin 669BD0 / win 1404949D0"),
    PSTF_SYM("OnActionButton.examine.Fetch", kRvaExamineFetchCall, kExamineFetchCallBytes,
             "lin 26A680+L533 / win 1402196FC"),
    PSTF_SYM("CGameText::SetText", kRvaCTextSetText, kCTextSetTextBytes, "lin 2667C0 / win 140215B00"),
    PSTF_SYM("CGameText::CGameText", kRvaCTextCtor, kCTextCtorBytes, "lin 266990 / win 140215140"),
    PSTF_FN("CSoundMixer::ClearChannel", kRvaClearChannel, kClearChannelBytes, "lin 66E390 / win 140495FD0"),
    PSTF_SYM("CGameArea::SetListenPosition", kRvaSetListen, kSetListenBytes, "lin 1B0E90 / win 1401A0490"),
    PSTF_SYM("CGameArea::SetListenPosition.mixer", kRvaSetListenMixer, kSetListenMixerBytes, "win 1401A05F7"),
    PSTF_SYM("CGameArea::SetListenPosition.jmp", kRvaSetListenJmp, kSetListenJmpBytes, "win 1401A0625"),
    PSTF_FN("CSoundMixer::SetListenPosition", kRvaMixerSetListen, kMixerSetListenBytes, "lin 66E110 / win 140496790"),
    PSTF_SYM("CSoundImp::Play(x,y,z,loop)", kRvaImpPlayAt, kImpPlayAtBytes, "lin 66B980 / win 140494E10"),
    PSTF_SYM("CSoundMixerImp::AddSound", kRvaMixerAddSound, kMixerAddSoundBytes, "lin 66F010 / win 140495DB0"),
    PSTF_FN("CVoice::GetChannel", kRvaVoiceGetChannel, kVoiceGetChannelBytes, "lin 693C30 / win 1404B1190"),
    PSTF_SYM("InitializeServices.voices", kRvaStartVoices, kStartVoicesBytes, "lin 65C7C0 L46 / win 1404A3729"),
    PSTF_SYM("InitSound.voices", kRvaRestartVoices, kRestartVoicesBytes, "lin 65DEF0 L21 / win 1404A3504"),
    PSTF_FN("CChitin::InitSound", kRvaInitSound, kInitSoundBytes, "lin 65DEF0 / win 1404A34D0"),
    PSTF_FN("CChitin::UninitSound", kRvaUninitSound, kInitSoundBytes, "lin 65DFC0 / win 1404A62C0"),
    PSTF_SYM("CSound::Play.mixer", kRvaPlayMixerLoad, kPlayMixerLoadBytes, "win 140494D8A -> 1407CAE88"),
    PSTF_SYM("OnActionButton.afxPchNil", kRvaPchNilLoad, kPchNilLoadBytes, "win 1402196CC -> 1407210B0"),
    PSTF_FN("CSound::CSound", kRvaSoundCtor, kSoundCtorBytes, "lin 66D500 / win 140493FE0"),
    PSTF_FN("CSound::SetResRef", kRvaSoundSetResRef, kSoundSetResRefBytes, "lin 669960 / win 140495840"),
    PSTF_FN("CSound::~CSound", kRvaSoundDtor, kSoundDtorBytes, "lin 669810 / win 1404941A0"),
    PSTF_FN("CString::~CString", kRvaCStringDtor, kCStringDtorBytes, "lin 69BE30 / win 1404843C0"),
    PSTF_FN("lua_pushcclosure", kRvaLuaPushCClosure, kLuaPushCClosureBytes, "lin 6A1A10 / win 1400E44C0"),
    PSTF_FN("lua_setglobal", kRvaLuaSetGlobal, kLuaSetGlobalBytes, "lin 6A2240 / win 1400E4920"),
    PSTF_FN("lua_pushnumber", kRvaLuaPushNumber, kLuaPushNumberBytes, "lin 6A1760 / win 1400E4290"),
    PSTF_FN("lua_pushstring", kRvaLuaPushString, kLuaPushStringBytes, "lin 6A1850 / win 1400E4350"),
    PSTF_FN("lua_pushboolean", kRvaLuaPushBoolean, kLuaPushBooleanBytes, "lin 6A1AC0 / win 1400E45D0"),
    PSTF_FN("lua_tonumberx", kRvaLuaToNumberX, kLuaToNumberXBytes, "lin 6A0BF0 / win 1400E3E90"),
    PSTF_FN("lua_gettop", kRvaLuaGetTop, kLuaGetTopBytes, "lin 69FE20 / win 1400E3B30"),
    PSTF_SYM("LuaInit.luaAuto.loadfilex", kRvaLuaAutoLoadCall, kLuaAutoLoadCallBytes,
             "lin 27AAB0 / win 14022627A"),
    PSTF_SYM("LoadOptions.round.cmp_mode", kRvaRoundModeCmp, kRoundModeCmpBytes, "lin 3679E0 / win 1402E775C"),
    PSTF_SYM("LoadOptions.round.default51", kRvaRoundDefault, kRoundDefaultBytes, "lin 3679E0 / win 1402E776A"),
    PSTF_SYM("LoadOptions.round.store", kRvaRoundStore, kRoundStoreBytes, "lin 3679E0 / win 1402E777D"),
    PSTF_SYM("AsyncUpdate.worldtime.chain", kRvaWorldTimeChain, kWorldTimeChainBytes,
             "lin 4308B0 / win 14035432E"),
    PSTF_FN("lua_pcallk", kRvaLuaPCallK, kLuaPCallKBytes, "lin 6A2B50 / win 1400E4EF0"),
    PSTF_FN("lua_settop", kRvaLuaSetTop, kLuaSetTopBytes, "lin 69FE40 / win 1400E3B50"),
    PSTF_FN("lua_tolstring", kRvaLuaToLString, kLuaToLStringBytes, "lin 6A1050 / win 1400E40E0"),
    PSTF_FN("luaL_loadfilex", kRvaLuaLoadFileX, kLuaLoadFileXBytes, "lin 6A5320 / win 1400E6CA0"),
    PSTF_SYM("LuaInit.g_lua", kRvaGLuaLoad, kGLuaLoadBytes, "lin 27AAB0 / win 140226226"),
    PSTF_SYM("BaldurChitin.SyncUpdate.call", kRvaFrameTickCall, kFrameTickCallBytes,
             "lin 15BE60 / win 140144254"),
    PSTF_SYM("DrawFlip_GL.SwapWindow", kRvaSwapCall, kSwapCallBytes, "lin 63C8E0 / win 1404B517B"),
    PSTF_SYM("SoundImp.CopyWaveData.call", kRvaCopyWaveCall, kCopyWaveCallBytes, "lin 66A4C3 / win 1404947E7"),
    PSTF_SYM("musicGetFrequency.audioFrequency", kRvaMusicFrequencyCall, kMusicFrequencyCallBytes, "lin 6DEC7F / win 140477596"),
    PSTF_SYM("musicTell.audioTell", kRvaMusicTellCall, kMusicTellCallBytes, "lin 6DC70B / win 140478886"),
    PSTF_FN("CResWave::CopyWaveData", kRvaCopyWaveData, kCopyWaveDataBytes, "lin 64DDD0 / win 14047D620"),
    PSTF_SYM("Chitin.SyncUpdate.activeEngine", kRvaActiveEngineCmp, kActiveEngineCmpBytes,
             "lin 65C5C0 / win 1404A6135"),
    PSTF_SYM("tolua.GetEngineStart", kRvaGetEngineStart, kGetEngineStartBytes, "lin 5D35D0 / win 14045F7BE"),
    PSTF_SYM("tolua.GetEngineWorld", kRvaGetEngineWorld, kGetEngineWorldBytes, "win 14045F9CE"),
    PSTF_SYM("OnContinueGame.loadScreen", kRvaContinueLoadScreen, kContinueLoadScreenBytes,
             "lin 40F4C0 / win 1403459C5"),
    PSTF_FN("CScreenStart::OnContinueGame", kRvaOnContinueGame, kOnContinueGameBytes,
             "lin 40F4C0 / win 1403459A0"),
    PSTF_SYM("CanRestParty.objArray", kRvaObjArrayLea, kObjArrayLeaBytes, "lin 37AD20 / win 1402D2910"),
    PSTF_SYM("CanRestParty.objMax", kRvaObjMaxCmp, kObjMaxCmpBytes, "win 1402D2965"),
    PSTF_SYM("CanRestParty.objNext", kRvaObjNextCmp, kObjNextCmpBytes, "win 1402D297B"),
    PSTF_SYM("CanRestParty.partyCount", kRvaPartyCount, kPartyCountBytes, "win 1402D2917"),
    PSTF_SYM("CanRestParty.partyIds", kRvaPartyIds, kPartyIdsBytes, "win 1402D294C"),
    PSTF_SYM("CBaldurChitin::Init.newGame", kRvaGameCtorCall, kGameCtorCallBytes, "lin 157800 L134 / win 14014126E"),
    PSTF_SYM("CInfGame::DestroyGame", kRvaDestroyGame, kDestroyGameBytes, "lin 385110 / win 1402D7600"),
    PSTF_SYM("CMultiplayerSettings::GetCharacterControlledByPlayer", kRvaGetControlled, kGetControlledBytes,
             "lin 2ACB20 / win 140245C20"),
    PSTF_SYM("CBaldurMessage::CharacterPartyOrderAnnounce", kRvaOrderAnnounce, kOrderAnnounceBytes, "win 140146670"),
    PSTF_SYM("CBaldurMessage::CharacterPartyOrderRequest", kRvaOrderRequest, kOrderRequestBytes, "win 1401469F0"),
    PSTF_SYM("CBaldurMessage::OnCharacterPartyOrderAnnounce", kRvaOnOrderAnnounce, kOnOrderBytes, "win 14014A620"),
    PSTF_SYM("CBaldurMessage::OnCharacterPartyOrderRequest", kRvaOnOrderRequest, kOnOrderBytes, "win 14014A810"),
    PSTF_SYM("CMultiplayerSettings::Marshal", kRvaSettingsPack, kOrderRequestBytes, "lin 2AB540 / win 140245F70"),
    PSTF_SYM("CMultiplayerSettings::Unmarshal", kRvaSettingsRead, kSettingsReadBytes, "lin 2ABB50 / win 140247160"),
    PSTF_SYM("CScreenLoad::LoadGame.keepPlayers", kRvaKeepCall, kKeepCallBytes, "win 140339BE6"),
    PSTF_SYM("CScreenLoad::LoadGame.playersBack", kRvaBackCall, kBackCallBytes, "win 140339BFD"),
    PSTF_SYM("CBaldurChitin::Init.newLobby", kRvaLobbyCtorCall, kLobbyCtorCallBytes, "win 1401411BF"),
    PSTF_FN("CBaldurMessage::DemandCharacterSlot", kRvaDemandSlot, kDemandSlotBytes, "lin 1761B0 / win 140147390"),
    PSTF_FN("CInfGame::ClearCharacterSlot", kRvaClearSlot, kClearSlotBytes, "lin 377F60 / win 1402D6D20"),
    PSTF_FN("CGameRemoteObjectArray::Find", kRvaRemoteFind, kRemoteFindBytes, "lin 363D70 / win 1402D9D10"),
    PSTF_FN("CNetwork typed send", kRvaNetSendTyped, kNetSendTypedBytes, "win 1404935A0"),
    PSTF_FN("CBaldurMessage::SendFullSettingsToClients", kRvaSendFullSettings, kSendFullSettingsBytes, "win 140153AC0"),
    PSTF_FN("CScreenWorld::ResetPickParty", kRvaResetPickParty, kResetPickPartyBytes, "lin 428F80 / win 140362F70"),
    PSTF_FN("CInfGame::UpdateCharacterPartyOrder", kRvaUpdatePartyOrder, kSettingsReadBytes, "lin 376140 / win 1402FBED0"),
    PSTF_FN("operator new", kRvaOperatorNew, kOperatorNewBytes, "win 14057FDB4"),
    PSTF_FN("operator delete", kRvaOperatorDelete, kOperatorDeleteBytes, "win 1404E8140"),
    PSTF_FN("CAITrigger::CAITrigger(short,int)", kRvaTriggerCtor, kTriggerCtorBytes, "lin 608BA0 / win 14013E7C0"),
    PSTF_FN("CGameAIBase::EvaluateStatusTrigger", kRvaEvalTrigger, kEvalTriggerBytes, "lin 186C30 / win 1401656B0"),
    PSTF_SYM("CInfGame::Marshal.memset5", kRvaMarshalMemsetCall, kMarshalMemsetCallBytes, "lin 365550 / win 1402E799B"),
    PSTF_SYM("CInfGame::Marshal", kRvaGameMarshal, kGameMarshalBytes, "lin 365550 / win 1402E78F0"),
    PSTF_SYM("CGameDialogReply::Pick.parse", kRvaPickParseCall, kPickParseCallBytes, "lin 62E820 / win 1401AE52D"),
    PSTF_SYM("CGameDialogReply::Pick.parsed", kRvaPickParsedStore, kPickParsedStoreBytes, "lin 62E820 / win 1401AE653"),
    PSTF_SYM("CAIGroup::GetOffsets", kRvaGetOffsets, kGetOffsetsBytes, "lin 5D92D0 / win 140125720"),
    PSTF_SYM("CAIGroup::GetFacings", kRvaGetFacings, kGetFacingsBytes, "lin 5D9B70 / win 140125340"),
    PSTF_FN("CAIGroup::RotateOffsets", kRvaRotateOffsets, kRotateOffsetsBytes, "lin 5D9180 / win 140128700"),
    PSTF_FN("CAIGroup::GroupSetTarget(CPoint)", kRvaGroupSetTarget, kGroupSetTargetBytes, "lin 5DDC80 / win 140127320"),
    PSTF_FN("CInfGame::CanSaveGame", kRvaCanSaveGame, kCanSaveGameBytes, "lin 369B50 / win 1402D2EB0"),
    PSTF_FN("CString assign (char const*)", kRvaCStringAssign, kCStringAssignBytes, "win 140484490 (from 14013E776)"),
    PSTF_SYM("CanRestParty.spriteArea", kRvaSpriteArea, kSpriteAreaBytes, "win 1402D29AA"),
    PSTF_SYM("CanRestParty.spritePos", kRvaSpritePos, kSpritePosBytes, "win 1402D29CF"),
    PSTF_SYM("CGameSprite::Animate", kRvaAnimate, kAnimateBytes, "lin 4A2030 / win 1403FB520"),
    PSTF_SYM("Enemy.ea", kRvaEnemyEa, kEnemyEaBytes, "lin 4AEA80 / win 140408B0A"),
    PSTF_SYM("Enemy.id", kRvaEnemyId, kEnemyIdBytes, "win 140408BED"),
    PSTF_SYM("GetNextAction.queueCount", kRvaQueueCount, kQueueCountBytes, "lin 183B00 / win 140172D31"),
    PSTF_SYM("GetNextAction.queueList", kRvaQueueList, kQueueListBytes, "lin 183B00 / win 140172D3E"),
    PSTF_FN("CGameAIBase::CheckTimers", kRvaCheckTimers, kCheckTimersBytes, "lin 1912E0 / win 140164BF0"),
    PSTF_SYM("CheckTimers.listHead", kRvaTimerList, kTimerListBytes, "lin 1912E0 / win 140164C0A"),
    PSTF_SYM("GetMemorizedSpellPriest.lists", kRvaMemPriest, kMemPriestBytes, "lin 51A6D0 / win 1403C8B17"),
    PSTF_SYM("GetMemorizedSpellMage.lists", kRvaMemMage, kMemMageBytes, "lin 51A710 / win 1403C8AE7"),
    PSTF_SYM("ProcessPendingTriggers.actionDone", kRvaActionDone, kActionDoneBytes, "lin 4A24B0 / win 140425E55"),
    PSTF_SYM("ClearAI.setNullAction", kRvaSetNullAction, kSetNullActionBytes, "lin 4A5320 / win 140404BB6"),
    PSTF_SYM("ClearAI.curAction", kRvaClearAICurAction, kClearAICurActionBytes, "win 140404BC6"),
    PSTF_SYM("CGameSprite::ProcessAI", kRvaProcessAI, kProcessAIBytes, "lin 4FA830 / win 140421830"),
    PSTF_SYM("AIUpdate.walk1", kRvaWalkCall1, kWalkCall1Bytes, "lin 53A510 / win 1403B6211"),
    PSTF_SYM("AIUpdate.walk2", kRvaWalkCall2, kWalkCall2Bytes, "win 1403B677F"),
    PSTF_FN("CGameSprite::ClearAI", kRvaClearAI, kClearAIBytes, "lin 4A5320 / win 140404B90"),
    PSTF_FN("CGameSprite::DropPath", kRvaDropPath, kDropPathBytes, "lin 505F80 / win 1403C4280"),
    PSTF_FN("CGameSprite::DropSearchRequest", kRvaDropSearch, kDropSearchBytes, "lin 505FB0 / win 1403C42B0"),
    PSTF_SYM("CGameArea::GetAllInRange", kRvaAllInRange, kAllInRangeBytes, "lin 1A88B0 / win 1401930E0"),
    PSTF_SYM("CGameArea::GetAllInRange.list", kRvaAllInRangeList, kAllInRangeListBytes, "lin 1A7F80 / win 1401932D0"),
    PSTF_SYM("CGameArea::GetAllInPoly", kRvaAllInPoly, kAllInPolyBytes, "lin 1A9250 / win 140192DD0"),
    PSTF_FN("CDerivedStats::GetWizardLevelCast", kRvaWizardLevel, kWizardLevelBytes, "lin 181330 / win 140160DB0"),
    PSTF_FN("CGameArea::CheckLOS", kRvaCheckLos, kCheckLosBytes, "lin 1A3E30 / win 140190790"),
    PSTF_SYM("SpellPST.losTerrain", kRvaLosTerrain, kLosTerrainBytes, "lin 4CDDC0 / win 14042E7AD"),
    PSTF_SYM("PartyAction.useButtonType", kRvaUseButtonType, kUseButtonTypeBytes, "lin 385AF0 / win 140300FAB"),
    PSTF_SYM("PartyAction.useButtonItem", kRvaUseButtonItem, kUseButtonItemBytes, "lin 385AF0 / win 1403012B0"),
    PSTF_SYM("OnActionButton.useButtonRes", kRvaUseButtonRes, kUseButtonResBytes, "lin 549370 / win 1403D5678"),
    PSTF_SYM("UseItem.string1", kRvaActionString, kActionStringBytes, "lin 4D5180 / win 140436751"),
    PSTF_SYM("UseItem.slot", kRvaActionSlot, kActionSlotBytes, "lin 4D5180 / win 140436787"),
    PSTF_SYM("UseItem.ability", kRvaActionAbility, kActionAbilityBytes, "lin 4D5180 / win 14043682A"),
    PSTF_SYM("SpellPoint.dest", kRvaActionDest, kActionDestBytes, "lin 4CAE50 / win 14042F7D6"),
    PSTF_SYM("uiIsPointOverMenu", kRvaOverMenu, kOverMenuBytes, "lin 58C040 / win 140458370"),
    PSTF_FN("uiFindItem", kRvaUiFindItem, kUiFindItemBytes, "lin 57CAB0 / win 140453C10"),
    PSTF_SYM("CScreenLoad::RefreshGameSlots.BuildGameSlot", kRvaLoadBuildSlotCall, kLoadBuildSlotCallBytes, "lin 3FEF10 / win 14033A543"),
    PSTF_SYM("CScreenLoad::RefreshGameSlots.PushGameSlot", kRvaLoadPushSlotCall, kLoadPushSlotCallBytes, "lin 3FEF10 / win 14033A562"),
    PSTF_SYM("CScreenSave::RefreshGameSlots.BuildGameSlot", kRvaSaveBuildSlotCall, kSaveBuildSlotCallBytes, "lin 40C940 / win 140344593"),
    PSTF_SYM("CScreenSave::RefreshGameSlots.PushGameSlot", kRvaSavePushSlotCall, kSavePushSlotCallBytes, "lin 40C940 / win 1403445B2"),
    PSTF_FN("CResBitmap::CResBitmap", kRvaResBitmapCtor, kResBitmapCtorBytes, "lin 64DFC0 / win 14047D300"),
    PSTF_FN("dimmServiceFromFile.path", kRvaServiceFromNamedFile, kServiceFromNamedFileBytes, "lin BuildGameSlot 38F5A0 / win 14048CAC0"),
    PSTF_FN("lua_pushlightuserdata", kRvaLuaPushLightUserdata, kLuaPushLightUserdataBytes, "lin 6A1AF0 / win 1400E45F0"),
    PSTF_FN("lua_setfield", kRvaLuaSetField, kLuaSetFieldBytes, "lin 6A2380 / win 1400E49E0"),
    PSTF_SYM("GetWorldCoordinates.mouse", kRvaChitinMouse, kChitinMouseBytes, "lin 3A8160 / win 140305C89"),
    PSTF_FN("CGameSprite::Enemy", kRvaEnemy, kEnemyBytes, "lin 4AEA80 / win 140408B00"),
    PSTF_FN("CGameSprite::UnapplySpell", kRvaUnapplySpell, kUnapplySpellBytes, "lin 523AC0 / win 1403ED230"),
    PSTF_SYM("FloatingHP.hp", kRvaHp, kHpBytes, "lin 571E90 / win 14043A900"),
    PSTF_SYM("UpdateTarget.targetId", kRvaTargetId, kTargetIdBytes, "lin 4A5180 / win 140435E78"),
    PSTF_FN("luaL_loadstring", kRvaLuaLoadString, kLuaLoadStringBytes, "lin 6A58A0 / win 1400E7380"),
    PSTF_SYM("uiLoadMenu.copyText", kRvaMenuCopyCall, kMenuCopyCallBytes, "lin 581790 / win 140459EC3"),
    PSTF_FN("CString::CString(char const*)", kRvaCStringCtor, kCStringCtorBytes,
             "lin 69BED0 / win 140484330"),
    PSTF_SYM("AnimPst.ctor.vtbl", kRvaAnimVtblLea, kAnimVtblLeaBytes, "lin 48FCB0 / win 14038042C"),
    PSTF_SYM("AnimPst.ctor.bestiary", kRvaAnimBestiary, kAnimBestiaryBytes, "win 140380487"),
    PSTF_SYM("GetTargetShareType.anim", kRvaSpriteAnim, kSpriteAnimBytes, "lin 184490 / win 14017358E"),
    PSTF_SYM("FloatingHP.maxhp", kRvaMaxHp, kMaxHpBytes, "lin 571E90 / win 14043A908"),
    PSTF_SYM("GetNameRef.strref", kRvaNameRef, kNameRefBytes, "lin 521CB0 / win 1403C93F4"),
    PSTF_SYM("AIUpdateWalk.path", kRvaPathPtr, kPathPtrBytes, "lin 51FFA0 / win 1403B718E"),
    PSTF_SYM("AIUpdateWalk.pathIndex", kRvaPathIndex, kPathIndexBytes, "win 1403B71FA"),
    PSTF_SYM("AIUpdateWalk.gridX", kRvaGridX, kGridXBytes, "win 1403B72E8"),
    PSTF_SYM("AIUpdateWalk.gridY", kRvaGridY, kGridYBytes, "win 1403B72EF"),
    PSTF_SYM("AIUpdateWalk.gridSx", kRvaGridSx, kGridSxBytes, "win 1403B72FF"),
    PSTF_SYM("AreaNotes.visibleArea", kRvaVisibleArea, kVisibleAreaBytes, "lin 1C1920 / win 1401A5B94"),
    PSTF_SYM("CInfinity::GetScreenCoordinates", kRvaScreenCoords, kScreenCoordsBytes,
             "lin 3A8110 / win 140305AB0"),
    PSTF_SYM("AreaNotes.zoom", kRvaZoom, kZoomBytes, "win 1401A5BDD"),
    PSTF_SYM("OnPortraitLClick.select", kRvaPortraitSelect, kPortraitSelectBytes, "lin 36E870 / win 1402EA411"),
    PSTF_FN("CInfGame::UnselectAll", kRvaUnselectAll, kUnselectAllBytes, "lin 36A0D0 / win 1402FBDC0"),
    PSTF_FN("CGameSprite::Orderable", kRvaOrderable, kOrderableBytes, "lin 4A1F30 / win 14041E720"),
    PSTF_FN("CInfGame::SelectCharacter", kRvaSelectChar, kSelectCharBytes, "lin 36A1A0 / win 1402F2230"),
    PSTF_FN("CInfGame::SelectToolbar", kRvaSelectToolbar, kSelectToolbarBytes, "lin 36A4F0 / win 1402F24D0"),
    PSTF_SYM("CGameSprite::Select.flag", kRvaSelectedFlag, kSelectedFlagBytes, "lin 509460 / win 1403E4CCD"),
    PSTF_SYM("RenderZoomed.render", kRvaAreaRenderCall, kAreaRenderCallBytes, "lin 1BC300 / win 14019F91C"),
    PSTF_SYM("RenderZoomed.vidmode", kRvaVidMode, kVidModeBytes, "win 14019F8DD"),
    PSTF_FN("SDL_PushEvent", kRvaSdlPushEvent, kSdlPushEventBytes, "lin A9BF70 / win 1404D0960"),
    PSTF_SYM("ProcessEvents.PollEvent", kRvaPollCall, kPollCallBytes, "lin 65EF3B / win 1404A5139"),
    PSTF_SYM("ProcessEvents.PollEvent2", kRvaPollCall2, kPollCall2Bytes, "lin 65EFD9 / win 1404A5E2A"),
    PSTF_FN("SDL_AddEventWatch", kRvaSdlAddEventWatch, kSdlAddEventWatchBytes, "lin A9C1B0 / win 1404D0310"),
    PSTF_SYM("CVidMode::mouseToScreen", kRvaMouseToScreen, kMouseToScreenBytes, "lin 680470 / win 1404A7FE0"),
    PSTF_FN("CVidMode::DrawLine2d", kRvaDrawLine2d, kDrawLine2dBytes, "lin 6774B0 / win 14049D870"),
    PSTF_SYM("RenderActions.line", kRvaRenderActionsLine, kRenderActionsLineBytes, "lin 5610A0 / win 1403DF80A"),
    PSTF_SYM("RenderActions.view", kRvaRenderView, kRenderViewBytes, "win 1403DF4F3"),
    PSTF_SYM("SetTarget.personalSpace", kRvaCostPs, kCostPsBytes, "lin 51E5F0 / win 1403E9376"),
    PSTF_SYM("SetTarget.terrain", kRvaCostTerrain, kCostTerrainBytes, "win 1403E939D"),
    PSTF_SYM("SetTarget.getCost", kRvaGetCostCall, kGetCostCallBytes, "win 1403E93D3"),
    PSTF_FN("CSearchBitmap::GetCost", kRvaGetCost, kGetCostBytes, "lin 33F3D0 / win 1402ADAB0"),
    PSTF_SYM("SetTarget.impassable", kRvaImpassableCmp, kImpassableCmpBytes, "win 1403E93D8"),
    PSTF_SYM("OnMouseMove.store", kRvaMouseStore, kMouseStoreBytes, "lin 1B1410 / win 14019D8A2"),
    PSTF_SYM("ProcessEffectList.persistGate", kRvaPersistGate, kPersistGateBytes, "lin 4E21F0 / win 140425C36"),
    PSTF_FN("CGameSprite::ProcessEffectList", kRvaProcessEffectList, kProcessEffectListBytes,
             "lin 4E21F0 / win 1404231E0"),
    PSTF_SYM("ProcessEffectList.aiTick", kRvaAiTickRead, kAiTickReadBytes, "win 14042338C"),
    PSTF_SYM("ExecuteAction.SetInterrupt", kRvaNoInterrupt, kNoInterruptBytes, "lin 4FDCC0 / win 14040CDA9"),
    PSTF_FN("CGameSprite::HandlePersistantEffects", kRvaHandlePersist, kHandlePersistBytes,
             "lin 4A46D0 / win 140413BF0"),
    PSTF_SYM("ProcessEffectList.regenStamp", kRvaRegenStamp, kRegenStampBytes, "win 140423487"),
    PSTF_SYM("ProcessEffectList.timedList", kRvaEffListTimed, kEffListTimedBytes, "win 1404237D4"),
    PSTF_SYM("ProcessEffectList.equipList", kRvaEffListEquip, kEffListEquipBytes, "win 1404237E4"),
    PSTF_SYM("AIUpdate.forceEffects", kRvaForceEffects, kForceEffectsBytes, "lin 53A510 / win 1403B43D1"),
    PSTF_SYM("ResolveEffect.type", kRvaEffTypeStore, kEffTypeStoreBytes, "lin 1DFD20 / win 140209436"),
    PSTF_SYM("AnimPst::SetRunning", kRvaSetRunning, kSetRunningBytes, "lin 474370 / win 1403A4FA0"),
    PSTF_SYM("AnimPst::SetRunning.runScale", kRvaRunScale, kRunScaleBytes, "win 1403A5022"),
    PSTF_SYM("CGameArea::AIUpdate.battleCounter", kRvaBattleCounter, kBattleCounterBytes,
             "lin 1B8840 / win 14018E30B"),
    PSTF_SYM("Hit.feedback4", kRvaHitFeedbackCall, kHitFeedbackCallBytes, "lin 4C29F0 L639 / win 140415759"),
    PSTF_SYM("CGameSprite::FeedBack", kRvaFeedBack, kFeedBackBytes, "lin 4BD4E0 / win 14040EB20"),
    PSTF_SYM("Hit.rand", kRvaHitRand, kHitRandBytes, "lin 4C29F0 L154 / win 1404148C2"),
    PSTF_SYM("Hit.criticals1", kRvaHitCrit1, kHitCrit1Bytes, "lin 4C29F0 / win 1404154F8"),
    PSTF_SYM("Hit.criticals2", kRvaHitCrit2, kHitCrit2Bytes, "lin 4C29F0 / win 1404156D0"),
    PSTF_SYM("Hit.verbose", kRvaHitVerbose, kHitVerboseBytes, "lin 4C29F0 (game +11876) / win 14041542E"),
    PSTF_SYM("Swing.items", kRvaSwingItems, kSwingItemsBytes, "lin 4EAC10 / win 1404335F0"),
    PSTF_SYM("Swing.slot", kRvaSwingSlot, kSwingSlotBytes, "lin 4EAC10 / win 140433629"),
    PSTF_SYM("Swing.ability", kRvaSwingAbility, kSwingAbilityBytes, "lin 4EAC10 / win 140433637"),
    PSTF_SYM("Swing.hit1", kRvaSwingHit1, kSwingHit1Bytes, "lin 4EAC10 / win 140433E8A"),
    PSTF_SYM("Swing.hit2", kRvaSwingHit2, kSwingHit2Bytes, "win 140433F90"),
    PSTF_SYM("Swing.hit3", kRvaSwingHit3, kSwingHit3Bytes, "win 14043422D"),
    PSTF_SYM("Hit.thac0ac", kRvaThac0Ac, kThac0AcBytes, "lin 4C29F0 / win 140414888"),
    PSTF_SYM("CMessageSetRenderable::Run.store", kRvaRenderableStore, kRenderableStoreBytes, "lin 292C20 / win 140238B4B"),
    PSTF_SYM("CInfinity::SetScrollDest.cinematic", kRvaCineCamera, kCineCameraBytes, "win 140309478"),
    PSTF_SYM("CGameEffect::CheckSave", kRvaCheckSave, kCheckSaveBytes, "lin 1FBED0 / win 1401EC460"),
    PSTF_SYM("CheckSave.resist_mark", kRvaResistMark, kResistMarkBytes, "lin 1FBED0 L179 / win 1401EC713"),
    PSTF_SYM("CheckSave.save_feedback_read", kRvaSaveFeedbackRead, kSaveFeedbackReadBytes, "lin 1FBED0 L443 / win 1401ECB3A"),
    PSTF_SYM("CGameArea::AddToFloaterList", kRvaAddFloater, kAddFloaterBytes, "lin 1BC4F0 / win 14018FED0"),
    PSTF_SYM("AddToFloaterList.dtor_call", kRvaFloaterDtorCall, kFloaterDtorCallBytes, "lin 1BC4F0 L41 / win 14018FFE6"),
    PSTF_SYM("AddToFloaterList.delete_call", kRvaFloaterDeleteCall, kFloaterDeleteCallBytes, "lin 1BC4F0 L42 / win 14018FFF3"),
    PSTF_SYM("CScreenWorld::StartDeath", kRvaStartDeath, kStartDeathBytes, "lin 429990 / win 140364630"),
    PSTF_SYM("CInfGame::CanRestParty", kRvaCanRestParty, kCanRestPartyBytes, "lin 37AD20 / win 1402D28B0"),
    PSTF_FN("CTimerWorld::AddCurrentTime", kRvaAddCurrentTime, kAddCurrentTimeBytes, "lin 345AE0 / win 1402B2D90"),
    PSTF_SYM("CGameEffectDamage::ApplyEffect", kRvaDamageApply, kDamageApplyBytes, "lin 21F1B0 / win 1401C7E50"),
    PSTF_SYM("CGameEffectHeal::ApplyEffect", kRvaHealApply, kHealApplyBytes, "lin 216280 / win 1401D06C0"),
    PSTF_SYM("CGameEffectPlaySound.res", kRvaEffResLea, kEffResLeaBytes, "lin 1EE760 / win 1401D924C"),
    PSTF_SYM("ProcessEffectList.color_refresh", kRvaColorRefresh, kColorRefreshBytes, "lin 4E21F0 L543 / win 1404239A1"),
    PSTF_SYM("CMessageDisplayText::Run.fxrect", kRvaFxRectCall, kFxRectCallBytes, "lin 293970 L97 / win 140234960"),
    PSTF_FN("CGameEffect::DecodeEffect", kRvaDecodeEffect, kDecodeEffectBytes, "lin 2012B0 / win 1401FE380"),
    PSTF_SYM("CGameSprite::UpdateSpriteEffect.count", kRvaAttachedCount, kAttachedCountBytes, "lin 50F9C0 / win 1403F97D2"),
    PSTF_SYM("CGameSprite::UpdateSpriteEffect.list", kRvaAttachedList, kAttachedListBytes, "lin 50F9C0 / win 1403F9800"),
    PSTF_SYM("CProjectilePSTSpriteAttachedObject::AIUpdate.kind", kRvaAttachedKind, kAttachedKindBytes, "lin 2E7070 / win 140263F72"),
    PSTF_SYM("CProjectilePSTSpriteAttachedObject::AIUpdate.pulse", kRvaAttachedPulse, kAttachedPulseBytes, "win 1402640D0"),
    PSTF_SYM("CProjectilePSTSpriteAttachedObject::AIUpdate.countdown", kRvaAttachedCountdown, kAttachedCountdownBytes,
             "lin 2E7070 / win 140264275"),
    PSTF_SYM("CProjectilePSTSpriteAttachedObject::AIUpdate.end", kRvaAttachedEnd, kAttachedEndBytes,
             "lin 2E7070 L498 / win 140264A0D"),
    PSTF_SYM("CGameSprite::AIUpdate.CheckBumpable", kRvaBumpCall1, kBumpCall1Bytes, "lin 53A510 / win 1403B539B"),
    PSTF_SYM("CGameSprite::ClearBumpPath.CheckBumpable", kRvaBumpCall2, kBumpCall2Bytes, "lin 50B260 / win 1403BFB82"),
    PSTF_SYM("CGameSprite::ProcessAI.SpecialStateProcessing", kRvaSpecialStatesCall, kSpecialStatesCallBytes,
             "lin 4FA830 / win 140422BDD"),
    PSTF_SYM("CGameSprite::SpecialStateProcessing.tick", kRvaConfusionTick, kConfusionTickBytes, "lin 570B80 / win 14043B5BC"),
    PSTF_SYM("CGameSprite::SpecialStateProcessing.action", kRvaDoActionLea, kDoActionLeaBytes, "lin 570B80 / win 14043B59B"),
    PSTF_SYM("uiHandleTooltip.RenderCharacterTooltip", kRvaCharTooltipCall, kCharTooltipCallBytes, "lin 588240 / win 140457DA8"),
    PSTF_SYM("CChitin::Update.SearchThreadMain", kRvaSearchCall, kSearchCallBytes, "lin 6603A0 / win 1404A645E"),
    PSTF_SYM("CGameSprite::AIUpdate", kRvaAIUpdate, kAIUpdateBytes, "lin 53A510 / win 1403B4330"),
    PSTF_SYM("CGameSprite::Attack.rangeFudge", kRvaAttackFudge, kAttackFudgeBytes, "lin 4ED490 L354 / win 1403FE107"),
    PSTF_SYM("CGameSprite::Swing.roundPos", kRvaAttackRound, kAttackRoundBytes, "lin 4EAC10 L377 / win 1404338D6"),
    PSTF_SYM("CGameSprite::Swing.attackFrame", kRvaAttackSpeed, kAttackSpeedBytes, "lin 4EAC10 L427 / win 140433A16"),
    PSTF_SYM("CGameSprite::PlaySound.selectClicks", kRvaSelectClicks, kSelectClicksBytes, "lin 5389C0 L320 / win 1403D8113"),
    PSTF_FN("CVidCell::FrameSet", kRvaFrameSet, kFrameSetBytes, "lin 68B710 / win 140499B90"),
    PSTF_FN("CVidCell::GetSequenceLength", kRvaSeqLength, kSeqLengthBytes, "lin 68B4E0 / win 14049A4E0"),
    PSTF_FN("CGameSprite::StartSpriteEffect", kRvaStartSpriteEffect, kStartSpriteEffectBytes,
            "lin 50C680 / win 1403EC260"),
    PSTF_FN("CGameSprite::AddVVC", kRvaAddVVC, kAddVVCBytes, "lin 5228E0 / win 1403BAB60"),
    PSTF_FN("CGameSprite::RemoveVVC", kRvaRemoveVVC, kRemoveVVCBytes, "lin 522D70 / win 1403DD540"),
    PSTF_FN("CPlanescape::EffectDamageDecodeHitSound", kRvaHitSound, kHitSoundBytes, "lin 5AC450 / win 1402503F0"),
    PSTF_SYM("CGameEffectDamage::ApplyEffect.hitSound", kRvaHitSoundCall, kHitSoundCallBytes, "lin 21F1B0 L815 / win 1401C92B8"),
    PSTF_SYM("CGameEffectDamage::ApplyEffect.g_PST", kRvaHitSoundPst, kHitSoundPstBytes, "win 1401C92AB"),
    PSTF_SYM("CMessageAddEffect::Run.AddEffect", kRvaAddEffectCall, kAddEffectCallBytes, "lin 2941E0 / win 140233237"),
    PSTF_SYM("tolua.GetButtonArray", kRvaButtonArray, kButtonArrayBytes, "win 14046102E"),
    PSTF_SYM("PostRenderButton.icon", kRvaBarIcon, kBarIconBytes, "lin 3602F0 / win 1402C82F5"),
    PSTF_SYM("PostRenderButton.disabled", kRvaBarDisabled, kBarDisabledBytes, "win 1402C8097"),
    PSTF_SYM("UpdateButtons.pList", kRvaBarList, kBarListBytes, "lin 3588B0 / win 1402CD29F"),
    PSTF_SYM("UpdateButtons.scroll", kRvaBarScroll, kBarScrollBytes, "win 1402CD2CC"),
    PSTF_FN("CInfButtonArray::UpdateButtons", kRvaUpdateButtons, kUpdateButtonsBytes, "lin 3588B0 / win 1402CA5F0"),
    PSTF_FN("CGameSprite::SetDirection", kRvaSetDirection, kSetDirectionBytes, "lin 509880 / win 1403E6F90"),
    PSTF_SYM("MissileOfPatience::AIUpdate.cursor", kRvaMopCursor, kMopCursorBytes, "lin 3090B0 / win 140275748"),
    PSTF_SYM("MissileOfPatience::AIUpdate.target", kRvaMopTarget, kMopTargetBytes, "win 14027579D"),
    PSTF_SYM("MissileOfPatience::AIUpdate.TransferEffects", kRvaMopShotCall, kMopShotCallBytes, "lin 3090B0 / win 14027581B"),
    PSTF_SYM("MissileOfPatience::AIUpdate.flag", kRvaMopFlag, kMopFlagBytes, "win 140275758"),
    PSTF_FN("CPlanescape::MultiFireSpell", kRvaMultiFire, kMultiFireBytes, "lin 5A38E0 / win 140257B10"),
    PSTF_SYM("CPlanescape::MultiFireSpell.spell", kRvaMultiFireSpell, kMultiFireSpellBytes, "win 140257B75"),
    PSTF_FN("CInfGame::SetState", kRvaGameSetState, kGameSetStateBytes, "lin 36DA40 / win 1402F3240"),
    PSTF_SYM("CGameObject::GetObjectType", kRvaGetObjectType, kGetObjectTypeBytes, "lin 176FB0 / win 140173050"),
    PSTF_SYM("CGameSprite::Render.vismap", kRvaVisMapLea, kVisMapLeaBytes, "lin 562A10 / win 1403DD9D5"),
    PSTF_SYM("CGameArea::ShowMonstersInArea.visible", kRvaShowMonstersVis, kShowMonstersVisBytes, "lin 1B8460 / win 1401A108C"),
    PSTF_FN("CDerivedStats::GetAtOffset", kRvaStatAt, kStatAtBytes, "lin 180220 / win 14015F1F0"),
    PSTF_SYM("CGameSprite::Swing.halfattack", kRvaHalfAttack, kHalfAttackBytes, "lin 4EAC10 / win 140434F9B"),
    PSTF_SYM("CScreenWorld::AsynchronousUpdate.bored", kRvaBoredInc, kBoredIncBytes, "lin 4308B0 / win 140354B28"),
    PSTF_SYM("CMessageDropPath::Run.seq", kRvaDropPathSeq, kDropPathSeqBytes, "lin 293C30 / win 14023560D"),
    PSTF_FN("CGameSprite::SetSequence", kRvaSetSequence, kSetSequenceBytes, "lin 50A270 / win 1403E8800"),
    PSTF_SYM("CGameSprite::UseItem", kRvaUseItem, kUseItemBytes, "lin 4D5180 / win 140436690"),
    PSTF_SYM("CGameSprite::UseItemPoint", kRvaUseItemPoint, kUseItemPointBytes, "lin 4D6CB0 / win 140437B90"),
    PSTF_SYM("CScreenInventory::ApplyItemOnSprite", kRvaInvApplyItem, kInvApplyItemBytes, "lin 3F82B0 / win 140330940"),
    PSTF_SYM("CInfGame::SetState.store", kRvaGameStateStore, kGameStateStoreBytes, "lin 36DA40 / win 1402F327A"),
    PSTF_SYM("CProjectileArea::AIUpdate", kRvaAreaAI, kAreaAIBytes, "lin 308680 / win 140262180"),
    PSTF_SYM("CPsSpellSwarmCurse::AIUpdate", kRvaSwarmAI, kSwarmAIBytes, "lin 2F8E30 / win 1402783F0"),
    PSTF_SYM("CPsSpellGlobeOfInvulnerability::AIUpdate", kRvaGlobeAI, kGlobeAIBytes, "lin 302560 / win 140273030"),
    PSTF_SYM("CPsSpellIceKnife::AIUpdate", kRvaIceKnifeAI, kIceKnifeAIBytes, "lin 30C3C0 / win 140273DE0"),
    PSTF_SYM("CPsSpellIceKnife::OnArrival.miss", kRvaIceKnifeMiss, kIceKnifeMissBytes, "lin 2FBD70 / win 14028FEBF"),
    PSTF_SYM("CPsSpellIceKnife::OnArrival.melt", kRvaIceKnifeMeltSet, kIceKnifeMeltSetBytes, "lin 2FBD70 / win 14028FEF2"),
    PSTF_SYM("CPsSpellIceKnife::AIUpdate.melt", kRvaIceKnifeMeltRead, kIceKnifeMeltReadBytes, "lin 30C3C0 / win 140273F17"),
    PSTF_SYM("CPsSpellCelestialHost::AIUpdate.freeze", kRvaFreezeOwnerCmp, kFreezeOwnerBytes, "lin 302B20 / win 140268F1C"),
    PSTF_SYM("CProjectileArea.arrived", kRvaAreaArrived, kAreaArrivedBytes, "win 140262222"),
    PSTF_SYM("CPsSpellSwarmCurse.arrived", kRvaSwarmArrived, kSwarmArrivedBytes, "win 140278422"),
    PSTF_FN("CInfinity::SetViewPosition", kRvaSetViewPos, kSetViewPosBytes, "lin 3AE2B0 / win 140309630"),
    PSTF_SYM("CenterOnGroupLeader.jmp", kRvaCenterLeaderJmp, kCenterLeaderJmpBytes, "lin 36D7F0 / win 1402D3266"),
    PSTF_SYM("Chitin.Update.delay", kRvaDelayCall, kDelayCallBytes, "lin 6603A0 / win 1404A65A2"),
    PSTF_SYM("TimerSyncUpdate.gamesync", kRvaGameSyncCall, kGameSyncCallBytes, "lin 42D330 / win 140367824"),
    PSTF_SYM("TimerSyncUpdate.fps", kRvaFpsRead, kFpsReadBytes, "lin 42D330 / win 14036776C"),
    PSTF_SYM("AIUpdateWalk.walkStepX", kRvaWalkStepXRead, kWalkStepXReadBytes, "lin 51FFA0 / win 1403B769D"),
    PSTF_SYM("AIUpdateWalk.walkAccX", kRvaWalkAccXRead, kWalkAccXReadBytes, "lin 51FFA0 / win 1403B76A4"),
    PSTF_SYM("AIUpdateWalk.walkAccY", kRvaWalkAccYAdd, kWalkAccYAddBytes, "lin 51FFA0 / win 1403B76B2"),
    PSTF_SYM("AIUpdateWalk.posX", kRvaWalkPosX, kWalkPosXBytes, "lin 51FFA0 / win 1403B76E3"),
    PSTF_SYM("AIUpdateWalk.posY", kRvaWalkPosY, kWalkPosYBytes, "lin 51FFA0 / win 1403B76F8"),
    PSTF_SYM("CGameArea::Render.shake", kRvaShakeCall, kShakeCallBytes, "lin 1BB560 L175 / win 14019E707"),
    PSTF_SYM("uiDrawMenu.drawTop", kRvaDrawTopCall, kDrawTopCallBytes, "lin 58F2D0 / win 14045707B"),
    PSTF_SYM("CInfinity::AdjustViewPosition", kRvaAdjustView, kAdjustViewBytes, "lin 3AF5B0 / win 140302090"),
    PSTF_FN("CGameSprite::FetchCommonStrings", kRvaFetchCommon, kFetchCommonBytes, "lin 5126B0 / win 1403C4720"),
    PSTF_FN("find resource (bar face)", kRvaFindRes, kFindResBytes, "dimmGetResObject, win 14048A380, called at 1403B277E"),
    PSTF_SYM("CGameSprite::RenderPortraitPST", kRvaRenderPortraitPst, kRenderPortraitPstBytes, "lin 5661E0 / win 1403E3760"),
    PSTF_SYM("CVidTile::RenderTexture", kRvaTileRender, kTileRenderBytes, "lin 689820 / win 1404AED20"),
    PSTF_SYM("dimmServiceFromFile", kRvaServiceFromFile, kServiceFromFileBytes, "lin 654DF0 / win 140489770"),
    PSTF_SYM("dimmServiceFromFile:open mode", kRvaServiceFromFileMode, kServiceFromFileModeBytes, "win 140489849"),
    PSTF_SYM("CResPVR::Demand.Uncompress", kRvaPvrUncompressCall, kPvrUncompressCallBytes, "lin 650B90 / win 14047DB7F"),
    PSTF_FN("CRes::Demand", kRvaCResDemand, kCResDemandBytes, "lin 64D670 / win 14047D9B0"),
    PSTF_FN("DrawBindTexture", kRvaDrawBindTexture, kDrawBindTextureBytes, "lin 639F80 / win 14049C200"),
    PSTF_FN("DrawColorTone", kRvaDrawColorTone, kDrawColorToneBytes, "lin 63A020 / win 14049C2E0"),
    PSTF_FN("DrawPushState", kRvaDrawPushState, kDrawPushStateBytes, "lin 639E60 / win 14049C510"),
    PSTF_FN("DrawBegin", kRvaDrawBegin, kDrawBeginBytes, "lin 63A080 / win 14049C170"),
    PSTF_FN("DrawTexCoord", kRvaDrawTexCoord, kDrawTexCoordBytes, "lin 63A0B0 / win 14049C660"),
    PSTF_FN("DrawVertex", kRvaDrawVertex, kDrawVertexBytes, "lin 63A0C0 / win 14049C680"),
    PSTF_FN("DrawEnd", kRvaDrawEnd, kDrawEndBytes, "lin 63A0E0 / win 14049C390"),
    PSTF_FN("DrawPopState", kRvaDrawPopState, kDrawPopStateBytes, "lin 639E70 / win 14049C4F0"),
    PSTF_SYM("BGGetPrivateProfileSection", kRvaGetProfileSection, kGetProfileSectionBytes, "lin 65BDD0 / win 14048FC50"),
    PSTF_FN("CInfGame::GetScrollSpeed", kRvaGetScrollSpeed, kGetScrollSpeedBytes, "lin 378A40 / win 1402DDCF0"),
    PSTF_FN("CInfinity::FitViewPosition", kRvaFitView, kFitViewBytes, "lin 3ACA60 / win 140304C20"),
    PSTF_SYM("CGameSprite::Render", kRvaSpriteRender, kSpriteRenderBytes, "lin 562A10 / win 1403DD820"),
    PSTF_SYM("CGameSprite::RenderHealthBar", kRvaHealthBarRender, kHealthBarRenderBytes,
             "lin 5074D0 / win 1403E1110"),
    PSTF_SYM("CGameSprite::RenderMarkers", kRvaMarkersRender, kMarkersRenderBytes, "lin 508150 / win 1403E1A50"),
    PSTF_SYM("CGameTemporal::Render", kRvaTemporalRender, kTemporalRenderBytes, "lin 504110 / win 1403DF110"),
    PSTF_SYM("WorldAsync.lockScrollDest", kRvaLockScrollDestCall, kLockScrollDestCallBytes,
             "lin 4308B0 / win 140354F8F"),
    PSTF_SYM("WorldAsync.lockId", kRvaLockIdRead, kLockIdReadBytes, "lin 4308B0 / win 140354EAF"),
    PSTF_SYM("WorldAsync.lockSpeed", kRvaLockSpeedStore, kLockSpeedStoreBytes, "lin 4308B0 / win 140354FB1"),
    PSTF_SYM("CGameArea::Render.scrollDest", kRvaAreaDestRead, kAreaDestReadBytes, "lin 1BB560 / win 14019E5F2"),
    PSTF_SYM("CGameArea::Render.scrollSpeed", kRvaAreaSpeedRead, kAreaSpeedReadBytes, "lin 1BB560 / win 14019E687"),
    PSTF_SYM("CGameArea::Render.floatMsg", kRvaFloatMsgCall, kFloatMsgCallBytes, "lin 1BB560 L445 / win 14019EAC7"),
    PSTF_FN("CScreenConnection::TimerAsynchronousUpdate", kRvaConnectionAsync, kConnectionAsyncBytes, "lin 3C2830 / win 140315AE0"),
    PSTF_FN("CScreenMultiPlayer::TimerAsynchronousUpdate", kRvaLobbyAsync, kLobbyAsyncBytes, "lin 409020 / win 140340EE0"),
    PSTF_SYM("mp: CResRef::operator== (NULL-safe)", kRvaMpResrefCompare, kMpResrefCompareBytes, "lin 6764C0 / win 1404866E0; PassCoop patch 1"),
    PSTF_SYM("mp: SetAnimationType.colours on rebuild", kRvaMpAnimColorsSite, kMpAnimColorsSiteBytes, "lin 49B3A0 / win 14039D8D0 +624; PassCoop patch 3"),
    PSTF_SYM("mp: CResRef::CResRef (NULL-safe)", kRvaMpResrefCopy, kMpResrefCopyBytes, "lin 6757A0 / win 140486420; PassCoop patch 4"),
    PSTF_SYM("mp: CLUAConsole::Eval.bark queue", kRvaMpBarkQueue, kMpBarkQueueBytes, "lin 27BFE0 / win 140225910 +1E7; PassCoop patch 5"),
    PSTF_SYM("mp: ColorGlowPulse.weapon branch", kRvaWeaponGlowMark, kWeaponGlowMarkBytes, "lin 1D96D0 / win 1401C4230 +1DB"),
    PSTF_SYM("mp: CMessageColorUpdate::Run.colour list", kRvaColourListApply, kColourListApplyBytes, "lin 2940B0 / win 140234100 +46"),
    PSTF_SYM("mp: SpellPST.DecodeProjectile", kRvaDecodeSpellPST, kDecodeSpellPSTBytes, "lin 4CDDC0 / win 14042E3F0 +EB1"),
    PSTF_SYM("mp: SpellPointPST.DecodeProjectile", kRvaDecodeSpellPointPST, kDecodeSpellPointPSTBytes, "lin 4CF7E0 / win 140431790 +B06"),
    PSTF_SYM("mp: ForceSpellPST.DecodeProjectile", kRvaDecodeForceSpellPST, kDecodeForceSpellPSTBytes, "lin 6214E0 / win 140180E20 +520"),
    PSTF_SYM("mp: ForceSpellPointPST.DecodeProjectile", kRvaDecodeForceSpellPointPST, kDecodeForceSpellPointPSTBytes, "lin 61F080 / win 140182BC5 +579"),
    PSTF_SYM("CGameObjectArray::Add", kRvaFarAddObject, kFarAddObjectBytes, "lin 3636D0 / win 1402D0290"),
    PSTF_SYM("CMessageHandler::AddMessage", kRvaFarAddMessage, kFarAddMessageBytes, "lin 298D90 / win 140228390"),
    PSTF_SYM("CGameSprite::AddEffect", kRvaFarAddEffect, kFarAddEffectBytes, "lin 4E5D00 / win 1403FB060"),
    PSTF_SYM("CGameSprite::AddAttachedObject", kRvaFarAddAttached, kFarAddAttachedBytes, "lin 52EFF0 / win 1403B8150"),
    PSTF_SYM("UpdateSpriteEffect.attached AIUpdate", kRvaAttachedUpdateCall, kAttachedUpdateCallBytes, "lin 50F9C0 / win 1403F9816"),
    PSTF_SYM("LeaveAreaName.PlanescapeLeaveAreaName", kRvaStoryWhere, kStoryWhereBytes, "lin 4DF1A0 / win 140419C10"),
    PSTF_SYM("LeaveAreaName.SendRequest", kRvaStorySend, kStorySendBytes, "lin 4DF1A0 / win 140419C10"),
    PSTF_SYM("OnLeaveAreaNameAnnouncement.travel", kRvaStoryTravelHeard, kStoryTravelHeardBytes, "lin 16A380 / win 14014C110"),
    PSTF_SYM("OnLeaveAreaNameRequestToServer.travel", kRvaStoryTravelAsked, kStoryTravelAskedBytes, "lin 169E60 / win 14014C2C0"),
    PSTF_SYM("SendLeaveAreaNameRequestToServer.travel", kRvaStoryTravelHost, kStoryTravelHostBytes, "lin 169A00 / win 140155040"),
    PSTF_SYM("LeaveAreaNameMultiplayer.area", kRvaStoryReadArea, kStoryReadAreaBytes, "lin 3A0E10 / win 1402E16C0"),
    PSTF_SYM("LeaveAreaNameMultiplayer.entry", kRvaStoryReadEntry, kStoryReadEntryBytes, "lin 3A0E10 / win 1402E16C0"),
    PSTF_SYM("LeaveAreaNameMultiplayer.GetEntryPoint", kRvaStoryFindEntry, kStoryFindEntryBytes, "lin 3A0E10 / win 1402E16C0"),
    PSTF_FN("CVariableHash::GetKeyValue", kRvaVariableGet, kVariableGetBytes, "lin 347FD0 / win 1402B4B80"),
    PSTF_FN("CMessageCutSceneModeStatus::Run", kRvaCutsceneRun, kCutsceneRunBytes, "lin 293610 / win 140234540"),
    PSTF_FN("CNetwork::GetPlayerID", kRvaNetPlayerId, kNetPlayerIdBytes, "lin 6658A0 / win 140491FB0"),
    PSTF_FN("CMultiplayerSettings::SetCharacterControlledByPlayer", kRvaGiveSlot, kGiveSlotBytes, "lin 2ACC00 / win 140246800"),
    PSTF_FN("CBaldurMessage::ObjectControlRequest", kRvaTakeControl, kTakeControlBytes, "lin 160BF0 / win 140149570"),
    PSTF_SYM("StartContainer.StopTime", kRvaContainerStopTime, kContainerStopTimeBytes, "lin 424720 / win 140364350"),
    PSTF_SYM("CGameSprite::GetName.own text", kRvaOwnName, kOwnNameBytes, "lin 547A50 / win 1403C9310"),
    PSTF_SYM("RenderAppearance.current cell", kRvaPaperDollCell, kPaperDollCellBytes, "lin 39C880 / win 1402EBB42"),
    PSTF_SYM("GetPickPartyPortrait.large", kRvaLargePortrait, kLargePortraitBytes, "lin 42B490 / win 140358860"),
    PSTF_SYM("CFloatMessage::Render.owner", kRvaFloatMsgOwnerCall, kFloatMsgOwnerCallBytes, "lin 5AE410 / win 140161EFD"),
    PSTF_SYM("CGameSprite::AddBlood", kRvaAddBlood, kAddBloodBytes, "lin 50D8F0 / win 1403B83F0"),
    PSTF_SYM("CGameArea::Render.tiles", kRvaTileRenderCall, kTileRenderCallBytes, "lin 1BB560 / win 14019E725"),
    PSTF_SYM("CGameArea::Render.transitions", kRvaTransitionsCall, kTransitionsCallBytes,
             "lin 1BB560 L427 / win 14019EB23"),
    PSTF_SYM("CGameArea::Render.fog", kRvaFogCall, kFogCallBytes, "lin 1BB560 L456 / win 14019EB4F"),
    PSTF_SYM("CGameArea::Render.postRender", kRvaPostRenderCall, kPostRenderCallBytes,
             "lin 1BB560 L473 / win 14019EB95"),
    PSTF_FN("DrawFlush (sub_63A370)", kRvaDrawFlush, kDrawFlushBytes, "lin 63A370 / win 1404B51E0"),
    PSTF_SYM("DrawColor_GL.store", kRvaDrawColorStore, kDrawColorStoreBytes, "lin 63C1F0 / win 1404B4726"),
    PSTF_SYM("DrawLockSurface_GL.scratch", kRvaScratchLea, kScratchLeaBytes, "lin 63B8B0 / win 1404B6BDB"),
    PSTF_SYM("DrawFlush_GL.texture state", kRvaTexStateRead, kTexStateReadBytes, "lin 63A370 / win 1404B523E"),
    PSTF_SYM("DrawFlush_GL.selection colour", kRvaSelectColorLea, kSelectColorLeaBytes, "lin 63A370 / win 1404B563D"),
    PSTF_SYM("DrawFlush_GL.blur amount", kRvaBlurAmountRead, kBlurAmountReadBytes, "lin 63A370 / win 1404B55AD"),
    PSTF_SYM("DrawBeginScaled_GL.flush", kRvaBeginScaledFlushCall, kBeginScaledFlushCallBytes, "win 1404B4405"),
    PSTF_SYM("DrawEndScaled_GL.flush", kRvaEndScaledFlushCall, kEndScaledFlushCallBytes, "win 1404B4E64"),
    PSTF_SYM("DrawBeginScaled_GL.uST", kRvaWorldStStore, kWorldStStoreBytes, "lin 63B330 / win 1404B4394"),
    PSTF_SYM("DrawInit_GL", kRvaDrawInit, kDrawInitBytes, "lin 63CD40 / win 1404B6080"),
    PSTF_SYM("DrawCreateProgram_GL", kRvaCreateProgram, kCreateProgramBytes, "lin 63C990 / win 1404B4A60"),
    PSTF_SYM("DrawBeginScaled_GL", kRvaBeginScaled, kBeginScaledBytes, "lin 63B330 / win 1404B4340"),
    PSTF_SYM("DrawEndScaled_GL", kRvaEndScaled, kEndScaledBytes, "lin 63C340 / win 1404B4E20"),
    PSTF_SYM("sub_6873C0 (world sprite draw)", kRvaSpriteDraw, kSpriteDrawBytes, "lin 6873C0 / win 1404AE640"),
    PSTF_SYM("DrawCreateProgram_GL.table", kRvaProgramTableLea, kProgramTableLeaBytes, "lin 63C990 / win 1404B4A89"),
    PSTF_SYM("CVidCell::FrameSet", kRvaCellFrameStore, kCellFrameStoreBytes, "lin 68B710 / win 140499B90"),
    PSTF_FN("CGameArea::GetTintColor", kRvaGetTintColor, kGetTintColorBytes, "lin 1AD040 / win 140196F90"),
    PSTF_SYM("CVidCell::FXRender3d frame header load", kRvaCellFrameHdrLoad, kCellFrameHdrLoadBytes,
             "lin 6889E0 / win 1404AD691"),
    PSTF_SYM("CVidCell::SequenceSet", kRvaCellSeqStore, kCellSeqStoreBytes, "lin 68B920 / win 14049B340"),
    PSTF_SYM("CInfinity::FXRenderClippingPolys.groups", kRvaWallClip, kWallClipBytes, "lin 3A8A40 / win 140304329"),
    PSTF_SYM("CGameArea::Unmarshal.header", kRvaAreaHeaderCopy, kAreaHeaderCopyBytes, "lin 1BEB10 / win 1401A1AE1"),
    PSTF_SYM("CGameArea::Unmarshal.areaType", kRvaAreaTypeRead, kAreaTypeReadBytes, "win 1401A1E48"),
    PSTF_SYM("CVidCell::RenderTexture", kRvaRenderTexture, kRenderTextureBytes, "lin 687BA0 / win 1404AEA60"),
    PSTF_SYM("CVidCell::Render3d", kRvaRender3d, kRender3dBytes, "lin 688270 / win 1404ADDC0"),
    PSTF_SYM("CVidCell::FXRender3d", kRvaFxRender3d, kFxRender3dBytes, "lin 6889E0 / win 1404AD630"),
    PSTF_SYM("CVidCell::RenderTexture.blend", kRvaRenderTextureBlend, kRenderTextureBlendBytes, "win 1404AEAE0"),
    PSTF_SYM("CVidCell::FXRender3d.shadowKeep", kRvaShadowKeepFx, kShadowKeepFxBytes, "lin 688C90 / win 1404AD91A"),
    PSTF_SYM("CVidCell::Render3d.shadowKeep", kRvaShadowKeep3d, kShadowKeep3dBytes, "lin 688270 / win 1404ADF36"),
    PSTF_SYM("CPSRangedTranslucentVidCell::Blt8To32TranslucentFade.shadowKeep", kRvaShadowKeepRanged,
             kShadowKeepRangedBytes, "lin 68E2D0 / win 14049882C"),
    PSTF_SYM("CVidCell::FXRender3d.tempPal", kRvaTempPalLea, kTempPalLeaBytes, "lin 688C90 / win 1404AD901"),
    PSTF_SYM("CVidCellFade::Blt8To32TranslucentFade.shadowKeep", kRvaShadowKeepFade, kShadowKeepFadeBytes,
             "lin 68D9D0 / win 140498E8E"),
    PSTF_SYM("CGameDialogEntry::Display", kRvaDialogDisplay, kDialogDisplayBytes, "lin 6302B0 / win 1401AC580"),
    PSTF_FN("CGameDialogReply::Hold", kRvaDialogHold, kDialogHoldBytes, "lin 62F530 / win 1401AE070"),
    PSTF_SYM("CGameContainer::Render.OutlinePoly", kRvaContainerOutlineCall, kContainerOutlineCallBytes,
             "lin 1CADC0 / win 1401AAED5"),
    PSTF_SYM("CGameSprite::ExecuteAction.PickLock", kRvaPickLockCall, kPickLockCallBytes, "lin 4FDCC0 / win 14040D53D"),
    PSTF_SYM("CGameSprite::ExecuteAction.BashDoor", kRvaBashDoorCall, kBashDoorCallBytes, "lin 4FDCC0 / win 14040D70C"),
    PSTF_FN("CGameSprite::TryToTurn", kRvaTryToTurn, kTryToTurnBytes, "lin 4F1750 / win 140435750"),
    PSTF_SYM("CGameSprite::TryToTurn.rand", kRvaTurnRandCall, kTurnRandCallBytes, "lin 4F185D / win 140435799"),
    PSTF_FN("CGameSprite::Hide", kRvaHide, kHideBytes, "lin 4D9080 / win 140414250"),
    PSTF_FN("CGameSprite::CheckModal", kRvaCheckModal, kCheckModalBytes, "lin 4F2620 / win 140401760"),
    PSTF_SYM("CGameSprite::CheckModal.tick", kRvaModalTick, kModalTickBytes, "lin 4F2620 / win 140401783"),
    PSTF_SYM("CGameSprite::CheckModal.round", kRvaModalRound, kModalRoundBytes, "lin 4F2620 / win 1404017AD"),
    PSTF_SYM("CGameSprite::Hide.GetNearest", kRvaHideNearestCall, kHideNearestCallBytes, "lin 4D9080 / win 14041442C"),
    PSTF_SYM("CGameSprite::Hide.IsSpriteInDark", kRvaHideDarkCall, kHideDarkCallBytes, "lin 4D9080 / win 1404144BD"),
    PSTF_SYM("CGameSprite::SetModalState.modal", kRvaModalRead, kModalReadBytes, "lin 5224E0 / win 1403E7DEF"),
    PSTF_SYM("CGameSprite::PickLock.UtilRandInt", kRvaPickLockRand, kPickLockRandBytes, "lin 4DC5D0 / win 14041EC9C"),
    PSTF_SYM("CGameSprite::BashDoor.UtilRandInt", kRvaBashRand, kBashRandBytes, "lin 4DD980 / win 1403FE7CB"),
    PSTF_SYM("CBaldurEngine::RenderUI", kRvaRenderUiJmp, kRenderUiJmpBytes, "lin 15C7A0 / win 1401429D0"),
    PSTF_SYM("uiDrawMenu.hidden", kRvaUiDrawHidden, kUiDrawHiddenBytes, "lin 593DE0 / win 140456F73"),
    PSTF_SYM("uiSetHidden.store", kRvaUiHiddenStore, kUiHiddenStoreBytes, "lin 58C270 / win 14045AB24"),
    PSTF_SYM("CPlanescape::SetGameFreeze.uiSetHidden", kRvaFreezeHideCall, kFreezeHideCallBytes,
             "lin 5A0BE0 L216 / win 14025AC5D"),
    PSTF_SYM("CInfinity::FXLockPrepForLighting", kRvaFloorLight, kFloorLightBytes, "lin 3A5FB0 / win 140309990"),
    PSTF_SYM("CInfinity::FXLockPrepForLighting.SetTintColor", kRvaFloorLightTint, kFloorLightTintBytes,
             "lin 3A5FB0 / win 140309BC0"),
    PSTF_SYM("CInfinity::SetZoom", kRvaSetZoom, kSetZoomBytes, "lin 3AD900 / win 1403096B0"),
    PSTF_SYM("CScreenRangeFlashTint::RestoreTint", kRvaRestoreTint, kRestoreTintBytes, "lin 5ACFD0 / win 1402AD3C0"),
    PSTF_SYM("CPsSpellDeathBolt::Render", kRvaDeathBoltRender, kDeathBoltRenderBytes, "lin 2CB210 / win 140293AF0"),
    PSTF_SYM("CPsSpellDeathBolt::Render.flash", kRvaDeathBoltFlashOff, kDeathBoltFlashOffBytes, "lin 2CB210 / win 140293B13"),
    PSTF_SYM("DrawFlush_GL.uBrightness", kRvaFlushBrightness, kFlushBrightnessBytes, "lin 63A370 / win 1404B55D6"),
    PSTF_SYM("DrawFlush_GL.uGamma", kRvaFlushGamma, kFlushGammaBytes, "lin 63A370 / win 1404B560C"),
    PSTF_SYM("CGameArea::AIUpdate.optGamma", kRvaOptGammaRead, kOptGammaReadBytes, "win 14018E1E1"),
    PSTF_SYM("CGameArea::AIUpdate.optBrightness", kRvaOptBrightRead, kOptBrightReadBytes, "win 14018E292"),
    PSTF_SYM("CBaldurProjector::PlayMovie", kRvaPlayMovie, kPlayMovieBytes, "lin 177CA0 / win 140159150"),
    PSTF_SYM("CInfinity::SetZoom.frozen", kRvaSetZoomFrozen, kSetZoomFrozenBytes, "lin 3AD900 / win 1403096F3"),
    PSTF_SYM("CGameArea::Render.flash", kRvaAreaFlashRead, kAreaFlashReadBytes, "lin 1BB560 L109 / win 14019E572"),
    PSTF_SYM("CGameSprite::ApplyCastingEffect", kRvaApplyCasting, kApplyCastingBytes, "lin 4B4330 / win 1403FB660"),
    PSTF_SYM("CGameSprite::ApplyCastingEffectPost", kRvaApplyCastingPost, kApplyCastingPostBytes,
             "lin 4B54C0 / win 1403FC2B0"),
    PSTF_FN("CDerivedStats::GetCastingTime", kRvaGetCastingTime, kGetCastingTimeBytes, "lin 181710 / win 14015FF50"),
    PSTF_FN("CSpell::GetAnimationType", kRvaSpellAnimType, kSpellAnimTypeBytes, "lin 342F30 / win 1402B0470"),
    PSTF_FN("CSpell::GetCasterType", kRvaSpellCasterType, kSpellCasterTypeBytes, "lin 342DE0 / win 1402B04C0"),
    PSTF_FN("CGameObject::InControl", kRvaInControl, kInControlBytes, "win 1403D0E60"),
    PSTF_FN("CChitin::IsHosting", kRvaIsHosting, kIsHostingBytes, "win 1404A3A80"),
    PSTF_SYM("CBaldurMessage::OnChatMessage", kRvaOnChatMessage, kOnChatMessageBytes, "lin 163920 / win 14014AA70"),
    PSTF_FN("CNetwork::SendMessage", kRvaNetSendMessage, kNetSendMessageBytes, "win 1404934B0"),
    PSTF_FN("CSound::Play(x,y,z)", kRvaSoundPlayAt, kSoundPlayAtBytes, "lin 66C8F0 / win 140494BE0"),
};

// Data-section entries (vtable slots): checked like kAll but not required to be executable.
inline constexpr Symbol kData[] = {
    PSTF_SYM("mp: CGameEffectGenericAnimationEffect.vtbl.ApplyEffect", kRvaVtGenericAnimationEffect, kVtGenericAnimationEffectBytes, "lin 1E0E80 / win 1401CFA30, op 373"),
    PSTF_SYM("mp: CGameEffectSpecial.vtbl.ApplyEffect", kRvaVtSpecial, kVtSpecialBytes, "lin 22B820 / win 1401E5BA0, op 374"),
    PSTF_SYM("mp: CGameEffectAddAttachedObject.vtbl.ApplyEffect", kRvaVtAddAttachedObject, kVtAddAttachedObjectBytes, "lin 212920 / win 1401BEAA0, op 375"),
    PSTF_SYM("mp: CGameEffectLuminocityAnimationEffect.vtbl.ApplyEffect", kRvaVtLuminocityAnimationEffect, kVtLuminocityAnimationEffectBytes, "lin 1E1AA0 / win 1401D6460"),
    PSTF_SYM("mp: CGameEffectPSTSpriteAttachedObjectVFX.vtbl.ApplyEffect", kRvaVtPSTSpriteAttachedObjectVFX, kVtPSTSpriteAttachedObjectVFXBytes, "lin 1E2350 / win 1401D84F0"),
    PSTF_SYM("mp: CGameEffectTintScreen.vtbl.ApplyEffect", kRvaVtTintScreen, kVtTintScreenBytes, "lin 1DCAB0 / win 1401E7BE0"),
    PSTF_SYM("CGameSprite.vtbl.ProcessAI", kRvaSlotProcessAI, kSlotProcessAIBytes,
             "vtable win 140649328 slot 35 / lin E57298 slot 36"),
    PSTF_SYM("CGameSprite.vtbl.ProcessPendingTriggers", kRvaSlotPendingTriggers, kSlotPendingTriggersBytes,
             "vtable win 140649328 +0x1A8 / lin E57298 +0x1B0"),
    PSTF_SYM("CVisibilityMap flags/masks/square", kRvaVisMasks, kVisMaskBytes, "rdata win 14063976C"),
    PSTF_SYM("AnimPst.vtbl.SetRunning", kRvaSlotSetRunning, kSlotSetRunningBytes,
             "vtable win 1406470B0 +0x1F0 / lin slot 63"),
    PSTF_SYM("AnimPst.vtbl.GetActionSoundExists", kRvaSlotActionSoundExists, kSlotActionSoundExistsBytes, "vtable win 1406470B0 +0x220 / lin +0x228"),
    PSTF_SYM("AnimPst.vtbl.GetSndWalk", kRvaSlotSndWalk, kSlotSndWalkBytes, "lin 4574B0 / win 140395480; vtable win 1406470B0 +0xE0 / lin +0xE8"),
    PSTF_SYM("AnimPst.vtbl.GetSndWalkFreq", kRvaSlotSndWalkFreq, kSlotSndWalkFreqBytes, "lin 49BAB0 / win 140395590; vtable win +0xE8 / lin +0xF0"),
    PSTF_SYM("AnimPst.vtbl.SetSequence", kRvaSlotAnimSetSeq, kSlotAnimSetSeqBytes, "vtable win 1406470B0 +0x170"),
    PSTF_SYM("CGameTrigger.vtbl.Render", kRvaSlotTriggerRender, kSlotTriggerRenderBytes, "lin 26C290 / win 1402199F0"),
    PSTF_SYM("CGameSprite.vtbl.SetCursor", kRvaSlotSpriteCursor, kSlotSpriteCursorBytes, "vtable win 140649328 slot 21 / lin slot 22"),
    PSTF_SYM("CGameSprite::SetCursor", kRvaSpriteSetCursor, kSpriteSetCursorBytes, "lin 5534F0"),
    PSTF_SYM("CGameSprite::SetCursor/selected", kRvaSpriteCursorSel, kSpriteCursorSelBytes, "cmp byte [game+0A2B0h], 0; lin 5537CC"),
    PSTF_SYM("CGameSprite.vtbl.AIUpdate", kRvaSlotAIUpdate, kSlotAIUpdateBytes, "vtable win 140649328 slot 3"),
    PSTF_SYM("CBaldurChitin.vtbl.AsyncUpdate", kRvaSlotChitinAsync, kSlotChitinAsyncBytes,
             "vtable win 140620308 slot 29 / lin E44D78 slot 29"),
    PSTF_SYM("CScreenWorld.vtbl.OnKeyDown", kRvaSlotWorldKeyDown, kSlotWorldKeyDownBytes,
             "vtable win 140642688 +0x168 / lin slot 45 (4337F0)"),
    PSTF_SYM("CScreenWorld.vtbl.OnKeyUp", kRvaSlotWorldKeyUp, kSlotWorldKeyUpBytes,
             "vtable win 140642688 +0x170 / lin slot 46 (42E950)"),
};
#undef PSTF_SYM

}  // namespace pstf::sym
#endif  // PSTF_LINUX_GAME
