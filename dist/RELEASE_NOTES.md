## Sunset OverDrive Traversal Stutter for SSD's

Fixes the traversal stutter (20-150 ms hitches) that **Sunset Overdrive (PC)** has on fast SSDs/NVMe, without changing how the game looks.
Corrige os travamentos de travessia (20-150 ms) do **Sunset Overdrive (PC)** em SSD/NVMe, sem mudar o visual do jogo.

### Downloads
| File | For |
|---|---|
| `SunsetIOFix_Windows_DX11_*.zip` | Windows 10/11 (native DirectX 11; also works with DXVK) |
| `SunsetIOFix_Linux_SteamDeck_*.zip` | Linux / Steam Deck (Proton) |

Both contain the same `XInput9_1_0.dll`, `SunsetIOFix.ini`, EN + PT-BR tutorials, the full source code and `SHA256SUMS.txt`.

### Install (Windows)
1. Steam: right-click **Sunset Overdrive > Manage > Browse local files**.
2. Copy `XInput9_1_0.dll` and `SunsetIOFix.ini` next to `Sunset.exe`.
3. Play. `SunsetIOFix.log` appears in the game folder when it loaded.

### Install (Linux / Steam Deck)
Run `./instalar.sh` (or copy the two files as above), then set the Steam launch option:
`WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`

### Instalação (PT-BR)
Copie `XInput9_1_0.dll` e `SunsetIOFix.ini` para a pasta do `Sunset.exe`. No Linux/Steam Deck, adicione a opção de inicialização acima. Veja o [TUTORIAL](https://github.com/Vevo999/SunsetIOFix/blob/main/TUTORIAL.md#português).

### What it does
- Paces the game's `assets_archive` reads like an HDD, so the game doesn't create hundreds of textures in one frame.
- Removes the per-frame GPU readback stall on the render thread.
- Records and pre-builds the game's shaders at startup (`SunsetShaderCache.bin`).
- Optional: FPS limiter, film grain off, motion blur off.

No network, no registry, no other processes, `Sunset.exe` is not modified. The DLL only imports `KERNEL32.dll` and `msvcrt.dll`, and it is built by GitHub Actions from the source in this repository (see the build log link below).
