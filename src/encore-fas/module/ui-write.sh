#!/system/bin/sh
# Fixed destinations, validated staged JSON, compare before replacing, one writer.
set -eu
M=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
if [ "${1:-}" = marker ]; then
 MARKER=${2:-}; VALUE=${3:-}
 case "$MARKER" in
  disable-fas|disable-fas-rs-advisor|disable-thread-escort|disable-uclamp-cap) ;;
  *) echo 'Unsupported marker' >&2; exit 2;;
 esac
 case "$VALUE" in 0|1) ;; *) echo 'Invalid marker state' >&2; exit 2;; esac
 LOCK="$C/ui-write-lock"
 mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
 T=
 trap '[ -z "$T" ] || rm -f "$T"; rmdir "$LOCK"' EXIT
 trap 'exit 130' INT TERM HUP
 if [ "$VALUE" = 1 ]; then
  T=$(mktemp "$C/.marker.XXXXXX")
  chmod 600 "$T"
  mv -f "$T" "$C/$MARKER"
  T=
 else
  rm -f "$C/$MARKER"
 fi
 echo saved
 exit 0
fi
if [ "${1:-}" = thermal ]; then
 MODE=${2:-}
 case "$MODE" in game|stock) ;; *) echo 'Invalid thermal mode' >&2; exit 2;; esac
 LOCK="$C/ui-write-lock"
 mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
 trap 'rmdir "$LOCK"' EXIT
 trap 'exit 130' INT TERM HUP
 sh "$M/tools/control.sh" "$M" "$MODE" >&2 || exit 5
 echo saved
 exit 0
fi
if [ "${1:-}" = fas-mode ]; then
 PKG=${2:-}; MODE=${3:-}
 printf '%s\n' "$PKG" | grep -Eq '^[A-Za-z0-9_]+(\.[A-Za-z0-9_]+)+$' || { echo 'Invalid package name' >&2; exit 2; }
 case "$MODE" in powersave|balance|performance) ;; *) echo 'Invalid fas mode' >&2; exit 2;; esac
 LOCK="$C/ui-write-lock"
 mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
 T=
 trap '[ -z "$T" ] || rm -f "$T"; rmdir "$LOCK"' EXIT
 trap 'exit 130' INT TERM HUP
 T=$(mktemp "$C/.fas-modes.XXXXXX")
 if [ -f "$C/fas-modes.conf" ]; then
  awk -v pkg="$PKG" '$1 != pkg { print }' "$C/fas-modes.conf" > "$T"
 else
  printf '# <package> powersave|balance|performance\n' > "$T"
 fi
 [ "$MODE" = balance ] || printf '%s %s\n' "$PKG" "$MODE" >> "$T"
 chmod 644 "$T"
 mv -f "$T" "$C/fas-modes.conf"
 T=
 echo saved
 exit 0
fi
if [ "${1:-}" = targets ]; then
 PKG=${2:-}; RATES=${3:-}
 printf '%s\n' "$PKG" | grep -Eq '^[A-Za-z0-9_]+(\.[A-Za-z0-9_]+)+$' || { echo 'Invalid package name' >&2; exit 2; }
 if [ "$RATES" != clear ]; then
  printf '%s\n' "$RATES" | grep -Eq '^(24|25|30|40|45|48|60|72|80|90|120|144)(,(24|25|30|40|45|48|60|72|80|90|120|144)){0,7}$' || { echo 'Invalid rates' >&2; exit 2; }
 fi
 LOCK="$C/ui-write-lock"
 mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
 T=
 trap '[ -z "$T" ] || rm -f "$T"; rmdir "$LOCK"' EXIT
 trap 'exit 130' INT TERM HUP
 T=$(mktemp "$C/.fas-targets.XXXXXX")
 SRC=/dev/null
 [ -f "$C/fas-rs-targets.json" ] && SRC="$C/fas-rs-targets.json"
 awk -v pkg="$PKG" -v rates="$RATES" '
  BEGIN { n=0 }
  /"[^"]+"[[:space:]]*:[[:space:]]*\[[0-9,[:space:]]+\]/ {
   line=$0
   sub(/^[^"]*"/, "", line)
   k=line; sub(/".*$/, "", k)
   v=line; sub(/^[^[]*\[/, "", v); sub(/\].*$/, "", v); gsub(/[[:space:]]+/, "", v)
   if (k != pkg && k != "" && v != "") { keys[n]=k; vals[n]=v; n++ }
  }
  END {
   if (rates != "clear") { keys[n]=pkg; vals[n]=rates; n++ }
   print "{"
   for (i=0; i<n; i++) {
    v=vals[i]; gsub(/,/, ", ", v)
    printf "  \"%s\": [%s]%s\n", keys[i], v, (i+1<n ? "," : "")
   }
   print "}"
  }
 ' "$SRC" > "$T"
 chmod 644 "$T"
 mv -f "$T" "$C/fas-rs-targets.json"
 T=
 echo saved
 exit 0
fi
if [ "${1:-}" = export-log ]; then
 OUT_DIR=/sdcard/Download
 [ -d "$OUT_DIR" ] || OUT_DIR="$C"
 OUT="$OUT_DIR/encore-pixel-diag-$(date +%Y%m%d-%H%M%S).txt"
 {
  echo "=== DEVICE ==="
  echo "model=$(getprop ro.product.model) sdk=$(getprop ro.build.version.sdk) preview=$(getprop ro.build.version.preview_sdk) fp=$(getprop ro.build.fingerprint)"
  echo "kernel=$(uname -r)"
  echo "=== UI-STATE ==="
  sh "$M/ui-state.sh" 2>&1 || true
  for f in "$M/state/config.env" "$M/state/runtime.env" "$M/state/blocked-reason" "$M/state/boot.log" "$C/gamelist.json" "$C/fas-modes.conf" "$C/fas-rs-targets.json" "$C/match-history.jsonl"; do
   [ -f "$f" ] && { echo "=== $f ==="; cat "$f"; }
  done
  for f in "$C/controller.log" "$C/service.log"; do
   [ -f "$f" ] && { echo "=== $f (tail 200) ==="; tail -n 200 "$f"; }
  done
 } > "$OUT"
 chmod 644 "$OUT" 2>/dev/null || true
 printf '%s\n' "$OUT"
 exit 0
fi
if [ "${1:-}" = language ]; then
 LANG=${2:-}
 case "$LANG" in
  system|en|ar|es|id|pt_BR|ru|uk|ja|zh_CN|tr) ;;
  *) echo 'Invalid language' >&2; exit 2;;
 esac
 LOCK="$C/ui-write-lock"
 mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
 T=
 trap '[ -z "$T" ] || rm -f "$T"; rmdir "$LOCK"' EXIT
 trap 'exit 130' INT TERM HUP
 T=$(mktemp "$C/.ui-language.XXXXXX")
 printf '%s\n' "$LANG" > "$T"
 chmod 644 "$T"
 mv -f "$T" "$C/ui-language"
 T=
 echo saved
 exit 0
fi
case "${1:-}" in
 config) DEST="$C/config.json"; VALIDATOR=validate_config;;
 games) DEST="$C/gamelist.json"; VALIDATOR=validate_gamelist;;
 *) echo 'Unsupported configuration destination' >&2; exit 2;;
esac
DATA=${2:-}; EXPECTED=${3:-}
case "$DATA$EXPECTED" in ''|*[!A-Za-z0-9+/=]*) echo 'Invalid encoded input' >&2; exit 2;; esac
[ "${#DATA}" -le 49152 ] && [ "${#EXPECTED}" -le 49152 ] || exit 2
LOCK="$C/ui-write-lock"
mkdir "$LOCK" 2>/dev/null || { echo 'Another configuration write is in progress' >&2; exit 3; }
T=; E=
trap '[ -z "$T" ] || rm -f "$T"; [ -z "$E" ] || rm -f "$E"; rmdir "$LOCK"' EXIT
trap 'exit 130' INT TERM HUP
T=$(mktemp "$C/ui-write.XXXXXX")
E=$(mktemp "$C/ui-expected.XXXXXX")
printf '%s' "$DATA" | base64 -d > "$T"
printf '%s' "$EXPECTED" | base64 -d > "$E"
[ "$(cat "$DEST")" = "$(cat "$E")" ] || { echo 'Configuration changed; reload this page' >&2; exit 4; }
"$M/bin/encored" "$VALIDATOR" "$T" >&2 || { echo 'Configuration validation failed' >&2; exit 5; }
chmod 600 "$T"
mv "$T" "$DEST"
echo saved
