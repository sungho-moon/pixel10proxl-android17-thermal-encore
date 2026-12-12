#!/system/bin/sh
MODPATH=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
touch "$C/pause"
PID=$(cat "$C/controller.pid" 2>/dev/null)
if [ -n "$PID" ] && [ "$(readlink /proc/$PID/exe 2>/dev/null)" = "$MODPATH/bin/pixel-control" ]; then
 kill -TERM "$PID"
 for i in $(seq 1 80); do [ -d "/proc/$PID" ] || break; sleep 0.1; done
fi
rm -rf "$C/.pkg-refresh.lock" "$C/ui-write-lock"
"$MODPATH/bin/pixel-control" restore
# Keep configuration and diagnostics available for recovery and review.
