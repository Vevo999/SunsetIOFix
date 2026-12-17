#!/usr/bin/env bash
# Instalador do SunsetIOFix para Linux / Steam Deck (Proton)
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
GAME="$1"
if [ -z "$GAME" ]; then
  for lib in "$HOME/.local/share/Steam" "$HOME/.steam/steam" \
             "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam" /run/media/*/* /run/media/*; do
    for vdf in "$lib/steamapps/libraryfolders.vdf"; do
      [ -f "$vdf" ] || continue
      while IFS= read -r p; do
        for n in SunsetOverdrive "Sunset Overdrive"; do
          [ -f "$p/steamapps/common/$n/Sunset.exe" ] && GAME="$p/steamapps/common/$n" && break 3
        done
      done < <(grep '"path"' "$vdf" | sed 's/.*"path"[[:space:]]*"\(.*\)"/\1/')
    done
    for n in SunsetOverdrive "Sunset Overdrive"; do
      [ -f "$lib/steamapps/common/$n/Sunset.exe" ] && GAME="$lib/steamapps/common/$n" && break 2
    done
  done
fi
if [ -z "$GAME" ] || [ ! -f "$GAME/Sunset.exe" ]; then
  echo "Não achei a pasta do jogo / Game folder (with Sunset.exe) not found."
  echo "Use / Usage: ./instalar.sh \"/caminho/da/pasta/SunsetOverdrive\""
  exit 1
fi
echo "Pasta do jogo / Game folder: $GAME"
[ -f "$GAME/XInput9_1_0.dll" ] && cp -f "$GAME/XInput9_1_0.dll" "$GAME/XInput9_1_0.dll.bak" && echo "Backup: XInput9_1_0.dll.bak"
cp -f "$DIR/XInput9_1_0.dll" "$GAME/"
[ -f "$GAME/SunsetIOFix.ini" ] && echo "SunsetIOFix.ini já existe, mantido (o novo foi salvo como SunsetIOFix.ini.novo)" && cp -f "$DIR/SunsetIOFix.ini" "$GAME/SunsetIOFix.ini.novo" || cp -f "$DIR/SunsetIOFix.ini" "$GAME/"
echo
echo "Instalado / Installed. Steam: Sunset Overdrive > Propriedades > Geral > Opções de inicialização:"
echo '    WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%'
