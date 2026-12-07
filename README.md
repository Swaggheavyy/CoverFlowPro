# Cover Flow Pro

**Your PS1, PS2 and PS3 games on a 3D shelf of real covers and cases, right on your PS3.**

### [⬇ Download Cover Flow Pro](../../releases/latest) &nbsp;·&nbsp; [☕ Support me on Ko-fi](https://ko-fi.com/swaggheavyy) &nbsp;·&nbsp; [💬 Join the Discord](https://discord.gg/55SW5jUHv7)

Cover Flow Pro will always be free. If you enjoy it, feel free to support me on
[Ko-fi](https://ko-fi.com/swaggheavyy). Made by **SwaggHeavyy**.
Got a PSP too? Try [Cover Flow PSP](https://github.com/Swaggheavyy/CoverFlowPSP).
Show off your setup, share ideas or get help in the
[Swagg Hub Discord](https://discord.gg/55SW5jUHv7).

![Cover Flow Pro on a PS3](docs/screenshot.jpg)

## What it does

- **All your games in one place:** PS1, PS2 and PS3 games (ISOs, game folders and
  installed PKGs), each console on its own tab, or all of them together in one flow.
- **Real covers and real cases:** PS3 and PS2 cases, PS1 jewel cases, each at its real
  size, with the game's printed spine. Your webMAN / multiMAN cover packs work as they
  are, and **Download Missing Covers** fetches the rest.
- **Pick a game, press ✕, play:** Cover Flow Pro hands the game to webMAN MOD, with
  Auto-Play, emulator, offline mode and PS2 config settings for each game. No webMAN?
  PS3 ISOs still start: Cover Flow Pro mounts them itself, through HEN's own disc-image
  support, and the game waits in the XMB's disc slot.
- **Make it yours:** Tilted, Carousel and three more ways to stand the cases; seven
  animated backgrounds, eight theme wallpapers or your own pictures; twelve UI colours;
  case lighting and reflections; the Y2K and Frutiger Aero themes.
- **Sound and music:** the XMB's own sounds or seven other sound styles (Alien, Imperial,
  Code, Aero, Matrix, Y2K, Millennium), six built-in ambient music stations, and your own
  MP3s.
- **Every setting explained:** stay on a setting for a few seconds and a tooltip says
  what it does.
- **PKGi built in:** the PKGi tab finds whichever PKGi you have installed (the original,
  the RUS MOD or another fork) and opens it.
- **Built for big libraries:** only the covers near you are loaded, so 1,000 games
  scroll as smoothly as 10.
- **60 fps on a real PS3:** even All in One Flow with wall-to-wall Tilted shelves on the
  animated Stage background.

![Screenshots from a PS3](docs/gallery.jpg)

## What you need

- A PS3 with **CFW or HEN** (HEN enabled before you install or start it).
- **webMAN MOD**, installed and running, is recommended: Cover Flow Pro uses its tools
  when it's there. Without it, PS3 ISOs on the internal drive or a USB drive still
  start (Cover Flow Pro mounts them and you press ✕ on the disc in the XMB); PS1
  images, game folders, NTFS drives, PSN games and Classics need webMAN for now.

## Install

1. Download **`coverflowpro.pkg`** from [Releases](../../releases/latest).
2. Copy it to the root of a FAT32 USB stick and plug it into the PS3.
3. On the XMB: **Game → Package Manager → Install Package Files → Standard**, then pick
   `coverflowpro.pkg`. (If it won't install, try `coverflowpro.gnpdrm.pkg`.)
4. **Cover Flow Pro** appears under **Game**.

## Where your games go

Cover Flow Pro looks in the same folders as webMAN MOD:

| Console | Internal drive (`/dev_hdd0/`) | USB drive (FAT32) | NTFS / exFAT drive |
|---|---|---|---|
| PS1 | `PSXISO`, `PSXGAMES` | `PSXISO`, `PSXGAMES` | `PSXISO` (through webMAN) |
| PS2 | `PS2ISO` | | |
| PS3 | `PS3ISO`, `GAMES`, `GAMEZ` | `PS3ISO`, `GAMES`, `GAMEZ` | `PS3ISO` (through webMAN) |

Installed PKG games (PS3 games, PS1 Classics and PS2 Classics) are listed by themselves.

## Controls

| Button | |
|---|---|
| ← → | Previous / next game |
| L1 / R1 | Previous / next tab |
| L2 / R2 | Jump through the alphabet |
| ✕ | Start the game |
| ■ | Game Settings for this game |
| ▲ | Settings |
| START | Search your games |
| SELECT | Next song |
| ◯ (hold) | Back to the XMB |

## Settings

- **Game Settings (■):** Start Game, About This Game, Favorite, Category, Auto-Play,
  Emulator, Offline Mode, PS2 Config, Hide Game.
- **Settings (▲):** Game Library (one tab per console or All in One Flow, Start Games
  With, Download Missing Covers, Rescan Library…), Flow Settings (Theme, Background, UI
  Color, Game Cases, Case Lighting, Reflections, the cases' style, Sound Style…), System
  and About. Stay on any setting for six seconds for a tooltip on what it does.

## Make it yours

Everything lives in `/dev_hdd0/tmp/coverflowpro/`. Copy files there with webMAN's FTP,
then start Cover Flow Pro again.

| Folder | What goes in it |
|---|---|
| `music/` | your `.mp3` or `.wav` songs |
| `backgrounds/` | `.jpg` / `.png` pictures; each one becomes a background |
| `cases/` | `ps1.png`, `ps2.png`, `ps3.png` to change the cases |
| `tabs/` | `ps1.png`, `ps2.png`, `ps3.png` to change the tab pictures |
| `sounds/` | `move.wav`, `tab.wav`, `open.wav`, `close.wav`, `change.wav`, `confirm.wav` to change the menu sounds |

To give one game a different cover, put a picture next to the game with the same name
(for example `/dev_hdd0/PS2ISO/Gran Turismo 4.jpg`), then run **Rescan Library**.

## What's new in 1.6

- **Themes:** Y2K and Frutiger Aero, each a background, a colour, a sound style and a
  music station that belong together, with eight animated wallpapers.
- **Built-in music:** six ambient stations made as they play, never the same twice.
- **Sound styles:** the XMB's own sounds (read from your console), Alien, Imperial,
  Code and Aero.
- **A new intro:** the name falls into place out of green code rain, with its own
  start-up sound.
- **Cleaner sound:** no crackle, and no static on TVs set to Dolby Digital or DTS.
- **Finer details:** cases shaded the same all round, and tabs and labels that stay
  clear on bright backgrounds.
- **1.6.5:** a smaller package.

## What's new in 1.6.8

- **60 fps, even in the busiest views:** the PS3's processor now builds the next
  picture while its graphics chip draws the current one (they used to take turns).
  All in One Flow with wall-to-wall Tilted shelves on the Stage background went from
  45-48 fps to 60, with the Settings drawer open too.
- **Smooth fast glides in Tilted and Carousel:** gliding with the stick draws the shelf
  once instead of three times.

## What's new in 1.6.7

- **Tooltips for every setting:** stay on one for six seconds and a short description
  slides in at the bottom of the screen.
- **Arrows only where you can go:** a setting's ‹ › arrows show only in the directions
  it can still change.
- **A softer select sound** in every sound style, and **three new sound styles**:
  Matrix (falling green code), Y2K (chrome bubbles and sparkles; the Y2K theme uses it)
  and Millennium (early-2000s console menus).
- **Tilted shelves from wall to wall:** the shelves run to both edges of the screen,
  however many games you have, and they draw faster than before.
- **Starts PS3 ISOs without webMAN:** Game Library > Start Games With: Auto (webMAN when
  it answers, otherwise Cover Flow Pro mounts the game itself), webMAN MOD, or Cover Flow
  Pro.
- **Any PKGi:** the PKGi tab finds whichever PKGi is installed; with several, ✕ asks
  which one.
- **Clean tab edges** on bright backgrounds, and a selected-tab ring that covers the
  border.

## What's next

- Each game's release year in its info line.
- Ideas and bug reports are welcome: [open an issue](../../issues) or post in
  [the Discord](https://discord.gg/55SW5jUHv7).

## If something isn't right

- **"Launching needs webMAN MOD running":** install or start webMAN MOD, or set
  **Settings → Game Library → Start Games With** to Auto (PS3 ISOs then start without it).
- **A game is missing:** check it's in one of the folders above, then run
  **Settings → Game Library → Rescan Library**.
- **A cover is wrong:** put the right picture next to the game with the same name, then
  rescan.
- **Anything else:** the log is at `/dev_hdd0/tmp/coverflowpro/log.txt`
  (`http://<your-ps3-ip>/dev_hdd0/tmp/coverflowpro/log.txt` through webMAN). Please
  include it when you report a problem.

## Building it yourself

- **The PKG:** `ci/build_ps3.sh` (needs the PSL1GHT SDK; it adds Tiny3D and mbedTLS if
  they're missing).
- **Tests on a PC:** `make -f Makefile.host test`.
- **`helper/`:** Cover Flow Pro's own XMB plugin, in progress (it will start PSN games,
  Classics and PKGi without webMAN). Built with the open-source PS3DK toolchain:
  `helper/build_helper.sh`.
- **Screenshots on a PC:** `make -f Makefile.host preview`.

## Credits

Made by **SwaggHeavyy**, with the PSL1GHT SDK, Tiny3D, webMAN MOD, mbedTLS, minimp3 by
lieff and the Inter typeface by Rasmus Andersson (SIL Open Font License 1.1). Covers from
GameTDB, xlenore's cover sets, RPDB and gamecovers.free.fr. Game descriptions from
Wikipedia (CC BY-SA). The DualShock 3 drawing on the Controls page is Anna Debenham's,
from Game Console Browsers (console.maban.co.uk), CC BY-SA 3.0; Cover Flow Pro's version
(the lettering painted out, cropped; `tools/gen_ds3.py`) is CC BY-SA 3.0 too.
Built with Claude by Anthropic.

PS1, PS2, PS3 and PlayStation are trademarks of Sony Interactive Entertainment. Cover
Flow Pro isn't affiliated with or endorsed by Sony.
