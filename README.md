<p align="center"><img src="assets/banner.png" alt="Sunset Overdrive SSD Traversal Stutter Fix banner" width="100%"></p>

# Sunset Overdrive SSD Traversal Stutter Fix

## ⬇️ Download

| | Windows | Linux / Steam Deck |
|---|---|---|
| **Ultrawide v2.7** (21:9, 32:9...)<br>Stutter fix + ultrawide / Correção de travamentos + ultrawide | **[Download .zip](https://github.com/Vevo999/SunsetIOFix/releases/download/v2.7-ultrawide/SunsetIOFix_Ultrawide_Windows_DX11_v2.7-ultrawide.zip)** | **[Download .zip](https://github.com/Vevo999/SunsetIOFix/releases/download/v2.7-ultrawide/SunsetIOFix_Ultrawide_Linux_SteamDeck_v2.7-ultrawide.zip)** |
| **Standard v2.6.1** (16:9)<br>Stutter fix only / Só a correção de travamentos | **[Download .zip](https://github.com/Vevo999/SunsetIOFix/releases/download/v2.6.1/SunsetIOFix_Windows_DX11_v2.6.1.zip)** | **[Download .zip](https://github.com/Vevo999/SunsetIOFix/releases/download/v2.6.1/SunsetIOFix_Linux_SteamDeck_v2.6.1.zip)** |

Install only one of them. / Instale só uma delas. · [All releases / Todas as versões](https://github.com/Vevo999/SunsetIOFix/releases)

[English](#english) · [Português](#português)

---

## English

_Formerly **SunsetIOFix**. The files (`XInput9_1_0.dll`, `SunsetIOFix.ini`, `SunsetIOFix.log`) keep their names._

Open-source stutter fix for **Sunset Overdrive (PC)** on fast SSDs.

📖 **[Quick tutorial (English / Português)](TUTORIAL.md)**

On NVMe/SATA SSDs the game streams a whole batch of textures in a single frame and then
creates hundreds of GPU resources at once, which causes traversal hitches (20-200 ms).
On old HDDs this doesn't happen because the data arrives slowly. Sunset Overdrive SSD Traversal Stutter Fix paces the
game's reads from `assets_archive` so they arrive the way an HDD would deliver them.

### Ultrawide version
This branch is the stutter fix **plus ultrawide support** (21:9, 24:10, 32:9, triple screens). It is released separately from v2.6.1; on a 16:9 screen use either.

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

### What it does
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

### Install
1. Copy `XInput9_1_0.dll` and `SunsetIOFix.ini` next to `Sunset.exe`.
2. On Linux/Steam Deck (Proton), also set this launch option:
   `WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`
3. To uninstall, delete the two files.

### Build
Use Linux or WSL with mingw-w64:
```
sudo apt install git g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
./build.sh          # output: build/XInput9_1_0.dll
```
GitHub Actions (`.github/workflows/build.yml`) builds the same DLL from this source on every push.
Pushing a tag like `v2.6.1` runs `.github/workflows/release.yml`, which builds the DLL on GitHub and publishes
the Windows and Linux/Steam Deck zips (with source and SHA-256 checksums) as a GitHub Release.

### Licenses
Sunset Overdrive SSD Traversal Stutter Fix is under the MIT license. MinHook is under BSD 2-Clause (see `LICENSE-MinHook.txt`).

---

## Português

_Antes chamado **SunsetIOFix**. Os arquivos (`XInput9_1_0.dll`, `SunsetIOFix.ini`, `SunsetIOFix.log`) mantêm os nomes._

Correção de travamentos (stutter), de código aberto, para o **Sunset Overdrive (PC)** em SSDs rápidos.

📖 **[Tutorial rápido em português](TUTORIAL.md#português)**

Em SSDs NVMe/SATA o jogo carrega um lote inteiro de texturas num único frame e depois
cria centenas de recursos na GPU de uma vez, o que causa engasgos ao atravessar a cidade
(20–200 ms). Em HDs antigos isso não acontece, porque os dados chegam devagar. O Sunset Overdrive SSD Traversal Stutter Fix
dosa as leituras que o jogo faz do `assets_archive` para que cheguem no ritmo de um HD.

### Versão ultrawide
Esta branch é a correção de travamentos **mais o suporte a ultrawide** (21:9, 24:10, 32:9, três telas). Ela é publicada separada da v2.6.1; em tela 16:9, qualquer uma serve.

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

### O que ele faz
É uma `XInput9_1_0.dll` proxy. Ela repassa todas as chamadas de XInput para a DLL real do
sistema e, além disso, faz o seguinte:

- **Ritmo de leitura (IO pacing):** intercepta `CreateFile`/`ReadFile`/`ReadFileEx`/`GetOverlappedResult`
  (via [MinHook](https://github.com/TsudaKageyu/minhook)). Só limita as leituras dos
  arquivos do próprio jogo em `assets_archive` (`MaxMBps`, `BurstMB`).
- **Pré-cache de shaders:** grava o bytecode dos shaders do jogo em `SunsetShaderCache.bin` na
  pasta do jogo e cria esses shaders antecipadamente ao iniciar.
- **Correção de readback:** evita que a GPU trave o jogo numa pequena leitura `Map(READ)` de
  um staging buffer feita a cada frame.
- **Opcional:**
  - Limitador de FPS (`FPSLimit`).
  - Desligar granulado (film grain) e motion blur (`DisableFilmGrain`, `DisableMotionBlur`).
    Cada um escreve um byte nas flags de configuração do jogo. Antes de escrever, o mod confere
    se o código esperado do jogo está lá.
- **Log:** grava `SunsetIOFix.log` na pasta do jogo.

Ele **não**:
- usa a rede nem mexe no registro
- inicia outros processos
- lê ou escreve em outros processos
- baixa nada
- deixa nada fora da pasta do jogo

Ele só importa `KERNEL32.dll` e `msvcrt.dll`.

### Instalação
1. Copie `XInput9_1_0.dll` e `SunsetIOFix.ini` para junto do `Sunset.exe`.
2. No Linux/Steam Deck (Proton), coloque também esta opção de inicialização:
   `WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`
3. Para desinstalar, apague os dois arquivos.

### Compilar
Use Linux ou WSL com mingw-w64:
```
sudo apt install git g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
./build.sh          # saída: build/XInput9_1_0.dll
```
O GitHub Actions (`.github/workflows/build.yml`) compila a mesma DLL a partir deste código a cada push.
Ao enviar uma tag como `v2.6.1`, o `.github/workflows/release.yml` compila a DLL no GitHub e publica
os zips para Windows e Linux/Steam Deck (com o código-fonte e os checksums SHA-256) como um GitHub Release.

### Licenças
O Sunset Overdrive SSD Traversal Stutter Fix usa a licença MIT. O MinHook usa a BSD 2-Clause (veja `LICENSE-MinHook.txt`).
