## Install

**Needs:** _Planescape: Torment: Enhanced Edition_, **3.2.2.0** (64-bit, GOG or Steam), on Windows. Older
`Torment.exe` builds are not supported. Back up your saves first, especially before using the bigger party or multiplayer.

1. Download `pst_forever-<version>.zip` below (not "Source code").
2. Unzip it into the game folder, next to `Torment.exe`
   (for example `C:\GOG Games\Planescape Torment - Enhanced Edition`, or on Steam
   `steamapps\common\Project P`). Let it merge the `override` folder.
3. Start the game as usual.

**Options:** run `pst_forever_config.exe` in the game folder.

**Native Linux version (GOG 3.2.2):** download `pst_forever-linux-<version>.7z` instead, unpack it into the folder with
`Torment` (with your archive manager or `7z x -aoa pst_forever-linux-<version>.7z -o"/path/to/game"`) and start the game with `./pst_forever.sh`. The options
window is `./pst_forever_config`. The lighting and HD art downloads below are the same for it.

**Linux (Steam Proton, Wine):** set the game's launch options to `WINEDLLOVERRIDES="version=n,b" %command%` so the
mod's `version.dll` loads. The options window finds Baldur.lua in the game's Proton prefix by itself. If it doesn't,
click **Find Baldur.lua...** on its Start page and pick the file. It's in
`steamapps/compatdata/466300/pfx/drive_c/users/steamuser/Documents/Planescape Torment - Enhanced Edition/`. The
easiest way to run the window in the game's prefix is `protontricks-launch --appid 466300 pst_forever_config.exe`.

**Dynamic lighting and HD art (optional):** these are separate downloads, too big for this page. Get them from
[Nexus Mods](https://www.nexusmods.com/planescapetormentenhancededition/mods/27?tab=files) or from the
[asset repo's releases](https://github.com/b5635/pst-ee-forever-assets/releases) (newest on top). The files:

- `pst_forever-lighting.zip`: dynamic lighting
- `pst_forever-hd-areas.zip`: HD areas
- `pst_forever-hd-creatures.zip`: HD creatures
- `pst_forever-hd-effects.zip`: HD spell effects
- `pst_forever-hd-portraits.zip`: HD portraits and paperdolls

Take the ones you want and unzip them into the same game folder. Each turns on by itself once its files are there.
On GitHub, HD areas and HD creatures come as `.zip.001` and `.zip.002`; the release notes show how to join them.

If you already have the lighting files from an older version, download them again. The new ones are much smaller on disk.

**Update:** click Update now in the options window when it says a new version is out, or unzip the new version over the old one. Your settings are kept, and new options show up with their
defaults.

**Uninstall:** delete `version.dll`, `pst_forever.dll`, `pst_forever_config.exe`, the `pst_forever` folder, and
`override\PF*.*`, `override\ACT_06.WAV`, `override\SHAIR.BAM`, `override\PORTRT6.BMP`, `override\PORTRT7.BMP`, `override\PORTRT8.BMP` and (from 0.3.0 or older) `override\CONTAINR.2DA` from the game folder.

**Problems:** attach `pst_forever\logs\pst_forever.log` to an
[issue](https://github.com/b5635/pst-ee-forever/issues), or ask on [Discord](https://discord.gg/AgRUs6wwVM).
