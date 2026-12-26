# TopFlow 屏幕界面 · 方案 A（第 1.0 版）

适用于中兴 TOPFLOW（MU5252）的触摸屏界面，包含屏幕程序和全部页面。屏幕程序基于开源项目 zwrt-devui 1.3.12 修改。

安装脚本先在设备上自检，新程序无法运行时自动恢复原程序。

请勿使用仅含界面的旧版 topflow-ui-plan-a。已安装旧版本时可直接安装此版本，备份仍为最早的原厂程序。

## 安装前准备

1. 数据后端 zwrt-datad，0.10.79 或更高版本：https://github.com/33333s/zwrt-datad
2. 屏幕程序 zwrt-devui：https://github.com/33333s/zwrt-devui

两者均需 root 权限。请按各自的说明安装，并确认默认界面显示正常。

## 安装

在电脑上运行：

    adb push topflow-screen-1.0.tar.gz /tmp/
    adb shell tar -xzf /tmp/topflow-screen-1.0.tar.gz -C /tmp
    adb shell sh /tmp/topflow-screen-1.0/install.sh

安装包约 40 MB，安装后约占 95 MB，其中 mihomo 55 MB、远程访问 17 MB、全球网测 10 MB。原程序另存一份备份。

### 通过网页后台升级

已在设备上装好 TopFlow 时，可在网页后台打开「通用 → 软件更新」，选择 `topflow-screen-1.0.tar.gz`，无需解压。设备检查通过后确认安装，期间屏幕短暂黑屏，网页中断数秒后自动恢复。

- 新程序或服务无法启动时，自动恢复上一版本，包括脚本、网页后台和代理程序。
- 上一版本保存在 `/data/topflow_ui/update/prev`，可在同一页面回退。设置不随版本回退。
- 升级需使用网页后台密码登录，接口密钥无升级权限。安装包未签名，请仅安装本项目提供的文件。
- 网页无法打开时，请使用上方命令安装。

## 恢复原程序

    adb push topflow-screen-1.0.tar.gz /tmp/
    adb shell tar -xzf /tmp/topflow-screen-1.0.tar.gz -C /tmp
    adb shell sh /tmp/topflow-screen-1.0/restore.sh

备份位于 `/data/plugins/zwrt-devui/before-plan-a`。锁屏密码和自行添加的功能页均保留。

## 安装后的检查顺序

1. 首页三张卡的读数与原界面一致，底栏五个入口可正常进入和返回。
2. 使用手机扫描 无线局域网页的二维码，确认可以连接。
3. 打开「设置 → SIM 卡 → 管理 eSIM」，确认 eSIM 列表和名称正确。**此步仅查看，不修改。**
4. 卡内已有两张 eSIM 时，切换一次并切回，确认 5G 自动恢复联网。
5. 安装新 eSIM 时，先使用低价或免费的 eSIM 测试。删除操作最后测试。
6. 切换 SIM 卡时，先测试一张 4G 卡，再测试 5G 卡。
7. 会断网的操作最后测试：修改 无线局域网名称或密码、信道和带宽、访客网络、屏蔽设备、APN、蜂窝数据、网络模式、小区锁定。

## 第 1.0 版：首个开源版本

- 屏幕与服务、服务程序（linkd）和 App 的版本号统一为 1.0。
- 首页和屏幕顶部不再提醒正在漫游。

## 会读取的本机令牌

「断网自动恢复」和「每日流量」这两个接口，后端要求带访问令牌。屏幕程序会读设备上的 `/data/zwrt-datad/auth.token`，只发给本机的后端（127.0.0.1），不写日志，也不显示。不用这两页就不会读。

## 每项功能怎么工作

- **WiFi 名称和密码**：两个频段相同时一起改，不同时只改选中的那个。设备要重启 WiFi，两个频段依次保存，最长约两分钟。
- **访客 WiFi**：开关、名称、密码、时限、二维码。
- **设备**：改备注、拉黑、移出黑名单。
- **短信**：查看、删除；给运营商发查询指令。中国移动、联通、电信有现成指令，其他卡自己填号码和内容。只能用 5G 主卡发送，按运营商资费收费。
- **流量**：本月已用、套餐、清零日、校准，三张卡分开。到量后 5G 怎么处理由原厂系统决定。
- **APN**：5G、4G1、4G2 分别切换自动或手动。用户名和密码在网页后台填。

关闭数据、打开漫游、拉黑、删短信、发短信、切 APN、锁小区、打开「恢复不了就重启」、重启关机都要点两次。

## 阻止中兴系统更新

默认打开。开关在屏幕「设置 → 检修」、App「设置 → 关于本机」、网页后台「技术 → 软件更新」。打开时关掉中兴的自动更新和定时查询，在 `/etc/hosts` 里挡住升级服务器，已下载、还没安装的更新包会删掉；每 10 分钟检查一次，被改回去会再关掉。关闭开关或运行 `restore.sh` 时恢复原来的设置。TopFlow 自己的更新不受影响。`sh /data/topflow_ui/scripts/fota.sh state` 只看不改。

## 没有做的

短信转发。另外，按设备限速、SIM 卡 PIN、恢复出厂、系统升级：后端没有这些接口，请用原厂网页后台。

## 许可

`topflow_ui/proxy/mihomo` 是单独的程序，GPL-3.0。屏幕程序基于 zwrt-devui（MIT）。`ui/fonts` 里的字体裁剪自 Inter 和 Noto Sans CJK SC（OFL 1.1）。静态链接了 FreeType、litehtml、gumbo 和 stb_image；拼音词库由 jieba 和 pypinyin 的数据生成（都是 MIT）。`topflow-linkd` 静态链接了 lpac 项目的 libeuicc（LGPL-2.1，未改动）和 cJSON（MIT）；源码包里有全部源码和编译脚本，可以换上你自己改过的 libeuicc 重新编译。APP 里用了 ZXing（Apache-2.0）识别二维码。`ui/logos` 里的运营商标志是各公司的商标，只用来认出是哪家网络；图形和网络号的对应来自 luci-app-5gmodem（GPL-3.0）、carrier-explode（MIT）和 camara-landscape，说明和许可证在 `ui/logos/LICENSES.txt`、`GPL-3.0.txt`。许可证在 `licenses/`。
