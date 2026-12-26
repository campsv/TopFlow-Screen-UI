#!/bin/sh
# 安装 TopFlow 屏幕界面（方案 A）：换掉 zwrt-devui 的程序和界面。在设备上用 root 运行：
#   sh install.sh
# 先在设备上自检，再备份、替换、重启屏幕程序；新程序没能正常跑起来会自动换回原来的。
# 退出码：0 装好了，1 什么都没改，2 没装成、已换回，3 换回也没成
DIR="${DEVUI_DIR:-/data/plugins/zwrt-devui}"
HERE="$(cd "$(dirname "$0")" && pwd)"
BAK="$DIR/before-plan-a"
. "$HERE/common.sh"
die() { echo "安装未执行：$1" >&2; exit 1; }

[ -f "$HERE/ui/00-home.html" ] && [ -f "$HERE/zwrt-devui" ] && [ -f "$HERE/topflow-linkd" ] && [ -f "$HERE/topflow_ui/config.json" ] || die "安装包不完整"
[ -x "$DIR/zwrt-devui" ] && [ -d "$DIR/ui" ] || die "还没装 zwrt-devui（$DIR）。请先按 README 装好它"
[ -n "$(devui_pid)" ] || die "zwrt-devui 没有在运行。先让它正常显示，再来安装"

need=$(( $(du -sk "$HERE/zwrt-devui" "$HERE/topflow-linkd" "$HERE/ui" | awk '{s+=$1} END{print s}') * 2 + $(du -sk "$HERE/topflow_ui" | awk '{print $1}') + $(du -sk "$DIR/zwrt-devui" "$DIR/ui" "$DATA/admin" "$DATA/proxy/rules" 2>/dev/null | awk '{s+=$1} END{print s}') + 4096 ))
free=$(df -k "$DIR" | awk 'END{print $(NF-2)}')
case "$free" in ''|*[!0-9]*) free=$need ;; esac   # 读不出剩余空间就不拦
[ "$free" -ge "$need" ] || die "存储空间不够，需要 ${need} KB，只剩 ${free} KB"

chmod 755 "$HERE/zwrt-devui"
step "正在自检"
"$HERE/zwrt-devui" --check "$HERE/ui" || die "新程序在这台设备上自检没通过，什么都没改"

# 只在第一次备份，重复安装不会用新界面盖掉备份
if [ ! -d "$BAK" ]; then
    rm -rf "$BAK.part"
    mkdir -p "$BAK.part" && cp -a "$DIR/zwrt-devui" "$BAK.part/zwrt-devui" || { rm -rf "$BAK.part"; die "备份失败"; }
    if [ -d "$DIR/ui-before-plan-a" ]; then   # 装过只有界面的第一版：那时的备份才是原来的界面
        cp -a "$DIR/ui-before-plan-a" "$BAK.part/ui" || { rm -rf "$BAK.part"; die "备份失败"; }
    else
        cp -a "$DIR/ui" "$BAK.part/ui" || { rm -rf "$BAK.part"; die "备份失败"; }
    fi
    mv "$BAK.part" "$BAK" || die "备份失败"
    rm -rf "$DIR/ui-before-plan-a"
fi

[ -n "$TF_STEP" ] || rm -f "$DATA/update/state"           # 网页升级上次的结果，不留着
step "正在留一份现在的版本"
had="$(link_version)"
keep_now || { rm -rf "$KEEP"; die "留不下现在的版本，存储空间可能不够"; }

# 换新的。哪一步不成都换回刚才留的那份
fresh() {
    put_data || { echo "无法写入 $DATA" >&2; return 1; }
    stop_linkd
    put_files "$HERE/zwrt-devui" "$HERE/ui" "$HERE/topflow-linkd" || { echo "无法替换文件" >&2; return 1; }
    step "正在重新启动屏幕"
    restart_devui || { echo "新的屏幕程序未正常运行" >&2; return 1; }
    step "正在等服务起来"
    link_ready "$had" || { echo "新的服务未正常运行" >&2; return 1; }
}
echo "安装期间屏幕将短暂黑屏，约 20 秒，请等待“安装完成”提示"
step "正在换上新版本"
if fresh; then
    pack_version "$HERE" > "$DATA/version"; [ -s "$DATA/version" ] || rm -f "$DATA/version"
    rm -rf "$DIR/undo"
    if [ -s "$DATA/version" ] && [ "$(head -n 1 "$KEEP/VERSION")" = "$(cat "$DATA/version")" ] && [ -f "$DATA/update/prev/VERSION" ]; then rm -rf "$KEEP"      # 同一版又装一次：上一版还是原来那个
    elif [ -f "$KEEP/topflow-linkd" ]; then rm -rf "$DATA/update/prev"; mv "$KEEP" "$DATA/update/prev"; else rm -rf "$KEEP"; fi       # 从原厂界面装上来的，用 restore.sh 换回
    # 第一次装 7.7：默认换成玻璃风格（自己设过壁纸的不动）。屏幕上「设置 → 屏幕 → 风格」可以换回经典
    if [ ! -f "$DIR/topflow-look" ] && [ ! -f "$DIR/wallpaper.jpg" ] && [ -f "$DIR/ui/wallpapers/1.jpg" ]; then
        cp "$DIR/ui/wallpapers/1.jpg" "$DIR/wallpaper.jpg.part" && mv "$DIR/wallpaper.jpg.part" "$DIR/wallpaper.jpg" && echo 1 > "$DIR/topflow-look"
    fi
    sync
    echo "安装完成，新界面已启用。如需恢复原程序，请运行：sh restore.sh"
    exit 0
fi
step "没有装成，正在换回原来的版本"
START_AGAIN=1
HERE="$KEEP"
put_data; stop_linkd
if put_files "$KEEP/zwrt-devui" "$KEEP/ui" "$KEEP/topflow-linkd" && restart_devui; then
    link_ready "$had" || echo "原屏幕程序已恢复，服务暂无响应。如持续无响应，请重启设备" >&2
    same_version; rm -rf "$KEEP"; echo "安装失败：已恢复原来的程序和界面" >&2; exit 2
fi
echo "安装失败，且恢复未完成。原文件位于 $KEEP，重启设备前请先复制回原位置" >&2
exit 3
