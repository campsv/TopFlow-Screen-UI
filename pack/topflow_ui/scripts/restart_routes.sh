#!/bin/sh
# 重新整理三张卡的上网线路，会断网几秒：restart_routes.sh yes
. "$(dirname "$0")/lib.sh"
[ "$1" = yes ] || fail "会断网，确定就运行 restart_routes.sh yes"
run /dev/routes "{}" 120
