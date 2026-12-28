==========================================================
 SunsetIOFix v2.7 ULTRAWIDE - Sunset Overdrive (PC) - LINUX / STEAM DECK
 Fix for traversal stutter when the game is on an SSD
 (Proton, Wine, Lutris, Heroic)
==========================================================

The game is Windows-only, so on Linux it runs through Proton/Wine.
The fix is the same DLL as on Windows. The only difference is that you
have to tell Proton to use the mod's DLL instead of its own (WINEDLLOVERRIDES).

ULTRAWIDE (21:9, 32:9 and other wide screens; 16:9 is unchanged)
----------------------------------------------------------------
Pick your ultrawide resolution in the game's video options. Use the original
Sunset.exe: undo any other 21:9 fix (hex edit) first.
  Ultrawide=1       -> full screen width (0 turns off everything below)
  AdaptiveFOV=1     -> shows more at the sides, no zoom and no crop
  CutsceneBars=0    -> real-time cutscenes fill the screen (1 = 16:9 with black bars)
  HudWide=1         -> HUD at the screen edges, not stretched
  HudSpread=100     -> how far the HUD moves to the edges, in % (50 = halfway)
  MenuWide=1        -> full-screen map and pause menu background fill the screen
Prerecorded videos always stay 16:9 with black bars, never stretched.
Played in the game at 3440x1440. Other ratios (up to triple screens) were only
checked outside the game. If something looks wrong, send SunsetIOFix.log.

WHAT IT DOES
------------
- Removes the 35-150 ms spikes while traversing the city (the render thread
  waited every frame for the GPU to return a small buffer; the DLL caps that
  wait at 12 ms).
- Smooths the streaming read bursts on SSD/NVMe.
- Pre-compiles the game's shaders at startup (SunsetShaderCache.bin).
- Optional: turn off film grain and motion blur without touching your save.
- Optional built-in FPS limiter and frame-time log.
It does not touch textures, shadows or pop-in. Graphics only change if you
enable the film grain / motion blur options.

FILES
-----
  XInput9_1_0.dll              -> the fix
  SunsetIOFix.ini              -> settings
  instalar.sh                  -> automatic installer (optional)
  source/                      -> full DLL source code + build.sh + MinHook license
  SHA256SUMS.txt               -> file checksums
  README_Tutorial_Linux_EN.txt -> this guide (English)
  LEIA-ME_Tutorial_Linux.txt   -> guide in Portuguese

AUTOMATIC INSTALL (native Steam or Flatpak)
-------------------------------------------
1. Extract this .rar (on Linux: unrar x file.rar, or a file manager with
   RAR support; on Steam Deck use Desktop Mode and Ark).
2. Open a terminal in the extracted folder and run:
       chmod +x instalar.sh
       ./instalar.sh
   It looks for the game folder in your Steam libraries and copies the files.
   If it can't find it, pass the path:  ./instalar.sh "/path/to/SunsetOverdrive"
3. Do the LAUNCH OPTIONS step below (required).

MANUAL INSTALL
--------------
1. In Steam: right-click Sunset Overdrive > Manage > Browse local files
   (the folder with Sunset.exe). Usually:
   ~/.local/share/Steam/steamapps/common/SunsetOverdrive
   (Steam Deck SD card: /run/media/<card>/steamapps/common/SunsetOverdrive)
2. Copy XInput9_1_0.dll and SunsetIOFix.ini into that folder.

LAUNCH OPTIONS (REQUIRED)
-------------------------
Steam > right-click Sunset Overdrive > Properties > General >
Launch Options, paste exactly:

    WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%

Without it Proton uses its built-in XInput and the mod does not load.
(If you already have another override, join them with a semicolon, e.g.
 WINEDLLOVERRIDES="xinput9_1_0=n,b;dxgi=n,b" %command%)

Lutris: Configure > System options > Environment variables:
    WINEDLLOVERRIDES = xinput9_1_0=n,b
Heroic: Game settings > Advanced > Environment variables, same thing.

CHECK THAT IT WORKS
-------------------
After playing, SunsetIOFix.log should exist in the game folder with the line
"SunsetIOFix 2.7 ultrawide loaded". If the file does not appear, the launch option
was not applied.

FIRST RUN
---------
During the first session the DLL records the shaders into SunsetShaderCache.bin.
From the second launch on they are pre-compiled at startup.
(Proton already uses DXVK, so this also fills DXVK's cache.)

FPS LIMITER (OPTIONAL)
----------------------
Edit SunsetIOFix.ini and change FPSLimit (0 = off):
  Steam Deck LCD 60 Hz = 60 (or 57 with external VRR) | Deck OLED 90 Hz = 90
  VRR monitor: about 3 below the refresh rate (144 Hz = 141, 165 = 162, 200 = 197, 240 = 237)
On Steam Deck, keep the performance-menu limiter OFF if you use the DLL's one
(or use only the Deck's and keep FPSLimit=0). Don't combine with MangoHud fps_limit.

USEFUL SETTINGS IN SunsetIOFix.ini
----------------------------------
  ReadbackFix=1          -> traversal spike fix (keep 1)
  ReadbackMaxWaitMs=12   -> if shadows flicker, raise to 16 or 20
  ShaderPrecache=1       -> shader pre-compilation (keep 1)
  ShaderReuse=1          -> hands the game the ready shader (no shader hitch at startup)
  MaxMBps=600 / BurstMB=2 -> trickles SSD texture data in (prevents traversal spikes)
  DisableFilmGrain=1     -> turns off film grain (default 0 = follow game menu)
  DisableMotionBlur=1    -> turns off motion blur (default 0 = follow game menu)

ANTIVIRUS / FALSE POSITIVES
---------------------------
The DLL is an XInput "proxy" that hooks game functions (file reads and DirectX) to
fix the stutter. Mods of this kind (ReShade, DXVK, SpecialK...) sometimes trigger
heuristic false positives. This DLL:
- is not packed or obfuscated and has version info (Properties > Details);
- does not access the internet, does not modify Sunset.exe or files outside the game folder;
- only writes SunsetIOFix.log and SunsetShaderCache.bin in the game folder;
- ships with its full source code in source/ (build it yourself with build.sh);
- SHA256SUMS.txt lets you verify the files were not altered.

UNINSTALL
---------
Delete XInput9_1_0.dll, SunsetIOFix.ini, SunsetIOFix.log and
SunsetShaderCache.bin from the game folder and remove the launch option.

NOTE
----
Works with any GPU (NVIDIA, AMD/RADV, Intel). The DLL does not depend on any
other mod and uses no hard-coded paths. It was tested on Windows (including
with DXVK, the same technology Proton uses). On Linux it runs the same way
through Proton, but it has not yet been tested on a real Linux PC / Steam Deck.
If something goes wrong, send SunsetIOFix.log.
