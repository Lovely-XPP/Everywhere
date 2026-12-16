#!/bin/sh
# 兼容原命令，分发统一交给 C++ Qt Release 入口。
set -eu
root=$(cd "$(dirname "$0")" && pwd -P)
exec "$root/package-linux.sh" "$@"
