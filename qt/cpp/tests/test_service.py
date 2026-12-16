"""离线模拟本地管道重发和过期，不打开设备或网络连接。"""
from pathlib import Path
import sys
import time
import unittest
from unittest.mock import AsyncMock

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from device_service import Devices


class ServiceTest(unittest.IsolatedAsyncioTestCase):
    async def test_retry(self):
        host = Devices()
        host.bt.marker = AsyncMock()
        request = dict(id="one", device="target", mode="central", revision=host.state()["link"],
                       expires=int((time.time() + 10) * 1000), op="apply", code="123456", coords=[0, 0])
        self.assertEqual(await host.dispatch(request), dict(result=None))
        self.assertEqual(await host.dispatch(request), dict(result=None))
        self.assertIn("error", await host.dispatch(dict(request, op="clear")))
        self.assertIn("error", await host.dispatch(dict(request, id="two", expires=0)))
        self.assertIn("error", await host.dispatch(dict(request, id="three", revision="old")))
        host.bt.marker.assert_awaited_once()

    async def test_uncertain(self):
        host = Devices()
        host.bt.marker = AsyncMock(side_effect=TimeoutError("结果未知"))
        request = dict(id="one", device="target", mode="central", revision=host.state()["link"],
                       expires=int((time.time() + 10) * 1000), op="clear", code="123456")
        for _ in range(2):
            self.assertEqual(await host.dispatch(request), dict(error="结果未知"))
        host.bt.marker.assert_awaited_once()


if __name__ == "__main__":
    unittest.main()
