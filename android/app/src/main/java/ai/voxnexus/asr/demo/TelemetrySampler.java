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

import android.os.Debug;
import android.os.SystemClock;
import android.system.Os;
import android.system.OsConstants;

import java.io.BufferedReader;
import java.io.FileReader;

/**
 * Samples process memory (PSS MB via Debug.getPss()) and process CPU utilization (%)
 * computed from /proc/self/stat (utime + stime delta / (wallClockDelta * clkTck * numCores)).
 */
public final class TelemetrySampler {
    private final long clkTck;
    private final int numCores;

    private long lastStatTicks = -1L;
    private long lastWallMs = -1L;
    private double lastCpuPct = 0.0;

    private long winStartTicks = -1L;
    private long winStartWallMs = -1L;

    public TelemetrySampler() {
        long tck = 100L;
        try {
            long v = Os.sysconf(OsConstants._SC_CLK_TCK);
            if (v > 0) tck = v;
        } catch (Throwable ignored) {
        }
        this.clkTck = tck;
        this.numCores = Math.max(1, Runtime.getRuntime().availableProcessors());
        sampleRollingCpuPercent();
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
            return mi.getTotalPss() / 1024.0;
        } catch (Throwable ignored) {
            return 0.0;
        }
    }

    public static long readSelfCpuTicks() {
        try (BufferedReader br = new BufferedReader(new FileReader("/proc/self/stat"), 512)) {
            String line = br.readLine();
            if (line == null) return -1L;
            int rparen = line.lastIndexOf(')');
            if (rparen < 0 || rparen + 2 >= line.length()) return -1L;
            String[] fields = line.substring(rparen + 2).trim().split("\\s+");
            // After "(comm) ", field[0] is state (field 3), utime is field 14 -> index 11, stime is field 15 -> index 12
            if (fields.length <= 12) return -1L;
            long utime = Long.parseLong(fields[11]);
            long stime = Long.parseLong(fields[12]);
            return utime + stime;
        } catch (Throwable ignored) {
            return -1L;
        }
    }

    public synchronized double sampleRollingCpuPercent() {
        long nowWall = SystemClock.elapsedRealtime();
        long nowTicks = readSelfCpuTicks();
        if (nowTicks < 0) {
            return lastCpuPct;
        }
        if (lastStatTicks >= 0 && lastWallMs >= 0 && nowWall > lastWallMs + 40L) {
            double dtSec = (nowWall - lastWallMs) / 1000.0;
            double cpuSec = (double) Math.max(0L, nowTicks - lastStatTicks) / (double) clkTck;
            double pct = (cpuSec / (dtSec * (double) numCores)) * 100.0;
            lastCpuPct = Math.max(0.0, Math.min(100.0, pct));
        }
        lastStatTicks = nowTicks;
        lastWallMs = nowWall;
        return lastCpuPct;
    }

    public synchronized void beginInferenceWindow() {
        winStartWallMs = SystemClock.elapsedRealtime();
        winStartTicks = readSelfCpuTicks();
    }

    public synchronized double endInferenceWindowCpuPercent() {
        long endWall = SystemClock.elapsedRealtime();
        long endTicks = readSelfCpuTicks();
        if (winStartTicks < 0 || endTicks < 0 || endWall <= winStartWallMs) {
            return sampleRollingCpuPercent();
        }
        double dtSec = Math.max(0.005, (endWall - winStartWallMs) / 1000.0);
        double cpuSec = (double) Math.max(0L, endTicks - winStartTicks) / (double) clkTck;
        double pct = (cpuSec / (dtSec * (double) numCores)) * 100.0;
        lastCpuPct = Math.max(0.0, Math.min(100.0, pct));
        lastStatTicks = endTicks;
        lastWallMs = endWall;
        return lastCpuPct;
    }
}
