"""桌面发布包的设备进程入口。各进程共用一份运行库，按可执行文件名选择职责。"""
import asyncio
import multiprocessing
from pathlib import Path
import sys


def check_runtime():
    """离线检查动态导入、加密环境、定位协议及随包辅助程序。"""
    from importlib.metadata import version
    from inspect import signature
    import portable_location
    from host_platform import check_bundled_helpers
    from remote import tls_context
    if sys.platform == "win32":
        import bleak.backends.winrt.client
        import bleak.backends.winrt.scanner
        from keyring.backends.Windows import WinVaultKeyring
        if not WinVaultKeyring.viable:
            raise RuntimeError("Windows 凭据服务不可用")
    else:
        import bleak.backends.bluezdbus.client
        import keyring.backends.SecretService
    tls_context("0" * 32, True)
    if (version("pymobiledevice3") != portable_location.BACKEND_VERSION
            or "consumer" not in signature(portable_location.session).parameters):
        raise RuntimeError("定位后端接口或版本不匹配")
    check_bundled_helpers("--verify-bundle" in sys.argv)


def main():
    """保持旧蓝牙桥的参数和标准流协议，默认入口只接受本地 JSON 行。"""
    name = Path(sys.executable).stem
    if name == "EverywhereWorker":
        import worker
        worker.main()
    elif name == "rfcomm":
        import linux_rfcomm
        sys.exit(linux_rfcomm.main(sys.argv[1:]))
    elif name == "EverywhereGatt":
        import linux_gatt
        asyncio.run(linux_gatt.main(sys.argv[1:]))
    elif sys.argv[1:2] == ["--self-test"]:
        check_runtime()
    else:
        from device_service import serve
        asyncio.run(serve())


if __name__ == "__main__":
    multiprocessing.freeze_support()
    main()
