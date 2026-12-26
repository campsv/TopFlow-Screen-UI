#!/bin/sh
# 看卡 2、卡 3 的短信列表是什么格式。只读，什么都不改；内容和号码只写长度，不写出来。大约二十秒。
#   adb push ~/Downloads/check-sms2.sh /tmp/
#   adb shell sh /tmp/check-sms2.sh > ~/Downloads/topflow-sms2.txt
on_module() { ( adb -s "$1" shell "$2" < /dev/null 2>&1 ) & p=$!; ( sleep 12; kill "$p" ) > /dev/null 2>&1 & k=$!; wait "$p" 2>/dev/null; kill "$k" 2>/dev/null; }
get() { curl -s -m 6 --noproxy '*' -H "Referer: http://$1/index.html" "http://$1/goform/goform_get_cmd_process?isTest=false&$2" 2>&1; }
# 每一项只有编号、日期这类照写，别的（内容、号码）换成：多长，是不是十六进制
hide() {
    awk '{
        s = $0
        while (match(s, /"[a-zA-Z_]+" *: *"[^"]*"/)) {
            f = substr(s, RSTART, RLENGTH); s = substr(s, RSTART + RLENGTH)
            split(f, p, "\""); k = p[2]; v = p[4]
            if (k !~ /^(id|tag|date|draft_group_id|mem_store|sms_class|sms_mem|(received_all_)?concat_sms.*)$/)
                v = "(" length(v) " 个字符" (v ~ /^[0-9A-Fa-f]+$/ ? "，十六进制" : "，不是十六进制") (v ~ /^00/ ? "，00 开头" : "") (v ~ /^[+]/ ? "，+ 开头" : "") ")"
            print "  " k " = " v; n++
        }
    } END { if (!n) print "  没有短信，回答长 " length(s) }'
}
{
    for m in "V3E2T12345 192.168.57.1" "V3E1T12345 192.168.56.1"; do
        set -- $m
        echo "== $1"
        for st in 1 0; do echo "-- 列表 mem_store=$st"; get "$2" "cmd=sms_data_total&page=0&data_per_page=3&mem_store=$st&tags=10&order_by=order+by+id+desc" | head -c 20000 | hide; done
        echo "-- 版本"; get "$2" "multi_data=1&cmd=wa_inner_version,cr_version,sms_received_flag,sts_received_flag"; echo
        echo "-- 校验码"; get "$2" "cmd=RD" | sed -E 's/"RD":"([^"]{1,4})[^"]*"/"RD":"\1…"/'; echo
        echo "-- 上次发送的结果"; get "$2" "cmd=sms_cmd_status_info&sms_cmd=4" | head -c 300; echo
        echo "-- 模块网页里怎么发、怎么删"
        on_module "$1" 'cd /usr/zte_web/web 2>/dev/null || cd /etc_ro/web; for w in SEND_SMS SET_MSG_READ DELETE_SMS "AD *="; do for f in $(grep -rl "$w" . 2>/dev/null | head -2); do echo "[$w] $f $(wc -l < $f) 行"; if [ $(wc -l < $f) -gt 40 ]; then grep -n -B 14 -A 16 "$w" $f | head -70; else grep -o ".\{0,700\}$w.\{0,500\}" $f | head -2; fi; done; done'
    done
    echo "== 完"
} 2>&1 | tr -d '\r' | sed -E "s/\+?[0-9]{11,}[0-9A-Fa-f]*/(号码)/g" | cut -c1-1600
