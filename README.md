# obs-snow

Native C snowfall source plugin for **OBS Studio 32** and **OBS Studio 33** (Windows x64).

Ported from a lightweight HTML5 Canvas/JS snow effect into native `libobs` + GPU sprite rendering (`gs_texrender` + anti-aliased procedural circle texture) with zero Browser Source / WebView overhead.

![Snowfall Source](screenshot_1.png)

![Snowfall Properties](screenshot_2.png)

## Features

- Native OBS source (`Snowfall` / `Снігопад`) rendered directly on the GPU.
- Exact physics and respawn behavior of the original 25 ms (`40 Hz`) canvas script, smoothly scaled to OBS frame rate.
- Procedural `64x64` anti-aliased snowflake texture generated in memory (no external image assets required).
- Configurable properties with original script defaults:
  - **Canvas Width / Height**: `1920 x 1080`
  - **Snowflake Count**: `50` (`1..2000`)
  - **Fall Speed**: `1.0x` (`0.1..5.0`)
  - **Min / Max Radius**: `1.0 .. 5.0 px`
  - **Wind Sway**: `2.0` (`0.0..10.0`)
  - **Color & Opacity**: White with `80%` opacity (`rgba(255, 255, 255, 0.8)`)
- English (`en-US`) and Ukrainian (`uk-UA`) localizations included.

## Repository Structure

```text
dev2/
  .gitignore
  README.md
  obs-snow/
    build.ps1
    include/obsconfig.h
    src/
      plugin-main.c
      snow-source.c
    data/locale/
      en-US.ini
      uk-UA.ini
```

## Building

Requires **Visual Studio 2022** (or Build Tools with MSVC x64) and Windows SDK.

From `dev2\obs-snow`:

```powershell
# Build for both OBS 32 and OBS 33 into dev2\dist\obs-32 and dev2\dist\obs-33
.\build.ps1

# Build only OBS 32 and install into the local OBS folder
.\build.ps1 -Target obs-32 -Install
```

The build script looks for `obs-studio`, `obs-studio-33`, and `obs-33` inside `dev2\` first, and falls back to `..\dev\` if present.
