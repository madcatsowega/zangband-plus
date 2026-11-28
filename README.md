# ZAngband+ *(Beta)*

> **Status: Active Beta / Work in Progress.** ZAngband+ is very playable on the RS-97 Plus, but still under active playtesting and polish — expect occasional UI/tileset quirks while bugs are worked out.
>
> **Requirements:** Uses **SDL2** (`libSDL2`, `libSDL2_ttf`, `libSDL2_image`) with the `retrofw` video driver and Vivante GC200 2D GPU renderer. Requires **[RetroFW 2.3+](https://github.com/madcatsowega/retrofw-2.3-plus)** (`madcatsowega/retrofw-2.3-plus`) to run.

**ZAngband+** is a modern **SDL2 + Vivante GC200 hardware-accelerated** handheld port of **ZAngband 2.7.6** for the **RS-97 Plus** (Ingenic JZ4760B, `320×480` IPS panel) running **[RetroFW 2.3+](https://github.com/madcatsowega/retrofw-2.3-plus)**.

Built from the ground up for D-pad and handheld buttons — with 3D isometric terrain, David Gervais `32×32` sprites, real-time GC200 radial torchlight & combat VFX, Caves of Qud-style 8-way movement, a context-aware Smart `A` button, and native graphical menus so you almost never have to touch an on-screen keyboard.

---

## Key Features

### Graphics & Vivante GC200 Acceleration
- **Zero-Blip Double Buffering**: Hardware GC200 rendering with `SDL_RENDERER_PRESENTVSYNC` atomic `/dev/fb0` page flips.
- **5 Switchable View Modes** (`Start → View`):
  - **Isometric (Color)** — 3D joined 16-neighbor walls, 4 masonry variants, automatic player cut-away walls, and town shopfronts (`iso-colour`)
  - **Isometric (Parchment)** (`iso-ink`)
  - **Isometric (Blue Map)** (`iso-blue`)
  - **Gervais 2001 (32×32)** — Top-down classic tileset
  - **Classic ASCII** — Crisp `80×24`+ terminal mode
- **3 Tile Zoom Levels**: `Close`, `Medium`, and `Wide`.
- **Smooth Radial Torchlight & Dungeon Atmosphere**: Real-time GC200 hardware color modulation radiating warm amber torchlight around the player (`cur_lite`), contrasting against cool moonlit rooms and deep indigo-slate fog-of-war.
- **Tactical Visual Polish**: Grounded 2-layer sprite drop shadows, **Unique boss gold floor halos**, monster status pips (`z` sleeping, `!` fleeing, `?` confused, `*` stunned, invulnerability shield), hit-flash tints, rising floating combat numbers (`-N`, `+N`, `KILL!`), brief crimson damage vignette, and 3-layer glowing GC200 elemental spell orbs & bolt streaks.

### Native Handheld Graphical UI (No Letter-Hunting)
- **Graphical Inventory & Equipment (`Y`)**: Floating `[Backpack]` / `[Equipment]` tabs over the live dungeon with real David Gervais sprites, item-specific action pickers (`Wield`, `Quaff`, `Read`, `Eat`, `Refuel`, `Aim`, `Zap`, `Cast`, `Drop`, `Throw`, `Destroy`), and spoiler-safe (`object_known_p`) item inspection cards (`X`).
- **Graphical Town Shops & Home**: Auto-opens inside any shop or your Home with `[Buy / Home Stock]` and `[Sell / Stash]` tabs, live gold counter, shopkeeper prices, `A` buy/sell/confirm, `X` item card, and `B` exit.
- **Graphical Spellbook & 1-Tap Quick-Cast (`Select → Spellbook`)**: `[Cast]` / `[Study (+N)]` tabs with spellbook sprites, Mana cost, Fail %, and effect info, plus 1-tap `Quick-Cast Last`.
- **Graphical Floor Loot Card**: Standing on 2+ floor items triggers `A:Loot (N)` with sprite list (`A:Get`, `Y:Get All`, `X:Info`).
- **Graphical Title & Multi-Character Save Manager**: Clean fantasy title screen with the Ancient Red Dragon crest — browse all your saved heroes, switch between multiple characters, create a **`+ New Character`** (with built-in name entry & random fantasy name generator), or delete retired saves (`X`).
- **Visual `Hold Y` 4-Slot Quick-Action Wheel**: Hold `Y` to pop up a live 4-way compass overlay over the dungeon showing your 4 pinned spells/items (`Up` / `Right` / `Down` / `Left`) with Gervais sprites & remaining qty/MP; tap a direction to fire immediately, or release `Y` cleanly to open Inventory. Bind any item (Inventory → `Bind Y-Wheel`) or spell (Spellbook → `Y`), persisted automatically.
- **2-Tab Graphical Character Sheet (`Overview` & `Resists & Skills`)**: Full portrait, race/class/realms, stats (yellow if drained), HP/SP/XP & next-level XP, equipped weapon, melee/ranged stats, active timed buffs, plus a complete 18-entry Resistance/Immunity grid and rated Core Skills (`Left`/`Right` tabs).
- **Graphical Monster Lore Card & Message Log**: Press `Y` while looking at a monster (or `Select → Monster Lore`) for a graphical bestiary card (sprite, HP/AC, speed comparison, melee blows, resistances/breaths, kill count), and `Select → Message Log` for a color-coded scrollable combat log.
- **Overhead Tactical Map (w/ Tap-to-Travel) & Stairs Transition**: Full-screen pannable tactical map (`D-pad` pan, `A` BFS auto-travel to crosshair, `X` re-center), and seamless level-transition cards with zero ASCII flashing.

### Controls & Quality of Life
- **BFS Auto-Explore (`Hold R + A`) & Map Auto-Travel**: Modern DCSS / Caves of Qud-style auto-exploration that steps toward unexplored fog, loot, and closed doors — halting immediately on any visible monster, HP loss, status hazard, prompt, or button press.
- **Caves of Qud-Style 8-Way Movement**:
  - **Hold `L` + D-pad** → 45° diagonal movement (`Up`=NW, `Right`=NE, `Down`=SE, `Left`=SW) with `[DIAG]` HUD badge (simultaneous D-pad chording also works).
  - **Hold `R` + D-pad** → Auto-run / sprint (`[RUN]` HUD badge); **Hold `R` + `A`** → Auto-Explore.
  - **Tap `L`** → On-Screen Keyboard; **Tap `R`** → Paged All-Commands menu.
- **Smart Context `A` Button** (with live HUD pill): Automatically adapts to your tile and neighbors — **Go Down/Up Stairs → Pick Up / Floor Loot → Attack Adjacent Monster → Open Closed Door → Disarm Trap → Enter Shop → Quick-Cast at Target → Search**, plus `A=Yes` / `B=No` on `[y/n]` & `[y/n/k]` prompts and `A=More` on `-more-`.
- **Survival Alerts & Toggleable Retro SFX**: Low-HP pulsing crimson border (`<30%`), Low-Torch `Lite!` HUD warning (`<500` turns), and toggleable procedural SDL2 sound effects (`Start → Sound SFX: On/Off`).
- **External SD Persistence**: Saves, preferences (`rf_tk_display.cfg`), Quick-Wheel bindings, bones, and high scores are stored cleanly in `/media/RETROFW/.zangband`.

---

## Handheld Controls

| Button | Action |
|---|---|
| **D-pad** | Move / bump-attack (chord 2 directions for diagonal) |
| **Hold `L` + D-pad** / **Tap `L`** | 45° diagonal move (`[DIAG]`) / On-Screen Keyboard |
| **Hold `R` + D-pad** / **Tap `R`** | Auto-run (`[RUN]`) / All Commands (paged) |
| **`A`** | **Smart Action** (stairs, pickup/loot, attack, door, trap, shop, search) / Confirm / Yes |
| **`B`** | Cancel / Escape / No |
| **`Y`** | **Graphical Inventory & Equipment** (`Left`/`Right` tabs, `A` actions, `X` inspect) |
| **`X`** | Look / Examine (`l`) — or Item Inspect inside menus |
| **`Select`** | Quick Actions (Inventory, Spellbook, Quick-Cast, Character Sheet, Overhead Map, Rest) |
| **`Start`** | System Menu (View Mode, Zoom, Minimap, Iso D-Pad, Font, Options, Save & Quit) |

---

## Building for RetroFW 2.3+

Requires the **RetroFW 2.3+ MIPS cross-toolchain** (`mipsel-RetroFW-linux-uclibc-gcc` + SDL2 sysroot from [retrofw-2.3-plus](https://github.com/madcatsowega/retrofw-2.3-plus)).

```bash
# Load RetroFW 2.3+ SDK environment
source /home/sean/retrofw-dev/env.sh

# Compile zangband with SDL2 frontend
make zangband

# Stage OPK directory (gzip compression required for RetroFW SquashFS kernel)
cp zangband dist/opk-root/zangband.bin
mipsel-linux-strip -s dist/opk-root/zangband.bin
cp -a lib dist/opk-root/
# Copy SDL2 runtime libs if bundling into dist/opk-root/libs/
mksquashfs dist/opk-root dist/zangband.opk -comp gzip -all-root -noappend -no-exports -no-xattrs
```

Copy `dist/zangband.opk` to `/media/RETROFW/game/zangband.opk` on your RS-97 Plus.

---

## Credits, References & Licenses

- **ZAngband 2.7.6** — Based on Moria (Robert Alan Koeneke), Umoria (James E. Wilson), Angband (Ben Harrison), and ZAngband (Topi Ylinen, Robert Ruehlmann, the ZAngband DevTeam, and JJ Mifsud). Distributed under the Angband/ZAngband Licence (see [`readme`](readme) and [`lib/help/`](lib/help/)).
- **Isometric Tileset** (`lib/xtra/tiles/iso/iso-colour.png`, `iso-ink.png`, `iso-blue.png`, `iso.txt`) — Derived from **ZAngbandTK** ([`z88kat/ZangbandTK`](https://github.com/z88kat/ZangbandTK)) / Tim Baker's AngbandTk isometric tileset (Angband Licence).
- **32×32 Sprite Tileset** (`lib/xtra/tiles/gervais-2001/32x32.png` and `*.prf`) — Artwork by **David E. Gervais**, licensed under **CC BY 3.0** ([Creative Commons Attribution 3.0](https://creativecommons.org/licenses/by/3.0/)), sourced from [`z88kat/ZangbandTK`](https://github.com/z88kat/ZangbandTK) / Angband.
- **HUD Pixel Font** (`lib/xtra/font/topaz8.ttf`) — Amiga Topaz 8 bitmap-style font.
- **RetroFW 2.3+ Platform, SDL2 & Vivante GC200 Drivers** — [madcatsowega/retrofw-2.3-plus](https://github.com/madcatsowega/retrofw-2.3-plus).
