# Sunset Overdrive SSD Traversal Stutter Fix – Quick Tutorial / Tutorial Rápido

[English](#english) · [Português](#português)

README: [English](README.md#english) · [Português](README.md#português)

---

## English

### Why use it
Sunset Overdrive on PC hitches while you grind and run across the city, especially on an SSD.
Sunset Overdrive SSD Traversal Stutter Fix removes most of that stutter without changing how the game looks.

| Benefit | What you get |
|---|---|
| **No more traversal spikes** | The 35–150 ms freezes while moving through the city are gone. The render thread no longer waits every frame for a small GPU readback. |
| **Smooth texture streaming on SSD** | Texture data arrives in small pieces, like on an HDD, so the game doesn't create hundreds of textures in one frame. |
| **Fewer hitches when new areas load** | Shaders the game uses are saved and pre-built at startup. |
| **Even frame times** | Optional built-in FPS limiter (great with G-Sync/FreeSync). |
| **Optional tweaks** | Turn off film grain and motion blur without touching your save. |
| **Same visuals** | Textures, shadows and draw distance are unchanged. `Sunset.exe` is not modified. |

In testing (native DirectX 11, NVMe SSD) frame-time spikes dropped by more than half and 99% of frames stayed around 5 ms.

### Install on Windows
1. Download the [ultrawide release](https://github.com/Vevo999/SunsetIOFix/releases/tag/v2.7-ultrawide) (or build it, see [README](README.md#build)).
2. In Steam: right-click **Sunset Overdrive > Manage > Browse local files**.
3. Copy `XInput9_1_0.dll` and `SunsetIOFix.ini` next to `Sunset.exe`.
4. Play. After you quit, `SunsetIOFix.log` in the same folder confirms it loaded.

### Install on Linux / Steam Deck
Do steps 1–3 above, then in Steam go to **Properties > General > Launch Options** and paste:
```
WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%
```

### First run
The first session records the game's shaders to `SunsetShaderCache.bin`.
From the second launch on, they're pre-built at startup and area loads get smoother.

### Quick settings (`SunsetIOFix.ini`)
| Setting | Use |
|---|---|
| `FPSLimit=0` | FPS cap. With VRR use ~3 below your refresh rate (144 Hz → 141, 165 → 162, 240 → 237). |
| `DisableFilmGrain=1` / `DisableMotionBlur=1` | Turn off film grain / motion blur. |
| `MaxMBps=600`, `BurstMB=2` | Still stuttering? Lower `MaxMBps` to 300. Textures too slow? Raise it. |
| `ReadbackMaxWaitMs=12` | Shadows flicker? Raise to 16–20. |

### Uninstall
Delete `XInput9_1_0.dll`, `SunsetIOFix.ini`, `SunsetIOFix.log` and `SunsetShaderCache.bin` (and the Linux launch option).

---

## Português

### Por que usar
No PC, o Sunset Overdrive engasga enquanto você corre e desliza pela cidade, principalmente em SSD.
O Sunset Overdrive SSD Traversal Stutter Fix tira a maior parte desses travamentos sem mudar o visual do jogo.

| Benefício | O que você ganha |
|---|---|
| **Fim dos picos ao atravessar a cidade** | Somem os travamentos de 35–150 ms ao se mover pela cidade. A thread de render não espera mais, todo frame, por uma leitura pequena da GPU. |
| **Streaming de texturas liso no SSD** | Os dados chegam aos poucos, como num HD, e o jogo não cria centenas de texturas num frame só. |
| **Menos engasgos ao carregar áreas** | Os shaders do jogo são gravados e pré-compilados ao iniciar. |
| **Frametime constante** | Limitador de FPS embutido opcional (ótimo com G-Sync/FreeSync). |
| **Ajustes opcionais** | Desliga granulado (film grain) e motion blur sem mexer no save. |
| **Mesmo visual** | Texturas, sombras e distância de desenho não mudam. O `Sunset.exe` não é modificado. |

Nos testes (DirectX 11 nativo, SSD NVMe) os picos de frametime caíram mais da metade e 99% dos frames ficaram em torno de 5 ms.

### Instalar no Windows
1. Baixe a [versão ultrawide](https://github.com/Vevo999/SunsetIOFix/releases/tag/v2.7-ultrawide) (ou compile, veja o [README](README.md#compilar)).
2. Na Steam: clique com o botão direito em **Sunset Overdrive > Gerenciar > Explorar arquivos locais**.
3. Copie `XInput9_1_0.dll` e `SunsetIOFix.ini` para junto do `Sunset.exe`.
4. Jogue. Depois de fechar, o `SunsetIOFix.log` na mesma pasta confirma que carregou.

### Instalar no Linux / Steam Deck
Faça os passos 1–3 acima e, na Steam, vá em **Propriedades > Geral > Opções de inicialização** e cole:
```
WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%
```

### Primeira vez
Na primeira sessão o mod grava os shaders do jogo em `SunsetShaderCache.bin`.
A partir da segunda, eles são pré-compilados ao iniciar e o carregamento de áreas fica mais liso.

### Ajustes rápidos (`SunsetIOFix.ini`)
| Opção | Uso |
|---|---|
| `FPSLimit=0` | Limite de FPS. Com VRR use ~3 abaixo da taxa do monitor (144 Hz → 141, 165 → 162, 240 → 237). |
| `DisableFilmGrain=1` / `DisableMotionBlur=1` | Desliga granulado / motion blur. |
| `MaxMBps=600`, `BurstMB=2` | Ainda trava? Baixe `MaxMBps` para 300. Texturas demorando? Suba. |
| `ReadbackMaxWaitMs=12` | Sombras piscando? Suba para 16–20. |

### Desinstalar
Apague `XInput9_1_0.dll`, `SunsetIOFix.ini`, `SunsetIOFix.log` e `SunsetShaderCache.bin` (e a opção de inicialização no Linux).
