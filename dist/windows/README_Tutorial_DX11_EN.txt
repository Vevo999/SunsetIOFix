==========================================================
 SunsetIOFix v2.7 ULTRAWIDE - Sunset Overdrive (PC) - WINDOWS - NATIVE DIRECTX 11
 Fix for traversal stutter when the game is on an SSD
==========================================================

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
- Removes the 35-150 ms spikes while traversing the city. They came from
  the render thread waiting every frame for the GPU to return a small
  buffer (Map READ). The DLL waits at most 12 ms and never stalls the game.
- Smooths the streaming read bursts on SSDs (assets_archive).
- Pre-compiles the game's shaders at startup (SunsetShaderCache.bin),
  which reduces the hitches when a new area loads.
- Optional: turn off film grain and motion blur without touching your save.
- Optional built-in FPS limiter for even frame times.
- Writes a log (SunsetIOFix.log) with frame-time stats and the cause of each spike.

It does not touch textures, shadows or pop-in. Graphics only change if you
enable the film grain / motion blur options. Sunset.exe is not modified.

FILES
-----
  XInput9_1_0.dll                -> the fix (the game loads it automatically)
  SunsetIOFix.ini                -> settings
  README_Tutorial_DX11_EN.txt    -> this guide (English)
  LEIA-ME_Tutorial_DX11.txt      -> guide in Portuguese
  source/                        -> full DLL source code + build.sh + MinHook license
  SHA256SUMS.txt                 -> file checksums

NATIVE DIRECTX 11 VERSION
-------------------------
This version is for playing with the game's original DirectX 11, without DXVK.
- If you have DXVK in the game folder (d3d11.dll and dxgi.dll next to
  Sunset.exe), rename both to d3d11.dll.dxvk and dxgi.dll.dxvk.
  To go back to DXVK, just remove the .dxvk from the names.
  (The mod's XInput9_1_0.dll has nothing to do with DXVK; keep it.)
- Without DXVK, dxvk.conf does nothing. For 16x anisotropic filtering, enable
  it in your GPU panel: NVIDIA (Control Panel > Manage 3D settings >
  Anisotropic filtering 16x), AMD (Adrenalin > Gaming > Graphics >
  Anisotropic Filtering 16x) or Intel (Graphics Command Center).
- What changes in this version: if the game creates DirectX 11 in
  single-thread mode, the DLL enables multi-thread mode so the shader
  pre-compilation is safe on the native driver (DXVK already did this).
  The log shows a "D3D11CreateDevice: ... runtime=" line with the d3d11.dll
  in use (C:\Windows\System32\d3d11.dll = native DirectX).

INSTALLATION
------------
1. Close the game.
2. Open the game folder. In Steam: right-click Sunset Overdrive >
   Manage > Browse local files (the folder with Sunset.exe, e.g.
   C:\Program Files (x86)\Steam\steamapps\common\SunsetOverdrive).
3. Copy XInput9_1_0.dll and SunsetIOFix.ini into that folder, next to
   Sunset.exe. Replace if asked.
4. Start the game normally.
5. To confirm: after playing, SunsetIOFix.log appears in the game folder
   with the line "SunsetIOFix 2.7 ultrawide loaded".

FIRST RUN
---------
During the first session the DLL records the shaders the game uses into
SunsetShaderCache.bin. From the second launch on they are pre-compiled at
startup and area loads are smoother. The more you play, the more complete
the cache gets.

FPS LIMITER (OPTIONAL)
----------------------
Open SunsetIOFix.ini in Notepad and change the FPSLimit line:
  FPSLimit=0      -> off (default)
  With G-Sync/FreeSync use about 3 below your refresh rate:
  60 Hz = 57 | 144 Hz = 141 | 165 Hz = 162 | 200 Hz = 197 | 240 Hz = 237
Why 3 below: if the FPS hits the refresh rate, VRR turns off and V-Sync
kicks in, which adds latency and can cause hitches.
Turn off other limiters (NVIDIA Control Panel, RTSS, AMD Adrenalin).

USEFUL SETTINGS IN SunsetIOFix.ini
----------------------------------
  ReadbackFix=1          -> traversal spike fix (keep 1)
  ReadbackMaxWaitMs=12   -> if shadows flicker, raise to 16 or 20
  MaxMBps=600 / BurstMB=2 -> trickles SSD texture data in (prevents traversal spikes).
                           Still spiky? lower MaxMBps to 300 or BurstMB to 1.
  LoaderBudgetMs=2       -> per-frame limit for background texture creation (0 = off)
  ShaderPrecache=1       -> shader pre-compilation (keep 1)
  ShaderReuse=1          -> hands the game the ready shader (no shader hitch at startup)
  DisableFilmGrain=1     -> turns off film grain (default 0 = follow game menu)
  DisableMotionBlur=1    -> turns off motion blur (default 0 = follow game menu)
  Log=1 / FrameTimeLog=1 -> logging; set both to 0 to write nothing

COMPATIBILITY
-------------
- Works on any PC with 64-bit Windows 10/11 and any GPU (NVIDIA, AMD, Intel).
- Does not need DXVK, ReShade or any other mod. Works with the game's normal
  DirectX 11 and also together with DXVK, ReShade and DLSS if you use them.
- Works on SSD, NVMe or HDD; the biggest gain is on SSD/NVMe.
- No hard-coded paths: everything is read/written in the Sunset.exe folder.
- If another mod already uses the name XInput9_1_0.dll, only one can stay.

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
SunsetShaderCache.bin from the game folder. Or set Enabled=0 and
ReadbackFix=0 in the .ini to disable it without deleting.

TROUBLESHOOTING
---------------
- Odd shadows: raise ReadbackMaxWaitMs (16-20) or set ReadbackFix=0.
- Game won't start: delete XInput9_1_0.dll and check; send SunsetIOFix.log.
- Controller not working: the DLL passes XInput through to Windows. Make sure
  C:\Windows\System32\XInput9_1_0.dll exists.
