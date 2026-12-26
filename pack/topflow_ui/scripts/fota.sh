#!/bin/sh
# 阻止中兴的系统在线更新（FOTA）：更新会换掉系统，TopFlow 和 root 可能一起没了。
#   fota.sh on      关掉自动更新和定时查询，升级服务器的名字指到无效地址，删掉已下载、还没安装的更新包
#   fota.sh off     换回 on 以前的样子
#   fota.sh state   只看
# 都可以重复运行；topflow-linkd 开机时和每 10 分钟运行一次 on，restore.sh 运行 off。TopFlow 自己的更新不走这里。
# 原厂的 zte_dm 服务不停：停了它，U60 Pro 上开机同步和拨号会坏。已经开始安装的更新不动：装到一半打断更危险。
. "$(dirname "$0")/lib.sh"
HOSTS="${FOTA_HOSTS:-/etc/hosts}"
CACHE="${FOTA_CACHE:-/cache}"
BUSY="${FOTA_BUSY:-/tmp/fota_install_processing}"
OLD="${TOPFLOW_UI_DIR:-/data/topflow_ui}/fota.old"         # on 以前的两个开关，一行一个；- 是原来没有
TAG="# topflow-fota"
C=zwrt_zte_dm.dm_update
# zte_dm 里写着的升级服务器（中国、加拿大、欧洲、国际）和下载服务器；dmas、dmas6、dmin 是真机上的 zte_dm 里查到的
SERVERS="dmcn.ztems.com dmcan.ztems.com dmcan6.ztems.com dmeu.ztems.com dmeu6.ztems.com dms.ztems.com dms6.ztems.com dl14.ztems.com dmas.ztems.com dmas6.ztems.com dmin.ztems.com"

val() { uci -q get "$C.$1"; }
put() { if [ "$2" = - ]; then uci -q delete "$C.$1"; else uci -q set "$C.$1=$2"; fi; uci -q commit zwrt_zte_dm; }
stage() { ubus -t 5 call zwrt_zte_dm get_update_info '{}' 2>/dev/null | sed -n 's/.*"current_upgrade_state"[: ]*"\([^"]*\)".*/\1/p'; }
packs() { for f in "$CACHE"/delta*; do [ -f "$f" ] && echo "$f"; done; }
installing() { [ -e "$BUSY" ] || [ "$(stage)" = fota_upgrade ]; }

# 自动更新的开关：先走原厂接口，它自己会存；没改成再直接改设置。漫游和安装时间照抄现在的
mode() {
    [ "$(val dm_update_mode)" != "$1" ] || return 0
    roam="$(val dm_update_roam_permission)"; at="$(val dm_install_time | tr -d '"\\')"
    [ "$1" = - ] || ubus -t 5 call zwrt_zte_dm set_update_mode "{\"dm_update_mode\":\"$1\",\"dm_update_roam_permission\":\"${roam:-1}\",\"dm_install_time\":\"$at\"}" >/dev/null 2>&1
    [ "$(val dm_update_mode)" = "$1" ] || put dm_update_mode "$1"
}

# 不用 0.0.0.0：那会连到设备自己。写在旁边再换上去，别的行不动（awk 会补上最后一行缺的换行）
lines() { for s in $SERVERS; do echo "255.255.255.255 $s $TAG"; echo "::ffff:255.255.255.255 $s $TAG"; done; }
hosts() {
    [ -f "$HOSTS" ] || return 1
    { awk -v t="$TAG" 'substr($0, length($0) - length(t) + 1) != t' "$HOSTS" && { [ "$1" != on ] || lines; }; } > "$HOSTS.topflow" || { rm -f "$HOSTS.topflow"; return 1; }
    if cmp -s "$HOSTS.topflow" "$HOSTS"; then rm -f "$HOSTS.topflow"; return 0; fi
    chmod 644 "$HOSTS.topflow" && mv "$HOSTS.topflow" "$HOSTS"
}
blocked() { [ "$(grep -c "$TAG\$" "$HOSTS" 2>/dev/null)" = "$(lines | wc -l | tr -d ' ')" ]; }

state() {
    a=false; p=false; h=false; i=false
    [ "$(val dm_update_mode)" != 0 ] || a=true
    [ "$(val TURNOFFPOLLING)" != 1 ] || p=true
    ! blocked || h=true
    ! installing || i=true
    ok "{\"mode\":$a,\"poll\":$p,\"hosts\":$h,\"installing\":$i,\"package\":$([ -n "$(packs)" ] && echo true || echo false),\"removed\":${gone:-0}}"
}

command -v uci >/dev/null 2>&1 && uci -q get "$C" >/dev/null || fail "系统没有中兴更新服务"
case "$1" in
on)
    if [ ! -s "$OLD" ]; then
        m="$(val dm_update_mode)"; p="$(val TURNOFFPOLLING)"
        { echo "${m:--}"; echo "${p:--}"; } > "$OLD.new" && mv "$OLD.new" "$OLD" || fail "无法保存原设置"
    fi
    mode 0
    [ "$(val TURNOFFPOLLING)" = 1 ] || put TURNOFFPOLLING 1
    hosts on
    if [ -n "$(packs)" ] && ! installing; then
        ubus -t 5 call zwrt_zte_dm cancel_download '{}' >/dev/null 2>&1
        gone=0; for f in $(packs); do rm -f "$f" && gone=$((gone + 1)); done
    fi
    state ;;
off)
    hosts off
    if [ -s "$OLD" ]; then
        mode "$(sed -n 1p "$OLD")"
        p="$(sed -n 2p "$OLD")"; [ "$(val TURNOFFPOLLING)" = "$p" ] || put TURNOFFPOLLING "${p:--}"
        rm -f "$OLD"
    fi
    state ;;
state) state ;;
*) fail "用法：fota.sh on、off 或 state" ;;
esac
