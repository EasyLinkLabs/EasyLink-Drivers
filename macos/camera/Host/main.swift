import AppKit
import SystemExtensions

// A signed lab host can exercise the system approval flow and feed a
// synthetic moving bar. It never opens the physical camera or the microphone.
final class Host: NSObject, NSApplicationDelegate, OSSystemExtensionRequestDelegate {
    private let extensionID = "io.easylinklabs.easylink.CameraHost.Camera"
    private let status = NSTextField(wrappingLabelWithString: "启用摄像头需要在系统设置里批准扩展。")
    private var window: NSWindow!
    private var requestInProgress: OSSystemExtensionRequest?
    private var writer: OpaquePointer?
    private var timer: Timer?
    private var pixels = [UInt8](repeating: 0, count: Int(ELHeight) * Int(ELRow))
    private var column = 0

    func applicationDidFinishLaunching(_ notification: Notification) {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 480, height: 258),
                          styleMask: [.titled, .closable, .miniaturizable],
                          backing: .buffered, defer: false)
        window.title = "EasyLink Camera · 开发验证"
        let activate = NSButton(title: "启用扩展", target: self, action: #selector(enable))
        let deactivate = NSButton(title: "停用扩展", target: self, action: #selector(disable))
        let start = NSButton(title: "发送测试画面", target: self, action: #selector(startDemo))
        let stop = NSButton(title: "停止发送", target: self, action: #selector(stopDemo))
        if Bundle.main.object(forInfoDictionaryKey: "EasyLinkTeamID") as? String == "UNSIGNED" {
            for button in [activate, deactivate, start, stop] { button.isEnabled = false }
            status.stringValue = "未签名的编译验证包，无法安装或运行摄像头。"
        }
        let title = NSTextField(labelWithString: "EasyLink Camera")
        title.font = .boldSystemFont(ofSize: 21)
        let help = NSTextField(labelWithString: "测试图会对所有获准读取该摄像头的应用可见。")
        status.preferredMaxLayoutWidth = 416
        let stack = NSStackView(views: [
            title, NSStackView(views: [activate, deactivate]), help,
            NSStackView(views: [start, stop]), status,
        ])
        stack.orientation = .vertical
        stack.alignment = .leading
        stack.spacing = 13
        stack.frame = NSRect(x: 28, y: 22, width: 424, height: 214)
        window.contentView?.addSubview(stack)
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationWillTerminate(_ notification: Notification) { stopDemo() }

    @objc private func enable() {
        submit(.activationRequest(forExtensionWithIdentifier: extensionID, queue: .main))
    }

    @objc private func disable() {
        stopDemo()
        submit(.deactivationRequest(forExtensionWithIdentifier: extensionID, queue: .main))
    }

    private func submit(_ request: OSSystemExtensionRequest) {
        guard requestInProgress == nil else { return }
        requestInProgress = request
        request.delegate = self
        status.stringValue = "正在等待系统处理…"
        OSSystemExtensionManager.shared.submitRequest(request)
    }

    func requestNeedsUserApproval(_ request: OSSystemExtensionRequest) {
        status.stringValue = "请前往系统设置，核对 EasyLink Camera 的签名和开发者后批准。"
    }

    func request(_ request: OSSystemExtensionRequest,
                 actionForReplacingExtension old: OSSystemExtensionProperties,
                 withExtension new: OSSystemExtensionProperties)
        -> OSSystemExtensionRequest.ReplacementAction {
        // Signed builds use increasing integer bundle versions.
        guard let previous = UInt64(old.bundleVersion), let next = UInt64(new.bundleVersion),
              next > previous else { return .cancel }
        return .replace
    }

    func request(_ request: OSSystemExtensionRequest,
                 didFinishWithResult result: OSSystemExtensionRequest.Result) {
        requestInProgress = nil
        status.stringValue = result == .completed ? "系统请求已完成。" : "请按系统提示重启电脑。"
    }

    func request(_ request: OSSystemExtensionRequest, didFailWithError error: Error) {
        requestInProgress = nil
        status.stringValue = "请求失败。\(error.localizedDescription)"
    }

    @objc private func startDemo() {
        guard requestInProgress == nil, writer == nil else { return }
        guard let handle = ELCameraOpen(true) else {
            status.stringValue = "无法连接到输入流。请确认扩展已经批准、签名正确且没有其他发送端。"
            return
        }
        writer = handle
        status.stringValue = "正在发送测试图。在视频软件里选择 EasyLink Camera 查看。"
        timer = Timer.scheduledTimer(timeInterval: 1.0 / 30, target: self,
                                     selector: #selector(draw), userInfo: nil, repeats: true)
    }

    @objc private func draw() {
        guard let writer else { return }
        let row = Int(ELRow)
        pixels.withUnsafeMutableBytes { (data: UnsafeMutableRawBufferPointer) in
            guard let base = data.baseAddress else { return }
            memset(base, 0, data.count)
            for y in 0..<Int(ELHeight) {
                memset(base.advanced(by: y * row + column * 4), 255, 32 * 4)
            }
            _ = ELCameraPush(writer, base.assumingMemoryBound(to: UInt8.self), row, data.count)
        }
        column = (column + 8) % (Int(ELWidth) - 32)
    }

    @objc private func stopDemo() {
        timer?.invalidate()
        timer = nil
        if let writer { ELCameraClose(writer) }
        writer = nil
        status.stringValue = "已停止测试图。"
    }
}

let application = NSApplication.shared
let host = Host()
application.delegate = host
application.setActivationPolicy(.regular)
application.run()
