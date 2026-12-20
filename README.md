<p align="center"><img src="assets/banner.png" alt="SunsetIOFix banner" width="100%"></p>

# SunsetIOFix

**English** · [Português](README.pt-BR.md)

Open-source stutter fix for **Sunset Overdrive (PC)** on fast SSDs.

📖 **[Quick tutorial (English / Português)](TUTORIAL.md)**

On NVMe/SATA SSDs the game streams a whole batch of textures in a single frame and then
creates hundreds of GPU resources at once, which causes traversal hitches (20-200 ms).
On old HDDs this doesn't happen because the data arrives slowly. SunsetIOFix paces the
game's reads from `assets_archive` so they arrive the way an HDD would deliver them.

## What it does
It's a proxy `XInput9_1_0.dll`. It forwards every XInput call to the real system DLL and
also does the following:

- **IO pacing:** hooks `CreateFile`/`ReadFile`/`ReadFileEx`/`GetOverlappedResult`
  (via [MinHook](https://github.com/TsudaKageyu/minhook)). It only throttles reads of the
  game's own `assets_archive` files (`MaxMBps`, `BurstMB`).
- **Shader precache:** records the game's shader bytecode to `SunsetShaderCache.bin` in the
  game folder and pre-creates the shaders at startup.
- **Readback fix:** avoids a GPU stall on a small per-frame staging-buffer `Map(READ)`.
- **Optional:**
  - FPS limiter (`FPSLimit`).
  - Film grain and motion blur off (`DisableFilmGrain`, `DisableMotionBlur`). These write
    one byte each in the game's settings flags. Before writing, the mod checks that the
    expected game code is present.
- **Log:** writes `SunsetIOFix.log` in the game folder.

It does **not**:
- touch the network or the registry
- start other processes
- read or write any other process
- download anything
- persist outside the game folder

It only imports `KERNEL32.dll` and `msvcrt.dll`.

## Install
1. Copy `XInput9_1_0.dll` and `SunsetIOFix.ini` next to `Sunset.exe`.
2. On Linux/Steam Deck (Proton), also set this launch option:
   `WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`
3. To uninstall, delete the two files.

## Build
Use Linux or WSL with mingw-w64:
```
sudo apt install git g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
./build.sh          # output: build/XInput9_1_0.dll
```
GitHub Actions (`.github/workflows/build.yml`) builds the same DLL from this source on every push.
Pushing a tag like `v2.6.1` runs `.github/workflows/release.yml`, which builds the DLL on GitHub and publishes
the Windows and Linux/Steam Deck zips (with source and SHA-256 checksums) as a GitHub Release.

## Licenses
SunsetIOFix is under the MIT license. MinHook is under BSD 2-Clause (see `LICENSE-MinHook.txt`).
