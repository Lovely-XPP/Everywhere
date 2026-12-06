import SwiftUI

/// 两端共用的发送入口。点击时保存本次选点操作，取消或关闭提示时丢弃。
@MainActor
public struct LocationSendButton<Label: View>: View {
    private struct PendingSend {
        let execute: () -> Void
    }

    private let prepare: () -> (() -> Void)?
    private let recoveryAction: String
    private let deviceLocation: Bool
    private let label: Label
    @State private var pending: PendingSend?

    /// prepare 只捕获目标、会话和坐标；返回的操作仅在用户点击「我已知晓」后执行。
    public init(recoveryAction: String, deviceLocation: Bool = true, prepare: @escaping () -> (() -> Void)?, @ViewBuilder label: () -> Label) {
        self.recoveryAction = recoveryAction
        self.deviceLocation = deviceLocation
        self.prepare = prepare
        self.label = label()
    }

    public var body: some View {
        Button {
            guard pending == nil, let execute = prepare() else { return }
            pending = PendingSend(execute: execute)
        } label: { label }
        .alert("发送选点前请确认", isPresented: Binding(
            get: { pending != nil },
            set: { if !$0 { pending = nil } }
        ), presenting: pending) { request in
            Button("我已知晓") { request.execute() }
            Button("取消", role: .cancel) {}
        } message: { _ in
            Text(deviceLocation
                 ? "请确认已在目标手机的「设置 → 隐私与安全性 → 定位服务」关闭定位。发送后，请重新打开手机定位服务，查看新的位置。需要恢复时，点击「恢复原始定位」。"
                 : "确认后将向当前目标发送位置。需要清除时，点击「\(recoveryAction)」。")
        }
    }
}

/// Mac 控制台和移动遥控共用的操作指引。接收端会注明应在哪台设备上操作。
public struct LocationWorkflowGuide: View {
    private let recoveryAction: String
    private let deviceLocation: Bool
    private let controllerHint: String?
    @State private var expanded = true
    @Environment(\.accessibilityReduceTransparency) private var reduceTransparency

    /// recoveryAction 与当前模式的恢复按钮一致，controllerHint 供只读接收端说明执行位置。
    public init(recoveryAction: String, deviceLocation: Bool = true, controllerHint: String? = nil) {
        self.recoveryAction = recoveryAction
        self.deviceLocation = deviceLocation
        self.controllerHint = controllerHint
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Button { expanded.toggle() } label: {
                HStack {
                    Text("定位操作指引").font(.headline)
                    Spacer()
                    Image(systemName: expanded ? "chevron.up" : "chevron.down")
                        .font(.caption).foregroundStyle(.secondary)
                }.contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityValue(expanded ? "已展开" : "已收起")
            if expanded {
                if let controllerHint { Text(controllerHint).font(.caption).foregroundStyle(.secondary) }
                row("iphone", "第 1 步  选择 / 连接设备")
                row("location.slash", deviceLocation ? "第 2 步  关闭手机定位" : "第 2 步  无需关闭手机定位")
                row("map", "第 3 步  选择需要定位的地点")
                row("location.fill", deviceLocation ? "第 4 步  发送位置后，重新打开手机定位" : "第 4 步  发送位置")
                Divider()
                row("arrow.uturn.backward", (deviceLocation ? "恢复定位" : "清除位置") + "  ·  点击「" + recoveryAction + "」")
            }
        }
        .padding(12).frame(maxWidth: .infinity, alignment: .leading)
        .background {
            let shape = RoundedRectangle(cornerRadius: 14, style: .continuous)
            if reduceTransparency { shape.fill(.background) }
            else { shape.fill(.regularMaterial) }
        }
        .overlay { RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(.primary.opacity(0.14)) }
        .shadow(color: .black.opacity(0.12), radius: 5, y: 2)
    }

    private func row(_ icon: String, _ title: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Image(systemName: icon).frame(width: 19).foregroundStyle(.indigo).accessibilityHidden(true)
            Text(title)
        }.font(.callout)
    }
}
