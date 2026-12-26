#!/bin/bash
# 设备上的脚本，对着模拟的设备跑一遍：每个都要输出一行正确的 JSON
cd "$(dirname "$0")"; T=$(mktemp -d); S=../../pack/topflow_ui/scripts; [ -d $S ] || S=../../../pack/topflow_ui/scripts
python3 sim_card.py $T 29660 & A=$!; sleep 1
printf '#!/bin/sh\nexit 0\n' > $T/mwan3; chmod 755 $T/mwan3
LINK_QMI_DIR=$T LINK_DATAD=29660 LINK_DATAD_LAN=29660 LINK_DIR=$T LINK_HOME=$T LINK_QUICK=1 LINK_MWAN3=$T/mwan3 LINK_EXIT_URL=http://127.0.0.1:29660/exit "$1" 29670 & B=$!; sleep 2
export TOPFLOW_API=http://127.0.0.1:29670; bad=0
try() { r="$(dash "$S/$1.sh" $2 2>&1)"; echo "$r" | python3 -c '
import json,sys
t=sys.stdin.read().strip(); j=json.loads(t); assert "\n" not in t and j["ts"]>1e9 and j["ok"]==(sys.argv[1]=="1") and (not j["ok"] or sys.argv[2] in json.dumps(j["data"],ensure_ascii=False)) and (j["ok"] or j["error"]),t' "$3" "$4" 2>/dev/null && echo "通过 $1 $2" || { echo "失败 $1 $2: $r"; bad=$((bad+1)); }; }
try status "" 1 battery_percent; try ledger "" 1 4G1; try events "" 1 cells; try exit_check "" 1 203.0.113.9; try redial "" 0; try redial yes 1; try restart_routes yes 1; try restart_routes "" 0
try restore_stock_ui "" 0      # 这里没有原厂界面：什么都不动
mkdir -p $T/f; printf '#!/bin/sh\n[ "$1" = start ] && { cp /bin/sleep '$T'/f/zte_topsw_devui; '$T'/f/zte_topsw_devui 20 & }\nexit 0\n' > $T/vendor; chmod 755 $T/vendor
export VENDOR_INIT=$T/vendor DEVUI_DIR=$T/none DEVUI_INIT=$T/none/x; try restore_stock_ui "" 1 stock; pkill -f $T/f/zte_topsw_devui
# 严格模式的开机保护：清掉的规则一秒内补上，接手后停，退回旧版后自己撤掉
mkdir -p $T/etc/init.d $T/etc/rc.d $T/home/scripts; cp $S/strict_guard.sh $T/home/scripts/; export T; unshare -n bash guard_test.sh || bad=$((bad + 1))
kill $B; wait $B 2>/dev/null; try status "" 0; kill $A; rm -rf $T; echo "失败 $bad"; exit $bad
