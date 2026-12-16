#!/usr/bin/env bash
# 检查 Qt Android Kit 和 SDK。仅 --release 会导出签名 APK。
set -euo pipefail
umask 077
root=$(cd "$(dirname "$0")" && pwd -P)
tools_dir="$root/Build/AndroidEnv"
if [[ -z ${ANDROID_SDK_ROOT:-} && -z ${ANDROID_HOME:-} ]]; then
    for candidate in "$tools_dir/sdk" "$HOME/Library/Android/sdk" "$HOME/Android/Sdk"; do
        if [[ -d "$candidate/platforms" || -d "$candidate/cmdline-tools" ]]; then
            ANDROID_SDK_ROOT=$candidate
            break
        fi
    done
fi
export ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-"$tools_dir/sdk"}}
export ANDROID_HOME="$ANDROID_SDK_ROOT"
if [[ -x "$tools_dir/jdk/bin/javac" && -z ${JAVA_HOME:-} ]]; then
    export JAVA_HOME="$tools_dir/jdk"
elif [[ -z ${JAVA_HOME:-} && -x /usr/libexec/java_home ]]; then
    export JAVA_HOME="$(/usr/libexec/java_home -v 17)"
fi
export PATH="${JAVA_HOME:-}/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH"
exec "${ANDROID_HOST_PYTHON:-python3}" -B "$root/package-android.py" "$@"
