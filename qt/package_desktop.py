"""在本机生成 C++ Qt Release 部署包和 Qt IFW 离线安装程序。macOS 由 package.sh 处理。"""
import argparse
from datetime import date
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
from xml.etree import ElementTree as ET

from app_version import VERSION

SRC = Path(__file__).resolve().parent
ROOT = SRC.parent
IAP2 = ROOT / "swift/Host/IAP2Client"
WINDOWS = sys.platform == "win32"
EXE = ".exe" if WINDOWS else ""
SYSTEM = "windows" if WINDOWS else "linux"
ARCH = {"AMD64": "x64", "x86_64": "x64", "aarch64": "arm64"}.get(platform.machine())
PRODUCT = f"Everywhere-{VERSION}-{SYSTEM}-{ARCH}"
APP = f"EverywhereQt{EXE}"
SERVICE = f"EverywhereService{EXE}"
IDENTITY_FILES = ("certificate.p7b", "identity.pk8")


def run(*args, **kwargs):
    """子进程失败时中断，所有输出先在临时目录完成验证。"""
    return subprocess.run(args, check=True, **kwargs)


def binarycreator():
    """优先使用显式指定的 IFW 工具，其次查找 PATH 和标准安装目录。"""
    selected = os.getenv("BINARYCREATOR") or shutil.which("binarycreator")
    if selected:
        return Path(selected).resolve(strict=True)
    roots = [Path.home() / "Qt"]
    if os.getenv("QT_ROOT_DIR"):
        roots.insert(0, Path(os.environ["QT_ROOT_DIR"]).resolve().parents[1])
    for root in roots:
        tools = list(root.glob(f"Tools/QtInstallerFramework/*/bin/binarycreator{EXE}"))
        if tools:
            return max(tools, key=lambda p: tuple(map(int, p.parents[1].name.split("."))))
    raise SystemExit("找不到 Qt Installer Framework，请设置 BINARYCREATOR 或只构建 deploy")


def deploy(work, stage):
    """以单配置 Ninja 构建并测试 Release，再由 Qt 的 CMake 部署脚本收集运行依赖。"""
    build = work / "build"
    options = ["-DCMAKE_BUILD_TYPE=Release", "-DEVERYWHERE_PACKAGE=ON", "-DEVERYWHERE_TESTS=ON",
               "-DCMAKE_INSTALL_LIBDIR=lib"]
    if os.getenv("QT_ROOT_DIR"):
        kit = Path(os.environ["QT_ROOT_DIR"]).resolve()
        options.append(f"-DCMAKE_PREFIX_PATH={kit.as_posix()}")
        os.environ["PATH"] = str(kit / "bin") + os.pathsep + os.environ["PATH"]
    run("cmake", "-S", SRC, "-B", build, "-G", "Ninja", *options)
    run("cmake", "--build", build, "--config", "Release", "--parallel")
    run("ctest", "--test-dir", build, "-C", "Release", "--output-on-failure", "--no-tests=error")
    run("cmake", "--install", build, "--config", "Release", "--prefix", stage)
    required = ["bin/" + APP, "bin/qt.conf"]
    if WINDOWS:
        required += ["bin/Qt6Widgets.dll", "plugins/platforms/qwindows.dll", "plugins/tls/qschannelbackend.dll"]
    else:
        required += ["lib/libQt6Widgets.so.6", "plugins/platforms/libqxcb.so", "plugins/tls/libqopensslbackend.so"]
    for item in required:
        if not (stage / item).is_file():
            raise RuntimeError(f"Qt 未完成部署，缺少 {item}")
    if WINDOWS and list(stage.rglob("Qt6Cored.dll")):
        raise RuntimeError("部署目录混入 Qt Debug 库")


def resources(stage, identity):
    """配件身份按选项单独复制。许可证和对应源码只从列出的项目文件中收集。"""
    for name in identity:
        dest = stage / "bin/backend/asset/mfi"
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / "asset/mfi" / name, dest / name)
    notices = stage / "licenses/accessory_location"
    notices.mkdir(parents=True)
    for name in ("NOTICE", "LICENSE"):
        shutil.copyfile(IAP2 / name, notices / name)
    patterns = ["qt/CMakeLists.txt", "qt/VERSION", "qt/README.md", "qt/ifw/*.qs", "qt/native/*.cpp",
                "qt/cpp/**/*.cpp", "qt/cpp/**/*.h", "qt/cpp/*.cmake", "qt/cpp/*.qss", "qt/cpp/*.inc",
                "qt/cpp/CMakeLists.txt", "qt/cpp/*.in", "qt/cpp/android/AndroidManifest.xml",
                "swift/Host/IAP2Client/NOTICE", "swift/Host/IAP2Client/LICENSE", "swift/Host/IAP2Client/README.md"]
    with tarfile.open(notices / "source.tar.gz", "w:gz") as archive:
        for pattern in patterns:
            for path in sorted(ROOT.glob(pattern)):
                if path.is_file() and not path.is_symlink() and not path.name.startswith("."):
                    archive.add(path, arcname=path.relative_to(ROOT), recursive=False)


def check_identity(stage, identity):
    """逐字节核对部署、解压或安装后的配件身份，拒绝缺件、替换或意外夹带。"""
    for name in IDENTITY_FILES:
        bundled = stage / "bin/backend/asset/mfi" / name
        if name not in identity:
            if bundled.exists() or bundled.is_symlink():
                raise RuntimeError(f"成品意外包含配件文件 {name}")
            continue
        if bundled.is_symlink() or not bundled.is_file() or not bundled.stat().st_size:
            raise RuntimeError(f"成品缺少有效的配件文件 {name}")
        if bundled.read_bytes() != (ROOT / "asset/mfi" / name).read_bytes():
            raise RuntimeError(f"成品配件文件 {name} 与本次打包输入不一致")


def smoke_test(stage, identity, work):
    """从独立工作目录启动已部署程序，移除开发 Kit、源码和解释器环境变量。"""
    check_identity(stage, identity)
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("QT_", "EVERYWHERE_", "PYTHON", "LD_LIBRARY_PATH", "QML"))}
    env.update(QT_QPA_PLATFORM="offscreen")
    if WINDOWS:
        env["PATH"] = os.pathsep.join([os.environ["SystemRoot"] + r"\System32", os.environ["SystemRoot"]])
    else:
        env["PATH"] = "/usr/bin:/bin"
    backend = stage / "bin"
    for path in stage.rglob("*"):
        if (path.suffix.lower() in {".py", ".pyc", ".pyw", ".pyo", ".pyd", ".pyz"} or
                path.name.lower().startswith(("python", "libpython", "_internal", "__pycache__", "pyside", "pymobiledevice"))):
            raise RuntimeError(f"成品混入了脚本或解释器 {path}")
    verify = ["--verify-bundle"] if "identity.pk8" in identity else []
    actual = subprocess.check_output([stage / "bin" / APP, "--version"], cwd=work, env=env,
                                     text=True, timeout=30).strip()
    if actual != VERSION:
        raise RuntimeError(f"应用版本 {actual!r} 与发布版本 {VERSION} 不一致")
    run(backend / SERVICE, "--self-test", *verify, cwd=work, env=env, timeout=180)
    run(stage / "bin" / APP, "--smoke-test", cwd=work, env=env, timeout=100)


def portable(stage, output):
    """Windows 使用 ZIP。Linux 保留动态库符号链接和启动文件的执行位。"""
    if WINDOWS:
        return Path(shutil.make_archive(str(output / f"{PRODUCT}-deploy"), "zip", stage.parent, stage.name))
    path = output / f"{PRODUCT}-deploy.tar.gz"
    with tarfile.open(path, "w:gz") as archive:
        archive.add(stage, arcname=stage.name)
    return path


def xml_file(path, root, **values):
    """用 UTF-8 XML 写入 IFW 元数据，转义属性值和文本。"""
    element = ET.Element(root)
    for key, value in values.items():
        ET.SubElement(element, key).text = value
    ET.ElementTree(element).write(path, encoding="utf-8", xml_declaration=True)


def installer(stage, output, creator):
    """将同一份已验证的 Release 目录作为 IFW 唯一组件，创建离线安装程序。"""
    work = stage.parent
    component = work / "packages/com.virtuallocation.everywhere"
    meta = component / "meta"
    meta.mkdir(parents=True)
    xml_file(work / "config.xml", "Installer", Name="Everywhere", Version=VERSION, Title="Everywhere",
             Publisher="Everywhere", StartMenuDir="Everywhere", TargetDir="@HomeDir@/Everywhere",
             RunProgram=f"@TargetDir@/bin/{APP}", RunProgramDescription="Launch Everywhere")
    xml_file(meta / "package.xml", "Package", DisplayName="Everywhere", Description="Everywhere desktop",
             Version=VERSION, ReleaseDate=date.today().isoformat(), Default="true", ForcedInstallation="true",
             Script="installscript.qs")
    shutil.copyfile(SRC / "ifw/installscript.qs", meta / "installscript.qs")
    stage.rename(component / "data")
    target = output / (PRODUCT + ("-ifw.exe" if WINDOWS else "-ifw.run"))
    run(creator, "--offline-only", "-c", work / "config.xml", "-p", work / "packages", target, cwd=work)
    if not WINDOWS:
        target.chmod(0o700)
    return target


def verify_package(path, work, identity):
    """在临时目录解压或静默安装，检查移动目录后仍能离屏启动。"""
    if "-deploy." in path.name:
        destination = work / "unpacked"
        if WINDOWS:
            shutil.unpack_archive(path, destination, "zip")
        else:
            with tarfile.open(path) as archive:
                archive.extractall(destination, filter="data")
        stage = destination / "Everywhere"
    else:
        stage = work / "IFW install"
        run(path, "--root", stage, "--confirm-command", "--default-answer", "install",
            cwd=work, env=dict(os.environ, QT_QPA_PLATFORM="offscreen"), timeout=300)
    smoke_test(stage, identity, work)


def export_packages(stage, identity, package_format, output_dir, creator):
    """为已部署的 Release 目录添加资源，按所选格式打包，全部通过检查后才导出。"""
    work = stage.parent
    resources(stage, identity)
    smoke_test(stage, identity, work)
    output_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output_dir.resolve()) as dest:
        output = Path(dest)
        results = []
        if package_format != "ifw":
            results.append(portable(stage, output))
        if creator:
            results.append(installer(stage, output, creator))
        for result in results:
            if not result.is_file() or not result.stat().st_size:
                raise RuntimeError(f"打包失败 {result}")
            if ("identity.pk8" in identity or os.getenv("GITHUB_ACTIONS") == "true"
                    or os.getenv("EVERYWHERE_VERIFY_PACKAGES") == "1"):
                verify_package(result, work, identity)
        for result in results:
            print(result.replace(output_dir / result.name), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--format", choices=("deploy", "ifw", "all"), default="all")
    parser.add_argument("--output-dir", type=Path, default=ROOT / "Build/Exports")
    parser.add_argument("--without-key", action="store_true", help="仅包含配件证书")
    args = parser.parse_args()
    if sys.platform not in ("win32", "linux") or not ARCH or (WINDOWS and ARCH != "x64"):
        parser.error("请在 Windows x64 或 Linux 本机打包，macOS 使用 ./package.sh --mac-only")
    creator = binarycreator() if args.format != "deploy" else None
    identity = []
    if os.getenv("EVERYWHERE_BUNDLE_MFI_IDENTITY") != "0":
        identity = ["certificate.p7b"] if args.without_key else IDENTITY_FILES
    for name in identity:
        source = ROOT / "asset/mfi" / name
        if not source.is_file() or not source.stat().st_size:
            parser.error(f"缺少或为空：asset/mfi/{name}")
    with tempfile.TemporaryDirectory(prefix="Everywhere-") as directory:
        work = Path(directory).resolve()
        stage = work / "Everywhere"
        deploy(work, stage)
        export_packages(stage, identity, args.format, args.output_dir, creator)


if __name__ == "__main__":
    main()
