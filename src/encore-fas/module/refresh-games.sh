#!/system/bin/sh
# Build the fixed Encore list from the upstream package list and installed apps.
# This script is intentionally event-driven: it runs at install time and only
# when package-manager filesystem events are delivered by package-watch.sh.
MODDIR=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
LIST="$C/gamelist.json"
SOURCE="$MODDIR/gamelist.txt"
LOG="$C/games-refresh.log"

log() { printf '%s %s\n' "$(date +%s)" "$*" >> "$LOG"; }

valid_list() {
  "$MODDIR/bin/encored" validate_gamelist "$1" >/dev/null 2>&1
}

LOCK_HELD=
TMP_FILE=
INSTALLED_FILE=
cleanup_all() {
  [ -z "$TMP_FILE" ] || rm -f "$TMP_FILE"
  [ -z "$LOCK_HELD" ] || rmdir "$LOCK_HELD" 2>/dev/null || true
  [ -z "$INSTALLED_FILE" ] || rm -f "$INSTALLED_FILE"
}
trap cleanup_all EXIT INT TERM

add_game() {
  pkg=$1
  grep -qF "\"$pkg\"" "$LIST" 2>/dev/null && return 1
  lock="$C/ui-write-lock"
  mkdir "$lock" 2>/dev/null || return 1
  LOCK_HELD="$lock"
  if grep -qF "\"$pkg\"" "$LIST" 2>/dev/null; then
    rmdir "$lock" 2>/dev/null || true
    LOCK_HELD=
    return 1
  fi
  if ! valid_list "$LIST"; then
    log "invalid existing list; skipped package=$pkg"
    rmdir "$lock" 2>/dev/null || true
    LOCK_HELD=
    return 1
  fi
  tmp=$(mktemp "$C/gamelist.refresh.XXXXXX") || {
    rmdir "$lock" 2>/dev/null || true
    LOCK_HELD=
    return 1
  }
  TMP_FILE="$tmp"
  awk '{ text=text $0 "\n" } END { sub(/}[[:space:]]*$/, "", text); printf "%s", text }' "$LIST" > "$tmp"
  if grep -q '"' "$LIST"; then printf ',\n' >> "$tmp"; fi
  target=0 # Upstream fas-rs matches the supported candidate rates at runtime.
  printf '  "%s": {\n    "lite_mode": false,\n    "enable_dnd": false,\n    "target_fps": %s\n  }\n}\n' "$pkg" "$target" >> "$tmp"
  rc=1
  if valid_list "$tmp" && chmod 0600 "$tmp"; then
    mv -f "$tmp" "$LIST"
    TMP_FILE=
    log "registered package=$pkg source=upstream"
    rc=0
  else
    rm -f "$tmp"
    TMP_FILE=
    log "registration failed package=$pkg"
  fi
  rmdir "$lock" 2>/dev/null || true
  LOCK_HELD=
  return "$rc"
}

mkdir -p "$C"
[ -s "$LIST" ] || printf '{}\n' > "$LIST"
valid_list "$LIST" || { log 'invalid list; refresh aborted'; exit 1; }

installed=$(mktemp "$C/installed-packages.XXXXXX") || exit 1
INSTALLED_FILE="$installed"
pm list packages -3 2>/dev/null | sed 's/^package://' > "$installed"
added=0
while IFS= read -r pkg; do
  case "$pkg" in ''|\#*) continue;; esac
  if grep -Fxq "$pkg" "$installed" && ! grep -qF "\"$pkg\"" "$LIST" 2>/dev/null; then
    if add_game "$pkg"; then
      added=$((added + 1))
    fi
  fi
done < "$SOURCE"
log "refresh reason=${1:-event} candidates_added=$added"
