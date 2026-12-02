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
    private static final int REQ_PICK_WAV_FILE = 1003;
    private static final int REQ_IMPORT_MODEL_DIR = 1004;
    private static final int REQ_IMPORT_LOOSE_FILES = 1005;

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private final ExecutorService workerPool = Executors.newSingleThreadExecutor();
    private final TelemetrySampler telemetry = new TelemetrySampler();

    private String selectedLang = "zh";
    private String loadedLang = null;
    private volatile long engineHandle = 0L;
    private volatile double lastColdLoadMs = 0.0;
    private File unpackedVadFile;

    private int activeTab = 0; // 0 = Live Streaming Mic, 1 = Offline File
    private final AtomicBoolean isMicRecording = new AtomicBoolean(false);
    private final AtomicBoolean isSimStreaming = new AtomicBoolean(false);
    private Thread micThread;

    // UI references
    private Button btnLangZh;
    private Button btnLangEn;
    private TextView tvModelBadge;
    private TextView tvModelDirStatus;
    private Button btnHfGate;
    private Button btnLoadModel;

    private TextView tvMetricRtf;
    private TextView tvMetricLatency;
    private TextView tvMetricLatencySub;
    private TextView tvMetricPss;
    private TextView tvMetricCpu;
    private TextView tvVadPill;

    private Button btnTabStream;
    private Button btnTabOffline;
    private LinearLayout panelStreamControls;
    private LinearLayout panelOfflineControls;
    private Button btnMicToggle;
    private Button btnStreamSample;
    private Button btnOfflineSample;
    private Button btnOfflinePickWav;
    private TextView tvModeSubStatus;
    private TextView tvTranscript;

    private final Runnable periodicTelemetryTick = new Runnable() {
        @Override
        public void run() {
            double pss = TelemetrySampler.readProcessPssMb();
            tvMetricPss.setText(String.format(Locale.US, "%.1f MB", pss));
            if (isMicRecording.get() || isSimStreaming.get()) {
                double cpu = telemetry.sampleRollingCpuPercent();
                tvMetricCpu.setText(String.format(Locale.US, "%.1f %%", cpu));
            }
            uiHandler.postDelayed(this, 600L);
        }
    };

    private int dp(float v) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()));
    }

    private GradientDrawable roundedBg(int fill, int stroke, int radDp) {
        GradientDrawable gd = new GradientDrawable();
        gd.setColor(fill);
        gd.setCornerRadius(dp(radDp));
        if (stroke != 0) gd.setStroke(dp(1), stroke);
        return gd;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        buildDarkContentView();

        try {
            unpackedVadFile = ModelRepository.ensureBundledAssetsUnpacked(this);
        } catch (Throwable t) {
            Log.e(TAG, "Failed unpacking bundled Silero VAD / sample WAVs", t);
        }

        updateLanguageSelectionUi(false);
        uiHandler.postDelayed(periodicTelemetryTick, 400L);

        Intent startIntent = getIntent();
        boolean isAutoTest = startIntent != null && startIntent.hasExtra("auto_test_lang");
        if (!isAutoTest) {
            SharedPreferences sp = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
            if (!sp.getBoolean(KEY_NOTICE_ACK, false)) {
                showRegistrationNoticeDialog();
            }
            maybeAutoLoadSelectedModel();
        } else {
            handleAutoTestIntent(startIntent);
        }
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
        stopStreamingSession();
        workerPool.execute(() -> {
            long h = engineHandle;
            engineHandle = 0L;
            if (h != 0L) {
                VoxNexusAsrBridge.nativeDestroyEngine(h);
            }
        });
        workerPool.shutdown();
        super.onDestroy();
    }

    private void buildDarkContentView() {
        LinearLayout outer = new LinearLayout(this);
        outer.setOrientation(LinearLayout.VERTICAL);
        outer.setBackgroundColor(Color.parseColor("#070B14"));

        // 1. Top Header Bar
        LinearLayout topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(14), dp(12), dp(14), dp(12));
        topBar.setBackgroundColor(Color.parseColor("#0F172A"));

        LinearLayout titleCol = new LinearLayout(this);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        TextView tvTitle = new TextView(this);
        tvTitle.setText("VoxNexus ASR");
        tvTitle.setTextColor(Color.parseColor("#F8FAFC"));
        tvTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 17);
        tvTitle.setTypeface(Typeface.DEFAULT_BOLD);
        titleCol.addView(tvTitle);

        TextView tvSub = new TextView(this);
        tvSub.setText("VoxNexus-sherpa-mnn · Silero VAD · 100% On-Device");
        tvSub.setTextColor(Color.parseColor("#64748B"));
        tvSub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        titleCol.addView(tvSub);
        topBar.addView(titleCol, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button btnNotice = makeSmallTopBtn("Register", "#00E5A0", "#08291F");
        btnNotice.setOnClickListener(v -> showRegistrationNoticeDialog());
        LinearLayout.LayoutParams nlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(34));
        nlp.rightMargin = dp(8);
        topBar.addView(btnNotice, nlp);

        Button btnLicenses = makeSmallTopBtn("Licenses & Privacy", "#38BDF8", "#0B243C");
        btnLicenses.setOnClickListener(v -> startActivity(new Intent(this, LicenseActivity.class)));
        topBar.addView(btnLicenses, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(34)));

        outer.addView(topBar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(14), dp(12), dp(14), dp(24));

        // 2. Model Manager Card (#3b Customer Registration Funnel)
        LinearLayout modelCard = makeCard();
        LinearLayout modelHeader = new LinearLayout(this);
        modelHeader.setOrientation(LinearLayout.HORIZONTAL);
        modelHeader.setGravity(Gravity.CENTER_VERTICAL);

        TextView tvMgrTitle = new TextView(this);
        tvMgrTitle.setText("Model Manager · Single-Model On-Demand Loader");
        tvMgrTitle.setTextColor(Color.parseColor("#E2E8F0"));
        tvMgrTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13.5f);
        tvMgrTitle.setTypeface(Typeface.DEFAULT_BOLD);
        modelHeader.addView(tvMgrTitle, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        tvModelBadge = new TextView(this);
        tvModelBadge.setText("Unloaded");
        tvModelBadge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tvModelBadge.setTypeface(Typeface.DEFAULT_BOLD);
        tvModelBadge.setPadding(dp(8), dp(3), dp(8), dp(3));
        modelHeader.addView(tvModelBadge);
        modelCard.addView(modelHeader);

        // Language Radio / Segmented Selector
        LinearLayout langRow = new LinearLayout(this);
        langRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams langRowLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38));
        langRowLp.topMargin = dp(10);

        btnLangZh = new Button(this);
        btnLangZh.setText("Chinese (VoxNexus-ASR-zh)");
        btnLangZh.setAllCaps(false);
        btnLangZh.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        btnLangZh.setOnClickListener(v -> selectLanguage("zh"));
        LinearLayout.LayoutParams zhlp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        zhlp.rightMargin = dp(6);
        langRow.addView(btnLangZh, zhlp);

        btnLangEn = new Button(this);
        btnLangEn.setText("English (VoxNexus-ASR-en)");
        btnLangEn.setAllCaps(false);
        btnLangEn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        btnLangEn.setOnClickListener(v -> selectLanguage("en"));
        langRow.addView(btnLangEn, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));
        modelCard.addView(langRow, langRowLp);

        tvModelDirStatus = new TextView(this);
        tvModelDirStatus.setTextColor(Color.parseColor("#94A3B8"));
        tvModelDirStatus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tvModelDirStatus.setPadding(0, dp(8), 0, dp(8));
        modelCard.addView(tvModelDirStatus);

        // Funnel Action 1
        btnHfGate = makeFullActionBtn(
                "1. Open Hugging Face (Download VoxNexus-ASR-zh-mnn.zip)",
                "#38BDF8", "#0B243C");
        btnHfGate.setOnClickListener(v -> openUrl(ModelRepository.getHfRepoUrl(selectedLang)));
        modelCard.addView(btnHfGate, btnMarginLp());

        // Funnel Action 2
        Button btnHfDownload = makeFullActionBtn(
                "2. In-App Download with HF Token (Auto Extract)",
                "#00E5A0", "#07281E");
        btnHfDownload.setOnClickListener(v -> showHfTokenDownloadDialog());
        modelCard.addView(btnHfDownload, btnMarginLp());

        // Funnel Action 3 + Load Row
        LinearLayout offlineRow = new LinearLayout(this);
        offlineRow.setOrientation(LinearLayout.HORIZONTAL);
        Button btnOfflineImport = makeFullActionBtn(
                "Import ZIP / Folder / Files",
                "#FBBF24", "#2B2108");
        btnOfflineImport.setOnClickListener(v -> showOfflineImportDialog());
        LinearLayout.LayoutParams impLp = new LinearLayout.LayoutParams(0, dp(38), 1.25f);
        impLp.rightMargin = dp(6);
        offlineRow.addView(btnOfflineImport, impLp);

        btnLoadModel = makeFullActionBtn(
                "Load Model",
                "#A78BFA", "#1F1638");
        btnLoadModel.setOnClickListener(v -> loadSelectedModelAsync(null));
        offlineRow.addView(btnLoadModel, new LinearLayout.LayoutParams(0, dp(38), 0.75f));
        modelCard.addView(offlineRow);

        body.addView(modelCard, cardMarginLp());

        // 3. 4-Metric Real-Time Telemetry HUD (#3d)
        LinearLayout hudCard = makeCard();
        LinearLayout hudTitleRow = new LinearLayout(this);
        hudTitleRow.setOrientation(LinearLayout.HORIZONTAL);
        hudTitleRow.setGravity(Gravity.CENTER_VERTICAL);

        TextView tvHudTitle = new TextView(this);
        tvHudTitle.setText("Real-Time Telemetry");
        tvHudTitle.setTextColor(Color.parseColor("#E2E8F0"));
        tvHudTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        tvHudTitle.setTypeface(Typeface.DEFAULT_BOLD);
        hudTitleRow.addView(tvHudTitle, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        tvVadPill = new TextView(this);
        tvVadPill.setText("Silero VAD · Standby");
        tvVadPill.setTextColor(Color.parseColor("#94A3B8"));
        tvVadPill.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        tvVadPill.setPadding(dp(8), dp(3), dp(8), dp(3));
        tvVadPill.setBackground(roundedBg(Color.parseColor("#1E293B"), Color.parseColor("#334155"), 99));
        hudTitleRow.addView(tvVadPill);
        hudCard.addView(hudTitleRow);

        LinearLayout gridRow1 = new LinearLayout(this);
        gridRow1.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams grLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        grLp.topMargin = dp(8);

        tvMetricRtf = new TextView(this);
        TextView rtfSub = new TextView(this);
        LinearLayout cRtf = makeMetricTile("RTF (Real-Time Factor)", "--", "Lower is faster (<1.0 real-time)", "#00E5A0", tvMetricRtf, rtfSub);
        LinearLayout.LayoutParams m1Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        m1Lp.rightMargin = dp(8);
        gridRow1.addView(cRtf, m1Lp);

        tvMetricLatency = new TextView(this);
        tvMetricLatencySub = new TextView(this);
        LinearLayout cLat = makeMetricTile("Latency", "-- ms", "First-token / Whole-segment ms", "#38BDF8", tvMetricLatency, tvMetricLatencySub);
        gridRow1.addView(cLat, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        hudCard.addView(gridRow1, grLp);

        LinearLayout gridRow2 = new LinearLayout(this);
        gridRow2.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams gr2Lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        gr2Lp.topMargin = dp(8);

        tvMetricPss = new TextView(this);
        TextView pssSub = new TextView(this);
        LinearLayout cPss = makeMetricTile("Memory (Process PSS)",
                String.format(Locale.US, "%.1f MB", TelemetrySampler.readProcessPssMb()),
                "Debug.getPss() physical footprint", "#A78BFA", tvMetricPss, pssSub);
        LinearLayout.LayoutParams m3Lp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        m3Lp.rightMargin = dp(8);
        gridRow2.addView(cPss, m3Lp);

        tvMetricCpu = new TextView(this);
        TextView cpuSub = new TextView(this);
        LinearLayout cCpu = makeMetricTile("CPU Usage", "0.0 %",
                "/proc/self/stat (" + telemetry.getNumCores() + "-core normalized)", "#FBBF24", tvMetricCpu, cpuSub);
        gridRow2.addView(cCpu, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        hudCard.addView(gridRow2, gr2Lp);

        body.addView(hudCard, cardMarginLp());

        // 4. Dual Transcription Mode Card (#3c)
        LinearLayout asrCard = makeCard();
        LinearLayout tabRow = new LinearLayout(this);
        tabRow.setOrientation(LinearLayout.HORIZONTAL);

        btnTabStream = new Button(this);
        btnTabStream.setText("Live Streaming Mic");
        btnTabStream.setAllCaps(false);
        btnTabStream.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        btnTabStream.setOnClickListener(v -> switchModeTab(0));
        LinearLayout.LayoutParams t1Lp = new LinearLayout.LayoutParams(0, dp(38), 1f);
        t1Lp.rightMargin = dp(6);
        tabRow.addView(btnTabStream, t1Lp);

        btnTabOffline = new Button(this);
        btnTabOffline.setText("Offline Audio File");
        btnTabOffline.setAllCaps(false);
        btnTabOffline.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        btnTabOffline.setOnClickListener(v -> switchModeTab(1));
        tabRow.addView(btnTabOffline, new LinearLayout.LayoutParams(0, dp(38), 1f));
        asrCard.addView(tabRow);

        // Tab 1 controls
        panelStreamControls = new LinearLayout(this);
        panelStreamControls.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams pscLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pscLp.topMargin = dp(10);

        btnMicToggle = makeFullActionBtn("● Start Live Mic", "#00E5A0", "#07281E");
        btnMicToggle.setOnClickListener(v -> toggleLiveMicrophone());
        LinearLayout.LayoutParams micLp = new LinearLayout.LayoutParams(0, dp(42), 1.15f);
        micLp.rightMargin = dp(6);
        panelStreamControls.addView(btnMicToggle, micLp);

        btnStreamSample = makeFullActionBtn("▶ Stream 4s Sample", "#38BDF8", "#0B243C");
        btnStreamSample.setOnClickListener(v -> runSimulatedStreamingSample());
        panelStreamControls.addView(btnStreamSample, new LinearLayout.LayoutParams(0, dp(42), 0.85f));
        asrCard.addView(panelStreamControls, pscLp);

        // Tab 2 controls
        panelOfflineControls = new LinearLayout(this);
        panelOfflineControls.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams pocLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pocLp.topMargin = dp(10);

        btnOfflineSample = makeFullActionBtn("⚡ Transcribe 4s Sample", "#00E5A0", "#07281E");
        btnOfflineSample.setOnClickListener(v -> runOfflineBuiltinSample());
        LinearLayout.LayoutParams osLp = new LinearLayout.LayoutParams(0, dp(42), 1.05f);
        osLp.rightMargin = dp(6);
        panelOfflineControls.addView(btnOfflineSample, osLp);

        btnOfflinePickWav = makeFullActionBtn("📂 Pick Local WAV", "#38BDF8", "#0B243C");
        btnOfflinePickWav.setOnClickListener(v -> pickOfflineWavFile());
        panelOfflineControls.addView(btnOfflinePickWav, new LinearLayout.LayoutParams(0, dp(42), 0.95f));
        asrCard.addView(panelOfflineControls, pocLp);

        tvModeSubStatus = new TextView(this);
        tvModeSubStatus.setText("Ready: Load a model above to start live streaming recognition or offline WAV transcription.");
        tvModeSubStatus.setTextColor(Color.parseColor("#94A3B8"));
        tvModeSubStatus.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvModeSubStatus.setPadding(0, dp(10), 0, dp(8));
        asrCard.addView(tvModeSubStatus);

        LinearLayout transcriptBox = new LinearLayout(this);
        transcriptBox.setOrientation(LinearLayout.VERTICAL);
        transcriptBox.setMinimumHeight(dp(130));
        transcriptBox.setPadding(dp(12), dp(12), dp(12), dp(12));
        transcriptBox.setBackground(roundedBg(Color.parseColor("#090E1A"), Color.parseColor("#1E293B"), 10));

        tvTranscript = new TextView(this);
        tvTranscript.setText("Transcription output appears here locally in real time (100% on-device, zero cloud upload).");
        tvTranscript.setTextColor(Color.parseColor("#F1F5F9"));
        tvTranscript.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvTranscript.setLineSpacing(dp(4), 1.0f);
        transcriptBox.addView(tvTranscript);
        asrCard.addView(transcriptBox);

        body.addView(asrCard, cardMarginLp());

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
            topBar.setPadding(dp(14), dp(12) + topInset, dp(14), dp(12));
            body.setPadding(dp(14), dp(12), dp(14), dp(24) + bottomInset);
            return insets;
        });
        outer.requestApplyInsets();

        switchModeTab(0);
    }

    private LinearLayout makeCard() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(14), dp(12), dp(14), dp(12));
        c.setBackground(roundedBg(Color.parseColor("#0F172A"), Color.parseColor("#1E293B"), 12));
        return c;
    }

    private LinearLayout.LayoutParams cardMarginLp() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(12);
        return lp;
    }

    private LinearLayout.LayoutParams btnMarginLp() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38));
        lp.bottomMargin = dp(7);
        return lp;
    }

    private Button makeSmallTopBtn(String text, String strokeHex, String bgHex) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.parseColor(strokeHex));
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setBackground(roundedBg(Color.parseColor(bgHex), Color.parseColor(strokeHex), 8));
        return b;
    }

    private Button makeFullActionBtn(String text, String strokeHex, String bgHex) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextColor(Color.parseColor(strokeHex));
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setPadding(dp(10), 0, dp(10), 0);
        b.setBackground(roundedBg(Color.parseColor(bgHex), Color.parseColor(strokeHex), 8));
        return b;
    }

    private LinearLayout makeMetricTile(
            String label, String initVal, String sub, String accentHex,
            TextView valueView, TextView subView) {
        LinearLayout tile = new LinearLayout(this);
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setPadding(dp(11), dp(9), dp(11), dp(9));
        tile.setBackground(roundedBg(Color.parseColor("#090E1A"), Color.parseColor("#1E293B"), 10));

        TextView tvLbl = new TextView(this);
        tvLbl.setText(label);
        tvLbl.setTextColor(Color.parseColor("#94A3B8"));
        tvLbl.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        tile.addView(tvLbl);

        valueView.setText(initVal);
        valueView.setTextColor(Color.parseColor(accentHex));
        valueView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18.5f);
        valueView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        valueView.setPadding(0, dp(2), 0, dp(2));
        tile.addView(valueView);

        subView.setText(sub);
        subView.setTextColor(Color.parseColor("#64748B"));
        subView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10f);
        tile.addView(subView);
        return tile;
    }

    private void switchModeTab(int tab) {
        if (isMicRecording.get() || isSimStreaming.get()) {
            stopStreamingSession();
        }
        activeTab = tab;
        if (tab == 0) {
            btnTabStream.setTextColor(Color.parseColor("#070B14"));
            btnTabStream.setTypeface(Typeface.DEFAULT_BOLD);
            btnTabStream.setBackground(roundedBg(Color.parseColor("#00E5A0"), Color.parseColor("#00E5A0"), 8));
            btnTabOffline.setTextColor(Color.parseColor("#94A3B8"));
            btnTabOffline.setTypeface(Typeface.DEFAULT);
            btnTabOffline.setBackground(roundedBg(Color.parseColor("#131C31"), Color.parseColor("#1E293B"), 8));
            panelStreamControls.setVisibility(View.VISIBLE);
            panelOfflineControls.setVisibility(View.GONE);
        } else {
            btnTabOffline.setTextColor(Color.parseColor("#070B14"));
            btnTabOffline.setTypeface(Typeface.DEFAULT_BOLD);
            btnTabOffline.setBackground(roundedBg(Color.parseColor("#38BDF8"), Color.parseColor("#38BDF8"), 8));
            btnTabStream.setTextColor(Color.parseColor("#94A3B8"));
            btnTabStream.setTypeface(Typeface.DEFAULT);
            btnTabStream.setBackground(roundedBg(Color.parseColor("#131C31"), Color.parseColor("#1E293B"), 8));
            panelStreamControls.setVisibility(View.GONE);
            panelOfflineControls.setVisibility(View.VISIBLE);
        }
    }

    private void selectLanguage(String lang) {
        if (lang.equals(selectedLang)) return;
        stopStreamingSession();
        selectedLang = lang;
        updateLanguageSelectionUi(true);
    }

    private void updateLanguageSelectionUi(boolean triggerAutoLoad) {
        boolean isZh = "zh".equals(selectedLang);
        btnLangZh.setTextColor(Color.parseColor(isZh ? "#070B14" : "#94A3B8"));
        btnLangZh.setTypeface(isZh ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        btnLangZh.setBackground(roundedBg(
                Color.parseColor(isZh ? "#00E5A0" : "#131C31"),
                Color.parseColor(isZh ? "#00E5A0" : "#1E293B"), 8));

        btnLangEn.setTextColor(Color.parseColor(!isZh ? "#070B14" : "#94A3B8"));
        btnLangEn.setTypeface(!isZh ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        btnLangEn.setBackground(roundedBg(
                Color.parseColor(!isZh ? "#00E5A0" : "#131C31"),
                Color.parseColor(!isZh ? "#00E5A0" : "#1E293B"), 8));

        String zipName = ModelRepository.getHfZipFileName(selectedLang);
        btnHfGate.setText("1. Open Hugging Face (Download " + zipName + ")");
        tvModelDirStatus.setText(ModelRepository.describeModelDirStatus(this, selectedLang));

        boolean currentlyLoaded = engineHandle != 0L && selectedLang.equals(loadedLang);
        if (currentlyLoaded) {
            tvModelBadge.setText(String.format(Locale.US, "Loaded · %.0f ms", lastColdLoadMs));
            tvModelBadge.setTextColor(Color.parseColor("#00E5A0"));
            tvModelBadge.setBackground(roundedBg(Color.parseColor("#07281E"), Color.parseColor("#00E5A0"), 99));
        } else if (ModelRepository.isModelCompleteWithLicenses(this, ModelRepository.getModelDir(this, selectedLang))) {
            tvModelBadge.setText("Ready Locally");
            tvModelBadge.setTextColor(Color.parseColor("#38BDF8"));
            tvModelBadge.setBackground(roundedBg(Color.parseColor("#0B243C"), Color.parseColor("#38BDF8"), 99));
            if (triggerAutoLoad) {
                maybeAutoLoadSelectedModel();
            }
        } else {
            tvModelBadge.setText("Weights Required");
            tvModelBadge.setTextColor(Color.parseColor("#FBBF24"));
            tvModelBadge.setBackground(roundedBg(Color.parseColor("#2B2108"), Color.parseColor("#FBBF24"), 99));
        }
    }

    private void maybeAutoLoadSelectedModel() {
        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            loadSelectedModelAsync(null);
        }
    }

    private int defaultInferenceThreads() {
        int cores = telemetry.getNumCores();
        if (cores <= 4) return Math.max(2, cores);
        return 2;
    }

    private void loadSelectedModelAsync(Runnable onLoadedCallback) {
        final String targetLang = selectedLang;
        final File modelDir = ModelRepository.getModelDir(this, targetLang);
        if (!ModelRepository.isModelCompleteWithLicenses(this, modelDir)) {
            tvModelDirStatus.setText(ModelRepository.describeModelDirStatus(this, targetLang));
            Toast.makeText(this, "Please download the model via Hugging Face or import it locally first.", Toast.LENGTH_LONG).show();
            return;
        }

        tvModelBadge.setText("Loading...");
        tvModeSubStatus.setText("Loading " + ModelRepository.getModelDisplayName(targetLang) + " via VoxNexus-sherpa-mnn...");

        final int threads = defaultInferenceThreads();
        workerPool.execute(() -> {
            long prev = engineHandle;
            engineHandle = 0L;
            loadedLang = null;
            if (prev != 0L) {
                VoxNexusAsrBridge.nativeDestroyEngine(prev);
            }
            String vadPath = (unpackedVadFile != null && unpackedVadFile.isFile())
                    ? unpackedVadFile.getAbsolutePath() : "";
            long h = VoxNexusAsrBridge.nativeCreateEngine(modelDir.getAbsolutePath(), vadPath, threads);
            double loadMs = (h != 0L) ? VoxNexusAsrBridge.nativeGetLastLoadMs(h) : -1.0;
            engineHandle = h;
            if (h != 0L) {
                loadedLang = targetLang;
                lastColdLoadMs = loadMs;
            }
            double pss = TelemetrySampler.readProcessPssMb();
            uiHandler.post(() -> {
                updateLanguageSelectionUi(false);
                tvMetricPss.setText(String.format(Locale.US, "%.1f MB", pss));
                if (h != 0L) {
                    tvModeSubStatus.setText(String.format(Locale.US,
                            "Ready: %s loaded (%.1f ms, %d threads, Silero VAD active)",
                            ModelRepository.getModelDisplayName(targetLang), loadMs, threads));
                    if (onLoadedCallback != null) onLoadedCallback.run();
                } else {
                    tvModeSubStatus.setText("Model load failed. Please verify model files are intact.");
                }
            });
        });
    }

    // ==================== First-Launch Registration Notice Dialog (#3a) ====================

    private void showRegistrationNoticeDialog() {
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dlg.setCancelable(false);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(18), dp(20), dp(18));
        box.setBackground(roundedBg(Color.parseColor("#0F172A"), Color.parseColor("#334155"), 14));

        TextView tvHead = new TextView(this);
        tvHead.setText("Usage & Commercial Registration Notice");
        tvHead.setTextColor(Color.parseColor("#00E5A0"));
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvMsg = new TextView(this);
        tvMsg.setText(
                "Free for evaluation. For commercial use, please register on our official website "
                + "(or check commercial use on the Hugging Face gated model form).");
        tvMsg.setTextColor(Color.parseColor("#E2E8F0"));
        tvMsg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        tvMsg.setLineSpacing(dp(3), 1.0f);
        tvMsg.setPadding(0, dp(12), 0, dp(14));
        box.addView(tvMsg);

        Button btnReg = makeFullActionBtn("Official Commercial Registration (voxnexus.ai)", "#00E5A0", "#07281E");
        btnReg.setOnClickListener(v -> openUrl(ModelRepository.URL_COMMERCIAL_REGISTER));
        box.addView(btnReg, btnMarginLp());

        Button btnHf = makeFullActionBtn("Get Models on Hugging Face", "#38BDF8", "#0B243C");
        btnHf.setOnClickListener(v -> openUrl(ModelRepository.URL_HF_ORG));
        box.addView(btnHf, btnMarginLp());

        Button btnAck = makeFullActionBtn("I Understand, Continue", "#F8FAFC", "#1E293B");
        btnAck.setOnClickListener(v -> {
            getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
                    .edit()
                    .putBoolean(KEY_NOTICE_ACK, true)
                    .apply();
            dlg.dismiss();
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

    // ==================== HF Token Download Dialog (#3b Action 2) ====================

    private void showHfTokenDownloadDialog() {
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(18), dp(16), dp(18), dp(16));
        box.setBackground(roundedBg(Color.parseColor("#0F172A"), Color.parseColor("#334155"), 14));

        final String targetLang = selectedLang;
        final String modelName = ModelRepository.getModelDisplayName(targetLang);

        TextView tvHead = new TextView(this);
        tvHead.setText("Download Gated Model · " + modelName);
        tvHead.setTextColor(Color.parseColor("#00E5A0"));
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvHint = new TextView(this);
        tvHint.setText("No token? Tap Cancel -> '1. Open Hugging Face' to download "
                + ModelRepository.getHfZipFileName(targetLang)
                + " directly in your browser, then tap 'Import ZIP / Folder / Files'.\n\n"
                + "Or enter a personal read-only token (hf_...) for 1-step in-app download:");
        tvHint.setTextColor(Color.parseColor("#CBD5E1"));
        tvHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        tvHint.setPadding(0, dp(8), 0, dp(10));
        box.addView(tvHint);

        SharedPreferences sp = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        EditText etToken = new EditText(this);
        etToken.setHint("hf_xxxxxxxxxxxxxxxxxxxxxxxx");
        etToken.setHintTextColor(Color.parseColor("#475569"));
        etToken.setTextColor(Color.parseColor("#F8FAFC"));
        etToken.setText(sp.getString(KEY_SAVED_HF_TOKEN, ""));
        etToken.setSingleLine(true);
        etToken.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        etToken.setPadding(dp(12), dp(10), dp(12), dp(10));
        etToken.setBackground(roundedBg(Color.parseColor("#090E1A"), Color.parseColor("#334155"), 8));
        box.addView(etToken);

        ProgressBar pb = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        pb.setMax(100);
        pb.setProgress(0);
        LinearLayout.LayoutParams pbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(12));
        pbLp.topMargin = dp(12);
        box.addView(pb, pbLp);

        TextView tvProg = new TextView(this);
        tvProg.setText("Ready (direct HTTPS from huggingface.co/voxnexusai/" + modelName + ")");
        tvProg.setTextColor(Color.parseColor("#94A3B8"));
        tvProg.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        tvProg.setPadding(0, dp(6), 0, dp(12));
        box.addView(tvProg);

        LinearLayout btnRow = new LinearLayout(this);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);

        Button btnCancel = makeFullActionBtn("Cancel", "#94A3B8", "#1E293B");
        btnCancel.setOnClickListener(v -> dlg.dismiss());
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(0, dp(40), 0.8f);
        clp.rightMargin = dp(8);
        btnRow.addView(btnCancel, clp);

        Button btnStart = makeFullActionBtn("Download", "#00E5A0", "#07281E");
        btnRow.addView(btnStart, new LinearLayout.LayoutParams(0, dp(40), 1.2f));
        box.addView(btnRow);

        btnStart.setOnClickListener(v -> {
            final String token = etToken.getText().toString().trim();
            if (token.isEmpty()) {
                tvProg.setTextColor(Color.parseColor("#F87171"));
                tvProg.setText("Please enter your Hugging Face token (starts with hf_).");
                return;
            }
            sp.edit().putString(KEY_SAVED_HF_TOKEN, token).apply();
            btnStart.setEnabled(false);
            btnCancel.setEnabled(false);
            tvProg.setTextColor(Color.parseColor("#38BDF8"));
            tvProg.setText("Connecting to Hugging Face...");

            new Thread(() -> {
                try {
                    ModelRepository.downloadFromHuggingFace(
                            MainActivity.this,
                            targetLang,
                            token,
                            (file, idx, total, read, len) -> uiHandler.post(() -> {
                                int filePct = (len > 0) ? (int) ((read * 100L) / len) : 50;
                                int overall = ((idx - 1) * 100 + filePct) / total;
                                pb.setProgress(Math.min(100, overall));
                                tvProg.setText(String.format(Locale.US,
                                        "Downloading [%d/%d] %s (%.2f MB)",
                                        idx, total, file, read / (1024.0 * 1024.0)));
                            }));
                    uiHandler.post(() -> {
                        dlg.dismiss();
                        updateLanguageSelectionUi(false);
                        loadSelectedModelAsync(() -> Toast.makeText(
                                MainActivity.this, modelName + " downloaded and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        btnStart.setEnabled(true);
                        btnCancel.setEnabled(true);
                        tvProg.setTextColor(Color.parseColor("#F87171"));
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

    // ==================== Offline ZIP / Directory / Loose Files Import (#3b Action 3) ====================

    private void showOfflineImportDialog() {
        Dialog dlg = new Dialog(this);
        dlg.requestWindowFeature(Window.FEATURE_NO_TITLE);
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(18), dp(16), dp(18), dp(16));
        box.setBackground(roundedBg(Color.parseColor("#0F172A"), Color.parseColor("#334155"), 14));

        final String modelName = ModelRepository.getModelDisplayName(selectedLang);
        final String zipName = ModelRepository.getHfZipFileName(selectedLang);
        final File appModelDir = ModelRepository.getModelDir(this, selectedLang);

        TextView tvHead = new TextView(this);
        tvHead.setText("Import Local Model · " + modelName);
        tvHead.setTextColor(Color.parseColor("#FBBF24"));
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(tvHead);

        TextView tvGuide = new TextView(this);
        tvGuide.setText("Recommended: Download " + zipName
                + " from Hugging Face in your browser, then choose Option 1.\n"
                + "Already have unzipped .mnn files? Choose Option 2 (Folder) or Option 3 (Loose Files in Downloads — long-press to multi-select all 4 files).");
        tvGuide.setTextColor(Color.parseColor("#CBD5E1"));
        tvGuide.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        tvGuide.setLineSpacing(dp(2), 1.0f);
        tvGuide.setPadding(0, dp(8), 0, dp(12));
        box.addView(tvGuide);

        Button btnPickZip = makeFullActionBtn(
                "1. Select .zip Archive (" + zipName + ")",
                "#00E5A0", "#07281E");
        btnPickZip.setOnClickListener(v -> {
            dlg.dismiss();
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.putExtra(Intent.EXTRA_MIME_TYPES, new String[]{
                    "application/zip", "application/x-zip-compressed", "application/octet-stream"
            });
            startActivityForResult(pick, REQ_IMPORT_MODEL_ZIP);
        });
        box.addView(btnPickZip, btnMarginLp());

        Button btnPickFolder = makeFullActionBtn(
                "2. Select Model Folder (Subfolder Picker)",
                "#38BDF8", "#0B243C");
        btnPickFolder.setOnClickListener(v -> {
            dlg.dismiss();
            try {
                Intent tree = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                tree.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                startActivityForResult(tree, REQ_IMPORT_MODEL_DIR);
            } catch (Throwable t) {
                Toast.makeText(this, "Folder picker unavailable on this ROM; please use Option 1 (.zip) or Option 3 (Loose Files).", Toast.LENGTH_LONG).show();
            }
        });
        box.addView(btnPickFolder, btnMarginLp());

        Button btnPickLoose = makeFullActionBtn(
                "3. Select Loose Files (.mnn + tokens.txt)",
                "#FBBF24", "#2B2108");
        btnPickLoose.setOnClickListener(v -> {
            dlg.dismiss();
            Toast.makeText(this, "Long-press files to select encoder.mnn, decoder.mnn, joiner.mnn, and tokens.txt together.", Toast.LENGTH_LONG).show();
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            startActivityForResult(pick, REQ_IMPORT_LOOSE_FILES);
        });
        box.addView(btnPickLoose, btnMarginLp());

        Button btnScanAppDir = makeFullActionBtn(
                "4. Scan App Model Dir & Load (adb push)",
                "#CBD5E1", "#1E293B");
        btnScanAppDir.setOnClickListener(v -> {
            dlg.dismiss();
            updateLanguageSelectionUi(false);
            loadSelectedModelAsync(null);
        });
        box.addView(btnScanAppDir, btnMarginLp());

        TextView tvDirFoot = new TextView(this);
        tvDirFoot.setText("App dir: " + appModelDir.getAbsolutePath());
        tvDirFoot.setTextColor(Color.parseColor("#64748B"));
        tvDirFoot.setTextSize(TypedValue.COMPLEX_UNIT_SP, 10.5f);
        tvDirFoot.setPadding(0, dp(2), 0, dp(10));
        box.addView(tvDirFoot);

        Button btnCancel = makeFullActionBtn("Cancel", "#94A3B8", "#131C31");
        btnCancel.setOnClickListener(v -> dlg.dismiss());
        box.addView(btnCancel, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(38)));

        dlg.setContentView(box);
        dlg.show();
        if (dlg.getWindow() != null) {
            int width = (int) (getResources().getDisplayMetrics().widthPixels * 0.92f);
            dlg.getWindow().setLayout(width, ViewGroup.LayoutParams.WRAP_CONTENT);
        }
    }

    // ==================== Tab 1: Live Streaming Mic + Silero VAD ====================

    private void toggleLiveMicrophone() {
        if (isMicRecording.get() || isSimStreaming.get()) {
            stopStreamingSession();
            return;
        }
        if (!ensureModelLoadedForAction()) return;

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M
                && checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, REQ_RECORD_AUDIO);
            return;
        }
        startLiveMicCapture();
    }

    private void startLiveMicCapture() {
        final long handle = engineHandle;
        if (handle == 0L) return;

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
            Toast.makeText(this, "Microphone init failed on this device. Try 'Stream 4s Sample'.", Toast.LENGTH_LONG).show();
            return;
        }

        isMicRecording.set(true);
        btnMicToggle.setText("■ Stop Live Mic");
        btnMicToggle.setTextColor(Color.parseColor("#F87171"));
        btnMicToggle.setBackground(roundedBg(Color.parseColor("#351014"), Color.parseColor("#F87171"), 8));
        tvModeSubStatus.setText("Capturing 16 kHz mono audio · Silero VAD endpointing & streaming decode active...");
        tvTranscript.setText("");

        micThread = new Thread(() -> {
            short[] pcm = new short[chunkSamples];
            double[] metrics = new double[6];
            VoxNexusAsrBridge.nativeStartStream(handle);
            telemetry.sampleRollingCpuPercent();
            try {
                recorder.startRecording();
                while (isMicRecording.get() && engineHandle == handle) {
                    int n = recorder.read(pcm, 0, chunkSamples);
                    if (n > 0) {
                        String txt = VoxNexusAsrBridge.nativeAcceptStreamChunk(handle, pcm, n, metrics);
                        double rtf = metrics[0];
                        double ttft = metrics[1];
                        boolean vadActive = metrics[4] > 0.5;
                        uiHandler.post(() -> updateStreamingHud(txt, rtf, ttft, vadActive, false));
                    }
                }
            } catch (Throwable t) {
                Log.e(TAG, "Error during AudioRecord streaming", t);
            } finally {
                try {
                    recorder.stop();
                } catch (Throwable ignored) {
                }
                recorder.release();
                String finalTxt = VoxNexusAsrBridge.nativeFinishStream(handle, metrics);
                double rtf = metrics[0];
                double ttft = metrics[1];
                uiHandler.post(() -> {
                    isMicRecording.set(false);
                    resetStreamButtonsUi();
                    updateStreamingHud(finalTxt, rtf, ttft, false, true);
                });
            }
        }, "voxnexus-mic-stream");
        micThread.start();
    }

    private void runSimulatedStreamingSample() {
        if (isMicRecording.get() || isSimStreaming.get()) {
            stopStreamingSession();
            return;
        }
        if (!ensureModelLoadedForAction()) return;

        final long handle = engineHandle;
        final String lang = loadedLang;
        isSimStreaming.set(true);
        btnStreamSample.setText("■ Stop Stream");
        tvTranscript.setText("");
        tvModeSubStatus.setText("Streaming built-in 4s sample in 60 ms real-time chunks with Silero VAD...");

        workerPool.execute(() -> {
            double[] metrics = new double[6];
            try {
                File sampleFile = ModelRepository.getSampleWavFile(this, lang);
                short[] allPcm = ModelRepository.readMono16kWavPcm16(sampleFile);
                VoxNexusAsrBridge.nativeStartStream(handle);
                telemetry.beginInferenceWindow();
                final int step = 960; // 60 ms
                int pos = 0;
                while (pos < allPcm.length && isSimStreaming.get() && engineHandle == handle) {
                    int len = Math.min(step, allPcm.length - pos);
                    short[] chunk = new short[len];
                    System.arraycopy(allPcm, pos, chunk, 0, len);
                    pos += len;

                    long tChunk0 = System.currentTimeMillis();
                    String partial = VoxNexusAsrBridge.nativeAcceptStreamChunk(handle, chunk, len, metrics);
                    double rtf = metrics[0];
                    double ttft = metrics[1];
                    boolean vadOn = metrics[4] > 0.5;
                    uiHandler.post(() -> updateStreamingHud(partial, rtf, ttft, vadOn, false));

                    long elapsed = System.currentTimeMillis() - tChunk0;
                    long sleepMs = Math.max(5L, 55L - elapsed);
                    Thread.sleep(sleepMs);
                }
                String finalTxt = VoxNexusAsrBridge.nativeFinishStream(handle, metrics);
                double cpuPct = telemetry.endInferenceWindowCpuPercent();
                double rtf = metrics[0];
                double ttft = metrics[1];
                uiHandler.post(() -> {
                    isSimStreaming.set(false);
                    resetStreamButtonsUi();
                    tvMetricCpu.setText(String.format(Locale.US, "%.1f %%", cpuPct));
                    updateStreamingHud(finalTxt, rtf, ttft, false, true);
                });
            } catch (Throwable t) {
                Log.e(TAG, "Simulated streaming failed", t);
                uiHandler.post(() -> {
                    isSimStreaming.set(false);
                    resetStreamButtonsUi();
                    tvModeSubStatus.setText("Streaming playback error: " + t.getMessage());
                });
            }
        });
    }

    private void stopStreamingSession() {
        isMicRecording.set(false);
        isSimStreaming.set(false);
        resetStreamButtonsUi();
    }

    private void resetStreamButtonsUi() {
        btnMicToggle.setText("● Start Live Mic");
        btnMicToggle.setTextColor(Color.parseColor("#00E5A0"));
        btnMicToggle.setBackground(roundedBg(Color.parseColor("#07281E"), Color.parseColor("#00E5A0"), 8));
        btnStreamSample.setText("▶ Stream 4s Sample");
    }

    private void updateStreamingHud(String text, double rtf, double firstTokenMs, boolean vadActive, boolean finished) {
        tvMetricRtf.setText(String.format(Locale.US, "%.3f", rtf));
        if (firstTokenMs >= 0.0) {
            tvMetricLatency.setText(String.format(Locale.US, "%.1f ms", firstTokenMs));
            tvMetricLatencySub.setText("First-token latency (TTFT)");
        }
        tvMetricPss.setText(String.format(Locale.US, "%.1f MB", TelemetrySampler.readProcessPssMb()));
        if (vadActive) {
            tvVadPill.setText("Silero VAD · Speech");
            tvVadPill.setTextColor(Color.parseColor("#00E5A0"));
            tvVadPill.setBackground(roundedBg(Color.parseColor("#07281E"), Color.parseColor("#00E5A0"), 99));
        } else {
            tvVadPill.setText(finished ? "Silero VAD · Done" : "Silero VAD · Silence");
            tvVadPill.setTextColor(Color.parseColor("#94A3B8"));
            tvVadPill.setBackground(roundedBg(Color.parseColor("#1E293B"), Color.parseColor("#334155"), 99));
        }
        if (text != null && !text.isEmpty()) {
            tvTranscript.setText(text);
        } else if (finished) {
            tvTranscript.setText("(No speech detected)");
        }
        if (finished) {
            tvModeSubStatus.setText(String.format(Locale.US,
                    "Streaming finished · RTF=%.3f · First-token=%.1f ms", rtf, Math.max(0.0, firstTokenMs)));
        }
    }

    // ==================== Tab 2: Offline File + Silero VAD ====================

    private void runOfflineBuiltinSample() {
        if (!ensureModelLoadedForAction()) return;
        try {
            File sampleWav = ModelRepository.getSampleWavFile(this, loadedLang);
            executeOfflineWavTranscription(sampleWav, sampleWav.getName());
        } catch (Throwable t) {
            Toast.makeText(this, "Failed reading built-in sample WAV: " + t.getMessage(), Toast.LENGTH_SHORT).show();
        }
    }

    private void pickOfflineWavFile() {
        if (!ensureModelLoadedForAction()) return;
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("audio/*");
        startActivityForResult(pick, REQ_PICK_WAV_FILE);
    }

    private void executeOfflineWavTranscription(File wavFile, String displayLabel) {
        final long handle = engineHandle;
        if (handle == 0L) return;

        tvModeSubStatus.setText("Running Silero VAD segmentation & offline transcription on " + displayLabel + "...");
        tvVadPill.setText("Silero VAD · Segmenting");

        workerPool.execute(() -> {
            double[] metrics = new double[5];
            telemetry.beginInferenceWindow();
            String text = VoxNexusAsrBridge.nativeTranscribeWaveFileOffline(
                    handle, wavFile.getAbsolutePath(), metrics);
            double cpuPct = telemetry.endInferenceWindowCpuPercent();
            double pssMb = TelemetrySampler.readProcessPssMb();

            double rtf = metrics[0];
            double latencyMs = metrics[1];
            double audioMs = metrics[2];
            int vadSegments = (int) Math.round(metrics[3]);
            double speechMs = metrics[4];

            uiHandler.post(() -> {
                tvMetricRtf.setText(String.format(Locale.US, "%.3f", rtf));
                tvMetricLatency.setText(String.format(Locale.US, "%.1f ms", latencyMs));
                tvMetricLatencySub.setText("Whole-segment offline latency");
                tvMetricPss.setText(String.format(Locale.US, "%.1f MB", pssMb));
                tvMetricCpu.setText(String.format(Locale.US, "%.1f %%", cpuPct));

                tvVadPill.setText(String.format(Locale.US, "Silero VAD · %d seg(s)", Math.max(1, vadSegments)));
                tvVadPill.setTextColor(Color.parseColor("#38BDF8"));
                tvVadPill.setBackground(roundedBg(Color.parseColor("#0B243C"), Color.parseColor("#38BDF8"), 99));

                tvModeSubStatus.setText(String.format(Locale.US,
                        "Offline transcription complete (%s · %.2fs total · %.2fs active speech)",
                        displayLabel, audioMs / 1000.0, speechMs / 1000.0));
                tvTranscript.setText((text != null && !text.isEmpty()) ? text : "(No speech recognized)");
            });
        });
    }

    private boolean ensureModelLoadedForAction() {
        if (engineHandle != 0L && selectedLang.equals(loadedLang)) {
            return true;
        }
        File dir = ModelRepository.getModelDir(this, selectedLang);
        if (ModelRepository.isModelCompleteWithLicenses(this, dir)) {
            Toast.makeText(this, "Loading local model automatically, please wait...", Toast.LENGTH_SHORT).show();
            loadSelectedModelAsync(null);
        } else {
            Toast.makeText(this, "No model loaded: please download from Hugging Face or import locally first.", Toast.LENGTH_LONG).show();
        }
        return false;
    }

    // ==================== Automated Real-Device Verification (--es auto_test_lang zh|en) ====================

    private void handleAutoTestIntent(Intent intent) {
        final String lang = "en".equalsIgnoreCase(intent.getStringExtra("auto_test_lang")) ? "en" : "zh";
        final String overrideModelDir = intent.getStringExtra("model_override_dir");
        final String importPath = intent.getStringExtra("auto_test_import_path");
        final boolean clearFirst = intent.getBooleanExtra("auto_test_clear_first", false);
        final int threads = intent.getIntExtra("auto_test_threads", defaultInferenceThreads());

        selectedLang = lang;
        updateLanguageSelectionUi(false);
        tvModeSubStatus.setText("Running automated on-device verification (auto_test_lang=" + lang + ")...");

        workerPool.execute(() -> {
            JSONObject report = new JSONObject();
            File extAutoDir = getExternalFilesDir("auto_test");
            if (extAutoDir != null && !extAutoDir.exists()) extAutoDir.mkdirs();

            try {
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

                boolean complete = ModelRepository.isModelCompleteWithLicenses(this, modelDir);
                if (!complete) {
                    throw new IllegalStateException("Model incomplete in " + modelDir.getAbsolutePath());
                }

                File vadFile = ModelRepository.ensureBundledAssetsUnpacked(this);
                File sampleWav = ModelRepository.getSampleWavFile(this, lang);

                long prev = engineHandle;
                engineHandle = 0L;
                if (prev != 0L) VoxNexusAsrBridge.nativeDestroyEngine(prev);

                long h = VoxNexusAsrBridge.nativeCreateEngine(
                        modelDir.getAbsolutePath(), vadFile.getAbsolutePath(), threads);
                if (h == 0L) {
                    throw new IllegalStateException("nativeCreateEngine returned 0 for " + modelDir);
                }
                engineHandle = h;
                loadedLang = lang;
                double coldLoadMs = VoxNexusAsrBridge.nativeGetLastLoadMs(h);
                lastColdLoadMs = coldLoadMs;

                short[] pcm = ModelRepository.readMono16kWavPcm16(sampleWav);
                double[] streamMetrics = new double[6];
                VoxNexusAsrBridge.nativeStartStream(h);
                telemetry.beginInferenceWindow();
                int step = 960;
                boolean anyVadDetected = false;
                for (int pos = 0; pos < pcm.length; pos += step) {
                    int n = Math.min(step, pcm.length - pos);
                    short[] chunk = new short[n];
                    System.arraycopy(pcm, pos, chunk, 0, n);
                    VoxNexusAsrBridge.nativeAcceptStreamChunk(h, chunk, n, streamMetrics);
                    if (streamMetrics[4] > 0.5) anyVadDetected = true;
                }
                String streamText = VoxNexusAsrBridge.nativeFinishStream(h, streamMetrics);
                double streamCpuPct = telemetry.endInferenceWindowCpuPercent();
                double streamPssMb = TelemetrySampler.readProcessPssMb();

                double[] offlineMetrics = new double[5];
                telemetry.beginInferenceWindow();
                String offlineText = VoxNexusAsrBridge.nativeTranscribeWaveFileOffline(
                        h, sampleWav.getAbsolutePath(), offlineMetrics);
                double offlineCpuPct = telemetry.endInferenceWindowCpuPercent();
                double offlinePssMb = TelemetrySampler.readProcessPssMb();

                report.put("status", "PASS");
                report.put("package", getPackageName());
                report.put("lang", lang);
                report.put("device_model", Build.MODEL);
                report.put("device_brand", Build.BRAND);
                report.put("android_release", Build.VERSION.RELEASE);
                report.put("sdk_int", Build.VERSION.SDK_INT);
                report.put("supported_abis", String.join(",", Build.SUPPORTED_ABIS));
                report.put("threads", threads);
                report.put("model_dir", modelDir.getAbsolutePath());
                report.put("license_present", new File(modelDir, "LICENSE").isFile());
                report.put("notice_present", new File(modelDir, "NOTICE").isFile());
                report.put("silero_vad_present", vadFile.isFile());
                report.put("cold_load_ms", round2(coldLoadMs));

                JSONObject streamObj = new JSONObject();
                streamObj.put("rtf", round4(streamMetrics[0]));
                streamObj.put("first_token_latency_ms", round2(streamMetrics[1]));
                streamObj.put("compute_ms", round2(streamMetrics[2]));
                streamObj.put("audio_ms", round2(streamMetrics[3]));
                streamObj.put("vad_detected", anyVadDetected || streamMetrics[5] > 0);
                streamObj.put("pss_mb", round2(streamPssMb));
                streamObj.put("cpu_pct", round2(streamCpuPct));
                streamObj.put("text", streamText);
                report.put("streaming", streamObj);

                JSONObject offObj = new JSONObject();
                offObj.put("rtf", round4(offlineMetrics[0]));
                offObj.put("latency_ms", round2(offlineMetrics[1]));
                offObj.put("audio_ms", round2(offlineMetrics[2]));
                offObj.put("vad_segments", (int) Math.round(offlineMetrics[3]));
                offObj.put("speech_ms", round2(offlineMetrics[4]));
                offObj.put("pss_mb", round2(offlinePssMb));
                offObj.put("cpu_pct", round2(offlineCpuPct));
                offObj.put("text", offlineText);
                report.put("offline", offObj);

                final double uiRtf = offlineMetrics[0];
                final double uiLat = offlineMetrics[1];
                final double uiPss = Math.max(streamPssMb, offlinePssMb);
                final double uiCpu = Math.max(streamCpuPct, offlineCpuPct);
                uiHandler.post(() -> {
                    updateLanguageSelectionUi(false);
                    tvMetricRtf.setText(String.format(Locale.US, "%.3f", uiRtf));
                    tvMetricLatency.setText(String.format(Locale.US, "%.1f ms", uiLat));
                    tvMetricPss.setText(String.format(Locale.US, "%.1f MB", uiPss));
                    tvMetricCpu.setText(String.format(Locale.US, "%.1f %%", uiCpu));
                    tvModeSubStatus.setText("Automated verification PASSED (" + lang + ") · Streaming + Offline + Silero VAD");
                    tvTranscript.setText("[Streaming] " + streamText + "\n[Offline] " + offlineText);
                });
            } catch (Throwable t) {
                Log.e(TAG, "Auto-test failed for lang=" + lang, t);
                try {
                    report.put("status", "FAIL");
                    report.put("lang", lang);
                    report.put("error", t.toString());
                } catch (Throwable ignored) {
                }
            }

            String jsonLine = report.toString();
            Log.i(TAG, "VOXNEXUS_AUTO_TEST_JSON: " + jsonLine);

            if (extAutoDir != null) {
                writeAtomicUtf8(new File(extAutoDir, "result_" + lang + ".json"), jsonLine + "\n");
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
            tvModeSubStatus.setText("Extracting and verifying model ZIP archive...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.importFromZipUri(MainActivity.this, singleUri, targetLang);
                    uiHandler.post(() -> {
                        updateLanguageSelectionUi(false);
                        loadSelectedModelAsync(() -> Toast.makeText(
                                MainActivity.this, "Model ZIP archive imported and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        tvModeSubStatus.setText("ZIP import failed: " + ex.getMessage());
                        Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        } else if (requestCode == REQ_IMPORT_MODEL_DIR) {
            if (singleUri == null) return;
            final String targetLang = selectedLang;
            tvModeSubStatus.setText("Scanning selected model folder and copying weights...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.importFromDocumentTreeUri(MainActivity.this, singleUri, targetLang);
                    uiHandler.post(() -> {
                        updateLanguageSelectionUi(false);
                        loadSelectedModelAsync(() -> Toast.makeText(
                                MainActivity.this, "Model folder imported and loaded!", Toast.LENGTH_SHORT).show());
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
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
            tvModeSubStatus.setText("Importing " + pickedUris.size() + " selected model file(s)...");
            workerPool.execute(() -> {
                try {
                    ModelRepository.LooseImportResult res =
                            ModelRepository.importFromLooseFileUris(MainActivity.this, pickedUris, targetLang);
                    uiHandler.post(() -> {
                        updateLanguageSelectionUi(false);
                        if (res.complete) {
                            loadSelectedModelAsync(() -> Toast.makeText(
                                    MainActivity.this, res.message, Toast.LENGTH_SHORT).show());
                        } else {
                            tvModeSubStatus.setText(res.message);
                            Toast.makeText(MainActivity.this, res.message, Toast.LENGTH_LONG).show();
                        }
                    });
                } catch (Throwable ex) {
                    uiHandler.post(() -> {
                        tvModeSubStatus.setText("Loose file import failed: " + ex.getMessage());
                        Toast.makeText(MainActivity.this, ex.getMessage(), Toast.LENGTH_LONG).show();
                    });
                }
            });
        } else if (requestCode == REQ_PICK_WAV_FILE) {
            if (singleUri == null) return;
            workerPool.execute(() -> {
                try {
                    File localWav = ModelRepository.copyContentUriToTempWav(MainActivity.this, singleUri);
                    uiHandler.post(() -> executeOfflineWavTranscription(localWav, "Selected WAV"));
                } catch (Throwable ex) {
                    uiHandler.post(() -> Toast.makeText(
                            MainActivity.this, "Failed reading WAV: " + ex.getMessage(), Toast.LENGTH_LONG).show());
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
