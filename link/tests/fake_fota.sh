#!/bin/sh
# 代替 scripts/fota.sh 给界面测试用：记住开关，fota.now 里可以放要它说的那几项。放到 LINK_HOME/scripts/ 里
H="${TOPFLOW_UI_DIR:?}"; echo "$1" >> "$H/fota.log"; b=true; [ "$1" = on ] || b=false
d="\"mode\":$b,\"poll\":$b,\"hosts\":$b,\"installing\":false,\"package\":false"; [ ! -s "$H/fota.now" ] || d="$(cat "$H/fota.now")"
echo "{\"ok\":true,\"data\":{$d,\"removed\":0},\"ts\":1}"
