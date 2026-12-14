# LG webOS 25 Setup & Technical Guide (`webos-in-c`)

Complete technical walkthrough covering rooting, Home button binding, native C11/SDL2+GLES2 cross-compilation, LG webOS ABI quirks, direct LS2 IPC, RAM/swap (`zram0`) & wake-storm tuning, benchmark methodology, and full recovery to stock.

---

## 1. Reference Device & Safety Rules

| Field | Reference Test Hardware |
| --- | --- |
| Model | LG `55QNED80T6A` (`1,222 MB` Linux RAM) |
| Board / SoC | `K8LPN2_DVB_EU` (64-bit `aarch64` Linux `5.4.268` kernel, **32-bit ARM EABI5 softfp userspace**, `glibc 2.35`) |
| webOS / Firmware | webOS 25 (`10.3.2-33`) / Firmware `33.31.75` |
| App Storage | `976.6 MB` partition (`/dev/mmcblk0p60`) |
| Preserved Features | **AirPlay** (`airplay-adaptor.service`) kept active; **LG Voice** daemons disabled |

> **Safety rule:** Never write to signed system/flash partitions (`rootfs`, `kernel`, `tvservice`) and keep **Block system updates** enabled in Homebrew Channel. All modifications live in `/media/developer`, `/var/lib/webosbrew`, `/var/luna-service2-dev`, and `/var/webos-profile/override`. Never stop `ls-hubd.service`.

---

## 2. Step-by-Step Setup

### 2.1 Prerequisites & Rooting
1. Disable **Allow Automatic Updates** in LG TV Settings before doing anything else.
2. Check your exact firmware compatibility on [cani.rootmy.tv](https://cani.rootmy.tv/). On webOS 25 firmware `33.31.75`, **ManifestBro** (`slatinsky/manifestbro`) is supported (while older exploits like `SlopBro` are patched).
3. Root the TV, reboot cleanly, and confirm **Root Status: OK** inside **Homebrew Channel** (`org.webosbrew.hbchannel`).
4. Inside Homebrew Channel:
   - Enable **Block system updates** (blocks `snu.lge.com`, `su-dev.lge.com`, `su.lge.com`, `su-ssl.lge.com` via bind-mounted `/etc/hosts`).
   - Enable **SSHD** on port `22`.
5. Install your SSH public key into `/home/root/.ssh/authorized_keys` on the TV for passwordless deploys.

### 2.2 Installing & Deploying `webos-in-c`
Build, test, cross-compile, package, install, elevate the helper service, grant direct SAM launch ACG permissions, and launch:

```bash
TV_HOST=192.168.1.50 ./native/deploy.sh
```

*(Pass `SSH_KEY=~/.ssh/id_ed25519` if your key isn't loaded in `ssh-agent`. On non-Homebrew hosts, override `SDL2_INCLUDE` if `pkg-config`/`sdl2-config` isn't installed.)*

### 2.3 Binding the Physical Home Button (Home Chooser)
1. Install and elevate **Home Chooser** (`org.webosbrew.homechooser` from `webosbrew/home-chooser`).
2. `native/appinfo.json` declares `"appCategory": ["home"]`, `"noSplashOnLaunch": true`, and `"org.webosbrew.homechooser.applications"`.
3. Open **Home Chooser** on the TV and select **webOS in C** (`com.webosinc.launcher`) as your Home app. This writes:
   - `/var/lib/webosbrew/homechooser/home` → `com.webosinc.launcher`
   - `/var/lib/webosbrew/homechooser/stock-home` → `com.webos.app.home`
   - `/var/webos-profile/override/org.webosbrew.homechooser.json` (`defaultApps.categories.home` and `idleApp.appId`)
   - Boot symlink `/var/lib/webosbrew/init.d/homechooser`

### 2.4 Optional: Disabling LG Promotional Settings
Via root SSH, you can toggle LG's built-in promotional/telemetry settings using `luna://com.webos.settingsservice/setSystemSettings` (inspect per-category keys on your firmware first):
- `homePromotion: "off"`, `screenSaverAd: "off"`, `contentRecommendation: "off"`, `lmt: "on"`, `lifeAlarm: "off"`, `voiceLongDistance: "off"`, `homeEffect: "off"`, `aiNudge: "off"`, `adCookie: "off"`, `sportsAlarm: "off"`, `welcomeFeature: "off"`, `tvOnSound: "off"`
- Verified `quickStartMode: "on"`

### 2.5 Optional: Ad/ACR Blocking & RAM/Wake Speed Pack
Copy the two scripts from `tv-init.d/` to the TV:

```bash
scp tv-init.d/50-block-lg-ads tv-init.d/60-optimize-ram root@192.168.1.50:/var/lib/webosbrew/init.d/
ssh root@192.168.1.50 'chmod +x /var/lib/webosbrew/init.d/50-block-lg-ads /var/lib/webosbrew/init.d/60-optimize-ram && /var/lib/webosbrew/init.d/50-block-lg-ads && /var/lib/webosbrew/init.d/60-optimize-ram --now'
```

What these two hooks do:
- **`50-block-lg-ads`**: Appends LG ad, ACR, and telemetry hostnames to bind-mounted `/etc/hosts` while keeping LG Apps Store domains untouched.
- **`60-optimize-ram`**:
  - **Root cause of the 8.1–8.6 s standby wake on the previous web launcher:** Hardware Quick Start+ resume finishes in ~50 ms, but (a) resident stock LG Home (`flutter-client -i com.webos.app.home`) survived `closeByAppId`, got boosted to `nice -19` by `bootd` on every wake, and hammered Luna with channel/recents queries repeatedly, and (b) flash-only swap let webOS close streaming apps (`YouTube`, `Netflix`, `Prime Video`) under memory pressure.
  - **512 MB `lz4` `/dev/zram0` swap tier (priority `100`)** ahead of eMMC flash swap, with `vm.swappiness=90`, `vm.page-cluster=0` — keeps `YouTube`, `Netflix`, `Prime Video`, `AirPlay`, and `webosinc` warm simultaneously in compressed RAM.
  - **Preload tuning & guarded stock Home kill:** Disables preloads for `com.webos.app.voice`, `com.webos.app.browser`, `com.webos.app.livemenu`, and `com.webos.app.lgchannels`; disables/kills `com.webos.app.home` **only when** `/var/lib/webosbrew/homechooser/home` points to a custom launcher; sets periodic partial preload priority `1/2/3` (`requiredMemory: 50`) for `youtube.leanback.v4`, `netflix`, and `amazon`; renices `webosinc` to `-10`; preserves `airplay-adaptor.service`.
  - **Bloat daemon stops:** Stops `nudge`, `user-context-manager`, `rdxd`, `uploadd`, `contentminer`, `ai-inference-manager`, `remotelogger`, `service-logger`, `voiceinput`, and `voiceconductor`.
  - **Early-boot safety & wake watcher:** At boot, only `zram0` runs synchronously; Luna preload/daemon tuning and the zero-CPU `tvpower` wake watcher (`Active Standby`/`Suspend` → `Active` + 15 s delay) launch asynchronously after boot settles.

### 2.6 Optional: Live TMDB Show Backdrops
The companion service (`com.webosinc.launcher.service`) can fetch rotating `w780` show backdrops for Netflix, Prime Video, Disney+, Mediaset Infinity, and RaiPlay (6-hour refresh TTL) and mirror them into `$APPDIR/assets/cache/` for synchronous Frame-1 rendering inside the native app jail.

Create `/var/lib/webosbrew/webosinc-tmdb.token` on the TV containing your TMDB v4 Read Access Token and restrict permissions:

```bash
ssh root@192.168.1.50 'umask 077 && cat > /var/lib/webosbrew/webosinc-tmdb.token' <<< 'YOUR_TMDB_V4_BEARER_TOKEN'
```

*(Without a token file, the launcher works normally with dark ambient gradients and brand accent lighting. This product uses the TMDB API but is not endorsed or certified by TMDB.)*

---

## 3. Native Architecture & webOS 25 Engineering Notes

### 3.1 32-Bit ARMv7 Softfp Userspace on a 64-Bit Kernel
Although `uname -m` reports `aarch64`, inspecting `/lib/libc.so.6` and `/usr/lib/libSDL2-2.0.so.0.14.0` on webOS 25 shows a **32-bit ARM EABI5 softfp** userspace (`ELF32`, `EM_ARM`, `e_flags = 0x5000200`, `/lib/ld-linux.so.3`, `glibc 2.35`).

`native/Makefile` cross-compiles cleanly with `zig cc`:
```text
zig cc -target arm-linux-gnueabi.2.35 -mcpu=cortex_a55 -mfloat-abi=softfp
```
against generated link stubs (`native/scripts/gen-webos-stubs.sh`) matching the exact TV `/usr/lib` SONAMEs:
- `libSDL2-2.0.so.0`
- `libGLESv2.so.2`
- `libSDL2_image-2.0.so.0`
- `libSDL2_ttf-2.0.so.0`
- `libluna-service2.so.3`
- `libglib-2.0.so.0`

Result: a **70 KB** stripped ELF binary (+ ~180 KB fonts/icons), using **11.8 MB** resident RSS including GLES2 textures, font cache, and SDL2/LS2 shared libraries.

### 3.2 LG's Custom `SDL_KeyboardEvent` ABI Quirk
Disassembling LG's `/usr/lib/libSDL2-2.0.so.0.14.0` (`SDL_SendKeyboardKey`) revealed a custom 4-byte `which` field inserted right after `windowID` (offset `0x0c`), shifting `state`/`repeat` to `0x10`/`0x11` and `keysym.{scancode,sym,mod}` to `0x14`/`0x18`/`0x1c`. (`SDL_WindowEvent`, `SDL_MouseMotionEvent`, and `SDL_MouseButtonEvent` keep standard SDL2 offsets.)

`native/src/main.c` defines `np_webos_keyboard_event` with compile-time `_Static_assert` checks on `0x14` and `0x18` and matches both `sym` and `scancode` so Magic Remote D-pad, Enter, Back, and number keys work reliably.

### 3.3 Direct `libluna-service2` C IPC, QuickStart & Background Pause
- `native/src/np_luna.c` links directly to `libluna-service2.so.3` and `libglib-2.0.so.0` on a dedicated pthread.
- `native/deploy.sh` writes `/var/luna-service2-dev/client-permissions.d/com.webosinc.launcher.app.json` granting `"applications"` ACG so `webosinc` invokes `luna://com.webos.applicationManager/launch` straight from C (~2 ms, zero `fork()`, zero Node.js service wake on click), with automatic fallback to `com.webosinc.launcher.service/launch` and `/usr/bin/luna-send-pub`. *(Security note: the elevated fallback `/launch` endpoint on `com.webosinc.launcher.service` is exposed on the local TV Luna bus without extra per-caller ACLs; it is only reachable by processes already running on the TV.)*
- `native/appinfo.json` sets `supportQuickStart: true` and `enableBackgroundRun: true`, **deliberately omitting** `nativeLifeCycleInterfaceVersion: 2` and `handlesRelaunch: true` (without a full `registerApp` LS2 handler, declaring `nativeLifeCycleInterfaceVersion: 2` causes `SAM` to respawn the PID on Home return). With `supportQuickStart: true` alone, the same `webosinc` PID survives both app switches and full `Suspend` standby while idling in `SDL_WaitEventTimeout(&ev, 80)` when hidden.
- `/var/lib/webosbrew/` is not bind-mounted inside the native devmode jail (`/etc/jail_native_devmode.conf`), so Frame-1 backdrop loading reads `$APPDIR/assets/cache/catalog.json` synchronously.
- Sets both `setenv("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true", 1)` and `SDL_SetHint(...)` before `SDL_Init` so pressing Back closes the All Apps drawer instead of exiting the Home app.

---

## 4. Measured Benchmarks

All timings captured from `/var/log/messages` (`SAM NL_APP_LAUNCH_BEGIN` → `LSM NL_VSC visible:true`) and `/proc` on `55QNED80T6A`:

| Metric | Before (Previous Web Launcher + Stock OS) | Stage 1 (Web Launcher + OS Diet) | Now (Native C + zram0) | Notes |
| --- | --- | --- | --- | --- |
| **Wake to Home (`Suspend` → `Active`)** | `8.11–8.59 s` (avg `8.35 s`) | `5.08 s` | **`0.08 s` (`81 ms`)** | Resident (`supportQuickStart` keeps PID alive) |
| **Wake to Home (`Active Standby` → `Active`)** | `8.11–8.59 s` (avg `8.35 s`) | `5.08 s` | **`0.23 s` (`230 ms`)** | Resident (`supportQuickStart` keeps PID alive) |
| **Wake to Home (cold respawn fallback)** | `8.11–8.59 s` (avg `8.35 s`) | `5.08 s` | **`2.31 s`** | **`3.6×` faster** (like-for-like cold spawn) |
| **Cold launch while awake** | `2.75 s` | `1.77 s` | **`0.41 s` (`408 ms`)** | **`6.7×` faster** |
| **Warm Home return** | `0.13–0.48 s` (avg `0.38 s`) | `0.31–0.50 s` | **`0.10–0.17 s` (avg `0.14 s`)** | **`2.7×` faster** (same PID) |
| **Launcher RAM (RSS)** | `54+ MB` (Chromium renderer) | `54+ MB` | **`11.8 MB`** (`webosinc` RSS) | **`4.6×` less**; companion Node service on demand |
| **In-RAM `zram0` (`lz4`, pri `100`)** | `0 MB` (eMMC swap only) | `256 MB` | **`512 MB`** | Keeps streaming apps warm in compressed RAM |
| **Open YouTube** | `3.7–4.3 s` (cold) | `1.99 s` | **`0.14–0.17 s`** | Warm resume kept alive in `zram0` |
| **Open Netflix** | `4.06–5.74 s` (cold/paged) | `1.01–1.87 s` | **`0.76 s`** | Warm resume kept alive in `zram0` |
| **Open Prime Video** | `>4.21 s` (cold) | `4.21 s` | **`2.32 s`** | **`1.8×+` faster** (partial preload) |

Sample live `/var/log/messages` wake trace:
- `Active Standby → Active`: `SAM NL_APP_LAUNCH_BEGIN` `[91.330]` → `LSM visible:true` `[91.560]` = **`230 ms`**.
- `Suspend → Active`: `SAM NL_APP_LAUNCH_BEGIN` `[105.528]` → `LSM visible:true` `[105.609]` = **`81 ms`** (painted before `tvpowerd` finished logging `Suspend → Active` at `[105.696]`).

---

## 5. Reverting / Recovery

No signed system partitions are modified. To revert cleanly to stock behavior:

1. **Restore stock LG Home:** Open **Home Chooser** and select **LG Home (Fullscreen)**, or uninstall `com.webosinc.launcher` / `org.webosbrew.homechooser`.
2. **Remove hooks, custom LS2 permissions, and re-enable stock preloads:**
   ```bash
   ssh root@192.168.1.50 '
     rm -f /var/lib/webosbrew/init.d/50-block-lg-ads \
           /var/lib/webosbrew/init.d/60-optimize-ram \
           /var/luna-service2-dev/client-permissions.d/com.webosinc.launcher.app.json
     for app in com.webos.app.home com.webos.app.voice com.webos.app.browser com.webos.app.livemenu com.webos.app.lgchannels; do
       luna-send -n 1 luna://com.webos.service.preloadmanager/setPreloadPolicy "{\"application\":{\"id\":\"${app}\",\"isEnabled\":true,\"isAllowed\":true}}" >/dev/null 2>&1 || true
     done
     ls-control scan-services >/dev/null 2>&1 || true
   '
   ```
3. **Reboot the TV** (restores default hosts, swap, and stopped systemd units). If you changed LG promotional toggles in §2.4, re-enable them in TV **Settings**.
4. **Emergency failsafe:** Homebrew Channel's `startup.sh` automatically enters failsafe mode and skips `/var/lib/webosbrew/init.d` if a boot crash occurs.
