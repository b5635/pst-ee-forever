# Voicing the journal, bestiary and everything else

Planescape: Torment only ever had voices for some of its dialogue. Planescape Torment Forever can read the rest of the
game's texts aloud too, as long as the sound files are there. The mod itself ships none of them.

If you just want to hear it, install
[PST Revoiced EE](https://www.moddb.com/mods/planescape-torment-ee-ai-voiceovers/downloads/pst-revoiced-ee) by guoling222
and you're done. [PST AI Voices](https://www.nexusmods.com/planescapetormentenhancededition/mods/16) by Neverdrak is an
alternative: it covers biographies, the bestiary and examine texts so far. This page is for making your own voices: another
narrator, another language, or a few lines you'd like to redo. This is also a great example to see how it is built and what files is needed to voice things.

## What can be read aloud

Each character reads their own biography (Annah hers, the Nameless One his), and a narrator reads bestiary
entries, item, spell and ability descriptions, and examine texts. A voice pack of your own can cast them differently.

| Text | When it plays | Who speaks |
|---|---|---|
| Quests | when you pick a quest | the Nameless One |
| Journal | when you click an entry or its speaker icon | the Nameless One |
| Bestiary | when you pick a creature or companion | a narrator |
| Item descriptions | when you open the description | a narrator |
| Spell and ability descriptions | when you open the description | a narrator |
| Biographies | on a character's biography screen | that character |
| Examine texts (the ? cursor) | when you click the spot in the world | a narrator |

New journal and bestiary entries are also read a few seconds after you get them, in a small panel. It uses the same files,
so there is nothing extra to record.

Each of these has its own switch on the Voice page of the options window. A text without a sound file stays silent, so you
can voice ten lines or all 2,600.

## How the mod finds a voice

Every text in the game has a number, its place in `dialog.tlk`. Modders call it a strref. The first line of the quest
about your missing journal is 39735, for example.

For everything except examine texts, the mod looks for a file named after that number in the game's `override` folder:

```
override\VT39735.WAV
```

That's all it needs. Drop the file in, start the game, open that quest and it plays. Write the number without zeros in
front.

Examine texts go the way the game's own voiced lines do. The entry in `dialog.tlk` names a sound, and the mod plays that
sound when you click. So they need a file and a change to `dialog.tlk`. The script below does both.

Some texts have more than one version. A bestiary entry can grow as you learn more, and an item reads differently once it's
identified. Each version has its own number and needs its own recording.

### File format

- Ogg Vorbis, mono, 22050 Hz, is what PST Revoiced uses and what the script makes. The name still has to end in `.WAV`. The
  game looks inside the file to see what it is.
- Ordinary 16-bit PCM WAV files work too, but they're much bigger.
- Names can have eight characters at most before the dot. `VT` and a number always fits.

## Making your own voices

You need [Python 3](https://www.python.org/downloads/), [ffmpeg](https://ffmpeg.org/download.html) and a copy of this
repository. The script is `tools/voice_lines.py`. It only reads the game and never changes it. Run the commands from the
repository's folder.

If your game isn't in `C:\GOG Games\Planescape Torment - Enhanced Edition`, add `--game "D:\where\it\is"` to each command.
For a game in another language, add `--lang de_DE` (the folder names are in the game's `lang` folder).

Install your other mods first. They can add texts or change them, and the script lists what your game has right now.

### 1. Get the texts

```powershell
python -I tools/voice_lines.py list lines.tsv
```

`lines.tsv` opens in Excel, LibreOffice or any text editor. Each row is one text:

| Column | What it is |
|---|---|
| `kind` | quest, journal, bestiary, item, spell, biography or examine |
| `speaker` | the default speaker above; pick someone else if you like |
| `strref` | the text's number |
| `file` | the sound file it plays |
| `voiced` | whether your game already has that file |
| `title` | the quest, creature, item or spell it belongs to |
| `say` | the words to read |
| `full_text` | the whole text as the game shows it |

`say` leaves out what sounds bad when read aloud: color codes, and for items and spells the name, the numbers and the
notes. It's a guess made by a few simple rules, so compare it with `full_text` before you record. If `say` is empty, the
text is only numbers and you can skip it.

To start small, ask for one kind, or for what has no voice yet:

```powershell
python -I tools/voice_lines.py list bestiary.tsv --kinds bestiary
```

```powershell
python -I tools/voice_lines.py list todo.tsv --missing
```

The full list has a few texts you'll never see in the game, like the descriptions of monsters' "invisible weapons". Skip
those.

### 2. Record them

Record yourself, ask friends, or use a text-to-speech program. Save each line as its own file, named by its number:

```
recordings\39735.wav
recordings\3595.wav
recordings\5182.mp3
```

WAV, Ogg, FLAC, MP3, M4A and Opus all work. With text-to-speech, have your program go through the rows of `lines.tsv`,
speak the `say` column and name the file after the `strref` column.

A few things to watch for:

- Keep all lines about equally loud. The script doesn't change the volume.
- Cut the silence at the start, or the voice seems to lag behind the click.
- Listen for names. Text-to-speech stumbles over Dak'kon, Xachariah, githzerai and the like. Spelling them the way they
  sound usually helps.

### 3. Build the mod

```powershell
python -I tools/voice_lines.py pack recordings out --name MyVoices
```

This converts every recording, gives it the right name and writes a [WeiDU](https://github.com/WeiDUorg/weidu/releases)
mod to `out`:

```
out\setup-MyVoices.tp2
out\MyVoices\audio\VT39735.WAV
out\MyVoices\audio\EX5182.WAV
out\MyVoices\examine.tra
```

The `EX` files are the examine texts, and `examine.tra` connects them to `dialog.tlk`. The script tells you about
recordings whose number doesn't belong to any text the mod reads and leaves them out.

### 4. Install it

1. Copy everything in `out` to the game folder, next to `chitin.key`.
2. Put a copy of `weidu.exe` there and rename it to `setup-MyVoices.exe`.
3. Run it and choose to install.

Run it again to uninstall. WeiDU puts back what was there before, so you can install your pack over PST Revoiced to replace
only some of its lines.

If you share a pack with examine texts, know that `examine.tra` contains those texts as they are in your game. Installed
on a game in another language, they'd turn into yours. Make one pack per language.

### 5. Check what's done

```powershell
python -I tools/voice_lines.py check
```

With PST Revoiced installed it prints something like this:

```
quest        302 of   302 voiced
journal      779 of   779 voiced
bestiary      98 of    98 voiced
```

`check FOLDER` counts the files in a folder in place of the game's `override`, for example `check out\MyVoices\audio`.
Examine texts only count after the pack is installed, because their sound names are in `dialog.tlk`.

## Dialogue

The script doesn't cover spoken dialogue. The game plays that by itself, from the sound names in `dialog.tlk`, and doesn't
need this mod for it.

## It stays silent

- Open `pst_forever\logs\pst_forever.log` in the game folder and search for `voice:`. Every text that plays has a line there
  with its number.
- `no VT*.WAV in override` means the mod found no files at all when the game started. Check the folder, and restart the game
  after adding the first ones.
- `NOT played` means the file is there but the game couldn't play it. Convert it again with `pack`.
- No line at all for a text usually means its file is missing or has the wrong number. Look it up in `lines.tsv`.
- Check the switches on the Voice page of the options window.
