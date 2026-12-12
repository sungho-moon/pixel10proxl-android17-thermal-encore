#!/system/bin/sh
VER=$(sed -n 's/^version=//p' "$MODPATH/module.prop")
ui_print "Encore Pixel Tensor $VER (Android 17/18)"
case "$(getprop ro.build.version.sdk)" in 37|38) ;; *) abort "需要 Android 17/18 (SDK 37-38) / Android 17/18 required" ;; esac
[ "$ARCH" = arm64 ] || abort "需要 arm64 架构 / arm64 required"
C=/data/adb/.config/encore_pixel_cp41
mkdir -p "$C"
chmod 700 "$C"
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm_recursive "$MODPATH/bin" 0 0 0755 0755
set_perm_recursive "$MODPATH/thread/bin" 0 0 0755 0755
set_perm_recursive "$MODPATH/tools" 0 0 0755 0755
set_perm "$MODPATH/thread/service.sh" 0 0 0755
for s in service.sh post-fs-data.sh thermal-service.sh action.sh uninstall.sh ui-state.sh ui-write.sh refresh-games.sh package-event.sh package-watch.sh; do set_perm "$MODPATH/$s" 0 0 0755; done
set_perm "$MODPATH/fps-presets.conf" 0 0 0644
rm -f "$MODPATH/auto-game.sh" "$C/auto-game.log" "$C/auto-game-service.log" "$C"/installed-packages.*
rm -rf "$C/.pkg-refresh.lock" "$C/ui-write-lock"
if ! (cd "$MODPATH" && sha256sum -c INSTALL_SHA256SUMS >/dev/null 2>&1); then
  abort "文件校验失败 / Checksum verification failed"
fi
ui_print "- 文件校验通过 / Checksum OK"
# Older Encore builds used skip_mount because they had no vendor overlay.
rm -f "$MODPATH/skip_mount"
for f in config.json device_mitigation.json default_cpu_gov; do
 [ -f "$C/$f" ] || cp "$MODPATH/defaults/$f" "$C/$f"
done
[ -f "$C/fas-targets.conf" ] || : > "$C/fas-targets.conf"
chmod 600 "$C/fas-targets.conf"
[ -f "$C/fas-modes.conf" ] || printf '# <package> powersave|balance|performance\n' > "$C/fas-modes.conf"
chmod 644 "$C/fas-modes.conf"

select_thermal_mode() {
  choice_file="$C/.thermal-choice.$$"
  rm -f "$choice_file"
  ui_print ""
  ui_print "- 温控模式 / Thermal Mode (5s 默认放宽 / default: Relaxed)"
  ui_print "  [音量+ / Vol+] 放宽温控 (推荐) / Relaxed (Recommended)"
  ui_print "  [音量- / Vol-] 原厂温控 / Stock"

  thermal_choice=relaxed
  getevent -ql > "$choice_file" 2>/dev/null &
  reader=$!
  ticks=0
  chosen=0
  while [ "$ticks" -lt 50 ]; do
    sleep 0.1
    while IFS= read -r event; do
      case "$event" in
        *KEY_VOLUMEUP*DOWN*) thermal_choice=relaxed; chosen=1; break ;;
        *KEY_VOLUMEDOWN*DOWN*) thermal_choice=stock; chosen=1; break ;;
      esac
    done < "$choice_file"
    [ "$chosen" = 1 ] && break
    ticks=$((ticks + 1))
  done
  kill "$reader" 2>/dev/null || true
  wait "$reader" 2>/dev/null || true
  rm -f "$choice_file"

  thermal_tmp="$C/thermal-relaxed.new.$$"
  if [ "$thermal_choice" = relaxed ]; then
    printf '1\n' > "$thermal_tmp"
    ui_print "  -> 放宽温控 / Relaxed"
  else
    printf '0\n' > "$thermal_tmp"
    ui_print "  -> 原厂温控 / Stock"
  fi
  chmod 600 "$thermal_tmp"
  mv -f "$thermal_tmp" "$C/thermal-relaxed"
  rm -f "$C/thermal-disabled" "$C/thermal-quarantined"
}
select_thermal_mode
[ -d "$MODPATH/state" ] || mkdir -p "$MODPATH/state"
[ -d "$MODPATH/profiles" ] || mkdir -p "$MODPATH/profiles"
[ -d "$MODPATH/system/vendor/etc" ] || mkdir -p "$MODPATH/system/vendor/etc"
rm -f "$MODPATH/state/config.env" "$MODPATH/state/expected.env" "$MODPATH/state/runtime.env" \
  "$MODPATH/state/pending-boot" "$MODPATH/state/applied-mode" "$MODPATH/state/blocked-reason" \
  "$MODPATH/system/vendor/etc"/thermal_info_config*.json
[ -f "$C/gamelist.json" ] || printf '{}\n' > "$C/gamelist.json"
"$MODPATH/refresh-games.sh" install >/dev/null 2>&1 || abort "游戏列表刷新失败 / Game list refresh failed"
GAME_OUT=$("$MODPATH/bin/encored" check_gamelist 2>&1) || abort "游戏列表无效 / Invalid game list"
GAME_COUNT=$(printf '%s\n' "$GAME_OUT" | sed -n 's/^Registered games: //p')
ui_print "- 已登记游戏 / Registered games: ${GAME_COUNT:-0}"
if ! "$MODPATH/bin/pixel-control" probe >/dev/null 2>&1; then
  [ -f "$C/controller.log" ] && tail -n 5 "$C/controller.log"
  abort "频率接口检查失败 / Frequency interface check failed"
fi
ui_print "- 频率接口就绪 / Frequency interfaces OK"
if [ "$thermal_choice" = relaxed ] && [ ! -e /data/adb/metamodule ]; then
  ui_print "! 提示：请安装 Metamodule (meta-overlayfs/hybrid_mount) 以挂载温控"
  ui_print "! Tip: Install a Metamodule (meta-overlayfs/hybrid_mount) for thermal mount"
fi
ui_print ""
ui_print "- 安装完成，请停用其他温控/调度模块并重启"
ui_print "- Done. Disable other thermal/scheduler modules, then reboot"
ui_print "- 首次打开 WebUI 可选择语言并调整设置 / Open WebUI to pick language & settings"
