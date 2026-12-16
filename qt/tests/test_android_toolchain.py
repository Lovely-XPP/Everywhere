"""验证 Qt 构建选择已安装的稳定 SDK，不依赖旧版 avdmanager。"""
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from qt.android_toolchain import select, verify_build_tools


class AndroidTargets(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.sdk = Path(temp.name)
        tools = self.sdk / "cmdline-tools/latest/bin"
        tools.mkdir(parents=True)
        for name in ("avdmanager", "sdkmanager"):
            (tools / name).touch(mode=0o755)
        for name in ("android-35", "android-36", "android-37.0"):
            platform = self.sdk / "platforms" / name
            platform.mkdir(parents=True)
            (platform / "android.jar").touch()
        env = patch.dict(os.environ, {"EVERYWHERE_ANDROID_API": ""})
        env.start()
        self.addCleanup(env.stop)

    def test_qt_deployment_build_tools(self):
        settings = self.sdk / "android-EverywhereQt-deployment-settings.json"
        with self.assertRaisesRegex(SystemExit, "部署配置"):
            verify_build_tools(settings, "36.0.0")
        for content in ('{}', '{"sdkBuildToolsRevision": ""}', '{"sdkBuildToolsRevision": "35.0.0"}'):
            with self.subTest(content=content):
                settings.write_text(content)
                with self.assertRaisesRegex(SystemExit, "sdkBuildToolsRevision"):
                    verify_build_tools(settings, "36.0.0")
        settings.write_text('{"sdkBuildToolsRevision": "36.0.0"}')
        verify_build_tools(settings, "36.0.0")

    def test_qt_sdk_selection(self):
        api, platform, _, _, missing = select(self.sdk)
        self.assertEqual((api, platform.name), ("37", "android-37.0"))
        self.assertFalse(any(name.startswith("platforms;") for name in missing))
        with patch.dict(os.environ, {"EVERYWHERE_ANDROID_API": "36"}):
            self.assertEqual(select(self.sdk)[0], "36")
        (platform / "source.properties").write_text("AndroidVersion.CodeName=Preview")
        self.assertEqual(select(self.sdk)[0], "36")
        with patch.dict(os.environ, {"EVERYWHERE_ANDROID_API": "38"}):
            self.assertIn("platforms;android-38", select(self.sdk)[-1])
