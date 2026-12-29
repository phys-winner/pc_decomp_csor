# pc_decomp_csor

**Version `0.2-dev`** · Experimental Android ARM port of Cryostasis: Sleep of Reason.
The port recompiles the original Windows x86 code ahead of time and runs it on an
Android Win32 compatibility layer. Its native Direct3D 10 renderer draws with
OpenGL ES 3.x. Touch controls, gamepads, keyboard and mouse are supported.

## Compatible game edition

This port is compatible with **Cryostasis: Sleep of Reason, GOG version 2.0.0.13**
(game version 1.02 PhysX, English). The game used to be sold on GOG and has since been
removed from the store, so you need a copy from your own GOG library or a saved
offline installer. Other editions are not supported.

`cryostasis.exe` of the supported edition has the SHA-256
`05020a0c4d0cb46639afba6715ac6bf51b7847fef68950eb85af368f7d66c905`. The hashes of the
libraries used for the build are in [`config/modules.json`](config/modules.json).

## Install and play

1. The minimum target is Android 8.0 (API 26) on ARM64 or ARMv7 with NEON and
   OpenGL ES 3.0. The game data takes about 4.7 GB. On a 32-bit device the game
   shares its address space with Android and the graphics driver. Large levels
   can run out of memory even with low graphics settings.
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
| 4 GB address space | ARM64 only, on with 5 GB of memory or more | Avoids "Can't upload texture" on large levels |
| Performance hints (ADPF) | On | Reports frame times to Android |
| Community fixes | On | "Cryostasis (2008) - Fixes" from PCGamingWiki: corrected level scripts, subtitles, textures and character settings. The game files stay unchanged. Better switched before a new game |
| Text and voice language | English | Other languages need an installed language pack |

On the touch screen, a short tap on the aim button keeps the aim until the next tap; holding
it aims only while held. The in-game touch options can turn this off. The same button turns
into **Use** when the game offers something to use.

**Options → Controls → Touch → Aim assist** is off by default. It changes the
speed of a swipe or right-stick movement as you aim at a live enemy. The
assist area widens at melee range. The camera stays still when you stop
moving the controls. Turning away, fast turns, mouse and gyro bypass it.
This option also works with on-screen buttons hidden when using a gamepad.

For the right stick, open **Options → Controls → Game → Gamepad look speed**.
The default is 100%, with a range of 25% to 250%. The setting is saved in the
profile. Select saves, and holding D-pad down for one second loads the quicksave.
Mouse buttons 4 and 5 are available for binding as F13 and F14.

PhysX hardware effects, fluids, cloth, antialiasing and motion blur start off. The PhysX
effects can be turned on in the game's own menu. Five particle passes, including
sparks, now expand their geometry in the vertex shader on OpenGL ES 3.0.

**Options → Video** has three buttons for changing quality from the main
menu or while paused. **Default** restores the port's graphics defaults and
EAX. **Minimum** selects the smallest texture maps, disables shadows, water
reflections and room reverb, and selects Economy lighting. **Maximum** selects
the largest maps, anisotropic filtering, full lighting and EAX. Shadow quality
respects the limit in the installed scripts. All three switch off hardware
PhysX, fluids and cloth. You can still change individual settings afterwards.
Render scale is selected in the launcher. Controls, frame limit, gamma and
the selected sound driver are independent of these buttons.

For slower devices, try **Options → Video → Lighting → Economy**. This skips
the brief illumination of nearby surfaces from gunfire and bullet impacts.
Muzzle effects, tracers and enemy flashlights remain visible. Both Economy and
the default **1/2** preset use half-resolution lighting on OpenGL ES 3.2 when
the render target is large enough. On ES 3.0 and 3.1 both use full-resolution
lighting. Lower **Haze** settings also reduce PPSh smoke particles.

**Options → Audio → EAX Advanced HD** controls room reverb when the game's
audio driver is set to OpenAL. It starts on in a new profile. Turn it off
and apply the change to reduce CPU work at the cost of the room effect.
The Android port uses FMOD and AAudio for playback. The room reverb switch
also affects the software driver when changed through a video preset.

Audio output diagnostics go to `/sdcard/Cryostasis/userdata/cryostasis.audio.log`.
The previous segment is `cryostasis.audio.1.log`. Files using the older naming
scheme are left alone.

## Known issues

- Android 8.0 is the build target. The oldest OS tested on hardware was
  Android 8.1. Two 1 GB Nokia 2.1 phones (ARMv7 apps, Adreno 308) reached
  the menu and rendered the opening of `bios20` at 40 % scale (512 × 288)
  with minimum graphics. On Android 9 (V@331, English menu) we could control
  the camera at about 6 fps after loading in one test. Another run dropped to
  0.1–0.3 fps with severe audio gaps after the first autosave with no free
  swap space. On g198a, the opening loaded in 121 seconds, dropped to 0.4 fps
  at the autosave and recovered to 6.1 fps. On Android 8.1 (V@269, Russian
  menu) the first frames could take tens of seconds, and Android sometimes
  stopped the game under memory pressure. Both tests used only one level
  and reduced DDS textures. The Android 8.1 test set included Russian audio
  (8,908 files, 1.88 GiB in total) and world textures up to 256 px where
  suitable mip levels were available. A full installation on a 1 GB device
  remains unverified.
- **Pixel 10 (PowerVR GPU) can reboot when starting a new game.** This happened
  at 75 % and 100 % render scale, including at 100 % on Android build
  `DP21.261204.009`. The port limits PowerVR devices to 50 %. Earlier tests
  at that scale passed on GLES. Vulkan rebooted once at 50 %. The underlying
  cause remains unconfirmed and the limit cannot guarantee stability.
- All five particle passes passed synthetic rendering tests. A PPSh test on
  Honor also exercised one pass with PhysX effects enabled. The other passes
  and visual matching of these effects still need in-game verification.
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
python tools/build_texconv.py --abi armeabi-v7a
python tools/build_android.py --jobs 4 --abi armeabi-v7a
python tools/build_apk.py --abi universal
python tests/test_android_abis.py build/apk/universal/cryostasis.apk
```

The universal APK includes both ABIs. To package one ABI, use `python tools/build_apk.py`
for `build/apk/cryostasis.apk` (ARM64) or `python tools/build_apk.py --abi armeabi-v7a`
for `build/apk/armeabi-v7a/cryostasis.apk`. The ARM32 build uses the lifted bodies
for functions with AArch64-specific native overrides. Leave `CRYO_GEN_OPT` unset
for compatibility with older CPUs, including Cortex-A53.

The ARM64 release build can also use a local performance
profile (`--pgo-use`, `--pgo-modules cryostasis,fmodex,physxcore`, `--lto-modules cryostasis`).
To label both game libraries, set `CRYO_BUILD_NAME` before both native builds
and check the packaged libraries with `python tests/test_android_abis.py --name <label>`.
The label appears in the game log. The launcher uses the manifest version.
`CRYO_BUILD_COMMIT` selects the branch or commit shown in the launcher and log
(default `HEAD`). Release copies are named
`pub/cryostasis-v-0.2-dev-<sha256-prefix>.apk`, with the first eight characters of the APK's
SHA-256, and have a companion `.apk.sha256` file.

Many tests in `tests/` run the original code next to its native replacement. They need the
local inputs above. Selected tests also support a Windows host using the NDK
and Unicorn with `CRYO_TEST_UNICORN=1`. Others use GCC in WSL (`Ubuntu-22.04`).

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
