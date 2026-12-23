# Bonded Steeds - a horse stable for Skyrim

Source code of **Bonded Steeds**, a horse system for Skyrim SE 1.5.97 and AE 1.6.x (one DLL for both):
a stable for all your horses, levels and skill points per horse, saddlebags, the Call Horse power,
trampling enemies, quick mount / dismount, harvesting and talking from the saddle and horse health / stamina bars.

Bonded Steeds replaces Convenient Horses. It only manages the player's own stable horses: horses of followers
and other NPCs are never offered, taken in or changed (`BelongsToOther` in `src/stable.cpp`), and it does not
interact with follower frameworks.

Current version: **1.0.0**

Copyright (C) 2026 LencevioX. Released under the GNU General Public License v3.0 (see `LICENSE`).
The SKSE plugin is built with [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG) (GPL-3.0).

## Contents

| Folder | What |
|---|---|
| `src/` | SKSE plugin `BondedSteeds.dll` (C++23, xmake, CommonLibSSE-NG) |
| `papyrus/` | Papyrus sources (`BondedSteeds.psc`, `BS_Actions.psc`, `BS_CallEffect.psc`) |
| `view/BondedSteeds/` | UI pages (stable menu `menu.html`, horse bars `hud.html`), shown by Prisma UI or Magelight UI (`src/uihost.cpp`) |
| `tools/esp/` | Python builder for `BondedSteeds.esp` (`bs_build.py`, uses `esplib.py`), the small patch scripts used during development and `make_whistle.py`, which synthesises the call whistle |
| `assets/` | The call whistle sound (`BS_Whistle.wav`, made with `make_whistle.py`, no third-party audio) |

`src/PrismaUI_API.h` is the API header published by Prisma UI for use in other mods.
`src/MagelightUI_API.h` is the API header of Magelight UI by Severause (MIT, see `src/MagelightUI_API.LICENSE.txt`).
`src/SKSEMenuFramework.h` is the API header of SKSE Menu Framework (GPL-3.0).

## Building the SKSE plugin

Requirements: Visual Studio 2022 Build Tools (C++), [xmake](https://xmake.io) 3.0.1 or newer and a copy of
CommonLibSSE-NG with its xmake build files.

```
git clone https://github.com/alandtse/CommonLibSSE-NG lib/commonlibsse-ng
xmake f -m release --skyrim_se=y --skyrim_ae=y --skyrim_vr=n
xmake build BondedSteeds
```

Or set `COMMONLIBSSE_NG` to the folder of your own CommonLibSSE-NG copy. The DLL targets SE and AE
(`runtime = 'se_ae'`, Address Library, no fixed offsets). Enable both `skyrim_se` and `skyrim_ae`:
with only one of them the DLL looks for just that game's Address Library file (1.0.0 shipped SE-only
by mistake and failed on AE with "failed to open address library").

## Building the plugin file

```
set SKYRIM_DATA=<your Skyrim Special Edition\Data folder>
python tools/esp/bs_build.py BondedSteeds.esp
```

It reads a few vanilla records from `Skyrim.esm` and writes an ESL-flagged `BondedSteeds.esp` (header 1.70,
master Skyrim.esm only, new records only). The Papyrus scripts are compiled with the Creation Kit's
Papyrus compiler against the vanilla and SKSE script sources.

## Mod page

Download, requirements and installation: see the Nexus Mods page of Bonded Steeds.

## Skyrim 1.7 beta build

`tools/build17.ps1` builds the same sources for Skyrim 1.7 against alandtse's CommonLibSSE-NG 22.x
(`COMMONLIB17_PATH`), in `build17/`. The differences are behind `BS_BUILD17` (see `src/pch.h` and the
Activate hook in `src/saddle.cpp`).
