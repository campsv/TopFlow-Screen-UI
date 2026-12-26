#!/bin/sh
# 查 5G 基带能调哪些设置：载波聚合、超级上行、天线、邻区、发射功率等级。只读，什么都不改；长号码会遮住。
# 在电脑上运行：
#   adb push ~/Downloads/check-radio.sh /tmp/
#   adb shell sh /tmp/check-radio.sh > ~/Downloads/topflow-radio.txt
M='super_ul|superul|super_uplink|ul_tx|ultx|tx_switch|txswitch|uplink|sul|nrca|ant_ext|external_ant|mc8650|odu_as|nbr|stc_cell|msim_flight|power_class|hpue|ue_power|txpower|tx_power|max_power|sar'
run() {
    echo "== 固件"; ubus call zwrt_zte_mdm.api get_zwrt_common_info '{}' 2>&1 | grep -iE 'version|model'
    echo "== 网络服务的方法"; ubus -v list zte_nwinfo_api 2>&1
    echo "== 现在的网络（全部字段）"; ubus call zte_nwinfo_api nwinfo_get_netinfo '{}' 2>&1
    echo "== 外置天线状态"; ubus call zte_nwinfo_api nwinfo_get_ant_ext_state '{}' 2>&1
    echo "== 多卡网络"; ubus call zte_nwinfo_api nwinfo_get_msim_netinfo '{}' 2>&1
    echo "== 邻区（上次扫描的结果）"; ubus call zte_nwinfo_api nwinfo_get_nr5g_nbr_contents '{}' 2>&1 | head -80; ubus call zte_nwinfo_api nwinfo_get_lte_nbr_contents '{}' 2>&1 | head -80
    echo "== 设置文件里的相关项"; for f in /etc/config/*; do grep -iEn "$M" "$f" 2>/dev/null | sed "s|^|$(basename "$f"): |"; done
    echo "== 原厂网页怎么调用这些接口"
    for d in /www /usr/share/www /usr/www /etc_ro/web /usr/lib/lua /www_ro; do [ -d "$d" ] || continue
        grep -rIlE "nrca_mode|ant_ext_inter_state|mc8650_ant_status|odu_as_mode|flight_mode_type|nwinfo_scan_nbr|super_?ul|superuplink|ul_?tx_?switch" "$d" 2>/dev/null | head -20 | while read -r f; do
            echo "-- $f"; grep -oE ".{0,160}(nrca_mode|ant_ext_inter_state|mc8650_ant_status|odu_as_mode|odu_as_switch|flight_mode_type|nwinfo_scan_nbr|nbr_contents|super_?ul|superuplink|ul_?tx_?switch).{0,200}" "$f" 2>/dev/null | head -30
        done
    done
    echo "== 原厂程序里的取值"; for b in /usr/bin/zte_nwinfo* /usr/sbin/zte_nwinfo* /usr/bin/*nwinfo* /usr/lib/libzte_nwinfo* /usr/lib/*nwinfo*; do [ -f "$b" ] && { echo "-- $b"; strings "$b" 2>/dev/null | grep -iE "$M" | head -60; }; done
    echo "== 完"
}
run 2>&1 | tr -d '\r' | sed -E 's/[0-9]{11,}[0-9A-Fa-f]*/(号码)/g'
