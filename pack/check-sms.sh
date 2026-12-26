#!/bin/sh
# 查卡 2、卡 3 的短信存在哪里、能不能读。只读，什么都不改；不显示短信内容，号码会遮住。大约半分钟。
# 在电脑上运行：
#   adb push ~/Downloads/check-sms.sh /tmp/
#   adb shell sh /tmp/check-sms.sh > ~/Downloads/topflow-sms.txt
# 有的 adb 会一直等设备，最多等 15 秒
on_module() { ( adb -s "$1" shell "$2" < /dev/null 2>&1 ) & p=$!; ( sleep 15; kill "$p" ) > /dev/null 2>&1 & k=$!; wait "$p" 2>/dev/null; kill "$k" 2>/dev/null; }
sms() {
    echo "== 卡 1 的短信服务"; ubus call zwrt_wms zwrt_wms_get_wms_capacity '{}' 2>&1
    echo "== 主机上有的工具"; ls /usr/bin /usr/sbin /bin /sbin 2>/dev/null | grep -iE 'wms|sms|sqlite|^adb$|^curl$|^stty$' | sort -u; ls -la /dev/ 2>/dev/null | grep V3E
    echo "== 主机到两个模块的网络"; ip addr 2>/dev/null | grep -A3 V3E; ip route 2>/dev/null
    for m in V3E2T12345 V3E1T12345; do
        echo "== 模块 $m：和短信有关的程序、文件"
        on_module "$m" 'ps | grep -iE "wms|sms|goahead" | grep -v grep; for d in /etc_rw /etc_ro /bin /sbin /usr /var /mnt /cache /tmp /data; do find $d -iname "*sms*" 2>/dev/null; find $d -iname "*wms*" 2>/dev/null; find $d -name "*.db" 2>/dev/null; done | sort | uniq | head -60'
        echo "-- 文件大小"; on_module "$m" 'ls -la /etc_rw /etc_rw/config /etc_rw/sms 2>/dev/null | head -80'
        # 只取文件开头里建表的那几句，那里没有短信内容
        echo "-- 表的结构"; on_module "$m" 'for f in $(find /etc_rw /var /mnt /cache /data -name "*.db" 2>/dev/null | head -8); do echo "[$f]"; head -c 8192 $f | tr -c "[:print:]" "\n" | grep -o "CREATE TABLE.*"; done'
        # 设置的值超过 3 个字就不显示
        echo "-- 设置"; on_module "$m" 'nv show 2>/dev/null | grep -iE "^[a-z_]*(sms|wms)" | head -80' | tr -d '\r' | sed -E 's/=.{4,}$/=(有值)/'
        echo "-- 工具"; on_module "$m" 'ls /bin /sbin /usr/bin /usr/sbin 2>/dev/null | grep -iE "^(wget|curl|sqlite3|nc|microcom|zte_topsw_wms|zte_adapter_wms)$"; netstat -ltn 2>/dev/null'
        echo "-- 模块自己的网页接口，只问条数"
        a=$(on_module "$m" 'ifconfig 2>/dev/null' | tr -d '\r' | grep -oE 'inet addr:[0-9.]+' | cut -d: -f2 | grep -v '^127' | sort -u); echo "地址" $a
        for h in $a; do case "$h" in 10.*|192.168.*|172.*) for c in sms_capacity_info sms_unread_num loginfo; do echo "$h $c: $(curl -s -m 4 --noproxy '*' -H "Referer: http://$h/index.html" "http://$h/goform/goform_get_cmd_process?isTest=false&cmd=$c" 2>&1 | head -c 400)"; done;; esac; done
        on_module "$m" 'wget -qO- "http://127.0.0.1/goform/goform_get_cmd_process?isTest=false&cmd=sms_capacity_info" 2>&1 | head -c 400'; echo
    done
}
E=$(printf '\033')
{ sms; echo "== 完"; } 2>&1 | tr -d '\r' | sed -E "s/$E\[[0-9;]*m//g; s/\+?[0-9]{11,}[0-9A-Fa-f]*/(号码)/g"
