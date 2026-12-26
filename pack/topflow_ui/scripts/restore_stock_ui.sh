#!/bin/sh
# 把屏幕换回原厂界面，到下次重启为止。单独能用，不依赖别的程序：
#   adb shell sh /data/topflow_ui/scripts/restore_stock_ui.sh
DIR="${DEVUI_DIR:-/data/plugins/zwrt-devui}"
VENDOR="${VENDOR_INIT:-/etc/init.d/zte_topsw_devui}"
OURS="${DEVUI_INIT:-/etc/init.d/zwrt-devui}"
say() { printf '{"ok":%s,%s,"ts":%s}\n' "$1" "$2" "$(date +%s)"; }
[ -x "$VENDOR" ] || { say false '"error":"找不到原厂界面的启动脚本，什么都没改"'; exit 1; }
ours() { for p in $(pidof zwrt-devui 2>/dev/null); do case "$(readlink "/proc/$p/exe" 2>/dev/null)" in "$DIR/zwrt-devui"*) echo "$p" ;; esac; done; }
[ -x "$OURS" ] && "$OURS" stop >/dev/null 2>&1
p="$(ours)"; [ -n "$p" ] && kill $p 2>/dev/null       # 正常退出，守护脚本就不会再拉起它
n=0; while [ -n "$(ours)" ] && [ "$n" -lt 8 ]; do sleep 1; n=$((n + 1)); done
p="$(ours)"; [ -n "$p" ] && kill -9 $p 2>/dev/null
sleep 1
"$VENDOR" start >/dev/null 2>&1
n=0; while [ "$n" -lt 12 ]; do pidof zte_topsw_devui >/dev/null 2>&1 && { say true '"data":{"screen":"stock"}'; exit 0; }; sleep 1; n=$((n + 1)); done
sh "$(dirname "$0")/start_ui.sh" >/dev/null 2>&1     # 原厂的起不来，不要留一块黑屏
say false '"error":"原厂界面没有启动，已经换回新界面"'; exit 1
