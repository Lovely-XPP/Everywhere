#!/bin/sh
# 仅发布 Linux x64 C++ Qt Release。Python 用于构建脚本及独立设备服务。
set -eu
umask 077
root=$(cd "$(dirname "$0")" && pwd -P)
[ "$(uname -s)" = Linux ] || { echo '请在 Linux x64 上运行。' >&2; exit 2; }
exec "${EVERYWHERE_QT_PYTHON:-python3.13}" -B "$root/qt/package_desktop.py" "$@"
