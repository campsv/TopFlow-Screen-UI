# install.sh 和 restore.sh 共用
API="${TOPFLOW_API:-http://127.0.0.1:9470}"

# 正在做什么：打印出来；从网页后台升级时（update.sh）也写进它给的文件
step() { echo "$1"; [ -z "$TF_STEP" ] || echo "$1" > "$TF_STEP"; }

# 只找 $DIR 里这个程序的进程
devui_pid() {
    for p in $(pidof zwrt-devui 2>/dev/null); do
        case "$(readlink "/proc/$p/exe" 2>/dev/null)" in
            "$DIR/zwrt-devui"|"$DIR/zwrt-devui (deleted)") echo "$p"; return 0 ;;
        esac
    done
}

# eSIM 服务是单独一个程序，由屏幕程序启动。让它做完手上的事再退出，最多等一分钟
stop_linkd() {
    n=0
    while [ "$n" -lt 12 ]; do
        lp=""
        for p in $(pidof topflow-linkd 2>/dev/null); do
            case "$(readlink "/proc/$p/exe" 2>/dev/null)" in "$DIR/topflow-linkd"|"$DIR/topflow-linkd (deleted)") lp="$p" ;; esac
        done
        [ -n "$lp" ] || return 0
        wget -q -T 3 -O /dev/null --post-data='' "$API/quit" 2>/dev/null && sleep 1 || sleep 5
        n=$((n + 1))
    done
    kill "$lp" 2>/dev/null
}

# put_files 程序 界面目录 [eSIM 服务]：在旁边拼好再换上去，锁屏密码和自定义功能页保留
# 没有给 eSIM 服务，就是换回没有它的版本
put_files() {
    rm -rf "$DIR/ui.new" "$DIR/ui.old" "$DIR/zwrt-devui.new" "$DIR/topflow-linkd.new"
    if [ -n "$3" ] && [ -f "$3" ]; then
        cp "$3" "$DIR/topflow-linkd.new" && chmod 755 "$DIR/topflow-linkd.new" || return 1
    fi
    cp "$1" "$DIR/zwrt-devui.new" && chmod 755 "$DIR/zwrt-devui.new" && cp -a "$2" "$DIR/ui.new" || return 1
    rm -f "$DIR/ui.new/.lockpin"
    [ -f "$DIR/ui/.lockpin" ] && cp -a "$DIR/ui/.lockpin" "$DIR/ui.new/.lockpin"
    if [ -d "$DIR/ui/functions" ]; then
        mkdir -p "$DIR/ui.new/functions"
        cp -a "$DIR/ui/functions/." "$DIR/ui.new/functions/" || return 1
    fi
    mv "$DIR/ui" "$DIR/ui.old" || return 1
    mv "$DIR/ui.new" "$DIR/ui" || { mv "$DIR/ui.old" "$DIR/ui"; return 1; }
    mv "$DIR/zwrt-devui.new" "$DIR/zwrt-devui" || { rm -rf "$DIR/ui"; mv "$DIR/ui.old" "$DIR/ui"; return 1; }
    rm -rf "$DIR/ui.old"
    if [ -f "$DIR/topflow-linkd.new" ]; then mv "$DIR/topflow-linkd.new" "$DIR/topflow-linkd"; else rm -f "$DIR/topflow-linkd"; fi
    sync
}

# 这一版新增的脚本、设置、账本和日志都在这里
DATA="${TOPFLOW_UI_DIR:-/data/topflow_ui}"
put_data() {
    [ -d "$HERE/topflow_ui/scripts" ] || return 0             # 退回到还没有这些东西的时候
    mkdir -p "$DATA/logs" && rm -rf "$DATA/scripts.new" && cp -a "$HERE/topflow_ui/scripts" "$DATA/scripts.new" || return 1
    chmod 755 "$DATA/scripts.new/"*.sh
    rm -rf "$DATA/scripts"; mv "$DATA/scripts.new" "$DATA/scripts" || return 1
    if [ -f "$HERE/topflow_ui/proxy/mihomo" ]; then          # 代理：程序和规则换新的，订阅和设置不动
        mkdir -p "$DATA/proxy/rules" && chmod 700 "$DATA/proxy" || return 1
        # 一样的就不换：留着的上一版和它是同一份，不多占地方
        cmp -s "$HERE/topflow_ui/proxy/mihomo" "$DATA/proxy/mihomo" 2>/dev/null || { cp "$HERE/topflow_ui/proxy/mihomo" "$DATA/proxy/mihomo.new" && chmod 755 "$DATA/proxy/mihomo.new" && mv "$DATA/proxy/mihomo.new" "$DATA/proxy/mihomo"; } || return 1
        cp "$HERE/topflow_ui/proxy/rules/"* "$DATA/proxy/rules/" || return 1
    fi
    for b in speedtaier topflow-remote; do                    # 全球网测、远程访问：一样的就不换。远程访问的登录在外面（remote/），不动
        [ -f "$HERE/topflow_ui/bin/$b" ] || continue
        mkdir -p "$DATA/bin" && { cmp -s "$HERE/topflow_ui/bin/$b" "$DATA/bin/$b" 2>/dev/null || { cp "$HERE/topflow_ui/bin/$b" "$DATA/bin/$b.new" && chmod 755 "$DATA/bin/$b.new" && mv "$DATA/bin/$b.new" "$DATA/bin/$b"; }; } || return 1
    done
    if [ -f "$HERE/topflow_ui/admin/index.html" ]; then       # 网页管理后台：整个换新的，它的设置在外面（admin.json）
        rm -rf "$DATA/admin.new" && cp -a "$HERE/topflow_ui/admin" "$DATA/admin.new" || return 1
        rm -rf "$DATA/admin"; mv "$DATA/admin.new" "$DATA/admin" || return 1
    fi
    [ -f "$DATA/config.json" ] || cp "$HERE/topflow_ui/config.json" "$DATA/config.json"     # 改过的设置不覆盖
}

# 安装包是第几版：退回用的那份写在 VERSION 里，平常看文件夹的名字
pack_version() {
    if [ -s "$1/VERSION" ]; then head -n 1 "$1/VERSION"; return; fi
    v="${1##*/}"; case "$v" in topflow-screen-[0-9]*) echo "${v#topflow-screen-}" ;; esac
}
link_version() { wget -q -T 3 -O - "$API/version" 2>/dev/null | sed -n 's/.*"version":"\([^"]*\)".*/\1/p'; }
now_version() {
    # 比服务的程序还旧，说明后来又用旧的安装包装过，不算
    if [ -s "$DATA/version" ] && ! [ "$DIR/topflow-linkd" -nt "$DATA/version" ]; then head -n 1 "$DATA/version"; return; fi
    v="$(wget -q -T 8 -O - "$API/admin/sys" 2>/dev/null | sed -n 's/.*"admin":"\([^"]*\)".*/\1/p')"     # 7.12 起有
    echo "${v:-旧版}"
}

# 现在装着的这一版，按安装包的样子放到 update/prev.new：装坏了用它换回来；装好了就是“上一版”，以后能退回
KEEP="$DATA/update/prev.new"
keep_now() {
    rm -rf "$KEEP"; mkdir -p "$KEEP/topflow_ui" && chmod 700 "$DATA/update" || return 1
    cp -a "$DIR/zwrt-devui" "$DIR/ui" "$KEEP/" || return 1
    rm -f "$KEEP/ui/.lockpin"
    [ ! -f "$DIR/topflow-linkd" ] || cp -a "$DIR/topflow-linkd" "$KEEP/" || return 1
    for d in scripts admin; do [ ! -d "$DATA/$d" ] || cp -a "$DATA/$d" "$KEEP/topflow_ui/$d" || return 1; done
    if [ -f "$DATA/proxy/mihomo" ]; then                      # 大的程序只多一个名字，不多占地方（换新时是整个换掉，不会改到这份）
        mkdir -p "$KEEP/topflow_ui/proxy/rules" || return 1
        ln "$DATA/proxy/mihomo" "$KEEP/topflow_ui/proxy/mihomo" 2>/dev/null || cp -a "$DATA/proxy/mihomo" "$KEEP/topflow_ui/proxy/mihomo" || return 1
        cp -a "$DATA/proxy/rules/." "$KEEP/topflow_ui/proxy/rules/" 2>/dev/null
    fi
    for b in speedtaier topflow-remote; do
        [ -f "$DATA/bin/$b" ] || continue
        mkdir -p "$KEEP/topflow_ui/bin" || return 1
        ln "$DATA/bin/$b" "$KEEP/topflow_ui/bin/$b" 2>/dev/null || cp -a "$DATA/bin/$b" "$KEEP/topflow_ui/bin/$b" || return 1
    done
    cp "$HERE/topflow_ui/config.json" "$KEEP/topflow_ui/config.json" || return 1
    for f in install.sh restore.sh common.sh; do cp "$HERE/$f" "$KEEP/$f" || return 1; done
    now_version > "$KEEP/VERSION"
}

# 换回以后，记着的版本号还算数（程序的日期变新了）
same_version() { [ ! -s "$DATA/version" ] || head -n 1 "$KEEP/VERSION" > "$DATA/version"; }

# 服务和网页后台也要起来。原来就没在运行的不算
link_ready() {
    [ -n "$1" ] || return 0
    want="$("$HERE/topflow-linkd" --version 2>/dev/null | awk '{print $2}')"
    i=0
    while [ "$i" -lt "${TF_LINK_WAIT:-60}" ]; do
        stale=""                                              # 换文件前后又被屏幕程序拉起来的旧服务：请它让开，屏幕程序会启动新的
        for p in $(pidof topflow-linkd 2>/dev/null); do
            [ "$(readlink "/proc/$p/exe" 2>/dev/null)" != "$DIR/topflow-linkd (deleted)" ] || stale=1
        done
        if [ -n "$stale" ]; then wget -q -T 3 -O /dev/null --post-data='' "$API/quit" 2>/dev/null
        elif [ "$(link_version)" = "$want" ]; then
            [ ! -d "$HERE/topflow_ui/admin" ] || wget -q -T 5 -O /dev/null "$API/admin/" 2>/dev/null; return
        fi
        sleep 1; i=$((i + 1))
    done
    return 1
}

# 让守护脚本用新文件重新拉起程序，并确认它稳定运行。
# 守护脚本 10 分钟内见到 5 次异常退出就不再拉起，所以这里要尽快判断。
restart_devui() {
    old="$(devui_pid)"
    [ -n "$old" ] && kill -ABRT "$old" 2>/dev/null   # 守护脚本当它异常退出，1 秒后重新启动
    if ! steady "$old" 5; then
        [ -n "$START_AGAIN" ] || return 1
        if [ -x /etc/init.d/zwrt-devui ] && /etc/init.d/zwrt-devui enabled 2>/dev/null; then
            /etc/init.d/zwrt-devui restart
        elif [ -f "$DIR/start.sh" ]; then
            sh "$DIR/start.sh"
        fi
        steady "$old" 30 || return 1
    fi
    sleep 6
    [ "$(devui_pid)" = "$now" ]
}

# steady 旧进程号 秒数：等一个新进程出现，并且连续 3 次看到的都是它
steady() {
    i=0; seen=0; last=""
    while [ "$i" -lt "$2" ]; do
        sleep 1; i=$((i + 1))
        now="$(devui_pid)"
        if [ -n "$now" ] && [ "$now" != "$1" ]; then
            [ "$now" = "$last" ] && seen=$((seen + 1)) || seen=1
            last="$now"
            [ "$seen" -ge 3 ] && return 0
        else
            seen=0; last=""
        fi
    done
    return 1
}
