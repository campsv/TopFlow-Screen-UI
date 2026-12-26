# 架构概览

TopFlow 为中兴 TOPFLOW（MU5252）5G 随身 Wi‑Fi 提供一套自有的触摸屏界面、设备服务和手机管理端。
所有组件都运行在本机；除了 Tailscale 远程访问和代理节点，不需要外部服务器。

## 组件与端口

| 组件 | 位置 | 端口 | 说明 |
| --- | --- | --- | --- |
| 屏幕程序 | `prog/` | — | 基于 zwrt-devui 1.3.12 的 C/C++ 程序，经 DRM/KMS 显示由 litehtml 渲染的 HTML/CSS 页面，evdev 触摸输入 |
| `topflow-linkd` | `link/` | 9470 | TopFlow 的设备服务。eSIM、三卡设置、短信、分流/代理、统计、备份、升级和网页后台的接口都在这里 |
| 网页管理后台 | `admin/www/` | 9470 | 静态 HTML/JS，由 linkd 在 `/admin` 提供；不需要编译 |
| 手机 App | `app/`、`ios/` | — | 安卓 WebView 外壳和 iOS WKWebView 外壳，两个 App 共用 `app/www/` 的页面 |
| `topflow-remote` | `remote/` | — | Go 写的 tsnet 节点；只把 tailnet 里对 9470/9461 的连接转到设备的局域网地址 |
| `topflow-remote` 的上游依赖 | | | 状态数据和登录接口来自 **zwrt-datad**（9461），这是安装前的必需组件 |
| mihomo | 安装包的 `proxy/` | — | 分流和代理引擎（GPL-3.0，外部程序） |

## 进程关系

```
屏幕 (prog) ──读/写──> zwrt-datad :9461
   │
   └── 启动并看护 ──> topflow-linkd :9470 ──> libeuicc / AT / QMI / mihomo / 脚本
                          ├── /admin: admin/www 页面
                          ├── /esim /dev /proxy /split /sms /stats /care ... : JSON API
                          └── topflow-remote (tsnet) ──> 只把 9470、9461 转到局域网地址

浏览器 ──> http://<设备>:9470/admin        （先登录）
手机 App ──> 9461 登录换 token ──> 9470 API （局域网内，或经 Tailscale）
```

- 9470 的请求在**本机**（127.0.0.1）免 token；从局域网来要带 zwrt-datad 登录后发的 token。网页后台另外有登录和接口密钥，接口密钥不能升级固件。
- `topflow-remote` 永不把连接转给 127.0.0.1，只转给设备的局域网地址，因此远程请求也要过和手机一样的认证。
- 屏幕程序由 `prog/src/linkd.c` 拉起并看护；`link/src/version.h` 的 `LINK_VERSION` 用来判断是否要替换正在运行的旧服务。
- 数据流和页面令牌的约定见 `prog/docs/UI-GUIDE.md`；外部程序借用屏幕的接口见 `prog/docs/DEVUI-IPC.md`。

## 设备上的位置

| 路径 | 内容 |
| --- | --- |
| `/data/plugins/zwrt-devui/` | 屏幕程序、界面（`ui/`）、`topflow-linkd`；`before-plan-a/` 是原厂程序的备份 |
| `/data/topflow_ui/` | TopFlow 的设置、统计、`admin/`、`scripts/`、`proxy/`、`bin/`、日志、升级备份（`update/prev`） |

安装、恢复和网页升级见 `pack/README.md`。`pack/common.sh` 是安装和升级的公共逻辑；`pack/topflow_ui/scripts/` 是设备上运行的 shell 脚本。

## 代码导览

| 想看什么 | 从哪里开始 |
| --- | --- |
| linkd 的 HTTP 路由、认证 | `link/src/main.c` |
| 网页后台、登录、升级 | `link/src/admin.c`、`admin/www/core.js`、`admin/www/page-*.js` |
| eSIM、三张卡 | `link/src/esim.c`、`uicc4.c`、`qmi.c`、`probe.c` |
| 代理、分流、按设备出口 | `link/src/proxy.c`、`rp.c`、`split.c`、`lan.c` |
| 统计、流量、质量记录 | `link/src/stats.c`、`life.c`、`speed.c` |
| 屏幕页面与操作 | `prog/src/htmlmain.c`、`prog/src/plana.c`、`prog/ui/` |
| 三端菜单 | `tools/make_ui.py`（屏幕）、`app/www/app.js` 的 `MENU`（App）、`admin/www/core.js` 的 `NAV`（后台） |
| 页面/图标/配色/词库生成 | `tools/make_*.py` |
| 手机 App | `app/www/app.js`、`app/src/`、`ios/src/` |
| 远程访问 | `remote/main.go`、`link/src/remote.c` |

## 开发时容易踩的点

- 加页面或改菜单要同时改上面三处，然后运行 `python3 tools/check_menu.py`。
- `prog/ui/` 的页面由 `tools/make_ui.py` 生成；优先改生成脚本，再重新生成。
- 发版要改 `link/src/version.h` 的 `LINK_VERSION`（以及配套的 `APP_VERSION`）和 `link/src/admin.h` 的 `ADMIN_VERSION`；安装包目录名 `topflow-screen-版本号` 决定后台显示的版本。
- 升级包没有签名，只有网页密码能触发升级；升级失败会自动用 `update/prev` 回退。
- Android 更新必须用原来的签名密钥；密钥不在仓库里，也不要提交。
- 电脑上的模拟测试不能代替真机测试。PR 里请说明测过什么、是否上过真机。

编译、测试命令详见 [说明.md](说明.md)，参与方式见 [CONTRIBUTING.md](CONTRIBUTING.md)。
