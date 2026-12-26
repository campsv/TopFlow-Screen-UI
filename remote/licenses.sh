#!/bin/bash
# licenses.sh 编好的topflow-remote > 许可证.txt    编进去的每个 Go 模块的许可证
set -e
cd "$(dirname "$0")"
M="$(go env GOMODCACHE)"
echo "topflow-remote 用到的 Go 模块和它们的许可证"
echo; echo "==== Go 标准库"; cat "$(go env GOROOT)/LICENSE"
go version -m "$1" | awk '$1 == "dep" { print $2, $3 }' | while read -r m v; do
    d="$M/$(echo "$m" | sed 's/[A-Z]/!\l&/g')@$v"; n=0
    for f in "$d"/LICENSE* "$d"/COPYING* "$d"/NOTICE*; do [ -f "$f" ] || continue; echo; echo "==== $m $v ($(basename "$f"))"; cat "$f"; n=1; done
    [ "$n" = 1 ] || echo "没有许可证文件：$m $v" >&2
done
