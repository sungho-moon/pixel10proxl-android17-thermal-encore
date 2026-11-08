#!/system/bin/sh
MODPATH=${0%/*}
C=/data/adb/.config/encore_pixel_cp41
wait_controller_stop() {
 PID=$(cat "$C/controller.pid" 2>/dev/null)
 if [ -n "$PID" ] && [ "$(readlink /proc/$PID/exe 2>/dev/null)" = "$MODPATH/bin/pixel-control" ]; then
  for _i in $(seq 1 50); do
   [ -d "/proc/$PID" ] || break
   sleep 0.1
  done
 fi
}
if [ -f "$C/pause" ]; then
 wait_controller_stop
 rm -f "$C/pause"
 echo "Resuming Encore Pixel (polling for service readiness)."
 nohup sh "$MODPATH/service.sh" >/dev/null 2>&1 &
else
 touch "$C/pause"
 PID=$(cat "$C/controller.pid" 2>/dev/null)
 if [ -n "$PID" ] && [ "$(readlink /proc/$PID/exe 2>/dev/null)" = "$MODPATH/bin/pixel-control" ]; then
  kill -TERM "$PID"
  wait_controller_stop
 fi
 echo "Paused. Game frequency requests restored. Tap Action again to resume."
fi
cat "$C/status" 2>/dev/null
