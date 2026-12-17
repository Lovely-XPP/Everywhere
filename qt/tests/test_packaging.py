"""用临时文件验证两种分发格式和发布清单。无需 Qt SDK、真实身份或发布权限。"""
from pathlib import Path
import os
import plistlib
import runpy
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
from xml.etree import ElementTree
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "qt"))
import package_desktop as package


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.output = self.work / "out"
        self.output.mkdir()

    def test_deploy_and_ifw_use_same_directory(self):
        self.check_package_layout()

    @unittest.skipIf(package.WINDOWS, "Windows 已在本机布局测试中覆盖")
    def test_windows_layout_on_other_hosts(self):
        """在非 Windows 主机核对 ZIP 和 IFW 组件布局，不运行 Windows 二进制。"""
        with patch.multiple(package, WINDOWS=True, APP="EverywhereQt.exe",
                            PRODUCT=f"Everywhere-{package.VERSION}-windows-x64"):
            self.check_package_layout()

    def check_package_layout(self):
        stage = self.work / "Everywhere"
        (stage / "bin").mkdir(parents=True)
        app = stage / "bin" / package.APP
        app.write_bytes(b"fixture")
        app.chmod(0o755)
        package.resources(stage, [])
        with tarfile.open(stage / "licenses/accessory_location/source.tar.gz") as source:
            self.assertIn("qt/cpp/symbols.inc", source.getnames())
            self.assertIn("qt/cpp/backend/service.cpp", source.getnames())
            self.assertIn("qt/cpp/tests/service_test.cpp", source.getnames())
            self.assertFalse(any(n.endswith((".py", ".pyc")) for n in source.getnames()))
            self.assertFalse(any(n.endswith((".p12", ".pk8", ".p7b")) for n in source.getnames()))
        name = app.relative_to(self.work).as_posix()
        portable = package.portable(stage, self.output)
        if package.WINDOWS:
            self.assertEqual(portable.name, f"Everywhere-{package.VERSION}-windows-x64-deploy.zip")
            with zipfile.ZipFile(portable) as archive:
                self.assertEqual(archive.read(name), b"fixture")
            with patch.object(package, "smoke_test") as check:
                package.verify_package(portable, self.work, [])
            unpacked = self.work / "unpacked/Everywhere"
            check.assert_called_once_with(unpacked, [], self.work)
            self.assertEqual((unpacked / "bin/EverywhereQt.exe").read_bytes(), b"fixture")
        else:
            with tarfile.open(portable) as archive:
                self.assertTrue(archive.getmember(name).mode & 0o100)
                self.assertEqual(archive.extractfile(name).read(), b"fixture")

        def creator(*args, **kwargs):
            self.assertEqual(args[1], "--offline-only")
            args[-1].write_bytes(b"installer")

        with patch.object(package, "run", side_effect=creator):
            installer = package.installer(stage, self.output, "binarycreator")
        if package.WINDOWS:
            self.assertEqual(installer.name, f"Everywhere-{package.VERSION}-windows-x64-ifw.exe")
        self.assertNotEqual(portable, installer)
        self.assertTrue(portable.is_file() and installer.is_file())
        component = self.work / "packages/com.virtuallocation.everywhere"
        self.assertEqual((component / "data/bin" / package.APP).read_bytes(), b"fixture")
        self.assertEqual(ElementTree.parse(component / "meta/package.xml").findtext("Version"), package.VERSION)
        config = ElementTree.parse(self.work / "config.xml")
        self.assertEqual(config.findtext("RunProgram"), "@TargetDir@/bin/" + package.APP)

    def test_runtime_excludes_scripts_and_interpreters(self):
        """解释器、脚本或缓存存在时，在任何成品程序启动前拒绝发布。"""
        for name in ("python313.dll", "libpython3.13.so", "main.py", "worker.PYC", "PySide6", "__pycache__"):
            with self.subTest(path=name), patch.object(package.subprocess, "check_output") as launch:
                path = self.work / name
                path.touch()
                with self.assertRaisesRegex(RuntimeError, "脚本或解释器"):
                    package.smoke_test(self.work, [], self.work)
                launch.assert_not_called()
                path.unlink()

    def test_deployed_version_mismatch_stops_before_backend(self):
        with patch.object(package.subprocess, "check_output", return_value="0.0.0\n"), \
                patch.object(package, "run") as launch:
            with self.assertRaisesRegex(RuntimeError, "版本"):
                package.smoke_test(self.work, [], self.work)
        launch.assert_not_called()

    def test_bundle_identity_after_unpacking(self):
        """只使用测试字节，覆盖完整身份、证书模式、错误身份、漏装和意外夹带。"""
        inputs = self.work / "asset/mfi"
        inputs.mkdir(parents=True)
        for name in package.IDENTITY_FILES:
            (inputs / name).write_bytes(name.encode())
        stage = self.work / "Everywhere"
        with patch.object(package, "ROOT", self.work):
            package.resources(stage, package.IDENTITY_FILES)
            path = package.portable(stage, self.output)
            with patch.object(package, "smoke_test") as check:
                package.verify_package(path, self.work, package.IDENTITY_FILES)
            unpacked = check.call_args.args[0]
            package.check_identity(unpacked, package.IDENTITY_FILES)
            key = unpacked / "bin/backend/asset/mfi/identity.pk8"
            with self.assertRaisesRegex(RuntimeError, "意外包含"):
                package.check_identity(unpacked, ["certificate.p7b"])
            key.write_bytes(b"wrong identity")
            with self.assertRaisesRegex(RuntimeError, "不一致"):
                package.check_identity(unpacked, package.IDENTITY_FILES)
            key.unlink()
            with self.assertRaisesRegex(RuntimeError, "identity.pk8"):
                package.check_identity(unpacked, package.IDENTITY_FILES)
            package.check_identity(unpacked, ["certificate.p7b"])

    def test_keyed_export_requires_verification_even_outside_ci(self):
        """含私钥的成品即使在本地也要验证，失败时保留上一次导出。"""
        stage = self.work / "Everywhere"
        stage.mkdir()
        path = self.output / (package.PRODUCT + ("-deploy.zip" if package.WINDOWS else "-deploy.tar.gz"))
        path.write_bytes(b"previous")
        with patch.dict(os.environ, GITHUB_ACTIONS="false", EVERYWHERE_VERIFY_PACKAGES="0"), \
                patch.object(package, "resources"), patch.object(package, "smoke_test"), \
                patch.object(package, "verify_package", side_effect=RuntimeError("identity.pk8")) as check:
            with self.assertRaisesRegex(RuntimeError, "identity.pk8"):
                package.export_packages(stage, package.IDENTITY_FILES, "deploy", self.output, None)
        check.assert_called_once()
        self.assertEqual(path.read_bytes(), b"previous")

    def test_release_requires_every_format(self):
        prepare = runpy.run_path(str(ROOT / ".github/scripts/prepare-release.py"))["prepare"]
        version = package.VERSION
        inputs = self.work / "packages"
        qt = inputs / "qt"
        qt.mkdir(parents=True)
        for arch in ("x64", "arm64"):
            folder = inputs / f"package-mac-{arch}"
            folder.mkdir()
            with zipfile.ZipFile(folder / "Everywhere-macOS.zip", "w") as mac:
                mac.write(ROOT / "swift/Host/MacApp/Info.plist", "Everywhere.app/Contents/Info.plist")
        (inputs / "package-apk").mkdir()
        (inputs / "package-apk" / f"Everywhere-{version}-arm64-release.apk").write_bytes(b"APK")
        for suffix in ("linux-x64-deploy.tar.gz", "linux-x64-ifw.run", "windows-x64-deploy.zip"):
            (qt / f"Everywhere-{version}-{suffix}").write_bytes(b"Release")
        with self.assertRaisesRegex(ValueError, "windows-x64-ifw"):
            prepare(inputs, self.output)
        self.assertFalse(list(self.output.iterdir()))
        (qt / f"Everywhere-{version}-windows-x64-ifw.exe").write_bytes(b"IFW")
        self.assertEqual(prepare(inputs, self.output), "v" + version)
        self.assertEqual(len(list(self.output.glob(f"Everywhere-{version}-*"))), 7)
        self.assertTrue((self.output / "notes.md").stat().st_size)

    def test_stale_mac_archive_rejected_before_moving_files(self):
        prepare = runpy.run_path(str(ROOT / ".github/scripts/prepare-release.py"))["prepare"]
        inputs = self.work / "packages"
        folder = inputs / "package-mac-x64"
        folder.mkdir(parents=True)
        archive = folder / "Everywhere-macOS.zip"
        with zipfile.ZipFile(archive, "w") as mac:
            mac.writestr("Everywhere.app/Contents/Info.plist", plistlib.dumps({
                "CFBundleShortVersionString": package.VERSION, "CFBundleVersion": "0"}))
        with self.assertRaisesRegex(ValueError, "Incorrect app version"):
            prepare(inputs, self.output)
        self.assertTrue(archive.is_file())
        self.assertFalse(list(self.output.iterdir()))


if __name__ == "__main__":
    unittest.main()
