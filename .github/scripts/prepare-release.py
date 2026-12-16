"""从本次构建的代码提取版本和发布说明，给七个发布文件命名，输出对应 Git 标签。"""

from pathlib import Path
import plistlib
import re
import runpy
import shutil
import sys
import zipfile


def apple_versions(version: str) -> dict[str, str]:
    """校验 Apple 工程的所有配置，返回 Mac ZIP 内必须匹配的版本字段。"""
    with Path("swift/Host/MacApp/Info.plist").open("rb") as source:
        info = plistlib.load(source)
    build = info["CFBundleVersion"]
    if not re.fullmatch(r"\d+\.\d+\.\d+", version) or version != info["CFBundleShortVersionString"]:
        raise ValueError(f"Inconsistent package versions: Qt {version}, Swift {info['CFBundleShortVersionString']}")
    for name in ("Mobile", "LocationProbe"):
        project = Path(f"swift/Apps/{name}/{name}.xcodeproj/project.pbxproj").read_text(encoding="utf-8")
        for key, value in (("MARKETING_VERSION", version), ("CURRENT_PROJECT_VERSION", build)):
            values = re.findall(rf"^\s*{key}\s*=\s*([^;]+);", project, re.M)
            if len(values) != 2 or set(values) != {value}:
                raise ValueError(f"{name} {key}: expected {value} in Debug and Release, got {values}")
    return {"CFBundleShortVersionString": version, "CFBundleVersion": build}


def prepare(packages: Path, output: Path) -> str:
    """检查 Swift、Qt 版本、CHANGELOG 条目及七个产物；任何缺失或歧义都阻止发布。"""
    version = runpy.run_path("qt/app_version.py")["VERSION"]
    expected = apple_versions(version)

    changelog = Path("CHANGELOG").read_text(encoding="utf-8")
    headings = list(re.finditer(r"^虚拟定位 App (\d+\.\d+\.\d+)\b[^\r\n]*$", changelog, re.M))
    sections = [
        changelog[heading.end():headings[i + 1].start() if i + 1 < len(headings) else len(changelog)].strip()
        for i, heading in enumerate(headings) if heading[1] == version
    ]
    if len(sections) != 1 or not sections[0]:
        raise ValueError(f"Expected one non-empty CHANGELOG section for {version}")

    # 同一版本的 CI 产物目录、源文件名和公开附件名。
    archives = [
        ("package-mac-x64", "Everywhere-macOS.zip", "mac-x64.zip"),
        ("package-mac-arm64", "Everywhere-macOS.zip", "mac-arm64.zip"),
        ("qt", f"Everywhere-{version}-linux-x64-deploy.tar.gz", "linux-x64-deploy.tar.gz"),
        ("qt", f"Everywhere-{version}-linux-x64-ifw.run", "linux-x64-ifw.run"),
        ("qt", f"Everywhere-{version}-windows-x64-deploy.zip", "windows-x64-deploy.zip"),
        ("qt", f"Everywhere-{version}-windows-x64-ifw.exe", "windows-x64-ifw.exe"),
        ("package-apk", f"Everywhere-{version}-arm64-release.apk", "android-arm64.apk"),
    ]
    verified = []
    for artifact, pattern, suffix in archives:
        directory = packages / artifact
        matches = list(directory.rglob(pattern))
        if len(matches) != 1 or not matches[0].is_file() or not matches[0].stat().st_size:
            raise ValueError(f"Expected one non-empty {pattern} in {directory}")
        if artifact.startswith("package-mac-"):
            with zipfile.ZipFile(matches[0]) as archive:
                info = plistlib.loads(archive.read("Everywhere.app/Contents/Info.plist"))
            if any(info.get(key) != value for key, value in expected.items()):
                raise ValueError(f"Incorrect app version in {artifact}")
        verified.append((matches[0], output / f"Everywhere-{version}-{suffix}"))
    for source, target in verified:
        shutil.move(source, target)
    (output / "notes.md").write_text(sections[0] + "\n", encoding="utf-8")
    return f"v{version}"


if __name__ == "__main__":
    print(prepare(Path(sys.argv[1]), Path(sys.argv[2])))
