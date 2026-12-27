# pc_decomp_csor

**Version `0.1.1-dev`** · Experimental Android ARM64 port of Cryostasis: Sleep of Reason.
The port recompiles the original Windows x86 code ahead of time and runs it on an
Android Win32 compatibility layer. Its native Direct3D 10 renderer draws with
OpenGL ES 3.2. Touch controls, gamepads, keyboard and mouse are supported.

## Compatible game edition

This port is compatible with **Cryostasis: Sleep of Reason, GOG version 2.0.0.13**
(game version 1.02 PhysX, English). The game used to be sold on GOG and has since been
removed from the store, so you need a copy from your own GOG library or a saved
offline installer. Other editions are not supported.

`cryostasis.exe` of the supported edition has the SHA-256
`05020a0c4d0cb46639afba6715ac6bf51b7847fef68950eb85af368f7d66c905`. The hashes of the
libraries used for the build are in [`config/modules.json`](config/modules.json).

## Install and play

1. The port requires an ARM64 device with Android 10 (API 29) or newer and
   OpenGL ES 3.2. The game data takes about 4.7 GB.
2. Install the game on a PC and copy its folder to the device. The default location is
   `/sdcard/Cryostasis/game`; `cryostasis.exe` and `Data/` must be at its root.
   The port reads `cryostasis.exe`, `fmodex.dll`, `fmod_event.dll`, `NxCharacter.dll` and
   `NxCooking.dll` from there; keep the original files. The launcher names any of them that
   is missing. If they differ from the supported version, the game warns you before it
   starts and may not work correctly.
3. Install the APK, open the launcher and select the game folder under **Game data**.
   Grant access to files when prompted. A ZIP of the installed game also works: the
   launcher unpacks it, or plays it in place if its files are stored without compression.
4. Press **Play**. If the GPU cannot read the game's texture format, the launcher offers
   to convert the textures to ASTC or ETC2.

Saves and settings are kept in `/sdcard/Cryostasis/userdata`, apart from the game files. The port puts a `.nomedia` file into `/sdcard/Cryostasis`, so galleries skip its pictures.

| Launcher option | Default | Purpose |
| --- | --- | --- |
| Render scale | 50 % (40 % with 3 GB of memory or less) | Share of the screen resolution; lower is faster |
| 4 GB address space | On with 5 GB of memory or more | Avoids "Can't upload texture" on large levels |
| Performance hints (ADPF) | On | Reports frame times to Android |
| Community fixes | On | "Cryostasis (2008) - Fixes" from PCGamingWiki: corrected level scripts, subtitles, textures and character settings. The game files stay unchanged. Better switched before a new game |
| Text and voice language | English | Other languages need an installed language pack |

On the touch screen, a short tap on the aim button keeps the aim until the next tap; holding
it aims only while held. The in-game touch options can turn this off. The same button turns
into **Use** when the game offers something to use.

PhysX hardware effects, fluids, cloth, antialiasing and motion blur start off. The PhysX
effects can be turned on in the game's own menu.

## Known issues

- **Pixel 10 (PowerVR GPU): starting a new game can reboot the whole phone.** This happened
  at render scales of 75 % and 100 %. The port therefore limits PowerVR devices to 50 %,
  where tests have not reproduced it. The cause is unknown, so a reboot at 50 % cannot be ruled out.
- With the PhysX effects turned on, some particles, such as sparks, are not drawn: geometry
  shaders are not supported yet.
- Gamepad, keyboard and mouse input has been tested with virtual devices only.
- This is a development version. It has been tested on a small number of devices, and the
  whole campaign has not been verified.

## Build in a prepared Windows workspace

A clean checkout does not build the APK by itself: the recompiled C code and the game
files are not in this repository.

Requirements: Python 3.12+, a JDK (`JAVA_HOME`), 7-Zip, Android SDK Platform 37.2 and Build
Tools, and NDK r27c (`27.2.12479018`). Set `ANDROID_SDK_ROOT` if the SDK is not in its
default location. Lifting also needs the Python packages `capstone` and `pefile`.

Fetch the submodules. `reference/dlmalloc` is the guest heap allocator. The lifter, the shader translator and the texture codecs come from the
[BioShock port](https://github.com/phys-winner/pc_decomp_bs1) and its own submodules:

```powershell
git clone https://github.com/phys-winner/pc_decomp_csor.git
cd pc_decomp_csor
git -c core.autocrlf=false submodule update --init
git -C reference/bioshock -c core.autocrlf=false -c core.longpaths=true submodule update --init reference/pcrecomp reference/astcenc reference/etcpak reference/dxvk reference/spirv-cross reference/fsr1
git -C reference/bioshock/reference/dxvk -c core.autocrlf=false submodule update --init include/vulkan include/spirv
```

Provide these local inputs, which Git ignores:

| Input | Source |
| --- | --- |
| `C:\Games\Cryostasis` | The installed GOG 2.0.0.13 game |
| `PhysXCore.dll` 2.7.3, `d3dx10_39.dll` | NVIDIA PhysX System Software and the DirectX runtime, at the paths in `tools/lift_cryostasis.py` |
| `generated/` | Recompiled C code and rebased images, written by `python tools/lift_cryostasis.py` |
| `third_party/pcgw-4103/Cryostasis-2008-Fixes.rar` | "Cryostasis (2008) - Fixes", PCGamingWiki file 4103 |
| Signing settings | JSON file named by `CRYO_SIGNING_CONFIG`; its format is described in `tools/build_apk.py` |

Modules marked `"linked": false` in `config/modules.json` (D3DX and Theora) are lifted but stay
out of the build: native code replaces them, or nothing uses them.

The released APK uses a prepared `generated/` tree. A fresh lift has not been checked
against it.

```powershell
python tools/build_cryo_shaders.py
python tools/build_texconv.py
python tools/build_android.py --jobs 4 --native-overrides
python tools/build_apk.py
```

The result is `build/apk/cryostasis.apk`. The release build also uses a local performance
profile (`--pgo-use`, `--pgo-modules cryostasis,fmodex,physxcore`, `--lto-modules cryostasis`).
`CRYO_BUILD_NAME` and `CRYO_BUILD_COMMIT` (a branch or commit, by default the current one) set
the version shown in the launcher and in the game log. Release copies are named
`pub/cryostasis-v-0.1.1-dev-<sha256-prefix>.apk`, with the first eight characters of the APK's
SHA-256, and have a companion `.apk.sha256` file.

Many tests in `tests/` run the original code next to its native replacement. They need the
local inputs above and GCC in WSL (`Ubuntu-22.04`).

## Repository layout

| Path | Contents |
| --- | --- |
| `android/host` | Windows compatibility layer: PE loader, Win32, audio, input |
| `android/native` | Native replacements for hot game functions |
| `android/render10` | Direct3D 10 renderer |
| `android/app`, `android/port.json` | Android application and launcher description |
| `android/launcher` | Shared port launcher |
| `config`, `tools`, `tests` | Lifter input, build scripts and tests |
| `reference/bioshock` | Submodule: BioShock port with the shared build tools |
| `reference/dlmalloc` | Submodule: memory allocator |

## License and credits

The port's original code is licensed under [GPL-3.0-or-later](LICENSE): if you distribute a
modified version, you must provide its source code under the same license. See
[third-party notices](THIRD_PARTY_NOTICES.md) for the components under other licenses.

This is an unofficial port, not affiliated with the developers or publishers of the game.
Cryostasis: Sleep of Reason and its content belong to their respective rights holders. The
GPL does not cover the original game code and libraries, including the parts prepared from
them for the APK. You need your own copy of the game to play.
