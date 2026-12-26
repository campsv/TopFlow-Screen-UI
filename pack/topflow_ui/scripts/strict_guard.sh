#!/bin/sh
# 严格模式的开机保护：从系统启动到分流开始运行，家里的设备不能上网，不会先从别的 SIM 卡出去。
# 严格模式打开、并且指定了 SIM 卡时，服务把这个文件放到 /etc/init.d；关掉就拿走。平常不用手动运行。
#   strict_guard.sh on | off      放上、拿走
#   strict_guard.sh boot          系统启动时由 /etc/rc.d 运行
ETC="${GUARD_ETC:-/etc}"; DONE="${GUARD_DONE:-/tmp/topflow-guard.done}"; LAN="${PROXY_LAN:-br-lan}"
HOME_DIR="${TOPFLOW_UI_DIR:-/data/topflow_ui}"; INIT="$ETC/init.d/topflow-guard"; RC="$ETC/rc.d/S21topflow-guard"

# 名字和服务里（proxy.c 的 wire）用的一样：服务启动后直接接手，关掉时也由它一起拿走
shut() {
    r="$(ip rule show 2>/dev/null)"
    for lan in "80 10.0.0.0/8" "81 172.16.0.0/12" "82 192.168.0.0/16"; do
        case "$r" in *"${lan%% *}:"*) ;; *) ip rule add pref "${lan%% *}" iif "$LAN" to "${lan#* }" lookup main 2>/dev/null ;; esac
    done
    ip route show table 5252 2>/dev/null | grep -q '^unreachable default' || ip route add unreachable default metric 9999 table 5252 2>/dev/null
    echo "$r" | grep -q '^90:' || ip rule add pref 90 iif "$LAN" lookup 5252 2>/dev/null
    [ ! -f /proc/net/if_inet6 ] || ip -6 rule show 2>/dev/null | grep -q '^90:' || ip -6 rule add pref 90 iif "$LAN" unreachable 2>/dev/null
    # 网址也先不查：转到分流的端口，它还没运行，会马上回绝
    iptables -t nat -C PREROUTING -i "$LAN" -j TFPROXY 2>/dev/null && return
    iptables -t nat -N TFPROXY 2>/dev/null; iptables -t nat -F TFPROXY 2>/dev/null
    for p in udp tcp; do iptables -t nat -A TFPROXY -p $p --dport 53 -j REDIRECT --to-ports 7874 2>/dev/null; done
    iptables -t nat -I PREROUTING 1 -i "$LAN" -j TFPROXY 2>/dev/null
}
open_() {
    for p in 90 80 81 82; do while ip rule del pref $p 2>/dev/null; do :; done; done
    while ip -6 rule del pref 90 2>/dev/null; do :; done
    ip route flush table 5252 2>/dev/null
    while iptables -t nat -D PREROUTING -i "$LAN" -j TFPROXY 2>/dev/null; do :; done
    iptables -t nat -F TFPROXY 2>/dev/null; iptables -t nat -X TFPROXY 2>/dev/null
}

case "$1" in
on)
    [ -d "$ETC/init.d" ] && [ -d "$ETC/rc.d" ] || exit 1
    cp "$0" "$INIT.new" && chmod 755 "$INIT.new" && mv "$INIT.new" "$INIT" && ln -sf ../init.d/topflow-guard "$RC" && sync ;;
off)
    rm -f "$RC" "$INIT" "$INIT.new"; sync ;;
boot|start)
    shut
    # 网络和防火墙启动时会清掉别人的规则：每秒看一次，直到服务接手，最多 5 分钟，之后保持断网
    (
        n=0
        while [ "$n" -lt 300 ] && [ ! -f "$DONE" ]; do
            sleep 1; n=$((n + 1))
            if [ "$n" -ge "${GUARD_GRACE:-60}" ] && [ ! -f "$HOME_DIR/scripts/strict_guard.sh" ]; then     # 退回了旧版，或换回了原来的程序：不再需要
                open_; rm -f "$RC" "$INIT"; exit 0
            fi
            [ -f "$DONE" ] || shut
        done
    ) >/dev/null 2>&1 &
    ;;
esac
