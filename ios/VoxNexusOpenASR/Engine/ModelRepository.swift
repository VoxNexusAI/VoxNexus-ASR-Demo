// Copyright (c) 2026 VoxNexus
// Licensed under the Apache License, Version 2.0

import Foundation

enum AsrLanguage: String, CaseIterable, Identifiable, Codable {
    case zh
    case en

    var id: String { rawValue }

    var shortTitle: String {
        switch self {
        case .zh: return "Chinese (ZH-28M)"
        case .en: return "English (EN-24M)"
        }
    }

    var fullModelId: String {
        switch self {
        case .zh: return "VoxNexus-ASR-zh-28M-v1"
        case .en: return "VoxNexus-ASR-en-24M-v1"
        }
    }

    var hfRepoUrl: String {
        "https://huggingface.co/voxnexusai/\(fullModelId)"
    }

    var zipFileName: String {
        switch self {
        case .zh: return "VoxNexus-ASR-zh-mnn.zip"
        case .en: return "VoxNexus-ASR-en-mnn.zip"
        }
    }

    var hfZipDownloadUrl: String {
        "\(hfRepoUrl)/resolve/main/\(zipFileName)"
    }

    var archiveSizeLabel: String {
        switch self {
        case .zh: return "29.51 MiB"
        case .en: return "24.50 MiB"
        }
    }

    var sampleWavResource: String {
        switch self {
        case .zh: return "sample_zh_16k"
        case .en: return "sample_en_16k"
        }
    }

    var bundledNoticeResource: String {
        switch self {
        case .zh: return "MODEL_NOTICE_ZH"
        case .en: return "MODEL_NOTICE_EN"
        }
    }

    var recommendedBlankPenalty: Float {
        switch self {
        case .zh: return 0.6
        case .en: return 0.0
        }
    }
}

enum AsrMode: String, CaseIterable, Identifiable {
    case streaming
    case offline

    var id: String { rawValue }

    var title: String {
        switch self {
        case .streaming: return "Streaming (60 ms)"
        case .offline: return "Offline File"
        }
    }
}

struct ModelInstallStatus: Equatable {
    let language: AsrLanguage
    let isInstalled: Bool
    let activeDirectory: URL
    let missingCoreFiles: [String]
    let hasLicense: Bool
    let hasNotice: Bool
    let totalBytes: Int64

    var formattedSize: String {
        guard totalBytes > 0 else { return "0 MB" }
        return String(format: "%.1f MB", Double(totalBytes) / (1024.0 * 1024.0))
    }
}

enum ModelRepositoryError: LocalizedError {
    case invalidArchive(String)
    case incompleteModel(missing: [String])
    case httpGateBlocked(statusCode: Int)
    case networkFailure(String)
    case fileSystemFailure(String)

    var errorDescription: String? {
        switch self {
        case .invalidArchive(let detail):
            return "ZIP extraction failed: \(detail)"
        case .incompleteModel(let missing):
            return "Incomplete model package. Missing required files: \(missing.joined(separator: ", "))."
        case .httpGateBlocked(let code):
            return """
            Hugging Face returned HTTP \(code) (gated repository access required).
            1. Open https://huggingface.co/voxnexusai and submit the gated access form for the model.
            2. Commercial deployments must also register at https://voxnexus.ai/community-license/register.
            3. Use a Read-scoped User Access Token from https://huggingface.co/settings/tokens.
            """
        case .networkFailure(let detail):
            return "Download failed: \(detail)"
        case .fileSystemFailure(let detail):
            return "File operation failed: \(detail)"
        }
    }
}

final class ModelRepository {
    static let shared = ModelRepository()

    static let commercialRegisterUrl = "https://voxnexus.ai/community-license/register"
    static let hfOrgUrl = "https://huggingface.co/voxnexusai"
    static let liveSpaceUrl = "https://huggingface.co/spaces/voxnexusai/voxnexus-asr-demo"

    static let coreFiles = ["encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt"]
    static let legalFiles = ["LICENSE", "NOTICE"]
    static let allKnownFiles = ["encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt", "LICENSE", "NOTICE"]

    private let fm = FileManager.default

    private init() {
        prepareDefaultDirectories()
    }

    func prepareDefaultDirectories() {
        for lang in AsrLanguage.allCases {
            try? fm.createDirectory(at: primaryModelDir(for: lang), withIntermediateDirectories: true)
            try? fm.createDirectory(at: documentsDropDir(for: lang), withIntermediateDirectories: true)
        }
    }

    func primaryModelDir(for language: AsrLanguage) -> URL {
        let base = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? fm.temporaryDirectory
        return base
            .appendingPathComponent("VoxNexusOpenASR", isDirectory: true)
            .appendingPathComponent("models", isDirectory: true)
            .appendingPathComponent(language.rawValue, isDirectory: true)
    }

    func documentsDropDir(for language: AsrLanguage) -> URL {
        let docs = fm.urls(for: .documentDirectory, in: .userDomainMask).first
            ?? fm.temporaryDirectory
        #if os(macOS)
        return docs
            .appendingPathComponent("VoxNexusOpenASR", isDirectory: true)
            .appendingPathComponent("models", isDirectory: true)
            .appendingPathComponent(language.rawValue, isDirectory: true)
        #else
        return docs
            .appendingPathComponent("models", isDirectory: true)
            .appendingPathComponent(language.rawValue, isDirectory: true)
        #endif
    }

    func bundledVadModelURL() -> URL? {
        Bundle.main.url(forResource: "silero_vad", withExtension: "mnn")
    }

    func bundledSampleWavURL(for language: AsrLanguage) -> URL? {
        Bundle.main.url(forResource: language.sampleWavResource, withExtension: "wav")
    }

    func status(for language: AsrLanguage) -> ModelInstallStatus {
        let primary = primaryModelDir(for: language)
        let primaryCheck = inspectDirectory(primary)
        if primaryCheck.missingCoreFiles.isEmpty {
            return ModelInstallStatus(
                language: language,
                isInstalled: true,
                activeDirectory: primary,
                missingCoreFiles: [],
                hasLicense: primaryCheck.hasLicense,
                hasNotice: primaryCheck.hasNotice,
                totalBytes: primaryCheck.totalBytes
            )
        }

        let drop = documentsDropDir(for: language)
        let dropCheck = inspectDirectory(drop)
        if dropCheck.missingCoreFiles.isEmpty {
            ensureCompanionLegalFiles(in: drop, for: language)
            let refreshed = inspectDirectory(drop)
            return ModelInstallStatus(
                language: language,
                isInstalled: true,
                activeDirectory: drop,
                missingCoreFiles: [],
                hasLicense: refreshed.hasLicense,
                hasNotice: refreshed.hasNotice,
                totalBytes: refreshed.totalBytes
            )
        }

        return ModelInstallStatus(
            language: language,
            isInstalled: false,
            activeDirectory: primary,
            missingCoreFiles: primaryCheck.missingCoreFiles,
            hasLicense: primaryCheck.hasLicense,
            hasNotice: primaryCheck.hasNotice,
            totalBytes: primaryCheck.totalBytes
        )
    }

    // MARK: - Channel 1: Import .zip Archive (Pure C zlib Central Directory Extractor)

    @discardableResult
    func importZipArchive(from zipURL: URL, for language: AsrLanguage, securityScoped: Bool = true) throws -> ModelInstallStatus {
        let didScope = securityScoped ? zipURL.startAccessingSecurityScopedResource() : false
        defer {
            if didScope {
                zipURL.stopAccessingSecurityScopedResource()
            }
        }

        let stageDir = fm.temporaryDirectory
            .appendingPathComponent("vn_zip_stage_\(UUID().uuidString)", isDirectory: true)
        try fm.createDirectory(at: stageDir, withIntermediateDirectories: true)
        defer {
            try? fm.removeItem(at: stageDir)
        }

        var errBuf = [CChar](repeating: 0, count: 512)
        let extractedCount = zipURL.path.withCString { zipCStr in
            stageDir.path.withCString { destCStr in
                vn_extract_zip_archive(zipCStr, destCStr, &errBuf, errBuf.count)
            }
        }

        if extractedCount <= 0 {
            let msg = String(cString: errBuf)
            throw ModelRepositoryError.invalidArchive(msg.isEmpty ? "Code \(extractedCount)" : msg)
        }

        normalizeDirectoryFileNames(in: stageDir)
        let check = inspectDirectory(stageDir)
        guard check.missingCoreFiles.isEmpty else {
            throw ModelRepositoryError.incompleteModel(missing: check.missingCoreFiles)
        }

        let targetDir = primaryModelDir(for: language)
        try installValidatedFiles(from: stageDir, to: targetDir, language: language)
        return status(for: language)
    }

    // MARK: - Channel 2: Authenticated Hugging Face Download (HF_TOKEN)

    @discardableResult
    func downloadModelWithToken(
        token: String,
        for language: AsrLanguage,
        onProgress: @escaping @Sendable (Double, String) -> Void
    ) async throws -> ModelInstallStatus {
        let trimmed = token.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else {
            throw ModelRepositoryError.networkFailure("Please enter a valid Hugging Face Read token (hf_...).")
        }
        guard let url = URL(string: language.hfZipDownloadUrl) else {
            throw ModelRepositoryError.networkFailure("Invalid model URL.")
        }

        var request = URLRequest(url: url)
        request.httpMethod = "GET"
        request.setValue("Bearer \(trimmed)", forHTTPHeaderField: "Authorization")
        request.timeoutInterval = 120

        onProgress(0.02, "Connecting to huggingface.co/voxnexusai ...")

        let (asyncBytes, response) = try await URLSession.shared.bytes(for: request)
        guard let http = response as? HTTPURLResponse else {
            throw ModelRepositoryError.networkFailure("Invalid HTTP response from Hugging Face.")
        }
        if http.statusCode == 401 || http.statusCode == 403 {
            throw ModelRepositoryError.httpGateBlocked(statusCode: http.statusCode)
        }
        guard (200...299).contains(http.statusCode) else {
            throw ModelRepositoryError.networkFailure("HTTP status \(http.statusCode) while fetching \(language.zipFileName).")
        }

        let expectedBytes = max(response.expectedContentLength, 1)
        let tmpZip = fm.temporaryDirectory.appendingPathComponent("vn_dl_\(UUID().uuidString).zip")
        fm.createFile(atPath: tmpZip.path, contents: nil)
        defer {
            try? fm.removeItem(at: tmpZip)
        }

        let handle = try FileHandle(forWritingTo: tmpZip)
        var buffer = Data()
        buffer.reserveCapacity(131_072)
        var received: Int64 = 0
        var lastReportedPct: Double = 0.0

        for try await byte in asyncBytes {
            buffer.append(byte)
            if buffer.count >= 65_536 {
                try handle.write(contentsOf: buffer)
                received += Int64(buffer.count)
                buffer.removeAll(keepingCapacity: true)
                let pct = min(0.92, Double(received) / Double(expectedBytes) * 0.92)
                if pct - lastReportedPct >= 0.02 {
                    lastReportedPct = pct
                    let mbDone = Double(received) / (1024.0 * 1024.0)
                    onProgress(pct, String(format: "Downloading %@ (%.1f MiB) ...", language.zipFileName, mbDone))
                }
            }
        }
        if !buffer.isEmpty {
            try handle.write(contentsOf: buffer)
            received += Int64(buffer.count)
            buffer.removeAll()
        }
        try handle.close()

        onProgress(0.95, "Extracting and verifying CRC-32 checksums ...")
        let installed = try importZipArchive(from: tmpZip, for: language, securityScoped: false)
        onProgress(1.0, "Installed \(language.fullModelId) (\(installed.formattedSize)).")
        return installed
    }

    // MARK: - Channel 3: Import Folder or Multi-Select Loose Files

    func importFolderOrLooseFiles(urls: [URL], for language: AsrLanguage) throws -> (status: ModelInstallStatus, summary: String) {
        guard !urls.isEmpty else {
            throw ModelRepositoryError.fileSystemFailure("No files or folder selected.")
        }

        let targetDir = primaryModelDir(for: language)
        try fm.createDirectory(at: targetDir, withIntermediateDirectories: true)

        var importedNames: [String] = []

        for rawURL in urls {
            let scoped = rawURL.startAccessingSecurityScopedResource()
            defer {
                if scoped {
                    rawURL.stopAccessingSecurityScopedResource()
                }
            }

            var isDir: ObjCBool = false
            guard fm.fileExists(atPath: rawURL.path, isDirectory: &isDir) else { continue }

            if isDir.boolValue {
                let candidates = collectCandidateFiles(in: rawURL, maxDepth: 2)
                for fileURL in candidates {
                    if let canonical = canonicalModelFileName(for: fileURL.lastPathComponent) {
                        let dst = targetDir.appendingPathComponent(canonical)
                        try replaceFileAtomically(from: fileURL, to: dst)
                        importedNames.append(canonical)
                    }
                }
            } else {
                if let canonical = canonicalModelFileName(for: rawURL.lastPathComponent) {
                    let dst = targetDir.appendingPathComponent(canonical)
                    try replaceFileAtomically(from: rawURL, to: dst)
                    importedNames.append(canonical)
                }
            }
        }

        ensureCompanionLegalFiles(in: targetDir, for: language)
        let current = status(for: language)
        let uniqueImported = Array(Set(importedNames)).sorted()

        if current.isInstalled {
            return (current, "Ready: imported \(uniqueImported.joined(separator: ", ")) into \(language.fullModelId).")
        } else {
            let importedNote = uniqueImported.isEmpty ? "No recognized model files matched" : "Imported \(uniqueImported.joined(separator: ", "))"
            return (current, "\(importedNote). Still needed: \(current.missingCoreFiles.joined(separator: ", ")).")
        }
    }

    // MARK: - Channel 4: Scan Local Drop Directory (Finder / iOS Files App)

    func scanLocalDropDirectory(for language: AsrLanguage) throws -> (status: ModelInstallStatus, summary: String) {
        let dropDir = documentsDropDir(for: language)
        try fm.createDirectory(at: dropDir, withIntermediateDirectories: true)

        // Also check if user dropped a .zip directly into the drop directory
        if let items = try? fm.contentsOfDirectory(at: dropDir, includingPropertiesForKeys: nil) {
            if let zipCandidate = items.first(where: { $0.pathExtension.lowercased() == "zip" }) {
                let st = try importZipArchive(from: zipCandidate, for: language, securityScoped: false)
                return (st, "Extracted \(zipCandidate.lastPathComponent) from local drop folder.")
            }
        }

        normalizeDirectoryFileNames(in: dropDir)
        let dropCheck = inspectDirectory(dropDir)
        if dropCheck.missingCoreFiles.isEmpty {
            let targetDir = primaryModelDir(for: language)
            try installValidatedFiles(from: dropDir, to: targetDir, language: language)
            let st = status(for: language)
            return (st, "Loaded \(language.fullModelId) from local models/\(language.rawValue) folder.")
        }

        let current = status(for: language)
        if current.isInstalled {
            return (current, "\(language.fullModelId) is already installed (\(current.formattedSize)).")
        }
        return (
            current,
            "No complete model found in \(dropDir.path). Place encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt (or \(language.zipFileName)) there and scan again."
        )
    }

    func removeInstalledModel(for language: AsrLanguage) throws {
        let primary = primaryModelDir(for: language)
        if fm.fileExists(atPath: primary.path) {
            try fm.removeItem(at: primary)
        }
        try fm.createDirectory(at: primary, withIntermediateDirectories: true)
    }

    // MARK: - Internal Helpers

    func canonicalModelFileName(for rawFileName: String) -> String? {
        let trimmed = rawFileName.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return nil }

        for exact in Self.allKnownFiles where exact.caseInsensitiveCompare(trimmed) == .orderedSame {
            return exact
        }

        // Normalize browser duplicate suffixes: "encoder (1).mnn", "encoder-1.mnn", "tokens_2.txt", "LICENSE (1)"
        let ns = trimmed as NSString
        let ext = ns.pathExtension
        let stem = ext.isEmpty ? trimmed : ns.deletingPathExtension

        let cleanedStem = stem.replacingOccurrences(
            of: #"\s*(?:\(\d+\)|[-_]\d+)$"#,
            with: "",
            options: .regularExpression
        )
        let candidate = ext.isEmpty ? cleanedStem : "\(cleanedStem).\(ext)"
        for known in Self.allKnownFiles where known.caseInsensitiveCompare(candidate) == .orderedSame {
            return known
        }
        return nil
    }

    private func normalizeDirectoryFileNames(in dir: URL) {
        guard let entries = try? fm.contentsOfDirectory(at: dir, includingPropertiesForKeys: nil) else { return }
        for entry in entries {
            guard let canonical = canonicalModelFileName(for: entry.lastPathComponent),
                  canonical != entry.lastPathComponent else { continue }
            let canonicalURL = dir.appendingPathComponent(canonical)
            if !fm.fileExists(atPath: canonicalURL.path) {
                try? fm.moveItem(at: entry, to: canonicalURL)
            }
        }
    }

    private func collectCandidateFiles(in root: URL, maxDepth: Int) -> [URL] {
        var result: [URL] = []
        func walk(_ dir: URL, depth: Int) {
            guard depth <= maxDepth,
                  let items = try? fm.contentsOfDirectory(at: dir, includingPropertiesForKeys: [.isDirectoryKey]) else {
                return
            }
            for item in items {
                if item.lastPathComponent.hasPrefix(".") { continue }
                let isDir = (try? item.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) ?? false
                if isDir {
                    walk(item, depth: depth + 1)
                } else {
                    result.append(item)
                }
            }
        }
        walk(root, depth: 0)
        return result
    }

    private func inspectDirectory(_ dir: URL) -> (missingCoreFiles: [String], hasLicense: Bool, hasNotice: Bool, totalBytes: Int64) {
        var missing: [String] = []
        var total: Int64 = 0

        for core in Self.coreFiles {
            let fileURL = dir.appendingPathComponent(core)
            let minBytes: Int64 = core.hasSuffix(".mnn") ? 50_000 : 64
            if let attrs = try? fm.attributesOfItem(atPath: fileURL.path),
               let sz = attrs[.size] as? NSNumber,
               sz.int64Value >= minBytes {
                total += sz.int64Value
            } else {
                missing.append(core)
            }
        }

        let licURL = dir.appendingPathComponent("LICENSE")
        let notURL = dir.appendingPathComponent("NOTICE")
        let hasLic = ((try? fm.attributesOfItem(atPath: licURL.path)[.size] as? NSNumber)?.int64Value ?? 0) > 0
        let hasNot = ((try? fm.attributesOfItem(atPath: notURL.path)[.size] as? NSNumber)?.int64Value ?? 0) > 0
        return (missing, hasLic, hasNot, total)
    }

    private func installValidatedFiles(from srcDir: URL, to dstDir: URL, language: AsrLanguage) throws {
        try fm.createDirectory(at: dstDir, withIntermediateDirectories: true)
        for name in Self.allKnownFiles {
            let src = srcDir.appendingPathComponent(name)
            if fm.fileExists(atPath: src.path) {
                let dst = dstDir.appendingPathComponent(name)
                try replaceFileAtomically(from: src, to: dst)
            }
        }
        ensureCompanionLegalFiles(in: dstDir, for: language)
    }

    private func replaceFileAtomically(from src: URL, to dst: URL) throws {
        if src.standardizedFileURL == dst.standardizedFileURL { return }
        let tmp = dst.deletingLastPathComponent().appendingPathComponent(".\(dst.lastPathComponent).tmp_\(UUID().uuidString)")
        try fm.copyItem(at: src, to: tmp)
        if fm.fileExists(atPath: dst.path) {
            _ = try fm.replaceItemAt(dst, withItemAt: tmp)
        } else {
            try fm.moveItem(at: tmp, to: dst)
        }
    }

    func ensureCompanionLegalFiles(in modelDir: URL, for language: AsrLanguage) {
        let licDst = modelDir.appendingPathComponent("LICENSE")
        if !fm.fileExists(atPath: licDst.path),
           let bundledLic = Bundle.main.url(forResource: "MODEL_LICENSE_DEFAULT", withExtension: "txt") {
            try? fm.copyItem(at: bundledLic, to: licDst)
        }

        let noticeDst = modelDir.appendingPathComponent("NOTICE")
        if !fm.fileExists(atPath: noticeDst.path),
           let bundledNotice = Bundle.main.url(forResource: language.bundledNoticeResource, withExtension: "txt") {
            try? fm.copyItem(at: bundledNotice, to: noticeDst)
        }
    }
}
