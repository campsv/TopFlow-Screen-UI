#!/bin/sh
# 查出口 IP，测到各网站的延迟。网站在 config.json 的 probes 里
. "$(dirname "$0")/lib.sh"
run /dev/exit "{}" 30 /dev/exit
