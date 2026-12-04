// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

import SwiftUI

struct ModelManagerSheet: View {
    @EnvironmentObject var vm: AppViewModel
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openURL) private var openURL

    var body: some View {
        ZStack {
            BrandPalette.bgCanvas.ignoresSafeArea()

            ScrollView {
                VStack(alignment: .leading, spacing: 8) {
                    HStack {
                        VStack(alignment: .leading, spacing: 3) {
                            Text("Model Manager · \(vm.selectedLanguage.fullModelId)")
                                .font(.system(size: 17, weight: .bold))
                                .foregroundStyle(BrandPalette.textPrimary)
                            Text("Zero bundled ASR weights · 4 local & Hugging Face import channels")
                                .font(.system(size: 12))
                                .foregroundStyle(BrandPalette.textSecondary)
                        }
                        Spacer()
                        Button("Done") {
                            dismiss()
                        }
                        .font(.system(size: 13, weight: .bold))
                        .padding(.horizontal, 12)
                        .padding(.vertical, 6)
                        .background(BrandPalette.cardElevated, in: Capsule())
                        .buttonStyle(.plain)
                        .foregroundStyle(BrandPalette.accentCyan)
                    }

                    // Language switcher inside sheet
                    HStack(spacing: 8) {
                        ForEach(AsrLanguage.allCases) { lang in
                            let st = (lang == .zh ? vm.zhStatus : vm.enStatus)
                            let selected = vm.selectedLanguage == lang
                            Button {
                                vm.selectedLanguage = lang
                            } label: {
                                HStack(spacing: 6) {
                                    Circle()
                                        .fill(st.isInstalled ? BrandPalette.okGreen : BrandPalette.warnAmber)
                                        .frame(width: 7, height: 7)
                                    Text("\(lang.shortTitle) · \(st.isInstalled ? st.formattedSize : "Not Installed")")
                                        .font(.system(size: 11.5, weight: .semibold))
                                        .lineLimit(1)
                                        .minimumScaleFactor(0.80)
                                }
                                .frame(maxWidth: .infinity)
                                .padding(.vertical, 8)
                                .background(selected ? BrandPalette.accentBlue.opacity(0.26) : BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 8))
                                .overlay(RoundedRectangle(cornerRadius: 8).stroke(selected ? BrandPalette.accentCyan : BrandPalette.cardBorder, lineWidth: 1))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.textPrimary)
                            .disabled(vm.isConfigLocked || vm.isDownloadingModel)
                            .opacity((vm.isConfigLocked || vm.isDownloadingModel) ? 0.52 : 1.0)
                        }
                    }

                    if let err = vm.errorMessage, !err.isEmpty {
                        HStack(spacing: 8) {
                            Image(systemName: "exclamationmark.triangle.fill")
                                .foregroundStyle(BrandPalette.dangerRed)
                            Text(err)
                                .font(.system(size: 11.5, weight: .medium))
                                .foregroundStyle(BrandPalette.textPrimary)
                                .frame(maxWidth: .infinity, alignment: .leading)
                            Button {
                                vm.errorMessage = nil
                            } label: {
                                Image(systemName: "xmark.circle.fill")
                                    .foregroundStyle(BrandPalette.textSecondary)
                            }
                            .buttonStyle(.plain)
                        }
                        .padding(10)
                        .background(BrandPalette.dangerRed.opacity(0.16), in: RoundedRectangle(cornerRadius: 8))
                        .overlay(RoundedRectangle(cornerRadius: 8).stroke(BrandPalette.dangerRed.opacity(0.45), lineWidth: 1))
                    } else if vm.isBusy {
                        HStack(spacing: 8) {
                            ProgressView()
                                .controlSize(.small)
                            Text(vm.statusBanner)
                                .font(.system(size: 11.5, weight: .medium))
                                .foregroundStyle(BrandPalette.accentCyan)
                                .frame(maxWidth: .infinity, alignment: .leading)
                        }
                        .padding(10)
                        .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 8))
                    }

                    // Gate & License Banner
                    VStack(alignment: .leading, spacing: 8) {
                        Text("Gated Model Access & Commercial Registration")
                            .font(.system(size: 12.5, weight: .bold))
                            .foregroundStyle(BrandPalette.accentCyan)
                        Text("Official 8-bit MNN weights are free for evaluation and academic research under the VoxNexus ASR Community License 1.0. Submit the Hugging Face gate form once to download, and complete registration before commercial deployment.")
                            .font(.system(size: 11.5))
                            .foregroundStyle(BrandPalette.textSecondary)

                        HStack(spacing: 8) {
                            Button {
                                if let u = URL(string: vm.selectedLanguage.hfRepoUrl) { openURL(u) }
                            } label: {
                                Label("Open Hugging Face Repo", systemImage: "safari")
                                    .font(.system(size: 11.5, weight: .semibold))
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.82)
                                    .padding(.horizontal, 9)
                                    .padding(.vertical, 6)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.textPrimary)

                            Button {
                                if let u = URL(string: ModelRepository.commercialRegisterUrl) { openURL(u) }
                            } label: {
                                Label("Commercial License Portal", systemImage: "building.2")
                                    .font(.system(size: 11.5, weight: .semibold))
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.82)
                                    .padding(.horizontal, 9)
                                    .padding(.vertical, 6)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.accentCyan)
                        }
                    }
                    .padding(10)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 10))
                    .overlay(RoundedRectangle(cornerRadius: 10).stroke(BrandPalette.cardBorder, lineWidth: 1))

                    // Channel 1: .zip Archive
                    channelCard(
                        number: "1",
                        title: "Import Single-File .zip Bundle (Recommended · No Token Needed)",
                        detail: "Download \(vm.selectedLanguage.zipFileName) (\(vm.selectedLanguage.archiveSizeLabel)) in your browser, then import it directly via pure-C zlib extraction."
                    ) {
                        Button {
                            vm.presentFileImporter(for: .modelZip)
                        } label: {
                            Label("Select \(vm.selectedLanguage.zipFileName) ...", systemImage: "doc.zipper")
                                .font(.system(size: 12.5, weight: .bold))
                                .lineLimit(1)
                                .minimumScaleFactor(0.84)
                                .padding(.horizontal, 14)
                                .padding(.vertical, 8)
                                .background(BrandPalette.accentCyan, in: RoundedRectangle(cornerRadius: 8))
                                .foregroundStyle(Color(red: 8 / 255, green: 14 / 255, blue: 26 / 255))
                        }
                        .buttonStyle(.plain)
                        .disabled(vm.isBusy || vm.isDownloadingModel)
                    }

                    // Channel 2: HF_TOKEN Direct Download
                    channelCard(
                        number: "2",
                        title: "Download Directly with Hugging Face Read Token (HF_TOKEN)",
                        detail: "Fetches \(vm.selectedLanguage.hfZipDownloadUrl) over HTTPS and verifies CRC-32 checksums automatically."
                    ) {
                        VStack(alignment: .leading, spacing: 8) {
                            HStack(spacing: 8) {
                                SecureField("Paste Hugging Face Read token (hf_...)", text: $vm.hfTokenInput)
                                    .textFieldStyle(.plain)
                                    .font(.system(size: 12, design: .monospaced))
                                    .padding(8)
                                    .background(BrandPalette.bgCanvas, in: RoundedRectangle(cornerRadius: 7))
                                    .overlay(RoundedRectangle(cornerRadius: 7).stroke(BrandPalette.cardBorder, lineWidth: 1))
                                    .foregroundStyle(BrandPalette.textPrimary)

                                Button {
                                    vm.startHfTokenDownload(language: vm.selectedLanguage)
                                } label: {
                                    Text(vm.isDownloadingModel ? "Downloading..." : "Download")
                                        .font(.system(size: 12, weight: .bold))
                                        .padding(.horizontal, 12)
                                        .padding(.vertical, 8)
                                        .background(BrandPalette.accentBlue, in: RoundedRectangle(cornerRadius: 7))
                                        .foregroundStyle(Color.white)
                                }
                                .buttonStyle(.plain)
                                .disabled(vm.isDownloadingModel || vm.isBusy)
                            }

                            if vm.isDownloadingModel || !vm.downloadStatusText.isEmpty {
                                ProgressView(value: vm.downloadProgress, total: 1.0)
                                    .tint(BrandPalette.accentCyan)
                                Text(vm.downloadStatusText)
                                    .font(.system(size: 11, design: .monospaced))
                                    .foregroundStyle(BrandPalette.textSecondary)
                            }
                        }
                    }

                    // Channel 3: Folder or Loose Files
                    channelCard(
                        number: "3",
                        title: "Import Unzipped Model Folder or Loose Files",
                        detail: "Pick an unzipped folder or multi-select encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt (browser suffixes like 'encoder (1).mnn' are normalized automatically)."
                    ) {
                        HStack(spacing: 8) {
                            Button {
                                vm.presentFileImporter(for: .modelFolder)
                            } label: {
                                Label("Select Folder...", systemImage: "folder")
                                    .font(.system(size: 12, weight: .semibold))
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.84)
                                    .padding(.horizontal, 11)
                                    .padding(.vertical, 7)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.textPrimary)
                            .disabled(vm.isBusy || vm.isDownloadingModel)

                            Button {
                                vm.presentFileImporter(for: .modelLooseFiles)
                            } label: {
                                Label("Select Loose Files...", systemImage: "doc.on.doc")
                                    .font(.system(size: 12, weight: .semibold))
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.84)
                                    .padding(.horizontal, 11)
                                    .padding(.vertical, 7)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.textPrimary)
                            .disabled(vm.isBusy || vm.isDownloadingModel)
                        }
                    }

                    // Channel 4: Scan Local Drop Directory
                    #if os(macOS)
                    let dropPath = ModelRepository.shared.documentsDropDir(for: vm.selectedLanguage).path
                    #else
                    let dropPath = "On My iPhone/VoxNexus OpenASR/models/\(vm.selectedLanguage.rawValue)"
                    #endif
                    channelCard(
                        number: "4",
                        title: "Scan Local Drop Folder (Finder / iOS Files App)",
                        detail: "Drop model files or \(vm.selectedLanguage.zipFileName) into \(dropPath) and tap Scan."
                    ) {
                        HStack(spacing: 8) {
                            #if os(macOS)
                            Button {
                                vm.openLocalDropFolderInFinder(language: vm.selectedLanguage)
                            } label: {
                                Label("Open Folder in Finder", systemImage: "folder.badge.gearshape")
                                    .font(.system(size: 12, weight: .semibold))
                                    .padding(.horizontal, 12)
                                    .padding(.vertical, 7)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.textPrimary)
                            #endif

                            Button {
                                vm.scanLocalDropFolder(language: vm.selectedLanguage)
                            } label: {
                                Label("Scan Local Folder", systemImage: "arrow.clockwise")
                                    .font(.system(size: 12, weight: .semibold))
                                    .lineLimit(1)
                                    .minimumScaleFactor(0.82)
                                    .padding(.horizontal, 10)
                                    .padding(.vertical, 7)
                                    .background(BrandPalette.cardElevated, in: RoundedRectangle(cornerRadius: 7))
                            }
                            .buttonStyle(.plain)
                            .foregroundStyle(BrandPalette.accentCyan)
                            .disabled(vm.isBusy || vm.isDownloadingModel)

                            if vm.activeModelStatus.isInstalled {
                                Button {
                                    vm.deleteModel(language: vm.selectedLanguage)
                                } label: {
                                    Label("Remove Installed Model", systemImage: "trash")
                                        .font(.system(size: 12, weight: .semibold))
                                        .lineLimit(1)
                                        .minimumScaleFactor(0.82)
                                        .padding(.horizontal, 10)
                                        .padding(.vertical, 7)
                                        .background(BrandPalette.dangerRed.opacity(0.16), in: RoundedRectangle(cornerRadius: 7))
                                }
                                .buttonStyle(.plain)
                                .foregroundStyle(BrandPalette.dangerRed)
                                .disabled(vm.isBusy || vm.isDownloadingModel)
                            }
                        }
                    }
                }
                .padding(13)
            }
        }
        #if os(macOS)
        .frame(width: 720, height: 700)
        #endif
        .preferredColorScheme(.dark)
    }

    private func channelCard<Content: View>(
        number: String,
        title: String,
        detail: String,
        @ViewBuilder actions: () -> Content
    ) -> some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 8) {
                Text(number)
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .foregroundStyle(Color(red: 8 / 255, green: 14 / 255, blue: 26 / 255))
                    .frame(width: 20, height: 20)
                    .background(BrandPalette.accentCyan, in: Circle())
                Text(title)
                    .font(.system(size: 13, weight: .bold))
                    .foregroundStyle(BrandPalette.textPrimary)
            }
            Text(detail)
                .font(.system(size: 11.5))
                .foregroundStyle(BrandPalette.textSecondary)
                .fixedSize(horizontal: false, vertical: true)
            actions()
        }
        .padding(10)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 10))
        .overlay(RoundedRectangle(cornerRadius: 10).stroke(BrandPalette.cardBorder, lineWidth: 1))
    }
}

struct LegalPrivacySheet: View {
    @Environment(\.dismiss) private var dismiss

    private var noticesText: String {
        if let url = Bundle.main.url(forResource: "THIRD_PARTY_NOTICES", withExtension: "txt"),
           let txt = try? String(contentsOf: url, encoding: .utf8) {
            return txt
        }
        return "Third-party open-source notices (Apache-2.0 & MIT Silero VAD)."
    }

    var body: some View {
        ZStack {
            BrandPalette.bgCanvas.ignoresSafeArea()

            VStack(alignment: .leading, spacing: 12) {
                HStack {
                    Text("Privacy Guarantee & Open-Source Notices")
                        .font(.system(size: 17, weight: .bold))
                        .foregroundStyle(BrandPalette.textPrimary)
                    Spacer()
                    Button("Close") {
                        dismiss()
                    }
                    .font(.system(size: 13, weight: .bold))
                    .padding(.horizontal, 12)
                    .padding(.vertical, 6)
                    .background(BrandPalette.cardElevated, in: Capsule())
                    .buttonStyle(.plain)
                    .foregroundStyle(BrandPalette.accentCyan)
                }

                VStack(alignment: .leading, spacing: 6) {
                    Text("100% On-Device Inference · Zero Cloud Upload")
                        .font(.system(size: 13, weight: .bold))
                        .foregroundStyle(BrandPalette.okGreen)
                    Text("VoxNexus OpenASR processes all microphone audio and WAV files strictly in local device memory using VoxNexus-sherpa-mnn and MIT-licensed Silero VAD. Zero audio waveforms, transcripts, or analytics are ever transmitted. Outbound HTTPS is used exclusively when you initiate a Hugging Face model download.")
                        .font(.system(size: 12))
                        .foregroundStyle(BrandPalette.textSecondary)
                }
                .padding(12)
                .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 10))
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(BrandPalette.cardBorder, lineWidth: 1))

                ScrollView {
                    Text(noticesText)
                        .font(.system(size: 11, design: .monospaced))
                        .foregroundStyle(BrandPalette.textSecondary)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .textSelection(.enabled)
                        .padding(10)
                }
                .background(BrandPalette.cardBg, in: RoundedRectangle(cornerRadius: 10))
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(BrandPalette.cardBorder, lineWidth: 1))
            }
            .padding(20)
        }
        #if os(macOS)
        .frame(width: 660, height: 540)
        #endif
        .preferredColorScheme(.dark)
    }
}
