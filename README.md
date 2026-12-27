<h1 align="center">Excite PC</h1>

<p align="center">Native PC ports of the Wii racers Excite Truck (2006) and Excitebots: Trick Racing (2009), recompiled from the original discs, with HD, widescreen, 60 fps, longer draw distance, Xbox controls, achievements and more.<br>Made by Vibe Slop Studios.</p>

<p align="center">
  <a href="https://github.com/thebradshaw/excite-truck-pc/releases/latest/download/ExcitePC-Setup.zip"><img alt="Download for Windows" src="https://img.shields.io/badge/Download-Windows%20(x64)-e8562a?style=for-the-badge&logo=windows&logoColor=white" height="44"></a>
  &nbsp;
  <a href="#building"><img alt="Build for Linux (experimental)" src="https://img.shields.io/badge/Build-Linux%20(experimental)-555555?style=for-the-badge&logo=linux&logoColor=white" height="44"></a>
</p>
<p align="center"><a href="https://quiverlauncher.com/apps/excite-truck-excite-pc"><img alt="Excite PC is available on Quiver Launcher" src="docs/quiver-launcher.png" height="56"></a></p>
<p align="center"><a href="https://github.com/thebradshaw/excite-truck-pc/releases/latest"><img alt="Latest release" src="https://img.shields.io/badge/latest%20release-1.0.2-e8562a?style=flat-square"></a></p>

<p align="center"><img alt="Excitebots: Trick Racing in widescreen, flying through the desert at 60 fps" src="docs/screenshots/excitebots-desert.jpg" width="820"></p>

**To play:** download, unzip and run `ExciteSetup.exe`. It installs the **Excite PC** launcher, which shows both games side by side. Click a game's logo, choose your disc image, and the launcher builds that game on your PC with a progress bar. Then click the logo again to play. You only need the discs for the games you want to play.

**You need your own discs.** No game code, graphics, sound or music is in this repository or its downloads. Each game is translated to C++ and compiled on your own PC from your own copy of the US disc (`.wbfs`, `.iso`, `.rvz`, or a `.zip` holding one):

| Game | Disc ID | `main.dol` SHA-256 |
|---|---|---|
| Excite Truck (USA) | `REXE01`, revision 0 | `573b5dcf48ebe0e2fba11c5bbcd88cb149696924fea7ed0f98c78986671e76b6` |
| Excitebots: Trick Racing (USA) | `RX3E01` | `14ed09f70c8f9fcd5c027bb9e423ba2deade3c15bbd7d4376b2f63fe99c80c1e` |

A fan project, not affiliated with or endorsed by Nintendo or Monster Games. Excite Truck and Excitebots are trademarks of their owners.

The Windows download above is always the newest release (currently 1.0); all releases are on the [Releases page](https://github.com/thebradshaw/excite-truck-pc/releases). Linux has no ready-made download yet: build it from source (see [Building](#building)), which is new and less tested.

Windows may warn that the setup is unrecognised (it isn't signed): click More info, then Run anyway. The first build of each game takes a while (mostly compiling, about 20 to 60 minutes); after that the game starts straight away.

| | |
|---|---|
| ![The Excite PC launcher: Excite Truck and Excitebots, side by side](docs/screenshots/launcher.png) | ![The launcher's settings page for Excite Truck](docs/screenshots/launcher-settings.png) |
| The launcher: pick a game | Each game's settings, controls, music and achievements |

![Excitebots: Trick Racing in widescreen, in the lead on the last lap](docs/screenshots/excitebots-ladybug-lead.jpg)

| | |
|---|---|
| ![Excite Truck in Scotland](docs/screenshots/excite-truck-scotland.jpg) | ![Excite Truck in the air, collecting stars](docs/screenshots/excite-truck-air.jpg) |
| Excite Truck, Scotland | Excite Truck, in the air |
| ![Excite Truck, a boost after a crash](docs/screenshots/excite-truck-boost.jpg) | ![Excitebots on turbo](docs/screenshots/excitebots-ladybug-turbo.jpg) |
| Excite Truck, crash boost | Excitebots, turbo |

<p align="center"><a href="https://buymeacoffee.com/chrisbradshaw"><img alt="Buy me a coffee" src="docs/coffee.svg" width="400"></a></p>

## Features

- **Native, not emulated.** Each game's PowerPC code is translated to C++ ahead of time with [WiiCompiled](https://github.com/patchzyy/Wiicompiled) and built into a normal PC program.
- **HD and widescreen** at your monitor's resolution (borderless full screen by default), plus resolution, aspect ratio and window mode settings.
- **60 fps**, including Excitebots, which raced at 30 on the Wii. 120 and 180 fps frame interpolation are there too, marked experimental (they need a fast PC and a fast screen).
- **No shader stutter.** Every shader is compiled on the start-up screen, so races don't hitch.
- **Longer draw distance** (Excite Truck: 1.5x, 2x or 3x), anti-aliasing and sharper textures.
- **Xbox controller layout** with Xbox button pictures on screen: RT drive, X brake, A turbo, left stick to steer and tilt in the air.
- **Original Wii controls (beta):** play with real Wii Remotes paired over Bluetooth, with the games' own prompts and motion controls. Still being tested.
- **Your own music** in Excite Truck: drop MP3s in a folder and they play in races, as the SD card did on the Wii.
- **Achievements** kept on your PC (18 in Excite Truck, 23 in Excitebots), with pop-ups and a list in the launcher.
- **Texture packs** in Dolphin's format.
- **One launcher for both games** that sets each game up from your disc, keeps settings and saves, and works with a mouse, the keyboard or a controller.

## Status

Both games are playable on Windows 10 and 11: menus, races, stunts, saves and achievements. Linux builds from source and is less tested.

Network Play (online co-op) is not in this build: it needs more work and is left out for now. Its code stays in `netplay/` and can be built in for testing (see [Building](#building)).

## Controls

Xbox-style controller, in a race:

| Action | Button |
|---|---|
| Drive | RT or RB |
| Brake | X, LT or LB |
| Turbo | A |
| Steer, and tilt in the air | Left stick |
| Reset after a crash | A |
| Pause | Start (Menu) |

In menus: A selects, B goes back, and the left stick or D-pad moves. Air control is inverted by default (push up to dip the nose); turn that off in the launcher's Controls page or the F10 bar.

Excitebots extras: bars use A only (mash A on swinging bars, a timed A on yellow bars), and running legs are the left stick pushed from side to side. The on-screen hints show these.

### Original Wii controls (beta)

In the launcher, open a game's **Controls** page and set **Play With** to **Wii Remote (beta)**. The page walks you through pairing (select **Pair a Wii Remote**, then press the red SYNC button by the batteries) and has a button test. The game then plays as it did on the Wii: its own prompts, tilt steering, shakes, rumble and the remote's speaker. This mode is still being tested, so pairing and motion controls may not work on every PC or Bluetooth adapter yet. Xbox Controller stays the default.

## Playing

- **Excite PC** (the desktop shortcut) opens on the game list. A game that isn't set up yet asks for its disc image (click its logo, or drop the file on its half of the window), then builds with a progress bar. One game builds at a time; stopping and starting again picks up where it stopped.
- A game that is set up opens its own menu: **Start Game**, **Achievements**, **Controls**, **Settings**, **Music** (Excite Truck), **Mods** and **All Games**. A help box explains whatever is under the cursor. **Set Up Again** rebuilds a game after an update and keeps its settings and saves.
- Settings are saved in each game's `UserData/Config.toml`, so the F10 bar in the game shows the same values.
- Games are installed to `%LOCALAPPDATA%\Programs\ExciteTruck` and `%LOCALAPPDATA%\Programs\Excitebots`; the launcher is in `%LOCALAPPDATA%\Programs\ExcitePC`.

| Key | Function |
|---|---|
| F10 | Settings bar in the game: graphics, controllers, achievements |
| Alt+Enter | Window or full screen |

**Your own music (Excite Truck):** drop MP3s into `ExciteTruck/UserData/Music`, or choose another folder on the launcher's Music page. Subfolders are fine, up to 100 songs. In the game, set Options > Race Music to All Random.

**Achievements** are kept in each game's `UserData/achievements/` (no account needed).

## Building

You need your own disc images (see above). The scripts check the disc, fetch the pinned WiiCompiled sources, apply this repo's patches (`patches/`), translate the game's code to C++, compile it and put the game in its own folder. Nothing from the disc ends up in this repo.

**Windows, from a checkout** (needs [Git for Windows](https://git-scm.com/download/win); the compiler, CMake, Ninja, .NET and libraries are downloaded with pinned checksums):

```powershell
git clone https://github.com/thebradshaw/excite-truck-pc.git
cd excite-truck-pc
powershell -ExecutionPolicy Bypass -File scripts\build-windows.ps1 "D:\Games\Excite Truck (USA).wbfs"
powershell -ExecutionPolicy Bypass -File scripts\excitebots\build-windows.ps1 "D:\Games\Excitebots (USA).wbfs"
```

**Linux, experimental** (Debian/Ubuntu: `sudo apt install git cmake ninja-build clang python3 curl dotnet-sdk-8.0`):

```sh
scripts/build-launcher.sh     # the launcher, in ExcitePC/; it can run the game builds for you
scripts/build-linux.sh "/path/to/Excite Truck (USA).wbfs"
scripts/excitebots/build-linux.sh "/path/to/Excitebots (USA).wbfs"
./ExcitePC/ExcitePC
```

**The Windows setup** (`ExciteSetup.exe`) is built on Linux with `scripts/make-setup.sh` (needs mingw-w64 and the .NET SDK).

**Network Play** (not finished) is left out unless asked for: `EXCITE_NETWORK_PLAY=1` for the Linux scripts and `make-setup.sh`, `-NetworkPlay` for the Windows scripts, and `-DEXCITE_NETWORK_PLAY=ON` for the launcher.

## Layout

| Path | Contents |
|---|---|
| `launcher/` | The Excite PC launcher (SDL3 + Dear ImGui, Barlow fonts under the SIL Open Font License) |
| `patches/` | Changes to WiiCompiled's runtime for Excite Truck (`0001` to `0005`) and Excitebots (`excitebots/`) |
| `projects/` | Translator manifests and function maps for each disc |
| `scripts/` | Build scripts for each game, the launcher and the Windows setup |
| `setup/` | The Windows setup program |
| `assets/` | Shader lists and the Xbox button prompt packs (drawn for this project) |
| `tools/` | Python helpers for reading each game's `main.dol` and building its address map |
| `netplay/` | Network Play (online co-op), not in the current build |
| `docs/` | Porting notes ([Excite Truck](docs/porting-notes.md), [Excitebots](docs/excitebots-notes.md)) |
| `third_party/wiicompiled` | The [WiiCompiled](https://github.com/patchzyy/Wiicompiled) recompiler and runtime (GPLv3), pinned |

## License

Excite PC's own code, tools and notes are free software under the [GNU General Public License, version 3](LICENSE), matching WiiCompiled.

Not covered by the GPL:

- **The games themselves.** Excite Truck and Excitebots: Trick Racing, their code, graphics, music, sound, text and names belong to their owners. None of them are in this repository or its downloads, and nothing here grants any rights to them. You need your own discs. The launcher reads the game logos from your own disc once a game is set up.
- **Screenshots of the games** in `docs/screenshots/`, included only to identify the games. They stay the property of their owners.
- **Bundled third-party code**, which keeps its own licence: WiiCompiled (GPLv3), SDL3 (zlib), Dear ImGui (MIT), toml11 (MIT) and the Barlow fonts (SIL Open Font License).
