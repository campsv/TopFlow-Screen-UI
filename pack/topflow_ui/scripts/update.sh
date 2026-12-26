#!/bin/sh
# 网页后台的“升级”。由 topflow-linkd 启动，它自己会在中途换成新的，所以这里做到哪一步都写在文件里：
#   update.sh look tgz|tar   看传上来的包（update/pkg），好的就解开放着，等人点“安装”
#   update.sh install - 现在的版本        装上解开的那个
#   update.sh back - 现在的版本           退回上一版（install.sh 每次留下的 update/prev）
DATA="${TOPFLOW_UI_DIR:-/data/topflow_ui}"
U="$DATA/update"
export TF_STEP="$U/step"

# state 文字：running ready done failed undone broken
put() {
    printf 'what=%s\nstate=%s\nfrom=%s\nto=%s\npid=%s\nat=%s\ntext=%s\n' "$WHAT" "$1" "$FROM" "$TO" "$$" "$(date +%s)" "$2" > "$U/state.new" && mv "$U/state.new" "$U/state"
    rm -f "$TF_STEP"
}
no() { rm -rf "$U/pkg" "$U/new" "$U/list"; put failed "$1"; exit 1; }

look() {
    z=; [ "$1" = tgz ] && z=z
    put running "正在检查安装包"
    rm -rf "$U/new"
    tar -t${z}f "$U/pkg" > "$U/list" 2>/dev/null && [ -s "$U/list" ] || no "安装包不完整，或者不是 TopFlow 的安装包。请重新下载再试"
    top="$(head -n 1 "$U/list" | cut -d/ -f1)"
    case "$top" in
        *-source) no "这是源码包。请选名字里没有 source 的那个" ;;
        topflow-screen-[0-9]*) ;;
        *) no "这不是 TopFlow 的安装包" ;;
    esac
    TO="${top#topflow-screen-}"
    case "$TO" in *[!0-9A-Za-z.-]*) TO=; no "这不是 TopFlow 的安装包" ;; esac
    # 只收一个文件夹里的普通文件：没有往外走的路径，也没有链接
    awk -v t="$top/" 'index($0, t) != 1 || $0 ~ /(^|\/)\.\.(\/|$)/ { b = 1 } END { exit b }' "$U/list" || no "安装包里的文件不对，没有装"
    tar -tv${z}f "$U/pkg" 2>/dev/null | grep -qE '^[^d-]| -> | link to ' && no "安装包里的文件不对，没有装"
    rm -f "$U/list"
    put running "正在解开安装包"
    mkdir -p "$U/new" && tar -x${z}f "$U/pkg" -C "$U/new" 2>/dev/null || no "解不开安装包，存储空间可能不够"
    rm -f "$U/pkg"
    P="$U/new/$top"
    for f in install.sh common.sh zwrt-devui topflow-linkd ui/00-home.html topflow_ui/config.json; do [ -f "$P/$f" ] || no "安装包里少了 $f"; done
    grep -q '^keep_now()' "$P/common.sh" || no "$TO 太旧，不能从网页装。要装它请用数据线"
    chmod 755 "$P/topflow-linkd"
    "$P/topflow-linkd" --version 2>/dev/null | grep -q '^topflow-linkd ' || no "安装包里的程序在这台设备上运行不了"
    put ready ""
}

# go 安装包的文件夹：结果写进 state，返回 install.sh 的退出码
go() {
    put running "正在准备"; sleep 1                      # 让网页先收到回答，服务一会儿就要换掉
    sh "$1/install.sh" > "$U/log" 2>&1 < /dev/null; r=$?
    why="$(sed -n -e 's/^安装未执行：//p' -e 's/^没有安装：//p' "$U/log" | tail -n 1)"          # 7.20 起换过说法，旧安装包里还是后一种
    first="$(grep -E '未正常运行|无法写入|无法替换|没有正常运行|写不进|换不了' "$U/log" | head -n 1)"
    case "$r" in
        0) put done "" ;;
        1) put failed "${why:-没有装，什么都没改}" ;;
        2) put undone "${first:-新版本没有正常运行}" ;;
        *) put broken "${why:-中途停了}" ;;
    esac
    return "$r"
}

main() {
    WHAT="$1"; FROM="$3"; TO=
    mkdir -p "$U" && chmod 700 "$U" || exit 1
    echo $$ > /sys/fs/cgroup/cgroup.procs 2>/dev/null      # 屏幕程序重启时不要连它一起结束
    case "$1" in
        look) look "$2" ;;
        install)
            P=; for d in "$U/new"/topflow-screen-*; do [ -f "$d/install.sh" ] && P="$d"; done
            [ -n "$P" ] || no "还没有传安装包"
            TO="${P##*/topflow-screen-}"
            go "$P"; r=$?
            rm -rf "$U/new"; exit "$r" ;;
        back)
            [ -f "$U/prev/install.sh" ] || no "没有留着上一版"
            TO="$(head -n 1 "$U/prev/VERSION")"
            rm -rf "$U/run"; mv "$U/prev" "$U/run" || no "没有退回，什么都没改"
            go "$U/run"; r=$?
            if [ "$r" = 0 ]; then rm -rf "$U/run"; else rm -rf "$U/prev"; mv "$U/run" "$U/prev"; fi
            exit "$r" ;;
        *) echo "update.sh look|install|back" >&2; exit 1 ;;
    esac
}
main "$@"
exit
