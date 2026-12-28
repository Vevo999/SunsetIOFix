## Sunset Overdrive SSD Traversal Stutter Fix: ultrawide version

The v2.6.1 stutter fix **plus ultrawide support** (21:9, 24:10, 32:9, triple screens). On a 16:9 screen you can stay on v2.6.1.
A correção de travamentos da v2.6.1 **mais suporte a ultrawide** (21:9, 24:10, 32:9, três telas). Em tela 16:9, pode ficar na v2.6.1.

### What was fixed (EN)
| | Before | Now |
|---|---|---|
| **Picture** | The game stopped at 16:9, with black sides. | It uses the full width of the screen. |
| **FOV** | The game's FOV is horizontal, so a wider picture would lose the top and bottom. | The FOV follows the screen ratio: same height as in 16:9, more at the sides. At 21:9 (3440x1440), 65° becomes 81°. |
| **Map** | The full-screen map background (the blue sea and the paper) ended at 16:9, with dark sides. | The background reaches the screen edges and the map is not stretched. The info and legend panels move to the sides. The pause menu background also fills the screen. |
| **Cutscenes** | Real-time scenes were limited to 16:9. | They fill the screen, not stretched or cropped, and fades to black cover the sides too. `CutsceneBars=1` brings back 16:9 with black bars. |
| **Prerecorded videos** | They would stretch on a wide picture. | They stay 16:9 with black bars, because they were recorded that way. |
| **HUD** | It stayed in the middle 16:9 area. | Health, ammo, minimap, objectives and style sit near the screen edges, and objective markers line up with the world. |

How it works: it patches the running game's memory only (`Sunset.exe` on disk is not modified). It checks the expected game code first and turns itself off if the game version is different.

Tested in the game at 3440x1440 on Windows. Other ratios were only checked outside the game. Cutscenes were made for 16:9, so something not meant to be seen may show at the sides.

### O que foi corrigido (PT-BR)
| | Antes | Agora |
|---|---|---|
| **Imagem** | O jogo parava em 16:9, com os lados pretos. | Usa a largura toda da tela. |
| **FOV** | O FOV do jogo é horizontal, então uma imagem mais larga perderia a parte de cima e a de baixo. | O FOV acompanha a proporção da tela: mesma altura do 16:9 e mais visão dos lados. Em 21:9 (3440x1440), 65° viram 81°. |
| **Mapa** | O fundo do mapa de tela cheia (o mar azul e o papel) terminava em 16:9, com os lados escuros. | O fundo vai até as bordas e o mapa não estica. Os painéis de informação e legenda vão para os lados. O fundo do menu de pausa também cobre a tela inteira. |
| **Cutscenes** | As cenas em tempo real ficavam limitadas a 16:9. | Ocupam a tela inteira, sem esticar nem cortar, e o escurecimento das transições também cobre os lados. `CutsceneBars=1` volta para 16:9 com barras pretas. |
| **Vídeos gravados** | Esticariam em uma imagem larga. | Ficam em 16:9 com barras pretas, porque foram gravados assim. |
| **HUD** | Ficava na área central 16:9. | Vida, munição, minimapa, objetivos e estilo ficam perto das bordas, e os marcadores de objetivo ficam alinhados com o mundo. |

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
