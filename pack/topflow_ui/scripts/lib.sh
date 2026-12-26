# 其他脚本共用。输出一行 JSON：{"ok":true,"data":{…},"ts":秒} 或 {"ok":false,"error":"原因","ts":秒}
API="${TOPFLOW_API:-http://127.0.0.1:9470}"
ok()   { printf '{"ok":true,"data":%s,"ts":%s}\n' "${1:-{\}}" "$(date +%s)"; exit 0; }
fail() { printf '{"ok":false,"error":"%s","ts":%s}\n' "$(printf %s "$1" | tr -d '"\\\n')" "$(date +%s)"; exit 1; }
get()  { curl -q -s --noproxy '*' -m 8 "$API$1"; }
post() { curl -q -s --noproxy '*' -m 25 -X POST -d "${2:-{\}}" "$API$1"; }
word() { sed -n "s/.*\"$1\":\"\([^\"]*\)\".*/\1/p"; }      # 最后一个叫这个名字的文字
up()   { get /version | grep -q topflow-linkd || fail "topflow-linkd 没有运行"; }
# part 路径：只读，原样取出
part() { up; r="$(get "$1")"; case "$r" in '{'*|'['*) ok "$r" ;; *) fail "没有读到" ;; esac; }
# run 路径 内容 最多等几秒 完成后读哪里
run() {
    up
    r="$(post "$1" "$2")"
    case "$r" in *'"ok":false'*|'') fail "$(printf %s "$r" | word error)" ;; esac
    n=0
    while [ "$n" -lt "$3" ]; do
        j="$(get /dev/job)"
        case "$j" in
            *'"state":"done"'*) [ -n "$4" ] && ok "$(get "$4")"; ok ;;
            *'"state":"failed"'*) post /dev/dismiss >/dev/null; fail "$(printf %s "$j" | word error)" ;;
        esac
        sleep 1; n=$((n + 1))
    done
    fail "等了 $3 秒还没做完"
}
