#!/bin/bash
# Everywhere Apple 平台发布入口。所有步骤以脚本位置为基准，完整验证后才切换最新版本。
set -euo pipefail

root=$(cd -- "$(dirname -- "$0")" && pwd -P)
host="$root/swift/Host"
identity=${MAC_SIGN_IDENTITY:--}
bundle_identity=${EVERYWHERE_BUNDLE_MFI_IDENTITY:-1}
mode=all
die() { printf '%s\n' "$*" >&2; exit 1; }
usage() {
    cat <<'HELP'
用法：./package.sh [--mac-only | --ios-only] [导出父目录]
仅构建 Release，默认导出 Swift Mac App、macOS ZIP 和 iPhone/iPad IPA。
Build/Everywhere 指向最近一次完整导出。
单组件重建：./package.sh --iap2-helper 已暂存的.app
Mac 签名：MAC_SIGN_IDENTITY；构建辅助程序需要 Qt 6.8+、CMake 和 OpenSSL 3。
Mac 目标架构：EVERYWHERE_MAC_ARCH（默认本机架构，支持 arm64、x86_64）。
HELP
}
case "${1:-}" in
    -h|--help) usage; exit 0 ;;
    --mac-only) mode=mac; shift ;;
    --ios-only) mode=ios; shift ;;
    --iap2-helper) mode=iap2; shift ;;
    -*) usage >&2; exit 2 ;;
esac
(( $# <= 1 )) || die '最多指定一个输出目录。'
[[ ${1:-} != -* ]] || die '仅支持 Release 打包，请检查输出目录参数。'
[[ $(uname -s) == Darwin ]] || die 'Swift 发布需要 macOS 与完整 Xcode。'
mac_arch=${EVERYWHERE_MAC_ARCH:-$(uname -m)}
if [[ $mode != ios && $mac_arch != arm64 && $mac_arch != x86_64 ]]; then
    die 'EVERYWHERE_MAC_ARCH 必须为 arm64 或 x86_64。'
fi

# Mac 打包子进程及构建工具不继承 iOS 签名密码。
ios_password_provided=${EVERYWHERE_IOS_P12_PASSWORD+x}
ios_password=${EVERYWHERE_IOS_P12_PASSWORD-}
unset EVERYWHERE_IOS_P12_PASSWORD
if [[ -z ${DEVELOPER_DIR:-} ]] && ! xcrun --sdk iphoneos --show-sdk-path >/dev/null 2>&1; then
    export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/everywhere-build.XXXXXXXX")
stage=''
link_stage=''
cleanup() {
    rm -rf -- "$work"
    if [[ -n "$stage" ]]; then rm -rf -- "$stage"; fi
    if [[ -n "$link_stage" ]]; then rm -rf -- "$link_stage"; fi
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export CLANG_MODULE_CACHE_PATH=${CLANG_MODULE_CACHE_PATH:-"$work/module-cache"}
# 构建两个独立的 C++ 命令行程序。Qt 框架由它们共享，OpenSSL 静态链接。
native_helpers() {
    local app=$1 helper="$1/Contents/Helpers" frameworks="$1/Contents/Frameworks"
    local qt=${QT_ROOT_DIR:-} ssl=${OPENSSL_ROOT_DIR:-} name src file
    if [[ -z $qt ]]; then
        for file in "$HOME"/Qt/6.*/macos/bin/qt-cmake; do
            if [[ -x $file ]]; then qt=${file%/bin/qt-cmake}; fi
        done
    fi
    [[ -x "$qt/bin/qt-cmake" ]] || die '请用 QT_ROOT_DIR 指定 Qt macOS Kit。'
    if [[ -z $ssl ]]; then ssl=$(brew --prefix openssl@3); fi
    [[ -f "$ssl/lib/libssl.a" && -f "$ssl/lib/libcrypto.a" ]] || die '请指定目标架构的 OpenSSL 3 静态库。'
    # 用目标切片的实际最低版本标记导出的 App，避免旧系统打开后才发现辅助程序无法启动。
    local minimum
    minimum=$(for file in "$qt/lib/QtCore.framework/QtCore" "$qt/lib/QtNetwork.framework/QtNetwork" \
        "$qt/plugins/tls/libqsecuretransportbackend.dylib"; do
            xcrun vtool -arch "$mac_arch" -show-build "$file" || exit 1
        done |
        awk 'BEGIN { version="14.0"; major=14; minor=0 }
             $1 == "minos" { split($2, v, "."); if (v[1]+0 > major || (v[1]+0 == major && v[2]+0 > minor)) {
                 version=$2; major=v[1]+0; minor=v[2]+0
             } }
             END { print version }')
    if [[ $mode != iap2 ]]; then
        /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $minimum" "$app/Contents/Info.plist"
    fi
    "$qt/bin/qt-cmake" -S "$root/qt" -B "$work/native" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES="$mac_arch" -DCMAKE_OSX_DEPLOYMENT_TARGET="$minimum" \
        -DEVERYWHERE_MAC_HELPERS_ONLY=ON -DOPENSSL_ROOT_DIR="$ssl"
    cmake --build "$work/native" --config Release --parallel --target EverywhereWorker DeviceLocation
    mkdir -p "$frameworks" "$helper"
    for name in QtCore QtNetwork; do
        src="$qt/lib/$name.framework/Versions/A"
        local dest="$frameworks/$name.framework"
        mkdir -p "$dest/Versions/A"
        ditto "$src/Resources" "$dest/Versions/A/Resources"
        xcrun lipo "$src/$name" -thin "$mac_arch" -output "$dest/Versions/A/$name" 2>/dev/null ||
            install -m 755 "$src/$name" "$dest/Versions/A/$name"
        chmod 755 "$dest/Versions/A/$name"
        ln -sfn A "$dest/Versions/Current"
        ln -sfn Versions/Current/Resources "$dest/Resources"
        ln -sfn "Versions/Current/$name" "$dest/$name"
        codesign --force --sign "$identity" "$dest"
    done
    native_bundle "$helper/AccessoryLocation.app" EverywhereWorker accessory-location com.virtuallocation.iap2client
    native_bundle "$helper/DeviceLocation.app" DeviceLocation DeviceLocation com.virtuallocation.device-location
    local location="$helper/DeviceLocation.app" tls="$helper/DeviceLocation.app/Contents/PlugIns/tls"
    mkdir -p "$tls" "$location/Contents/Resources"
    printf '[Paths]\nPlugins = PlugIns\n' > "$location/Contents/Resources/qt.conf"
    install -m 755 "$qt/plugins/tls/libqsecuretransportbackend.dylib" "$tls/"
    codesign --force --sign "$identity" "$tls/libqsecuretransportbackend.dylib"
    codesign --force --sign "$identity" "$location"
    env -i PATH=/usr/bin:/bin "$location/Contents/MacOS/DeviceLocation" --check-runtime
    "$helper/AccessoryLocation.app/Contents/MacOS/accessory-location" --self-test
}

# 保持 Swift 端已有的程序路径、权限说明和进程边界。
native_bundle() {
    local bundle=$1 target=$2 name=$3 identifier=$4
    mkdir -p "$bundle/Contents/MacOS"
    install -m 755 "$work/native/cpp/$target" "$bundle/Contents/MacOS/$name"
    cat > "$bundle/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>$identifier</string>
<key>CFBundleExecutable</key><string>$name</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>LSBackgroundOnly</key><true/>
<key>NSBluetoothAlwaysUsageDescription</key><string>通过经典蓝牙访问已配对的 iPhone。</string>
<key>NSLocalNetworkUsageDescription</key><string>发现并连接已配对的 iPhone 或 iPad。</string>
<key>NSBonjourServices</key><array><string>_apple-mobdev2._tcp</string></array>
</dict></plist>
PLIST
    codesign --force --sign "$identity" "$bundle"
    codesign --verify --strict "$bundle"
}

# 只检查应用包。构建机上的签名和 CI 工具不进入发布目录。
check_native_app() {
    local found
    found=$(find "$1" \( -iname '*python*' -o -iname '*pyside*' -o -iname '*.py' -o -iname '*.pyc' \
        -o -iname '*.pyw' -o -iname '*.pyo' -o -iname '*.pyd' -o -iname '*.pyz' -o -name '__pycache__' \) -print -quit)
    [[ -z "$found" ]] || die "App 混入解释器或脚本 $found"
}

package_iap2() {
    local app=$1 src="$host/IAP2Client" helper="$1/Contents/Helpers"
    local notices="$app/Contents/Resources/IAP2" credentials="$app/Contents/Resources/asset/mfi"
    mkdir -p "$helper" "$notices" "$credentials"
    native_helpers "$app"
    xcrun clang -arch "$mac_arch" -Xlinker -sectcreate -Xlinker __TEXT -Xlinker __info_plist -Xlinker "$src/BridgeInfo.plist" \
        -O2 -fobjc-arc -framework Foundation -framework IOBluetooth "$src/native/bluetooth_bridge.m" -o "$helper/bluetooth-bridge"
    xcrun swiftc -target "$mac_arch-apple-macosx14.0" -O "$src/native/mfi_auth.swift" -o "$helper/mfi-auth"
    if [[ $bundle_identity != 0 ]]; then
        install -m 644 "$root/asset/mfi/certificate.p7b" "$credentials/"
        install -m 644 "$root/asset/mfi/identity.pk8" "$credentials/"
    fi
    local tool
    for tool in bluetooth-bridge mfi-auth; do
        codesign --force --sign "$identity" "$helper/$tool"
        codesign --verify --strict "$helper/$tool"
    done
    if [[ $bundle_identity != 0 ]]; then "$helper/mfi-auth" verify-bundle; fi
    cp "$src/LICENSE" "$src/NOTICE" "$notices/"
    (cd "$root" && COPYFILE_DISABLE=1 tar -czf "$notices/source.tar.gz" --exclude='.DS_Store' -C "$root" \
        package.sh qt/{CMakeLists.txt,VERSION} qt/cpp/{CMakeLists.txt,DesktopHelpers.cmake,backend/*.cpp,backend/*.h,*.cpp,*.h,*.qss,*.inc} \
        swift/Host/IAP2Client/{native/*.m,native/*.swift,BridgeInfo.plist,LICENSE,NOTICE,README.md})
}

# 对照 Mac 工程版本核验导出的两个 Apple 应用，避免只更新展示版本或漏改构建号。
verify_apple_version() {
    local plist=$1 key expected actual
    for key in CFBundleShortVersionString CFBundleVersion; do
        expected=$(/usr/libexec/PlistBuddy -c "Print :$key" "$host/MacApp/Info.plist")
        actual=$(/usr/libexec/PlistBuddy -c "Print :$key" "$plist")
        [[ -n "$actual" && "$actual" == "$expected" ]] || die "导出版本不匹配：$key 应为 $expected，实际为 $actual"
    done
}

package_mac() {
    local app="$stage/Everywhere.app" products
    if [[ $bundle_identity != 0 ]]; then
        [[ -r "$root/asset/mfi/certificate.p7b" && -r "$root/asset/mfi/identity.pk8" ]] || die '缺少 asset/mfi 配件身份。'
    fi
    local opts=(--package-path "$root/swift" --scratch-path "$work/mac" --cache-path "$work/cache" --configuration release --arch "$mac_arch")
    if [[ ${EVERYWHERE_NESTED_SANDBOX:-0} == 1 ]]; then opts+=(--disable-sandbox); fi
    xcrun swift build "${opts[@]}" --product MacHost
    products=$(xcrun swift build "${opts[@]}" --show-bin-path)
    [[ ${products##*/} == [Rr]elease ]] || die 'SwiftPM 未生成 Release 目录。'
    mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
    cp "$host/MacApp/Info.plist" "$app/Contents/"
    cp "$host/MacApp/VirtualLocation.icns" "$app/Contents/Resources/"
    cp "$products/MacHost" "$app/Contents/MacOS/"
    package_iap2 "$app"
    codesign --force --sign "$identity" "$app"
    codesign --verify --deep --strict "$app"
    ditto -c -k --sequesterRsrc --keepParent "$app" "$stage/Everywhere-macOS.zip"
    ditto -x -k "$stage/Everywhere-macOS.zip" "$work/mac-verify"
    codesign --verify --deep --strict "$work/mac-verify/Everywhere.app"
    verify_apple_version "$work/mac-verify/Everywhere.app/Contents/Info.plist"
    check_native_app "$work/mac-verify/Everywhere.app"
    local binary
    for binary in MacOS/MacHost Helpers/bluetooth-bridge Helpers/mfi-auth \
        Helpers/AccessoryLocation.app/Contents/MacOS/accessory-location \
        Helpers/DeviceLocation.app/Contents/MacOS/DeviceLocation; do
        xcrun lipo "$work/mac-verify/Everywhere.app/Contents/$binary" -verify_arch "$mac_arch"
    done
    env -i PATH=/usr/bin:/bin "$work/mac-verify/Everywhere.app/Contents/Helpers/DeviceLocation.app/Contents/MacOS/DeviceLocation" --check-runtime
    if [[ $bundle_identity != 0 ]]; then "$work/mac-verify/Everywhere.app/Contents/Helpers/mfi-auth" verify-bundle; fi
}

package_ios() {
    xcrun --sdk iphoneos --show-sdk-path >/dev/null || die '请将 DEVELOPER_DIR 指向完整 Xcode 的 Contents/Developer。'
    local opts=(CODE_SIGNING_ALLOWED=NO)
    if [[ ${EVERYWHERE_NESTED_SANDBOX:-0} == 1 ]]; then opts+=('OTHER_SWIFT_FLAGS=$(inherited) -Xfrontend -disable-sandbox'); fi
    xcrun xcodebuild -quiet -project "$root/swift/Apps/Mobile/Mobile.xcodeproj" -scheme Mobile \
        -configuration Release -sdk iphoneos -destination 'generic/platform=iOS' \
        -derivedDataPath "$work/ios" "${opts[@]}" build
    local app="$work/ios/Build/Products/Release-iphoneos/Everywhere.app"
    local plist="$app/Info.plist"
    [[ -x "$app/Everywhere" && ! -e "$app/embedded.mobileprovision" && ! -e "$app/_CodeSignature" ]]
    if codesign -d "$app" >/dev/null 2>&1; then die '预期为未签名 iOS 构建。'; fi
    [[ $(/usr/libexec/PlistBuddy -c 'Print :DTPlatformName' "$plist") == iphoneos ]]
    [[ $(/usr/libexec/PlistBuddy -c 'Print :UIDeviceFamily:0' "$plist") == 1 ]]
    [[ $(/usr/libexec/PlistBuddy -c 'Print :UIDeviceFamily:1' "$plist") == 2 ]]
    verify_apple_version "$plist"
    check_native_app "$app"
    mkdir "$work/Payload"
    mv "$app" "$work/Payload/"
    (cd "$work" && /usr/bin/zip -qry "$stage/Everywhere.ipa" Payload)
    /usr/bin/unzip -tq "$stage/Everywhere.ipa"
    local credentials="$root/asset/ios-signing"
    if [[ -d "$credentials" ]]; then
        if [[ -n "$ios_password_provided" ]]; then
            EVERYWHERE_IOS_P12_PASSWORD="$ios_password" /usr/bin/python3 "$host/iOSSigning/sign.py" "$stage" "$credentials"
        else
            /usr/bin/python3 "$host/iOSSigning/sign.py" "$stage" "$credentials"
        fi
    fi
}

if [[ $mode == iap2 ]]; then
    [[ $# == 1 && "$1" == *.app && -d "$1/Contents" ]] || die '请指定待组装的 Mac App。'
    app=$(cd -- "$1" && pwd -P)
    check_native_app "$app"
    package_iap2 "$app"
    check_native_app "$app"
    exit 0
fi

output=${1:-"$root/Build/Exports"}
mkdir -p -- "$output"
output=$(cd -- "$output" && pwd -P)
stage=$(mktemp -d "$output/.Everywhere-$mode-$(date +%Y%m%d-%H%M%S).XXXXXXXX")
if [[ $mode != mac ]]; then package_ios; fi
if [[ $mode != ios ]]; then package_mac; fi
name=${stage##*/}
release="$output/${name#.}"
mv "$stage" "$release"
stage=''
if [[ "$mode" == all && "$output" == "$root/Build/Exports" ]]; then
    latest="$root/Build/Everywhere"
    if [[ -e "$latest" && ! -L "$latest" ]]; then
        saved=$(mktemp -d "$output/Previous-Everywhere.XXXXXXXX")
        mv "$latest" "$saved/Everywhere"
    fi
    link_stage=$(mktemp -d "$root/Build/.latest.XXXXXXXX")
    ln -s "Exports/${name#.}" "$link_stage/Everywhere"
    /bin/mv -fh "$link_stage/Everywhere" "$latest"
fi
printf '已导出：%s\n' "$release"
