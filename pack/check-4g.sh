#!/bin/sh
# 查 4G1、4G2 两个模块能不能管可移动 eSIM。只读，什么都不改；卡号、IMEI 这类长号码会遮住。
# 在电脑上运行，结果存成文件：
#   adb shell sh /tmp/topflow-screen-7.9.2/check-4g.sh > ~/Downloads/topflow-4g.txt
run() {
    echo "== 固件"; ubus call zwrt_zte_mdm.api get_zwrt_common_info '{}' 2>&1 | grep -iE 'version|model'
    echo "== SIM 服务有哪些方法"; ubus -v list zwrt_zte_mdm.api 2>&1
    echo "== 可能有关的服务"; ubus list 2>&1 | grep -iE 'at|v3|uicc|sim|modem|mdm|esim|lpa'
    echo "== 4G 模块的卡"; ubus call zwrt_zte_mdm.api get_v3t_sim_info '{}' 2>&1
    echo "== 主机上的程序"; ps w 2>/dev/null | grep -iE 'at_|atserver|at_server|v3e|uicc|esim|lpa|mdm' | grep -v grep
    ls /usr/bin /bin /usr/sbin /sbin 2>/dev/null | grep -iE '^at|_at|at_|esim|lpa|uicc|v3e' | sort -u
    ls /dev 2>/dev/null | grep -iE 'ttyUSB|ttyACM|at|smd|rpmsg|mhi|wwan|cdc' | tr '\n' ' '; echo
    echo "== USB"; for d in /sys/bus/usb/devices/*; do [ -f "$d/product" ] && echo "$(basename "$d") $(cat "$d/idVendor"):$(cat "$d/idProduct") $(cat "$d/product")"; [ -f "$d/interface" ] && echo "  $(basename "$d") $(cat "$d/interface")"; done
    echo "== adb"; command -v adb; adb devices 2>&1
    for m in V3E1T12345 V3E2T12345; do
        echo "== 模块 $m"
        # 有的 adb 会一直等设备，最多等 15 秒
        ( adb -s "$m" shell 'cat /proc/version; echo; ls /dev; echo; ps; echo; ls /bin /sbin /usr/bin /usr/sbin 2>/dev/null | grep -iE "at|sim|uicc|lpa"; echo; ls /etc_ro 2>/dev/null | head -40; nv show 2>/dev/null | grep -iE "^(esim|uicc|sim_|at_|cr_version|lpa)"' 2>&1 ) & p=$!
        ( sleep 15; kill "$p" 2>/dev/null ) & k=$!
        wait "$p" 2>/dev/null; kill "$k" 2>/dev/null
    done
    echo "== 完"
}
run 2>&1 | tr -d '\r' | sed -E 's/[0-9]{9,}[0-9A-Fa-f]*/(号码)/g'
