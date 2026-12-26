#!/bin/sh
# 从原厂界面换到新界面
DIR="${DEVUI_DIR:-/data/plugins/zwrt-devui}"
OURS="${DEVUI_INIT:-/etc/init.d/zwrt-devui}"
say() { printf '{"ok":%s,%s,"ts":%s}\n' "$1" "$2" "$(date +%s)"; }
run() { for p in $(pidof zwrt-devui 2>/dev/null); do case "$(readlink "/proc/$p/exe" 2>/dev/null)" in "$DIR/zwrt-devui"*) return 0 ;; esac; done; return 1; }
run && { say true '"data":{"screen":"topflow"}'; exit 0; }
if [ -x "$OURS" ] && "$OURS" enabled 2>/dev/null; then "$OURS" start >/dev/null 2>&1; elif [ -f "$DIR/start.sh" ]; then sh "$DIR/start.sh" >/dev/null 2>&1; else say false '"error":"没有找到新界面"'; exit 1; fi
n=0; while [ "$n" -lt 20 ]; do run && { say true '"data":{"screen":"topflow"}'; exit 0; }; sleep 1; n=$((n + 1)); done
say false '"error":"新界面没有启动"'; exit 1
