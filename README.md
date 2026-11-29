<div align="center">

<img src="launcher/icon.jpg" alt="Modern Combat: Sandstorm" width="160">

# mcsandstorm_nx

**Modern Combat: Sandstorm for Nintendo Switch**

An unofficial Nintendo Switch native wrapper for the 32-bit Android release of  
**Modern Combat: Sandstorm** (Gameloft, 2010).

[![Nintendo Switch](https://img.shields.io/badge/Nintendo_Switch-Homebrew-E60012?style=for-the-badge&logo=nintendoswitch&logoColor=white)](#)
[![Version](https://img.shields.io/badge/Version-0.1.0-4C8BF5?style=for-the-badge)](#)
[![Architecture](https://img.shields.io/badge/AArch32-32--bit_Native-6A1B9A?style=for-the-badge)](#)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg?style=for-the-badge)](LICENSE)

</div>

---

## About

`mcsandstorm_nx` is a native wrapper that runs the 32-bit ARM Android build of **Modern Combat: Sandstorm HD 3.4.2** (`com.gameloft.android.GAND.GloftMCHP`) on Nintendo Switch.

It loads the game's original `libsandstorm.so` (Irrlicht with gameswf menus) and recreates what the game's Java side did: the OpenGL ES 1 context, the activity lifecycle, touch input, the sound player, the resource loader, the movies, the data folders, and the answers the game asks of a phone.

Because the Tegra X1 CPU in the Nintendo Switch natively supports 32-bit ARM (AArch32) execution, the game code runs **directly on the hardware at full native speed**, with no CPU emulation.

> [!NOTE]
> **No game code or assets are included in this repository or in the release.**  
> Users must supply their own legitimate copy of the game's APK and data folder.

---

## Features

- **Full Native Performance:** Runs natively on the Switch ARM Cortex-A57 CPU in AArch32 mode, at 60 fps.
- **Hardware-Accelerated Graphics:** OpenGL ES 1 (the game's fixed-function renderer) via `mesa32` (Nouveau). The game is told its display is 800x480 (the phones this build was made for) and lays out its menus and HUD for it; the Switch scales the picture to the screen.
- **PVRTC textures:** The game's textures are PowerVR-compressed (PVRTC, 2 bpp), which the Switch's GPU cannot read, and the engine's own fallback decoder gets them wrong. The port decodes them itself.
- **Lighting fix:** The game gives its lights colours far above the normal range, which the phones' drivers clamped; the port clamps them too, so characters and weapons are not drawn white.
- **Touchscreen & Controller Support:** The game is made for touch only. Touch works as on mobile; on a controller the left stick is the on-screen move stick, the right stick turns the view (or moves a **virtual cursor** in the menus), and `buttons.txt` puts the controller's buttons on the game's on-screen controls.
- **Sound:** The game's music, voices and effects (Ogg Vorbis) played through the Switch's audio output.
- **Movies:** The Gameloft logo and the cutscenes (MP4) play when the game asks for them (decoded by FFmpeg, LGPL). Any button or a touch skips one, and `movies = false` in `config.ini` turns them off.
- **SaltyNX overlays:** With [SaltyNX](https://github.com/masagrator/SaltyNX) 0.7 or later installed, the frame rate and resolution show in Status Monitor and its forks: the port writes the frame times that SaltyNX's NX-FPS plugin would. `[overlays] saltynx = false` in `config.ini` turns it off.
- **Saves & HOME menu:** Progress is saved on the SD card; HOME and sleep pause and resume the game.
- **Atmosphère & Sphaira Integration:** A dedicated launcher NRO registers a HOME menu forwarder icon.

---

## Requirements

### For Players
- A Nintendo Switch running **Atmosphère** custom firmware.
- The [Sphaira](https://github.com/ITotalJustice/sphaira) homebrew menu (Important: you need to install Sphaira's forwarder, otherwise the port won't work — the system would start it as a 64-bit program instead of 32-bit).
- A copy of **Modern Combat: Sandstorm HD 3.4.2** for Android (`com.gameloft.android.GAND.GloftMCHP`), the APK with `lib/armeabi/libsandstorm.so` inside. The name of the APK does not matter.
- The game's data folder from an Android device: `gameloft/games/sandstorm` (the APK does not contain the levels, graphics and sounds).

---

## Installation Guide

1. Download the latest release from the [Releases](../../releases) tab:
   - `mcsandstorm_nx_0.1.0.zip`
2. Copy the `switch/mcsandstorm_nx/` folder from the ZIP to the root of your SD card, so you get:
   ```text
   sdmc:/switch/mcsandstorm_nx/
   ```
3. Place your APK and your game data inside that folder:
   - `mcsandstorm_nx.nro` is already there (from the ZIP).
   - Copy your APK into `sdmc:/switch/mcsandstorm_nx/` (the name of the apk does not matter).
   - Copy your phone's `gameloft` folder into `sdmc:/switch/mcsandstorm_nx/` (it holds `games/sandstorm/`).
4. The final folder structure on your SD card must look like:
   ```text
   sdmc:/switch/mcsandstorm_nx/
   ├── mcsandstorm_nx.nro
   ├── your-game.apk
   └── gameloft/
       └── games/
           └── sandstorm/
               ├── data_characters.pak
               ├── data_common.pak
               ├── data_scenes.pak
               ├── ...
               ├── sfx/
               │   ├── mus_SandStorm_MainTitle.ogg
               │   └── ...
               ├── HUD.swf
               ├── mainmenu.swf
               └── LOGO.mp4
   ```
5. Launch **Sphaira** on your Switch:
   - Navigate to **Homebrew** › **Modern Combat: Sandstorm**.
   - Choose **Install Forwarder**.
   - Return to the Switch HOME Menu and launch the game directly from its icon!

The first start unpacks the game's library from the APK (a few seconds, with a progress bar; again only when the APK changes).

---

## Controls

The right stick has two modes. In **look mode** it turns the view, as a finger dragged on the right of the phone's screen would. In **cursor mode** it moves an arrow, and **A** taps where the arrow points (the menus). The game starts in cursor mode; pushing the left stick switches to look mode, **−** or **+** back to cursor mode, and **R3** switches either way.

| Input | Action |
| :--- | :--- |
| **Touchscreen** | Direct touch controls (identical to the mobile version) |
| **Left Stick** | Move (the on-screen stick) |
| **Right Stick** | Look around (look mode) / move the cursor (cursor mode) |
| **R3** | Switch between look mode and cursor mode |
| **ZR** | Fire |
| **ZL** | Aim down the sights (press again to stop) |
| **R** | Throw a grenade |
| **X** | Reload (the weapon panel). Press it twice to switch to the other weapon |
| **B** | Crouch / stand up |
| **A** | Look mode: the action button that appears in the middle (pick up a weapon, plant C4). Cursor mode: tap with the cursor |
| **Y** | Look mode: the action button that appears low in the middle (climb, vault) |
| **− (Minus)** | Pause (the pause button, top left) |
| **+ (Plus)** | The phone's Menu key: opens and closes the pause menu |

### Changing the button places

`buttons.txt` is written to `sdmc:/switch/mcsandstorm_nx/` on the first start, every line commented out: they are the defaults above. Each line is `NAME x y` in an 800x480 picture of the screen (scaled to the game's `render_size`): while the button is held, a finger is held there. `NAME` is `A B X Y L R ZL ZR UP DOWN LEFT RIGHT MINUS PLUS`; `JOY x y r` is the left stick on the game's on-screen stick (a finger at `x,y`, pushed up to `r` pixels). A negative `x` turns a button off (`MINUS -1 0` makes Minus the phone's Back key); `JOY -1 0` makes the left stick move the cursor.

---

## Configuration

`config.ini` is written to `sdmc:/switch/mcsandstorm_nx/` on the first start. Changes apply the next time the game starts.

<details>
<summary>All options</summary>

| Section | Option | Values |
| :--- | :--- | :--- |
| `[game]` | `language` | `en` `fr` `de` `es` `it` `ja` `pt` |
| | `movies` | `true` (default): play the Gameloft logo and the cutscenes. `false`: skip them |
| `[overlays]` | `saltynx` | `true` (default): the frame rate for SaltyNX's overlays. `false`: off |
| `[sound]` | `volume` | 0 to 100 |
| `[graphics]` | `render_size` | `800x480` (default), `854x480`, `1024x600`, `1280x720`: the display size the game is given (only 800x480 has been played through) |
| `[controls]` | `touch_screen` | `true` / `false` |
| `[display]` | `resolution` | `auto`, `720`, `1080`: the output the picture is scaled to |
| `[performance]` | `boost_cpu_when_loading` | CPU at 1785 MHz until the first picture |
| `[debug]` | `log_input`, `log_sound`, `log_file_access`, `gl_trace`, `log_java_calls`, `gl_selftest`, `boot_log_on_screen` | for bug reports |

</details>

If something goes wrong, `debug.log` and `crash.log` are written next to `config.ini`. For a bug report, turn on `log_input`, `log_sound` or `log_file_access` and send the log.

---

## Not in This Port

Multiplayer (local and online), Gameloft Live, the SMS purchase, the demo / trial mode, "more games" links and the web browser are switched off: the game's Java side answers as the full game on a phone with no account and no network.

---

## Building from Source

### Prerequisites
- Linux (Ubuntu / Debian / Linux Mint recommended), or Windows with PowerShell
- **Docker**
- Git

> [!IMPORTANT]
> **On Windows, run `git config --global core.autocrlf false` before cloning.** With `autocrlf=true` the runtime's scripts and Makefiles are checked out with CRLF line endings and do not run in the Linux container.

### Build Instructions

1. **Clone the repository with submodules:**
   ```bash
   git clone --recursive https://github.com/iqbalriz/mcsandstorm_nx.git
   cd mcsandstorm_nx
   ```

2. **Pull the required Docker toolchains:**
   ```bash
   docker pull ghcr.io/vita2hos/devcontainer/vita2hos
   docker pull devkitpro/devkita64
   ```

3. **Set up `libnx32`, `mesa32` and `ffmpeg32`:**
   - Compile `libnx32` next to this folder (the build looks for `../libnx32/prefix`):
     ```bash
     git clone https://github.com/aks796/libnx32.git ../libnx32
     ../libnx32/build.sh
     ```
   - Download the prebuilt `mesa32` release into `portlibs32/`:
     ```bash
     tools/get_portlibs.sh
     ```
     (On Windows: `tools\get_portlibs.ps1`.)
   - Build `ffmpeg32` (the movies; FFmpeg 7.1.1, LGPL, downloaded and checked by its script) and copy its `lib/` and `include/` into `portlibs32/` (all three libraries: `libavformat`, `libavcodec`, `libavutil`):
     ```bash
     git clone https://github.com/aks796/ffmpeg32.git ../ffmpeg32
     ../ffmpeg32/build.sh
     cp -rf ../ffmpeg32/prefix/lib ../ffmpeg32/prefix/include portlibs32/
     ```
     Without it the port builds and runs, but the movies are skipped.

4. **Compile the 32-bit program:**
   ```bash
   ./build.sh
   ```
   (On Windows: `.\build.ps1`.) This makes `mcsandstorm_nx.nsp`.

5. **Compile the 64-bit launcher NRO:**
   ```bash
   launcher/build.sh
   ```
   The compiled launcher will be located at `launcher/mcsandstorm_nx.nro`.

---

## Credits & Acknowledgments

- **Gameloft**: Original creators of the game. Modern Combat is a trademark of Gameloft.
- **[aks796](https://github.com/aks796)**: For the [`android32`](https://github.com/aks796/android32) runtime, [`libnx32`](https://github.com/aks796/libnx32), [`mesa32`](https://github.com/aks796/mesa32), and the [`flappybirdsfamily_nx`](https://github.com/aks796/flappybirdsfamily_nx) reference port this family of ports started from.
- **[aks796](https://github.com/aks796)** again, for [`ffmpeg32`](https://github.com/aks796/ffmpeg32) and the movie player of [`pvz_touch_nx`](https://github.com/aks796/pvz_touch_nx) (`pvz_video.c`, MIT), which `ms_video.c` is adapted from.
- **FFmpeg**: The MP4 demuxer and the MPEG-4 and AAC decoders that play the movies (LGPL v2.1+, linked statically; source at ffmpeg.org).
- **Imagination Technologies**: For the published description of the PVRTC format, which `ms_pvrtc.c` is written from.
- **[muhilhammau](https://github.com/muhilhammau)**: For the Gameloft ports (`shadow-guardian-nx`, `tintin-nx`, `9mm-nx`, `Backstab-NX`) whose findings helped this one.
- **[masagrator](https://github.com/masagrator)**: For SaltyNX and its NX-FPS shared block, which the overlays read.
- **[StevensND](https://github.com/StevensND)**: For documenting in [`nfsmw-nx`](https://github.com/StevensND/nfsmw-nx) how a homebrew program can feed SaltyNX's overlays; `ms_saltynx.c` follows that description.
- **Andy Nguyen (TheOfficialFloW) & fgsfds**: Dynamic `.so` loader implementations.
- **xerpi**: For `vita2hos`, pioneer of AArch32 native execution on Switch.
- **Switchbrew**: For `libnx` and tools.
- **ITotalJustice**: For Sphaira.
- **Sean Barrett**: For `stb_vorbis` (public domain / MIT).
- **Rich Geldreich**: For `miniz` (MIT), which reads the APK's resources and the game's archives.

---

## License

This project is licensed under the [MIT License](LICENSE).
The game is by Gameloft. This project is not affiliated with or endorsed by Gameloft or Nintendo.
