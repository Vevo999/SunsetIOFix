<p align="center"><img src="assets/banner.png" alt="Capa do SunsetIOFix" width="100%"></p>

# SunsetIOFix

[English](README.md) · **Português**

Correção de travamentos (stutter), de código aberto, para o **Sunset Overdrive (PC)** em SSDs rápidos.

📖 **[Tutorial rápido em português](TUTORIAL.md#português)**

Em SSDs NVMe/SATA o jogo carrega um lote inteiro de texturas num único frame e depois
cria centenas de recursos na GPU de uma vez, o que causa engasgos ao atravessar a cidade
(20–200 ms). Em HDs antigos isso não acontece, porque os dados chegam devagar. O SunsetIOFix
dosa as leituras que o jogo faz do `assets_archive` para que cheguem no ritmo de um HD.

## O que ele faz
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

## Instalação
1. Copie `XInput9_1_0.dll` e `SunsetIOFix.ini` para junto do `Sunset.exe`.
2. No Linux/Steam Deck (Proton), coloque também esta opção de inicialização:
   `WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%`
3. Para desinstalar, apague os dois arquivos.

## Compilar
Use Linux ou WSL com mingw-w64:
```
sudo apt install git g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
./build.sh          # saída: build/XInput9_1_0.dll
```
O GitHub Actions (`.github/workflows/build.yml`) compila a mesma DLL a partir deste código a cada push.
Ao enviar uma tag como `v2.6.1`, o `.github/workflows/release.yml` compila a DLL no GitHub e publica
os zips para Windows e Linux/Steam Deck (com o código-fonte e os checksums SHA-256) como um GitHub Release.

## Licenças
O SunsetIOFix usa a licença MIT. O MinHook usa a BSD 2-Clause (veja `LICENSE-MinHook.txt`).
