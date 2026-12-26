#!/bin/sh
# 关掉代理，恢复直接上网。代理出问题、家里设备都上不了网时用，不依赖别的程序：
#   adb shell sh /data/topflow_ui/scripts/proxy_off.sh
HOME_DIR="${TOPFLOW_UI_DIR:-/data/topflow_ui}/proxy"; LAN="${PROXY_LAN:-br-lan}"; API="${TOPFLOW_API:-http://127.0.0.1:9470}"
# 服务一次只做一件事，忙的时候回 409：等它做完再发，不然后面几条会丢
post() { t=0; while [ "$t" -lt 30 ]; do [ "$(curl -q -s --noproxy '*' -m 5 -o /dev/null -w '%{http_code}' -X POST -d "$2" "$API$1" 2>/dev/null)" = 409 ] || return 0; sleep 1; t=$((t + 1)); done; }
post /split/strict '{"on":false}'             # 严格模式：先关，不然关掉分流以前会一直断网
post /split/mode '{"mode":"none"}'            # 分流：按去向和平摊都关掉，设置留着
post /proxy/rp/on '{"on":false}'              # 按去向分流（规则留着）
post /proxy/on '{"on":false}'                 # 代理
post /proxy/apps '{"id":"*","to":""}'         # 国外、AI、国内和每类应用各走哪里
p="$(cat "$HOME_DIR/mihomo.pid" 2>/dev/null)"
n=0; while [ "$n" -lt 15 ] && [ -n "$(readlink "/proc/${p:-0}/exe" 2>/dev/null)" ] && curl -q -s --noproxy '*' -m 3 -o /dev/null "$API/proxy" 2>/dev/null; do sleep 1; n=$((n + 1)); done
[ -f "$HOME_DIR/rules.json" ] && sed -i 's/"on":[[:space:]]*true/"on": false/' "$HOME_DIR/rules.json"
[ -f "$HOME_DIR/proxy.json" ] && sed -i -e 's/"on":[[:space:]]*true/"on": false/' -e 's/"strict":[[:space:]]*true/"strict": false/' -e '/"apps":[[:space:]]*{/,/}/d' "$HOME_DIR/proxy.json"
p="$(cat "$HOME_DIR/mihomo.pid" 2>/dev/null)"
case "$(readlink "/proc/${p:-0}/exe" 2>/dev/null)" in *mihomo*) kill "$p"; sleep 1; kill -9 "$p" 2>/dev/null ;; esac
ETC="${GUARD_ETC:-/etc}"; rm -f "$ETC/rc.d/S21topflow-guard" "$ETC/init.d/topflow-guard"; : > "${GUARD_DONE:-/tmp/topflow-guard.done}"      # 严格模式的开机保护
if ! curl -q -s --noproxy '*' -m 3 -o /dev/null "$API/proxy" 2>/dev/null; then           # 服务没在运行：按设备指定的 SIM 卡也由这里拿走
    while ip rule del pref 84 2>/dev/null; do :; done
    for t in 5260 5261 5262; do ip route flush table $t 2>/dev/null; done
    for k in TFLAN TFLANH; do while iptables -D FORWARD -j $k 2>/dev/null; do :; done; iptables -F $k 2>/dev/null; iptables -X $k 2>/dev/null; done
fi
for r in 90 85 80 81 82 93 95 96; do while ip rule del pref $r 2>/dev/null; do :; done; done
while ip -6 rule del pref 90 2>/dev/null; do :; done
for t in 5252 5280 5281 5282; do ip route flush table $t 2>/dev/null; done
while iptables -t nat -D PREROUTING -i "$LAN" -j TFPROXY 2>/dev/null; do :; done
while iptables -D FORWARD -j TFPROXY 2>/dev/null; do :; done
while iptables -D INPUT -j TFPROXY_IN 2>/dev/null; do :; done
while iptables -D OUTPUT -m owner --gid-owner 5252 -j TFSELF 2>/dev/null; do :; done; iptables -F TFSELF 2>/dev/null; iptables -X TFSELF 2>/dev/null      # mihomo 已经停了，不用再拦它
while ip6tables -D INPUT -j TFPROXY_IN 2>/dev/null; do :; done
for c in "iptables -t nat" iptables ip6tables; do for k in TFPROXY TFPROXY_IN; do $c -F $k 2>/dev/null; $c -X $k 2>/dev/null; done; done
echo f > /proc/net/nf_conntrack 2>/dev/null; conntrack -F >/dev/null 2>&1
printf '{"ok":true,"data":{"proxy":"off"},"ts":%s}\n' "$(date +%s)"
