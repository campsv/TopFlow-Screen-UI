speedtaier-cli（全球网测命令行，MIT），上游 commit 6fba50d9。
json-output.patch：加了 --json，只输出一份 JSON 结果，供 topflow-linkd 读取。
编译：在上游源码打上补丁后
  CGO_ENABLED=0 GOOS=linux GOARCH=arm64 go build -trimpath -ldflags "-s -w" ./cmd/speedtaier
放到安装包 topflow_ui/bin/speedtaier。运行时总是带 --no-update-check，不会自我升级。
