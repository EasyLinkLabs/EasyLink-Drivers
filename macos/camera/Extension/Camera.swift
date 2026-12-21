import CoreMediaIO
import CoreVideo
import Foundation

private enum CameraError: Error { case notReady, unsupportedFormat, noWriter }

private func hostTime() -> CMTime {
    CMClockGetTime(CMClockGetHostTimeClock())
}

private func nanos(_ time: CMTime) -> UInt64 {
    guard time.isNumeric, time.epoch == 0 else { return 0 }
    let value = CMTimeConvertScale(time, timescale: 1_000_000_000, method: .roundTowardZero)
    return value.isNumeric && value.value > 0 ? UInt64(value.value) : 0
}

final class Camera: NSObject, CMIOExtensionProviderSource {
    static let frameDuration = CMTime(value: 1, timescale: 30)
    private let black: CVPixelBuffer
    let format: CMIOExtensionStreamFormat
    private let deviceID = UUID(uuidString: "7EE36360-C8A3-43E4-87DD-3278BD3314E3")!

    // CMIO's delegate calls, the output timer and the completion handler's
    // state transitions are all serialized on the provider's client queue.
    private(set) lazy var provider = CMIOExtensionProvider(source: self, clientQueue: .main)
    private let properties = DeviceProperties()
    private lazy var device = CMIOExtensionDevice(
        localizedName: "EasyLink Camera", deviceID: deviceID,
        legacyDeviceID: deviceID.uuidString, source: properties
    )
    private lazy var source = Endpoint(camera: self, output: true)
    private lazy var sink = Endpoint(camera: self, output: false)

    private var writer: CMIOExtensionClient?
    private var writing = false
    private var readers = 0
    private var timer: DispatchSourceTimer?
    private var epoch: UInt64 = 0
    private var started: UInt64 = 0
    private var pending = false
    private var latest: (pixels: CVPixelBuffer, pts: UInt64)?

    static func make() throws -> Camera {
        guard let blank = ELNewImage(nil, 0, 0) else { throw CameraError.notReady }
        return try Camera(blank: blank)
    }

    private init(blank: CVPixelBuffer) throws {
        black = blank
        var description: CMVideoFormatDescription?
        guard CMVideoFormatDescriptionCreateForImageBuffer(
            allocator: kCFAllocatorDefault, imageBuffer: blank, formatDescriptionOut: &description
        ) == noErr, let description else { throw CameraError.notReady }
        format = CMIOExtensionStreamFormat(
            formatDescription: description, maxFrameDuration: Self.frameDuration,
            minFrameDuration: Self.frameDuration, validFrameDurations: [Self.frameDuration]
        )
        super.init()
        try device.addStream(source.stream)
        try device.addStream(sink.stream)
        try provider.addDevice(device)
    }

    func connect(to client: CMIOExtensionClient) throws {}

    func disconnect(from client: CMIOExtensionClient) {
        if writer?.clientID == client.clientID { endWriting() }
    }

    var availableProperties: Set<CMIOExtensionProperty> {
        [.providerName, .providerManufacturer]
    }

    func providerProperties(forProperties properties: Set<CMIOExtensionProperty>) throws
        -> CMIOExtensionProviderProperties {
        let result = CMIOExtensionProviderProperties(dictionary: [:])
        if properties.contains(.providerName) { result.name = "EasyLink Camera" }
        if properties.contains(.providerManufacturer) { result.manufacturer = "EasyLinkLabs" }
        return result
    }
    func setProviderProperties(_ properties: CMIOExtensionProviderProperties) throws {}

    fileprivate func authorizeWriter(_ client: CMIOExtensionClient) -> Bool {
        guard !writing, writer == nil || writer?.clientID == client.clientID,
              client.signingID == "io.easylinklabs.easylink",
              let team = Bundle.main.object(forInfoDictionaryKey: "EasyLinkTeamID") as? String,
              ELTrustedProcess(client.pid, team) else { return false }
        writer = client
        return true
    }

    fileprivate func begin(output: Bool) throws {
        if output {
            readers += 1
            if readers == 1 { resetFrames() }
        } else {
            guard writer != nil && !writing else { throw CameraError.noWriter }
            writing = true
            pending = false
            epoch &+= 1
            resetFrames()
        }
        if timer == nil {
            let clock = DispatchSource.makeTimerSource(queue: .main)
            clock.schedule(deadline: .now(), repeating: .nanoseconds(1_000_000_000 / 30),
                           leeway: .milliseconds(2))
            clock.setEventHandler { [weak self] in self?.tick() }
            timer = clock
            clock.resume()
        }
    }

    fileprivate func end(output: Bool) {
        if output {
            readers = max(0, readers - 1)
            if readers == 0 { resetFrames() }
            stopIfIdle()
        } else {
            endWriting()
        }
    }

    private func endWriting() {
        writer = nil
        writing = false
        epoch &+= 1
        resetFrames()
        if readers > 0 { publish(at: hostTime()) }
        stopIfIdle()
    }

    private func stopIfIdle() {
        if !writing && readers == 0 {
            timer?.cancel()
            timer = nil
        }
    }

    private func resetFrames() {
        started = nanos(hostTime())
        latest = nil
    }

    private func tick() {
        if readers > 0 { publish(at: hostTime()) }
        guard writing, let writer, !pending else { return }
        // Always drain the sink, including when no conferencing app is open.
        pending = true
        let expected = epoch
        sink.stream.consumeSampleBuffer(from: writer) { [weak self] sample, sequence, _, _, error in
            DispatchQueue.main.async {
                guard let self, self.epoch == expected else { return }
                self.pending = false
                guard error == nil, let sample else { return }
                let now = nanos(hostTime())
                let pts = nanos(CMSampleBufferGetPresentationTimeStamp(sample))
                if self.readers > 0 && ELFrameIsCurrent(pts, now, self.started),
                   let pixels = ELCopyImage(sample) {
                    self.latest = (pixels, pts)
                }
                self.sink.stream.notifyScheduledOutputChanged(
                    CMIOExtensionScheduledOutput(sequenceNumber: sequence, hostTimeInNanoseconds: now)
                )
            }
        }
    }

    private func publish(at time: CMTime) {
        let now = nanos(time)
        if let current = latest, !ELFrameIsCurrent(current.pts, now, started) {
            latest = nil
        }
        // Keep emitting black, since many consumers freeze on the last frame
        // if output stops entirely.
        guard let sample = ELNewSample(latest?.pixels ?? black, time) else { return }
        source.stream.send(sample, discontinuity: [], hostTimeInNanoseconds: now)
    }
}

private final class DeviceProperties: NSObject, CMIOExtensionDeviceSource {
    var availableProperties: Set<CMIOExtensionProperty> {
        [.deviceModel, .deviceTransportType]
    }

    func deviceProperties(forProperties properties: Set<CMIOExtensionProperty>) throws
        -> CMIOExtensionDeviceProperties {
        let result = CMIOExtensionDeviceProperties(dictionary: [:])
        if properties.contains(.deviceModel) { result.model = "EasyLink Camera" }
        if properties.contains(.deviceTransportType) { result.transportType = 0x76697274 } // 'virt'
        return result
    }
    func setDeviceProperties(_ properties: CMIOExtensionDeviceProperties) throws {}
}

private final class Endpoint: NSObject, CMIOExtensionStreamSource {
    private unowned let camera: Camera
    private let output: Bool
    lazy var stream = CMIOExtensionStream(
        localizedName: output ? "EasyLink Camera" : "EasyLink Camera Input",
        streamID: UUID(uuidString: output
            ? "773A95E9-023A-43B4-B82A-A45125F24EB3" : "88CA458A-6C14-4F94-9544-0B922145F3BC")!,
        direction: output ? .source : .sink, clockType: .hostTime, source: self
    )

    init(camera: Camera, output: Bool) {
        self.camera = camera
        self.output = output
        super.init()
    }

    var formats: [CMIOExtensionStreamFormat] { [camera.format] }
    var availableProperties: Set<CMIOExtensionProperty> {
        var keys: Set<CMIOExtensionProperty> = [.streamActiveFormatIndex, .streamFrameDuration]
        if !output {
            keys.formUnion([.streamSinkBufferQueueSize, .streamSinkBuffersRequiredForStartup])
        }
        return keys
    }
    func streamProperties(forProperties properties: Set<CMIOExtensionProperty>) throws
        -> CMIOExtensionStreamProperties {
        let result = CMIOExtensionStreamProperties(dictionary: [:])
        if properties.contains(.streamActiveFormatIndex) { result.activeFormatIndex = 0 }
        if properties.contains(.streamFrameDuration) { result.frameDuration = Camera.frameDuration }
        if !output {
            if properties.contains(.streamSinkBufferQueueSize) { result.sinkBufferQueueSize = 2 }
            if properties.contains(.streamSinkBuffersRequiredForStartup) {
                result.sinkBuffersRequiredForStartup = 1
            }
        }
        return result
    }

    func setStreamProperties(_ properties: CMIOExtensionStreamProperties) throws {
        if let index = properties.activeFormatIndex, index != 0 { throw CameraError.unsupportedFormat }
        if let duration = properties.frameDuration,
           CMTimeCompare(duration, Camera.frameDuration) != 0 { throw CameraError.unsupportedFormat }
    }

    func authorizedToStartStream(for client: CMIOExtensionClient) -> Bool {
        output || camera.authorizeWriter(client)
    }
    func startStream() throws { try camera.begin(output: output) }
    func stopStream() throws { camera.end(output: output) }
}
