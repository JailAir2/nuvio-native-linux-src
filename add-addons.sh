#!/bin/sh
# Nuvio Native Legacy - add addons (POSIX port of win32/add-addons.bat).
# Appends to ~/.local/share/nuvio-native-legacy/addons.txt and never overwrites.
#   ./add-addons.sh
set -e

# Where the list lives. Same rule the app uses: XDG data dir first.
if [ -n "${NUVIO_ADDONS_FILE:-}" ]; then
  TARGET="$NUVIO_ADDONS_FILE"
elif [ -n "${XDG_DATA_HOME:-}" ] && [ "${XDG_DATA_HOME#/}" != "$XDG_DATA_HOME" ]; then
  TARGET="$XDG_DATA_HOME/nuvio-native-legacy/addons.txt"
else
  TARGET="$HOME/.local/share/nuvio-native-legacy/addons.txt"
fi

mkdir -p "$(dirname "$TARGET")"
[ -f "$TARGET" ] || : > "$TARGET"

printf '========================================================\n'
printf '  Nuvio Native Legacy - Add Addons (append only)\n'
printf '========================================================\n'
printf 'File: %s\n\n' "$TARGET"

TAB=$(printf '\t')

while :; do
  printf 'Addon name (e.g. Torrentio): '
  IFS= read -r NAME || exit 0
  [ -n "$NAME" ] || { printf 'Name cannot be empty.\n'; continue; }

  printf 'Addon URL (manifest.json): '
  IFS= read -r URL
  [ -n "$URL" ] || { printf 'URL cannot be empty.\n'; continue; }

  # stremio:// is the same addon; the app wants https://.
  case "$URL" in
    stremio://*) URL="https://${URL#stremio://}" ;;
    http://*|https://*) ;;
    *) URL="https://$URL" ;;
  esac

  printf '\nType for "%s":\n' "$NAME"
  printf '  1. Addon    (streams)\n'
  printf '  2. Catalog  (home rows)\n'
  printf '  3. Subtitle (subtitles)\n'
  printf 'Enter 1, 2 or 3: '
  IFS= read -r TIPO
  case "$TIPO" in
    1) FLAGS="1${TAB}0${TAB}0" ;;
    2) FLAGS="0${TAB}1${TAB}0" ;;
    3) FLAGS="0${TAB}0${TAB}1" ;;
    *) printf 'Invalid choice. Skipped.\n'; continue ;;
  esac

  printf '%s\t%s\t%s\n' "$NAME" "$URL" "$FLAGS" >> "$TARGET"
  printf '[+] Appended: %s (%s)\n\n' "$NAME" "$URL"

  printf 'Add another addon? (Y/N): '
  IFS= read -r AGAIN
  case "$AGAIN" in
    y|Y|yes|YES) ;;
    *) break ;;
  esac
done

printf '========================================================\n'
printf 'Done. Restart Nuvio to load the new addons.\n'
printf 'File: %s\n' "$TARGET"
printf '========================================================\n'
