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

import android.Manifest;
import android.app.Activity;
import android.app.Dialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.text.TextUtils;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

public class MainActivity extends Activity {
    private static final String TAG = "VoxNexusASR";
    private static final String PREFS_NAME = "voxnexus_asr_prefs";
    private static final String KEY_NOTICE_ACK = "registration_notice_ack_v1";
    private static final String KEY_SAVED_HF_TOKEN = "saved_hf_token";

    private static final int REQ_RECORD_AUDIO = 1001;
    private static final int REQ_IMPORT_MODEL_ZIP = 1002;
    private static final int REQ_PICK_WAV_OFFLINE = 1003;
    private static final int REQ_IMPORT_MODEL_DIR = 1004;
    private static final int REQ_IMPORT_LOOSE_FILES = 1005;
    private static final int REQ_PICK_WAV_STREAM = 1006;

    // BrandPalette matching macOS/iOS ContentView.swift
    private static final int COL_BG_CANVAS = Color.parseColor("#0B1220");
    private static final int COL_CARD_BG = Color.parseColor("#131D30");
    private static final int COL_CARD_ELEVATED = Color.parseColor("#19263E");
    private static final int COL_CARD_BORDER = Color.parseColor("#2B3D5E");
    private static final int COL_TEXT_PRIMARY = Color.parseColor("#F4F7FC");
    private static final int COL_TEXT_SECONDARY = Color.parseColor("#A2B2CC");
    private static final int COL_TEXT_MUTED = Color.parseColor("#7E91B0");
    private static final int COL_ACCENT_CYAN = Color.parseColor("#09D5EE");
    private static final int COL_ACCENT_BLUE = Color.parseColor("#38BDF8");
    private static final int COL_ACCENT_VIOLET = Color.parseColor("#A78BFA");
    private static final int COL_OK_GREEN = Color.parseColor("#10B981");
    private static final int COL_WARN_AMBER = Color.parseColor("#F59E0B");
    private static final int COL_DANGER_RED = Color.parseColor("#EF4444");

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService workerPool = Executors.newSingleThreadExecutor();
    private final TelemetrySampler telemetry = new TelemetrySampler();

    private String selectedLang = "zh";
    private String loadedLang = null;
    private int selectedThreads = 2;
    private int loadedThreads = 0;
    private volatile long engineHandle = 0L;
    private volatile double lastColdLoadMs = 0.0;
    private File unpackedVadFile;

    private int activeTab = 0; // 0 = Streaming (60 ms), 1 = Offline File
    private final AtomicBoolean isMicRecording = new AtomicBoolean(false);
    private final AtomicBoolean isBusy = new AtomicBoolean(false);
    private volatile Thread micThread;

    // Telemetry HUD state (mirrors macOS TelemetrySnapshot)
    private double hudRtf = 0.0;
    private double hudFirstTokenMs = 0.0;
    private double hudDecodeMs = 0.0;
    private double hudAudioSec = 0.0;
    private double hudAsrMemCurrentMb = 0.0;
    private double hudAsrMemAvgMb = 0.0;
    private double hudAsrMemPeakMb = 0.0;
    private double hudUiShellMb = 0.0;
    private double hudAsrCpuCurrentPct = 0.0;
    private double hudAsrCpuAvgPct = 0.0;
    private double hudAsrCpuPeakPct = 0.0;
    private int hudSysCores = 1;
    private int hudSysCpuMode = VoxNexusAsrBridge.SYS_CPU_ISOLATED;
    private double hudSysCpuPct = -1.0;
    private double hudSysMemUsedGb = 0.0;
    private double hudSysMemTotalGb = 0.0;
    private boolean hudHasRunStats = false;
    private boolean lastRunWasFile = false;
    private int hudVadSegments = 0;
    private String lastRunSourceLabel = "Idle";
    private String rawTranscriptText = "";

    // UI references — Header & Controls
    private TextView tvModelPill;
    private Button btnManageModels;
    private Button btnLangZh;
    private Button btnLangEn;
    private Button btnTabStream;
    private Button btnTabOffline;
    private TextView tvCpuLockLabel;
    private Button btnThread1;
    private Button btnThread2;
    private Button btnThread4;

    // UI references — Action Bar
    private LinearLayout panelStreamControls;
    private LinearLayout panelOfflineControls;
    private Button btnMicToggle;
    private Button btnStreamSample;
    private Button btnStreamPickWav;
    private Button btnOfflineSample;
    private Button btnOfflinePickWav;

    // UI references — 4-Card Telemetry HUD
    private MetricCardViews cardRtf;
    private MetricCardViews cardLatency;
    private MetricCardViews cardMemory;
    private MetricCardViews cardCpu;

    // UI references — Transcript & Footer
    private TextView tvSourceBadge;
    private Button btnCopyTranscript;
    private Button btnClearTranscript;
    private LinearLayout emptyModelBanner;
    private TextView tvEmptyModelTitle;
    private TextView tvEmptyModelBody;
    private TextView tvTranscript;
    private TextView tvVadPill;
    private TextView tvModeSubStatus;

    private static final class MetricCardViews {
        final LinearLayout root;
        final TextView tvTitle;
        final TextView tvBadge;
        final TextView tvValue;
        final TextView tvPrimaryDetail;
        final TextView tvSystemDetail;
        final int accentColor;

        MetricCardViews(
                LinearLayout root,
                TextView tvTitle,
                TextView tvBadge,
                TextView tvValue,
                TextView tvPrimaryDetail,
                TextView tvSystemDetail,
                int accentColor) {
            this.root = root;
            this.tvTitle = tvTitle;
            this.tvBadge = tvBadge;
            this.tvValue = tvValue;
            this.tvPrimaryDetail = tvPrimaryDetail;
            this.tvSystemDetail = tvSystemDetail;
            this.accentColor = accentColor;
        }
    }

    // 1.0 s foreground-only System RAM & CPU ticker (paused in onStop, resumed in onStart)
    private final Runnable sysTelemetryTick = new Runnable() {
        @Override
        public void run() {
            pollSystemTelemetryNow();
            uiHandler.postDelayed(this, 1000L);
        }
    };

    private boolean isConfigLocked() {
        return isMicRecording.get() || isBusy.get();
    }

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    private static int withAlpha(int color, int alpha) {
        return Color.argb(alpha, Color.red(color), Color.green(color), Color.blue(color));
    }

    private GradientDrawable roundedBg(int fill, int stroke, float radDp) {
        GradientDrawable gd = new GradientDrawable();
        gd.setColor(fill);
        gd.setCornerRadius(dp(radDp));
        if (stroke != 0) gd.setStroke(dp(1), stroke);
        return gd;
    }

    private static void enableSingleLineAutoShrink(TextView tv, int minSp, int maxSp) {
        tv.setSingleLine(true);
        tv.setMaxLines(1);
        tv.setEllipsize(TextUtils.TruncateAt.END);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            tv.setAutoSizeTextTypeUniformWithConfiguration(
                    minSp, maxSp, 1, TypedValue.COMPLEX_UNIT_SP);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        hudSysCores = telemetry.getNumCores();

        buildDarkContentView();

        try {
            unpackedVadFile = ModelRepository.ensureBundledAssetsUnpacked(this);
        } catch (Throwable t) {
            Log.e(TAG, "Failed unpacking bundled Silero VAD / sample WAVs", t);
        }

        pollSystemTelemetryNow();
        refreshAllControlsUi();
        refreshTelemetryHudUi();

        Intent startIntent = getIntent();
        boolean isAutoTest = startIntent != null && startIntent.hasExtra("auto_test_lang");
        if (!isAutoTest) {
            SharedPreferences sp = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
            if (!sp.getBoolean(KEY_NOTICE_ACK, false)) {
                showRegistrationNoticeDialog();
            }
            // Wait until DecorView renders Frame 1 and HWUI swapchain settles before locking UI shell baseline
            getWindow().getDecorView().post(() -> uiHandler.postDelayed(() -> {
                if (isFinishing() || isDestroyed()) return;
                telemetry.captureSettledUiBaseline(engineHandle != 0L);
                pollSystemTelemetryNow();
                maybeAutoLoadSelectedModel();
            }, 220L));
        } else {
            getWindow().getDecorView().post(() -> uiHandler.postDelayed(() -> {
                if (isFinishing() || isDestroyed()) return;
                telemetry.captureSettledUiBaseline(engineHandle != 0L);
                handleAutoTestIntent(startIntent);
            }, 220L));
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        uiHandler.removeCallbacks(sysTelemetryTick);
        uiHandler.post(sysTelemetryTick);
    }

    @Override
    protected void onStop() {
        uiHandler.removeCallbacks(sysTelemetryTick);
        super.onStop();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (intent != null && intent.hasExtra("auto_test_lang")) {
            handleAutoTestIntent(intent);
        }
    }

    @Override
    protected void onDestroy() {
        uiHandler.removeCallbacksAndMessages(null);
        isMicRecording.set(false);
        workerPool.execute(() -> {
            joinMicThreadQuietly();
            long h = engineHandle;
            engineHandle = 0L;
            loadedLang = null;
            loadedThreads = 0;
            if (h != 0L) {
                VoxNexusAsrBridge.nativeDestroyEngine(h);
            }
        });
        workerPool.shutdown();
        super.onDestroy();
    }

    private void joinMicThreadQuietly() {
        Thread t = micThread;
        if (t != null && t != Thread.currentThread()) {
            try {
                t.join(1500L);
            } catch (InterruptedException ignored) {
                Thread.currentThread().interrupt();
            }
        }
    }

    // ==================== Layout Construction ====================

    private void buildDarkContentView() {
        LinearLayout outer = new LinearLayout(this);
        outer.setOrientation(LinearLayout.VERTICAL);
        outer.setBackgroundColor(COL_BG_CANVAS);

        // 1. Top Header Bar (matches iOS/macOS Header)
        LinearLayout topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.VERTICAL);
        topBar.setPadding(dp(14), dp(10), dp(14), dp(10));
        topBar.setBackgroundColor(COL_CARD_BG);

        LinearLayout headerRow1 = new LinearLayout(this);
        headerRow1.setOrientation(LinearLayout.HORIZONTAL);
        headerRow1.setGravity(Gravity.CENTER_VERTICAL);

        TextView tvTitle = new TextView(this);
        tvTitle.setText("VoxNexus OpenASR");
        tvTitle.setTextColor(COL_TEXT_PRIMARY);
        tvTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17f);
        tvTitle.setTypeface(Typeface.DEFAULT_BOLD);
        tvTitle.setSingleLine(true);
        headerRow1.addView(tvTitle);

        View headerSpacer1 = new View(this);
        headerRow1.addView(headerSpacer1, new LinearLayout.LayoutParams(0, dp(1), 1f));

        TextView tvVer = new TextView(this);
        tvVer.setText("v0.1.0 · MNN 3.6.2");
        tvVer.setTextColor(COL_ACCENT_CYAN);
        tvVer.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        tvVer.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tvVer.setSingleLine(true);
        tvVer.setPadding(dp(8), dp(2), dp(8), dp(2));
        tvVer.setBackground(roundedBg(withAlpha(COL_ACCENT_CYAN, 36), 0, 99));
        headerRow1.addView(tvVer, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        topBar.addView(headerRow1, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout headerRow2 = new LinearLayout(this);
        headerRow2.setOrientation(LinearLayout.HORIZONTAL);
        headerRow2.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams hr2Lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hr2Lp.topMargin = dp(7);

        tvModelPill = new TextView(this);
        tvModelPill.setText("● Not Installed");
        tvModelPill.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        tvModelPill.setTypeface(Typeface.DEFAULT_BOLD);
        tvModelPill.setSingleLine(true);
        tvModelPill.setPadding(dp(8), dp(4), dp(8), dp(4));
        headerRow2.addView(tvModelPill, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        View headerSpacer2 = new View(this);
        headerRow2.addView(headerSpacer2, new LinearLayout.LayoutParams(0, dp(1), 1f));

        btnManageModels = makeTopPillBtn("Models", COL_ACCENT_CYAN, COL_CARD_ELEVATED);
        btnManageModels.setOnClickListener(v -> {
            if (!isConfigLocked()) {
                showModelManagerDialog();
            }
        });
        LinearLayout.LayoutParams mdlLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(28));
        mdlLp.rightMargin = dp(5);
        headerRow2.addView(btnManageModels, mdlLp);

        Button btnRegister = makeTopPillBtn("Register", COL_OK_GREEN, withAlpha(COL_OK_GREEN, 28));
        btnRegister.setOnClickListener(v -> showRegistrationNoticeDialog());
        LinearLayout.LayoutParams regLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(28));
        regLp.rightMargin = dp(5);
        headerRow2.addView(btnRegister, regLp);

        Button btnLicenses = makeTopPillBtn("Legal", COL_TEXT_SECONDARY, COL_CARD_ELEVATED);
        btnLicenses.setOnClickListener(v -> startActivity(new Intent(this, LicenseActivity.class)));
        headerRow2.addView(btnLicenses, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(28)));

        topBar.addView(headerRow2, hr2Lp);

        View topBorder = new View(this);
        topBorder.setBackgroundColor(COL_CARD_BORDER);
        outer.addView(topBar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        outer.addView(topBorder, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(1)));

        // Scrollable Body
        ScrollView scroll = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(12), dp(10), dp(12), dp(20));

        // 2. Controls Card (Language + Mode + CPU 1T/2T/4T with Lock Indicator)
        LinearLayout controlsCard = makeCard();

        LinearLayout langRow = new LinearLayout(this);
        langRow.setOrientation(LinearLayout.HORIZONTAL);
        btnLangZh = makeSegmentBtn("Chinese (ZH-28M)");
        btnLangZh.setOnClickListener(v -> selectLanguage("zh"));
        LinearLayout.LayoutParams zhLp = new LinearLayout.LayoutParams(0, dp(36), 1f);
        zhLp.rightMargin = dp(6);
        langRow.addView(btnLangZh, zhLp);

        btnLangEn = makeSegmentBtn("English (EN-24M)");
        btnLangEn.setOnClickListener(v -> selectLanguage("en"));
        langRow.addView(btnLangEn, new LinearLayout.LayoutParams(0, dp(36), 1f));
        controlsCard.addView(langRow, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        LinearLayout modeRow = new LinearLayout(this);
        modeRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams modeRowLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        modeRowLp.topMargin = dp(7);

        btnTabStream = makeSegmentBtn("Streaming (60 ms)");
        btnTabStream.setOnClickListener(v -> switchModeTab(0));
        LinearLayout.LayoutParams stLp = new LinearLayout.LayoutParams(0, dp(34), 1f);
        stLp.rightMargin = dp(6);
        modeRow.addView(btnTabStream, stLp);

        btnTabOffline = makeSegmentBtn("Offline File");
        btnTabOffline.setOnClickListener(v -> switchModeTab(1));
        modeRow.addView(btnTabOffline, new LinearLayout.LayoutParams(0, dp(34), 1f));
        controlsCard.addView(modeRow, modeRowLp);

        LinearLayout threadRow = new LinearLayout(this);
        threadRow.setOrientation(LinearLayout.HORIZONTAL);
        threadRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams threadRowLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        threadRowLp.topMargin = dp(7);

        tvCpuLockLabel = new TextView(this);
        tvCpuLockLabel.setText("CPU Threads:");
        tvCpuLockLabel.setTextColor(COL_TEXT_SECONDARY);
        tvCpuLockLabel.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvCpuLockLabel.setTypeface(Typeface.DEFAULT_BOLD);
        tvCpuLockLabel.setSingleLine(true);
        threadRow.addView(tvCpuLockLabel, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        btnThread1 = makeThreadBtn("1T", 1);
        btnThread2 = makeThreadBtn("2T", 2);
        btnThread4 = makeThreadBtn("4T", 4);
        LinearLayout.LayoutParams tb1Lp = new LinearLayout.LayoutParams(dp(50), dp(31));
        tb1Lp.rightMargin = dp(5);
        LinearLayout.LayoutParams tb2Lp = new LinearLayout.LayoutParams(dp(50), dp(31));
        tb2Lp.rightMargin = dp(5);
        LinearLayout.LayoutParams tb4Lp = new LinearLayout.LayoutParams(dp(50), dp(31));
        threadRow.addView(btnThread1, tb1Lp);
        threadRow.addView(btnThread2, tb2Lp);
        threadRow.addView(btnThread4, tb4Lp);
        controlsCard.addView(threadRow, threadRowLp);

        body.addView(controlsCard, cardMarginLp());

        // 3. Action Bar Card (Streaming vs Offline actions)
        LinearLayout actionCard = makeCard();

        panelStreamControls = new LinearLayout(this);
        panelStreamControls.setOrientation(LinearLayout.VERTICAL);

        btnMicToggle = makeActionBtn("● Start Live Mic", COL_BG_CANVAS, COL_ACCENT_CYAN, COL_ACCENT_CYAN);
        btnMicToggle.setOnClickListener(v -> toggleLiveMicrophone());
        panelStreamControls.addView(btnMicToggle, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38)));

        LinearLayout streamFileRow = new LinearLayout(this);
        streamFileRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams sfrLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        sfrLp.topMargin = dp(7);

        btnStreamSample = makeActionBtn("▶ Sample (4.0s)", COL_TEXT_PRIMARY, COL_CARD_ELEVATED, withAlpha(COL_ACCENT_CYAN, 120));
        btnStreamSample.setOnClickListener(v -> runStreamingSample());
        LinearLayout.LayoutParams ssLp = new LinearLayout.LayoutParams(0, dp(36), 1f);
        ssLp.rightMargin = dp(6);
        streamFileRow.addView(btnStreamSample, ssLp);

        btnStreamPickWav = makeActionBtn("Stream WAV...", COL_TEXT_SECONDARY, COL_CARD_ELEVATED, COL_CARD_BORDER);
        btnStreamPickWav.setOnClickListener(v -> pickWavFile(true));
        streamFileRow.addView(btnStreamPickWav, new LinearLayout.LayoutParams(0, dp(36), 1f));

        panelStreamControls.addView(streamFileRow, sfrLp);
        actionCard.addView(panelStreamControls);

        panelOfflineControls = new LinearLayout(this);
        panelOfflineControls.setOrientation(LinearLayout.HORIZONTAL);

        btnOfflineSample = makeActionBtn("⚡ Transcribe Sample (4.0s)", COL_BG_CANVAS, COL_ACCENT_CYAN, COL_ACCENT_CYAN);
        btnOfflineSample.setOnClickListener(v -> runOfflineBuiltinSample());
        LinearLayout.LayoutParams osLp = new LinearLayout.LayoutParams(0, dp(38), 1.15f);
        osLp.rightMargin = dp(6);
        panelOfflineControls.addView(btnOfflineSample, osLp);

        btnOfflinePickWav = makeActionBtn("Select WAV...", COL_TEXT_PRIMARY, COL_CARD_ELEVATED, COL_CARD_BORDER);
        btnOfflinePickWav.setOnClickListener(v -> pickWavFile(false));
        panelOfflineControls.addView(btnOfflinePickWav, new LinearLayout.LayoutParams(0, dp(38), 0.85f));
        actionCard.addView(panelOfflineControls);

        body.addView(actionCard, cardMarginLp());

        // 4. 4-Card Telemetry HUD (2x2 Grid matching macOS ContentView.swift)
        LinearLayout gridRow1 = new LinearLayout(this);
        gridRow1.setOrientation(LinearLayout.HORIZONTAL);
        cardRtf = buildMetricCard("RTF", "0.0000", "ASR Compute / Audio", "Cold Load: 0.0 ms", COL_ACCENT_CYAN);
        cardLatency = buildMetricCard("FIRST TOKEN", "0.0 ms", "Total Compute: 0.0 ms", "Silero VAD: 0 seg", COL_ACCENT_BLUE);

        LinearLayout.LayoutParams c1Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        c1Lp.rightMargin = dp(8);
        gridRow1.addView(cardRtf.root, c1Lp);
        gridRow1.addView(cardLatency.root, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams gr1Outer = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        gr1Outer.bottomMargin = dp(8);
        body.addView(gridRow1, gr1Outer);

        LinearLayout gridRow2 = new LinearLayout(this);
        gridRow2.setOrientation(LinearLayout.HORIZONTAL);
        cardMemory = buildMetricCard("ASR MEMORY", "0.0 MB", "No ASR Model Installed", "Sys --/-- GB · UI --M", COL_OK_GREEN);
        cardCpu = buildMetricCard("ASR CPU LOAD", "0.0 %", "ASR Idle (2-Thread Engine)", "8-Core CPU", COL_ACCENT_VIOLET);

        LinearLayout.LayoutParams c3Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        c3Lp.rightMargin = dp(8);
        gridRow2.addView(cardMemory.root, c3Lp);
        gridRow2.addView(cardCpu.root, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        body.addView(gridRow2, cardMarginLp());

        // 5. Transcript Output Card
        LinearLayout transcriptCard = makeCard();

        LinearLayout transHeader = new LinearLayout(this);
        transHeader.setOrientation(LinearLayout.HORIZONTAL);
        transHeader.setGravity(Gravity.CENTER_VERTICAL);

        TextView tvTransLbl = new TextView(this);
        tvTransLbl.setText("TRANSCRIPT");
        tvTransLbl.setTextColor(COL_TEXT_SECONDARY);
        tvTransLbl.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tvTransLbl.setTypeface(Typeface.DEFAULT_BOLD);
        tvTransLbl.setSingleLine(true);
        transHeader.addView(tvTransLbl);

        tvSourceBadge = new TextView(this);
        tvSourceBadge.setText("Idle");
        tvSourceBadge.setTextColor(COL_ACCENT_CYAN);
        tvSourceBadge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 9.5f);
        tvSourceBadge.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tvSourceBadge.setSingleLine(true);
        tvSourceBadge.setMaxWidth(dp(145));
        tvSourceBadge.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        tvSourceBadge.setPadding(dp(7), dp(2), dp(7), dp(2));
        tvSourceBadge.setBackground(roundedBg(withAlpha(COL_ACCENT_CYAN, 32), 0, 99));
        LinearLayout.LayoutParams srcLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        srcLp.leftMargin = dp(6);
        transHeader.addView(tvSourceBadge, srcLp);

        View transSpacer = new View(this);
        transHeader.addView(transSpacer, new LinearLayout.LayoutParams(0, dp(1), 1f));

        btnCopyTranscript = makeMiniUtilityBtn("Copy", COL_TEXT_PRIMARY);
        btnCopyTranscript.setOnClickListener(v -> copyTranscriptToClipboard());
        LinearLayout.LayoutParams cpLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(26));
        cpLp.rightMargin = dp(5);
        transHeader.addView(btnCopyTranscript, cpLp);

        btnClearTranscript = makeMiniUtilityBtn("Clear", COL_TEXT_SECONDARY);
        btnClearTranscript.setOnClickListener(v -> clearTranscript());
        transHeader.addView(btnClearTranscript, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(26)));

        transcriptCard.addView(transHeader, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        // Empty-model onboarding banner inside transcript card
        emptyModelBanner = new LinearLayout(this);
        emptyModelBanner.setOrientation(LinearLayout.VERTICAL);
        emptyModelBanner.setGravity(Gravity.CENTER_HORIZONTAL);
        emptyModelBanner.setPadding(dp(12), dp(14), dp(12), dp(10));

        tvEmptyModelTitle = new TextView(this);
        tvEmptyModelTitle.setTextColor(COL_TEXT_PRIMARY);
        tvEmptyModelTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13.5f);
        tvEmptyModelTitle.setTypeface(Typeface.DEFAULT_BOLD);
        tvEmptyModelTitle.setGravity(Gravity.CENTER);
        emptyModelBanner.addView(tvEmptyModelTitle);

        tvEmptyModelBody = new TextView(this);
        tvEmptyModelBody.setTextColor(COL_TEXT_SECONDARY);
        tvEmptyModelBody.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvEmptyModelBody.setGravity(Gravity.CENTER);
        tvEmptyModelBody.setPadding(0, dp(6), 0, dp(10));
        emptyModelBanner.addView(tvEmptyModelBody);

        Button btnOpenImporter = makeActionBtn("Open Model Importer", COL_BG_CANVAS, COL_ACCENT_CYAN, COL_ACCENT_CYAN);
        btnOpenImporter.setOnClickListener(v -> showModelManagerDialog());
        emptyModelBanner.addView(btnOpenImporter, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(34)));
        transcriptCard.addView(emptyModelBanner);

        // Transcript text box
        LinearLayout transcriptBox = new LinearLayout(this);
        transcriptBox.setOrientation(LinearLayout.VERTICAL);
        transcriptBox.setMinimumHeight(dp(105));
        transcriptBox.setPadding(dp(10), dp(10), dp(10), dp(10));
        transcriptBox.setBackground(roundedBg(COL_BG_CANVAS, COL_CARD_BORDER, 9));
        LinearLayout.LayoutParams tbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tbLp.topMargin = dp(8);

        tvTranscript = new TextView(this);
        tvTranscript.setText("Tap 'Sample (4.0s)' or 'Start Live Mic' to begin 100% on-device speech recognition...");
        tvTranscript.setTextColor(COL_TEXT_MUTED);
        tvTranscript.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14.5f);
        tvTranscript.setLineSpacing(dp(3), 1.0f);
        tvTranscript.setTextIsSelectable(true);
        transcriptBox.addView(tvTranscript);
        transcriptCard.addView(transcriptBox, tbLp);

        // Footer Status Strip inside Transcript Card
        LinearLayout footerRow = new LinearLayout(this);
        footerRow.setOrientation(LinearLayout.HORIZONTAL);
        footerRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams frLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        frLp.topMargin = dp(8);

        tvModeSubStatus = new TextView(this);
        tvModeSubStatus.setText("Ready · 100% On-Device · Zero Cloud Upload");
        tvModeSubStatus.setTextColor(COL_TEXT_SECONDARY);
        tvModeSubStatus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        tvModeSubStatus.setMaxLines(2);
        tvModeSubStatus.setEllipsize(TextUtils.TruncateAt.END);
        footerRow.addView(tvModeSubStatus, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        tvVadPill = new TextView(this);
        tvVadPill.setText("VAD Standby");
        tvVadPill.setTextColor(COL_TEXT_SECONDARY);
        tvVadPill.setTextSize(TypedValue.COMPLEX_UNIT_SP, 9.5f);
        tvVadPill.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tvVadPill.setSingleLine(true);
        tvVadPill.setPadding(dp(7), dp(3), dp(7), dp(3));
        tvVadPill.setBackground(roundedBg(COL_CARD_ELEVATED, COL_CARD_BORDER, 99));
        LinearLayout.LayoutParams vpLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        vpLp.leftMargin = dp(8);
        footerRow.addView(tvVadPill, vpLp);

        transcriptCard.addView(footerRow, frLp);
        body.addView(transcriptCard);

        scroll.addView(body);
        outer.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(outer);

        outer.setOnApplyWindowInsetsListener((v, insets) -> {
            int topInset;
            int bottomInset;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets sys = insets.getInsets(
                        android.view.WindowInsets.Type.systemBars()
                                | android.view.WindowInsets.Type.displayCutout());
                topInset = sys.top;
                bottomInset = sys.bottom;
            } else {
                topInset = insets.getSystemWindowInsetTop();
                bottomInset = insets.getSystemWindowInsetBottom();
            }
            topBar.setPadding(dp(14), dp(10) + topInset, dp(14), dp(10));
            body.setPadding(dp(12), dp(10), dp(12), dp(20) + bottomInset);
            return insets;
        });
        outer.requestApplyInsets();
    }

    private LinearLayout makeCard() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(11), dp(10), dp(11), dp(10));
        c.setBackground(roundedBg(COL_CARD_BG, COL_CARD_BORDER, 11));
        return c;
    }

    private LinearLayout.LayoutParams cardMarginLp() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(9);
        return lp;
    }

    private LinearLayout.LayoutParams btnMarginLp() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(7);
        return lp;
    }

    private Button makeTopPillBtn(String text, int fgColor, int bgColor) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(fgColor);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setSingleLine(true);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        b.setBackground(roundedBg(bgColor, COL_CARD_BORDER, 99));
        return b;
    }

    private Button makeSegmentBtn(String text) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        b.setSingleLine(true);
        b.setPadding(dp(8), 0, dp(8), 0);
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        return b;
    }

    private Button makeThreadBtn(String label, final int threads) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        b.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        b.setSingleLine(true);
        b.setPadding(0, 0, 0, 0);
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        b.setOnClickListener(v -> selectThreadCount(threads));
        return b;
    }

    private Button makeActionBtn(String text, int fgColor, int bgColor, int strokeColor) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(fgColor);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setSingleLine(true);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        b.setBackground(roundedBg(bgColor, strokeColor, 8));
        return b;
    }

    private Button makeMiniUtilityBtn(String text, int fgColor) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(fgColor);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setSingleLine(true);
        b.setPadding(dp(8), 0, dp(8), 0);
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        b.setBackground(roundedBg(COL_CARD_ELEVATED, COL_CARD_BORDER, 6));
        return b;
    }

    private Button makeDialogActionBtn(String text, String strokeHex, String bgHex) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.parseColor(strokeHex));
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setMinimumHeight(dp(40));
        b.setMinHeight(dp(40));
        b.setPadding(dp(12), dp(8), dp(12), dp(8));
        b.setBackground(roundedBg(Color.parseColor(bgHex), Color.parseColor(strokeHex), 8));
        return b;
    }

    private MetricCardViews buildMetricCard(
            String initTitle,
            String initVal,
            String initPrimary,
            String initSystem,
            int accentColor) {
        LinearLayout tile = new LinearLayout(this);
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setPadding(dp(10), dp(9), dp(10), dp(9));
        tile.setBackground(roundedBg(COL_CARD_BG, COL_CARD_BORDER, 10));

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);

        TextView tvTitle = new TextView(this);
        tvTitle.setText(initTitle);
        tvTitle.setTextColor(COL_TEXT_SECONDARY);
        tvTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f);
        tvTitle.setTypeface(Typeface.DEFAULT_BOLD);
        enableSingleLineAutoShrink(tvTitle, 8, 10);
        header.addView(tvTitle, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView tvBadge = new TextView(this);
        tvBadge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 9f);
        tvBadge.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tvBadge.setTextColor(accentColor);
        tvBadge.setSingleLine(true);
        tvBadge.setPadding(dp(5), dp(1), dp(5), dp(1));
        tvBadge.setBackground(roundedBg(withAlpha(accentColor, 36), 0, 99));
        tvBadge.setVisibility(View.GONE);
        LinearLayout.LayoutParams badgeLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        badgeLp.leftMargin = dp(4);
        badgeLp.rightMargin = dp(5);
        header.addView(tvBadge, badgeLp);

        View dot = new View(this);
        dot.setBackground(roundedBg(accentColor, 0, 99));
        header.addView(dot, new LinearLayout.LayoutParams(dp(6), dp(6)));
        tile.addView(header, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView tvValue = new TextView(this);
        tvValue.setText(initVal);
        tvValue.setTextColor(COL_TEXT_PRIMARY);
        tvValue.setTextSize(TypedValue.COMPLEX_UNIT_SP, 19f);
        tvValue.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        tvValue.setPadding(0, dp(3), 0, dp(2));
        enableSingleLineAutoShrink(tvValue, 14, 19);
        tile.addView(tvValue, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView tvPrimary = new TextView(this);
        tvPrimary.setText(initPrimary);
        tvPrimary.setTextColor(accentColor);
        tvPrimary.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f);
        tvPrimary.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        enableSingleLineAutoShrink(tvPrimary, 8, 10);
        tile.addView(tvPrimary, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        View divider = new View(this);
        divider.setBackgroundColor(withAlpha(COL_CARD_BORDER, 170));
        LinearLayout.LayoutParams divLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(1));
        divLp.topMargin = dp(5);
        divLp.bottomMargin = dp(4);
        tile.addView(divider, divLp);

        TextView tvSystem = new TextView(this);
        tvSystem.setText(initSystem);
        tvSystem.setTextColor(COL_TEXT_SECONDARY);
        tvSystem.setTextSize(TypedValue.COMPLEX_UNIT_SP, 9.5f);
        tvSystem.setTypeface(Typeface.MONOSPACE, Typeface.NORMAL);
        enableSingleLineAutoShrink(tvSystem, 8, 10);
        tile.addView(tvSystem, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        return new MetricCardViews(tile, tvTitle, tvBadge, tvValue, tvPrimary, tvSystem, accentColor);
    }

    // ==================== State Updates, Lock & Reset ====================

    private void resetRunTelemetryForConfigChange() {
        hudRtf = 0.0;
        hudFirstTokenMs = 0.0;
        hudDecodeMs = 0.0;
        hudAudioSec = 0.0;
        hudAsrCpuCurrentPct = 0.0;
        hudAsrCpuAvgPct = 0.0;
        hudAsrCpuPeakPct = 0.0;
        hudAsrMemAvgMb = 0.0;
        hudAsrMemPeakMb = 0.0;
        hudHasRunStats = false;
        hudVadSegments = 0;
        lastRunWasFile = false;
        lastRunSourceLabel = "Idle";
        setVadPillState("VAD Standby", COL_TEXT_SECONDARY, COL_CARD_ELEVATED, COL_CARD_BORDER);
    }

    private void pollSystemTelemetryNow() {
        boolean loaded = (engineHandle != 0L);
        TelemetrySampler.SystemTelemetry st = telemetry.pollSystemTelemetry(this, loaded);
        hudSysCores = st.logicalCores;
        hudSysCpuMode = st.sysCpuMode;
        hudSysCpuPct = st.sysCpuPct;
        hudSysMemUsedGb = st.sysMemUsedGb;
        hudSysMemTotalGb = st.sysMemTotalGb;
        hudAsrMemCurrentMb = st.memory.asrMb;
        hudUiShellMb = st.memory.uiShellMb;
        if (!isMicRecording.get() && !isBusy.get()) {
            hudAsrCpuCurrentPct = 0.0;
        }
        refreshTelemetryHudUi();
    }

    private void refreshAllControlsUi() {
        boolean locked = isConfigLocked();
        boolean isZh = "zh".equals(selectedLang);
        boolean zhInstalled = ModelRepository.isModelCompleteWithLicenses(this, ModelRepository.getModelDir(this, "zh"));
        boolean enInstalled = ModelRepository.isModelCompleteWithLicenses(this, ModelRepository.getModelDir(this, "en"));
        boolean activeInstalled = isZh ? zhInstalled : enInstalled;
        boolean activeLoaded = (engineHandle != 0L && selectedLang.equals(loadedLang) && selectedThreads == loadedThreads);

        // Top model status pill
        if (activeLoaded) {
            String tag = isZh ? "ZH 28M" : "EN 24M";
            tvModelPill.setText(String.format(Locale.US, "● Ready · %s (%dT)", tag, loadedThreads));
            tvModelPill.setTextColor(COL_OK_GREEN);
            tvModelPill.setBackground(roundedBg(withAlpha(COL_OK_GREEN, 34), withAlpha(COL_OK_GREEN, 96), 99));
        } else if (activeInstalled) {
            tvModelPill.setText(isBusy.get() ? "● Loading Model..." : "● Installed (Standby)");
            tvModelPill.setTextColor(COL_ACCENT_BLUE);
            tvModelPill.setBackground(roundedBg(withAlpha(COL_ACCENT_BLUE, 34), withAlpha(COL_ACCENT_BLUE, 96), 99));
        } else {
            tvModelPill.setText("● Not Installed");
            tvModelPill.setTextColor(COL_WARN_AMBER);
            tvModelPill.setBackground(roundedBg(withAlpha(COL_WARN_AMBER, 34), withAlpha(COL_WARN_AMBER, 96), 99));
        }

        btnManageModels.setEnabled(!locked);
        btnManageModels.setAlpha(locked ? 0.45f : 1.0f);

        // Language selector buttons
        styleLanguageBtn(btnLangZh, isZh, zhInstalled, locked);
        styleLanguageBtn(btnLangEn, !isZh, enInstalled, locked);

        // Mode tabs
        styleModeBtn(btnTabStream, activeTab == 0, locked);
        styleModeBtn(btnTabOffline, activeTab == 1, locked);
        panelStreamControls.setVisibility(activeTab == 0 ? View.VISIBLE : View.GONE);
        panelOfflineControls.setVisibility(activeTab == 1 ? View.VISIBLE : View.GONE);

        // CPU Thread buttons + Option B Lock indicator
        if (locked) {
            tvCpuLockLabel.setText("🔒 Locked (Active Run):");
            tvCpuLockLabel.setTextColor(COL_WARN_AMBER);
        } else {
            tvCpuLockLabel.setText("CPU Threads:");
            tvCpuLockLabel.setTextColor(COL_TEXT_SECONDARY);
        }
        styleThreadBtn(btnThread1, selectedThreads == 1, locked);
        styleThreadBtn(btnThread2, selectedThreads == 2, locked);
        styleThreadBtn(btnThread4, selectedThreads == 4, locked);

        // Action bar buttons
        boolean rec = isMicRecording.get();
        if (rec) {
            btnMicToggle.setText("■ Stop Live Mic");
            btnMicToggle.setTextColor(Color.WHITE);
            btnMicToggle.setBackground(roundedBg(COL_DANGER_RED, COL_DANGER_RED, 8));
            btnMicToggle.setEnabled(true);
            btnMicToggle.setAlpha(1.0f);
        } else {
            btnMicToggle.setText("● Start Live Mic");
            btnMicToggle.setTextColor(COL_BG_CANVAS);
            btnMicToggle.setBackground(roundedBg(COL_ACCENT_CYAN, COL_ACCENT_CYAN, 8));
            btnMicToggle.setEnabled(!isBusy.get());
            btnMicToggle.setAlpha(isBusy.get() ? 0.45f : 1.0f);
        }

        boolean disableFileBtns = rec || isBusy.get();
        setBtnEnabledDimmed(btnStreamSample, !disableFileBtns);
        setBtnEnabledDimmed(btnStreamPickWav, !disableFileBtns);
        setBtnEnabledDimmed(btnOfflineSample, !disableFileBtns);
        setBtnEnabledDimmed(btnOfflinePickWav, !disableFileBtns);

        // Transcript card empty-model state & Copy/Clear
        tvSourceBadge.setText(lastRunSourceLabel);
        boolean hasText = !rawTranscriptText.isEmpty();
        setBtnEnabledDimmed(btnCopyTranscript, hasText);
        setBtnEnabledDimmed(btnClearTranscript, hasText);

        if (!activeInstalled && !hasText) {
            emptyModelBanner.setVisibility(View.VISIBLE);
            String fullId = isZh ? "VoxNexus-ASR-zh-28M-v1" : "VoxNexus-ASR-en-24M-v1";
            String zipName = ModelRepository.getHfZipFileName(selectedLang);
            tvEmptyModelTitle.setText("No " + fullId + " Weights Installed");
            tvEmptyModelBody.setText("Ships zero bundled ASR weights. Import " + zipName
                    + ", download with HF_TOKEN, or pick a local folder.");
        } else {
            emptyModelBanner.setVisibility(View.GONE);
        }
    }

    private void setBtnEnabledDimmed(Button b, boolean enabled) {
        b.setEnabled(enabled);
        b.setAlpha(enabled ? 1.0f : 0.45f);
    }

    private void styleLanguageBtn(Button b, boolean selected, boolean installed, boolean locked) {
        String base = (b == btnLangZh) ? "Chinese (ZH-28M)" : "English (EN-24M)";
        b.setText((installed ? "● " : "○ ") + base);
        b.setTypeface(selected ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        b.setTextColor(selected ? COL_TEXT_PRIMARY : COL_TEXT_SECONDARY);
        b.setBackground(roundedBg(
                selected ? withAlpha(COL_ACCENT_BLUE, 68) : COL_CARD_ELEVATED,
                selected ? COL_ACCENT_CYAN : COL_CARD_BORDER,
                8));
        b.setEnabled(!locked);
        b.setAlpha(locked ? 0.48f : 1.0f);
    }

    private void styleModeBtn(Button b, boolean active, boolean locked) {
        b.setTypeface(active ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        b.setTextColor(active ? COL_ACCENT_CYAN : COL_TEXT_SECONDARY);
        b.setBackground(roundedBg(
                active ? withAlpha(COL_ACCENT_CYAN, 48) : COL_CARD_ELEVATED,
                active ? COL_ACCENT_CYAN : COL_CARD_BORDER,
                7));
        b.setEnabled(!locked);
        b.setAlpha(locked ? 0.48f : 1.0f);
    }

    private void styleThreadBtn(Button b, boolean active, boolean locked) {
        b.setTextColor(active ? COL_TEXT_PRIMARY : COL_TEXT_SECONDARY);
        b.setBackground(roundedBg(
                active ? withAlpha(COL_ACCENT_BLUE, 80) : COL_CARD_ELEVATED,
                active ? COL_ACCENT_BLUE : COL_CARD_BORDER,
                6));
        b.setEnabled(!locked);
        b.setAlpha(locked ? 0.42f : 1.0f);
    }

    private void refreshTelemetryHudUi() {
        if (cardRtf == null) return;
        boolean rec = isMicRecording.get();
        boolean activeInstalled = ModelRepository.isModelCompleteWithLicenses(
                this, ModelRepository.getModelDir(this, selectedLang));

        // 1. RTF Card
        String rtfBadge = (hudRtf > 0.0001) ? String.format(Locale.US, "%.1fx RT", 1.0 / hudRtf) : null;
        String rtfPrimary = (hudDecodeMs > 0.0)
                ? String.format(Locale.US, "Compute %.1fms / %.1fs", hudDecodeMs, hudAudioSec)
                : "ASR Compute / Audio";
        String rtfSystem = String.format(Locale.US, "Cold Load: %.1f ms", lastColdLoadMs);
        bindMetricCard(cardRtf, "RTF", rtfBadge,
                String.format(Locale.US, "%.4f", hudRtf), rtfPrimary, rtfSystem);

        // 2. Latency Card
        String latTitle = (activeTab == 0) ? "FIRST TOKEN" : "DECODE LATENCY";
        String latBadge = (activeTab == 0) ? "60ms" : "VAD";
        double latVal = (activeTab == 0) ? Math.max(0.0, hudFirstTokenMs) : hudDecodeMs;
        String latPrimary = (activeTab == 0)
                ? String.format(Locale.US, "Total Compute: %.1f ms", hudDecodeMs)
                : "VAD + Segment Decode";
        String latSystem = String.format(Locale.US, "Silero VAD: %d seg", hudVadSegments);
        bindMetricCard(cardLatency, latTitle, latBadge,
                String.format(Locale.US, "%.1f ms", latVal), latPrimary, latSystem);

        // 3. ASR Memory Card (isolated from UI shell & OS RAM)
        String memBadge = rec ? "LIVE"
                : (hudHasRunStats ? (lastRunWasFile ? "FILE AVG" : "MIC") : "IDLE");
        double memHeadline = (hudHasRunStats && lastRunWasFile && !rec)
                ? hudAsrMemAvgMb : hudAsrMemCurrentMb;
        String memPrimary;
        if (hudHasRunStats) {
            memPrimary = String.format(Locale.US, "ASR Avg %.1f · Peak %.1f MB", hudAsrMemAvgMb, hudAsrMemPeakMb);
        } else if (engineHandle != 0L && hudAsrMemCurrentMb > 0.1) {
            memPrimary = "ASR Model Resident (Idle)";
        } else if (activeInstalled) {
            memPrimary = isBusy.get() ? "ASR Standby (Loading...)" : "ASR Standby (Ready)";
        } else {
            memPrimary = "No ASR Model Installed";
        }
        String memSystem = TelemetrySampler.formatSystemMemDetail(hudSysMemUsedGb, hudSysMemTotalGb, hudUiShellMb);
        bindMetricCard(cardMemory, "ASR MEMORY", memBadge,
                String.format(Locale.US, "%.1f MB", memHeadline), memPrimary, memSystem);

        // 4. ASR CPU Load Card (0..100% normalized by logical cores)
        String cpuBadge = rec ? ("LIVE " + selectedThreads + "T")
                : (hudHasRunStats && lastRunWasFile ? ("AVG " + selectedThreads + "T") : (selectedThreads + "T"));
        double cpuHeadline = rec ? hudAsrCpuCurrentPct
                : ((hudHasRunStats && lastRunWasFile) ? hudAsrCpuAvgPct : 0.0);
        String cpuPrimary = hudHasRunStats
                ? String.format(Locale.US, "ASR Avg %.1f%% · Peak %.1f%%", hudAsrCpuAvgPct, hudAsrCpuPeakPct)
                : String.format(Locale.US, "ASR Idle (%d-Thread Engine)", selectedThreads);
        String cpuSystem = TelemetrySampler.formatSystemCpuDetail(hudSysCpuMode, hudSysCpuPct, hudSysCores);
        bindMetricCard(cardCpu, "ASR CPU LOAD", cpuBadge,
                String.format(Locale.US, "%.1f %%", cpuHeadline), cpuPrimary, cpuSystem);
    }

    private void bindMetricCard(
            MetricCardViews c,
            String title,
            String badge,
            String value,
            String primaryDetail,
            String systemDetail) {
        c.tvTitle.setText(title);
        if (badge != null && !badge.isEmpty()) {
            c.tvBadge.setText(badge);
            c.tvBadge.setVisibility(View.VISIBLE);
        } else {
            c.tvBadge.setVisibility(View.GONE);
        }
        c.tvValue.setText(value);
        c.tvPrimaryDetail.setText(primaryDetail);
        c.tvSystemDetail.setText(systemDetail);
    }

    private void setVadPillState(String label, int fgColor, int bgColor, int strokeColor) {
        tvVadPill.setText(label);
        tvVadPill.setTextColor(fgColor);
        tvVadPill.setBackground(roundedBg(bgColor, strokeColor, 99));
    }

    private void setTranscriptDisplay(String text, boolean isPlaceholder) {
        if (isPlaceholder) {
            rawTranscriptText = "";
            tvTranscript.setText(text);
            tvTranscript.setTextColor(COL_TEXT_MUTED);
        } else {
            rawTranscriptText = text != null ? text : "";
            tvTranscript.setText(rawTranscriptText);
            tvTranscript.setTextColor(COL_TEXT_PRIMARY);
        }
        refreshAllControlsUi();
    }

    private void copyTranscriptToClipboard() {
        if (rawTranscriptText.isEmpty()) return;
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        if (cm != null) {
            cm.setPrimaryClip(ClipData.newPlainText("VoxNexus ASR Transcript", rawTranscriptText));
            Toast.makeText(this, "Transcript copied to clipboard.", Toast.LENGTH_SHORT).show();
        }
    }

    private void clearTranscript() {
        setTranscriptDisplay("Tap 'Sample (4.0s)' or 'Start Live Mic' to begin 100% on-device speech recognition...", true);
        tvModeSubStatus.setText("Transcript cleared.");
    }

    // ==================== User Control Actions (Option B Locked While Active) ====================

    private void selectThreadCount(int threads) {
        if (isConfigLocked() || threads == selectedThreads) return;
        selectedThreads = threads;
        resetRunTelemetryForConfigChange();
        refreshAllControlsUi();
        refreshTelemetryHudUi();

        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            loadSelectedModelAsync(true, null);
        }
    }

    private void selectLanguage(String lang) {
        if (isConfigLocked() || lang.equals(selectedLang)) return;
        selectedLang = lang;
        resetRunTelemetryForConfigChange();
        refreshAllControlsUi();
        refreshTelemetryHudUi();

        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            loadSelectedModelAsync(false, null);
        } else {
            unloadEngineAsync(() -> tvModeSubStatus.setText(
                    ModelRepository.getModelDisplayName(selectedLang) + " is not installed yet. Tap 'Manage Models'."));
        }
    }

    private void switchModeTab(int tab) {
        if (isConfigLocked() || tab == activeTab) return;
        activeTab = tab;
        resetRunTelemetryForConfigChange();
        refreshAllControlsUi();
        refreshTelemetryHudUi();
    }

    private void maybeAutoLoadSelectedModel() {
        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            loadSelectedModelAsync(false, null);
        }
    }

    private void unloadEngineAsync(Runnable onDone) {
        if (isMicRecording.get()) return;
        isBusy.set(true);
        refreshAllControlsUi();
        workerPool.execute(() -> {
            joinMicThreadQuietly();
            long prev = engineHandle;
            engineHandle = 0L;
            loadedLang = null;
            loadedThreads = 0;
            lastColdLoadMs = 0.0;
            if (prev != 0L) {
                VoxNexusAsrBridge.nativeDestroyEngine(prev);
            }
            telemetry.refreshBaselineOnUnload();
            uiHandler.post(() -> {
                isBusy.set(false);
                resetRunTelemetryForConfigChange();
                pollSystemTelemetryNow();
                refreshAllControlsUi();
                if (onDone != null) onDone.run();
            });
        });
    }

    private void loadSelectedModelAsync(boolean forceReload, Runnable onLoadedCallback) {
        if (isMicRecording.get()) return;
        final String targetLang = selectedLang;
        final int targetThreads = selectedThreads;
        final File modelDir = ModelRepository.getModelDir(this, targetLang);
        if (!ModelRepository.isModelCompleteWithLicenses(this, modelDir)) {
            refreshAllControlsUi();
            Toast.makeText(this, "Please import or download " + ModelRepository.getModelDisplayName(targetLang) + " first.", Toast.LENGTH_LONG).show();
            return;
        }

        if (!forceReload
                && engineHandle != 0L
                && targetLang.equals(loadedLang)
                && targetThreads == loadedThreads) {
            refreshAllControlsUi();
            if (onLoadedCallback != null) onLoadedCallback.run();
            return;
        }

        isBusy.set(true);
        refreshAllControlsUi();
        refreshTelemetryHudUi();
        tvModeSubStatus.setText(String.format(Locale.US,
                "Loading %s (%dT) via VoxNexus-sherpa-mnn...",
                ModelRepository.getModelDisplayName(targetLang), targetThreads));

        workerPool.execute(() -> {
            joinMicThreadQuietly();
            long prev = engineHandle;
            engineHandle = 0L;
            loadedLang = null;
            loadedThreads = 0;
            if (prev != 0L) {
                VoxNexusAsrBridge.nativeDestroyEngine(prev);
            }
            telemetry.recordUiBaselineIfUnloaded(false);

            String vadPath = (unpackedVadFile != null && unpackedVadFile.isFile())
                    ? unpackedVadFile.getAbsolutePath() : "";
            long h = VoxNexusAsrBridge.nativeCreateEngine(modelDir.getAbsolutePath(), vadPath, targetThreads);
            double loadMs = (h != 0L) ? VoxNexusAsrBridge.nativeGetLastLoadMs(h) : 0.0;
            if (h != 0L) {
                engineHandle = h;
                loadedLang = targetLang;
                loadedThreads = targetThreads;
                lastColdLoadMs = loadMs;
                TelemetrySampler.MemoryBreakdown mb = telemetry.currentMemoryBreakdown(true);
                VoxNexusAsrBridge.nativeSetMemoryBaseline(h, mb.asrMb, mb.currentRssMb);
            }

            uiHandler.post(() -> {
                isBusy.set(false);
                pollSystemTelemetryNow();
                refreshAllControlsUi();
                if (h != 0L) {
                    tvModeSubStatus.setText(String.format(Locale.US,
                            "Loaded %s (%dT) in %.1f ms · Silero VAD ready.",
                            ModelRepository.getModelDisplayName(targetLang), targetThreads, loadMs));
                    if (onLoadedCallback != null) onLoadedCallback.run();
                } else {
                    tvModeSubStatus.setText("Model load failed. Verify .mnn files via Manage Models.");
                }
            });
        });
    }

    private boolean ensureModelReadyOrTriggerLoad(Runnable actionWhenLoaded) {
        if (engineHandle != 0L && selectedLang.equals(loadedLang) && selectedThreads == loadedThreads) {
            return true;
        }
        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            loadSelectedModelAsync(false, actionWhenLoaded);
        } else {
            showModelManagerDialog();
        }
        return false;
    }

    // ==================== Live Microphone Streaming (60 ms Real-Time Chunks) ====================

    private void toggleLiveMicrophone() {
        if (isMicRecording.get()) {
            stopLiveMicrophone();
            return;
        }
        if (isBusy.get()) return;
        if (!ensureModelReadyOrTriggerLoad(this::toggleLiveMicrophone)) return;

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M
                && checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, REQ_RECORD_AUDIO);
            return;
        }
        startLiveMicCapture();
    }

    private void startLiveMicCapture() {
        final long handle = engineHandle;
        if (handle == 0L || isMicRecording.get() || isBusy.get()) return;

        final int sampleRate = 16000;
        final int chunkSamples = 960; // 60 ms streaming chunks
        int minBuf = AudioRecord.getMinBufferSize(
                sampleRate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
        if (minBuf <= 0) minBuf = sampleRate * 2;
        final int bufBytes = Math.max(minBuf * 2, chunkSamples * 8);

        final AudioRecord recorder;
        try {
            recorder = new AudioRecord(
                    MediaRecorder.AudioSource.MIC,
                    sampleRate,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT,
                    bufBytes);
        } catch (SecurityException se) {
            Toast.makeText(this, "Microphone permission denied.", Toast.LENGTH_SHORT).show();
            return;
        }

        if (recorder.getState() != AudioRecord.STATE_INITIALIZED) {
            recorder.release();
            Toast.makeText(this, "Microphone unavailable on this device. Try 'Sample (4.0s)'.", Toast.LENGTH_LONG).show();
            return;
        }

        TelemetrySampler.MemoryBreakdown startMem = telemetry.currentMemoryBreakdown(true);
        VoxNexusAsrBridge.nativeSetMemoryBaseline(handle, startMem.asrMb, startMem.currentRssMb);

        isMicRecording.set(true);
        lastRunWasFile = false;
        lastRunSourceLabel = "Live Mic (16 kHz)";
        setTranscriptDisplay("", false);
        refreshAllControlsUi();
        refreshTelemetryHudUi();
        tvModeSubStatus.setText("Listening on Live Microphone (16 kHz · 60 ms chunks · controls locked) ...");

        Thread t = new Thread(() -> {
            short[] pcm = new short[chunkSamples];
            double[] metrics = new double[11];
            int chunkCounter = 0;
            String lastPostedText = "";
            VoxNexusAsrBridge.nativeStartStreamMode(handle, true);
            try {
                recorder.startRecording();
                while (isMicRecording.get() && engineHandle == handle) {
                    int n = recorder.read(pcm, 0, chunkSamples);
                    if (n > 0) {
                        String txt = VoxNexusAsrBridge.nativeAcceptStreamChunk(handle, pcm, n, metrics);
                        chunkCounter++;
                        boolean textChanged = !txt.equals(lastPostedText);
                        if (textChanged || (chunkCounter % 4 == 0)) {
                            lastPostedText = txt;
                            final double rtf = metrics[0];
                            final double ttft = metrics[1];
                            final double compMs = metrics[2];
                            final double audMs = metrics[3];
                            final boolean vadOn = metrics[4] > 0.5;
                            final int eps = (int) Math.round(metrics[5]);
                            final double cpuCur = metrics[6];
                            final double cpuAvg = metrics[7];
                            final double cpuPeak = metrics[8];
                            final double memAvg = metrics[9];
                            final double memPeak = metrics[10];
                            uiHandler.post(() -> applyStreamingStepUi(
                                    txt, rtf, ttft, compMs, audMs, vadOn, eps,
                                    cpuCur, cpuAvg, cpuPeak, memAvg, memPeak, false, false));
                        }
                    }
                }
            } catch (Throwable ex) {
                Log.e(TAG, "Error during AudioRecord streaming", ex);
            } finally {
                try {
                    recorder.stop();
                } catch (Throwable ignored) {
                }
                recorder.release();
                String finalTxt = "";
                if (engineHandle == handle) {
                    finalTxt = VoxNexusAsrBridge.nativeFinishStream(handle, metrics);
                }
                final String doneTxt = finalTxt;
                final double rtf = metrics[0];
                final double ttft = metrics[1];
                final double compMs = metrics[2];
                final double audMs = metrics[3];
                final int eps = (int) Math.round(metrics[5]);
                final double cpuAvg = metrics[7];
                final double cpuPeak = metrics[8];
                final double memAvg = metrics[9];
                final double memPeak = metrics[10];
                uiHandler.post(() -> {
                    isMicRecording.set(false);
                    micThread = null;
                    applyStreamingStepUi(
                            doneTxt, rtf, ttft, compMs, audMs, false, eps,
                            0.0, cpuAvg, cpuPeak, memAvg, memPeak, false, true);
                    pollSystemTelemetryNow();
                    refreshAllControlsUi();
                });
            }
        }, "voxnexus-mic-stream");
        micThread = t;
        t.start();
    }

    private void stopLiveMicrophone() {
        isMicRecording.set(false);
    }

    // ==================== Streaming WAV & Offline WAV File Runs ====================

    private void runStreamingSample() {
        if (isConfigLocked()) return;
        if (!ensureModelReadyOrTriggerLoad(this::runStreamingSample)) return;
        try {
            File sampleFile = ModelRepository.getSampleWavFile(this, loadedLang);
            executeStreamingWavFile(sampleFile, sampleFile.getName());
        } catch (Throwable t) {
            Toast.makeText(this, "Failed reading sample WAV: " + t.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private void executeStreamingWavFile(File wavFile, String sourceName) {
        final long handle = engineHandle;
        if (handle == 0L || isConfigLocked()) return;

        isBusy.set(true);
        lastRunWasFile = true;
        lastRunSourceLabel = sourceName.replace(".wav", "");
        setTranscriptDisplay("", false);
        refreshAllControlsUi();
        setVadPillState("VAD Streaming", COL_ACCENT_CYAN, withAlpha(COL_ACCENT_CYAN, 34), COL_ACCENT_CYAN);
        tvModeSubStatus.setText("Streaming " + sourceName + " in 60 ms chunks ...");

        workerPool.execute(() -> {
            double[] metrics = new double[11];
            try {
                short[] allPcm = ModelRepository.readMono16kWavPcm16(wavFile);
                TelemetrySampler.MemoryBreakdown startMem = telemetry.currentMemoryBreakdown(true);
                VoxNexusAsrBridge.nativeSetMemoryBaseline(handle, startMem.asrMb, startMem.currentRssMb);
                VoxNexusAsrBridge.nativeStartStreamMode(handle, false);

                final int step = 960; // 60 ms @ 16 kHz
                int pos = 0;
                int chunkIdx = 0;
                while (pos < allPcm.length && engineHandle == handle) {
                    int len = Math.min(step, allPcm.length - pos);
                    short[] chunk = new short[len];
                    System.arraycopy(allPcm, pos, chunk, 0, len);
                    pos += len;
                    chunkIdx++;

                    String partial = VoxNexusAsrBridge.nativeAcceptStreamChunk(handle, chunk, len, metrics);
                    if (chunkIdx % 8 == 0 && !partial.isEmpty()) {
                        final String pTxt = partial;
                        uiHandler.post(() -> setTranscriptDisplay(pTxt, false));
                    }
                }
                String finalTxt = VoxNexusAsrBridge.nativeFinishStream(handle, metrics);
                TelemetrySampler.MemoryBreakdown endMem = telemetry.currentMemoryBreakdown(true);

                final double rtf = metrics[0];
                final double ttft = metrics[1];
                final double compMs = metrics[2];
                final double audMs = metrics[3];
                final int segs = Math.max(1, (int) Math.round(metrics[5]));
                final double cpuAvg = metrics[7];
                final double cpuPeak = metrics[8];
                final double memAvg = (metrics[9] > 0.0) ? metrics[9] : endMem.asrMb;
                final double memPeak = Math.max(metrics[10], Math.max(memAvg, endMem.asrMb));

                uiHandler.post(() -> {
                    isBusy.set(false);
                    hudAsrMemCurrentMb = endMem.asrMb;
                    hudUiShellMb = endMem.uiShellMb;
                    applyStreamingStepUi(
                            finalTxt, rtf, ttft, compMs, audMs, false, segs,
                            cpuAvg, cpuAvg, cpuPeak, memAvg, memPeak, true, true);
                    pollSystemTelemetryNow();
                    refreshAllControlsUi();
                });
            } catch (Throwable t) {
                Log.e(TAG, "Streaming WAV execution failed", t);
                uiHandler.post(() -> {
                    isBusy.set(false);
                    refreshAllControlsUi();
                    tvModeSubStatus.setText("Streaming error: " + t.getMessage());
                });
            }
        });
    }

    private void applyStreamingStepUi(
            String text,
            double rtf,
            double firstTokenMs,
            double computeMs,
            double audioMs,
            boolean vadActive,
            int vadSegs,
            double cpuCur,
            double cpuAvg,
            double cpuPeak,
            double memAvg,
            double memPeak,
            boolean isFileRun,
            boolean finished) {
        hudRtf = rtf;
        hudFirstTokenMs = (firstTokenMs >= 0.0) ? firstTokenMs : 0.0;
        hudDecodeMs = computeMs;
        hudAudioSec = audioMs / 1000.0;
        hudAsrCpuCurrentPct = finished ? 0.0 : cpuCur;
        hudAsrCpuAvgPct = cpuAvg;
        hudAsrCpuPeakPct = Math.max(cpuPeak, cpuAvg);
        hudAsrMemAvgMb = memAvg;
        hudAsrMemPeakMb = Math.max(memPeak, memAvg);
        hudVadSegments = Math.max(vadSegs, (text != null && !text.isEmpty()) ? 1 : 0);
        hudHasRunStats = (audioMs > 0.0);
        lastRunWasFile = isFileRun;

        if (vadActive) {
            setVadPillState("VAD Speech", COL_OK_GREEN, withAlpha(COL_OK_GREEN, 34), COL_OK_GREEN);
        } else {
            setVadPillState(finished ? "VAD Done" : "VAD Silence", COL_TEXT_SECONDARY, COL_CARD_ELEVATED, COL_CARD_BORDER);
        }

        if (text != null && !text.isEmpty()) {
            setTranscriptDisplay(text, false);
        } else if (finished) {
            setTranscriptDisplay("(No speech detected)", true);
        }

        if (finished) {
            tvModeSubStatus.setText(String.format(Locale.US,
                    "%s done · %.2fs audio · RTF %.4f · TTFT %.1f ms",
                    isFileRun ? "Stream WAV" : "Live Mic",
                    hudAudioSec,
                    rtf,
                    hudFirstTokenMs));
        } else if (!isFileRun) {
            tvModeSubStatus.setText(String.format(Locale.US,
                    "Listening on Live Microphone (%.1fs captured) ...", hudAudioSec));
        }
        refreshTelemetryHudUi();
    }

    private void runOfflineBuiltinSample() {
        if (isConfigLocked()) return;
        if (!ensureModelReadyOrTriggerLoad(this::runOfflineBuiltinSample)) return;
        try {
            File sampleWav = ModelRepository.getSampleWavFile(this, loadedLang);
            executeOfflineWavTranscription(sampleWav, sampleWav.getName());
        } catch (Throwable t) {
            Toast.makeText(this, "Failed reading built-in sample WAV: " + t.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private void pickWavFile(boolean forStreaming) {
        if (isConfigLocked()) return;
        if (!ensureModelReadyOrTriggerLoad(() -> pickWavFile(forStreaming))) return;
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        pick.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                "audio/*", "audio/wav", "audio/x-wav", "audio/wave", "application/octet-stream"
        });
        startActivityForResult(pick, forStreaming ? REQ_PICK_WAV_STREAM : REQ_PICK_WAV_OFFLINE);
    }

    private void executeOfflineWavTranscription(File wavFile, String displayLabel) {
        final long handle = engineHandle;
        if (handle == 0L || isConfigLocked()) return;

        isBusy.set(true);
        lastRunWasFile = true;
        lastRunSourceLabel = displayLabel.replace(".wav", "");
        refreshAllControlsUi();
        setVadPillState("VAD Segmenting", COL_ACCENT_BLUE, withAlpha(COL_ACCENT_BLUE, 34), COL_ACCENT_BLUE);
        tvModeSubStatus.setText("Transcribing " + displayLabel + " offline with Silero VAD ...");

        workerPool.execute(() -> {
            double[] metrics = new double[9];
            TelemetrySampler.MemoryBreakdown startMem = telemetry.currentMemoryBreakdown(true);
            VoxNexusAsrBridge.nativeSetMemoryBaseline(handle, startMem.asrMb, startMem.currentRssMb);

            String text = VoxNexusAsrBridge.nativeTranscribeWaveFileOffline(
                    handle, wavFile.getAbsolutePath(), metrics);
            TelemetrySampler.MemoryBreakdown endMem = telemetry.currentMemoryBreakdown(true);

            final double rtf = metrics[0];
            final double latencyMs = metrics[1];
            final double audioMs = metrics[2];
            final int vadSegments = Math.max(1, (int) Math.round(metrics[3]));
            final double speechMs = metrics[4];
            final double cpuAvg = metrics[5];
            final double cpuPeak = Math.max(metrics[6], cpuAvg);
            final double memAvg = (metrics[7] > 0.0) ? metrics[7] : endMem.asrMb;
            final double memPeak = Math.max(metrics[8], Math.max(memAvg, endMem.asrMb));

            uiHandler.post(() -> {
                isBusy.set(false);
                hudRtf = rtf;
                hudFirstTokenMs = latencyMs;
                hudDecodeMs = latencyMs;
                hudAudioSec = audioMs / 1000.0;
                hudVadSegments = vadSegments;
                hudAsrCpuCurrentPct = 0.0;
                hudAsrCpuAvgPct = cpuAvg;
                hudAsrCpuPeakPct = cpuPeak;
                hudAsrMemCurrentMb = endMem.asrMb;
                hudUiShellMb = endMem.uiShellMb;
                hudAsrMemAvgMb = memAvg;
                hudAsrMemPeakMb = memPeak;
                hudHasRunStats = (audioMs > 0.0);
                lastRunWasFile = true;

                setVadPillState(String.format(Locale.US, "VAD %d seg", vadSegments),
                        COL_ACCENT_BLUE, withAlpha(COL_ACCENT_BLUE, 34), COL_ACCENT_BLUE);
                tvModeSubStatus.setText(String.format(Locale.US,
                        "Offline done · %.2fs audio (%.2fs speech) · RTF %.4f",
                        audioMs / 1000.0, speechMs / 1000.0, rtf));

                if (text != null && !text.isEmpty()) {
                    setTranscriptDisplay(text, false);
                } else {
                    setTranscriptDisplay("(No speech recognized)", true);
                }
                pollSystemTelemetryNow();
                refreshAllControlsUi();
            });
        });
    }

    // ==================== Dialogs: Registration Notice & 4-Channel Model Manager ====================

    private void dismissSafely(Dialog dlg) {
        if (dlg != null && !isFinishing() && !isDestroyed()) {
            try {
                if (dlg.isShowing()) dlg.dismiss();
            } catch (Throwable ignored) {
            }
        }
    }

    private void showRegistrationNoticeDialog() {
        if (isFinishing() || isDestroyed()) return;
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dlg.setCancelable(false);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(18), dp(20), dp(18));
        box.setBackground(roundedBg(COL_CARD_BG, COL_CARD_BORDER, 14));

        TextView tvHead = new TextView(this);
        tvHead.setText("Usage & Commercial Registration Notice");
        tvHead.setTextColor(COL_OK_GREEN);
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvMsg = new TextView(this);
        tvMsg.setText("Free for evaluation. For commercial use, please register on our official website "
                + "(or check commercial use on the Hugging Face gated model form).");
        tvMsg.setTextColor(COL_TEXT_PRIMARY);
        tvMsg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        tvMsg.setLineSpacing(dp(3), 1.0f);
        tvMsg.setPadding(0, dp(12), 0, dp(14));
        box.addView(tvMsg);

        Button btnReg = makeDialogActionBtn("Official Commercial Registration (voxnexus.ai)", "#10B981", "#07281E");
        btnReg.setOnClickListener(v -> openUrl(ModelRepository.URL_COMMERCIAL_REGISTER));
        box.addView(btnReg, btnMarginLp());

        Button btnHf = makeDialogActionBtn("Get Models on Hugging Face", "#38BDF8", "#0B243C");
        btnHf.setOnClickListener(v -> openUrl(ModelRepository.URL_HF_ORG));
        box.addView(btnHf, btnMarginLp());

        Button btnAck = makeDialogActionBtn("I Understand, Continue", "#F8FAFC", "#19263E");
        btnAck.setOnClickListener(v -> {
            getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
                    .edit()
                    .putBoolean(KEY_NOTICE_ACK, true)
                    .apply();
            dismissSafely(dlg);
        });
        box.addView(btnAck, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(40)));

        dlg.setContentView(box);
        dlg.show();
        if (dlg.getWindow() != null) {
            int width = (int) (getResources().getDisplayMetrics().widthPixels * 0.92f);
            dlg.getWindow().setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT);
        }
    }

    private void showModelManagerDialog() {
        if (isFinishing() || isDestroyed() || isConfigLocked()) return;
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        ScrollView scroll = new ScrollView(this);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(18), dp(16), dp(18), dp(16));
        box.setBackground(roundedBg(COL_CARD_BG, COL_CARD_BORDER, 14));

        final String targetLang = selectedLang;
        final String modelName = ModelRepository.getModelDisplayName(targetLang);
        final String zipName = ModelRepository.getHfZipFileName(targetLang);
        final File modelDir = ModelRepository.getModelDir(this, targetLang);
        final boolean isInstalled = ModelRepository.isModelCompleteWithLicenses(this, modelDir);

        TextView tvHead = new TextView(this);
        tvHead.setText("Manage Models · " + modelName);
        tvHead.setTextColor(COL_ACCENT_CYAN);
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvStatus = new TextView(this);
        tvStatus.setText(ModelRepository.describeModelDirStatus(this, targetLang));
        tvStatus.setTextColor(COL_TEXT_SECONDARY);
        tvStatus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tvStatus.setLineSpacing(dp(2), 1.0f);
        tvStatus.setPadding(0, dp(8), 0, dp(12));
        box.addView(tvStatus);

        // Channel 1a: Browser HF link
        Button btnOpenHf = makeDialogActionBtn(
                "1. Open Hugging Face (" + zipName + ")", "#38BDF8", "#0B243C");
        btnOpenHf.setOnClickListener(v -> openUrl(ModelRepository.getHfRepoUrl(targetLang)));
        box.addView(btnOpenHf, btnMarginLp());

        // Channel 1b: Pick .zip archive
        Button btnPickZip = makeDialogActionBtn(
                "2. Import .zip Archive (" + zipName + ")", "#10B981", "#07281E");
        btnPickZip.setOnClickListener(v -> {
            dismissSafely(dlg);
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                    "application/zip", "application/x-zip", "application/x-zip-compressed",
                    "multipart/x-zip", "application/octet-stream"
            });
            startActivityForResult(pick, REQ_IMPORT_MODEL_ZIP);
        });
        box.addView(btnPickZip, btnMarginLp());

        // Channel 2: In-App HF_TOKEN Download
        Button btnHfToken = makeDialogActionBtn(
                "3. Download with HF_TOKEN (Auto Extract)", "#09D5EE", "#082732");
        btnHfToken.setOnClickListener(v -> {
            dismissSafely(dlg);
            showHfTokenDownloadDialog();
        });
        box.addView(btnHfToken, btnMarginLp());

        // Channel 3a: SAF Folder Picker
        Button btnPickFolder = makeDialogActionBtn(
                "4. Import Unzipped Model Folder (SAF)", "#A78BFA", "#1F1638");
        btnPickFolder.setOnClickListener(v -> {
            dismissSafely(dlg);
            try {
                Intent tree = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                tree.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                startActivityForResult(tree, REQ_IMPORT_MODEL_DIR);
            } catch (Throwable t) {
                Toast.makeText(this, "Folder picker unavailable on this ROM; use .zip or Loose Files.", Toast.LENGTH_LONG).show();
            }
        });
        box.addView(btnPickFolder, btnMarginLp());

        // Channel 3b: Multi-select Loose Files
        Button btnPickLoose = makeDialogActionBtn(
                "5. Import Loose Files (.mnn + tokens.txt)", "#F59E0B", "#2B2108");
        btnPickLoose.setOnClickListener(v -> {
            dismissSafely(dlg);
            Toast.makeText(this, "Long-press to multi-select encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt.", Toast.LENGTH_LONG).show();
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            startActivityForResult(pick, REQ_IMPORT_LOOSE_FILES);
        });
        box.addView(btnPickLoose, btnMarginLp());

        // Channel 4: Scan App External Dir (adb push / Files drop)
        Button btnScanLocal = makeDialogActionBtn(
                "6. Scan App Model Dir & Load (adb push)", "#E2E8F0", "#19263E");
        btnScanLocal.setOnClickListener(v -> {
            dismissSafely(dlg);
            scanLocalAppModelDir(targetLang);
        });
        box.addView(btnScanLocal, btnMarginLp());

        // Unload / Remove row when model is loaded or installed
        if (engineHandle != 0L || isInstalled) {
            LinearLayout maintRow = new LinearLayout(this);
            maintRow.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams mrLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            mrLp.bottomMargin = dp(7);

            if (engineHandle != 0L) {
                Button btnUnload = makeDialogActionBtn("Unload RAM", "#CBD5E1", "#19263E");
                btnUnload.setOnClickListener(v -> {
                    dismissSafely(dlg);
                    unloadEngineAsync(() -> tvModeSubStatus.setText("ASR engine unloaded from RAM (0.0 MB)."));
                });
                LinearLayout.LayoutParams ulLp = new LinearLayout.LayoutParams(0, dp(36), 1f);
                if (isInstalled) ulLp.rightMargin = dp(6);
                maintRow.addView(btnUnload, ulLp);
            }

            if (isInstalled) {
                Button btnDelete = makeDialogActionBtn("Remove Files", "#F87171", "#351014");
                btnDelete.setOnClickListener(v -> {
                    dismissSafely(dlg);
                    deleteInstalledModel(targetLang);
                });
                maintRow.addView(btnDelete, new LinearLayout.LayoutParams(0, dp(36), 1f));
            }
            box.addView(maintRow, mrLp);
        }

        Button btnClose = makeDialogActionBtn("Close", "#94A3B8", "#0F172A");
        btnClose.setOnClickListener(v -> dismissSafely(dlg));
        box.addView(btnClose, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38)));

        scroll.addView(box);
        dlg.setContentView(scroll);
        dlg.show();
        if (dlg.getWindow() != null) {
            int width = (int) (getResources().getDisplayMetrics().widthPixels * 0.92f);
            dlg.getWindow().setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT);
        }
    }

    private void scanLocalAppModelDir(final String targetLang) {
        if (isConfigLocked()) return;
        isBusy.set(true);
        refreshAllControlsUi();
        tvModeSubStatus.setText("Scanning " + ModelRepository.getModelDir(this, targetLang).getAbsolutePath() + " ...");

        workerPool.execute(() -> {
            try {
                boolean found = ModelRepository.scanAndNormalizeLocalModelDir(MainActivity.this, targetLang);
                uiHandler.post(() -> {
                    isBusy.set(false);
                    refreshAllControlsUi();
                    if (found) {
                        if (targetLang.equals(selectedLang)) {
                            loadSelectedModelAsync(true, () -> Toast.makeText(
                                    MainActivity.this, "Loaded " + ModelRepository.getModelDisplayName(targetLang) + " from local directory!", Toast.LENGTH_SHORT).show());
                        }
                    } else {
                        String msg = ModelRepository.describeModelDirStatus(MainActivity.this, targetLang);
                        tvModeSubStatus.setText("No complete model found in local app dir.");
                        Toast.makeText(MainActivity.this, msg, Toast.LENGTH_LONG).show();
                    }
                });
            } catch (Throwable ex) {
                uiHandler.post(() -> {
                    isBusy.set(false);
                    refreshAllControlsUi();
                    tvModeSubStatus.setText("Local scan error: " + ex.getMessage());
                    Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                });
            }
        });
    }

    private void deleteInstalledModel(final String targetLang) {
        if (isConfigLocked()) return;
        unloadEngineAsync(() -> {
            ModelRepository.removeInstalledModel(MainActivity.this, targetLang);
            refreshAllControlsUi();
            refreshTelemetryHudUi();
            tvModeSubStatus.setText("Removed local files for " + ModelRepository.getModelDisplayName(targetLang) + ".");
        });
    }

    private void showHfTokenDownloadDialog() {
        if (isFinishing() || isDestroyed() || isConfigLocked()) return;
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(18), dp(16), dp(18), dp(16));
        box.setBackground(roundedBg(COL_CARD_BG, COL_CARD_BORDER, 14));

        final String targetLang = selectedLang;
        final String modelName = ModelRepository.getModelDisplayName(targetLang);

        TextView tvHead = new TextView(this);
        tvHead.setText("Download Gated Model · " + modelName);
        tvHead.setTextColor(COL_OK_GREEN);
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvHint = new TextView(this);
        tvHint.setText("Enter a Read-scoped Hugging Face token (hf_...) after unlocking the gated model repository on huggingface.co/voxnexusai:");
        tvHint.setTextColor(COL_TEXT_SECONDARY);
        tvHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        tvHint.setPadding(0, dp(8), 0, dp(10));
        box.addView(tvHint);

        SharedPreferences sp = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        EditText etToken = new EditText(this);
        etToken.setHint("hf_xxxxxxxxxxxxxxxxxxxxxxxx");
        etToken.setHintTextColor(COL_TEXT_MUTED);
        etToken.setTextColor(COL_TEXT_PRIMARY);
        etToken.setText(sp.getString(KEY_SAVED_HF_TOKEN, ""));
        etToken.setSingleLine(true);
        etToken.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        etToken.setPadding(dp(12), dp(10), dp(12), dp(10));
        etToken.setBackground(roundedBg(COL_BG_CANVAS, COL_CARD_BORDER, 8));
        box.addView(etToken);

        ProgressBar pb = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        pb.setMax(100);
        pb.setProgress(0);
        LinearLayout.LayoutParams pbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(12));
        pbLp.topMargin = dp(12);
        box.addView(pb, pbLp);

        TextView tvProg = new TextView(this);
        tvProg.setText("Ready (HTTPS from huggingface.co/voxnexusai)");
        tvProg.setTextColor(COL_TEXT_SECONDARY);
        tvProg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvProg.setPadding(0, dp(6), 0, dp(12));
        box.addView(tvProg);

        LinearLayout btnRow = new LinearLayout(this);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);

        Button btnCancel = makeDialogActionBtn("Cancel", "#94A3B8", "#19263E");
        btnCancel.setOnClickListener(v -> dismissSafely(dlg));
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(0, dp(40), 0.8f);
        clp.rightMargin = dp(8);
        btnRow.addView(btnCancel, clp);

        Button btnStart = makeDialogActionBtn("Download", "#10B981", "#07281E");
        btnRow.addView(btnStart, new LinearLayout.LayoutParams(0, dp(40), 1.2f));
        box.addView(btnRow);

        btnStart.setOnClickListener(v -> {
            final String token = etToken.getText().toString().trim();
            if (token.isEmpty()) {
                tvProg.setTextColor(COL_DANGER_RED);
                tvProg.setText("Please enter your Hugging Face token (starts with hf_).");
                return;
            }
            sp.edit().putString(KEY_SAVED_HF_TOKEN, token).apply();
            dlg.setCancelable(false);
            dlg.setCanceledOnTouchOutside(false);
            isBusy.set(true);
            refreshAllControlsUi();
            btnStart.setEnabled(false);
            btnCancel.setEnabled(false);
            tvProg.setTextColor(COL_ACCENT_BLUE);
            tvProg.setText("Connecting to Hugging Face...");

            new Thread(() -> {
                try {
                    ModelRepository.downloadFromHuggingFace(
                            MainActivity.this,
                            targetLang,
                            token,
                            (file, idx, total, read, len) -> uiHandler.post(() -> {
                                if (isFinishing() || isDestroyed()) return;
                                int filePct = (len > 0) ? (int) ((read * 100L) / len) : 50;
                                int overall = ((idx - 1) * 100 + filePct) / Math.max(1, total);
                                pb.setProgress(Math.min(100, overall));
                                tvProg.setText(String.format(Locale.US,
                                        "Downloading [%d/%d] %s (%.2f MB)",
                                        idx, total, file, read / (1024.0 * 1024.0)));
                            }));
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        dismissSafely(dlg);
                        refreshAllControlsUi();
                        loadSelectedModelAsync(true, () -> Toast.makeText(
                                MainActivity.this, modelName + " downloaded and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        dlg.setCancelable(true);
                        refreshAllControlsUi();
                        btnStart.setEnabled(true);
                        btnCancel.setEnabled(true);
                        tvProg.setTextColor(COL_DANGER_RED);
                        tvProg.setText(ex.getMessage());
                    });
                }
            }, "hf-model-downloader").start();
        });

        dlg.setContentView(box);
        dlg.show();
        if (dlg.getWindow() != null) {
            int width = (int) (getResources().getDisplayMetrics().widthPixels * 0.92f);
            dlg.getWindow().setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT);
        }
    }

    // ==================== Automated Real-Device Verification (--es auto_test_lang zh|en) ====================

    private void handleAutoTestIntent(Intent intent) {
        final String lang = "en".equalsIgnoreCase(intent.getStringExtra("auto_test_lang")) ? "en" : "zh";
        final String overrideModelDir = intent.getStringExtra("model_override_dir");
        final String importPath = intent.getStringExtra("auto_test_import_path");
        final boolean clearFirst = intent.getBooleanExtra("auto_test_clear_first", false);
        final int threads = Math.max(1, Math.min(8, intent.getIntExtra("auto_test_threads", selectedThreads)));
        final String modeArg = intent.getStringExtra("auto_test_mode");
        final String testMode = (modeArg != null && !modeArg.isEmpty()) ? modeArg.toLowerCase(Locale.US) : "both";
        final boolean holdBusyLock = intent.getBooleanExtra("auto_test_hold_lock", false);

        selectedLang = lang;
        selectedThreads = threads;
        if ("offline".equals(testMode)) {
            activeTab = 1;
        } else {
            activeTab = 0;
        }
        resetRunTelemetryForConfigChange();
        isBusy.set(true);
        refreshAllControlsUi();
        refreshTelemetryHudUi();
        tvModeSubStatus.setText("Running automated verification (" + lang + ", " + threads + "T, " + testMode + ")...");

        workerPool.execute(() -> {
            JSONObject report = new JSONObject();
            File extAutoDir = getExternalFilesDir("auto_test");
            if (extAutoDir != null && !extAutoDir.exists()) extAutoDir.mkdirs();

            try {
                joinMicThreadQuietly();
                long prev = engineHandle;
                engineHandle = 0L;
                loadedLang = null;
                loadedThreads = 0;
                if (prev != 0L) {
                    VoxNexusAsrBridge.nativeDestroyEngine(prev);
                }
                telemetry.recordUiBaselineIfUnloaded(false);

                if (clearFirst) {
                    ModelRepository.deleteRecursive(ModelRepository.getModelDir(this, lang));
                }
                if (importPath != null && !importPath.isEmpty()) {
                    ModelRepository.importFromLocalPath(this, new File(importPath), lang);
                    report.put("imported_from", importPath);
                }

                File modelDir = (overrideModelDir != null && !overrideModelDir.isEmpty())
                        ? new File(overrideModelDir)
                        : ModelRepository.getModelDir(this, lang);

                if (overrideModelDir == null || overrideModelDir.isEmpty()) {
                    ModelRepository.scanAndNormalizeLocalModelDir(this, lang);
                }

                if (!ModelRepository.isModelCompleteWithLicenses(this, modelDir)) {
                    throw new IllegalStateException("Model incomplete in " + modelDir.getAbsolutePath());
                }

                File vadFile = ModelRepository.ensureBundledAssetsUnpacked(this);
                File sampleWav = ModelRepository.getSampleWavFile(this, lang);

                long h = VoxNexusAsrBridge.nativeCreateEngine(
                        modelDir.getAbsolutePath(), vadFile.getAbsolutePath(), threads);
                if (h == 0L) {
                    throw new IllegalStateException("nativeCreateEngine returned 0 for " + modelDir);
                }
                engineHandle = h;
                loadedLang = lang;
                loadedThreads = threads;
                double coldLoadMs = VoxNexusAsrBridge.nativeGetLastLoadMs(h);
                lastColdLoadMs = coldLoadMs;

                TelemetrySampler.MemoryBreakdown postLoadMem = telemetry.currentMemoryBreakdown(true);
                VoxNexusAsrBridge.nativeSetMemoryBaseline(h, postLoadMem.asrMb, postLoadMem.currentRssMb);

                boolean runStream = !"offline".equals(testMode);
                boolean runOffline = !"streaming".equals(testMode);

                String streamText = "";
                double[] streamMetrics = new double[11];
                double streamEndAsrMb = postLoadMem.asrMb;
                double streamPssMb = postLoadMem.totalPssMb;
                boolean anyVadDetected = false;

                if (runStream) {
                    short[] pcm = ModelRepository.readMono16kWavPcm16(sampleWav);
                    TelemetrySampler.MemoryBreakdown sm0 = telemetry.currentMemoryBreakdown(true);
                    VoxNexusAsrBridge.nativeSetMemoryBaseline(h, sm0.asrMb, sm0.currentRssMb);
                    VoxNexusAsrBridge.nativeStartStreamMode(h, false);
                    int step = 960;
                    for (int pos = 0; pos < pcm.length; pos += step) {
                        int n = Math.min(step, pcm.length - pos);
                        short[] chunk = new short[n];
                        System.arraycopy(pcm, pos, chunk, 0, n);
                        VoxNexusAsrBridge.nativeAcceptStreamChunk(h, chunk, n, streamMetrics);
                        if (streamMetrics[4] > 0.5) anyVadDetected = true;
                    }
                    streamText = VoxNexusAsrBridge.nativeFinishStream(h, streamMetrics);
                    TelemetrySampler.MemoryBreakdown sm1 = telemetry.currentMemoryBreakdown(true);
                    streamEndAsrMb = sm1.asrMb;
                    streamPssMb = sm1.totalPssMb;
                    if (streamMetrics[9] <= 0.0) streamMetrics[9] = sm1.asrMb;
                    streamMetrics[10] = Math.max(streamMetrics[10], Math.max(streamMetrics[9], sm1.asrMb));
                }

                String offlineText = "";
                double[] offlineMetrics = new double[9];
                double offlineEndAsrMb = postLoadMem.asrMb;
                double offlinePssMb = postLoadMem.totalPssMb;

                if (runOffline) {
                    TelemetrySampler.MemoryBreakdown om0 = telemetry.currentMemoryBreakdown(true);
                    VoxNexusAsrBridge.nativeSetMemoryBaseline(h, om0.asrMb, om0.currentRssMb);
                    offlineText = VoxNexusAsrBridge.nativeTranscribeWaveFileOffline(
                            h, sampleWav.getAbsolutePath(), offlineMetrics);
                    TelemetrySampler.MemoryBreakdown om1 = telemetry.currentMemoryBreakdown(true);
                    offlineEndAsrMb = om1.asrMb;
                    offlinePssMb = om1.totalPssMb;
                    if (offlineMetrics[7] <= 0.0) offlineMetrics[7] = om1.asrMb;
                    offlineMetrics[8] = Math.max(offlineMetrics[8], Math.max(offlineMetrics[7], om1.asrMb));
                }

                TelemetrySampler.SystemTelemetry sysSt = telemetry.pollSystemTelemetry(this, true);

                report.put("status", "PASS");
                report.put("pid", android.os.Process.myPid());
                report.put("package", getPackageName());
                report.put("lang", lang);
                report.put("mode", testMode);
                report.put("device_model", Build.MODEL);
                report.put("device_brand", Build.BRAND);
                report.put("android_release", Build.VERSION.RELEASE);
                report.put("sdk_int", Build.VERSION.SDK_INT);
                report.put("supported_abis", String.join(",", Build.SUPPORTED_ABIS));
                report.put("threads", threads);
                report.put("sys_logical_cores", sysSt.logicalCores);
                report.put("sys_cpu_mode", sysSt.sysCpuMode);
                report.put("sys_cpu_pct", round2(sysSt.sysCpuPct));
                report.put("sys_mem_used_gb", round2(sysSt.sysMemUsedGb));
                report.put("sys_mem_total_gb", round2(sysSt.sysMemTotalGb));
                report.put("ui_shell_mb", round2(sysSt.memory.uiShellMb));
                report.put("asr_mem_resident_mb", round2(sysSt.memory.asrMb));
                report.put("model_dir", modelDir.getAbsolutePath());
                report.put("license_present", new File(modelDir, "LICENSE").isFile());
                report.put("notice_present", new File(modelDir, "NOTICE").isFile());
                report.put("silero_vad_present", vadFile.isFile());
                report.put("cold_load_ms", round2(coldLoadMs));

                if (runStream) {
                    JSONObject streamObj = new JSONObject();
                    streamObj.put("rtf", round4(streamMetrics[0]));
                    streamObj.put("first_token_latency_ms", round2(streamMetrics[1]));
                    streamObj.put("compute_ms", round2(streamMetrics[2]));
                    streamObj.put("audio_ms", round2(streamMetrics[3]));
                    streamObj.put("vad_detected", anyVadDetected || streamMetrics[5] > 0);
                    streamObj.put("asr_cpu_avg_pct", round2(streamMetrics[7]));
                    streamObj.put("asr_cpu_peak_pct", round2(streamMetrics[8]));
                    streamObj.put("asr_mem_avg_mb", round2(streamMetrics[9]));
                    streamObj.put("asr_mem_peak_mb", round2(streamMetrics[10]));
                    streamObj.put("pss_mb", round2(streamPssMb));
                    streamObj.put("cpu_pct", round2(streamMetrics[7]));
                    streamObj.put("text", streamText);
                    report.put("streaming", streamObj);
                }

                if (runOffline) {
                    JSONObject offObj = new JSONObject();
                    offObj.put("rtf", round4(offlineMetrics[0]));
                    offObj.put("latency_ms", round2(offlineMetrics[1]));
                    offObj.put("audio_ms", round2(offlineMetrics[2]));
                    offObj.put("vad_segments", (int) Math.round(offlineMetrics[3]));
                    offObj.put("speech_ms", round2(offlineMetrics[4]));
                    offObj.put("asr_cpu_avg_pct", round2(offlineMetrics[5]));
                    offObj.put("asr_cpu_peak_pct", round2(offlineMetrics[6]));
                    offObj.put("asr_mem_avg_mb", round2(offlineMetrics[7]));
                    offObj.put("asr_mem_peak_mb", round2(offlineMetrics[8]));
                    offObj.put("pss_mb", round2(offlinePssMb));
                    offObj.put("cpu_pct", round2(offlineMetrics[5]));
                    offObj.put("text", offlineText);
                    report.put("offline", offObj);
                }

                final String fStreamText = streamText;
                final String fOfflineText = offlineText;
                final double fStreamEndMem = streamEndAsrMb;
                final double fOfflineEndMem = offlineEndAsrMb;

                uiHandler.post(() -> {
                    isBusy.set(holdBusyLock);
                    lastRunSourceLabel = sampleWav.getName().replace(".wav", "");
                    if ("streaming".equals(testMode)) {
                        hudAsrMemCurrentMb = fStreamEndMem;
                        applyStreamingStepUi(
                                fStreamText, streamMetrics[0], streamMetrics[1], streamMetrics[2],
                                streamMetrics[3], false, Math.max(1, (int) Math.round(streamMetrics[5])),
                                streamMetrics[7], streamMetrics[7], streamMetrics[8],
                                streamMetrics[9], streamMetrics[10], true, true);
                    } else if ("offline".equals(testMode)) {
                        hudRtf = offlineMetrics[0];
                        hudFirstTokenMs = offlineMetrics[1];
                        hudDecodeMs = offlineMetrics[1];
                        hudAudioSec = offlineMetrics[2] / 1000.0;
                        hudVadSegments = Math.max(1, (int) Math.round(offlineMetrics[3]));
                        hudAsrCpuCurrentPct = 0.0;
                        hudAsrCpuAvgPct = offlineMetrics[5];
                        hudAsrCpuPeakPct = offlineMetrics[6];
                        hudAsrMemCurrentMb = fOfflineEndMem;
                        hudAsrMemAvgMb = offlineMetrics[7];
                        hudAsrMemPeakMb = offlineMetrics[8];
                        hudHasRunStats = true;
                        lastRunWasFile = true;
                        setVadPillState("VAD " + hudVadSegments + " seg",
                                COL_ACCENT_BLUE, withAlpha(COL_ACCENT_BLUE, 34), COL_ACCENT_BLUE);
                        setTranscriptDisplay(fOfflineText, false);
                        tvModeSubStatus.setText(String.format(Locale.US,
                                "Offline done · %.2fs audio · RTF %.4f", hudAudioSec, hudRtf));
                    } else {
                        hudAsrMemCurrentMb = fStreamEndMem;
                        applyStreamingStepUi(
                                fStreamText, streamMetrics[0], streamMetrics[1], streamMetrics[2],
                                streamMetrics[3], false, Math.max(1, (int) Math.round(streamMetrics[5])),
                                streamMetrics[7], streamMetrics[7], streamMetrics[8],
                                streamMetrics[9], streamMetrics[10], true, true);
                        setTranscriptDisplay("[Stream] " + fStreamText + "\n[Offline] " + fOfflineText, false);
                        tvModeSubStatus.setText(String.format(Locale.US,
                                "Auto-Test PASS (%s · %dT) · Stream RTF %.4f · Offline RTF %.4f",
                                lang, threads, streamMetrics[0], offlineMetrics[0]));
                    }
                    pollSystemTelemetryNow();
                    refreshAllControlsUi();
                });
            } catch (Throwable t) {
                Log.e(TAG, "Auto-test failed for lang=" + lang, t);
                try {
                    report.put("status", "FAIL");
                    report.put("lang", lang);
                    report.put("error", t.toString());
                } catch (Throwable ignored) {
                }
                uiHandler.post(() -> {
                    isBusy.set(false);
                    refreshAllControlsUi();
                    tvModeSubStatus.setText("Auto-test FAIL: " + t.getMessage());
                });
            }

            String jsonLine = report.toString();
            Log.i(TAG, "VOXNEXUS_AUTO_TEST_JSON: " + jsonLine);

            String suffix = ("both".equals(testMode)) ? lang : (lang + "_" + testMode + "_" + threads + "t");
            if (extAutoDir != null) {
                writeAtomicUtf8(new File(extAutoDir, "result_" + lang + ".json"), jsonLine + "\n");
                if (!suffix.equals(lang)) {
                    writeAtomicUtf8(new File(extAutoDir, "result_" + suffix + ".json"), jsonLine + "\n");
                }
            }
            File intAutoDir = new File(getFilesDir(), "auto_test");
            if (!intAutoDir.exists()) intAutoDir.mkdirs();
            writeAtomicUtf8(new File(intAutoDir, "result_" + lang + ".json"), jsonLine + "\n");
        });
    }

    private static double round2(double v) {
        return Math.round(v * 100.0) / 100.0;
    }

    private static double round4(double v) {
        return Math.round(v * 10000.0) / 10000.0;
    }

    private static void writeAtomicUtf8(File target, String content) {
        try {
            File tmp = new File(target.getParentFile(), target.getName() + ".tmp");
            try (FileOutputStream fos = new FileOutputStream(tmp)) {
                fos.write(content.getBytes(StandardCharsets.UTF_8));
                fos.getFD().sync();
            }
            if (target.exists()) target.delete();
            tmp.renameTo(target);
        } catch (Throwable e) {
            Log.e(TAG, "Failed writing " + target, e);
        }
    }

    // ==================== Activity Results & Permissions ====================

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_RECORD_AUDIO) {
            if (grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
                startLiveMicCapture();
            } else {
                Toast.makeText(this, "Microphone permission is required for live streaming recognition.", Toast.LENGTH_LONG).show();
            }
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null) return;
        final Uri singleUri = data.getData();

        if (requestCode == REQ_IMPORT_MODEL_ZIP) {
            if (singleUri == null) return;
            final String targetLang = selectedLang;
            isBusy.set(true);
            refreshAllControlsUi();
            tvModeSubStatus.setText("Extracting and verifying model ZIP archive...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.importFromZipUri(MainActivity.this, singleUri, targetLang);
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        loadSelectedModelAsync(true, () -> Toast.makeText(
                                MainActivity.this, "Model ZIP archive imported and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        tvModeSubStatus.setText("ZIP import failed: " + ex.getMessage());
                        Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        } else if (requestCode == REQ_IMPORT_MODEL_DIR) {
            if (singleUri == null) return;
            final String targetLang = selectedLang;
            isBusy.set(true);
            refreshAllControlsUi();
            tvModeSubStatus.setText("Scanning selected model folder and copying weights...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.importFromDocumentTreeUri(MainActivity.this, singleUri, targetLang);
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        loadSelectedModelAsync(true, () -> Toast.makeText(
                                MainActivity.this, "Model folder imported and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        tvModeSubStatus.setText("Folder import failed: " + ex.getMessage());
                        Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        } else if (requestCode == REQ_IMPORT_LOOSE_FILES) {
            final List<Uri> pickedUris = new ArrayList<>();
            ClipData clip = data.getClipData();
            if (clip != null) {
                for (int i = 0; i < clip.getItemCount(); i++) {
                    Uri u = clip.getItemAt(i).getUri();
                    if (u != null) pickedUris.add(u);
                }
            }
            if (pickedUris.isEmpty() && singleUri != null) {
                pickedUris.add(singleUri);
            }
            if (pickedUris.isEmpty()) return;

            final String targetLang = selectedLang;
            isBusy.set(true);
            refreshAllControlsUi();
            tvModeSubStatus.setText("Importing " + pickedUris.size() + " selected model file(s)...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.LooseImportResult res =
                            ModelRepository.importFromLooseFileUris(MainActivity.this, pickedUris, targetLang);
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        if (res.complete) {
                            loadSelectedModelAsync(true, () -> Toast.makeText(
                                    MainActivity.this, res.message, Toast.LENGTH_SHORT).show());
                        } else {
                            tvModeSubStatus.setText(res.message);
                            Toast.makeText(MainActivity.this, res.message, Toast.LENGTH_LONG).show();
                        }
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        tvModeSubStatus.setText("Loose file import failed: " + ex.getMessage());
                        Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        } else if (requestCode == REQ_PICK_WAV_OFFLINE || requestCode == REQ_PICK_WAV_STREAM) {
            if (singleUri == null) return;
            final boolean forStream = (requestCode == REQ_PICK_WAV_STREAM);
            isBusy.set(true);
            refreshAllControlsUi();
            workerPool.execute(() -> {
                try {
                    File localWav = ModelRepository.copyContentUriToTempWav(MainActivity.this, singleUri);
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        if (forStream) {
                            executeStreamingWavFile(localWav, "Selected WAV");
                        } else {
                            executeOfflineWavTranscription(localWav, "Selected WAV");
                        }
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        isBusy.set(false);
                        refreshAllControlsUi();
                        Toast.makeText(MainActivity.this, "Failed reading WAV: " + ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        }
    }

    private void openUrl(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (Throwable t) {
            Toast.makeText(this, url, Toast.LENGTH_LONG).show();
        }
    }
}
