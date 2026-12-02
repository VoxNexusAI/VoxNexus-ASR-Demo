// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

@preconcurrency import AVFoundation
import Foundation

enum AudioCaptureError: LocalizedError {
    case permissionDenied
    case invalidInputFormat
    case converterCreationFailed
    case engineStartFailed(String)

    var errorDescription: String? {
        switch self {
        case .permissionDenied:
            return "Microphone permission was denied. Enable Microphone access in System Settings / Privacy."
        case .invalidInputFormat:
            return "No active hardware audio input device was detected."
        case .converterCreationFailed:
            return "Failed to initialize real-time 16 kHz PCM audio converter."
        case .engineStartFailed(let msg):
            return "Failed to start AVAudioEngine capture: \(msg)"
        }
    }
}

struct AudioInputMetrics: Equatable, Codable, Sendable {
    var sampleRate: Double = 0.0
    var channelCount: Int = 0
    var peakLevel: Float = 0.0
    var rmsLevel: Float = 0.0
    var isMutedOrZero: Bool = false
    var capturedDurationSec: Double = 0.0
}

/// Real-time microphone capture service (`AVAudioEngine` + stateful `AVAudioConverter` -> `16 kHz` mono Float32 `60 ms` chunks).
final class AudioCaptureService: @unchecked Sendable {
    private let audioEngine = AVAudioEngine()
    private let lock = NSLock()
    private let chunkSize = 960 // 60 ms @ 16 kHz
    private let targetFormat: AVAudioFormat

    private var activeConverter: AVAudioConverter?
    private var converterSampleRate: Double = 0.0
    private var converterChannels: AVAudioChannelCount = 0
    private var converterCommonFormat: AVAudioCommonFormat = .otherFormat
    private var converterInterleaved: Bool = false

    private var residualSamples: [Float] = []
    private var isCapturing = false
    private var isHardwareEngineActive = false
    private var totalCapturedSamples16k: Int64 = 0
    private var consecutiveZeroBuffers: Int = 0
    private var latestMetrics = AudioInputMetrics()

    private var chunkHandler: (@Sendable ([Float]) -> Void)?
    private var metricsHandler: (@Sendable (AudioInputMetrics) -> Void)?

    init() {
        self.targetFormat = AVAudioFormat(
            commonFormat: .pcmFormatFloat32,
            sampleRate: 16000,
            channels: 1,
            interleaved: false
        )!
    }

    static func currentAuthorizationStatus() -> AVAuthorizationStatus {
        AVCaptureDevice.authorizationStatus(for: .audio)
    }

    static func requestMicrophoneAccess() async -> Bool {
        let status = AVCaptureDevice.authorizationStatus(for: .audio)
        switch status {
        case .authorized:
            return true
        case .notDetermined:
            return await AVCaptureDevice.requestAccess(for: .audio)
        case .denied, .restricted:
            return false
        @unknown default:
            return false
        }
    }

    func currentMetrics() -> AudioInputMetrics {
        lock.lock()
        defer { lock.unlock() }
        return latestMetrics
    }

    /// Resets stateful resampler and `60 ms` chunk framing for either hardware tap or simulated `AVAudioPCMBuffer` tests.
    func prepareTapPipeline(
        hardwareEngineActive: Bool,
        onChunk: @escaping @Sendable ([Float]) -> Void,
        onMetrics: (@Sendable (AudioInputMetrics) -> Void)? = nil
    ) {
        lock.lock()
        activeConverter = nil
        converterSampleRate = 0.0
        converterChannels = 0
        converterCommonFormat = .otherFormat
        converterInterleaved = false
        residualSamples.removeAll(keepingCapacity: true)
        totalCapturedSamples16k = 0
        consecutiveZeroBuffers = 0
        latestMetrics = AudioInputMetrics()
        chunkHandler = onChunk
        metricsHandler = onMetrics
        isCapturing = true
        isHardwareEngineActive = hardwareEngineActive
        lock.unlock()
    }

    func start(
        onChunk: @escaping @Sendable ([Float]) -> Void,
        onMetrics: (@Sendable (AudioInputMetrics) -> Void)? = nil
    ) throws {
        _ = stop()

        guard Self.currentAuthorizationStatus() == .authorized else {
            throw AudioCaptureError.permissionDenied
        }

        #if os(iOS)
        let session = AVAudioSession.sharedInstance()
        do {
            try session.setCategory(
                .playAndRecord,
                mode: .measurement,
                options: [.defaultToSpeaker, .allowBluetoothHFP]
            )
            try session.setPreferredSampleRate(16000)
            try session.setPreferredIOBufferDuration(0.04)
            try session.setActive(true, options: .notifyOthersOnDeactivation)
        } catch {
            throw AudioCaptureError.engineStartFailed(error.localizedDescription)
        }
        #endif

        let inputNode = audioEngine.inputNode
        let hwFormat = inputNode.outputFormat(forBus: 0)
        guard hwFormat.sampleRate > 0, hwFormat.channelCount > 0 else {
            throw AudioCaptureError.invalidInputFormat
        }

        prepareTapPipeline(
            hardwareEngineActive: true,
            onChunk: onChunk,
            onMetrics: onMetrics
        )

        inputNode.removeTap(onBus: 0)
        // Install tap with `format: nil` so CoreAudio binds dynamically to the native AUHAL bus format
        // without `-10868` format mismatch failures across built-in mic, Bluetooth HFP, or USB audio devices.
        inputNode.installTap(onBus: 0, bufferSize: 2048, format: nil) { [weak self] pcmBuffer, _ in
            _ = self?.processTapBuffer(pcmBuffer)
        }

        audioEngine.prepare()
        do {
            try audioEngine.start()
        } catch {
            inputNode.removeTap(onBus: 0)
            lock.lock()
            isCapturing = false
            isHardwareEngineActive = false
            activeConverter = nil
            chunkHandler = nil
            metricsHandler = nil
            lock.unlock()
            throw AudioCaptureError.engineStartFailed(error.localizedDescription)
        }
    }

    /// Processes a single hardware or simulated `AVAudioPCMBuffer` slice into `16 kHz` mono `960`-sample (`60 ms`) chunks.
    @discardableResult
    func processTapBuffer(_ pcmBuffer: AVAudioPCMBuffer) -> [[Float]] {
        guard pcmBuffer.frameLength > 0 else { return [] }
        let srcFormat = pcmBuffer.format
        guard srcFormat.sampleRate > 0, srcFormat.channelCount > 0 else { return [] }

        var readyChunks: [[Float]] = []
        var metricsSnapshot: AudioInputMetrics?
        var chunkCallback: (@Sendable ([Float]) -> Void)?
        var metricsCallback: (@Sendable (AudioInputMetrics) -> Void)?

        lock.lock()
        guard isCapturing else {
            lock.unlock()
            return []
        }

        let mono16kSlice: [Float]
        if srcFormat.sampleRate == 16000.0,
           srcFormat.channelCount == 1,
           srcFormat.commonFormat == .pcmFormatFloat32,
           !srcFormat.isInterleaved,
           let directCh0 = pcmBuffer.floatChannelData?[0] {
            mono16kSlice = Array(UnsafeBufferPointer(start: directCh0, count: Int(pcmBuffer.frameLength)))
        } else {
            if activeConverter == nil
                || converterSampleRate != srcFormat.sampleRate
                || converterChannels != srcFormat.channelCount
                || converterCommonFormat != srcFormat.commonFormat
                || converterInterleaved != srcFormat.isInterleaved {
                activeConverter = AVAudioConverter(from: srcFormat, to: targetFormat)
                converterSampleRate = srcFormat.sampleRate
                converterChannels = srcFormat.channelCount
                converterCommonFormat = srcFormat.commonFormat
                converterInterleaved = srcFormat.isInterleaved
            }

            guard let converter = activeConverter else {
                lock.unlock()
                return []
            }

            let ratio = 16000.0 / srcFormat.sampleRate
            let capacity = AVAudioFrameCount(Double(pcmBuffer.frameLength) * ratio + 256)
            guard let converted = AVAudioPCMBuffer(pcmFormat: targetFormat, frameCapacity: capacity) else {
                lock.unlock()
                return []
            }

            var provided = false
            var convErr: NSError?
            _ = converter.convert(to: converted, error: &convErr) { _, outStatus in
                if !provided {
                    provided = true
                    outStatus.pointee = .haveData
                    return pcmBuffer
                } else {
                    // Return `.noDataNow` (NOT `.endOfStream`) so `AVAudioConverter` stays open
                    // and preserves its polyphase anti-aliasing filter state across tap buffers.
                    outStatus.pointee = .noDataNow
                    return nil
                }
            }

            guard convErr == nil,
                  converted.frameLength > 0,
                  let ch0 = converted.floatChannelData?[0] else {
                lock.unlock()
                return []
            }

            mono16kSlice = Array(UnsafeBufferPointer(start: ch0, count: Int(converted.frameLength)))
        }

        if !mono16kSlice.isEmpty {
            var peak: Float = 0.0
            var sumSq: Float = 0.0
            for sample in mono16kSlice {
                let mag = abs(sample)
                if mag > peak { peak = mag }
                sumSq += sample * sample
            }
            let rms = sqrt(sumSq / Float(mono16kSlice.count))
            if peak <= 1e-7 {
                consecutiveZeroBuffers += 1
            } else {
                consecutiveZeroBuffers = 0
            }

            totalCapturedSamples16k += Int64(mono16kSlice.count)
            let snap = AudioInputMetrics(
                sampleRate: srcFormat.sampleRate,
                channelCount: Int(srcFormat.channelCount),
                peakLevel: peak,
                rmsLevel: rms,
                isMutedOrZero: consecutiveZeroBuffers >= 12,
                capturedDurationSec: Double(totalCapturedSamples16k) / 16000.0
            )
            latestMetrics = snap
            metricsSnapshot = snap

            residualSamples.append(contentsOf: mono16kSlice)
            while residualSamples.count >= chunkSize {
                let chunk = Array(residualSamples.prefix(chunkSize))
                residualSamples.removeFirst(chunkSize)
                readyChunks.append(chunk)
            }
        }

        chunkCallback = chunkHandler
        metricsCallback = metricsHandler
        lock.unlock()

        if let snap = metricsSnapshot {
            metricsCallback?(snap)
        }
        if let cb = chunkCallback {
            for chunk in readyChunks {
                cb(chunk)
            }
        }
        return readyChunks
    }

    @discardableResult
    func stop() -> [Float] {
        lock.lock()
        let wasCapturing = isCapturing
        let wasHardwareRunning = isHardwareEngineActive
        isCapturing = false
        isHardwareEngineActive = false
        let tail = residualSamples
        residualSamples.removeAll()
        activeConverter = nil
        converterSampleRate = 0.0
        converterChannels = 0
        chunkHandler = nil
        metricsHandler = nil
        lock.unlock()

        if wasCapturing && wasHardwareRunning {
            audioEngine.inputNode.removeTap(onBus: 0)
            audioEngine.stop()
            #if os(iOS)
            try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
            #endif
        }
        return tail
    }
}
