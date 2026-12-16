"""C++ 控制台的本地 JSON 行接口。只导入设备后端，不加载 PySide6 或启动第二个界面。"""
import asyncio
import hashlib
import json
from pathlib import Path
import sys
import time
from uuid import uuid4

from bluetooth_host import Bluetooth
from core import device_key, point
from remote import Remote
from software import Software

if sys.platform == "darwin":
    from mac_bluetooth import MacBluetooth as Peripheral
else:
    from peripheral import Peripheral

if not getattr(sys, "frozen", False):
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "swift/Host/ModernBackend"))


def publish(**fields):
    """仅向父进程管道发回 UTF-8 回执，第三方库的标准输出不混入协议。"""
    sys.__stdout__.buffer.write(json.dumps(fields, ensure_ascii=False, allow_nan=False).encode() + b"\n")
    sys.__stdout__.buffer.flush()


class Devices:
    """复用同一套 Software 与 Remote 的锁和会话。蓝牙新连接分配独立令牌。"""

    def __init__(self):
        self.soft = Software()
        self.remote = Remote(self.soft, self.notice)
        self.bt = Bluetooth(self.bluetooth_notice, changed=self.changed)
        self.beacon = Peripheral(self.bt.bundle)
        self.reverse = Peripheral(self.bt.bundle)
        self.target = self.token = ""
        self.previous = None
        self.interrupted = {}
        self.receipts = {}

    @staticmethod
    def notice(message):
        publish(notice=message)

    def bluetooth_notice(self, message):
        self.notice(message)
        if self.beacon.proc and self.beacon.proc.returncode is None:
            async def notify():
                try:
                    await self.beacon.update(self.target, self.bt.authenticated, message)
                except (OSError, ConnectionError):
                    pass
            asyncio.create_task(notify())

    def state(self):
        """快照不含凭证。弹窗确认后用 revision 检查手机遥控和断线造成的变更。"""
        return dict(interrupted=list(self.interrupted.values()),
                    sessions={key: dict(device=s.serial, active=s.active, unknown=s.unknown, revision=s.revision)
                              for key, s in self.soft.devices.items()},
                    classic=self.bt.classic_id, central=self.bt.ble_id,
                    ready=self.bt.ready, hasTarget=self.bt.has_target,
                    link=f"{self.token}/{self.bt.generation}",
                    reverse=self.reverse.proc is not None and self.reverse.proc.returncode is None,
                    network=self.remote.server is not None, usb=self.remote.usb is not None)

    def changed(self):
        state = self.state()
        if state != self.previous:
            self.previous = state
            publish(state=state)

    async def observe(self):
        """后台隧道和遥控也能改变状态；仅在变化时推送。"""
        while True:
            await asyncio.sleep(0.4)
            self.changed()

    async def shutdown(self, all_modes):
        if all_modes:
            await self.remote.stop()
        await self.bt.stop()
        await self.reverse.stop()
        await self.beacon.stop()
        if all_modes:
            for session in list(self.soft.devices.values()):
                if session.active or session.unknown:
                    await session.execute(None)
            if self.interrupted:
                raise ConnectionError("上次会话结果未知，请重连原设备并恢复定位")

    async def dispatch(self, request):
        """重复的设点和清除只返回原回执。保存请求摘要，不保存接收码或原坐标。"""
        request_id = request["id"]
        mutation = request.get("op") in ("apply", "clear")
        if mutation:
            raw = json.dumps(request, sort_keys=True, separators=(",", ":")).encode()
            fingerprint = hashlib.sha256(raw).digest()
            previous = self.receipts.get(request_id)
            if previous:
                if fingerprint != previous[0]:
                    return dict(error="请求 ID 已被使用")
                return previous[1]
        try:
            reply = dict(result=await self.run(request))
        except Exception as exc:
            reply = dict(error=str(exc) or type(exc).__name__)
        if mutation:
            self.receipts[request_id] = (fingerprint, reply)
            if len(self.receipts) > 1024:
                del self.receipts[next(iter(self.receipts))]
        return reply

    async def run(self, r):
        op, mode, dev = r["op"], r.get("mode"), r.get("device")
        for serial in r.get("interrupted", []):
            self.interrupted[device_key(serial)] = serial
        if op == "scan":
            if mode == "software":
                rows, message = await self.soft.scan()
                for key in self.interrupted.keys() & self.soft.visible.keys():
                    session = self.soft.get(self.interrupted.pop(key))
                    session.active = session.unknown = True
                    message = "上次会话结果未知，请先恢复原始定位。"
            elif mode == "reverse":
                peers = await self.reverse.peers()
                rows = [dict(id=k, name="手机 · " + bytes.fromhex(k).decode(errors="replace")[-26:]) for k in peers]
                message = "在手机选择「手机扫描 Mac」后刷新"
            else:
                rows, message = await self.bt.scan(mode), ""
            return dict(rows=rows, message=message)
        if op == "address":
            return await self.soft.use_address(r["address"])
        if op == "prepare":
            await self.soft.prepare(dev)
        elif op == "connect":
            self.token = str(uuid4())
            if mode == "reverse":
                await self.reverse.start()
            elif mode == "central":
                await self.bt.connect_ble(dev)
            elif mode == "classic":
                self.target = r["target"]
                await self.bt.connect_accessory(dev, r["provider"])
                try:
                    await self.beacon.start(status=True)
                except Exception as exc:
                    self.notice("手机状态广播不可用 · " + str(exc))
            else:
                raise ValueError("未知蓝牙模式")
        elif op in ("apply", "clear"):
            deadline = r["expires"] / 1000
            if not 0 <= deadline - time.time() <= 180:
                raise ValueError("请求已过期，请重新确认")
            coords = point(*r["coords"]) if op == "apply" else None
            if mode == "software":
                session = self.soft.get(dev)
                if not r["revision"] or device_key(session.serial) != device_key(dev):
                    raise ValueError("设备会话已变化，请刷新")
                await session.execute(coords, r["transport"], revision=r["revision"], deadline=deadline)
            elif r["revision"] != self.state()["link"]:
                raise ValueError("连接已变化，请重新确认选点")
            elif mode == "classic":
                if coords is None:
                    await self.bt.restore_accessory(dev, self.bt.proc, self.bt.generation)
                    await self.beacon.stop()
                else:
                    await self.bt.update_point(dev, coords, r["jitter"], self.bt.proc,
                                               self.bt.generation, radius=r["radius"])
            elif mode == "reverse":
                await self.reverse.marker(dev, r["code"], coords, self.reverse.proc)
            elif mode == "central":
                await self.bt.marker(dev, r["code"], coords, self.bt.ble)
            else:
                raise ValueError("未知连接方式")
        elif op == "network":
            await self.remote.start_network(r["port"], r["bonjour"])
        elif op == "usb":
            await self.remote.start_usb(dev)
        elif op == "stop":
            await self.remote.stop()
        elif op == "revoke":
            await self.remote.revoke()
        elif op == "reveal":
            if self.remote.server or self.remote.usb:
                return self.remote.key
        elif op in ("disconnect", "leave"):
            await self.shutdown(op == "leave")
        else:
            raise ValueError("未知指令")


async def serve():
    """顺序读命令，异步监听链路。父进程关闭管道时尝试结束所有活动会话。"""
    sys.stdout = sys.stderr
    host = Devices()
    observer = asyncio.create_task(host.observe())
    try:
        while line := await asyncio.to_thread(sys.stdin.buffer.readline):
            request = json.loads(line)
            reply = await host.dispatch(request)
            publish(id=request["id"], state=host.state(), **reply)
    finally:
        observer.cancel()
        await host.shutdown(True)


if __name__ == "__main__":
    asyncio.run(serve())
