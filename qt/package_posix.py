"""为 POSIX 桌面源码运行准备辅助程序。"""
import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'qt'
IAP2 = ROOT / 'swift/Host/IAP2Client'
MAC = sys.platform == 'darwin'
SYSTEM = 'macOS' if MAC else 'Linux'


def run(*args, **kwargs):
    return subprocess.run(list(map(str,args)),check=True,**kwargs)


def wrapper(path, invocation):
    path.write_text('#!/bin/sh\nexec '+invocation+' "$@"\n')
    path.chmod(0o755)


def helpers(dest, scratch, python):
    dest.mkdir(parents=True,exist_ok=True)
    if MAC:
        plist=IAP2/'BridgeInfo.plist'
        run('xcrun','clang','-mmacosx-version-min=14.0','-O2','-fobjc-arc','-framework','Foundation','-framework','IOBluetooth',
            '-Xlinker','-sectcreate','-Xlinker','__TEXT','-Xlinker','__info_plist','-Xlinker',plist,
            IAP2/'native/bluetooth_bridge.m','-o',dest/'rfcomm')
        opts=['--package-path',ROOT/'swift','--scratch-path',scratch/'swift','--cache-path',scratch/'cache',
              '--disable-sandbox','-c','release']
        # Select the original SwiftPM engine when the installed toolchain offers both.
        help_text=run('xcrun','swift','build','--help',capture_output=True,text=True).stdout
        if '--build-system' in help_text and 'native ' in help_text: opts+=['--build-system','native']
        run('xcrun','swift','build',*opts,'--product','QtBluetoothBridge','-Xlinker','-sectcreate',
            '-Xlinker','__TEXT','-Xlinker','__info_plist','-Xlinker',plist)
        products=run('xcrun','swift','build',*opts,'--show-bin-path',capture_output=True,text=True).stdout.strip()
        shutil.copy2(Path(products)/'QtBluetoothBridge',dest/'QtBluetoothBridge')
        run(dest/'QtBluetoothBridge','--self-test')
    exe = shlex.quote(str(python))
    for binary,script in [('EverywhereWorker','worker.py')]+([] if MAC else [('rfcomm','linux_rfcomm.py'),('EverywhereGatt','linux_gatt.py')]):
        wrapper(dest/binary,exe+' '+shlex.quote(str(SRC/script)))


def main():
    """只生成开发环境所需的蓝牙桥，不产生 Qt 分发包。"""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--platform', choices=['macOS', 'Linux'], required=True)
    parser.add_argument('--prepared-python', type=Path, default=Path(sys.executable))
    parser.add_argument('--helper-dir', type=Path, default=ROOT/'Build/QtHelpers'/SYSTEM)
    parser.add_argument('--helpers-only', action='store_true', required=True)
    args = parser.parse_args()
    if sys.platform not in ('darwin', 'linux') or args.platform != SYSTEM:
        parser.error('请在目标操作系统本机运行')
    python = args.prepared_python.absolute()
    run(python, '-c', 'import sys, ssl; assert sys.version_info[:2] == (3, 13) and ssl.HAS_PSK')
    with tempfile.TemporaryDirectory(prefix='everywhere-helpers-') as directory:
        helpers(args.helper_dir, Path(directory), python)


if __name__ == '__main__':
    main()
