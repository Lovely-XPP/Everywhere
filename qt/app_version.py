"""桌面与 Android 的 CMake、应用和发布脚本共用此版本号。"""
from pathlib import Path

VERSION = Path(__file__).with_name("VERSION").read_text(encoding="ascii").strip()

if __name__ == "__main__":
    print(VERSION)
