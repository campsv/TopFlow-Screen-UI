# TopFlow

简体中文 · [繁體中文](README.zh-Hant.md) · [English](README.en.md)

中兴 TOPFLOW（MU5252）的触摸屏界面、网页管理后台和手机 App。

当前版本：屏幕与服务 1.0，App 1.0。

## 主要功能

- **三张卡与 eSIM**：三张卡的信号、流量和数据开关；eSIM 列表、切换、下载、删除和重命名。
- **网络与聚合**：选网、网络模式、锁频、锁小区、APN；链路聚合和断线切换。
- **流量与短信**：按卡、设备和网站的流量统计与月报；三卡短信、话费查询和新短信提醒。
- **分流与代理**：按网站、用途或设备指定出口，规则与策略组，节点订阅，连接记录；内置 mihomo。
- **无线局域网**：Wi-Fi 设置、访客网络、NFC 连接、设备限速/屏蔽/出口、上网时间和广告拦截。
- **检测与统计**：测速、网络质量、信号与基站记录、周边小区、NAT、出口 IP、连通性、泄露和 AI 可用性检测。
- **系统与维护**：主题和壁纸、风扇与液冷、电池、自动维护、锁屏、重启关机、备份恢复、日志诊断。
- **远程与更新**：Tailscale 远程访问、网页升级与回退、阻止中兴系统更新。
- **三端操作**：屏幕、Android / iPhone App 和网页管理后台。

完整的功能说明见 [FEATURES.md](FEATURES.md)；预览图和视频见 [videos/README.md](videos/README.md)。

## 下载

安装包在 [Releases](../../releases)，部分版本只更新源码，以页面上的版本为准：

| 文件 | 用途 |
| --- | --- |
| `topflow-screen-1.0.tar.gz` | 设备安装包：屏幕程序、服务和网页后台 |
| `TopFlow-1.0.apk` | 安卓 App |
| `TopFlow-1.0.ipa` | iPhone App，未签名，需自行签名后安装 |

> Android 1.0 使用新的签名密钥；已经安装旧版 App 的手机需要先卸载旧版，再安装 1.0。

## 演示视频

[设备篇 · 横版](videos/TopFlow设备篇-横版.mp4) · [设备篇 · 竖版](videos/TopFlow设备篇-竖版.mp4) · [App 篇 · 横版](videos/TopFlowApp篇-横版.mp4) · [App 篇 · 竖版](videos/TopFlowApp篇-竖版.mp4)

四段 36 秒的演示视频介绍屏幕界面和手机 App；预览图和说明见 [videos/README.md](videos/README.md)。

## 安装

设备需要 root，并已装好 zwrt-datad 和 zwrt-devui，详见 [安装说明](pack/README.md)。

已在设备上装好 TopFlow 时，打开网页后台的「通用 → 软件更新」，选择安装包即可。升级需要网页后台密码登录；如果网页打不开，请用下面的数据线命令安装。

也可以用数据线安装：

    adb push topflow-screen-1.0.tar.gz /tmp/
    adb shell tar -xzf /tmp/topflow-screen-1.0.tar.gz -C /tmp
    adb shell sh /tmp/topflow-screen-1.0/install.sh

恢复原程序时，把最后一行的 `install.sh` 换成 `restore.sh`。

## 目录

| 目录 | 内容 |
| --- | --- |
| `prog/` | 屏幕程序，基于 zwrt-devui 修改 |
| `link/` | 设备服务 topflow-linkd |
| `remote/` | 远程访问程序 topflow-remote（Go，Tailscale） |
| `admin/` | 网页管理后台 |
| `app/` | 安卓 App，以及两个 App 共用的页面 |
| `ios/` | iPhone App 外壳 |
| `tools/` | 配色、图标、字体和界面的生成脚本 |
| `pack/` | 安装、恢复脚本和各版本说明 |
| `licenses/` | 第三方许可证 |

编译、测试和打包的方法见 [源码说明](说明.md)。App 签名密钥不在仓库里，更新已安装的安卓 App 必须使用原来的密钥。

## 第三方组件

- 屏幕程序基于 [zwrt-devui](https://github.com/33333s/zwrt-devui) 1.3.12（提交 `47a58fa`，MIT）。
- eSIM 使用 lpac 的 libeuicc（LGPL-2.1），源码在 `link/third_party/euicc`，仅 `sha256.c` 改了一处类型转换。
- 安装包内含 [mihomo](https://github.com/MetaCubeX/mihomo)（GPL-3.0）。
- 其他组件的许可证见 `licenses/`、`link/third_party/` 和 `tools/logos/LICENSES.txt`。
- 运营商图标是各公司的商标，仅用于标识网络。

## 参与

欢迎提交 Issue 和 Pull Request。模块划分见 [ARCHITECTURE.md](ARCHITECTURE.md)，编译、测试约定见 [CONTRIBUTING.md](CONTRIBUTING.md)。安全漏洞请不要公开提 Issue，按 [SECURITY.md](SECURITY.md) 报告。

## 许可证

TopFlow 自己的代码以 [MIT 许可证](LICENSE) 发布。第三方组件（zwrt-devui、libeuicc、mihomo 等）仍适用各自许可证，摘要见 [NOTICE.md](NOTICE.md)。
