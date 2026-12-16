#!/bin/sh
# 保留历史命令。macOS 仅导出 Swift MacHost。
set -eu
root=$(cd "$(dirname "$0")" && pwd -P)
if [ "${1:-}" = --output-dir ] && [ "$#" -eq 2 ]; then
    set -- "$2"
elif [ "$#" -gt 0 ]; then
    echo '请使用 ./package.sh --mac-only [导出父目录]' >&2
    exit 2
fi
exec "$root/package.sh" --mac-only "$@"
