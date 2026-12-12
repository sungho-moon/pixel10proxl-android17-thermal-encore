#!/system/bin/sh
MODPATH=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
mkdir -p "$C"
rm -rf "$C/.pkg-refresh.lock" "$C/ui-write-lock"
rotate_log() {
  _sz=$(wc -c < "$1" 2>/dev/null || echo 0)
  case "$_sz" in ''|*[!0-9]*) _sz=0;; esac
  [ "$_sz" -gt 524288 ] && mv -f "$1" "$1.old" 2>/dev/null || true
}
for _lf in service.log thermal-service.log games-refresh.log encore.log package-watch.log thread-service.log; do
  [ -f "$C/$_lf" ] && rotate_log "$C/$_lf"
done
# Runtime services are post-boot only and never restart the vendor HAL.
for i in $(seq 1 120); do
 [ "$(getprop sys.boot_completed)" = 1 ] && break
 sleep 1
done
[ "$(getprop sys.boot_completed)" = 1 ] || { echo 'STARTUP_FAILED boot timeout' > "$C/status"; exit 1; }
# Poll for frequency interface readiness instead of fixed delay.
_ready=0
for _try in $(seq 1 50); do
  "$MODPATH/bin/pixel-control" probe >/dev/null 2>&1 && { _ready=1; break; }
  sleep 0.5
done
[ "$_ready" = 1 ] || sleep 5
[ -f "$MODPATH/disable" ] && exit 0
[ -f "$MODPATH/remove" ] && exit 0
[ -f "$MODPATH/update" ] && exit 0
case "$(getprop ro.build.version.sdk)" in 37|38) ;; *) echo 'STARTUP_FAILED Android SDK mismatch' > "$C/status"; exit 1 ;; esac
# KernelSU removes customize.sh and README.md after installation. SHA256SUMS
# covers only persistent runtime files; INSTALL_SHA256SUMS is used by customize.sh.
if ! (cd "$MODPATH" && sha256sum -c SHA256SUMS) > "$C/startup-check.log" 2>&1; then
 echo 'STARTUP_FAILED runtime checksum; see startup-check.log' > "$C/status"
 exit 1
fi
# Thermal verification is one-shot and independent of the scheduling pause.
if [ -x "$MODPATH/thermal-service.sh" ]; then
  "$MODPATH/thermal-service.sh" >> "$C/thermal-service.log" 2>&1 &
fi
[ -f "$C/pause" ] && exit 0
# A separate shell waits for the controller and recovers its journal if it crashes.
"$MODPATH/bin/pixel-control" run >> "$C/service.log" 2>&1 &
PID=$!
THREAD_PID=
WATCH_PID=
# The old guardian has an independent FPS inference/boost loop. Do not run
# that loop alongside the upstream bridge during this experiment.
if [ ! -x "$MODPATH/bin/pixel-fas-rs-bridge" ] && [ -x "$MODPATH/thread/service.sh" ]; then
  "$MODPATH/thread/service.sh" >> "$C/thread-service.log" 2>&1 &
  THREAD_PID=$!
fi
if [ -x "$MODPATH/package-watch.sh" ] && [ -d /data/app ]; then
  "$MODPATH/package-watch.sh" >> "$C/package-watch.log" 2>&1 &
  WATCH_PID=$!
fi
trap 'kill -TERM "$PID" 2>/dev/null; [ -n "$THREAD_PID" ] && kill -TERM "$THREAD_PID" 2>/dev/null; [ -n "$WATCH_PID" ] && kill -TERM "$WATCH_PID" 2>/dev/null; wait "$PID" 2>/dev/null; [ -n "$THREAD_PID" ] && wait "$THREAD_PID" 2>/dev/null; [ -n "$WATCH_PID" ] && wait "$WATCH_PID" 2>/dev/null; "$MODPATH/bin/pixel-control" restore >> "$C/service.log" 2>&1' EXIT INT TERM
wait "$PID"
RESULT=$?
trap - EXIT INT TERM
[ -n "$THREAD_PID" ] && kill -TERM "$THREAD_PID" 2>/dev/null
[ -n "$THREAD_PID" ] && wait "$THREAD_PID" 2>/dev/null
[ -n "$WATCH_PID" ] && kill -TERM "$WATCH_PID" 2>/dev/null
[ -n "$WATCH_PID" ] && wait "$WATCH_PID" 2>/dev/null
"$MODPATH/bin/pixel-control" restore >> "$C/service.log" 2>&1
echo "controller_exit=$RESULT" >> "$C/service.log"
# No restart loop: a failing backend stays off until manually resumed/rebooted.
