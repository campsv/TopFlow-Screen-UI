# 第三方组件与许可证

除特别说明外，TopFlow 自己的代码以 [MIT 许可证](LICENSE) 发布。
下列组件分别适用各自的许可证；本文件只是摘要，完整条款见 `licenses/` 和各个 `third_party/` 目录。

## 随源码使用的组件

- 屏幕程序基于 [zwrt-devui](https://github.com/33333s/zwrt-devui) 1.3.12（提交 `47a58fa`，MIT）。原许可证在 `prog/LICENSE`。
- litehtml（BSD）和 FreeType（FTL）在构建时由 `prog/scripts/` 下载并静态链接，版本固定在 `prog/scripts/deps-revs.sh`。Gumbo 为 Apache-2.0。
- `prog/third_party/stb/stb_image.h`（public domain / MIT，见 `licenses/stb_image.txt`）。
- eSIM 使用 lpac 的 libeuicc（LGPL-2.1），版本 b93436b，源码在 `link/third_party/euicc`；只有 `sha256.c` 改了一处类型转换。
- `link/third_party/cjson` 是 cJSON（MIT）；`link/third_party/cjson-ext` 是 lpac 的 cJSON 扩展（MIT）。
- `link/third_party/speedtaier-cli` 是 [cosxs/speedtaier-cli](https://github.com/cosxs/speedtaier-cli)（MIT，提交 `6fba50d9`）及 `json-output.patch`。
- `remote/` 的 Go 依赖及其许可证见 `licenses/topflow-remote-go-modules.txt`。
- 字体（`prog/ui/fonts/`）为 OFL-1.1；拼音和其他词库的来源与许可证见 `licenses/`。
- 运营商图标的来源与商标声明见 `licenses/operator-logos.txt` 与 `tools/logos/LICENSES.txt`。

## 安装包内的第三方程序

安装包（Releases 中的 `topflow-screen-*.tar.gz`）还包含：

- [mihomo](https://github.com/MetaCubeX/mihomo) v1.19.35 官方 arm64 二进制，未作修改，GPL-3.0；源码在同一发布页：<https://github.com/MetaCubeX/mihomo/releases/tag/v1.19.35>。许可证全文在 `licenses/mihomo-GPL-3.0.txt`。
- 按 MIT 许可证编译的 speedtaier（全球网测）。

再次分发安装包时，请遵守上述许可证（尤其是 mihomo 的 GPL-3.0 与 libeuicc 的 LGPL-2.1），并保留 `licenses/` 中的许可证文本。
