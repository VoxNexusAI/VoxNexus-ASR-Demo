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

import android.app.ActivityManager;
import android.content.Context;
import android.os.Debug;
import android.system.Os;
import android.system.OsConstants;

import java.util.Locale;

/**
 * Isolated ASR Inference Telemetry (Avg & Peak) vs. System-Wide Load Sampler.
 *
 * - ASR CPU Load: 1-ns precision via JNI clock_gettime(CLOCK_PROCESS_CPUTIME_ID) +
 *   clock_gettime(CLOCK_MONOTONIC), normalized to 0..100% across all N logical cores.
 * - ASR Memory: Pure ASR Engine + Model footprint (max(0, currentMemMb - uiShellMb)),
 *   recording empty App/UI shell baseline before loading any .mnn weights and updating cleanly on unload.
 * - System RAM: ActivityManager.MemoryInfo (totalMem - availMem minus ASR memory).
 * - System CPU: /proc/stat delta -> cpufreq scaling_cur_freq/cpuinfo_max_freq -> explicit OS Isolated label
 *   (never faking 0.0% when SELinux restricts host-wide counters).
 */
public final class TelemetrySampler {

    public static final class MemoryBreakdown {
        public final double asrMb;
        public final double uiShellMb;
        public final double totalPssMb;
        public final double currentRssMb;

        public MemoryBreakdown(double asrMb, double uiShellMb, double totalPssMb, double currentRssMb) {
            this.asrMb = asrMb;
            this.uiShellMb = uiShellMb;
            this.totalPssMb = totalPssMb;
            this.currentRssMb = currentRssMb;
        }
    }

    public static final class SystemTelemetry {
        public final int logicalCores;
        public final int sysCpuMode;
        public final double sysCpuPct;
        public final double sysMemUsedGb;
        public final double sysMemTotalGb;
        public final MemoryBreakdown memory;

        public SystemTelemetry(
                int logicalCores,
                int sysCpuMode,
                double sysCpuPct,
                double sysMemUsedGb,
                double sysMemTotalGb,
                MemoryBreakdown memory) {
            this.logicalCores = logicalCores;
            this.sysCpuMode = sysCpuMode;
            this.sysCpuPct = sysCpuPct;
            this.sysMemUsedGb = sysMemUsedGb;
            this.sysMemTotalGb = sysMemTotalGb;
            this.memory = memory;
        }
    }

    private final int numCores;
    private final long[] procStatTicks = new long[]{0L, 0L};
    private final double[] rawSysCpuOut = new double[]{-1.0};

    private double uiShellPssMb = 0.0;
    private double uiShellRssMb = 0.0;

    private long prevMonotonicNs = 0L;
    private long prevProcCpuNs = 0L;
    private int lastSysCpuMode = VoxNexusAsrBridge.SYS_CPU_ISOLATED;
    private double lastSysCpuPct = -1.0;

    public TelemetrySampler() {
        int cores = 0;
        try {
            long conf = Os.sysconf(OsConstants._SC_NPROCESSORS_CONF);
            if (conf > 0) cores = (int) conf;
        } catch (Throwable ignored) {
        }
        if (cores <= 0) {
            try {
                cores = VoxNexusAsrBridge.nativeGetLogicalCores();
            } catch (Throwable ignored) {
            }
        }
        if (cores <= 0) {
            cores = Runtime.getRuntime().availableProcessors();
        }
        this.numCores = Math.max(1, cores);

        try {
            this.prevMonotonicNs = VoxNexusAsrBridge.nativeMonotonicNs();
            this.prevProcCpuNs = VoxNexusAsrBridge.nativeProcessCpuTimeNs();
            this.lastSysCpuMode = VoxNexusAsrBridge.nativeSampleSystemCpu(procStatTicks, rawSysCpuOut);
            if (this.lastSysCpuMode == VoxNexusAsrBridge.SYS_CPU_CPUFREQ) {
                this.lastSysCpuPct = rawSysCpuOut[0];
            }
        } catch (Throwable ignored) {
        }
    }

    public int getNumCores() {
        return numCores;
    }

    public static double readProcessPssMb() {
        try {
            long pssKb = Debug.getPss();
            if (pssKb > 0) {
                return pssKb / 1024.0;
            }
        } catch (Throwable ignored) {
        }
        try {
            Debug.MemoryInfo mi = new Debug.MemoryInfo();
            Debug.getMemoryInfo(mi);
            int totalKb = mi.getTotalPss();
            if (totalKb > 0) {
                return totalKb / 1024.0;
            }
        } catch (Throwable ignored) {
        }
        try {
            return VoxNexusAsrBridge.nativeReadProcessRssMb();
        } catch (Throwable ignored) {
            return 0.0;
        }
    }

    private boolean baselineCapturedAfterUiSettle = false;

    public synchronized void captureSettledUiBaseline(boolean isEngineLoaded) {
        if (isEngineLoaded) return;
        double pss = readProcessPssMb();
        double rss = VoxNexusAsrBridge.nativeReadProcessRssMb();
        if (pss > 0.0) {
            uiShellPssMb = pss;
        }
        if (rss > 0.0) {
            uiShellRssMb = rss;
        }
        baselineCapturedAfterUiSettle = true;
    }

    public synchronized void recordUiBaselineIfUnloaded(boolean isEngineLoaded) {
        if (isEngineLoaded) return;
        double pss = readProcessPssMb();
        double rss = VoxNexusAsrBridge.nativeReadProcessRssMb();
        if (!baselineCapturedAfterUiSettle) {
            if (pss > 0.0) uiShellPssMb = pss;
            if (rss > 0.0) uiShellRssMb = rss;
            return;
        }
        if (pss > 0.0) {
            uiShellPssMb = (uiShellPssMb <= 0.0) ? pss : Math.min(uiShellPssMb, pss);
        }
        if (rss > 0.0) {
            uiShellRssMb = (uiShellRssMb <= 0.0) ? rss : Math.min(uiShellRssMb, rss);
        }
    }

    public synchronized void refreshBaselineOnUnload() {
        double pss = readProcessPssMb();
        double rss = VoxNexusAsrBridge.nativeReadProcessRssMb();
        if (pss > 0.0) {
            uiShellPssMb = (baselineCapturedAfterUiSettle && uiShellPssMb > 0.0)
                    ? Math.min(uiShellPssMb, pss) : pss;
        }
        if (rss > 0.0) {
            uiShellRssMb = (baselineCapturedAfterUiSettle && uiShellRssMb > 0.0)
                    ? Math.min(uiShellRssMb, rss) : rss;
        }
        baselineCapturedAfterUiSettle = true;
    }

    public synchronized MemoryBreakdown currentMemoryBreakdown(boolean isEngineLoaded) {
        double totalPss = readProcessPssMb();
        double curRss = VoxNexusAsrBridge.nativeReadProcessRssMb();
        if (!isEngineLoaded) {
            if (!baselineCapturedAfterUiSettle) {
                if (totalPss > 0.0) uiShellPssMb = totalPss;
                if (curRss > 0.0) uiShellRssMb = curRss;
            } else {
                if (totalPss > 0.0) {
                    uiShellPssMb = (uiShellPssMb <= 0.0) ? totalPss : Math.min(uiShellPssMb, totalPss);
                }
                if (curRss > 0.0) {
                    uiShellRssMb = (uiShellRssMb <= 0.0) ? curRss : Math.min(uiShellRssMb, curRss);
                }
            }
            double shell = (uiShellPssMb > 0.0) ? uiShellPssMb : totalPss;
            return new MemoryBreakdown(0.0, shell, totalPss, curRss);
        }

        double shell = (uiShellPssMb > 0.0) ? Math.min(uiShellPssMb, totalPss) : 0.0;
        double pssDelta = Math.max(0.0, totalPss - shell);
        double rssDelta = (uiShellRssMb > 0.0 && curRss > uiShellRssMb) ? (curRss - uiShellRssMb) : 0.0;
        double asrMb = (pssDelta >= 1.0) ? pssDelta : Math.max(pssDelta, rssDelta);
        return new MemoryBreakdown(asrMb, shell, totalPss, curRss);
    }

    public synchronized SystemTelemetry pollSystemTelemetry(Context ctx, boolean isEngineLoaded) {
        long nowW = VoxNexusAsrBridge.nativeMonotonicNs();
        long nowP = VoxNexusAsrBridge.nativeProcessCpuTimeNs();
        double procAllPct = 0.0;
        if (prevMonotonicNs > 0L && nowW > prevMonotonicNs) {
            double dtW = (double) (nowW - prevMonotonicNs);
            double dtP = (double) Math.max(0L, nowP - prevProcCpuNs);
            procAllPct = Math.max(0.0, Math.min(100.0, (dtP / (dtW * (double) numCores)) * 100.0));
        }
        prevMonotonicNs = nowW;
        prevProcCpuNs = nowP;

        rawSysCpuOut[0] = -1.0;
        int mode = VoxNexusAsrBridge.nativeSampleSystemCpu(procStatTicks, rawSysCpuOut);
        lastSysCpuMode = mode;
        if (mode == VoxNexusAsrBridge.SYS_CPU_PROC_STAT) {
            if (rawSysCpuOut[0] >= 0.0) {
                lastSysCpuPct = Math.max(0.0, rawSysCpuOut[0] - procAllPct);
            }
        } else if (mode == VoxNexusAsrBridge.SYS_CPU_CPUFREQ) {
            lastSysCpuPct = rawSysCpuOut[0];
        } else {
            lastSysCpuPct = -1.0;
        }

        MemoryBreakdown mem = currentMemoryBreakdown(isEngineLoaded);

        double sysUsedGb = 0.0;
        double sysTotalGb = 0.0;
        if (ctx != null) {
            try {
                ActivityManager am = (ActivityManager) ctx.getSystemService(Context.ACTIVITY_SERVICE);
                if (am != null) {
                    ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
                    am.getMemoryInfo(mi);
                    if (mi.totalMem > 0L) {
                        sysTotalGb = mi.totalMem / (1024.0 * 1024.0 * 1024.0);
                        double rawUsedGb = Math.max(0.0, (mi.totalMem - mi.availMem) / (1024.0 * 1024.0 * 1024.0));
                        sysUsedGb = Math.max(0.0, rawUsedGb - (mem.asrMb / 1024.0));
                    }
                }
            } catch (Throwable ignored) {
            }
        }

        return new SystemTelemetry(numCores, lastSysCpuMode, lastSysCpuPct, sysUsedGb, sysTotalGb, mem);
    }

    public static String formatSystemCpuDetail(int mode, double pct, int cores) {
        int safeCores = Math.max(1, cores);
        if (mode == VoxNexusAsrBridge.SYS_CPU_PROC_STAT && pct >= 0.0) {
            return String.format(Locale.US, "Sys Other %.1f%% · %d-Core", pct, safeCores);
        }
        if (mode == VoxNexusAsrBridge.SYS_CPU_CPUFREQ && pct >= 0.0) {
            return String.format(Locale.US, "CPU Freq %.1f%% · %d-Core", pct, safeCores);
        }
        return String.format(Locale.US, "%d-Core CPU (OS Isolated)", safeCores);
    }

    public static String formatSystemMemDetail(double sysUsedGb, double sysTotalGb, double uiShellMb) {
        double pct = (sysTotalGb > 0.0) ? (sysUsedGb * 100.0 / sysTotalGb) : 0.0;
        return String.format(Locale.US, "Sys %.1f/%.0f GB (%.0f%%) · UI %.0fM",
                sysUsedGb, sysTotalGb, pct, uiShellMb);
    }
}
