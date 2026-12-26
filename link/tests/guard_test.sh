# strict_guard.sh 在自己的网络里跑一遍；由 test_scripts.sh 运行，T 是临时目录
t() { n="$1"; shift; if eval "$*"; then echo "通过 $n"; else echo "失败 $n"; bad=1; fi; }
export GUARD_ETC=$T/etc GUARD_DONE=$T/done GUARD_GRACE=5 TOPFLOW_UI_DIR=$T/home PROXY_LAN=br-lan; G=$T/home/scripts/strict_guard.sh; R=$T/etc/rc.d/S21topflow-guard; bad=0
ip link add br-lan type veth peer name p0; ip addr add 192.168.0.1/24 dev br-lan; ip link set br-lan up; r() { ip rule show | grep -c "$1"; }; d() { iptables -t nat -S PREROUTING | grep -c TFPROXY; }
dash $G on; t 开机保护放好 '[ -x $R ]'; dash $R boot; t 开机先断网 '[ $(r ^90:) = 1 ] && ip route show table 5252 | grep -q unreachable && [ $(d) = 1 ]'
for k in 1 2; do ip rule del pref 90; iptables -t nat -F PREROUTING; sleep 1.6; t "规则被清掉，第 $k 次补上" '[ $(r ^90:) = 1 ] && [ $(d) = 1 ]'; done
: > $T/done; sleep 1.5; ip rule del pref 90; sleep 1.6; t 服务接手后不再动 '[ $(r ^90:) = 0 ]'
rm $T/done $G; dash $R boot; t 旧版的第一次开机也断网 '[ $(r ^90:) = 1 ]'; sleep 7; t 然后自己撤掉 '[ $(r "^[89][0-9]*:") = 0 ] && [ $(d) = 0 ] && [ ! -e $R ]'
exit $bad
