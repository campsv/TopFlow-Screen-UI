# 安全

## 报告漏洞

请不要在公开 Issue 里发安全漏洞。请使用 GitHub 仓库 **Security → Report a vulnerability**
的私密漏洞报告功能；报告里请写清影响范围、复现步骤和受影响的版本。
只有最新版本（main / 最新 Release）会修。

## 安全模型

- 安装和运行需要设备的 root 权限，并依赖已安装的 zwrt-datad 和 zwrt-devui。能在设备上
  执行的本地程序本来就可以读写设备，这不属于本项目的防护目标。
- `topflow-linkd` 的 9470 端口在 **127.0.0.1 上不需要 token**（本机程序互相信任）。
  请勿把 9470 直接暴露到不可信网络；局域网访问要带 zwrt-datad 登录发的 token。
- 网页管理后台有网页登录密码和接口密钥；接口密钥没有升级权限，固件升级需要网页密码。
- 远程访问用 Tailscale（tsnet）。`topflow-remote` 只把 tailnet 里的 9470、9461 转发到
  设备局域网地址，从不转发到 127.0.0.1。
- 升级安装包**没有签名**。请只安装本项目 GitHub Releases 里的包；网页升级失败会自动
  换回 `update/prev` 里的上一版本。不要使用来源不明的安装包。
- “分流/代理打开时网页不能借设备自身地址绕过登录”和“后台的登录、钥匙、不该打开的地址”
  等边界有对应的测试：`link/tests/loopback_lab.py`、`admin/tests/security.py`。

## 不属于本项目的范围

- 第三方组件本身（mihomo、libeuicc、zwrt-datad、zwrt-devui 等）的漏洞，请报给对应上游。
- 已经获得设备 root 的攻击者，或用户自己泄露密码 / token / Tailscale 账号。
- 硬件、原厂固件的漏洞。
