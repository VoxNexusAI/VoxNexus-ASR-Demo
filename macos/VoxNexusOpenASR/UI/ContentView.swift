// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

import SwiftUI

#if os(macOS)
import AppKit
#else
import UIKit
#endif

enum BrandPalette {
    static let bgCanvas = Color(red: 11 / 255, green: 18 / 255, blue: 32 / 255)
    static let cardBg = Color(red: 19 / 255, green: 29 / 255, blue: 48 / 255)
    static let cardElevated = Color(red: 25 / 255, green: 38 / 255, blue: 62 / 255)
    static let cardBorder = Color(red: 43 / 255, green: 61 / 255, blue: 94 / 255)
    static let textPrimary = Color(red: 244 / 255, green: 247 / 255, blue: 252 / 255)
    static let textSecondary = Color(red: 162 / 255, green: 178 / 255, blue: 204 / 255)
    static let accentCyan = Color(red: 9 / 255, green: 213 / 255, blue: 238 / 255)
    static let accentBlue = Color(red: 37 / 255, green: 132 / 255, blue: 255 / 255)
    static let accentViolet = Color(red: 120 / 255, green: 68 / 255, blue: 255 / 255)
    static let okGreen = Color(red: 16 / 255, green: 185 / 255, blue: 129 / 255)
    static let warnAmber = Color(red: 245 / 255, green: 158 / 255, blue: 11 / 255)
    static let dangerRed = Color(red: 239 / 255, green: 68 / 255, blue: 68 / 255)
}

struct BrandLogoImage: View {
    let height: CGFloat

    var body: some View {
        #if os(macOS)
        if let url = Bundle.main.url(forResource: "voxnexus-logo-dark", withExtension: "png"),
           let nsImg = NSImage(contentsOf: url) {
            Image(nsImage: nsImg)
                .resizable()
                .interpolation(.high)
                .scaledToFit()
                .frame(height: height)
        } else {
            Image(systemName: "waveform.circle.fill")
                .font(.system(size: height))
                .foregroundStyle(BrandPalette.accentCyan)
        }
        #else
        if let path = Bundle.main.path(forResource: "voxnexus-logo-dark", ofType: "png"),
           let uiImg = UIImage(contentsOfFile: path) {
            Image(uiImage: uiImg)
                .resizable()
                .interpolation(.high)
                .scaledToFit()
                .frame(height: height)
        } else {
            Image(systemName: "waveform.circle.fill")
                .font(.system(size: height))
                .foregroundStyle(BrandPalette.accentCyan)
        }
        #endif
    }
}

struct ContentView: View {
    @EnvironmentObject var vm: AppViewModel

    var body: some View {
        ZStack {
            BrandPalette.bgCanvas.ignoresSafeArea()

            #if os(macOS)
            macOSDesktopLayout
            #else
            iOSMobileLayout
            #endif
        }
        .preferredColorScheme(.dark)
        .onAppear {
            vm.onAppearStartup()
        }
        .sheet(isPresented: $vm.showModelManagerSheet) {
            ModelManagerSheet()
                .environmentObject(vm)
        }
        .sheet(isPresented: $vm.showLegalSheet) {
            LegalPrivacySheet()
                .environmentObject(vm)
        }
        #if !os(macOS)
        .fileImporter(
            isPresented: $vm.showFileImporter,
            allowedContentTypes: vm.activeImportPurpose.allowedTypes,
            allowsMultipleSelection: vm.activeImportPurpose.allowsMultipleSelection
        ) { result in
            vm.handleFileImportResult(result)
        }
        #endif
    }

    // MARK: - macOS Desktop Layout

    private var macOSDesktopLayout: some View {
        VStack(spacing: 14) {
            macHeaderBar
            controlsCard(isCompact: false)
            actionBarCard(isCompact: false)
            telemetryGrid(columns: 4)
            transcriptCard(minHeight: 210)
            footerStatusStrip
        }
        .padding(20)
        .frame(minWidth: 880, minHeight: 650)
    }

    private var macHeaderBar: some View {
        HStack(spacing: 12) {
            BrandLogoImage(height: 28)

            VStack(alignment: .leading, spacing: 1) {
                HStack(spacing: 8) {
                    Text("VoxNexus OpenASR")
                        .font(.system(size: 19, weight: .bold))
                        .foregroundStyle(BrandPalette.textPrimary)

                    Text("v0.1.0 · MNN 3.6.2")
                        .font(.system(size: 11, weight: .semibold, design: .monospaced))
                        .foregroundStyle(BrandPalette.accentCyan)
                        .padding(.horizontal, 8)
                        .padding(.vertical, 3)
                        .background(BrandPalette.accentCyan.opacity(0.14), in: Capsule())
                }
                Text("100% On-Device Streaming & Offline ASR · Silero VAD")
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundStyle(BrandPalette.textSecondary)
                    .lineLimit(1)
            }

            Spacer()

            modelStatusPill

            Button {
                vm.showModelManagerSheet = true
            } label: {
                Label("Manage Models", systemImage: "square.and.arrow.down")
                    .font(.system(size: 12.5, weight: .semibold))
                    .padding(.horizontal, 12)
                    .padding(.vertical, 7)
                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 8))
                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(BrandPalette.cardBorder, lineWidth: 1))
            }
            .buttonStyle(.plain)
            .foregroundStyle(BrandPalette.textPrimary)

            Button {
                vm.showLegalSheet = true
            } label: {
                Label("Licenses & Privacy", systemImage: "checkmark.shield")
                    .font(.system(size: 12.5, weight: .semibold))
                    .padding(.horizontal, 12)
                    .padding(.vertical, 7)
                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 8))
                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(BrandPalette.cardBorder, lineWidth: 1))
            }
            .buttonStyle(.plain)
            .foregroundStyle(BrandPalette.textSecondary)
        }
    }

    // MARK: - iOS Portrait Layout

    private var iOSMobileLayout: some View {
        ScrollView(.vertical, showsIndicators: false) {
            VStack(spacing: 12) {
                iOSHeaderBar
                controlsCard(isCompact: true)
                actionBarCard(isCompact: true)
                telemetryGrid(columns: 2)
                transcriptCard(minHeight: 195)
                footerStatusStrip
            }
            .padding(.horizontal, 14)
            .padding(.top, 8)
            .padding(.bottom, 20)
        }
    }

    private var iOSHeaderBar: some View {
        VStack(spacing: 8) {
            HStack(spacing: 8) {
                BrandLogoImage(height: 22)
                Text("VoxNexus OpenASR")
                    .font(.system(size: 17, weight: .bold))
                    .foregroundStyle(BrandPalette.textPrimary)
                    .lineLimit(1)
                Spacer()
                Text("v0.1.0")
                    .font(.system(size: 11, weight: .semibold, design: .monospaced))
                    .foregroundStyle(BrandPalette.accentCyan)
                    .padding(.horizontal, 7)
                    .padding(.vertical, 3)
                    .background(BrandPalette.accentCyan.opacity(0.14), in: Capsule())
            }

            HStack(spacing: 8) {
                modelStatusPill
                Spacer()
                Button {
                    vm.showModelManagerSheet = true
                } label: {
                    Label("Models", systemImage: "square.and.arrow.down")
                        .font(.system(size: 12, weight: .semibold))
                        .padding(.horizontal, 10)
                        .padding(.vertical, 6)
                        .background(BrandPalette.cardElevated, in: Capsule())
                        .overlay(Capsule().stroke(BrandPalette.cardBorder, lineWidth: 1))
                }
                .buttonStyle(.plain)
                .foregroundStyle(BrandPalette.textPrimary)
                .disabled(vm.isConfigLocked || vm.isDownloadingModel)
                .opacity((vm.isConfigLocked || vm.isDownloadingModel) ? 0.52 : 1.0)

                Button {
                    vm.showLegalSheet = true
                } label: {
                    Label("Privacy", systemImage: "checkmark.shield")
                        .font(.system(size: 12, weight: .semibold))
                        .padding(.horizontal, 10)
                        .padding(.vertical, 6)
                        .background(BrandPalette.cardElevated, in: Capsule())
                        .overlay(Capsule().stroke(BrandPalette.cardBorder, lineWidth: 1))
                }
                .buttonStyle(.plain)
                .foregroundStyle(BrandPalette.textSecondary)
            }
        }
    }

    // MARK: - Shared Subviews

    private var modelStatusPill: some View {
        let installed = vm.activeModelStatus.isInstalled
        let dotColor = installed ? BrandPalette.okGreen : BrandPalette.warnAmber
        let label = installed
            ? "Ready · \(vm.selectedLanguage == .zh ? "ZH 28M" : "EN 24M")"
            : "Not Installed"

        return HStack(spacing: 6) {
            Circle()
                .fill(dotColor)
                .frame(width: 7, height: 7)
            Text(label)
                .font(.system(size: 11.5, weight: .semibold))
                .foregroundStyle(installed ? BrandPalette.okGreen : BrandPalette.warnAmber)
                .lineLimit(1)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 5)
        .background(dotColor.opacity(0.13), in: Capsule())
        .overlay(Capsule().stroke(dotColor.opacity(0.35), lineWidth: 1))
    }

    private func controlsCard(isCompact: Bool) -> some View {
        VStack(spacing: 10) {
            // Language selector row
            HStack(spacing: 8) {
                ForEach(AsrLanguage.allCases) { lang in
                    let isSelected = vm.selectedLanguage == lang
                    let installed = (lang == .zh ? vm.zhStatus : vm.enStatus).isInstalled
                    Button {
                        vm.selectedLanguage = lang
                    } label: {
                        HStack(spacing: 6) {
                            Circle()
                                .fill(installed ? BrandPalette.okGreen : BrandPalette.warnAmber)
                                .frame(width: 6, height: 6)
                            Text(lang.shortTitle)
                                .font(.system(size: isCompact ? 12.5 : 13, weight: .semibold))
                                .lineLimit(1)
                        }
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 8)
                        .background(
                            isSelected
                                ? LinearGradient(
                                    colors: [BrandPalette.accentBlue.opacity(0.32), BrandPalette.accentViolet.opacity(0.28)],
                                    startPoint: .leading,
                                    endPoint: .trailing
                                )
                                : LinearGradient(
                                    colors: [BrandPalette.cardElevated, BrandPalette.cardElevated],
                                    startPoint: .leading,
                                    endPoint: .trailing
                                ),
                            in: RoundedRectangle(cornerRadius: 8)
                        )
                        .overlay(
                            RoundedRectangle(cornerRadius: 8)
                                .stroke(isSelected ? BrandPalette.accentCyan.opacity(0.8) : BrandPalette.cardBorder, lineWidth: 1)
                        )
                    }
                    .buttonStyle(.plain)
                    .foregroundStyle(isSelected ? BrandPalette.textPrimary : BrandPalette.textSecondary)
                    .disabled(vm.isConfigLocked)
                    .opacity(vm.isConfigLocked ? 0.52 : 1.0)
                }
            }

            // Mode + Threads row
            HStack(spacing: isCompact ? 6 : 8) {
                HStack(spacing: isCompact ? 5 : 6) {
                    ForEach(AsrMode.allCases) { mode in
                        let active = vm.selectedMode == mode
                        let modeLabel = (isCompact && mode == .streaming) ? "Stream (60ms)" : mode.title
                        Button {
                            vm.selectedMode = mode
                        } label: {
                            Text(modeLabel)
                                .font(.system(size: isCompact ? 11.5 : 12.5, weight: .semibold))
                                .lineLimit(1)
                                .minimumScaleFactor(0.82)
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 7)
                                .background(
                                    active ? BrandPalette.accentCyan.opacity(0.20) : BrandPalette.cardElevated,
                                    in: RoundedRectangle(cornerRadius: 7)
                                )
                                .overlay(
                                    RoundedRectangle(cornerRadius: 7)
                                        .stroke(active ? BrandPalette.accentCyan : BrandPalette.cardBorder, lineWidth: 1)
                                )
                        }
                        .buttonStyle(.plain)
                        .foregroundStyle(active ? BrandPalette.accentCyan : BrandPalette.textSecondary)
                        .disabled(vm.isConfigLocked)
                        .opacity(vm.isConfigLocked ? 0.52 : 1.0)
                    }
                }
                .frame(maxWidth: .infinity)

                HStack(spacing: isCompact ? 3.5 : 4) {
                    HStack(spacing: 2.5) {
                        if vm.isConfigLocked {
                            Image(systemName: "lock.fill")
                                .font(.system(size: isCompact ? 9 : 9.5, weight: .bold))
                                .foregroundStyle(BrandPalette.warnAmber)
                        }
                        Text("CPU:")
                            .font(.system(size: isCompact ? 10.5 : 11, weight: .medium))
                            .foregroundStyle(BrandPalette.textSecondary)
                            .lineLimit(1)
                            .fixedSize(horizontal: true, vertical: false)
                    }
                    ForEach([1, 2, 4], id: \.self) { t in
                        let active = vm.threadCount == t
                        Button {
                            vm.selectThreadCount(t)
                        } label: {
                            Text("\(t)T")
                                .font(.system(size: isCompact ? 11 : 11.5, weight: .bold, design: .monospaced))
                                .padding(.horizontal, isCompact ? 6.5 : 9)
                                .padding(.vertical, 6)
                                .background(
                                    active ? BrandPalette.accentBlue.opacity(0.30) : BrandPalette.cardElevated,
                                    in: RoundedRectangle(cornerRadius: 6)
                                )
                                .overlay(
                                    RoundedRectangle(cornerRadius: 6)
                                        .stroke(active ? BrandPalette.accentBlue : BrandPalette.cardBorder, lineWidth: 1)
                                )
                        }
                        .buttonStyle(.plain)
                        .foregroundStyle(active ? BrandPalette.textPrimary : BrandPalette.textSecondary)
                        .disabled(vm.isConfigLocked)
                        .opacity(vm.isConfigLocked ? 0.42 : 1.0)
                        #if os(macOS)
                        .help(vm.isConfigLocked ? "Stop recording or wait for transcription to complete before changing CPU threads." : "Run ASR engine with \(t) CPU thread\(t > 1 ? "s" : "")")
                        #endif
                    }
                }
            }
        }
        .padding(12)
        .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 12))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(BrandPalette.cardBorder, lineWidth: 1))
    }

    private func actionBarCard(isCompact: Bool) -> some View {
        Group {
            if vm.selectedMode == .streaming {
                if isCompact {
                    VStack(spacing: 8) {
                        liveMicButton
                        HStack(spacing: 8) {
                            streamSampleButton
                            streamCustomWavButton
                        }
                    }
                } else {
                    HStack(spacing: 10) {
                        liveMicButton
                        streamSampleButton
                        streamCustomWavButton
                    }
                }
            } else {
                if isCompact {
                    HStack(spacing: 8) {
                        offlineSampleButton
                        offlineCustomWavButton
                    }
                } else {
                    HStack(spacing: 10) {
                        offlineSampleButton
                        offlineCustomWavButton
                    }
                }
            }
        }
        .padding(12)
        .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 12))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(BrandPalette.cardBorder, lineWidth: 1))
    }

    private var liveMicButton: some View {
        Button {
            vm.toggleLiveMicrophone()
        } label: {
            HStack(spacing: 7) {
                Image(systemName: vm.isRecordingMic ? "stop.circle.fill" : "mic.fill")
                    .font(.system(size: 14, weight: .bold))
                Text(vm.isRecordingMic ? "Stop Mic" : "Start Live Mic")
                    .font(.system(size: 13, weight: .bold))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(
                vm.isRecordingMic
                    ? LinearGradient(colors: [BrandPalette.dangerRed, BrandPalette.dangerRed.opacity(0.8)], startPoint: .leading, endPoint: .trailing)
                    : LinearGradient(colors: [BrandPalette.accentCyan.opacity(0.85), BrandPalette.accentBlue], startPoint: .leading, endPoint: .trailing),
                in: RoundedRectangle(cornerRadius: 9)
            )
            .foregroundStyle(vm.isRecordingMic ? Color.white : Color(red: 6 / 255, green: 12 / 255, blue: 24 / 255))
        }
        .buttonStyle(.plain)
        .disabled(vm.isBusy && !vm.isRecordingMic)
    }

    private var streamSampleButton: some View {
        Button {
            vm.runBuiltInSampleStreaming()
        } label: {
            HStack(spacing: 6) {
                Image(systemName: "waveform")
                    .font(.system(size: 13, weight: .semibold))
                Text("Sample (4.0s)")
                    .font(.system(size: 12.5, weight: .semibold))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 9))
            .overlay(RoundedRectangle(cornerRadius: 9).stroke(BrandPalette.accentCyan.opacity(0.45), lineWidth: 1))
            .foregroundStyle(BrandPalette.textPrimary)
        }
        .buttonStyle(.plain)
        .disabled(vm.isBusy || vm.isRecordingMic)
    }

    private var streamCustomWavButton: some View {
        Button {
            vm.presentFileImporter(for: .customAudioStreaming)
        } label: {
            HStack(spacing: 6) {
                Image(systemName: "doc.badge.plus")
                    .font(.system(size: 13, weight: .semibold))
                Text("Stream WAV...")
                    .font(.system(size: 12.5, weight: .semibold))
                    .lineLimit(1)
            }
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 9))
            .overlay(RoundedRectangle(cornerRadius: 9).stroke(BrandPalette.cardBorder, lineWidth: 1))
            .foregroundStyle(BrandPalette.textSecondary)
        }
        .buttonStyle(.plain)
        .disabled(vm.isBusy || vm.isRecordingMic)
    }

    private var offlineSampleButton: some View {
        #if os(macOS)
        let sampleTitle = "Transcribe Sample (4.0s)"
        #else
        let sampleTitle = "Run Sample (4.0s)"
        #endif
        return Button {
            vm.runBuiltInSampleOffline()
        } label: {
            HStack(spacing: 6) {
                Image(systemName: "bolt.horizontal.fill")
                    .font(.system(size: 13, weight: .bold))
                Text(sampleTitle)
                    .font(.system(size: 12.5, weight: .bold))
                    .lineLimit(1)
                    .minimumScaleFactor(0.84)
            }
            .padding(.horizontal, 8)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(
                LinearGradient(colors: [BrandPalette.accentCyan.opacity(0.85), BrandPalette.accentBlue], startPoint: .leading, endPoint: .trailing),
                in: RoundedRectangle(cornerRadius: 9)
            )
            .foregroundStyle(Color(red: 6 / 255, green: 12 / 255, blue: 24 / 255))
        }
        .buttonStyle(.plain)
        .disabled(vm.isBusy)
    }

    private var offlineCustomWavButton: some View {
        Button {
            vm.presentFileImporter(for: .customAudioOffline)
        } label: {
            HStack(spacing: 6) {
                Image(systemName: "folder")
                    .font(.system(size: 13, weight: .semibold))
                Text("Select WAV File...")
                    .font(.system(size: 12.5, weight: .semibold))
                    .lineLimit(1)
                    .minimumScaleFactor(0.84)
            }
            .padding(.horizontal, 8)
            .frame(maxWidth: .infinity)
            .padding(.vertical, 10)
            .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 9))
            .overlay(RoundedRectangle(cornerRadius: 9).stroke(BrandPalette.cardBorder, lineWidth: 1))
            .foregroundStyle(BrandPalette.textPrimary)
        }
        .buttonStyle(.plain)
        .disabled(vm.isBusy)
    }

    // MARK: - 4-Metric Telemetry HUD

    private func telemetryGrid(columns: Int) -> some View {
        let gridItems = Array(repeating: GridItem(.flexible(), spacing: 10), count: columns)
        let latencyTitle = vm.selectedMode == .streaming ? "FIRST TOKEN (TTFT)" : "DECODE LATENCY"
        let latencyVal = vm.selectedMode == .streaming ? vm.telemetry.firstTokenMs : vm.telemetry.decodeMs

        let speedBadge: String? = vm.telemetry.rtf > 0.0001
            ? String(format: "%.1fx RT", 1.0 / vm.telemetry.rtf)
            : nil
        let rtfPrimaryDetail = vm.telemetry.decodeMs > 0.0
            ? String(format: "Compute %.1f ms / %.1f s", vm.telemetry.decodeMs, vm.telemetry.audioDurationSec)
            : "ASR Compute / Audio"
        let rtfBaselineDetail = String(format: "Cold Load: %.1f ms", vm.telemetry.coldLoadMs)

        let latencyBadge: String? = vm.selectedMode == .streaming ? "60ms" : "VAD"
        let latencyPrimaryDetail = vm.selectedMode == .streaming
            ? String(format: "Total Compute: %.1f ms", vm.telemetry.decodeMs)
            : "VAD + Segment Decode"
        let latencyBaselineDetail = "Silero VAD: \(vm.telemetry.vadSegments) seg"

        // Memory card (ASR-isolated vs System RAM)
        let memBadge: String = vm.isRecordingMic
            ? "LIVE"
            : (vm.telemetry.hasRunStats ? (vm.lastRunWasFile ? "FILE AVG" : "MIC") : "IDLE")
        let memHeadlineVal: Double = (vm.telemetry.hasRunStats && vm.lastRunWasFile && !vm.isRecordingMic)
            ? vm.telemetry.asrMemAvgMb
            : vm.telemetry.asrMemCurrentMb
        let memPrimaryDetail: String = vm.telemetry.hasRunStats
            ? String(format: "ASR Avg %.1f · Peak %.1f MB", vm.telemetry.asrMemAvgMb, vm.telemetry.asrMemPeakMb)
            : (vm.telemetry.asrMemCurrentMb > 0.1
                ? "ASR Model Resident (Idle)"
                : (vm.activeModelStatus.isInstalled ? "ASR Standby (Loading...)" : "No ASR Model Installed"))
        let sysMemPct: Double = vm.telemetry.sysMemTotalGb > 0.0
            ? (vm.telemetry.sysMemUsedGb * 100.0 / vm.telemetry.sysMemTotalGb)
            : 0.0
        let memSystemDetail = String(
            format: "Sys %.1f/%.0f GB (%.0f%%) · UI %.0fM",
            vm.telemetry.sysMemUsedGb,
            vm.telemetry.sysMemTotalGb,
            sysMemPct,
            vm.telemetry.uiShellMb
        )

        // CPU card (ASR-isolated vs System Other CPU, both normalized to 0-100% of machine)
        let cpuBadge: String = vm.isRecordingMic
            ? "LIVE \(vm.threadCount)T"
            : (vm.telemetry.hasRunStats && vm.lastRunWasFile ? "AVG \(vm.threadCount)T" : "\(vm.threadCount)T")
        let cpuHeadlineVal: Double = vm.isRecordingMic
            ? vm.telemetry.asrCpuCurrentPct
            : (vm.telemetry.hasRunStats && vm.lastRunWasFile ? vm.telemetry.asrCpuAvgPct : vm.telemetry.asrCpuCurrentPct)
        let cpuPrimaryDetail: String = vm.telemetry.hasRunStats
            ? String(format: "ASR Avg %.1f%% · Peak %.1f%%", vm.telemetry.asrCpuAvgPct, vm.telemetry.asrCpuPeakPct)
            : "ASR Idle (\(vm.threadCount)-Thread Engine)"
        let cpuSystemDetail = String(
            format: "Sys Other %.1f%% · %d-Core",
            vm.telemetry.sysCpuOtherPct,
            max(1, vm.telemetry.sysLogicalCores)
        )

        return LazyVGrid(columns: gridItems, spacing: 10) {
            metricCard(
                title: "RTF",
                badge: speedBadge,
                value: String(format: "%.4f", vm.telemetry.rtf),
                primaryDetail: rtfPrimaryDetail,
                systemDetail: rtfBaselineDetail,
                accent: BrandPalette.accentCyan
            )
            metricCard(
                title: latencyTitle,
                badge: latencyBadge,
                value: String(format: "%.1f ms", latencyVal),
                primaryDetail: latencyPrimaryDetail,
                systemDetail: latencyBaselineDetail,
                accent: BrandPalette.accentBlue
            )
            metricCard(
                title: "ASR MEMORY",
                badge: memBadge,
                value: String(format: "%.1f MB", memHeadlineVal),
                primaryDetail: memPrimaryDetail,
                systemDetail: memSystemDetail,
                accent: BrandPalette.okGreen
            )
            metricCard(
                title: "ASR CPU LOAD",
                badge: cpuBadge,
                value: String(format: "%.1f %%", cpuHeadlineVal),
                primaryDetail: cpuPrimaryDetail,
                systemDetail: cpuSystemDetail,
                accent: BrandPalette.accentViolet
            )
        }
    }

    private func metricCard(
        title: String,
        badge: String?,
        value: String,
        primaryDetail: String,
        systemDetail: String,
        accent: Color
    ) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            HStack(spacing: 4) {
                Text(title)
                    .font(.system(size: 10.5, weight: .bold))
                    .foregroundStyle(BrandPalette.textSecondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.74)
                Spacer(minLength: 3)
                if let badge, !badge.isEmpty {
                    Text(badge)
                        .font(.system(size: 9.5, weight: .bold, design: .monospaced))
                        .foregroundStyle(accent)
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                        .padding(.horizontal, 5.5)
                        .padding(.vertical, 2)
                        .background(accent.opacity(0.14), in: Capsule())
                }
                Circle()
                    .fill(accent)
                    .frame(width: 6, height: 6)
            }
            Text(value)
                .font(.system(size: 20, weight: .bold, design: .monospaced))
                .foregroundStyle(BrandPalette.textPrimary)
                .lineLimit(1)
                .minimumScaleFactor(0.75)
            Text(primaryDetail)
                .font(.system(size: 10.5, weight: .semibold, design: .monospaced))
                .foregroundStyle(accent.opacity(0.95))
                .lineLimit(1)
                .minimumScaleFactor(0.70)
            Rectangle()
                .fill(BrandPalette.cardBorder.opacity(0.65))
                .frame(height: 1)
                .padding(.vertical, 1)
            Text(systemDetail)
                .font(.system(size: 10, weight: .medium, design: .monospaced))
                .foregroundStyle(BrandPalette.textSecondary.opacity(0.88))
                .lineLimit(1)
                .minimumScaleFactor(0.68)
        }
        .padding(11)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 11))
        .overlay(RoundedRectangle(cornerRadius: 11).stroke(BrandPalette.cardBorder, lineWidth: 1))
    }

    // MARK: - Transcript Output Card

    private func transcriptCard(minHeight: CGFloat) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 6) {
                #if os(macOS)
                Text("TRANSCRIPT OUTPUT")
                    .font(.system(size: 11, weight: .bold))
                    .foregroundStyle(BrandPalette.textSecondary)
                    .lineLimit(1)
                    .fixedSize(horizontal: true, vertical: false)
                #else
                Text("TRANSCRIPT")
                    .font(.system(size: 11, weight: .bold))
                    .foregroundStyle(BrandPalette.textSecondary)
                    .lineLimit(1)
                    .fixedSize(horizontal: true, vertical: false)
                #endif

                #if os(macOS)
                let badgeLabel = vm.lastRunSourceLabel
                #else
                let badgeLabel = vm.lastRunSourceLabel
                    .replacingOccurrences(of: "Stream · ", with: "")
                    .replacingOccurrences(of: "Offline · ", with: "")
                    .replacingOccurrences(of: ".wav", with: "")
                #endif

                Text(badgeLabel)
                    .font(.system(size: 10, weight: .semibold, design: .monospaced))
                    .foregroundStyle(BrandPalette.accentCyan)
                    .padding(.horizontal, 6)
                    .padding(.vertical, 2)
                    .background(BrandPalette.accentCyan.opacity(0.12), in: Capsule())
                    .lineLimit(1)
                    .fixedSize(horizontal: true, vertical: false)

                Spacer(minLength: 4)

                Button {
                    vm.copyTranscriptToClipboard()
                } label: {
                    Label("Copy", systemImage: "doc.on.doc")
                        .font(.system(size: 11, weight: .semibold))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                        .padding(.horizontal, 8)
                        .padding(.vertical, 4)
                        .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 6))
                }
                .buttonStyle(.plain)
                .foregroundStyle(BrandPalette.textPrimary)
                .disabled(vm.transcriptText.isEmpty)

                Button {
                    vm.clearTranscript()
                } label: {
                    Label("Clear", systemImage: "trash")
                        .font(.system(size: 11, weight: .semibold))
                        .lineLimit(1)
                        .fixedSize(horizontal: true, vertical: false)
                        .padding(.horizontal, 8)
                        .padding(.vertical, 4)
                        .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 6))
                }
                .buttonStyle(.plain)
                .foregroundStyle(BrandPalette.textSecondary)
                .disabled(vm.transcriptText.isEmpty)
            }

            if let err = vm.errorMessage {
                HStack(alignment: .top, spacing: 8) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .foregroundStyle(BrandPalette.warnAmber)
                    Text(err)
                        .font(.system(size: 12, weight: .medium))
                        .foregroundStyle(BrandPalette.warnAmber)
                        .fixedSize(horizontal: false, vertical: true)
                    Spacer()
                }
                .padding(9)
                .background(BrandPalette.warnAmber.opacity(0.12), in: RoundedRectangle(cornerRadius: 8))
            }

            if !vm.activeModelStatus.isInstalled && vm.transcriptText.isEmpty {
                VStack(spacing: 10) {
                    Image(systemName: "arrow.down.doc.fill")
                        .font(.system(size: 26))
                        .foregroundStyle(BrandPalette.accentCyan)
                    Text("No \(vm.selectedLanguage.fullModelId) Weights Installed Yet")
                        .font(.system(size: 14, weight: .bold))
                        .foregroundStyle(BrandPalette.textPrimary)
                    Text("VoxNexus OpenASR ships zero bundled ASR weights. Import a single-file \(vm.selectedLanguage.zipFileName) (\(vm.selectedLanguage.archiveSizeLabel)), download with HF_TOKEN, or pick a local model folder.")
                        .font(.system(size: 12))
                        .foregroundStyle(BrandPalette.textSecondary)
                        .multilineTextAlignment(.center)
                        .padding(.horizontal, 16)
                    Button {
                        vm.showModelManagerSheet = true
                    } label: {
                        Text("Open Model Importer")
                            .font(.system(size: 12.5, weight: .bold))
                            .padding(.horizontal, 14)
                            .padding(.vertical, 8)
                            .background(BrandPalette.accentCyan, in: RoundedRectangle(cornerRadius: 8))
                            .foregroundStyle(Color(red: 8 / 255, green: 14 / 255, blue: 26 / 255))
                    }
                    .buttonStyle(.plain)
                }
                .frame(maxWidth: .infinity, minHeight: minHeight - 45)
            } else {
                ScrollView {
                    Text(vm.transcriptText.isEmpty ? "Tap 'Sample (4.0s)' or 'Start Live Mic' to begin real-time speech recognition..." : vm.transcriptText)
                        .font(.system(size: 16.5, weight: vm.transcriptText.isEmpty ? .regular : .medium))
                        .foregroundStyle(vm.transcriptText.isEmpty ? BrandPalette.textSecondary.opacity(0.65) : BrandPalette.textPrimary)
                        .lineSpacing(5)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .textSelection(.enabled)
                        .padding(4)
                }
                .frame(maxWidth: .infinity, minHeight: minHeight - 45)
            }
        }
        .padding(14)
        .frame(maxWidth: .infinity, minHeight: minHeight)
        .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 12))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(BrandPalette.cardBorder, lineWidth: 1))
    }

    private var footerStatusStrip: some View {
        #if os(macOS)
        HStack(spacing: 8) {
            Circle()
                .fill(vm.isRecordingMic ? BrandPalette.dangerRed : BrandPalette.okGreen)
                .frame(width: 7, height: 7)
            Text(vm.statusBanner)
                .font(.system(size: 11.5, weight: .medium))
                .foregroundStyle(BrandPalette.textSecondary)
                .lineLimit(1)
            Spacer()
            Text("100% Local · Zero Cloud Upload")
                .font(.system(size: 11, weight: .semibold))
                .foregroundStyle(BrandPalette.textSecondary.opacity(0.8))
                .lineLimit(1)
        }
        .padding(.horizontal, 4)
        #else
        VStack(alignment: .leading, spacing: 3) {
            HStack(spacing: 6) {
                Circle()
                    .fill(vm.isRecordingMic ? BrandPalette.dangerRed : BrandPalette.okGreen)
                    .frame(width: 6, height: 6)
                Text(vm.statusBanner)
                    .font(.system(size: 11, weight: .medium))
                    .foregroundStyle(BrandPalette.textSecondary)
                    .lineLimit(1)
                    .minimumScaleFactor(0.8)
                Spacer(minLength: 0)
            }
            Text("100% On-Device Inference · Zero Cloud Upload")
                .font(.system(size: 10.5, weight: .semibold))
                .foregroundStyle(BrandPalette.textSecondary.opacity(0.75))
                .padding(.leading, 12)
        }
        .padding(.horizontal, 4)
        #endif
    }
}
