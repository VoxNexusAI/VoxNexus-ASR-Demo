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

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/**
 * In-App License & Privacy Screen (#3e, #12, #13):
 * Displays:
 *  1) VoxNexus ASR Community License 1.0 notice & commercial registration portal
 *  2) Offline Zero-Upload Privacy Policy (PRIVACY.md)
 *  3) Apache License 2.0 (VoxNexus-sherpa-mnn, alibaba/MNN 3.6.2, sherpa-mnn / sherpa-onnx)
 *  4) MIT License (snakers4/silero-vad — open-source Silero VAD)
 */
public class LicenseActivity extends Activity {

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

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.parseColor("#070B14"));

        // Header bar
        LinearLayout topBar = new LinearLayout(this);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(16), dp(14), dp(16), dp(14));
        topBar.setBackgroundColor(Color.parseColor("#0F172A"));

        Button backBtn = new Button(this);
        backBtn.setText("← Back");
        backBtn.setAllCaps(false);
        backBtn.setTextColor(Color.parseColor("#00E5A0"));
        backBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        backBtn.setBackground(roundedBg(Color.parseColor("#13233A"), Color.parseColor("#1E3A5F"), 8));
        backBtn.setPadding(dp(12), dp(6), dp(12), dp(6));
        backBtn.setOnClickListener(v -> finish());
        topBar.addView(backBtn, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(36)));

        TextView title = new TextView(this);
        title.setText("  Licenses & Privacy");
        title.setTextColor(Color.parseColor("#F8FAFC"));
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        topBar.addView(title, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        root.addView(topBar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        ScrollView scroll = new ScrollView(this);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(dp(16), dp(16), dp(16), dp(28));

        // Section 1: VoxNexus ASR Community License 1.0
        String sec1Body =
                "Free for evaluation. For commercial use, please register on our official website "
                + "or via the Hugging Face gated model form.\n\n"
                + "• Application source code & runtime (VoxNexus-ASR-Demo / VoxNexus-sherpa-mnn) are licensed under Apache License 2.0. This APK contains zero bundled VoxNexus-ASR model weights.\n"
                + "• Model weights (VoxNexus-ASR-zh / VoxNexus-ASR-en) are distributed exclusively via official gated Hugging Face repositories under the VoxNexus ASR Community License 1.0, retaining LICENSE and NOTICE files alongside the model weights.";
        LinearLayout card1 = buildSectionCard(
                "1. Model License & Registration · VoxNexus ASR Community License 1.0",
                "#00E5A0",
                sec1Body);

        LinearLayout linkRow = new LinearLayout(this);
        linkRow.setOrientation(LinearLayout.HORIZONTAL);
        linkRow.setPadding(0, dp(10), 0, 0);

        Button btnWeb = buildActionBtn("Commercial Registration (voxnexus.ai)", "#00E5A0", "#06281E");
        btnWeb.setOnClickListener(v -> openUrl(ModelRepository.URL_COMMERCIAL_REGISTER));
        LinearLayout.LayoutParams lp1 = new LinearLayout.LayoutParams(0, dp(40), 1f);
        lp1.rightMargin = dp(8);
        linkRow.addView(btnWeb, lp1);

        Button btnHf = buildActionBtn("Hugging Face Models", "#38BDF8", "#0A2540");
        btnHf.setOnClickListener(v -> openUrl(ModelRepository.URL_HF_ORG));
        linkRow.addView(btnHf, new LinearLayout.LayoutParams(0, dp(40), 1f));
        card1.addView(linkRow);
        content.addView(card1, cardMargins());

        // Section 2: Privacy Policy (PRIVACY.md)
        String sec2Body =
                "• 100% On-Device Inference (Zero Cloud Upload): Live microphone audio, selected local WAV files, and recognized transcripts are processed exclusively in device RAM and CPU (VoxNexus-sherpa-mnn) and are never uploaded to any server.\n"
                + "• Zero Telemetry & Analytics SDKs: This application integrates zero advertising, analytics, crash-reporting, or third-party tracking SDKs.\n"
                + "• Minimal Network Scope: INTERNET permission is used solely when you explicitly tap 'Download Model with HF Token' to connect directly to huggingface.co over HTTPS. Once imported offline, the app operates 100% in Airplane Mode.";
        content.addView(buildSectionCard(
                "2. Offline Zero-Upload Privacy Policy (PRIVACY.md)",
                "#38BDF8",
                sec2Body), cardMargins());

        // Section 3: Apache License 2.0
        String sec3Body =
                "This application and its underlying runtime components are licensed under the Apache License, Version 2.0 (http://www.apache.org/licenses/LICENSE-2.0):\n\n"
                + "• VoxNexusAI/VoxNexus-ASR-Demo (android/) — Copyright 2026 VoxNexus (Apache-2.0)\n"
                + "• VoxNexusAI/VoxNexus-sherpa-mnn — Copyright 2026 VoxNexus (Apache-2.0)\n"
                + "• alibaba/MNN (v3.6.2) — Copyright 2018 Alibaba Group Holding Limited (Apache-2.0)\n"
                + "• k2-fsa/sherpa-mnn & sherpa-onnx — Copyright 2022-2024 Xiaomi Corporation & Contributors (Apache-2.0)\n"
                + "• kaldi-native-fbank / kaldi-decoder / openfst — Apache-2.0 & BSD-3-Clause compatible notices (see licenses/mnn-sherpa-third-party.txt in the source repository).\n\n"
                + "Licensed under the Apache License, Version 2.0 (the \"License\"); you may not use these components except in compliance with the License. "
                + "Unless required by applicable law or agreed to in writing, software distributed under the License is distributed on an \"AS IS\" BASIS, "
                + "WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.";
        content.addView(buildSectionCard(
                "3. Open-Source Runtime Licenses · Apache License 2.0",
                "#A78BFA",
                sec3Body), cardMargins());

        // Section 4: MIT License (Silero VAD)
        String sileroLic = ModelRepository.readAssetText(this, "vad/LICENSE_SILERO_VAD.txt");
        String sec4Body =
                "The bundled voice activity detection model (assets/vad/silero_vad.mnn) is the open-source third-party Silero VAD, distributed under the MIT License:\n"
                + "Upstream Repository: https://github.com/snakers4/silero-vad\n\n"
                + sileroLic.trim();
        content.addView(buildSectionCard(
                "4. Third-Party Open-Source VAD · Silero VAD (MIT License)",
                "#FBBF24",
                sec4Body), cardMargins());

        scroll.addView(content);
        root.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);

        root.setOnApplyWindowInsetsListener((v, insets) -> {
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
            topBar.setPadding(dp(16), dp(14) + topInset, dp(16), dp(14));
            content.setPadding(dp(16), dp(16), dp(16), dp(28) + bottomInset);
            return insets;
        });
        root.requestApplyInsets();
    }

    private LinearLayout.LayoutParams cardMargins() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = dp(14);
        return lp;
    }

    private LinearLayout buildSectionCard(String heading, String accentHex, String body) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(14), dp(16), dp(14));
        card.setBackground(roundedBg(Color.parseColor("#0F172A"), Color.parseColor("#1E293B"), 12));

        TextView tvHead = new TextView(this);
        tvHead.setText(heading);
        tvHead.setTextColor(Color.parseColor(accentHex));
        tvHead.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14.5f);
        tvHead.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(tvHead);

        View div = new View(this);
        div.setBackgroundColor(Color.parseColor("#1E293B"));
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(1));
        dlp.topMargin = dp(8);
        dlp.bottomMargin = dp(8);
        card.addView(div, dlp);

        TextView tvBody = new TextView(this);
        tvBody.setText(body);
        tvBody.setTextColor(Color.parseColor("#CBD5E1"));
        tvBody.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12.5f);
        tvBody.setLineSpacing(dp(3), 1.0f);
        card.addView(tvBody);
        return card;
    }

    private Button buildActionBtn(String label, String strokeHex, String bgHex) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(Color.parseColor(strokeHex));
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11.5f);
        b.setBackground(roundedBg(Color.parseColor(bgHex), Color.parseColor(strokeHex), 8));
        return b;
    }

    private void openUrl(String url) {
        try {
            Intent i = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            startActivity(i);
        } catch (Throwable ignored) {
        }
    }
}
