"""在 macOS 或 Linux 用 Qt C++ arm64 Kit 构建、签名并验证 Release APK。"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

from qt.android_toolchain import require_packages, revision, sdkmanager, select, verify_build_tools
from qt.app_version import VERSION

ROOT = Path(__file__).resolve().parent
SIGNING = ROOT / "asset/android-signing"
PACKAGE = "com.virtuallocation.everywhere"


def run(*args, **kwargs):
    """任一步骤失败即退出，不覆盖之前的发布包。"""
    return subprocess.run(args, check=True, **kwargs)


def kits():
    """按显式路径或本机 Qt 安装目录选择同一版本的目标和主机 Kit。"""
    explicit = os.getenv("QT_ANDROID_ROOT") or os.getenv("QT_ROOT_DIR")
    if explicit:
        kit = Path(explicit).expanduser().resolve()
    else:
        kits = [p for p in (Path.home() / "Qt").glob("6.*/android_arm64_v8a")
                if (p / "bin/qt-cmake").is_file() and revision(p.parent.name)]
        if not kits:
            raise SystemExit("请将 QT_ANDROID_ROOT 指向 Qt 的 android_arm64_v8a Kit")
        kit = max(kits, key=lambda p: revision(p.parent.name))
    host = Path(os.getenv("QT_HOST_PATH", kit.parent / ("macos" if sys.platform == "darwin" else "gcc_64")))
    for path in (kit / "bin/qt-cmake", host / "bin/androiddeployqt"):
        if not path.is_file():
            raise SystemExit(f"缺少 Qt 工具 {path}，请检查 QT_ANDROID_ROOT 和 QT_HOST_PATH")
    return kit, host.resolve()


def verify_apk(apk, tools, work, api):
    """拒绝调试标志、错误包名和 ABI、损坏的归档及缺失的蓝牙或 TLS 依赖。"""
    manifest = subprocess.check_output([tools / "aapt", "dump", "badging", apk], text=True)
    required = (f"package: name='{PACKAGE}'", f"versionName='{VERSION}'", "sdkVersion:'28'",
                f"targetSdkVersion:'{api}'", "android.permission.BLUETOOTH_CONNECT")
    if ("application-debuggable" in manifest or not all(s in manifest for s in required)
            or "native-code: 'arm64-v8a'" not in manifest.splitlines()):
        raise SystemExit("APK 的 Release 标志、版本、权限、ABI 或 SDK 不匹配")
    libraries = {"libEverywhereQt_arm64-v8a.so", "libQt6Bluetooth_arm64-v8a.so",
                 "libplugins_tls_qopensslbackend_arm64-v8a.so", "libssl_3.so", "libcrypto_3.so"}
    classes = {"Lorg/qtproject/qt/android/bluetooth/QtBluetoothBroadcastReceiver;",
               "Lorg/qtproject/qt/android/bindings/QtActivity;"}
    with zipfile.ZipFile(apk) as archive:
        names = (name.lower() for name in archive.namelist())
        if archive.testzip() or any("python" in name or "pyside" in name or "__pycache__" in name or
                                    name.endswith((".py", ".pyc", ".pyw", ".pyo", ".pyd", ".pyz")) for name in names):
            raise SystemExit("APK 损坏或混入 Python 运行库")
        for name in archive.namelist():
            if name.startswith("lib/arm64-v8a/"):
                libraries.discard(Path(name).name)
            if re.fullmatch(r"classes\d*\.dex", name):
                dex = work / name
                dex.write_bytes(archive.read(name))
                # DEX 字符串使用 Modified UTF-8，只解码类描述符中的 ASCII 路径。
                definitions = subprocess.check_output([tools / "dexdump", dex])
                for descriptor in re.findall(rb"Class descriptor\s*:\s*'([\x20-\x26\x28-\x7e]+)'", definitions):
                    classes.discard(descriptor.decode("ascii"))
    if libraries or classes:
        raise SystemExit(f"APK 缺少运行依赖 {sorted(libraries | classes)}")


def package(args, work, kit, host, api, platform, tools, ndk):
    """使用独立构建目录，仅读取本次 Gradle release 变体的唯一未签名文件。"""
    keystore = Path(os.getenv("EVERYWHERE_ANDROID_KEYSTORE", SIGNING / "release.p12")).resolve()
    password = Path(os.getenv("EVERYWHERE_ANDROID_PASSWORD_FILE", SIGNING / "password")).resolve()
    alias = os.getenv("EVERYWHERE_ANDROID_KEY_ALIAS", "everywhere")
    if not keystore.is_file() or not password.is_file() or alias.lower() == "androiddebugkey":
        raise SystemExit("需要 Android 发布密钥、密码文件和非调试别名")
    run("keytool", "-list", "-keystore", keystore, "-storepass:file", password, "-alias", alias,
        stdout=subprocess.DEVNULL)
    build = work / "cmake"
    options = [f"-DQT_HOST_PATH={host}", f"-DANDROID_SDK_ROOT={args.sdk}", f"-DANDROID_NDK_ROOT={ndk}",
               "-DANDROID_ABI=arm64-v8a", "-DEVERYWHERE_PACKAGE=ON", "-DCMAKE_BUILD_TYPE=Release",
               "-DQT_ANDROID_DEPLOYMENT_TYPE=Release", "-DQT_ANDROID_SIGN_APK=OFF",
               f"-DQT_ANDROID_SDK_BUILD_TOOLS_REVISION={tools.name}",
               f"-DEVERYWHERE_ANDROID_TARGET={api}", f"-DEVERYWHERE_ANDROID_PLATFORM={platform.name[8:]}"]
    if source := os.getenv("FETCHCONTENT_SOURCE_DIR_ANDROID_OPENSSL"):
        options.append(f"-DFETCHCONTENT_SOURCE_DIR_ANDROID_OPENSSL={Path(source).resolve()}")
    run(kit / "bin/qt-cmake", "-S", ROOT / "qt", "-B", build, "-G", "Ninja", *options)
    verify_build_tools(build / "cpp/android-EverywhereQt-deployment-settings.json", tools.name)
    run("cmake", "--build", build, "--config", "Release", "--target", "apk", "--parallel")
    release = build / "cpp/android-build/build/outputs/apk/release"
    metadata = json.loads((release / "output-metadata.json").read_text(encoding="utf-8"))
    elements = metadata["elements"]
    if (metadata["variantName"] != "release" or metadata["applicationId"] != PACKAGE
            or len(elements) != 1 or elements[0]["versionName"] != VERSION
            or not re.fullmatch(r"[\w.-]+-release-unsigned\.apk", elements[0]["outputFile"])):
        raise SystemExit("Gradle 未生成预期的唯一 Release APK")
    aligned, signed = work / "aligned.apk", work / "signed.apk"
    run(tools / "zipalign", "-P", "16", "-f", "4", release / elements[0]["outputFile"], aligned)
    run(tools / "apksigner", "sign", "--ks", keystore, "--ks-key-alias", alias,
        "--ks-pass", f"file:{password}", "--out", signed, aligned)
    run(tools / "apksigner", "verify", "--min-sdk-version", "28", signed)
    run(tools / "zipalign", "-c", "-P", "16", "4", signed)
    verify_apk(signed, tools, work, api)
    args.output_dir.mkdir(parents=True, exist_ok=True)
    final = args.output_dir / f"Everywhere-{VERSION}-arm64-release.apk"
    with tempfile.TemporaryDirectory(dir=args.output_dir) as dest:
        staged = Path(dest) / final.name
        shutil.copyfile(signed, staged)
        staged.replace(final)
    print(final)


def main():
    """无参数只检查工具并补齐 SDK。每次发布使用全新的 CMake 和 Gradle 工程。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release", action="store_true", help="构建签名 Release APK")
    parser.add_argument("--clean", action="store_true", help="兼容旧命令，现已默认全新构建")
    parser.add_argument("--sdk", type=Path, default=os.getenv("ANDROID_SDK_ROOT") or os.getenv("ANDROID_HOME"))
    parser.add_argument("--ndk", type=Path, default=os.getenv("ANDROID_NDK_ROOT"))
    parser.add_argument("--output-dir", type=Path, default=ROOT / "Build/Android")
    args = parser.parse_args()
    if not args.sdk or sys.platform not in ("linux", "darwin"):
        parser.error("请在 macOS 或 Linux 设置 ANDROID_SDK_ROOT")
    args.sdk = args.sdk.resolve()
    os.environ.update(ANDROID_HOME=str(args.sdk), ANDROID_SDK_ROOT=str(args.sdk))
    for name in ("cmake", "ninja", "javac", "keytool"):
        if not shutil.which(name):
            parser.error(f"缺少 {name}，请检查 PATH 和 JAVA_HOME")
    kit, host = kits()
    api, platform, build, ndk, missing = select(args.sdk, args.ndk)
    if missing:
        manager = sdkmanager(args.sdk)
        if not manager:
            parser.error("缺少 Android Command-line Tools")
        run(manager, f"--sdk_root={args.sdk}", *missing)
        api, platform, build, ndk, missing = select(args.sdk, args.ndk)
        require_packages(missing)
    os.environ["ANDROID_NDK_ROOT"] = str(ndk)
    print(f"Kit {kit}，主机 {host}，API {api}，Build Tools {build}，NDK {ndk}", flush=True)
    if args.release:
        with tempfile.TemporaryDirectory(prefix="Everywhere-android-") as directory:
            package(args, Path(directory), kit, host, api, platform, args.sdk / "build-tools" / build, ndk)


if __name__ == "__main__":
    main()
