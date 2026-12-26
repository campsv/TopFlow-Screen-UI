#!/bin/sh
# 换回安装前的屏幕程序和界面。在设备上用 root 运行：sh restore.sh
DIR="${DEVUI_DIR:-/data/plugins/zwrt-devui}"
HERE="$(cd "$(dirname "$0")" && pwd)"
BAK="$DIR/before-plan-a"
. "$HERE/common.sh"
[ -x "$BAK/zwrt-devui" ] && [ -d "$BAK/ui" ] || { echo "未找到备份（$BAK），未做任何修改。" >&2; exit 1; }
# 关掉的卡重新打开，网络模式恢复成原来的
wget -q -T 3 -O /dev/null --post-data='{"on":false}' http://127.0.0.1:9470/dev/guard 2>/dev/null && sleep 4
for i in 2 3 4; do for v in "" _6; do ubus call "network.interface.zte_mwan$i$v" up '{}' >/dev/null 2>&1; done; done
[ ! -f "$DATA/scripts/proxy_off.sh" ] || sh "$DATA/scripts/proxy_off.sh" >/dev/null 2>&1
stop_linkd
[ ! -f "$DATA/scripts/fota.sh" ] || TOPFLOW_UI_DIR="$DATA" sh "$DATA/scripts/fota.sh" off >/dev/null 2>&1      # 中兴的系统更新恢复成安装前的设置
[ ! -f "$DATA/scripts/nwinfo.sh" ] || TOPFLOW_UI_DIR="$DATA" sh "$DATA/scripts/nwinfo.sh" undo >/dev/null 2>&1    # 中兴读信号的服务恢复原来的设置
rm -f /etc/rc.d/S21topflow-guard /etc/init.d/topflow-guard          # 严格模式的开机保护
# 上网时间、广告拦截、分流、按卡出网留下的规则一起拿走，不用等重启
for ipt in iptables ip6tables; do for t in filter nat mangle; do
    for c in TFCARE TFDNS TFHDNS TFDNS_IN TFDNS6 TFBAL TFBALF TFBALN TFBAL6 TFLAN TFLANH TFLAN6 TFLIM TFLIM6 TFSELF TFWAN TFSVC; do
        $ipt -t $t -S 2>/dev/null | grep -- "-j $c\( \|\$\)" | grep '^-A' | sed 's/^-A/-D/' | while read -r r; do eval "$ipt -t $t $r" 2>/dev/null; done
        $ipt -t $t -F $c 2>/dev/null; $ipt -t $t -X $c 2>/dev/null
    done
done; done
for p in 84 91 92 93 96; do while ip rule del pref $p 2>/dev/null; do :; done; done
for t in 5260 5261 5262 5270 5271 5272; do ip route flush table $t 2>/dev/null; done
[ ! -f /tmp/topflow-lan-shaped ] || { tc qdisc del dev br-lan root; tc qdisc del dev br-lan ingress; rm -f /tmp/topflow-lan-shaped; } 2>/dev/null     # 设备限速
[ -f /tmp/topflow-block.pid ] && kill "$(cat /tmp/topflow-block.pid)" 2>/dev/null; rm -f /tmp/topflow-block.pid
for t in /dev/V3E1WorkModemttyUSB* /dev/V3E2WorkModemttyUSB*; do [ -c "$t" ] && printf 'AT+CFUN=1\r' > "$t" 2>/dev/null; done     # 关掉的 4G 卡把射频打开
rm -f "$DIR/topflow.conf" "$DATA/topflow.conf"; rm -rf "$DATA/scripts" "$DATA/proxy" "$DATA/bin" "$DATA/admin"; rm -f "$DATA/admin-keys.json" "$DATA/version"; rm -rf "$DATA/update"
if [ -f "$DIR/topflow-look" ]; then       # 我们放的壁纸拿走，原来自己的放回去
    case "$(cat "$DIR/topflow-look")" in 1|2|3|4) rm -f "$DIR/wallpaper.jpg" ;; esac
    [ -f "$DIR/wallpaper-own.jpg" ] && [ ! -f "$DIR/wallpaper.jpg" ] && mv "$DIR/wallpaper-own.jpg" "$DIR/wallpaper.jpg"
    rm -f "$DIR/topflow-look"
fi
put_files "$BAK/zwrt-devui" "$BAK/ui" || { echo "恢复失败，当前程序保持不变。" >&2; exit 1; }
START_AGAIN=1
if restart_devui; then
    rm -rf "$BAK"
    echo "已恢复原来的程序和界面。流量记录保留在 $DATA，不需要时可删除。"
else
    echo "文件已恢复，但屏幕程序未自动启动，请重启设备。备份位于 $BAK。" >&2
    exit 1
fi
