# webos-in-c

A **70 KB** native C11 / SDL2 + OpenGL ES 2.0 Home launcher (`com.webosinc.launcher`) and OS tuning pack for **rooted** LG webOS 25 TVs (Homebrew Channel + Home Chooser).

No Chromium. No Flutter. No ads. Zero root filesystem writes.

![Before vs Now benchmarks](assets/before-vs-now.png)

## Before vs Now

Tested on a rooted **LG 55QNED80T6A** running **webOS 25** (`10.3.2-33`, firmware `33.31.75`, `1.2 GB` RAM), timed from `/var/log/messages` (`SAM NL_APP_LAUNCH_BEGIN` → `LSM visible:true`) and `/proc`.

- **Before:** My previous HTML/Chromium custom launcher running on stock webOS 25 (with LG's resident Flutter Home still waking in the background, 10 telemetry/voice daemons active, and flash-only swap).
- **Now:** Native C11 / SDL2 + GLES2 binary (`70 KB` stripped ELF + ~180 KB bundled fonts/icons) with `supportQuickStart`, direct `libluna-service2` C IPC, and the `tv-init.d/` `zram0` + daemon diet pack.

| Metric | Before (Web Launcher + Stock OS) | Now (Native C + zram0) | Notes |
| --- | --- | --- | --- |
| Wake to Home (resident) | `8.35 s` (`8.11–8.59 s`) | **`0.08 s`** (`81 ms`) | Process stays alive across Suspend (`supportQuickStart`) |
| Wake to Home (cold respawn) | `8.35 s` (`8.11–8.59 s`) | **`2.31 s`** | **`3.6×` faster** (like-for-like cold start on wake) |
| Cold launch while awake | `2.75 s` | **`0.41 s`** (`408 ms`) | **`6.7×` faster** |
| Warm Home return | `0.38 s` (`0.13–0.48 s`) | **`0.14 s`** (`0.10–0.17 s`) | **`2.7×` faster** (same PID) |
| Open YouTube | `4.00 s` (`3.7–4.3 s` cold) | **`0.16 s`** (`0.14–0.17 s`) | Warm resume kept alive in `zram0` |
| Open Netflix | `4.90 s` (`4.06–5.74 s` cold) | **`0.76 s`** | Warm resume kept alive in `zram0` |
| Open Prime Video | `>4.21 s` (cold) | **`2.32 s`** | **`1.8×+` faster** (partial preload) |
| Launcher RAM (RSS) | `54+ MB` (Chromium renderer) | **`11.8 MB`** (`webosinc` RSS) | **`4.6×` less**; companion Node service runs on demand only |

> Wake handoff measures OS app launch to first visible frame and excludes hardware panel backlight startup. From pressing **Power** on the remote to picture on screen takes **~3 s**.
>
> **Memory note:** `11.8 MB` is the resident RSS of the `webosinc` process (GLES2 textures, font cache, SDL2/LS2 libs). The companion Node.js service (`com.webosinc.launcher.service`) only runs on demand to fetch the app list, HDMI inputs, and TMDB backdrop cache; app launches go straight from C to `com.webos.applicationManager/launch` without waking Node.

## How It Works

1. **Native C11 + SDL2 + OpenGL ES 2.0 (`native/`):**
   - LG webOS 25 runs a 64-bit `aarch64` kernel with a **32-bit ARM EABI5 softfp** userspace (`glibc 2.35`). Cross-compiled with `zig cc -target arm-linux-gnueabi.2.35 -mcpu=cortex_a55 -mfloat-abi=softfp` against generated SONAME link stubs (`native/scripts/gen-webos-stubs.sh`).
   - Handles LG's custom `libSDL2` ABI quirk: LG's `SDL_KeyboardEvent` inserts a 4-byte `which` field after `windowID`, shifting `keysym` to `0x14`/`0x18` (verified via disassembly of `/usr/lib/libSDL2-2.0.so.0.14.0` and enforced with `_Static_assert` in `native/src/main.c`).
   - Pure GLES2 renderer (`native/src/np_gl.c`): SDF rounded cards + `2px` active rim, radial top-right accent bloom, cinema vignette, dual A/B `object-fit: cover` backdrop crossfades, and tracked UTF-8 `Jost` text cache.
2. **Direct `libluna-service2` C IPC + QuickStart (`native/src/np_luna.c`):**
   - Talks straight to `luna://com.webos.applicationManager/launch` over `libluna-service2.so.3` + `GMainLoop` on a background pthread (zero `fork()`, zero Node.js wake on app click).
   - Declares `supportQuickStart: true` + `enableBackgroundRun: true` so the same `webosinc` PID survives app switches and `Suspend` standby, while pausing rendering (`SDL_WaitEventTimeout`) in the background.
3. **On-Demand Companion Service (`service/`):**
   - Lightweight elevated webOS JS service (`com.webosinc.launcher.service`) providing `/state` (installed apps + HDMI inputs), `/backdrops` (optional TMDB `w780` cache mirrored into `$APPDIR/assets/cache/`), and a fallback `/launch` endpoint. Works without a TMDB token (falls back to clean dark ambient gradients).
4. **OS Tuning & Ad-Block Hooks (`tv-init.d/`):**
   - [`tv-init.d/50-block-lg-ads`](tv-init.d/50-block-lg-ads): bind-mounts `/etc/hosts` to block LG ad, ACR, and telemetry domains while keeping the LG Apps Store working.
   - [`tv-init.d/60-optimize-ram`](tv-init.d/60-optimize-ram): activates `512 MB` `lz4` `/dev/zram0` swap (`pri 100`, `vm.swappiness=90`, `vm.page-cluster=0`), stops 10 telemetry/voice/ad daemons, preserves AirPlay, prioritizes YouTube/Netflix/Prime partial preloads, and kills/disables stock LG Flutter Home **only when Home Chooser is configured to a custom launcher**.

> **Locale note:** The UI labels (`Canali TV`, `Tutte le app`, `Impostazioni`), date/clock formatting, and two default tiles (`Mediaset Infinity`, `RaiPlay`) are currently hardcoded in Italian. Edit `APP_THEMES` and `DAYS_IT` / `MONTHS_IT` in [`native/src/np_state.c`](native/src/np_state.c) and `TMDB_PROVIDERS` in [`service/service.js`](service/service.js) to customize for your region.

## Quick Start

### Prerequisites
- A **rooted** LG webOS TV with **Homebrew Channel** (`org.webosbrew.hbchannel`), **SSHD** enabled, and **Home Chooser** (`org.webosbrew.homechooser`). See [TV-SETUP.md](TV-SETUP.md) for the full walkthrough.
- Build host (tested on **macOS**; Linux cross-compile is supported via `SDL2_INCLUDE` override but untested):
  - `zig` (tested with `0.15.2`)
  - SDL2 development headers (`brew install sdl2` on macOS, or `libsdl2-dev` on Debian/Ubuntu)
  - `@webos-tools/cli` (`ares-package`) for `.ipk` packaging
  - Optional: `freetype`, `jpeg`, `libpng` for the macOS desktop preview (`make -C native macos`), and `rsvg-convert` (`librsvg`) only if regenerating `native/assets/icons/*.png`.

### Build & Test Locally

```bash
# Run C unit tests (7/7) and cross-compile webOS ARMv7 softfp binary
make -C native test webos

# On macOS, also build the local desktop preview window
make -C native all
```

### Deploy to Your TV

```bash
TV_HOST=192.168.1.50 ./native/deploy.sh

# Optionally specify an SSH key
TV_HOST=192.168.1.50 SSH_KEY=~/.ssh/id_ed25519 ./native/deploy.sh
```

### Install the Speed & Ad-Block Hooks (Optional)

> Install `60-optimize-ram` after configuring a custom launcher in Home Chooser. It automatically skips killing `com.webos.app.home` if Home Chooser is set to stock LG Home.

```bash
scp tv-init.d/50-block-lg-ads tv-init.d/60-optimize-ram root@192.168.1.50:/var/lib/webosbrew/init.d/
ssh root@192.168.1.50 'chmod +x /var/lib/webosbrew/init.d/50-block-lg-ads /var/lib/webosbrew/init.d/60-optimize-ram && /var/lib/webosbrew/init.d/50-block-lg-ads && /var/lib/webosbrew/init.d/60-optimize-ram --now'
```

### Optional TMDB Backdrops

Put a TMDB Read Access Token (v4 Bearer token) on the TV at `/var/lib/webosbrew/webosinc-tmdb.token` (`chmod 600`). Without a token, the launcher runs with clean dark ambient gradients.

### Reverting to Stock

No system partitions are modified. See [TV-SETUP.md §5](TV-SETUP.md#5-reverting--recovery) for the exact revert commands (restoring stock LG Home in Home Chooser, removing the `init.d` scripts and LS2 client permissions file, and re-enabling stock preload policies).

## Licenses & Attribution

- Source code in this repository is licensed under the [MIT License](LICENSE).
- Bundled Jost fonts (`native/assets/fonts/jost-*.ttf`) are licensed under the **SIL Open Font License 1.1** — see [`native/assets/fonts/OFL.txt`](native/assets/fonts/OFL.txt).
- Streaming service names and icons are trademarks of their respective owners (not MIT) — see [`NOTICE`](NOTICE).
- This product uses the TMDB API but is not endorsed or certified by TMDB.
