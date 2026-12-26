# TopFlow

[简体中文](README.md) · 繁體中文 · [English](README.en.md)

中興 TOPFLOW（MU5252）的觸控螢幕介面、網頁管理後台和手機 App。

目前版本：螢幕與服務 1.0，App 1.0。

## 主要功能

- **三張卡與 eSIM**：三張卡的訊號、流量和資料開關；eSIM 列表、切換、下載、刪除和重新命名。
- **網路與聚合**：選網、網路模式、鎖頻、鎖小區、APN；鏈路聚合和斷線切換。
- **流量與簡訊**：按卡、裝置和網站的流量統計與月報；三卡簡訊、話費查詢和新簡訊提醒。
- **分流與代理**：按網站、用途或裝置指定出口，規則與策略組，節點訂閱，連線記錄；內建 mihomo。
- **無線區域網路**：Wi-Fi 設定、訪客網路、NFC 連線、裝置限速/封鎖/出口、上網時間和廣告攔截。
- **檢測與統計**：測速、網路品質、訊號與基地台記錄、周邊小區、NAT、出口 IP、連通性、外洩和 AI 可用性檢測。
- **系統與維護**：主題和桌布、風扇與液冷、電池、自動維護、鎖定畫面、重新啟動關機、備份還原、日誌診斷。
- **遠端與更新**：Tailscale 遠端存取、網頁升級與回退、封鎖中興系統更新。
- **三端操作**：螢幕、Android / iPhone App 和網頁管理後台。

完整的功能說明見 [FEATURES.md](FEATURES.md)（簡體中文）；預覽圖和影片見 [videos/README.md](videos/README.md)。

介面目前只有簡體中文，下文「」內為介面上顯示的文字。

## 下載

安裝檔在 [Releases](../../releases)，部分版本只更新原始碼，以頁面上的版本為準：

| 檔案 | 用途 |
| --- | --- |
| `topflow-screen-1.0.tar.gz` | 裝置安裝檔：螢幕程式、服務和網頁後台 |
| `TopFlow-1.0.apk` | Android App |
| `TopFlow-1.0.ipa` | iPhone App，未簽署，需自行簽署後安裝 |

> Android 1.0 使用新的簽署金鑰；已經安裝舊版 App 的手機需要先解除安裝舊版，再安裝 1.0。

## 演示影片

[裝置篇 · 橫版](videos/TopFlow设备篇-横版.mp4) · [裝置篇 · 直式](videos/TopFlow设备篇-竖版.mp4) · [App 篇 · 橫版](videos/TopFlowApp篇-横版.mp4) · [App 篇 · 直式](videos/TopFlowApp篇-竖版.mp4)

四段 36 秒的演示影片介紹螢幕介面與手機 App；預覽圖和說明見 [videos/README.md](videos/README.md)。

## 安裝

裝置需要 root，並已安裝 zwrt-datad 和 zwrt-devui，詳見[安裝說明](pack/README.md)（簡體中文）。

已在裝置上安裝好 TopFlow 時，開啟網頁後台的「通用 → 软件更新」，選擇安裝檔即可。升級需要網頁後台密碼登入；如果網頁打不開，請用下方的傳輸線指令安裝。

也可以用傳輸線安裝：

    adb push topflow-screen-1.0.tar.gz /tmp/
    adb shell tar -xzf /tmp/topflow-screen-1.0.tar.gz -C /tmp
    adb shell sh /tmp/topflow-screen-1.0/install.sh

還原原廠程式時，把最後一行的 `install.sh` 換成 `restore.sh`。

## 目錄

| 目錄 | 內容 |
| --- | --- |
| `prog/` | 螢幕程式，基於 zwrt-devui 修改 |
| `link/` | 裝置服務 topflow-linkd |
| `remote/` | 遠端存取程式 topflow-remote（Go，Tailscale） |
| `admin/` | 網頁管理後台 |
| `app/` | Android App，以及兩個 App 共用的頁面 |
| `ios/` | iPhone App 外殼 |
| `tools/` | 配色、圖示、字型和介面的產生指令碼 |
| `pack/` | 安裝、還原指令碼和各版本說明 |
| `licenses/` | 第三方授權條款 |

編譯、測試和打包的方法見[原始碼說明](说明.md)（簡體中文）。App 簽署金鑰不在儲存庫裡，更新已安裝的 Android App 必須使用原來的金鑰。

## 第三方元件

- 螢幕程式基於 [zwrt-devui](https://github.com/33333s/zwrt-devui) 1.3.12（提交 `47a58fa`，MIT）。
- eSIM 使用 lpac 的 libeuicc（LGPL-2.1），原始碼在 `link/third_party/euicc`，僅 `sha256.c` 改了一處型別轉換。
- 安裝檔內含 [mihomo](https://github.com/MetaCubeX/mihomo)（GPL-3.0）。
- 其他元件的授權條款見 `licenses/`、`link/third_party/` 和 `tools/logos/LICENSES.txt`。
- 電信業者圖示是各公司的商標，僅用於標示網路。

## 參與和授權

歡迎提交 Issue 和 Pull Request。模組劃分見 [ARCHITECTURE.md](ARCHITECTURE.md)，編譯、測試約定見 [CONTRIBUTING.md](CONTRIBUTING.md)。安全漏洞請不要公開開 Issue，按 [SECURITY.md](SECURITY.md) 報告。

TopFlow 自己的程式碼以 [MIT 授權](LICENSE) 發布。第三方元件（zwrt-devui、libeuicc、mihomo 等）仍適用各自授權條款，摘要見 [NOTICE.md](NOTICE.md)。
