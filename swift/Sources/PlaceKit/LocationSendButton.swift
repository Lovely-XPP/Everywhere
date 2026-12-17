import SwiftUI
#if SWIFT_PACKAGE
import ScenarioKit
#endif

/// 同一次点击产生的目标说明、WGS 84 坐标（度）与待执行操作，弹窗期间不跟随设备刷新而变化。
public struct LocationSendRequest {
    let summary: String
    let execute: () -> Void

    /// target 使用设备名称和可区分同名设备的标识。execute 仍须核对连接与会话版本。
    public init(target: String, point: GeoPoint, execute: @escaping () -> Void) {
        let coordinates = String(format: "%.7f, %.7f", locale: Locale(identifier: "en_US_POSIX"), point.latitude, point.longitude)
        summary = "目标设备：\(target)\n选点：\(coordinates)"
        self.execute = execute
    }
}

/// 两端共用的发送入口。点击时保存本次选点操作，取消或关闭提示时丢弃。
@MainActor
public struct LocationSendButton<Label: View>: View {
    private let prepare: () -> LocationSendRequest?
    private let recoveryAction: String
    private let deviceLocation: Bool
    private let label: Label
    @State private var pending: LocationSendRequest?

    /// prepare 只捕获目标、会话和坐标；返回的操作仅在用户点击「我已知晓」后执行。
    public init(recoveryAction: String, deviceLocation: Bool = true, prepare: @escaping () -> LocationSendRequest?, @ViewBuilder label: () -> Label) {
        self.recoveryAction = recoveryAction
        self.deviceLocation = deviceLocation
        self.prepare = prepare
        self.label = label()
    }

    public var body: some View {
        Button {
            guard pending == nil else { return }
            pending = prepare()
        } label: { label }
        .alert("发送选点前请确认", isPresented: Binding(
            get: { pending != nil },
            set: { if !$0 { pending = nil } }
        ), presenting: pending) { request in
            Button("我已知晓") { request.execute() }
            Button("取消", role: .cancel) {}
        } message: { request in
            let instructions = deviceLocation
                ? "请确认已在目标手机的「设置 → 隐私与安全性 → 定位服务」关闭定位。发送后，请重新打开手机定位服务，查看新的位置。需要恢复时，点击「\(recoveryAction)」。"
                : "本次只更新手机应用内的蓝牙位置标记。需要清除时，点击「\(recoveryAction)」。"
            Text(request.summary + "\n\n" + instructions)
        }
    }
}

/// Mac 控制台和移动遥控共用的操作指引。接收端会注明应在哪台设备上操作。
public struct LocationWorkflowGuide: View {
    private let recoveryAction: String
    private let deviceLocation: Bool
    private let controllerHint: String?
    private let compact: Bool
    @State private var expanded: Bool
    /// recoveryAction 与当前模式的恢复按钮一致，controllerHint 供只读接收端说明执行位置。
    /// compact 表示可用高度不足，进入紧凑布局时先收起步骤，仍允许用户手动展开。
    public init(recoveryAction: String, deviceLocation: Bool = true, controllerHint: String? = nil,
                compact: Bool = false) {
        self.recoveryAction = recoveryAction
        self.deviceLocation = deviceLocation
        self.controllerHint = controllerHint
        self.compact = compact
        _expanded = State(initialValue: !compact)
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Button { expanded.toggle() } label: {
                HStack(spacing: 9) {
                    Image(systemName: "map").foregroundStyle(MapPalette.accent).frame(width: 19)
                    Text("定位操作指引").font(.system(.headline, design: .rounded, weight: .semibold))
                    Spacer(minLength: 2)
                    Image(systemName: expanded ? "chevron.up" : "chevron.down")
                        .font(.caption.weight(.semibold)).foregroundStyle(.secondary)
                }
                .frame(minHeight: 30)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .accessibilityValue(expanded ? "已展开" : "已收起")
            if expanded {
                ViewThatFits(in: .vertical) {
                    steps.fixedSize(horizontal: false, vertical: true)
                    ScrollView { steps }
                }
            }
        }
        .padding(.horizontal, 16)
        .padding(.top, expanded ? 12 : 9)
        .padding(.bottom, expanded ? 16 : 9)
        .frame(maxWidth: .infinity, alignment: .leading)
        .mapGlass()
        .onChange(of: compact) { _, next in expanded = !next }
    }

    private var steps: some View {
        VStack(alignment: .leading, spacing: 10) {
            if let controllerHint { Text(controllerHint).font(.caption).foregroundStyle(.secondary) }
            step(1, "选择 / 连接设备")
            step(2, deviceLocation ? "关闭手机定位" : "无需关闭手机定位")
            step(3, "选择需要定位的地点")
            step(4, deviceLocation ? "发送位置后，重新打开手机定位" : "发送位置")
            Divider()
            HStack(spacing: 9) {
                Image(systemName: "arrow.counterclockwise").foregroundStyle(MapPalette.accent)
                    .frame(width: 22, height: 22).accessibilityHidden(true)
                Text((deviceLocation ? "恢复定位" : "清除位置") + " · 点击「" + recoveryAction + "」")
                    .font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    private func step(_ number: Int, _ title: String) -> some View {
        HStack(alignment: .top, spacing: 9) {
            Text("\(number)").font(.system(.callout, design: .rounded, weight: .bold))
                .foregroundStyle(MapPalette.accent)
                .frame(minWidth: 22, minHeight: 22)
                .background(MapPalette.accent.opacity(0.10), in: Circle())
            Text(title).font(.body.weight(.medium))
                .frame(minHeight: 22, alignment: .leading)
                .fixedSize(horizontal: false, vertical: true)
        }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel("第 \(number) 步  \(title)")
    }
}
