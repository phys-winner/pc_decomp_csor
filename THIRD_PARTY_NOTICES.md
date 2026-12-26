# Third-party notices

The original port code, the Win32 compatibility host in `android/host`, the
renderer in `android/render10` and the launcher in `android/launcher` are licensed
under GPL-3.0-or-later (`LICENSE`). The host and the renderer descend from the
author's BioShock port, which is included as the submodule `reference/bioshock`;
that port is based on the author's Unreal Tournament 3, Heroes V and The Void ports.
Portions derived from other projects keep the terms below.

| Component | Revision/version | License | Notice |
| --- | --- | --- | --- |
| pcrecomp (runtime header, exception handling, lifter) | `904ac3129d0c9d05efbeec19a1dce6abbe7f5d26` | MIT | `reference/bioshock/reference/pcrecomp/LICENSE` |
| dlmalloc | 2.8.6, `9a42988209d01072c596e071728ad102c854de1d` | Public domain (CC0 1.0) | Beginning of `reference/dlmalloc/doc/dlalloc-2.8.6/malloc.c` |
| UPX and UCL (unpacking of `fmodex.dll`) | adapted decoder and image rebuilding | GPL-2.0-or-later | Beginning of `android/host/cryo_image.c` |
| zlib | 1.1.4 | zlib | `android/native/zlib114/zlib.h` |
| AMD FidelityFX Super Resolution 1 | `a21ffb8f6c13233ba336352bdff293894c706575` | MIT | `reference/bioshock/reference/fsr1/license.txt` |
| astcenc (texture converter) | 5.7.0, `baff485b0ff36d2f95d28961605106502c653966` | Apache-2.0 | `reference/bioshock/reference/astcenc/LICENSE.txt` |
| etcpak (texture converter) | `3d716e1550023dc5ff8b602636af8b76584e0b66` | BSD-3-Clause | `reference/bioshock/reference/etcpak/LICENSE.txt` |

The zlib 1.1.4 sources are altered: files are renamed and symbols have a private
prefix (`android/native/zlib114/namespace.h`).

## Build time only

`tools/build_cryo_shaders.py` translates the game's shaders on the PC with DXVK's
DXBC compiler (2.4.1, `0cf05780abd7250c2cd713b7749cf32180157cf5`, zlib/libpng license)
and SPIRV-Cross (`57e4efcc84112abcd426dc5ec248b5339bee04f2`, Apache-2.0). The APK
contains their output and none of their code.

## Developer Vulkan builds

The released APK contains OpenGL ES only and no graphics driver. The files in
`android/launcher/drivers/panvk` (Mesa PanVK, MIT and the other terms in its
`NOTICE.txt`) describe a driver that only a local `CRYO_VULKAN=1` build packages.

## Game-derived and proprietary files

Cryostasis: Sleep of Reason, its executable, libraries and data belong to their
respective rights holders, as do the FMOD, NVIDIA PhysX and Microsoft D3DX libraries
the game uses. None of them is in this Git repository, and the GPL does not cover them.
`tools/build_apk.py` puts code and images prepared from the builder's own copies of
these files into the APK, together with the game-data fixes of the community patch
"Cryostasis (2008) - Fixes" (PCGamingWiki file 4103), which belongs to its authors; the
launcher option **Community fixes** switches them off.
The only original library image in the APK is `PhysXCore.dll`, which the game folder does not
contain; the game's executable and its other libraries are read from the player's copy.
