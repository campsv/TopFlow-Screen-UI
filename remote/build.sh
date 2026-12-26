#!/bin/bash
# build.sh device|host 输出文件    需要 Go（版本见 go.mod）。第一次会从 proxy.golang.org 下载 Tailscale 的源码
set -e
cd "$(dirname "$0")"
T=
for t in ace acme advertiseexitnode advertiseroutes appconnectors aws bird capture captiveportal clientupdate cloud colorable completion completion_scripts conn25 dbus debug debugeventbus debugportmapper desktop_sessions doctor drive flashappliance hujsonconf identityfederation iptables kube linkspeed linuxdnsfight logtail netlog networkmanager oauthkey outboundproxy osrouter posture qrcodes relayserver resolved sdnotify serve ssh synology syslog systray taildrop tap tpm tundevstats useexitnode useroutes wakeonlan webbrowser webclient; do T="$T,ts_omit_$t"; done
[ "$1" = device ] && export GOOS=linux GOARCH=arm64
CGO_ENABLED=0 go build -trimpath -ldflags "-s -w" -tags "${T#,}${REMOTE_TAGS:+,$REMOTE_TAGS}" -o "$2" .
