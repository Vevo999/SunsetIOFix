## Sunset Overdrive SSD Traversal Stutter Fix: ultrawide version

The v2.6.1 stutter fix **plus ultrawide support** (21:9, 24:10, 32:9, triple screens). On a 16:9 screen you can stay on v2.6.1.
A correção de travamentos da v2.6.1 **mais suporte a ultrawide** (21:9, 24:10, 32:9, três telas). Em tela 16:9, pode ficar na v2.6.1.

### Ultrawide (EN)
- The game uses the full screen width instead of 16:9 with black sides.
- **Adaptive FOV:** you see more at the sides, with no zoom and no crop at the top or bottom.
- **Real-time cutscenes** fill the screen (`CutsceneBars=1` brings back 16:9 with black bars). Prerecorded videos stay 16:9 with bars, so they are never stretched.
- **HUD, objective markers, full-screen map and pause menu background** are placed for the wide screen.

How it works: it patches the running game's memory only (`Sunset.exe` on disk is not modified). It checks the expected game code first and turns itself off if the game version is different.

Tested in the game at 3440x1440 on Windows. Other ratios were only checked outside the game. Cutscenes were made for 16:9, so something not meant to be seen may show at the sides.

### Ultrawide (PT-BR)
- O jogo usa a largura toda da tela, em vez de 16:9 com os lados pretos.
- **FOV adaptativo:** você vê mais dos lados, sem zoom e sem cortar em cima ou embaixo.
- **Cenas de corte em tempo real** ocupam a tela inteira (`CutsceneBars=1` volta para 16:9 com barras pretas). Vídeos gravados ficam em 16:9 com barras, para nunca esticar.
- **HUD, marcadores de objetivo, mapa de tela cheia e fundo do menu de pausa** ficam posicionados para a tela larga.

Como funciona: só altera a memória do jogo aberto (o `Sunset.exe` no disco não é modificado). Antes, confere se o código do jogo é o esperado e se desliga sozinho se a versão for outra.

Testado no jogo em 3440x1440 no Windows. As outras proporções só foram conferidas fora do jogo. As cenas foram feitas para 16:9, então pode aparecer nas laterais algo que não era para ser visto.

### Downloads
| File | For |
|---|---|
| `SunsetIOFix_Ultrawide_Windows_DX11_*.zip` | Windows 10/11 (native DirectX 11; also works with DXVK) |
| `SunsetIOFix_Ultrawide_Linux_SteamDeck_*.zip` | Linux / Steam Deck (Proton) |

Both contain the same `XInput9_1_0.dll`, `SunsetIOFix.ini`, EN + PT-BR tutorials, the full source code and `SHA256SUMS.txt`.

### Install (Windows)
1. Steam: right-click **Sunset Overdrive > Manage > Browse local files**.
2. Copy `XInput9_1_0.dll` and `SunsetIOFix.ini` next to `Sunset.exe`.
3. Play. `SunsetIOFix.log` appears in the game folder when it loaded.

### Install (Linux / Steam Deck)
Run `./instalar.sh` (or copy the two files as above), then set the Steam launch option:
`WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`

### Instalação (PT-BR)
Copie `XInput9_1_0.dll` e `SunsetIOFix.ini` para a pasta do `Sunset.exe`. No Linux/Steam Deck, adicione a opção de inicialização acima. Veja o [TUTORIAL](https://github.com/Vevo999/SunsetIOFix/blob/ultrawide/TUTORIAL.md#português).

### What it does
- Paces the game's `assets_archive` reads like an HDD, so the game doesn't create hundreds of textures in one frame.
- Removes the per-frame GPU readback stall on the render thread.
- Records and pre-builds the game's shaders at startup (`SunsetShaderCache.bin`).
- Optional: FPS limiter, film grain off, motion blur off.

No network, no registry, no other processes, `Sunset.exe` is not modified. The DLL only imports `KERNEL32.dll` and `msvcrt.dll`, and it is built by GitHub Actions from the source in this repository (see the build log link below).
