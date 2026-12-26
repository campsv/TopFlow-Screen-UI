# TopFlow

[简体中文](README.md) · [繁體中文](README.zh-Hant.md) · English

A touchscreen interface, web admin and phone app for the ZTE TOPFLOW (MU5252).

Current version: screen and service 1.0, app 1.0.

## Features

- **Three cards and eSIM** — signal, data use and data switches for all three cards; eSIM list, switching, download, delete and rename.
- **Mobile network** — network selection, network mode, band and cell lock, per-card APN; link aggregation and failover.
- **Data and SMS** — traffic stats by card, device and site, plus monthly reports; SMS on all three cards, balance queries and new-message alerts.
- **Split routing and proxy** — choose the exit by destination, use or device; rules and proxy groups, node subscriptions, connection log; built-in mihomo.
- **Wi-Fi and devices** — Wi-Fi settings, guest network, NFC pairing, per-device rate limit, block and exit, internet hours and ad blocking.
- **Tests and history** — speed tests, network quality, signal and cell history, neighbour cells, NAT type, exit IP, reachability, leak and AI availability checks.
- **System** — themes and wallpapers, fan and liquid cooling, battery, scheduled maintenance, lock screen, reboot and power off, backup and restore, logs.
- **Remote access and updates** — Tailscale remote access, web update and rollback, block ZTE system updates.
- **Three interfaces** — device touchscreen, Android / iPhone app and web admin.

Full feature list: [FEATURES.md](FEATURES.md) (Chinese). Previews and demo videos: [videos/README.md](videos/README.md).

The interface is in Simplified Chinese only. Menu names below are given in English with the on-screen text in brackets.

## Download

Get the packages from [Releases](../../releases). Some versions are source only, so check which version is listed there:

| File | What it is |
| --- | --- |
| `topflow-screen-1.0.tar.gz` | Device package: screen program, service and web admin |
| `TopFlow-1.0.apk` | Android app |
| `TopFlow-1.0.ipa` | iPhone app, unsigned; sign it yourself before installing |

> The 1.0 Android app uses a new signing key. Phones with an older app installed must uninstall it before installing 1.0.

## Videos

[Device, landscape](videos/TopFlow设备篇-横版.mp4) · [Device, portrait](videos/TopFlow设备篇-竖版.mp4) · [App, landscape](videos/TopFlowApp篇-横版.mp4) · [App, portrait](videos/TopFlowApp篇-竖版.mp4)

Four 36-second demo videos showing the screen interface and the phone app. Previews and descriptions are in [videos/README.md](videos/README.md) (Chinese).

## Install

The device must be rooted and already have zwrt-datad and zwrt-devui installed. See the [installation guide](pack/README.md) (Simplified Chinese).

Once TopFlow is installed, open Software Update (软件更新) under General (通用) in the web admin and choose the package. Upgrading requires the web admin password; if the web admin is unreachable, use the cable commands below.

You can also install over a cable:

    adb push topflow-screen-1.0.tar.gz /tmp/
    adb shell tar -xzf /tmp/topflow-screen-1.0.tar.gz -C /tmp
    adb shell sh /tmp/topflow-screen-1.0/install.sh

To go back to the original program, replace `install.sh` with `restore.sh` in the last line.

## Folders

| Folder | Contents |
| --- | --- |
| `prog/` | Screen program, based on zwrt-devui |
| `link/` | Device service, topflow-linkd |
| `remote/` | Remote access program, topflow-remote (Go, Tailscale) |
| `admin/` | Web admin |
| `app/` | Android app, and the pages both apps share |
| `ios/` | iPhone app shell |
| `tools/` | Scripts that generate colours, icons, fonts and pages |
| `pack/` | Install and restore scripts, and notes for each version |
| `licenses/` | Third-party licences |

For building, testing and packaging, see the [source notes](说明.md) (Simplified Chinese). The app signing key is not in this repository. Updating an installed Android app requires the original key.

## Third-party components

- The screen program is based on [zwrt-devui](https://github.com/33333s/zwrt-devui) 1.3.12 (commit `47a58fa`, MIT).
- eSIM uses libeuicc from lpac (LGPL-2.1). Its source is in `link/third_party/euicc`, with one type cast changed in `sha256.c`.
- The device package includes [mihomo](https://github.com/MetaCubeX/mihomo) (GPL-3.0).
- For other licences, see `licenses/`, `link/third_party/` and `tools/logos/LICENSES.txt`.
- Carrier logos are trademarks of their owners and are used only to identify networks.

## Contributing and licence

Issues and pull requests are welcome. See [ARCHITECTURE.md](ARCHITECTURE.md) for the module map and [CONTRIBUTING.md](CONTRIBUTING.md) for how to build and test (in Chinese; English issues and pull requests are welcome). Please report security issues privately, as described in [SECURITY.md](SECURITY.md).

TopFlow's own code is released under the [MIT License](LICENSE). Third-party components (zwrt-devui, libeuicc, mihomo and others) remain under their own licences; see [NOTICE.md](NOTICE.md) for a summary.
