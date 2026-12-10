#!/system/bin/sh
MODDIR=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
case "${1:-}" in
  *m*|*n*)
    mkdir -p "$C"
    lock="$C/.pkg-refresh.lock"
    mkdir "$lock" 2>/dev/null || exit 0
    (
      trap 'rmdir "$lock" 2>/dev/null || true' EXIT INT TERM
      sleep 2
      "$MODDIR/refresh-games.sh" package-event
    ) &
    ;;
esac
