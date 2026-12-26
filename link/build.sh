#!/bin/bash
# build.sh host 输出文件 [额外参数]   电脑上测试用（可以换成模拟的基带和 curl）
# build.sh device 输出文件             设备上用，需要 zig（ZIG 指定命令，例如 "python3 -m ziglang"）
set -e
cd "$(dirname "$0")"
kind="$1"; out="$2"; shift 2
SRC="src/main.c src/admin.c src/rp.c src/probe.c src/probe4g.c src/esim.c src/dev.c src/life.c src/cfg.c src/sta.c src/proxy.c src/lan.c src/split.c src/care.c src/sms.c src/modnet.c src/remote.c src/stats.c src/speed.c src/net.c src/guard.c src/qmi.c src/uicc4.c third_party/cjson/cJSON.c third_party/cjson-ext/cJSON_ex.c $(ls third_party/euicc/*.c)"
FLAGS="-std=gnu11 -O2 -Werror=implicit-function-declaration -Wall -Wextra -Wno-format-nonliteral -Wno-format-security -Wno-unused-parameter -Isrc -Ithird_party -Ithird_party/cjson -Ithird_party/euicc"
if [ "$kind" = device ]; then ${ZIG:-zig} cc -target aarch64-linux-musl -static -s $FLAGS "$@" $SRC -o "$out" -lpthread -lm
else gcc -DLINK_TEST -g $FLAGS "$@" $SRC -o "$out" -lpthread -lm; fi
