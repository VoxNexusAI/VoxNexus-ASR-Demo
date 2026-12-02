// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

@preconcurrency import AVFoundation
import Foundation
import VoxNexusSherpaMnn

struct TelemetrySnapshot: Equatable, Codable, Sendable {
    var coldLoadMs: Double = 0.0
    var firstTokenMs: Double = 0.0
    var decodeMs: Double = 0.0
    var audioDurationSec: Double = 0.0
    var rtf: Double = 0.0
    var physFootprintMb: Double = 0.0
    var cpuPercent: Double = 0.0
    var vadSegments: Int = 0
    var vadActive: Bool = false
}

struct AsrRunOutcome: Equatable, Codable, Sendable {
    let language: String
    let mode: String
    let transcript: String
    let telemetry: TelemetrySnapshot
}

enum SherpaEngineError: LocalizedError {
    case recognizerInitFailed(String)
    case audioLoadFailed(String)
    case engineNotLoaded

    var errorDescription: String? {
        switch self {
        case .recognizerInitFailed(let path):
            return "Failed to initialize SherpaMnnOnlineRecognizer from \(path)."
        case .audioLoadFailed(let path):
            return "Unable to decode WAV/audio file: \(path)."
        case .engineNotLoaded:
            return "ASR engine is not initialized yet."
        }
    }
}

/// Thread-safe actor wrapping the VoxNexus-sherpa-mnn C API (`SherpaMnnOnlineRecognizer` + `SherpaMnnVoiceActivityDetector`).
actor SherpaMnnBridge {
    private static let endpointTailZeros = [Float](repeating: 0.0, count: 9_600) // 0.60 s right-context flush @ 16 kHz
    private static let finalTailZeros = [Float](repeating: 0.0, count: 24_000)   // 1.50 s final stream flush @ 16 kHz

    private var recognizer: OpaquePointer?
    private var streamVad: OpaquePointer?
    private var liveStream: OpaquePointer?

    private var loadedModelDir: String = ""
    private var loadedThreads: Int = 0
    private var loadedLanguage: AsrLanguage?
    private var vadModelPath: String = ""
    private var lastColdLoadMs: Double = 0.0

    // Live stream session state
    private var finalizedUtterances: [String] = []
    private var currentPartial: String = ""
    private var streamComputeMs: Double = 0.0
    private var streamAudioSamples: Int64 = 0
    private var firstTokenMs: Double = -1.0
    private var endpointCount: Int = 0
    private var streamHasSpeechSinceReset: Bool = false

    deinit {
        if let s = liveStream {
            SherpaMnnDestroyOnlineStream(s)
        }
        if let v = streamVad {
            SherpaMnnDestroyVoiceActivityDetector(v)
        }
        if let r = recognizer {
            SherpaMnnDestroyOnlineRecognizer(r)
        }
    }

    private static func monotonicMs() -> Double {
        var ts = timespec()
        clock_gettime(CLOCK_MONOTONIC, &ts)
        return Double(ts.tv_sec) * 1000.0 + Double(ts.tv_nsec) * 1e-6
    }

    func ensureLoaded(modelDir: URL, vadURL: URL?, language: AsrLanguage, numThreads: Int, forceReload: Bool = false) throws -> Double {
        let dirPath = modelDir.path
        let threads = max(1, min(numThreads, 8))
        if !forceReload,
           recognizer != nil,
           loadedModelDir == dirPath,
           loadedThreads == threads,
           loadedLanguage == language {
            return lastColdLoadMs
        }

        teardownEngine()

        let encPath = modelDir.appendingPathComponent("encoder.mnn").path
        let decPath = modelDir.appendingPathComponent("decoder.mnn").path
        let joiPath = modelDir.appendingPathComponent("joiner.mnn").path
        let tokPath = modelDir.appendingPathComponent("tokens.txt").path
        let vadPath = vadURL?.path ?? ""

        let inferredPenalty = tokPath.withCString { vn_infer_blank_penalty($0) }
        let blankPenalty: Float = inferredPenalty > 0.0 ? inferredPenalty : language.recommendedBlankPenalty

        let t0 = Self.monotonicMs()

        let createdRec: OpaquePointer? = encPath.withCString { encCStr in
            decPath.withCString { decCStr in
                joiPath.withCString { joiCStr in
                    tokPath.withCString { tokCStr in
                        "cpu".withCString { provCStr in
                            "zipformer2".withCString { modelTypeCStr in
                                "modified_beam_search".withCString { decodeMethodCStr in
                                    var cfg = SherpaMnnOnlineRecognizerConfig()
                                    cfg.feat_config.sample_rate = 16000
                                    cfg.feat_config.feature_dim = 80
                                    cfg.model_config.transducer.encoder = encCStr
                                    cfg.model_config.transducer.decoder = decCStr
                                    cfg.model_config.transducer.joiner = joiCStr
                                    cfg.model_config.tokens = tokCStr
                                    cfg.model_config.num_threads = Int32(threads)
                                    cfg.model_config.provider = provCStr
                                    cfg.model_config.debug = 0
                                    cfg.model_config.model_type = modelTypeCStr
                                    cfg.decoding_method = decodeMethodCStr
                                    cfg.max_active_paths = 4
                                    cfg.blank_penalty = blankPenalty
                                    cfg.enable_endpoint = 1
                                    cfg.rule1_min_trailing_silence = 2.0
                                    cfg.rule2_min_trailing_silence = 1.0
                                    cfg.rule3_min_utterance_length = 20.0
                                    return SherpaMnnCreateOnlineRecognizer(&cfg)
                                }
                            }
                        }
                    }
                }
            }
        }

        let loadElapsed = Self.monotonicMs() - t0
        guard let validRec = createdRec else {
            throw SherpaEngineError.recognizerInitFailed(dirPath)
        }

        self.recognizer = validRec
        self.loadedModelDir = dirPath
        self.loadedThreads = threads
        self.loadedLanguage = language
        self.vadModelPath = vadPath
        self.lastColdLoadMs = loadElapsed

        if !vadPath.isEmpty {
            self.streamVad = Self.makeSileroVad(path: vadPath)
        }

        return loadElapsed
    }

    func unload() {
        teardownEngine()
    }

    private func teardownEngine() {
        if let s = liveStream {
            SherpaMnnDestroyOnlineStream(s)
            liveStream = nil
        }
        if let v = streamVad {
            SherpaMnnDestroyVoiceActivityDetector(v)
            streamVad = nil
        }
        if let r = recognizer {
            SherpaMnnDestroyOnlineRecognizer(r)
            recognizer = nil
        }
        loadedModelDir = ""
        loadedThreads = 0
        loadedLanguage = nil
    }

    private static func makeSileroVad(path: String) -> OpaquePointer? {
        guard !path.isEmpty else { return nil }
        return path.withCString { modelCStr in
            "cpu".withCString { provCStr in
                var vadCfg = SherpaMnnVadModelConfig()
                vadCfg.silero_vad.model = modelCStr
                vadCfg.silero_vad.threshold = 0.5
                vadCfg.silero_vad.min_silence_duration = 0.25
                vadCfg.silero_vad.min_speech_duration = 0.15
                vadCfg.silero_vad.max_speech_duration = 20.0
                vadCfg.silero_vad.window_size = 512
                vadCfg.sample_rate = 16000
                vadCfg.num_threads = 1
                vadCfg.provider = provCStr
                vadCfg.debug = 0
                return SherpaMnnCreateVoiceActivityDetector(&vadCfg, 60.0)
            }
        }
    }

    private static func readOnlineText(rec: OpaquePointer, stream: OpaquePointer) -> String {
        guard let resPtr = SherpaMnnGetOnlineStreamResult(rec, stream) else {
            return ""
        }
        defer {
            SherpaMnnDestroyOnlineRecognizerResult(resPtr)
        }
        guard let cText = resPtr.pointee.text else {
            return ""
        }
        return String(cString: cText).trimmingCharacters(in: .whitespacesAndNewlines)
    }

    // MARK: - Live Microphone Streaming (60 ms / 960-sample chunks)

    func startLiveStream() throws {
        guard let rec = recognizer else {
            throw SherpaEngineError.engineNotLoaded
        }
        if let existing = liveStream {
            SherpaMnnDestroyOnlineStream(existing)
            liveStream = nil
        }
        liveStream = SherpaMnnCreateOnlineStream(rec)
        if let vad = streamVad {
            SherpaMnnVoiceActivityDetectorReset(vad)
        }
        finalizedUtterances.removeAll()
        currentPartial = ""
        streamComputeMs = 0.0
        streamAudioSamples = 0
        firstTokenMs = -1.0
        endpointCount = 0
        streamHasSpeechSinceReset = false
    }

    func acceptLiveChunk(_ samples: [Float]) -> (transcript: String, telemetry: TelemetrySnapshot) {
        guard let rec = recognizer, let stream = liveStream, !samples.isEmpty else {
            return (combinedLiveText(), currentLiveTelemetry(vadDetected: false))
        }

        let t0 = Self.monotonicMs()
        var vadDetected = false
        var vadEndpoint = false

        samples.withUnsafeBufferPointer { buf in
            guard let base = buf.baseAddress else { return }
            let count = Int32(buf.count)

            if let vad = streamVad {
                SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, base, count)
                vadDetected = SherpaMnnVoiceActivityDetectorDetected(vad) != 0
                while SherpaMnnVoiceActivityDetectorEmpty(vad) == 0 {
                    if let seg = SherpaMnnVoiceActivityDetectorFront(vad) {
                        SherpaMnnDestroySpeechSegment(seg)
                    }
                    SherpaMnnVoiceActivityDetectorPop(vad)
                    vadEndpoint = true
                }
            }

            SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, base, count)
            while SherpaMnnIsOnlineStreamReady(rec, stream) != 0 {
                SherpaMnnDecodeOnlineStream(rec, stream)
            }
        }

        if vadDetected || vadEndpoint {
            streamHasSpeechSinceReset = true
        }

        var cur = Self.readOnlineText(rec: rec, stream: stream)
        if !cur.isEmpty && firstTokenMs < 0.0 {
            firstTokenMs = streamComputeMs + (Self.monotonicMs() - t0)
        }
        currentPartial = cur

        let recEndpoint = SherpaMnnOnlineStreamIsEndpoint(rec, stream) != 0
        if vadEndpoint && (!currentPartial.isEmpty || SherpaMnnIsOnlineStreamReady(rec, stream) != 0 || streamHasSpeechSinceReset) {
            Self.endpointTailZeros.withUnsafeBufferPointer { tailBuf in
                if let tailBase = tailBuf.baseAddress {
                    SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, tailBase, Int32(tailBuf.count))
                }
            }
            while SherpaMnnIsOnlineStreamReady(rec, stream) != 0 {
                SherpaMnnDecodeOnlineStream(rec, stream)
            }
            cur = Self.readOnlineText(rec: rec, stream: stream)
            if !cur.isEmpty && firstTokenMs < 0.0 {
                firstTokenMs = streamComputeMs + (Self.monotonicMs() - t0)
            }
            currentPartial = cur
        }

        let chunkElapsed = Self.monotonicMs() - t0
        streamComputeMs += chunkElapsed
        streamAudioSamples += Int64(samples.count)

        if recEndpoint || vadEndpoint {
            if !currentPartial.isEmpty {
                finalizedUtterances.append(currentPartial)
                currentPartial = ""
                endpointCount += 1
            }
            if !finalizedUtterances.isEmpty || vadEndpoint {
                SherpaMnnOnlineStreamReset(rec, stream)
                streamHasSpeechSinceReset = false
            }
        }

        return (combinedLiveText(), currentLiveTelemetry(vadDetected: vadDetected))
    }

    func finishLiveStream() -> (transcript: String, telemetry: TelemetrySnapshot) {
        guard let rec = recognizer, let stream = liveStream else {
            return (combinedLiveText(), currentLiveTelemetry(vadDetected: false))
        }

        let t0 = Self.monotonicMs()
        if let vad = streamVad {
            SherpaMnnVoiceActivityDetectorFlush(vad)
            while SherpaMnnVoiceActivityDetectorEmpty(vad) == 0 {
                if let seg = SherpaMnnVoiceActivityDetectorFront(vad) {
                    SherpaMnnDestroySpeechSegment(seg)
                }
                SherpaMnnVoiceActivityDetectorPop(vad)
                endpointCount += 1
            }
        }

        Self.finalTailZeros.withUnsafeBufferPointer { buf in
            if let base = buf.baseAddress {
                SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, base, Int32(buf.count))
            }
        }
        SherpaMnnOnlineStreamInputFinished(stream)
        while SherpaMnnIsOnlineStreamReady(rec, stream) != 0 {
            SherpaMnnDecodeOnlineStream(rec, stream)
        }

        let cur = Self.readOnlineText(rec: rec, stream: stream)
        let flushElapsed = Self.monotonicMs() - t0
        streamComputeMs += flushElapsed

        if !cur.isEmpty {
            if firstTokenMs < 0.0 {
                firstTokenMs = streamComputeMs
            }
            finalizedUtterances.append(cur)
            currentPartial = ""
        }

        SherpaMnnDestroyOnlineStream(stream)
        liveStream = nil
        streamHasSpeechSinceReset = false

        return (combinedLiveText(), currentLiveTelemetry(vadDetected: false))
    }

    private func combinedLiveText() -> String {
        var parts = finalizedUtterances
        if !currentPartial.isEmpty {
            parts.append(currentPartial)
        }
        let sep = (loadedLanguage == .zh) ? "" : " "
        return parts.joined(separator: sep)
    }

    private func currentLiveTelemetry(vadDetected: Bool) -> TelemetrySnapshot {
        let audioSec = Double(streamAudioSamples) / 16000.0
        let audioMs = audioSec * 1000.0
        let rtf = audioMs > 0.0 ? (streamComputeMs / audioMs) : 0.0
        return TelemetrySnapshot(
            coldLoadMs: lastColdLoadMs,
            firstTokenMs: firstTokenMs >= 0.0 ? firstTokenMs : streamComputeMs,
            decodeMs: streamComputeMs,
            audioDurationSec: audioSec,
            rtf: rtf,
            physFootprintMb: vn_mach_phys_footprint_mb(),
            cpuPercent: vn_mach_process_cpu_percent(),
            vadSegments: max(endpointCount, (!combinedLiveText().isEmpty ? 1 : 0)),
            vadActive: vadDetected
        )
    }

    // MARK: - Simulated 60 ms WAV Streaming

    func runSimulatedStreamingWav(
        fileURL: URL,
        language: AsrLanguage,
        onPartial: (@Sendable (String, TelemetrySnapshot) -> Void)? = nil
    ) throws -> AsrRunOutcome {
        guard recognizer != nil else {
            throw SherpaEngineError.engineNotLoaded
        }

        let samples = try Self.loadAudioMono16k(from: fileURL)
        try startLiveStream()

        let chunkSamples = 960 // 60 ms @ 16 kHz
        var offset = 0
        var chunkIdx = 0

        while offset < samples.count {
            let end = min(offset + chunkSamples, samples.count)
            let slice = Array(samples[offset..<end])
            let step = acceptLiveChunk(slice)
            offset = end
            chunkIdx += 1
            if chunkIdx % 4 == 0, let cb = onPartial {
                cb(step.transcript, step.telemetry)
            }
        }

        let finalStep = finishLiveStream()
        return AsrRunOutcome(
            language: language.rawValue,
            mode: AsrMode.streaming.rawValue,
            transcript: finalStep.transcript,
            telemetry: finalStep.telemetry
        )
    }

    // MARK: - Offline WAV Transcription (Silero VAD Segmentation + Whole-Segment Decode)

    func transcribeOfflineWav(fileURL: URL, language: AsrLanguage) throws -> AsrRunOutcome {
        guard let rec = recognizer else {
            throw SherpaEngineError.engineNotLoaded
        }

        let samples = try Self.loadAudioMono16k(from: fileURL)
        let audioSec = Double(samples.count) / 16000.0
        let audioMs = audioSec * 1000.0

        let t0 = Self.monotonicMs()
        var segments: [[Float]] = []

        if let vad = Self.makeSileroVad(path: vadModelPath) {
            defer {
                SherpaMnnDestroyVoiceActivityDetector(vad)
            }
            let winSize = 512
            var pos = 0
            samples.withUnsafeBufferPointer { buf in
                guard let base = buf.baseAddress else { return }
                while pos < buf.count {
                    let n = min(winSize, buf.count - pos)
                    SherpaMnnVoiceActivityDetectorAcceptWaveform(vad, base.advanced(by: pos), Int32(n))
                    pos += n
                    while SherpaMnnVoiceActivityDetectorEmpty(vad) == 0 {
                        if let segPtr = SherpaMnnVoiceActivityDetectorFront(vad) {
                            let segLen = Int(segPtr.pointee.n)
                            if segLen > 0, let segSamples = segPtr.pointee.samples {
                                segments.append(Array(UnsafeBufferPointer(start: segSamples, count: segLen)))
                            }
                            SherpaMnnDestroySpeechSegment(segPtr)
                        }
                        SherpaMnnVoiceActivityDetectorPop(vad)
                    }
                }
                SherpaMnnVoiceActivityDetectorFlush(vad)
                while SherpaMnnVoiceActivityDetectorEmpty(vad) == 0 {
                    if let segPtr = SherpaMnnVoiceActivityDetectorFront(vad) {
                        let segLen = Int(segPtr.pointee.n)
                        if segLen > 0, let segSamples = segPtr.pointee.samples {
                            segments.append(Array(UnsafeBufferPointer(start: segSamples, count: segLen)))
                        }
                        SherpaMnnDestroySpeechSegment(segPtr)
                    }
                    SherpaMnnVoiceActivityDetectorPop(vad)
                }
            }
        }

        let vadSegCount = segments.count
        if segments.isEmpty {
            segments.append(samples)
        }

        var decodedPieces: [String] = []
        var peakCpu: Double = 0.0

        for seg in segments where !seg.isEmpty {
            guard let stream = SherpaMnnCreateOnlineStream(rec) else { continue }
            defer {
                SherpaMnnDestroyOnlineStream(stream)
            }
            seg.withUnsafeBufferPointer { segBuf in
                if let base = segBuf.baseAddress {
                    SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, base, Int32(segBuf.count))
                }
            }
            Self.finalTailZeros.withUnsafeBufferPointer { tailBuf in
                if let base = tailBuf.baseAddress {
                    SherpaMnnOnlineStreamAcceptWaveform(stream, 16000, base, Int32(tailBuf.count))
                }
            }
            SherpaMnnOnlineStreamInputFinished(stream)
            while SherpaMnnIsOnlineStreamReady(rec, stream) != 0 {
                SherpaMnnDecodeOnlineStream(rec, stream)
            }
            peakCpu = max(peakCpu, vn_mach_process_cpu_percent())
            let txt = Self.readOnlineText(rec: rec, stream: stream)
            if !txt.isEmpty {
                decodedPieces.append(txt)
            }
        }

        let computeMs = Self.monotonicMs() - t0
        let rtf = audioMs > 0.0 ? (computeMs / audioMs) : 0.0
        let physMb = vn_mach_phys_footprint_mb()
        let finalCpu = max(peakCpu, vn_mach_process_cpu_percent())

        let snapshot = TelemetrySnapshot(
            coldLoadMs: lastColdLoadMs,
            firstTokenMs: computeMs,
            decodeMs: computeMs,
            audioDurationSec: audioSec,
            rtf: rtf,
            physFootprintMb: physMb,
            cpuPercent: finalCpu,
            vadSegments: max(vadSegCount, 1),
            vadActive: false
        )

        let joinSep = (language == .zh) ? "" : " "
        return AsrRunOutcome(
            language: language.rawValue,
            mode: AsrMode.offline.rawValue,
            transcript: decodedPieces.joined(separator: joinSep),
            telemetry: snapshot
        )
    }

    // MARK: - WAV / Audio File Loader (Exact 16 kHz RIFF Fast-Path + AVAudioConverter Fallback)

    static func loadAudioMono16k(from url: URL) throws -> [Float] {
        if let exact = parseExact16kRiffWav(url: url), !exact.isEmpty {
            return exact
        }

        let audioFile: AVAudioFile
        do {
            audioFile = try AVAudioFile(forReading: url)
        } catch {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }

        let srcFormat = audioFile.processingFormat
        let totalFrames = AVAudioFrameCount(audioFile.length)
        guard totalFrames > 0,
              let srcBuf = AVAudioPCMBuffer(pcmFormat: srcFormat, frameCapacity: totalFrames) else {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }
        try audioFile.read(into: srcBuf)

        guard let dstFormat = AVAudioFormat(
            commonFormat: .pcmFormatFloat32,
            sampleRate: 16000,
            channels: 1,
            interleaved: false
        ), let converter = AVAudioConverter(from: srcFormat, to: dstFormat) else {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }

        let ratio = 16000.0 / srcFormat.sampleRate
        let outCapacity = AVAudioFrameCount(Double(srcBuf.frameLength) * ratio + 1024)
        guard let dstBuf = AVAudioPCMBuffer(pcmFormat: dstFormat, frameCapacity: outCapacity) else {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }

        var fedSource = false
        var convError: NSError?
        _ = converter.convert(to: dstBuf, error: &convError) { _, outStatus in
            if !fedSource {
                fedSource = true
                outStatus.pointee = .haveData
                return srcBuf
            } else {
                outStatus.pointee = .endOfStream
                return nil
            }
        }

        if convError != nil || dstBuf.frameLength == 0 {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }
        guard let ch0 = dstBuf.floatChannelData?[0] else {
            throw SherpaEngineError.audioLoadFailed(url.lastPathComponent)
        }
        return Array(UnsafeBufferPointer(start: ch0, count: Int(dstBuf.frameLength)))
    }

    private static func parseExact16kRiffWav(url: URL) -> [Float]? {
        guard let data = try? Data(contentsOf: url), data.count >= 44 else { return nil }
        return data.withUnsafeBytes { raw -> [Float]? in
            guard let base = raw.baseAddress?.assumingMemoryBound(to: UInt8.self) else { return nil }
            if memcmp(base, "RIFF", 4) != 0 || memcmp(base.advanced(by: 8), "WAVE", 4) != 0 {
                return nil
            }

            func u16(_ offset: Int) -> UInt16 {
                UInt16(base[offset]) | (UInt16(base[offset + 1]) << 8)
            }
            func u32(_ offset: Int) -> UInt32 {
                UInt32(base[offset]) |
                (UInt32(base[offset + 1]) << 8) |
                (UInt32(base[offset + 2]) << 16) |
                (UInt32(base[offset + 3]) << 24)
            }

            var audioFmt: UInt16 = 0
            var channels: UInt16 = 0
            var sampleRate: UInt32 = 0
            var bitsPerSample: UInt16 = 0
            var pos = 12

            while pos + 8 <= data.count {
                let chunkSize = Int(u32(pos + 4))
                let payloadStart = pos + 8
                let payloadEnd = min(payloadStart + chunkSize, data.count)

                if memcmp(base.advanced(by: pos), "fmt ", 4) == 0, chunkSize >= 16, payloadStart + 16 <= data.count {
                    audioFmt = u16(payloadStart)
                    channels = u16(payloadStart + 2)
                    sampleRate = u32(payloadStart + 4)
                    bitsPerSample = u16(payloadStart + 14)
                } else if memcmp(base.advanced(by: pos), "data", 4) == 0 {
                    guard sampleRate == 16000, channels == 1, audioFmt == 1, bitsPerSample == 16 else {
                        return nil
                    }
                    let byteCount = payloadEnd - payloadStart
                    let sampleCount = byteCount / 2
                    guard sampleCount > 0 else { return nil }
                    var out = [Float](repeating: 0.0, count: sampleCount)
                    let inv: Float = 1.0 / 32768.0
                    for i in 0..<sampleCount {
                        let lo = UInt16(base[payloadStart + i * 2])
                        let hi = UInt16(base[payloadStart + i * 2 + 1]) << 8
                        let s = Int16(bitPattern: lo | hi)
                        out[i] = Float(s) * inv
                    }
                    return out
                }

                pos = payloadStart + chunkSize + (chunkSize & 1)
            }
            return nil
        }
    }
}
