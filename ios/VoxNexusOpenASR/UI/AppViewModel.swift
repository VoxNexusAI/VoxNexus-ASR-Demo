// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

@preconcurrency import AVFoundation
import Foundation
import SwiftUI
import UniformTypeIdentifiers

#if os(macOS)
import AppKit
#else
import UIKit
#endif

enum FileImportPurpose {
    case modelZip
    case modelFolder
    case modelLooseFiles
    case customAudioStreaming
    case customAudioOffline

    var allowedTypes: [UTType] {
        switch self {
        case .modelZip:
            return [.zip, .archive, .data]
        case .modelFolder:
            return [.folder]
        case .modelLooseFiles:
            return [.data, .plainText, .item]
        case .customAudioStreaming, .customAudioOffline:
            return [.wav, .audio]
        }
    }

    var allowsMultipleSelection: Bool {
        switch self {
        case .modelLooseFiles:
            return true
        case .modelZip, .modelFolder, .customAudioStreaming, .customAudioOffline:
            return false
        }
    }
}

struct E2ECaseReport: Codable {
    let caseId: String
    let language: String
    let mode: String
    let status: String
    let coldLoadMs: Double
    let firstTokenMs: Double
    let decodeMs: Double
    let audioDurationSec: Double
    let rtf: Double
    let asrMemAvgMb: Double
    let asrMemPeakMb: Double
    let uiShellMb: Double
    let physFootprintMb: Double
    let asrCpuAvgPct: Double
    let asrCpuPeakPct: Double
    let sysCpuOtherPct: Double
    let sysLogicalCores: Int
    let sysMemUsedGb: Double
    let sysMemTotalGb: Double
    let cpuPercent: Double
    let vadSegments: Int
    let licensePresent: Bool
    let noticePresent: Bool
    let transcript: String
}

struct E2ESuiteReport: Codable {
    let appName: String
    let bundleId: String
    let platform: String
    let version: String
    let threads: Int
    let generatedAtIso8601: String
    let allPassed: Bool
    let cases: [String: E2ECaseReport]
}

struct MicPipelineCaseReport: Codable {
    let caseId: String
    let language: String
    let sourceSampleRateHz: Int
    let sourceChannels: Int
    let tapSliceFrames: Int
    let tapBuffersFed: Int
    let chunks60msEmitted: Int
    let residualSamplesFlushed: Int
    let partialCount: Int
    let distinctPartials: [String]
    let peakLevel: Float
    let rmsLevel: Float
    let isMutedOrZero: Bool
    let coldLoadMs: Double
    let firstTokenMs: Double
    let decodeMs: Double
    let audioDurationSec: Double
    let rtf: Double
    let vadSegments: Int
    let expectedTranscript: String
    let transcript: String
    let exactTranscriptMatch: Bool
    let status: String
}

struct MicPipelineSuiteReport: Codable {
    let appName: String
    let bundleId: String
    let platform: String
    let version: String
    let testName: String
    let threads: Int
    let generatedAtIso8601: String
    let allPassed: Bool
    let cases: [String: MicPipelineCaseReport]
}

private struct MicConsumerStats: Sendable {
    let chunks60msEmitted: Int
    let partialCount: Int
    let distinctPartials: [String]
}

@MainActor
final class AppViewModel: ObservableObject {
    @Published var selectedLanguage: AsrLanguage = .zh {
        didSet {
            if oldValue != selectedLanguage {
                guard !isConfigLocked && !isDownloadingModel else {
                    selectedLanguage = oldValue
                    return
                }
                handleLanguageChanged()
            }
        }
    }
    @Published var selectedMode: AsrMode = .streaming {
        didSet {
            if oldValue != selectedMode {
                guard !isConfigLocked else {
                    selectedMode = oldValue
                    return
                }
            }
        }
    }
    @Published var threadCount: Int = 2 {
        didSet {
            if oldValue != threadCount {
                guard !isConfigLocked else {
                    threadCount = oldValue
                    return
                }
                resetRunTelemetryForConfigChange()
                Task { await preloadActiveModelIfAvailable(forceReload: true) }
            }
        }
    }

    var isConfigLocked: Bool {
        isRecordingMic || isStartingMic || isBusy
    }

    func selectThreadCount(_ count: Int) {
        guard !isConfigLocked, count != threadCount else { return }
        threadCount = count
    }

    private func resetRunTelemetryForConfigChange() {
        telemetry.firstTokenMs = 0.0
        telemetry.decodeMs = 0.0
        telemetry.audioDurationSec = 0.0
        telemetry.rtf = 0.0
        telemetry.asrCpuCurrentPct = 0.0
        telemetry.asrCpuAvgPct = 0.0
        telemetry.asrCpuPeakPct = 0.0
        telemetry.cpuPercent = 0.0
        telemetry.asrMemAvgMb = 0.0
        telemetry.asrMemPeakMb = 0.0
        telemetry.hasRunStats = false
        telemetry.vadSegments = 0
        telemetry.vadActive = false
        lastRunWasFile = false
    }

    @Published var zhStatus: ModelInstallStatus
    @Published var enStatus: ModelInstallStatus

    @Published var transcriptText: String = ""
    @Published var statusBanner: String = "Ready for 100% on-device speech recognition."
    @Published var errorMessage: String?

    @Published var isBusy: Bool = false
    @Published var isRecordingMic: Bool = false
    @Published var isDownloadingModel: Bool = false
    @Published var downloadProgress: Double = 0.0
    @Published var downloadStatusText: String = ""

    @Published var telemetry = TelemetrySnapshot()
    @Published var lastRunSourceLabel: String = "Idle"
    @Published var lastRunWasFile: Bool = false

    // Sheets & Unified File Importer
    @Published var showModelManagerSheet: Bool = false
    @Published var showLegalSheet: Bool = false
    @Published var showFileImporter: Bool = false {
        didSet {
            #if !os(macOS)
            if oldValue && !showFileImporter {
                handleIosFileImporterDismissed()
            }
            #endif
        }
    }
    @Published var activeImportPurpose: FileImportPurpose = .modelZip
    @Published var hfTokenInput: String = ""

    private let repo = ModelRepository.shared
    private let bridge = SherpaMnnBridge()
    private let audioCapture = AudioCaptureService()
    private var liveMicContinuation: AsyncStream<[Float]>.Continuation?
    private var liveMicConsumerTask: Task<Void, Never>?
    private var isStartingMic = false
    private var reopenModelManagerOnImporterDismiss = false
    private var didReceiveImporterSelection = false
    private var didRunStartupHook = false
    private var sysTelemetryTimer: Timer?
    private var prevHostBusyTicks: UInt64 = 0
    private var prevHostTotalTicks: UInt64 = 0
    private var prevMonotonicNs: UInt64 = 0
    private var prevProcCpuNs: UInt64 = 0
    private var latestSysCpuOtherPct: Double = 0.0
    #if os(macOS)
    private var activeOpenPanel: NSOpenPanel?
    #endif

    init() {
        self.zhStatus = ModelRepository.shared.status(for: .zh)
        self.enStatus = ModelRepository.shared.status(for: .en)
        let initPhys = vn_mach_phys_footprint_mb()
        self.telemetry.physFootprintMb = initPhys
        self.telemetry.uiShellMb = initPhys
        self.telemetry.sysLogicalCores = Int(vn_sys_logical_cores())
        var usedGb: Double = 0.0
        var totalGb: Double = 0.0
        vn_mach_system_memory_gb(&usedGb, &totalGb)
        self.telemetry.sysMemUsedGb = usedGb
        self.telemetry.sysMemTotalGb = totalGb
        vn_mach_host_cpu_ticks(&prevHostBusyTicks, &prevHostTotalTicks)
        self.prevMonotonicNs = vn_monotonic_ns()
        self.prevProcCpuNs = vn_mach_process_cpu_time_ns()
    }

    var activeModelStatus: ModelInstallStatus {
        selectedLanguage == .zh ? zhStatus : enStatus
    }

    func onAppearStartup() {
        guard !didRunStartupHook else { return }
        didRunStartupHook = true
        refreshModelStatuses()
        startSystemTelemetryMonitor()

        Task {
            if await runAutomationIfRequested() {
                return
            }
            // Allow initial Metal/SwiftUI window frame buffers to settle before recording UI shell baseline.
            try? await Task.sleep(nanoseconds: 120_000_000)
            await bridge.recordUiBaselineIfUnloaded(vn_mach_phys_footprint_mb())
            await preloadActiveModelIfAvailable(forceReload: false)
            await refreshTelemetryMemoryNow()
        }
    }

    private func startSystemTelemetryMonitor() {
        sysTelemetryTimer?.invalidate()
        let timer = Timer(timeInterval: 1.0, repeats: true) { [weak self] _ in
            Task { @MainActor [weak self] in
                await self?.pollSystemTelemetryTick()
            }
        }
        RunLoop.main.add(timer, forMode: .common)
        sysTelemetryTimer = timer
    }

    private func pollSystemTelemetryTick() async {
        let nCores = Double(max(1, Int(vn_sys_logical_cores())))
        var hb: UInt64 = 0
        var ht: UInt64 = 0
        vn_mach_host_cpu_ticks(&hb, &ht)
        let nowW = vn_monotonic_ns()
        let nowP = vn_mach_process_cpu_time_ns()

        var procAllPct = 0.0
        if nowW > prevMonotonicNs {
            let dtW = Double(nowW - prevMonotonicNs)
            let dtP = Double(nowP >= prevProcCpuNs ? (nowP - prevProcCpuNs) : 0)
            procAllPct = min(100.0, max(0.0, (dtP / (dtW * nCores)) * 100.0))
        }
        if ht > prevHostTotalTicks {
            let db = Double(hb >= prevHostBusyTicks ? (hb - prevHostBusyTicks) : 0)
            let dt = Double(ht - prevHostTotalTicks)
            let hostTotalPct = min(100.0, max(0.0, (db / dt) * 100.0))
            latestSysCpuOtherPct = max(0.0, hostTotalPct - procAllPct)
        }
        prevHostBusyTicks = hb
        prevHostTotalTicks = ht
        prevMonotonicNs = nowW
        prevProcCpuNs = nowP

        let mem = await bridge.currentMemoryBreakdown()
        var usedGb: Double = 0.0
        var totalGb: Double = 0.0
        vn_mach_system_memory_gb(&usedGb, &totalGb)

        telemetry.sysLogicalCores = Int(nCores)
        telemetry.sysCpuOtherPct = latestSysCpuOtherPct
        telemetry.sysMemUsedGb = max(0.0, usedGb - mem.asrMb / 1024.0)
        telemetry.sysMemTotalGb = totalGb
        telemetry.asrMemCurrentMb = mem.asrMb
        telemetry.uiShellMb = mem.uiShellMb
        telemetry.physFootprintMb = mem.totalPhysMb

        if !isRecordingMic && !isBusy {
            telemetry.asrCpuCurrentPct = 0.0
        }
    }

    private func refreshTelemetryMemoryNow() async {
        let mem = await bridge.currentMemoryBreakdown()
        var usedGb: Double = 0.0
        var totalGb: Double = 0.0
        vn_mach_system_memory_gb(&usedGb, &totalGb)
        telemetry.asrMemCurrentMb = mem.asrMb
        telemetry.uiShellMb = mem.uiShellMb
        telemetry.physFootprintMb = mem.totalPhysMb
        telemetry.sysMemUsedGb = max(0.0, usedGb - mem.asrMb / 1024.0)
        telemetry.sysMemTotalGb = totalGb
    }

    private func applyIncomingTelemetry(_ incoming: TelemetrySnapshot) {
        var merged = incoming
        if merged.sysCpuOtherPct <= 0.0 && latestSysCpuOtherPct > 0.0 {
            merged.sysCpuOtherPct = latestSysCpuOtherPct
        } else if merged.sysCpuOtherPct > 0.0 {
            latestSysCpuOtherPct = merged.sysCpuOtherPct
        }
        telemetry = merged
    }

    func refreshModelStatuses() {
        zhStatus = repo.status(for: .zh)
        enStatus = repo.status(for: .en)
        telemetry.physFootprintMb = vn_mach_phys_footprint_mb()
    }

    private func handleLanguageChanged() {
        if isRecordingMic {
            stopLiveMicrophone()
        }
        errorMessage = nil
        resetRunTelemetryForConfigChange()
        refreshModelStatuses()
        Task {
            await preloadActiveModelIfAvailable(forceReload: false)
        }
    }

    func preloadActiveModelIfAvailable(forceReload: Bool) async {
        let st = activeModelStatus
        guard st.isInstalled else {
            statusBanner = "\(selectedLanguage.fullModelId) is not installed yet. Open Models to import .zip or download."
            return
        }
        do {
            let loadMs = try await bridge.ensureLoaded(
                modelDir: st.activeDirectory,
                vadURL: repo.bundledVadModelURL(),
                language: selectedLanguage,
                numThreads: threadCount,
                forceReload: forceReload
            )
            telemetry.coldLoadMs = loadMs
            await refreshTelemetryMemoryNow()
            statusBanner = String(format: "Loaded %@ (%dT) in %.1f ms.", selectedLanguage.fullModelId, threadCount, loadMs)
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    // MARK: - Unified File Importer Trigger & Handler

    func presentFileImporter(for purpose: FileImportPurpose) {
        activeImportPurpose = purpose
        #if os(macOS)
        presentMacOpenPanel(for: purpose)
        #else
        errorMessage = nil
        didReceiveImporterSelection = false
        reopenModelManagerOnImporterDismiss = showModelManagerSheet
        // Dismiss active sheet first on iOS so system fileImporter presents cleanly
        if showModelManagerSheet {
            showModelManagerSheet = false
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.38) { [weak self] in
                self?.showFileImporter = true
            }
            return
        }
        showFileImporter = true
        #endif
    }

    #if !os(macOS)
    private func handleIosFileImporterDismissed() {
        guard reopenModelManagerOnImporterDismiss else { return }
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.28) { [weak self] in
            guard let self else { return }
            if self.reopenModelManagerOnImporterDismiss && !self.didReceiveImporterSelection && !self.isBusy {
                self.reopenModelManagerOnImporterDismiss = false
                self.showModelManagerSheet = true
            }
        }
    }
    #endif

    #if os(macOS)
    private func presentMacOpenPanel(for purpose: FileImportPurpose) {
        errorMessage = nil
        let reopenManagerOnCancel = showModelManagerSheet
        if showModelManagerSheet {
            showModelManagerSheet = false
        }
        let delay: TimeInterval = reopenManagerOnCancel ? 0.28 : 0.0
        DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
            guard let self else { return }
            let panel = NSOpenPanel()
            panel.allowsOtherFileTypes = false
            panel.treatsFilePackagesAsDirectories = false
            panel.allowsMultipleSelection = purpose.allowsMultipleSelection

            switch purpose {
            case .modelZip:
                panel.canChooseFiles = true
                panel.canChooseDirectories = false
                panel.allowedContentTypes = [.zip, .archive]
                panel.title = "Select \(self.selectedLanguage.zipFileName)"
                panel.message = "Choose \(self.selectedLanguage.zipFileName) (\(self.selectedLanguage.archiveSizeLabel)) to extract and install locally."
                panel.prompt = "Import .zip"
            case .modelFolder:
                panel.canChooseFiles = false
                panel.canChooseDirectories = true
                panel.title = "Select Unzipped \(self.selectedLanguage.fullModelId) Folder"
                panel.message = "Choose a folder containing encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt."
                panel.prompt = "Import Folder"
            case .modelLooseFiles:
                panel.canChooseFiles = true
                panel.canChooseDirectories = false
                panel.title = "Select \(self.selectedLanguage.fullModelId) Model Files"
                panel.message = "Multi-select encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt."
                panel.prompt = "Import Files"
            case .customAudioStreaming:
                panel.canChooseFiles = true
                panel.canChooseDirectories = false
                panel.allowedContentTypes = [.wav, .audio]
                panel.title = "Select Audio File for Streaming ASR"
                panel.prompt = "Transcribe"
            case .customAudioOffline:
                panel.canChooseFiles = true
                panel.canChooseDirectories = false
                panel.allowedContentTypes = [.wav, .audio]
                panel.title = "Select Audio File for Offline ASR"
                panel.prompt = "Transcribe"
            }

            self.activeOpenPanel = panel
            NSApp.activate(ignoringOtherApps: true)

            let completion: (NSApplication.ModalResponse) -> Void = { [weak self] response in
                Task { @MainActor [weak self] in
                    guard let self else { return }
                    let selectedURLs = panel.urls
                    self.activeOpenPanel = nil
                    if response == .OK, !selectedURLs.isEmpty {
                        self.handleFileImportResult(.success(selectedURLs))
                    } else if reopenManagerOnCancel {
                        self.showModelManagerSheet = true
                    }
                }
            }

            if let hostWindow = NSApp.windows.first(where: { $0.isVisible && $0.sheetParent == nil })
                ?? NSApp.mainWindow
                ?? NSApp.keyWindow {
                panel.beginSheetModal(for: hostWindow, completionHandler: completion)
            } else {
                panel.begin(completionHandler: completion)
            }
        }
    }

    func openLocalDropFolderInFinder(language: AsrLanguage) {
        let dropDir = repo.documentsDropDir(for: language)
        try? FileManager.default.createDirectory(at: dropDir, withIntermediateDirectories: true)
        NSWorkspace.shared.selectFile(nil, inFileViewerRootedAtPath: dropDir.path)
    }
    #endif

    func handleFileImportResult(_ result: Result<[URL], Error>) {
        switch result {
        case .failure(let err):
            let nsErr = err as NSError
            if nsErr.domain == NSCocoaErrorDomain && nsErr.code == NSUserCancelledError {
                return
            }
            errorMessage = err.localizedDescription
            if reopenModelManagerOnImporterDismiss {
                reopenModelManagerOnImporterDismiss = false
                showModelManagerSheet = true
            }
        case .success(let urls):
            guard !urls.isEmpty else { return }
            didReceiveImporterSelection = true
            reopenModelManagerOnImporterDismiss = false
            switch activeImportPurpose {
            case .modelZip:
                importZipFile(url: urls[0], language: selectedLanguage)
            case .modelFolder, .modelLooseFiles:
                importFolderOrLoose(urls: urls, language: selectedLanguage)
            case .customAudioStreaming:
                guard let url = urls.first else { return }
                Task { await runWavStreaming(url: url, sourceLabel: url.lastPathComponent, securityScoped: true) }
            case .customAudioOffline:
                guard let url = urls.first else { return }
                Task { await runWavOffline(url: url, sourceLabel: url.lastPathComponent, securityScoped: true) }
            }
        }
    }

    // MARK: - Model Acquisition Channels

    func importZipFile(url: URL, language: AsrLanguage) {
        errorMessage = nil
        isBusy = true
        statusBanner = "Extracting \(url.lastPathComponent) ..."

        Task {
            defer { isBusy = false }
            do {
                let st = try repo.importZipArchive(from: url, for: language, securityScoped: true)
                refreshModelStatuses()
                statusBanner = "Installed \(language.fullModelId) (\(st.formattedSize)) with LICENSE & NOTICE."
                if language == selectedLanguage {
                    await preloadActiveModelIfAvailable(forceReload: true)
                }
            } catch {
                errorMessage = error.localizedDescription
            }
        }
    }

    func importFolderOrLoose(urls: [URL], language: AsrLanguage) {
        errorMessage = nil
        isBusy = true

        Task {
            defer { isBusy = false }
            do {
                let outcome = try repo.importFolderOrLooseFiles(urls: urls, for: language)
                refreshModelStatuses()
                statusBanner = outcome.summary
                if outcome.status.isInstalled {
                    if language == selectedLanguage {
                        await preloadActiveModelIfAvailable(forceReload: true)
                    }
                } else {
                    errorMessage = outcome.summary
                }
            } catch {
                errorMessage = error.localizedDescription
            }
        }
    }

    func scanLocalDropFolder(language: AsrLanguage) {
        errorMessage = nil
        do {
            let outcome = try repo.scanLocalDropDirectory(for: language)
            refreshModelStatuses()
            statusBanner = outcome.summary
            if outcome.status.isInstalled {
                if language == selectedLanguage {
                    Task { await preloadActiveModelIfAvailable(forceReload: true) }
                }
            } else {
                errorMessage = outcome.summary
            }
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    func startHfTokenDownload(language: AsrLanguage) {
        guard !isDownloadingModel else { return }
        errorMessage = nil
        isDownloadingModel = true
        downloadProgress = 0.01
        downloadStatusText = "Starting download for \(language.fullModelId) ..."

        let tokenCopy = hfTokenInput
        Task {
            defer { isDownloadingModel = false }
            do {
                let installed = try await repo.downloadModelWithToken(token: tokenCopy, for: language) { pct, msg in
                    Task { @MainActor in
                        self.downloadProgress = pct
                        self.downloadStatusText = msg
                    }
                }
                refreshModelStatuses()
                downloadStatusText = "Installed \(language.fullModelId) (\(installed.formattedSize))."
                statusBanner = downloadStatusText
                if language == selectedLanguage {
                    await preloadActiveModelIfAvailable(forceReload: true)
                }
            } catch {
                errorMessage = error.localizedDescription
                downloadStatusText = "Download stopped."
            }
        }
    }

    func deleteModel(language: AsrLanguage) {
        if isRecordingMic {
            stopLiveMicrophone()
        }
        do {
            try repo.removeInstalledModel(for: language)
            Task { await bridge.unload() }
            refreshModelStatuses()
            statusBanner = "Removed local files for \(language.fullModelId)."
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    // MARK: - Live Microphone Streaming (Strict FIFO AsyncStream Pipeline)

    func toggleLiveMicrophone() {
        if isRecordingMic {
            stopLiveMicrophone()
        } else {
            startLiveMicrophone()
        }
    }

    func startLiveMicrophone() {
        guard !isRecordingMic && !isStartingMic && !isBusy else { return }
        guard activeModelStatus.isInstalled else {
            errorMessage = "Please install \(selectedLanguage.fullModelId) first before starting Live Mic."
            showModelManagerSheet = true
            return
        }
        errorMessage = nil
        isStartingMic = true

        Task {
            defer { self.isStartingMic = false }
            let granted = await AudioCaptureService.requestMicrophoneAccess()
            guard granted else {
                errorMessage = AudioCaptureError.permissionDenied.localizedDescription
                return
            }

            // Wait for any previous stopping task to drain before starting a new stream.
            if let pendingTask = self.liveMicConsumerTask {
                await pendingTask.value
                self.liveMicConsumerTask = nil
            }

            do {
                let loadMs = try await bridge.ensureLoaded(
                    modelDir: activeModelStatus.activeDirectory,
                    vadURL: repo.bundledVadModelURL(),
                    language: selectedLanguage,
                    numThreads: threadCount
                )
                telemetry.coldLoadMs = loadMs
                try await bridge.startLiveStream()

                var capturedContinuation: AsyncStream<[Float]>.Continuation?
                let chunkStream = AsyncStream<[Float]> { continuation in
                    capturedContinuation = continuation
                }
                guard let continuation = capturedContinuation else { return }

                let bridgeRef = self.bridge
                let captureRef = self.audioCapture
                let consumerTask = Task { [weak self] in
                    var chunkCounter = 0
                    for await chunk in chunkStream {
                        let step = await bridgeRef.acceptLiveChunk(chunk)
                        chunkCounter += 1
                        let inputMetrics = captureRef.currentMetrics()
                        await MainActor.run {
                            guard let self = self, self.isRecordingMic else { return }
                            let transcriptChanged = (step.transcript != self.transcriptText)
                            if transcriptChanged {
                                self.transcriptText = step.transcript
                            }
                            if transcriptChanged || chunkCounter % 4 == 0 {
                                self.lastRunWasFile = false
                                self.applyIncomingTelemetry(step.telemetry)
                                if inputMetrics.isMutedOrZero {
                                    self.statusBanner = String(
                                        format: "Listening on Live Microphone (%.1f s captured · input appears muted) ...",
                                        step.telemetry.audioDurationSec
                                    )
                                } else {
                                    self.statusBanner = String(
                                        format: "Listening on Live Microphone (%.1f s captured) ...",
                                        step.telemetry.audioDurationSec
                                    )
                                }
                            }
                        }
                    }
                }

                do {
                    try audioCapture.start(onChunk: { chunk in
                        continuation.yield(chunk)
                    })
                } catch {
                    continuation.finish()
                    await consumerTask.value
                    throw error
                }

                self.liveMicContinuation = continuation
                self.liveMicConsumerTask = consumerTask
                self.transcriptText = ""
                self.isRecordingMic = true
                self.lastRunSourceLabel = "Live Microphone (16 kHz)"
                self.statusBanner = "Listening on Live Microphone (0.0 s captured) ..."
            } catch {
                errorMessage = error.localizedDescription
            }
        }
    }

    func stopLiveMicrophone() {
        guard isRecordingMic else { return }
        let residual = audioCapture.stop()
        isRecordingMic = false

        let continuation = liveMicContinuation
        let consumerTask = liveMicConsumerTask
        liveMicContinuation = nil
        liveMicConsumerTask = nil

        if !residual.isEmpty {
            continuation?.yield(residual)
        }
        continuation?.finish()

        Task {
            await consumerTask?.value
            let done = await bridge.finishLiveStream()
            transcriptText = done.transcript
            lastRunWasFile = false
            applyIncomingTelemetry(done.telemetry)
            telemetry.asrCpuCurrentPct = 0.0
            statusBanner = String(
                format: "Microphone stopped (%.2f s audio, RTF %.4f).",
                done.telemetry.audioDurationSec,
                done.telemetry.rtf
            )
        }
    }

    // MARK: - Built-in Sample & Custom WAV Execution

    func runBuiltInSampleStreaming() {
        guard let wavURL = repo.bundledSampleWavURL(for: selectedLanguage) else {
            errorMessage = "Bundled sample WAV (\(selectedLanguage.sampleWavResource).wav) was not found."
            return
        }
        Task {
            await runWavStreaming(url: wavURL, sourceLabel: "\(selectedLanguage.sampleWavResource).wav", securityScoped: false)
        }
    }

    func runBuiltInSampleOffline() {
        guard let wavURL = repo.bundledSampleWavURL(for: selectedLanguage) else {
            errorMessage = "Bundled sample WAV (\(selectedLanguage.sampleWavResource).wav) was not found."
            return
        }
        Task {
            await runWavOffline(url: wavURL, sourceLabel: "\(selectedLanguage.sampleWavResource).wav", securityScoped: false)
        }
    }

    @discardableResult
    func runWavStreaming(url: URL, sourceLabel: String, securityScoped: Bool, forceReload: Bool = false) async -> AsrRunOutcome? {
        if isRecordingMic {
            stopLiveMicrophone()
        }
        guard activeModelStatus.isInstalled else {
            errorMessage = "Please install \(selectedLanguage.fullModelId) before running streaming inference."
            showModelManagerSheet = true
            return nil
        }

        let scoped = securityScoped ? url.startAccessingSecurityScopedResource() : false
        defer {
            if scoped {
                url.stopAccessingSecurityScopedResource()
            }
        }

        errorMessage = nil
        isBusy = true
        lastRunSourceLabel = "Stream · \(sourceLabel)"
        statusBanner = "Streaming \(sourceLabel) in 60 ms chunks ..."
        defer { isBusy = false }

        do {
            let loadMs = try await bridge.ensureLoaded(
                modelDir: activeModelStatus.activeDirectory,
                vadURL: repo.bundledVadModelURL(),
                language: selectedLanguage,
                numThreads: threadCount,
                forceReload: forceReload
            )
            telemetry.coldLoadMs = loadMs

            let outcome = try await bridge.runSimulatedStreamingWav(
                fileURL: url,
                language: selectedLanguage
            ) { partial, snap in
                Task { @MainActor in
                    self.transcriptText = partial
                    self.lastRunWasFile = true
                    self.applyIncomingTelemetry(snap)
                }
            }

            transcriptText = outcome.transcript
            lastRunWasFile = true
            applyIncomingTelemetry(outcome.telemetry)
            telemetry.asrCpuCurrentPct = 0.0
            statusBanner = String(
                format: "Streaming complete · %@ · RTF %.4f · TTFT %.1f ms",
                sourceLabel,
                outcome.telemetry.rtf,
                outcome.telemetry.firstTokenMs
            )
            return outcome
        } catch {
            errorMessage = error.localizedDescription
            return nil
        }
    }

    @discardableResult
    func runWavOffline(url: URL, sourceLabel: String, securityScoped: Bool, forceReload: Bool = false) async -> AsrRunOutcome? {
        if isRecordingMic {
            stopLiveMicrophone()
        }
        guard activeModelStatus.isInstalled else {
            errorMessage = "Please install \(selectedLanguage.fullModelId) before running offline transcription."
            showModelManagerSheet = true
            return nil
        }

        let scoped = securityScoped ? url.startAccessingSecurityScopedResource() : false
        defer {
            if scoped {
                url.stopAccessingSecurityScopedResource()
            }
        }

        errorMessage = nil
        isBusy = true
        lastRunSourceLabel = "Offline · \(sourceLabel)"
        statusBanner = "Transcribing \(sourceLabel) offline with Silero VAD ..."
        defer { isBusy = false }

        do {
            let loadMs = try await bridge.ensureLoaded(
                modelDir: activeModelStatus.activeDirectory,
                vadURL: repo.bundledVadModelURL(),
                language: selectedLanguage,
                numThreads: threadCount,
                forceReload: forceReload
            )
            telemetry.coldLoadMs = loadMs

            let outcome = try await bridge.transcribeOfflineWav(fileURL: url, language: selectedLanguage)
            transcriptText = outcome.transcript
            lastRunWasFile = true
            applyIncomingTelemetry(outcome.telemetry)
            telemetry.asrCpuCurrentPct = 0.0
            statusBanner = String(
                format: "Offline complete · %@ · RTF %.4f · Decode %.1f ms",
                sourceLabel,
                outcome.telemetry.rtf,
                outcome.telemetry.decodeMs
            )
            return outcome
        } catch {
            errorMessage = error.localizedDescription
            return nil
        }
    }

    // MARK: - Clipboard & Utilities

    func copyTranscriptToClipboard() {
        guard !transcriptText.isEmpty else { return }
        #if os(macOS)
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(transcriptText, forType: .string)
        #else
        UIPasteboard.general.string = transcriptText
        #endif
        statusBanner = "Copied transcript to clipboard."
    }

    func clearTranscript() {
        transcriptText = ""
        statusBanner = "Transcript cleared."
    }

    // MARK: - Multi-Buffer 48 kHz Stereo Live-Mic Pipeline Regression Test

    private static let expectedZhSampleTranscript =
        "\u{5bfc}\u{81f4}\u{57ce}\u{6295}\u{503a}\u{5238}\u{53d1}\u{884c}\u{4ea7}\u{751f}\u{8f83}\u{9ad8}\u{7684}\u{98ce}\u{9669}\u{6ea2}\u{4ef7}"
    private static let expectedEnSampleTranscript =
        "Hello everyone. Let's review our product launch schedule for tomorrow"

    private static func makeStereo48kTapBuffers(
        fromMono16k samples16k: [Float],
        sliceFrames: AVAudioFrameCount = 2048
    ) throws -> [AVAudioPCMBuffer] {
        guard !samples16k.isEmpty,
              let srcFmt = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 16000, channels: 1, interleaved: false),
              let dstFmt = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 48000, channels: 2, interleaved: false),
              let srcBuf = AVAudioPCMBuffer(pcmFormat: srcFmt, frameCapacity: AVAudioFrameCount(samples16k.count)),
              let upConverter = AVAudioConverter(from: srcFmt, to: dstFmt) else {
            throw AudioCaptureError.converterCreationFailed
        }

        srcBuf.frameLength = AVAudioFrameCount(samples16k.count)
        if let srcCh0 = srcBuf.floatChannelData?[0] {
            samples16k.withUnsafeBufferPointer { ptr in
                if let base = ptr.baseAddress {
                    srcCh0.update(from: base, count: samples16k.count)
                }
            }
        }
        upConverter.channelMap = [0, 0]

        let expected48kFrames = AVAudioFrameCount(samples16k.count * 3 + 256)
        guard let full48k = AVAudioPCMBuffer(pcmFormat: dstFmt, frameCapacity: expected48kFrames) else {
            throw AudioCaptureError.converterCreationFailed
        }

        var fed = false
        var convErr: NSError?
        _ = upConverter.convert(to: full48k, error: &convErr) { _, outStatus in
            if !fed {
                fed = true
                outStatus.pointee = .haveData
                return srcBuf
            } else {
                outStatus.pointee = .endOfStream
                return nil
            }
        }

        guard convErr == nil,
              full48k.frameLength > 0,
              let ch0 = full48k.floatChannelData?[0],
              let ch1 = full48k.floatChannelData?[1] else {
            throw AudioCaptureError.converterCreationFailed
        }

        let totalFrames = Int(full48k.frameLength)
        let step = Int(sliceFrames)
        var slices: [AVAudioPCMBuffer] = []
        var offset = 0
        while offset < totalFrames {
            let count = min(step, totalFrames - offset)
            guard let slice = AVAudioPCMBuffer(pcmFormat: dstFmt, frameCapacity: AVAudioFrameCount(count)),
                  let s0 = slice.floatChannelData?[0],
                  let s1 = slice.floatChannelData?[1] else {
                throw AudioCaptureError.converterCreationFailed
            }
            slice.frameLength = AVAudioFrameCount(count)
            s0.update(from: ch0.advanced(by: offset), count: count)
            s1.update(from: ch1.advanced(by: offset), count: count)
            slices.append(slice)
            offset += count
        }
        return slices
    }

    private func runSingleMicPipelineCase(language: AsrLanguage) async -> MicPipelineCaseReport {
        let cid = "\(language.rawValue)-mic-48k-stereo"
        let expected = (language == .zh) ? Self.expectedZhSampleTranscript : Self.expectedEnSampleTranscript
        selectedLanguage = language
        selectedMode = .streaming
        refreshModelStatuses()

        let st = repo.status(for: language)
        guard st.isInstalled, let sampleURL = repo.bundledSampleWavURL(for: language) else {
            return MicPipelineCaseReport(
                caseId: cid,
                language: language.rawValue,
                sourceSampleRateHz: 48000,
                sourceChannels: 2,
                tapSliceFrames: 2048,
                tapBuffersFed: 0,
                chunks60msEmitted: 0,
                residualSamplesFlushed: 0,
                partialCount: 0,
                distinctPartials: [],
                peakLevel: 0,
                rmsLevel: 0,
                isMutedOrZero: true,
                coldLoadMs: 0,
                firstTokenMs: 0,
                decodeMs: 0,
                audioDurationSec: 0,
                rtf: 0,
                vadSegments: 0,
                expectedTranscript: expected,
                transcript: "Model or bundled sample WAV missing",
                exactTranscriptMatch: false,
                status: "FAIL"
            )
        }

        do {
            let loadMs = try await bridge.ensureLoaded(
                modelDir: st.activeDirectory,
                vadURL: repo.bundledVadModelURL(),
                language: language,
                numThreads: threadCount,
                forceReload: true
            )
            try await bridge.startLiveStream()

            let mono16k = try SherpaMnnBridge.loadAudioMono16k(from: sampleURL)
            let tapSlices = try Self.makeStereo48kTapBuffers(fromMono16k: mono16k, sliceFrames: 2048)

            var capturedCont: AsyncStream<[Float]>.Continuation?
            let chunkStream = AsyncStream<[Float]> { cont in
                capturedCont = cont
            }
            guard let continuation = capturedCont else {
                throw AudioCaptureError.converterCreationFailed
            }

            let bridgeRef = self.bridge
            let chunkSizeRef = 960
            let consumerTask = Task<MicConsumerStats, Never> {
                var fullChunks = 0
                var nonEmptySteps = 0
                var partials: [String] = []
                for await chunk in chunkStream {
                    if chunk.count == chunkSizeRef {
                        fullChunks += 1
                    }
                    let step = await bridgeRef.acceptLiveChunk(chunk)
                    if !step.transcript.isEmpty {
                        nonEmptySteps += 1
                        if partials.last != step.transcript {
                            partials.append(step.transcript)
                        }
                    }
                }
                return MicConsumerStats(
                    chunks60msEmitted: fullChunks,
                    partialCount: nonEmptySteps,
                    distinctPartials: partials
                )
            }

            let simCapture = AudioCaptureService()
            var maxPeak: Float = 0.0
            var maxRms: Float = 0.0
            simCapture.prepareTapPipeline(
                hardwareEngineActive: false,
                onChunk: { chunk in
                    continuation.yield(chunk)
                }
            )

            for slice in tapSlices {
                _ = simCapture.processTapBuffer(slice)
                let m = simCapture.currentMetrics()
                if m.peakLevel > maxPeak { maxPeak = m.peakLevel }
                if m.rmsLevel > maxRms { maxRms = m.rmsLevel }
            }

            let finalMetrics = simCapture.currentMetrics()
            let residual = simCapture.stop()
            if !residual.isEmpty {
                continuation.yield(residual)
            }
            continuation.finish()

            let consumerStats = await consumerTask.value
            let finalOut = await bridge.finishLiveStream()

            self.transcriptText = finalOut.transcript
            self.lastRunWasFile = false
            self.applyIncomingTelemetry(finalOut.telemetry)
            self.telemetry.asrCpuCurrentPct = 0.0

            let normalizedActual = finalOut.transcript.trimmingCharacters(in: .whitespacesAndNewlines)
            let exactMatch = (normalizedActual == expected)
                || (language == .en && normalizedActual == expected + ".")
            let passed = consumerStats.chunks60msEmitted >= 65
                && consumerStats.partialCount > 0
                && !finalMetrics.isMutedOrZero
                && exactMatch

            return MicPipelineCaseReport(
                caseId: cid,
                language: language.rawValue,
                sourceSampleRateHz: 48000,
                sourceChannels: 2,
                tapSliceFrames: 2048,
                tapBuffersFed: tapSlices.count,
                chunks60msEmitted: consumerStats.chunks60msEmitted,
                residualSamplesFlushed: residual.count,
                partialCount: consumerStats.partialCount,
                distinctPartials: consumerStats.distinctPartials,
                peakLevel: maxPeak,
                rmsLevel: maxRms,
                isMutedOrZero: finalMetrics.isMutedOrZero,
                coldLoadMs: loadMs,
                firstTokenMs: finalOut.telemetry.firstTokenMs,
                decodeMs: finalOut.telemetry.decodeMs,
                audioDurationSec: finalOut.telemetry.audioDurationSec,
                rtf: finalOut.telemetry.rtf,
                vadSegments: finalOut.telemetry.vadSegments,
                expectedTranscript: expected,
                transcript: normalizedActual,
                exactTranscriptMatch: exactMatch,
                status: passed ? "PASS" : "FAIL"
            )
        } catch {
            return MicPipelineCaseReport(
                caseId: cid,
                language: language.rawValue,
                sourceSampleRateHz: 48000,
                sourceChannels: 2,
                tapSliceFrames: 2048,
                tapBuffersFed: 0,
                chunks60msEmitted: 0,
                residualSamplesFlushed: 0,
                partialCount: 0,
                distinctPartials: [],
                peakLevel: 0,
                rmsLevel: 0,
                isMutedOrZero: true,
                coldLoadMs: 0,
                firstTokenMs: 0,
                decodeMs: 0,
                audioDurationSec: 0,
                rtf: 0,
                vadSegments: 0,
                expectedTranscript: expected,
                transcript: error.localizedDescription,
                exactTranscriptMatch: false,
                status: "FAIL"
            )
        }
    }

    // MARK: - Deterministic CLI / Simulator E2E Verification Hook

    private static func readOption(flag: String, envKey: String) -> String? {
        let args = CommandLine.arguments
        if let idx = args.firstIndex(of: flag), idx + 1 < args.count {
            let v = args[idx + 1].trimmingCharacters(in: .whitespacesAndNewlines)
            if !v.isEmpty { return v }
        }
        if let ev = ProcessInfo.processInfo.environment[envKey]?.trimmingCharacters(in: .whitespacesAndNewlines),
           !ev.isEmpty {
            return ev
        }
        return nil
    }

    private func runAutomationIfRequested() async -> Bool {
        let zipZh = Self.readOption(flag: "--vn-import-zip-zh", envKey: "VN_IMPORT_ZIP_ZH")
        let zipEn = Self.readOption(flag: "--vn-import-zip-en", envKey: "VN_IMPORT_ZIP_EN")
        let runSpec = Self.readOption(flag: "--vn-run", envKey: "VN_RUN")
        let micTestReportPath = Self.readOption(flag: "--vn-test-mic-pipeline", envKey: "VN_TEST_MIC_PIPELINE")
        let displayCase = Self.readOption(flag: "--vn-display-case", envKey: "VN_DISPLAY_CASE")
        let reportPath = Self.readOption(flag: "--vn-report", envKey: "VN_REPORT")
        let screenshotPath = Self.readOption(flag: "--vn-screenshot", envKey: "VN_SCREENSHOT")
        let screenshotModelsPath = Self.readOption(flag: "--vn-screenshot-models", envKey: "VN_SCREENSHOT_MODELS")
        let openModelsOpt = Self.readOption(flag: "--vn-open-models", envKey: "VN_OPEN_MODELS")
        let threadsOpt = Self.readOption(flag: "--vn-threads", envKey: "VN_THREADS")
        let stayOpenOpt = Self.readOption(flag: "--vn-stay-open", envKey: "VN_STAY_OPEN")

        guard zipZh != nil
                || zipEn != nil
                || runSpec != nil
                || micTestReportPath != nil
                || screenshotPath != nil
                || screenshotModelsPath != nil
                || openModelsOpt != nil else {
            return false
        }

        if let tStr = threadsOpt, let tVal = Int(tStr), [1, 2, 4, 8].contains(tVal) {
            self.threadCount = tVal
        }

        try? await Task.sleep(nanoseconds: 150_000_000)
        await bridge.recordUiBaselineIfUnloaded(vn_mach_phys_footprint_mb())
        await pollSystemTelemetryTick()

        do {
            if let zPath = zipZh {
                _ = try repo.importZipArchive(from: URL(fileURLWithPath: zPath), for: .zh, securityScoped: false)
            }
            if let ePath = zipEn {
                _ = try repo.importZipArchive(from: URL(fileURLWithPath: ePath), for: .en, securityScoped: false)
            }
            refreshModelStatuses()
        } catch {
            errorMessage = "Automation ZIP import error: \(error.localizedDescription)"
        }

        if let micReportFile = micTestReportPath {
            let zhMic = await runSingleMicPipelineCase(language: .zh)
            let enMic = await runSingleMicPipelineCase(language: .en)
            let micCases: [String: MicPipelineCaseReport] = [
                zhMic.caseId: zhMic,
                enMic.caseId: enMic
            ]
            let micAllPassed = micCases.values.allSatisfy { $0.status == "PASS" }
            #if os(macOS)
            let plat = "macOS"
            #else
            let plat = "iOS"
            #endif
            let micSuite = MicPipelineSuiteReport(
                appName: "VoxNexus OpenASR",
                bundleId: Bundle.main.bundleIdentifier ?? "ai.voxnexus.openasr",
                platform: plat,
                version: "0.1.0",
                testName: "48kHz-2ch-2048frame-live-mic-pipeline",
                threads: threadCount,
                generatedAtIso8601: ISO8601DateFormatter().string(from: Date()),
                allPassed: micAllPassed,
                cases: micCases
            )
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            if let jsonData = try? encoder.encode(micSuite) {
                let outURL = URL(fileURLWithPath: micReportFile)
                try? FileManager.default.createDirectory(at: outURL.deletingLastPathComponent(), withIntermediateDirectories: true)
                try? jsonData.write(to: outURL, options: .atomic)
            }
            if runSpec == nil && screenshotPath == nil && screenshotModelsPath == nil && openModelsOpt == nil {
                if let stayStr = stayOpenOpt, let staySec = Double(stayStr), staySec > 0 {
                    try? await Task.sleep(nanoseconds: UInt64(staySec * 1_000_000_000))
                }
                exit(micAllPassed ? 0 : 1)
            }
        }

        let requestedCases: [String]
        switch (runSpec ?? "").lowercased() {
        case "all":
            requestedCases = ["zh-stream", "zh-offline", "en-stream", "en-offline"]
        case "":
            requestedCases = []
        default:
            requestedCases = (runSpec ?? "")
                .split(separator: ",")
                .map { $0.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() }
                .filter { !$0.isEmpty }
        }

        var caseReports: [String: E2ECaseReport] = [:]

        for cid in requestedCases {
            let isEn = cid.hasPrefix("en")
            let isOffline = cid.hasSuffix("offline")
            let lang: AsrLanguage = isEn ? .en : .zh
            let mode: AsrMode = isOffline ? .offline : .streaming

            selectedLanguage = lang
            selectedMode = mode
            refreshModelStatuses()

            guard let sampleURL = repo.bundledSampleWavURL(for: lang) else { continue }
            let forceCold = (cid == "zh-stream" || cid == "en-stream" || requestedCases.count == 1)

            let outcome: AsrRunOutcome?
            if isOffline {
                outcome = await runWavOffline(
                    url: sampleURL,
                    sourceLabel: "\(lang.sampleWavResource).wav",
                    securityScoped: false,
                    forceReload: forceCold
                )
            } else {
                outcome = await runWavStreaming(
                    url: sampleURL,
                    sourceLabel: "\(lang.sampleWavResource).wav",
                    securityScoped: false,
                    forceReload: forceCold
                )
            }

            let st = repo.status(for: lang)
            if let out = outcome, !out.transcript.isEmpty {
                caseReports[cid] = E2ECaseReport(
                    caseId: cid,
                    language: lang.rawValue,
                    mode: mode.rawValue,
                    status: "PASS",
                    coldLoadMs: out.telemetry.coldLoadMs,
                    firstTokenMs: out.telemetry.firstTokenMs,
                    decodeMs: out.telemetry.decodeMs,
                    audioDurationSec: out.telemetry.audioDurationSec,
                    rtf: out.telemetry.rtf,
                    asrMemAvgMb: out.telemetry.asrMemAvgMb,
                    asrMemPeakMb: out.telemetry.asrMemPeakMb,
                    uiShellMb: out.telemetry.uiShellMb,
                    physFootprintMb: out.telemetry.physFootprintMb,
                    asrCpuAvgPct: out.telemetry.asrCpuAvgPct,
                    asrCpuPeakPct: out.telemetry.asrCpuPeakPct,
                    sysCpuOtherPct: self.telemetry.sysCpuOtherPct,
                    sysLogicalCores: out.telemetry.sysLogicalCores,
                    sysMemUsedGb: out.telemetry.sysMemUsedGb,
                    sysMemTotalGb: out.telemetry.sysMemTotalGb,
                    cpuPercent: out.telemetry.cpuPercent,
                    vadSegments: out.telemetry.vadSegments,
                    licensePresent: st.hasLicense,
                    noticePresent: st.hasNotice,
                    transcript: out.transcript
                )
            } else {
                caseReports[cid] = E2ECaseReport(
                    caseId: cid,
                    language: lang.rawValue,
                    mode: mode.rawValue,
                    status: "FAIL",
                    coldLoadMs: 0,
                    firstTokenMs: 0,
                    decodeMs: 0,
                    audioDurationSec: 0,
                    rtf: 0,
                    asrMemAvgMb: 0,
                    asrMemPeakMb: 0,
                    uiShellMb: 0,
                    physFootprintMb: vn_mach_phys_footprint_mb(),
                    asrCpuAvgPct: 0,
                    asrCpuPeakPct: 0,
                    sysCpuOtherPct: 0,
                    sysLogicalCores: Int(vn_sys_logical_cores()),
                    sysMemUsedGb: 0,
                    sysMemTotalGb: 0,
                    cpuPercent: 0,
                    vadSegments: 0,
                    licensePresent: st.hasLicense,
                    noticePresent: st.hasNotice,
                    transcript: errorMessage ?? ""
                )
            }
        }

        // Restore specific case onto screen if requested for clean screenshot capture
        if let disp = displayCase?.lowercased(), disp != requestedCases.last {
            let isEn = disp.hasPrefix("en")
            let isOffline = disp.hasSuffix("offline")
            let lang: AsrLanguage = isEn ? .en : .zh
            selectedLanguage = lang
            selectedMode = isOffline ? .offline : .streaming
            if let sampleURL = repo.bundledSampleWavURL(for: lang) {
                if isOffline {
                    _ = await runWavOffline(url: sampleURL, sourceLabel: "\(lang.sampleWavResource).wav", securityScoped: false)
                } else {
                    _ = await runWavStreaming(url: sampleURL, sourceLabel: "\(lang.sampleWavResource).wav", securityScoped: false)
                }
            }
        }

        if let repFile = reportPath {
            #if os(macOS)
            let plat = "macOS"
            #else
            let plat = "iOS"
            #endif
            let allPass = !caseReports.isEmpty && caseReports.values.allSatisfy { $0.status == "PASS" && $0.licensePresent && $0.noticePresent }
            let suite = E2ESuiteReport(
                appName: "VoxNexus OpenASR",
                bundleId: Bundle.main.bundleIdentifier ?? "ai.voxnexus.openasr",
                platform: plat,
                version: "0.1.0",
                threads: threadCount,
                generatedAtIso8601: ISO8601DateFormatter().string(from: Date()),
                allPassed: allPass,
                cases: caseReports
            )
            let encoder = JSONEncoder()
            encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
            if let jsonData = try? encoder.encode(suite) {
                let outURL = URL(fileURLWithPath: repFile)
                try? FileManager.default.createDirectory(at: outURL.deletingLastPathComponent(), withIntermediateDirectories: true)
                try? jsonData.write(to: outURL, options: .atomic)
            }
        }

        // Allow SwiftUI render pass to settle before capturing window bitmap or exiting
        try? await Task.sleep(nanoseconds: 450_000_000)

        #if os(macOS)
        if let shotPath = screenshotPath {
            captureMacWindowPNG(to: URL(fileURLWithPath: shotPath))
        }
        #endif

        if screenshotModelsPath != nil || openModelsOpt == "1" {
            #if os(macOS)
            if let win = NSApplication.shared.windows.first(where: { $0.sheetParent == nil }) {
                win.setContentSize(NSSize(width: 960, height: 760))
            }
            #endif
            showModelManagerSheet = true
            try? await Task.sleep(nanoseconds: 700_000_000)
            #if os(macOS)
            if let modelsShotPath = screenshotModelsPath {
                captureMacWindowPNG(to: URL(fileURLWithPath: modelsShotPath))
            }
            #endif
        }

        if let stayStr = stayOpenOpt, let staySec = Double(stayStr) {
            if staySec > 0 {
                try? await Task.sleep(nanoseconds: UInt64(staySec * 1_000_000_000))
            }
            exit(0)
        }
        return true
    }

    #if os(macOS)
    private func captureMacWindowPNG(to outputURL: URL) {
        NSApplication.shared.activate(ignoringOtherApps: true)
        guard let window = NSApplication.shared.windows.first(where: { $0.isVisible && $0.sheetParent == nil })
                ?? NSApplication.shared.windows.first(where: { $0.sheetParent == nil })
                ?? NSApplication.shared.windows.first,
              let contentView = window.contentView else {
            return
        }
        window.displayIfNeeded()
        contentView.layoutSubtreeIfNeeded()
        let bounds = contentView.bounds
        guard bounds.width > 10, bounds.height > 10,
              let rep = contentView.bitmapImageRepForCachingDisplay(in: bounds) else {
            return
        }
        contentView.cacheDisplay(in: bounds, to: rep)

        if let sheetWindow = window.attachedSheet,
           let sheetView = sheetWindow.contentView {
            sheetWindow.displayIfNeeded()
            sheetView.layoutSubtreeIfNeeded()
            let sBounds = sheetView.bounds
            if sBounds.width > 10, sBounds.height > 10,
               let sheetRep = sheetView.bitmapImageRepForCachingDisplay(in: sBounds),
               let ctx = NSGraphicsContext(bitmapImageRep: rep) {
                sheetView.cacheDisplay(in: sBounds, to: sheetRep)
                NSGraphicsContext.saveGraphicsState()
                NSGraphicsContext.current = ctx

                NSColor(calibratedWhite: 0.02, alpha: 0.54).setFill()
                NSBezierPath(rect: bounds).fill()

                let sx = max(12.0, (bounds.width - sBounds.width) * 0.5)
                let sy = max(12.0, (bounds.height - sBounds.height) * 0.5)
                let sheetRect = NSRect(x: sx, y: sy, width: sBounds.width, height: sBounds.height)
                let rounded = NSBezierPath(roundedRect: sheetRect, xRadius: 14, yRadius: 14)

                NSGraphicsContext.saveGraphicsState()
                let shadow = NSShadow()
                shadow.shadowOffset = NSSize(width: 0, height: -10)
                shadow.shadowBlurRadius = 28
                shadow.shadowColor = NSColor(calibratedWhite: 0.0, alpha: 0.72)
                shadow.set()
                NSColor(calibratedRed: 11.0 / 255.0, green: 18.0 / 255.0, blue: 32.0 / 255.0, alpha: 1.0).setFill()
                rounded.fill()
                NSGraphicsContext.restoreGraphicsState()

                NSGraphicsContext.saveGraphicsState()
                rounded.addClip()
                sheetRep.draw(in: sheetRect)
                NSGraphicsContext.restoreGraphicsState()

                NSColor(calibratedRed: 43.0 / 255.0, green: 61.0 / 255.0, blue: 94.0 / 255.0, alpha: 0.95).setStroke()
                rounded.lineWidth = 1.5
                rounded.stroke()

                NSGraphicsContext.restoreGraphicsState()
            }
        }

        guard let pngData = rep.representation(using: .png, properties: [:]) else {
            return
        }
        try? FileManager.default.createDirectory(at: outputURL.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? pngData.write(to: outputURL, options: .atomic)
    }
    #endif
}
