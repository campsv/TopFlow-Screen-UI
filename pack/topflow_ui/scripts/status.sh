#!/bin/sh
# 信号、网速、温度、电量、每张卡的流量。只读
. "$(dirname "$0")/lib.sh"
part /dev/status
