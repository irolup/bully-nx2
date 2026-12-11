# Bully NX2

Nintendo Switch 2 homebrew port/wrapper for the Android 64-bit release of **Bully: Anniversary Edition**, based on the Switch 1 port (Bully NX).

This project does not reimplement the game. It loads the original Android native game library, patches it at runtime, and runs it inside a small compatibility layer. Graphics go through OpenGL ES 3.2 on Mesa Zink over OunceVK (Vulkan).

This is a **work in progress**. The game boots and is playable, but it is not finished: see [Known issues](#known-issues).

## Credits

- `fgsfds` and `Andy Nguyen` for the original wrapper/loader base used by these ports
- `givethesourceplox` for the Bully AArch64 Switch 1 port this is based on
- The [ounce-devkit](https://github.com/ouncebrew/ounce-devkit) authors (libounce, OunceVK, kaiHEN), which make Switch 2 homebrew possible

## Important

You must use **officially obtained** game files from your own copy of:

- `Bully: Anniversary Edition`
- Android version `v1.4.311`
- with `arm64-v8a` libraries

Do not distribute extracted APK contents with this project.

## Requirements

- A Nintendo Switch 2 that can run homebrew through **kaiHEN**.
- Launch the `.nro` from kaiHEN's hbmenu as an **application with full memory access** (not in applet mode). The port uses kaiHEN's `ldr:ro` service to load the game libraries; without it, the port shows an error at startup.

## Installation

Create this folder on your SD card:

```txt
sdmc:/switch/bully/
```

From an officially obtained `Bully: Anniversary Edition` `v1.4.311` APK, extract:

- `assets/` (including `assets/movies/`, needed for the logo and attract-mode videos)
- `lib/arm64-v8a/libc++_shared.so`
- `lib/arm64-v8a/libGame.so`

Then place the files like this:

```txt
sdmc:/switch/bully/
- bully_nx2.nro
- libc++_shared.so
- libBully.so
- config.txt
- assets/
  - data_0.zip
  - data_1.zip
  - data_2.zip
  - data_3.zip
  - data_4.zip
  - ...
```

Notes:

- `libGame.so` from the APK must be copied as `libBully.so`
- the port checks for `assets/data_0.zip` on startup
- `config.txt` is created automatically if missing

## Configuration

The port reads `sdmc:/switch/bully/config.txt` and creates it with default values if it is missing.

Useful keys:

- `debug_log`: `0` = off (default, fastest). `1` = writes `debug.log` next to the `.nro`, plus `sampler_a.log` / `sampler_b.log` (periodic snapshots of every thread, used to investigate crashes). `2` = like `1`, and additionally logs every GL call for the first frames after loading (slow; for debugging only).
- `shader_cache`: `1` (default) keeps Mesa's compiled shaders in `shader_cache/` next to the `.nro`, so scenes hitch less from the second run on. `0` disables it.
- `screen_width` / `screen_height`: render resolution, `-1` (default) = 1920x1080 in both handheld and docked.
- `fps_limit`: engine frame cap, default `60`. `0` = the game's original 30 fps cap, `240` or more = uncapped.
- `cpu_mhz` / `gpu_mhz` / `mem_mhz`: clock overrides, `0` = leave to the system, `-1` = highest available, or a value in MHz. Default: all left to the system (a higher CPU clock gave no measurable gain at the 60 fps cap, and forcing GPU/RAM higher can slow the game in handheld).
- `timing_workaround_ms`: `-1` (default) = off. `0` = automatic and `N` = a fixed delay in ms: a Switch 1-era workaround that sleeps inside the game's internal logging calls. It caused stalls of several seconds when the game loads a new area, and no crashes were seen without it.
- `stall_log`: `1` writes `stall.log` with a snapshot of every thread whenever no frame is shown for 150 ms (for reporting stalls; no cost otherwise).
- `fps_log`: `1` (default) appends the frame rate every 5 s to `fps.log` next to the `.nro`. `2` also lists the game call sites that sleep or wait (profiling). `0` = off.
- `clarity`: native display effects level, `0` = Low, `1` = Medium, `2` = High (default).
- `shadows`: `0` = Off (default), `1` = Low, `2` = Medium, `3` = High. Level `1` (Low) is tested and runs at about 60 fps docked and handheld. Level `2` (Medium) is currently unusable, about 8 fps docked: the cost does not change with `clarity 1` or with the 800x450 scene, so it is not SSAO or fill rate; the cause is not found yet. Level `3` is untested. Needs `clarity` 1 or 2.
- Shadow fixes, all `1` by default and only worth changing for debugging: `highp_shaders` (the game's shaders use half precision, which Mesa honours and which drew garbage), `shadow_mask_fbo` (the mask pass writes through a private framebuffer, drawing only to attachment 1 of the scene framebuffer wrote nothing on Zink), `depth_feedback_fix` (works around the game sampling the depth and mask textures while they are still attached), `depth_remap_fix` (Zink/NVK applies the depth remap twice, stored depth = 0.5 + 0.5*z, undone in the shaders that read depth), `shadow_map_fix` and `shadow_invert`. `scene_res` (`2` = native 1920x1080, `0` = the game's 800x450) is separate from `clarity`.
- `phone_mode`: `0` (default) reports a tablet, which unlocks the native high-end effects. `1` reports a phone to keep them off.
- `anisotropy`: anisotropic texture filtering, `0`/`1` = off, up to `16`. Default `8`.
- `audio_quality`: OpenAL resampler, `0` = point, `1` = linear (default), `2` = cubic.

- `gl_diag`: `1` writes `gl_diag.log` (shader compile/link failures, incomplete framebuffers, and what the shadow fixes did). `gl_trace_frame N`: traces every GL call for 2 frames from swap number N into `gltrace.log` (debugging only).

Some keys come from the Switch 1 port and are still being reviewed for Switch 2 (`gl_thread`, `cpu_boost`). Their defaults are safe.

## Building

You need Docker and the `ounce-devkit` image (devkitPro's `devkitpro/devkita64` plus the Switch 2 devkit):

```sh
git clone https://github.com/ouncebrew/ounce-devkit.git
docker build -t ounce-devkit ounce-devkit
```

Then, in this folder:

```sh
./build.sh          # builds bully_nx2.nro (and bully_nx2.elf for symbolizing addresses)
./build.sh clean
```

The build links libounce without its default allocator (`-lounce_core`), OunceVK's EGL/GLES (`-lEGL`) and kaiHEN's JIT/RO helpers (`-lkaihen`). SDL2, OpenAL, FFmpeg (video playback), minizip, zlib and zstd come from devkitPro's Switch portlibs.

## Troubleshooting

If the port fails very early:

- make sure you launched it from kaiHEN's hbmenu as a full-memory application
- make sure the APK is really `v1.4.311`
- make sure the libraries came from `lib/arm64-v8a/`
- make sure `libGame.so` was renamed to `libBully.so`
- make sure `assets/data_0.zip` exists in the game folder

When reporting a crash, set `debug_log 1`, reproduce the crash, and include `debug.log`, `sampler_a.log` and `sampler_b.log` from `sdmc:/switch/bully/` (they are overwritten on the next launch).

## Known issues

- Videos (Rockstar logo, title-screen attract video) are software-decoded with FFmpeg and play with sound. They need `assets/movies/` from the APK; without it they are skipped.
- The loading phase shows a black screen for about 20 seconds before the first image.
- Shadows work at level `1` (Low). Level `2` (Medium) runs at about 8 fps and level `3` is untested. They are off by default.
- Frame rate is 55-60 fps at 1080p. A few short stalls remain the first time the game shows a new area (shaders are compiled on first use; the cache in `shader_cache/` makes later visits smoother), and one longer stall can happen when a new area's resources load from the SD card.
- Some temporary workarounds inherited from the Switch 1 port are still in place and need proper fixes.

## Legal

This project is not affiliated with Rockstar Games or Take-Two.

The port must be distributed **without** proprietary game binaries or assets. Users must provide their own legally obtained copy of the Android game files.

Unless stated otherwise, the source code in this repository is released under the MIT License. See [LICENSE](LICENSE).

### Third-party licenses

The NRO statically links libkaihen (ISC), ounce-devkit (MIT), OpenAL Soft (LGPL-2.1+), SDL2 (zlib), zlib, minizip (zlib) and zstd (BSD-3-Clause). Copyright lines and license notes are in [NOTICE](NOTICE). Because OpenAL Soft is LGPL, the full source of this project must be published alongside any NRO you distribute.
