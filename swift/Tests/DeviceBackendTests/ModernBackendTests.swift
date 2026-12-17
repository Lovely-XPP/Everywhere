import DeviceBackend
import Foundation
import HostSession
import ScenarioKit
import XCTest

/// 在临时目录用短小的协议替身检查现代后端，无需连接 Apple 设备。
final class ModernBackendTests: XCTestCase {
    private let deviceID = "00008030-0011223344556677"

    /// 执行同一实例的连续命令，检验就绪、请求关联和正常回执。
    func testSetAndClearWithMatchingReceipts() async throws {
        let script = fixture()
        try await withBackend(script: script) { backend in
            try await backend.set(try GeoPoint(latitude: 20, longitude: -45), deviceID: deviceID)
            try await backend.clear(deviceID: deviceID)
        }
    }

    /// 子进程报告另一个目标设备时，必须在本次定位请求发出之前失败。
    func testMismatchedReadyDeviceRejectsRequest() async throws {
        let script = fixture(device: "other-device")
        try await withBackend(script: script) { backend in
            do {
                try await backend.clear(deviceID: deviceID)
                XCTFail("无权把其他目标设备的就绪消息当作成功。")
            } catch {
                // 该 API 抛错即可证明错误设备没有提供成功的清除回执。
            }
        }
    }

    /// 目标设备相同，仍不能接受属于其他请求的回执；保留未知状态以便主动清除。
    func testUnrelatedReceiptDoesNotAcceptLocation() async throws {
        let script = fixture(mismatch: true)
        try await withBackend(script: script) { backend in
            let session = DeviceSession(deviceID: deviceID, backend: backend)
            do {
                try await session.apply(try GeoPoint(latitude: 5, longitude: 6))
                XCTFail("收到了与本次请求无关的回执。")
            } catch {
                let status = await session.status
                XCTAssertEqual(status, .unknown)
            }
        }
    }

    /// 使用系统 plutil 解码一行请求，仅发送当前用例指定的就绪事件和回执。
    private func fixture(device: String? = nil, mismatch: Bool = false) -> String {
        let reported = device ?? deviceID
        return #"""
        #!/bin/sh
        set -eu
        [ "$1" = "--udid" ] && [ "$2" = "\#(deviceID)" ] && [ "$4" = "USB" ]
        echo '{"event":"ready","deviceID":"\#(reported)","productVersion":"17.4"}'
        while IFS= read -r line; do
            field() { printf '%s' "$line" | /usr/bin/plutil -extract "$1" raw -o - -; }
            id=$(field requestID)
            command=$(field command)
            [ "$(field expires)" -gt 0 ]
            if [ "$command" = set ] && [ "\#(mismatch)" = false ]; then
                [ "$(field latitude)" = 20 ] && [ "$(field longitude)" = -45 ]
            fi
            if [ "\#(mismatch)" = true ]; then id=different-request; fi
            printf '{"event":"receipt","deviceID":"\#(reported)","requestID":"%s","command":"%s","status":"sent"}\n' "$id" "$command"
        done
        """#
    }

    /// 创建可执行的临时协议替身，测试结束后移除。
    private func withBackend(
        script: String,
        perform: (ModernLocationBackend) async throws -> Void
    ) async throws {
        let file = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try script.write(to: file, atomically: true, encoding: .utf8)
        defer { try? FileManager.default.removeItem(at: file) }
        try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: file.path)
        try await perform(ModernLocationBackend(executable: file, transport: .usb))
    }
}
