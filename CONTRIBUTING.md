# 参与 TopFlow

欢迎提 Issue 和 Pull Request，中文或英文都可以。开始之前请先看 [README](README.md)、
[ARCHITECTURE.md](ARCHITECTURE.md) 和 [说明.md](说明.md)。

## 报告问题

- 先在 Issues 里搜索是否已有相同的问题；能用最小步骤复现最好。
- 写明屏幕与服务版本、App 版本、测试环境（真机 / 电脑模拟）和具体操作顺序。
- 安全漏洞不要公开提 Issue，请按 [SECURITY.md](SECURITY.md) 私下报告。
- 发日志前请删掉密码、token、Wi‑Fi 信息、eSIM 激活码、ICCID、IMEI、IMSI 等个人信息。

## 开发环境

主要开发环境是 Linux（x86_64）。完整依赖和每条命令见 [说明.md](说明.md)；
最短的检查路径是：

```sh
python3 tools/check_menu.py
bash link/build.sh host ./topflow-linkd-host
python3 link/tests/test_link.py ./topflow-linkd-host
```

设备程序用 zig 交叉编译（`pip install ziglang`）；屏幕程序先运行
`prog/tests/ui/build_preview.sh`；App 需要 Android 工具、esbuild 和 ZXing 源码。
安装包和签名密钥不提交到仓库（`.gitignore` 已排除常见产物和密钥）。

## 改代码时

- 新文件沿用现有注释风格，并加 `SPDX-License-Identifier: MIT` 头。
- 改菜单要同步三处：`tools/make_ui.py`、`app/www/app.js` 的 `MENU`、`admin/www/core.js` 的 `NAV`；
  改完运行 `python3 tools/check_menu.py`。需要新增页面时三端都要有入口。
- `prog/ui/` 的 HTML 由 `tools/make_ui.py` 生成；如果改了生成脚本，请重新生成：
  `python3 tools/make_ui.py tools/style-upstream.css prog/ui`。
- 发版时 `link/src/version.h` 的 `LINK_VERSION` / `APP_VERSION` 和 `link/src/admin.h` 的
  `ADMIN_VERSION` 要一起改。
- 改动行为时请同时更新或新增测试；测试脚本通常接受一个 host 版 linkd 或运行目录作参数，
  具体命令见 [说明.md](说明.md) 的“测试”一节。
- 引入新的第三方代码或资源前，先确认许可证兼容，并把许可证文本放到 `licenses/`，更新 [NOTICE.md](NOTICE.md)。
- 不要在 commit、Issue 或截图里放设备密码、token、eSIM 资料或签名密钥。

## Pull Request

PR 里请说明：改了什么、为什么、怎么验证的（贴相关测试命令和结果）。
如果只测过电脑模拟，请写明尚未上真机。设备上的操作（换卡、eSIM、改网络、升级）有断网或
变砖风险，请先读 `pack/README.md` 的检查清单。

提交贡献即表示同意按本仓库的 [MIT 许可证](LICENSE) 授权你的贡献。
