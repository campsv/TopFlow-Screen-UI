#!/bin/sh
# 重拨 5G 射频，会断网十几秒。要写 yes 才执行：redial.sh yes
. "$(dirname "$0")/lib.sh"
[ "$1" = yes ] || fail "会断网，确定就运行 redial.sh yes"
run /dev/redial "{}" 120
