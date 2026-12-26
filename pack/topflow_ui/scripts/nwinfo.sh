#!/bin/sh
# 中兴读信号的服务 zte_topsw_nwinfo 有缺陷：两个 4G 模块的回复达到 256 字节（漫游卡、运营商名较长时）会写坏内存并崩溃，
# 之后卡 1 的信号、搜网和选频都不可用。关掉它对两个 4G 模块的查询即可避开；卡 2、卡 3 的信号由 topflow-linkd 自己读取。
#   nwinfo.sh fix     关掉这项查询，重新启动服务
#   nwinfo.sh adopt   安装前已手动关掉的（留有 /data/zwrt_zte_nwinfo.before-日期），记下来，卸载时一样恢复
#   nwinfo.sh undo    恢复原来的设置，重新启动服务（restore.sh 运行）
#   nwinfo.sh state   输出当前设置：0 已关掉，1 打开，空 没有这项设置
C=zwrt_zte_nwinfo.default_msim_feature.msim_feature_enable
OLD="${TOPFLOW_UI_DIR:-/data/topflow_ui}/nwinfo.old"
INIT="${NWINFO_INIT:-/etc/init.d/zte_topsw_nwinfo}"
now="$(uci -q get $C)"
put() { uci -q set "$C=$1" && uci -q commit zwrt_zte_nwinfo; }
again() { [ -x "$INIT" ] && "$INIT" restart >/dev/null 2>&1; }
case "$1" in
    fix) if [ -n "$now" ]; then [ -f "$OLD" ] || echo 1 > "$OLD"; [ "$now" = 0 ] || put 0; fi; again ;;
    adopt) [ "$now" != 0 ] || [ -f "$OLD" ] || ! ls /data/zwrt_zte_nwinfo.before-* >/dev/null 2>&1 || echo 1 > "$OLD" ;;
    undo) [ -f "$OLD" ] || exit 0; [ "$now" = 0 ] && { put 1; again; }; rm -f "$OLD" ;;
    state) echo "$now" ;;
    *) exit 2 ;;
esac
