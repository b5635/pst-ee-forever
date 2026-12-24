# Translating Planescape Torment Forever

Every text the mod itself shows can be translated: both options windows (`pst_forever_config.exe` and the
PST Forever panel in the game), the turn-based HUD and its messages, the attack die, save banners, the roll
panel, dialogue and lock rolls, the read-aloud panel, the reveal button and the install warnings. The game's own
texts (dialogue, items, the journal) already come in the game's language from `dialog.tlk`; nothing here changes them.

## How it works

- `data/lang/en_US/strings.tra` is the complete list, in English. It is written from the code
  (`pstf_tests --write-lang`), so never edit it by hand.
- A translation is `data/lang/<code>/strings.tra`, where `<code>` is the game's own language code:
  `de_DE`, `fr_FR`, `it_IT`, `es_ES`, `pl_PL`, `ru_RU`, `pt_BR`, `ko_KR`, `zh_CN`, ... (the folder names under the
  game's `lang` folder). Deploy and the release zip copy `data/lang` to `<game>\pst_forever\lang`.
- At start the DLL and the options window read the game's language from `Baldur.lua`
  (`SetPrivateProfileString('Language','Text','de_DE')`) and load that folder's `strings.tra`. A folder for the
  same language with another region counts too (`pt_PT` uses `pt_BR` when that is the only Portuguese).
  `[text] language` in `pst_forever.ini` picks one by hand (`auto` = the game's). No translation, or a text the
  file lacks: English. The log's `text:` line says which language loaded and what it refused.
- A language change needs a restart of the game (and of the options window).

## The translations that ship

`data/lang` has a translation for each language PST:EE comes in: `de_DE`, `fr_FR`, `pl_PL`, `ko_KR`, `pt_BR`,
`it_IT`, `ru_RU`, `uk_UA`, `zh_CN` and `cs_CZ` (Czech is in the mobile release of the game). They are machine
translations (Claude), checked only by `tools/lang.py check`, so a native speaker's review is very welcome:

- Spell, place and character names are guesses; the game's own translation in `dialog.tlk` is the one to match.
- The `engine.*` texts and `tbc.guard_match` are left out of all of them (they must be the exact words of that
  language's `dialog.tlk`), so those messages show as they did before translations existed.
- Check that each text fits where it shows (`pseudo` below shows where room is short) and that the in-game
  fonts have every letter (Korean, Chinese, Cyrillic).

## Starting a translation

```
python -I tools/lang.py new de_DE      # data/lang/de_DE/strings.tra, a copy of the English list
python -I tools/lang.py check de_DE    # how far it is, and anything broken
python -I tools/lang.py update de_DE   # after an update of the mod: new texts added in English, old ones dropped
```

Then translate the texts between the tildes. The file is UTF-8 (any script works: the game draws the in-game texts
with its own fonts, the options window with Segoe UI). A finished file can be dropped into
`<game>\pst_forever\lang\de_DE\` to try it without a build; send it as a pull request or on Discord to ship it.

## The format

WeiDU's `.tra` syntax, with names in place of numbers:

```
// a comment
@tbc.too_far = ~Zu weit!~
@opt.tbc.enabled.details = ~Several lines
- a bullet
# a small heading~
@a.tilde = ~~~~~a text with a ~ in it~~~~~
```

Rules:

- **Keep the placeholders.** `{0}`, `{1}`, ... become numbers and names (`Round {0}: {1}'s turn`). Their order may
  change (`{1} ist dran (Runde {0})`), but a text whose placeholders differ from the English is refused and the
  English one shows instead (`check` lists them).
- **Option details keep their line structure**: a line starting `- ` is a bullet, `# ` a small heading, an empty line
  a gap.
- **The `engine.` texts are the game's own words**, which the mod reads in the engine's messages (`Heal: 3`,
  `Casts Magic Missile`). Write them exactly as your language's `dialog.tlk` has them, or leave them out if you do not
  know them: the mod then does not recognise those messages (a heal shows as the engine's own line, `Heilung: 3`, in
  place of `+3`, and a cast keeps its whole line in place of the spell's name). `tbc.guard_match` is the same: the
  word(s) of the engine's Guard button tooltip, `|` between (without it the hotbar shows Guard next to Block).
- Plurals: where English has one and many forms there are two keys (`st.round_left` / `st.rounds_left`,
  `lock.retry_hour` / `lock.retry_hours`); languages with more forms pick the one that reads best for most numbers.
- Units (`unit.ft`, `unit.px`, ...) and key names (`key.home`) can be translated too.
- Leaving a text out is fine: it stays English.

## Seeing it in the game

`python -I tools/lang.py pseudo --game "C:\GOG Games\Planescape Torment - Enhanced Edition"` writes a fake language
(`qps_PS`) in which every text reads `[Àççëñŧëð ŧëxŧ·····]`, a third longer than the English. Set
`[text] language=qps_PS` and start the game: any text still in plain English does not go through the tables yet (a
bug: please report it), and long texts show where a translation will run out of room. Set it back to `auto` after.

## For developers

- Code-site texts are rows of `src/core/text_en.inc`: `PSTF_TEXT(section, name, "English")` gives the key
  `section.name`, `Tx(T::section_name)` (C++, the text in the active language) and `Txf(T::x, {..})` for one with
  placeholders. In the menus' Lua, `pstfTx('section.name', ...)` (the table `pstfT` is prepended to our UI.MENU part).
- The options catalog (`src/core/options_catalog.cpp`) stays in English in the code; `Categories()`, `Features()` and
  `RowInfos()` hand out copies with the active language's texts (keys `cat.*`, `opt.<id>.*`, `row.<id>.*`, `unit.*`).
  The comments of `data/pst_forever.ini` are `ini.<section>.<key>` (a key without its own comment shares the one above).
- After adding or changing English text: `build\Release\pstf_tests.exe --write-lang` (the unit test
  `text: data/lang/en_US/strings.tra is the complete current list` fails until it is run), and commit the list.
- Then translate the new or changed text in every folder of `data/lang`, in the same commit. `lang.py update LANG` puts the
  new keys in place, `lang.py aligned` records that all languages say what the English says now (`tools/lang_aligned.tsv`).
  `python -m pytest tests/tools/test_lang.py -q` fails and names the keys until both are done. Where the game has its own
  word for something (a spell, a class, an ability), use the word from that language's `dialog.tlk`.
- Log lines, the combat log and the ini file itself stay English.
