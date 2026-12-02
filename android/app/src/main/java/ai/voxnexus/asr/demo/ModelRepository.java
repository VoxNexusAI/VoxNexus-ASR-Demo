/*
 * Copyright 2026 VoxNexus
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 */
package ai.voxnexus.asr.demo;

import android.content.ContentResolver;
import android.content.Context;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

public final class ModelRepository {
    public static final String URL_COMMERCIAL_REGISTER = "https://voxnexus.ai/community-license/register";
    public static final String URL_HF_ORG = "https://huggingface.co/voxnexusai";
    public static final String URL_HF_ZH = "https://huggingface.co/voxnexusai/VoxNexus-ASR-zh-28M-v1";
    public static final String URL_HF_EN = "https://huggingface.co/voxnexusai/VoxNexus-ASR-en-24M-v1";

    public static final String HF_ZIP_ZH = "VoxNexus-ASR-zh-mnn.zip";
    public static final String HF_ZIP_EN = "VoxNexus-ASR-en-mnn.zip";

    public static final String[] CORE_MODEL_FILES = {
            "encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt"
    };
    public static final String[] ALL_REQUIRED_FILES = {
            "encoder.mnn", "decoder.mnn", "joiner.mnn", "tokens.txt", "LICENSE", "NOTICE"
    };

    private static final Pattern BROWSER_DUP_SUFFIX = Pattern.compile(
            "^([a-zA-Z0-9_.-]+?)\\s*(?:\\(\\d+\\)|[-_]\\d+)(\\.[a-zA-Z0-9]+)?$");

    public interface DownloadListener {
        void onProgress(String currentFile, int fileIndex, int totalFiles, long bytesRead, long totalBytes);
    }

    public static final class HttpGateException extends IOException {
        public final int statusCode;

        public HttpGateException(int statusCode, String message) {
            super(message);
            this.statusCode = statusCode;
        }
    }

    public static final class LooseImportResult {
        public final boolean complete;
        public final int importedCount;
        public final String message;

        public LooseImportResult(boolean complete, int importedCount, String message) {
            this.complete = complete;
            this.importedCount = importedCount;
            this.message = message;
        }
    }

    private static final class DocCandidate {
        final Uri uri;
        final String relPath;
        final String displayName;

        DocCandidate(Uri uri, String relPath, String displayName) {
            this.uri = uri;
            this.relPath = relPath;
            this.displayName = displayName;
        }
    }

    private ModelRepository() {}

    public static String getHfRepoUrl(String lang) {
        return "en".equalsIgnoreCase(lang) ? URL_HF_EN : URL_HF_ZH;
    }

    public static String getHfZipFileName(String lang) {
        return "en".equalsIgnoreCase(lang) ? HF_ZIP_EN : HF_ZIP_ZH;
    }

    public static String getModelDisplayName(String lang) {
        return "en".equalsIgnoreCase(lang) ? "VoxNexus-ASR-en" : "VoxNexus-ASR-zh";
    }

    public static File getModelsBaseDir(Context ctx) {
        File ext = ctx.getExternalFilesDir("models");
        if (ext != null) {
            if (!ext.exists()) ext.mkdirs();
            return ext;
        }
        File internal = new File(ctx.getFilesDir(), "models");
        if (!internal.exists()) internal.mkdirs();
        return internal;
    }

    public static File getModelDir(Context ctx, String lang) {
        String key = "en".equalsIgnoreCase(lang) ? "en" : "zh";
        File dir = new File(getModelsBaseDir(ctx), key);
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    public static File ensureBundledAssetsUnpacked(Context ctx) throws IOException {
        File vadDir = new File(ctx.getFilesDir(), "vad");
        if (!vadDir.exists()) vadDir.mkdirs();
        File vadMnn = new File(vadDir, "silero_vad.mnn");
        File vadLic = new File(vadDir, "LICENSE_SILERO_VAD.txt");
        if (!vadMnn.exists() || vadMnn.length() < 100_000L) {
            copyAssetToFile(ctx.getAssets(), "vad/silero_vad.mnn", vadMnn);
        }
        if (!vadLic.exists() || vadLic.length() == 0L) {
            copyAssetToFile(ctx.getAssets(), "vad/LICENSE_SILERO_VAD.txt", vadLic);
        }

        File samplesDir = new File(ctx.getFilesDir(), "samples");
        if (!samplesDir.exists()) samplesDir.mkdirs();
        File zhWav = new File(samplesDir, "sample_zh_16k.wav");
        File enWav = new File(samplesDir, "sample_en_16k.wav");
        if (!zhWav.exists() || zhWav.length() < 1000L) {
            copyAssetToFile(ctx.getAssets(), "samples/sample_zh_16k.wav", zhWav);
        }
        if (!enWav.exists() || enWav.length() < 1000L) {
            copyAssetToFile(ctx.getAssets(), "samples/sample_en_16k.wav", enWav);
        }
        return vadMnn;
    }

    public static File getSampleWavFile(Context ctx, String lang) throws IOException {
        ensureBundledAssetsUnpacked(ctx);
        String name = "en".equalsIgnoreCase(lang) ? "sample_en_16k.wav" : "sample_zh_16k.wav";
        return new File(new File(ctx.getFilesDir(), "samples"), name);
    }

    public static void ensureCompanionLicenseFiles(Context ctx, File modelDir) throws IOException {
        ensureCompanionLicenseFiles(ctx, modelDir, modelDir.getName());
    }

    public static void ensureCompanionLicenseFiles(Context ctx, File modelDir, String langHint) throws IOException {
        if (!modelDir.exists()) modelDir.mkdirs();
        File lic = new File(modelDir, "LICENSE");
        if (!lic.exists() || lic.length() == 0L) {
            copyAssetToFile(ctx.getAssets(), "licenses/MODEL_LICENSE_DEFAULT.txt", lic);
        }
        File notice = new File(modelDir, "NOTICE");
        if (!notice.exists() || notice.length() == 0L) {
            String h = langHint != null ? langHint.toLowerCase(Locale.US) : "";
            boolean isEn = h.equals("en") || h.startsWith("en_") || h.startsWith("en-");
            String noticeAsset = isEn
                    ? "licenses/MODEL_NOTICE_EN.txt"
                    : "licenses/MODEL_NOTICE_ZH.txt";
            copyAssetToFile(ctx.getAssets(), noticeAsset, notice);
        }
    }

    public static boolean hasCoreWeights(File modelDir) {
        if (modelDir == null || !modelDir.isDirectory()) return false;
        for (String name : CORE_MODEL_FILES) {
            File f = new File(modelDir, name);
            if (!f.isFile() || f.length() <= 0L) return false;
        }
        return true;
    }

    public static int countPresentCoreWeights(File modelDir) {
        if (modelDir == null || !modelDir.isDirectory()) return 0;
        int n = 0;
        for (String name : CORE_MODEL_FILES) {
            File f = new File(modelDir, name);
            if (f.isFile() && f.length() > 0L) n++;
        }
        return n;
    }

    public static String describeMissingCoreFiles(File modelDir) {
        StringBuilder sb = new StringBuilder();
        for (String name : CORE_MODEL_FILES) {
            File f = (modelDir != null) ? new File(modelDir, name) : null;
            if (f == null || !f.isFile() || f.length() <= 0L) {
                if (sb.length() > 0) sb.append(", ");
                sb.append(name);
            }
        }
        return sb.toString();
    }

    public static boolean isModelCompleteWithLicenses(Context ctx, File modelDir) {
        if (!hasCoreWeights(modelDir)) return false;
        try {
            ensureCompanionLicenseFiles(ctx, modelDir);
        } catch (IOException ignored) {
        }
        for (String name : ALL_REQUIRED_FILES) {
            File f = new File(modelDir, name);
            if (!f.isFile() || f.length() <= 0L) return false;
        }
        return true;
    }

    public static String describeModelDirStatus(Context ctx, String lang) {
        File dir = getModelDir(ctx, lang);
        boolean coreReady = hasCoreWeights(dir);
        if (coreReady) {
            try {
                ensureCompanionLicenseFiles(ctx, dir);
            } catch (IOException ignored) {
            }
        }
        long totalBytes = 0L;
        int presentCount = 0;
        StringBuilder missing = new StringBuilder();
        for (String name : ALL_REQUIRED_FILES) {
            File f = new File(dir, name);
            if (f.isFile() && f.length() > 0L) {
                presentCount++;
                totalBytes += f.length();
            } else {
                if (missing.length() > 0) missing.append(", ");
                missing.append(name);
            }
        }
        if (presentCount == ALL_REQUIRED_FILES.length) {
            return String.format(Locale.US,
                    "Ready (%d/6 files · %.1f MB · incl. LICENSE & NOTICE)\nPath: %s",
                    presentCount, totalBytes / (1024.0 * 1024.0), dir.getAbsolutePath());
        }
        return String.format(Locale.US,
                "Model not installed (%d/6 files · Missing: %s)\nTip: Download %s on Hugging Face or import folder/files.",
                presentCount, missing.toString(), getHfZipFileName(lang));
    }

    /**
     * Maps raw filenames (including mobile browser duplicate suffixes such as
     * "encoder (1).mnn" or "tokens-1.txt") to canonical required filenames.
     */
    public static String normalizeModelFileName(String rawName) {
        if (rawName == null) return null;
        String base = new File(rawName.replace('\\', '/')).getName().trim();
        if (base.isEmpty() || base.startsWith(".")) return null;

        for (String req : ALL_REQUIRED_FILES) {
            if (req.equalsIgnoreCase(base)) {
                return req;
            }
        }

        Matcher m = BROWSER_DUP_SUFFIX.matcher(base);
        if (m.matches()) {
            String stem = m.group(1);
            String ext = m.group(2) != null ? m.group(2) : "";
            String cleaned = stem + ext;
            for (String req : ALL_REQUIRED_FILES) {
                if (req.equalsIgnoreCase(cleaned)) {
                    return req;
                }
            }
        }

        String lower = base.toLowerCase(Locale.US);
        if ((lower.equals("license.txt") || lower.equals("license.md")) && !lower.contains("silero")) {
            return "LICENSE";
        }
        if (lower.equals("notice.txt") || lower.equals("notice.md")) {
            return "NOTICE";
        }
        return null;
    }

    /**
     * Scores relative entry paths when an archive or parent folder contains both zh and en models:
     * 2 = matches target language, 1 = neutral/flat, 0 = explicitly tagged for opposite language.
     */
    private static int scorePathForLang(String entryPath, String lang) {
        if (entryPath == null) return 1;
        String p = entryPath.replace('\\', '/').toLowerCase(Locale.US);
        boolean isEn = "en".equalsIgnoreCase(lang);

        boolean hasZh = p.contains("/zh/") || p.startsWith("zh/")
                || p.contains("-zh-") || p.contains("-zh.") || p.contains("-zh/")
                || p.contains("_zh/") || p.contains("_zh-") || p.contains("_zh.")
                || p.contains("chinese");
        boolean hasEn = p.contains("/en/") || p.startsWith("en/")
                || p.contains("-en-") || p.contains("-en.") || p.contains("-en/")
                || p.contains("_en/") || p.contains("_en-") || p.contains("_en.")
                || p.contains("english");

        if (isEn) {
            if (hasEn && !hasZh) return 2;
            if (hasZh && !hasEn) return 0;
            return 1;
        } else {
            if (hasZh && !hasEn) return 2;
            if (hasEn && !hasZh) return 0;
            return 1;
        }
    }

    public static void downloadFromHuggingFace(
            Context ctx,
            String lang,
            String hfToken,
            DownloadListener listener) throws IOException {
        String repoBase = getHfRepoUrl(lang);
        File targetDir = getModelDir(ctx, lang);
        File stagingDir = new File(targetDir.getParentFile(), targetDir.getName() + "_downloading");
        deleteRecursive(stagingDir);
        stagingDir.mkdirs();

        String cleanToken = hfToken != null ? hfToken.trim() : "";
        String zipName = getHfZipFileName(lang);
        String zipUrl = repoBase + "/resolve/main/" + zipName + "?download=true";
        File tempZip = new File(stagingDir, zipName);

        boolean extractedFromBundle = false;
        try {
            downloadSingleUrl(zipUrl, cleanToken, tempZip, zipName, 1, 1, listener);
            try (InputStream fis = new FileInputStream(tempZip)) {
                extractZipStreamToStaging(fis, stagingDir, lang);
            }
            tempZip.delete();
            if (hasCoreWeights(stagingDir)) {
                extractedFromBundle = true;
            }
        } catch (HttpGateException gateEx) {
            deleteRecursive(stagingDir);
            throw gateEx;
        } catch (IOException ignoredFallback) {
            // Fall back to individual files if the single-file .zip bundle is unavailable
            deleteRecursive(stagingDir);
            stagingDir.mkdirs();
        }

        if (!extractedFromBundle) {
            int totalFiles = ALL_REQUIRED_FILES.length;
            for (int i = 0; i < totalFiles; i++) {
                String fileName = ALL_REQUIRED_FILES[i];
                boolean isOptionalRemoteDoc = "LICENSE".equals(fileName) || "NOTICE".equals(fileName);
                String fileUrl = repoBase + "/resolve/main/" + fileName + "?download=true";
                File outFile = new File(stagingDir, fileName);

                try {
                    downloadSingleUrl(fileUrl, cleanToken, outFile, fileName, i + 1, totalFiles, listener);
                } catch (HttpGateException gateEx) {
                    deleteRecursive(stagingDir);
                    throw gateEx;
                } catch (IOException ioEx) {
                    if (isOptionalRemoteDoc) {
                        continue;
                    }
                    deleteRecursive(stagingDir);
                    throw ioEx;
                }
            }
        }

        installStagingToTarget(ctx, stagingDir, targetDir,
                "Downloaded model package is incomplete (missing: " + describeMissingCoreFiles(stagingDir) + ").");
    }

    private static void downloadSingleUrl(
            String urlStr,
            String token,
            File dst,
            String fileName,
            int fileIdx,
            int totalFiles,
            DownloadListener listener) throws IOException {
        String currentUrl = urlStr;
        for (int redirects = 0; redirects < 6; redirects++) {
            HttpURLConnection conn = (HttpURLConnection) new URL(currentUrl).openConnection();
            conn.setInstanceFollowRedirects(false);
            conn.setConnectTimeout(15_000);
            conn.setReadTimeout(60_000);
            conn.setRequestProperty("User-Agent", "VoxNexus-ASR-Android/0.1.0");
            // Attach Bearer token only on huggingface.co hosts before CDN presigned redirect
            if (!token.isEmpty() && currentUrl.contains("huggingface.co")) {
                conn.setRequestProperty("Authorization", "Bearer " + token);
            }

            int code = conn.getResponseCode();
            if (code == HttpURLConnection.HTTP_MOVED_PERM
                    || code == HttpURLConnection.HTTP_MOVED_TEMP
                    || code == HttpURLConnection.HTTP_SEE_OTHER
                    || code == 307 || code == 308) {
                String loc = conn.getHeaderField("Location");
                conn.disconnect();
                if (loc == null || loc.isEmpty()) {
                    throw new IOException("Empty redirect Location while fetching " + fileName);
                }
                if (loc.startsWith("/")) {
                    URL base = new URL(currentUrl);
                    currentUrl = base.getProtocol() + "://" + base.getHost() + loc;
                } else {
                    currentUrl = loc;
                }
                continue;
            }

            if (code == 401 || code == 403) {
                conn.disconnect();
                throw new HttpGateException(code,
                        "HTTP " + code + ": Gated repository access not yet granted or invalid HF token.\n"
                                + "Tip: You can also tap '1. Open Hugging Face' to download " + fileName
                                + " directly in your browser without a token, then tap 'Import ZIP / Folder / Files'.");
            }
            if (code != 200) {
                conn.disconnect();
                throw new IOException("HTTP " + code + " downloading " + fileName);
            }

            long total = conn.getContentLengthLong();
            try (InputStream in = new BufferedInputStream(conn.getInputStream(), 64 * 1024);
                 FileOutputStream fos = new FileOutputStream(dst)) {
                byte[] buf = new byte[64 * 1024];
                long readSum = 0L;
                int n;
                while ((n = in.read(buf)) != -1) {
                    fos.write(buf, 0, n);
                    readSum += n;
                    if (listener != null) {
                        listener.onProgress(fileName, fileIdx, totalFiles, readSum, total);
                    }
                }
                fos.getFD().sync();
            } finally {
                conn.disconnect();
            }
            return;
        }
        throw new IOException("Too many HTTP redirects downloading " + fileName);
    }

    public static void importFromZipUri(Context ctx, Uri zipUri, String lang) throws IOException {
        File targetDir = getModelDir(ctx, lang);
        File stagingDir = new File(targetDir.getParentFile(), targetDir.getName() + "_zipimport");
        deleteRecursive(stagingDir);
        stagingDir.mkdirs();

        try (InputStream rawIn = ctx.getContentResolver().openInputStream(zipUri)) {
            if (rawIn == null) {
                deleteRecursive(stagingDir);
                throw new IOException("Unable to read the selected ZIP archive.");
            }
            extractZipStreamToStaging(rawIn, stagingDir, lang);
        } catch (IOException e) {
            deleteRecursive(stagingDir);
            throw e;
        }

        installStagingToTarget(ctx, stagingDir, targetDir,
                "ZIP archive is missing required files: " + describeMissingCoreFiles(stagingDir));
    }

    public static void importFromDocumentTreeUri(Context ctx, Uri treeUri, String lang) throws IOException {
        File targetDir = getModelDir(ctx, lang);
        File stagingDir = new File(targetDir.getParentFile(), targetDir.getName() + "_dirimport");
        deleteRecursive(stagingDir);
        stagingDir.mkdirs();

        ContentResolver cr = ctx.getContentResolver();
        String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
        List<DocCandidate> modelDocs = new ArrayList<>();
        List<DocCandidate> zipDocs = new ArrayList<>();
        collectTreeDocuments(cr, treeUri, rootDocId, "", 0, modelDocs, zipDocs);

        Map<String, Integer> bestScores = new HashMap<>();
        byte[] buf = new byte[64 * 1024];

        for (DocCandidate dc : modelDocs) {
            String canonical = normalizeModelFileName(dc.displayName);
            if (canonical == null) continue;
            int score = scorePathForLang(dc.relPath, lang);
            Integer prev = bestScores.get(canonical);
            if (prev != null && score < prev) continue;

            File out = new File(stagingDir, canonical);
            try (InputStream in = cr.openInputStream(dc.uri)) {
                if (in == null) continue;
                try (FileOutputStream fos = new FileOutputStream(out)) {
                    int n;
                    while ((n = in.read(buf)) != -1) {
                        fos.write(buf, 0, n);
                    }
                    fos.getFD().sync();
                }
                bestScores.put(canonical, score);
            }
        }

        // Convenience: if user selected a folder containing VoxNexus-ASR-*-mnn.zip instead of unzipped files
        if (!hasCoreWeights(stagingDir) && !zipDocs.isEmpty()) {
            DocCandidate bestZip = null;
            int bestZipScore = -1;
            for (DocCandidate zc : zipDocs) {
                int s = scorePathForLang(zc.relPath, lang);
                if (s > bestZipScore) {
                    bestZipScore = s;
                    bestZip = zc;
                }
            }
            if (bestZip != null) {
                try (InputStream zin = cr.openInputStream(bestZip.uri)) {
                    if (zin != null) {
                        extractZipStreamToStaging(zin, stagingDir, lang);
                    }
                }
            }
        }

        installStagingToTarget(ctx, stagingDir, targetDir,
                "Selected folder is missing required files (" + describeMissingCoreFiles(stagingDir)
                        + "). Ensure encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt are in the folder.");
    }

    public static LooseImportResult importFromLooseFileUris(
            Context ctx, List<Uri> uris, String lang) throws IOException {
        if (uris == null || uris.isEmpty()) {
            throw new IOException("No files selected.");
        }

        ContentResolver cr = ctx.getContentResolver();
        for (Uri u : uris) {
            String name = queryDisplayName(cr, u);
            if (name != null && name.toLowerCase(Locale.US).endsWith(".zip")) {
                importFromZipUri(ctx, u, lang);
                return new LooseImportResult(true, ALL_REQUIRED_FILES.length,
                        "Extracted model ZIP archive (" + name + ") and verified weights.");
            }
        }

        File targetDir = getModelDir(ctx, lang);
        File stagingDir = new File(targetDir.getParentFile(), targetDir.getName() + "_looseimport");
        deleteRecursive(stagingDir);
        stagingDir.mkdirs();

        byte[] buf = new byte[64 * 1024];
        List<String> importedNames = new ArrayList<>();

        for (Uri u : uris) {
            String rawName = queryDisplayName(cr, u);
            String canonical = normalizeModelFileName(rawName);
            if (canonical == null) continue;
            File out = new File(stagingDir, canonical);
            try (InputStream in = cr.openInputStream(u)) {
                if (in == null) continue;
                try (FileOutputStream fos = new FileOutputStream(out)) {
                    int n;
                    while ((n = in.read(buf)) != -1) {
                        fos.write(buf, 0, n);
                    }
                    fos.getFD().sync();
                }
                if (!importedNames.contains(canonical)) {
                    importedNames.add(canonical);
                }
            }
        }

        if (importedNames.isEmpty()) {
            deleteRecursive(stagingDir);
            throw new IOException("Selected file(s) did not match encoder.mnn, decoder.mnn, joiner.mnn, or tokens.txt.");
        }

        if (hasCoreWeights(stagingDir)) {
            installStagingToTarget(ctx, stagingDir, targetDir, "Incomplete model selection.");
            return new LooseImportResult(true, importedNames.size(),
                    "Imported all 4 core model files + LICENSE & NOTICE.");
        }

        if (hasCoreWeights(targetDir)) {
            deleteRecursive(stagingDir);
            throw new IOException("Selected only " + importedNames.size()
                    + " file(s) while a complete model is already installed. Long-press in the file picker to select all 4 files (encoder.mnn, decoder.mnn, joiner.mnn, tokens.txt) together.");
        }

        // Incremental loose-file import when installing for the first time (supports picking 1-by-1)
        if (!targetDir.exists()) targetDir.mkdirs();
        for (String name : importedNames) {
            File src = new File(stagingDir, name);
            File dst = new File(targetDir, name);
            if (dst.exists()) dst.delete();
            copyFile(src, dst);
        }
        deleteRecursive(stagingDir);

        if (hasCoreWeights(targetDir)) {
            ensureCompanionLicenseFiles(ctx, targetDir);
            return new LooseImportResult(true, importedNames.size(),
                    "All 4 core model files are now complete!");
        }

        int readyCore = countPresentCoreWeights(targetDir);
        String missingCore = describeMissingCoreFiles(targetDir);
        return new LooseImportResult(false, importedNames.size(),
                String.format(Locale.US,
                        "Saved %s (%d/4 core files ready). Still missing: %s. Tip: Long-press files in the picker to select multiple at once.",
                        String.join(", ", importedNames), readyCore, missingCore));
    }

    /**
     * Local filesystem import helper used by CLI / automated verification (--es auto_test_import_path).
     */
    public static void importFromLocalPath(Context ctx, File sourceZipOrDir, String lang) throws IOException {
        if (sourceZipOrDir == null || !sourceZipOrDir.exists()) {
            throw new IOException("Import path does not exist: " + sourceZipOrDir);
        }
        File targetDir = getModelDir(ctx, lang);
        File stagingDir = new File(targetDir.getParentFile(), targetDir.getName() + "_localimport");
        deleteRecursive(stagingDir);
        stagingDir.mkdirs();

        if (sourceZipOrDir.isFile()) {
            try (InputStream fis = new FileInputStream(sourceZipOrDir)) {
                extractZipStreamToStaging(fis, stagingDir, lang);
            } catch (IOException e) {
                deleteRecursive(stagingDir);
                throw e;
            }
        } else if (sourceZipOrDir.isDirectory()) {
            Map<String, Integer> bestScores = new HashMap<>();
            collectLocalDirFiles(sourceZipOrDir, "", 0, lang, stagingDir, bestScores);
        }

        installStagingToTarget(ctx, stagingDir, targetDir,
                "Import source is missing required files: " + describeMissingCoreFiles(stagingDir));
    }

    private static void collectLocalDirFiles(
            File dir, String relPrefix, int depth, String lang,
            File stagingDir, Map<String, Integer> bestScores) throws IOException {
        if (depth > 3 || dir == null || !dir.isDirectory()) return;
        File[] children = dir.listFiles();
        if (children == null) return;
        for (File c : children) {
            String name = c.getName();
            if (name.startsWith(".") || "__MACOSX".equalsIgnoreCase(name)) continue;
            String rel = relPrefix.isEmpty() ? name : (relPrefix + "/" + name);
            if (c.isDirectory()) {
                collectLocalDirFiles(c, rel, depth + 1, lang, stagingDir, bestScores);
            } else if (c.isFile()) {
                String canonical = normalizeModelFileName(name);
                if (canonical == null) continue;
                int score = scorePathForLang(rel, lang);
                Integer prev = bestScores.get(canonical);
                if (prev != null && score < prev) continue;
                copyFile(c, new File(stagingDir, canonical));
                bestScores.put(canonical, score);
            }
        }
    }

    private static void collectTreeDocuments(
            ContentResolver cr,
            Uri treeUri,
            String parentDocId,
            String relPrefix,
            int depth,
            List<DocCandidate> outModelDocs,
            List<DocCandidate> outZipDocs) {
        if (depth > 3) return;
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentDocId);
        String[] proj = {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE
        };
        try (Cursor c = cr.query(childrenUri, proj, null, null, null)) {
            if (c == null) return;
            while (c.moveToNext()) {
                String docId = c.getString(0);
                String name = c.getString(1);
                String mime = c.getString(2);
                if (docId == null || name == null) continue;
                if (name.startsWith(".") || "__MACOSX".equalsIgnoreCase(name)) continue;

                String relPath = relPrefix.isEmpty() ? name : (relPrefix + "/" + name);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    collectTreeDocuments(cr, treeUri, docId, relPath, depth + 1, outModelDocs, outZipDocs);
                } else {
                    Uri docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, docId);
                    if (normalizeModelFileName(name) != null) {
                        outModelDocs.add(new DocCandidate(docUri, relPath, name));
                    } else if (name.toLowerCase(Locale.US).endsWith(".zip")) {
                        outZipDocs.add(new DocCandidate(docUri, relPath, name));
                    }
                }
            }
        } catch (Throwable ignored) {
        }
    }

    private static String queryDisplayName(ContentResolver cr, Uri uri) {
        if (uri == null) return null;
        try (Cursor c = cr.query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                String name = c.getString(0);
                if (name != null && !name.trim().isEmpty()) return name.trim();
            }
        } catch (Throwable ignored) {
        }
        String seg = uri.getLastPathSegment();
        if (seg != null) {
            int colon = seg.lastIndexOf(':');
            int slash = seg.lastIndexOf('/');
            int cut = Math.max(colon, slash);
            return (cut >= 0 && cut + 1 < seg.length()) ? seg.substring(cut + 1) : seg;
        }
        return null;
    }

    private static void extractZipStreamToStaging(
            InputStream rawIn, File stagingDir, String lang) throws IOException {
        Map<String, Integer> bestScores = new HashMap<>();
        String stagingCanonical = stagingDir.getCanonicalPath();
        try (ZipInputStream zis = new ZipInputStream(new BufferedInputStream(rawIn))) {
            ZipEntry entry;
            byte[] buf = new byte[64 * 1024];
            while ((entry = zis.getNextEntry()) != null) {
                if (entry.isDirectory()) continue;
                String rawEntryName = entry.getName();
                if (rawEntryName == null || rawEntryName.contains("__MACOSX")) continue;

                String canonical = normalizeModelFileName(rawEntryName);
                if (canonical == null) continue;

                int score = scorePathForLang(rawEntryName, lang);
                Integer prev = bestScores.get(canonical);
                if (prev != null && score < prev) continue;

                File out = new File(stagingDir, canonical);
                if (!out.getCanonicalPath().startsWith(stagingCanonical)) {
                    throw new IOException("Blocked unsafe ZIP entry: " + rawEntryName);
                }
                try (FileOutputStream fos = new FileOutputStream(out)) {
                    int n;
                    while ((n = zis.read(buf)) != -1) {
                        fos.write(buf, 0, n);
                    }
                    fos.getFD().sync();
                }
                bestScores.put(canonical, score);
            }
        }
    }

    private static void installStagingToTarget(
            Context ctx, File stagingDir, File targetDir, String incompleteMsg) throws IOException {
        if (!hasCoreWeights(stagingDir)) {
            deleteRecursive(stagingDir);
            throw new IOException(incompleteMsg);
        }
        ensureCompanionLicenseFiles(ctx, stagingDir, targetDir.getName());
        if (!targetDir.exists()) targetDir.mkdirs();
        for (String name : ALL_REQUIRED_FILES) {
            File src = new File(stagingDir, name);
            File dst = new File(targetDir, name);
            if (dst.exists()) dst.delete();
            copyFile(src, dst);
        }
        deleteRecursive(stagingDir);
    }

    public static File copyContentUriToTempWav(Context ctx, Uri uri) throws IOException {
        File tmpDir = new File(ctx.getCacheDir(), "picked_audio");
        if (!tmpDir.exists()) tmpDir.mkdirs();
        File dst = new File(tmpDir, "picked_input.wav");
        try (InputStream in = ctx.getContentResolver().openInputStream(uri);
             FileOutputStream fos = new FileOutputStream(dst)) {
            if (in == null) throw new IOException("Unable to open selected audio file.");
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = in.read(buf)) != -1) {
                fos.write(buf, 0, n);
            }
        }
        return dst;
    }

    public static short[] readMono16kWavPcm16(File wavFile) throws IOException {
        byte[] all = readAllBytes(wavFile);
        if (all.length < 44) throw new IOException("Invalid WAV header");
        ByteBuffer bb = ByteBuffer.wrap(all).order(ByteOrder.LITTLE_ENDIAN);
        int pos = 12;
        int channels = 1;
        int sampleRate = 16000;
        int bitsPerSample = 16;
        while (pos + 8 <= all.length) {
            String cid = new String(all, pos, 4, StandardCharsets.US_ASCII);
            int csz = bb.getInt(pos + 4);
            int dataStart = pos + 8;
            if ("fmt ".equals(cid) && csz >= 16 && dataStart + 16 <= all.length) {
                channels = bb.getShort(dataStart + 2) & 0xFFFF;
                sampleRate = bb.getInt(dataStart + 4);
                bitsPerSample = bb.getShort(dataStart + 14) & 0xFFFF;
            } else if ("data".equals(cid)) {
                int avail = Math.min(csz, all.length - dataStart);
                if (bitsPerSample != 16 || channels <= 0) {
                    throw new IOException("Expected 16-bit PCM WAV");
                }
                int frames = avail / (2 * channels);
                short[] mono = new short[frames];
                for (int i = 0; i < frames; i++) {
                    int acc = 0;
                    for (int c = 0; c < channels; c++) {
                        acc += bb.getShort(dataStart + (i * channels + c) * 2);
                    }
                    mono[i] = (short) (acc / channels);
                }
                if (sampleRate == 16000) return mono;
                double ratio = (double) sampleRate / 16000.0;
                int outLen = (int) (mono.length / ratio);
                short[] resampled = new short[outLen];
                for (int i = 0; i < outLen; i++) {
                    int idx = Math.min((int) (i * ratio), mono.length - 1);
                    resampled[i] = mono[idx];
                }
                return resampled;
            }
            pos = dataStart + csz + (csz & 1);
        }
        throw new IOException("No PCM data chunk in WAV");
    }

    public static String readAssetText(Context ctx, String assetPath) {
        try (InputStream in = ctx.getAssets().open(assetPath)) {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) bos.write(buf, 0, n);
            return new String(bos.toByteArray(), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "";
        }
    }

    private static byte[] readAllBytes(File f) throws IOException {
        try (FileInputStream fis = new FileInputStream(f);
             ByteArrayOutputStream bos = new ByteArrayOutputStream((int) Math.min(f.length(), 8_388_608L))) {
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = fis.read(buf)) != -1) bos.write(buf, 0, n);
            return bos.toByteArray();
        }
    }

    private static void copyAssetToFile(AssetManager am, String assetPath, File dst) throws IOException {
        File tmp = new File(dst.getParentFile(), dst.getName() + ".tmp");
        try (InputStream in = am.open(assetPath);
             FileOutputStream fos = new FileOutputStream(tmp)) {
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = in.read(buf)) != -1) fos.write(buf, 0, n);
            fos.getFD().sync();
        }
        if (dst.exists()) dst.delete();
        if (!tmp.renameTo(dst)) {
            copyFile(tmp, dst);
            tmp.delete();
        }
    }

    private static void copyFile(File src, File dst) throws IOException {
        try (FileInputStream fis = new FileInputStream(src);
             FileOutputStream fos = new FileOutputStream(dst)) {
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = fis.read(buf)) != -1) fos.write(buf, 0, n);
            fos.getFD().sync();
        }
    }

    public static void deleteRecursive(File f) {
        if (f == null || !f.exists()) return;
        File[] children = f.listFiles();
        if (children != null) {
            for (File c : children) deleteRecursive(c);
        }
        f.delete();
    }
}
