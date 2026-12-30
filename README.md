# Farm Logger

A [GWToolbox++](https://github.com/gwdevhub/GWToolboxpp) plugin for Guild Wars that records every item and
gold drop while you farm an explorable area: what dropped, from which foe or chest, and for whom.

It only reads what the game client already shows you and writes files on your own PC.
It never plays for you, sends anything online, or changes the game.

- [Installing](#installing)
  - [Checking the DLL](#checking-the-dll)
- [How it works](#how-it-works)
  - [Farm page](#farm-page)
  - [Map and exit names](#map-and-exit-names)
- [Files it writes](#files-it-writes)
- [Compiling it yourself](#compiling-it-yourself)
- [Changelog](CHANGELOG.md)

---

## Installing

Needs **GWToolbox++ 8.35 or newer** (for an older Toolbox, use release 1.0.0).

1. If an older version is loaded in Toolbox, unload it first (Toolbox > Settings > Plugins).
2. Download `FarmLogger.dll` from the latest release on the
   [Releases page](https://github.com/dreeemoora/FarmLogger/releases/latest) and copy it into your
   Toolbox plugins folder:
   `Documents\GWToolboxpp\<your Toolbox profile>\plugins\`
3. In game, open Toolbox > Settings > Plugins and load it (or restart Toolbox).
4. Open the **Farm Logger** window from the Toolbox main window.

### Checking the DLL

The DLL is never built on a personal PC: GitHub builds it from the source in this repository with the
public [build script](.github/workflows/build.yml), and publishes it with the build log.
You can check this in two ways:

- **It was built by GitHub from this source:** each release carries a build attestation signed by GitHub.
  With the [GitHub CLI](https://cli.github.com/) installed, run in the folder holding the DLL:
  ```
  gh attestation verify FarmLogger.dll -R dreeemoora/FarmLogger
  ```
  It shows the exact commit and build run that produced your file. Any other file fails the check.
- **Your download is intact:** compare its SHA-256 with the one in the release notes (also in
  `FarmLogger.dll.sha256`). In PowerShell:
  ```
  Get-FileHash FarmLogger.dll -Algorithm SHA256
  ```

Or compile it yourself, see [Compiling it yourself](#compiling-it-yourself).

---

## How it works

- **"Logging active" starts unticked every time you launch the game**, on purpose.
  Nothing is written while it is off, and nothing is written in towns or outposts.
- If you multibox, tick it on **one** account only, or every drop is written once per account.
- **One row per drop:** an item or a gold pile that appears on the ground.
  - The drop: name, quantity, value, rarity, who it is assigned to (a player, or `free`), and whether it
    came from a **foe** or a **chest**.
  - The foe that dropped it: name, level, professions, boss or not, position and who killed it.
  - The item: id, model, type (Axe, Wand, Staff…), profession, requirement, damage, damage type,
    identified, stackable, inscribable, dye and raw mods.
  - Every row also has the date, time, map, NM/HM, party size (players, heroes, henchmen) and whether
    Favor of the Gods was active.
- Kills on their own are not written: they are only used to describe the foe a drop came from.
- **"Include drops assigned to others"** (on by default, saved): also log drops that belong to other
  party members. Untick it to log only your own drops and free ones.
- The window shows a live list of the latest drops and session totals: time, kills, bosses, drops (for
  you, from a foe, from a chest), gold, and drops per rarity. "Reset session" starts the totals again.
- If the CSV is open in Excel when the plugin wants to write, the lines are kept and written as soon as
  Excel closes it (a line in the window tells you). If it is still open when the plugin is unloaded, the
  lines go to a side file instead of being lost.

### Farm page

Pick a map log in the window and press **Make farm page**. The plugin writes `<map name>.html` next to the
CSV and opens it in your browser. Press it again after more farming to include the new drops. The page shows:

- **Filters**: date range, Favor of the Gods, and normal/hard mode when you have both.
- **Overview**: runs, time farmed, gold coins, all items, purples and golds, with rates per hour and per run.
  A run is one visit to the map, from the moment you enter it to its last drop (`run_id` in the CSV); time in
  towns between runs is not counted.
- **From foes** and **From chests**, kept apart: items per rarity with their share and rate per hour, a
  table of foes (items and blue / purple / gold rates per foe), Favor of the Gods compared with and without
  (with how likely the difference is to be chance), the gold items, and the item types.
- **Other loot** (trophies, materials, keys…), **By run**, **By day**, and **Who got the drops**.
- **A map** of where foes died and dropped something, golds highlighted, drawn on the real map of the area
  once its shape is saved (see below). A checkbox turns the map off to see only the dots.

![Top of the farm page: filters and overview with runs, time farmed, gold coins and items](images/header.png)

![From foes: items per rarity, drop rates per foe, and Favor of the Gods compared](images/screen1.png)

![From chests: items per rarity and Favor of the Gods compared](images/screen2.png)

![The sections that open with a click: other loot, by run, by day, who got the drops](images/screen3.png)

![Map of The Undercity with a dot where each foe dropped its loot, and the named exits](images/drawnmap.png)

### Map and exit names

- **Export map shape** saves the walkable ground and the portals of the map you are on. It is also done
  automatically the first time you log on a map.
- Each portal gets a name guessed from the world map. When you walk through a portal with the plugin
  loaded, the name of the map you arrive in replaces the guess.
- **Exit names** lists every portal of the chosen map, even those without a name: type the right name and
  press Enter. Names you type are kept and never replaced. Then make the farm page again.

### Notes

- Favor of the Gods: while logging is on, the plugin types `/favor` in chat about once a minute to know
  whether favor is active, unless Toolbox's own Favor tracker already did it recently.
- Only drops your game client sees are logged: those within compass range of the logging account.

---

## Files it writes

Everything goes to `Documents\GWToolboxpp\<your Toolbox profile>\plugins\FarmLogger\`
("Open log folder" opens it):

| File | Content |
|---|---|
| `<map name>.csv` | One row per drop on that map. Starts with a `sep=` line so Excel splits the columns whatever your Windows language. |
| `<map name>_old_<date>.csv` | A CSV started by a version with other columns, moved aside so layouts never mix. |
| `<map name>_unsaved_<date>.csv` | Lines that could not be written because the CSV was still open when the plugin was unloaded. |
| `<map name>.html` | The farm page. |
| `maps\<map name>.json` | Map outline and portals. |
| `maps\exits.csv` | Learned, guessed and typed exit names. Several game clients can share it safely: each locks it while it makes a change. |

---

## Compiling it yourself

The plugin is built inside a GWToolbox++ source checkout and uses the GWCA library that comes with it.

**Requirements** (the same as GWToolbox++ itself, see its README)
- Python 3.9+ and [Node.js](https://nodejs.org/) (Toolbox builds its launcher page with it).
- CMake 3.29+ and Ninja: `bootstrap.bat` installs them with winget when they are missing.
- Git.

**Steps** (in PowerShell)

1. Get GWToolbox++:
   ```
   git clone https://github.com/gwdevhub/GWToolboxpp.git
   cd GWToolboxpp
   ```
2. Copy the `FarmLogger` folder of this repository to `GWToolboxpp\plugins\FarmLogger\`.
3. Open `GWToolboxpp\cmake\gwtoolboxdll_plugins.cmake` and add this line at the end, after the
   `add_tb_plugin(ExamplePlugin)` block:
   ```cmake
   add_tb_plugin(FarmLogger)
   ```
4. Install the compiler (llvm-mingw, into the checkout) and configure, then build only the plugin:
   ```
   .\bootstrap.bat
   cmake --build build\Windows\relwithdebinfo --target FarmLogger
   ```
   If the configure stops with an error in `cmake/launcherpage.cmake`, change `NAMES npm npm.cmd` to
   `NAMES npm.cmd npm` in that file and run `bootstrap.bat` again.
5. The DLL is in `bin\RelWithDebInfo\FarmLogger.dll`. Install it as described in
   [Installing](#installing).

**Source files**

| File | Content |
|---|---|
| `FarmLogger.h` / `.cpp` | The plugin: recording, CSV files, map shape and exits, the Toolbox window. |
| `FarmPageTemplate.h` | The farm page (HTML, CSS, JavaScript), stored as raw string chunks under 16 KB each. The plugin fills in the data and writes the `.html` file. |

The release DLLs are built against GWToolbox++ commit
[`860d11c`](https://github.com/gwdevhub/GWToolboxpp/commit/860d11c611a9c5ff19a2c29b35d251bef682aaf5)
(release 8.35, 29 December 2026); [`.github/workflows/build.yml`](.github/workflows/build.yml) does exactly
the steps above on a GitHub machine. If a newer Toolbox changes the plugin interface or GWCA, the plugin
may need small changes to compile.
