"""离屏测试只替换设备驱动，使用正式 JSONL 接口、会话锁和请求校验。"""
import asyncio
import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import device_service


class Output:
    """记录模拟命令，错选同名设备时直接让用例失败。"""

    async def set(self, lat, lon):
        device_service.publish(notice=f"set {lat} {lon}")

    async def clear(self):
        device_service.publish(notice="clear")


class Provider:
    @staticmethod
    async def list_devices():
        return [SimpleNamespace(serial=key, connection_type="USB") for key in ("TEST-A", "TEST-B")]

    @staticmethod
    async def nearby():
        return dict(devices=[dict(id=key, name="Phone", network=key == "TEST-A") for key in ("TEST-A", "TEST-B")])

    @staticmethod
    async def session(args, consumer):
        assert args.udid == "TEST-B"
        await consumer(None, Output())


async def scan(self, mode):
    return [dict(id="AA:01", name="Phone"), dict(id="AA:02", name="Phone")]


device_service.Software.provider = lambda _: Provider()
device_service.Bluetooth.scan = scan
asyncio.run(device_service.serve())
