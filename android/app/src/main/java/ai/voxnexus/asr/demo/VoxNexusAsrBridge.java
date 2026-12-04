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

public final class VoxNexusAsrBridge {
    public static final int SYS_CPU_ISOLATED = 0;
    public static final int SYS_CPU_PROC_STAT = 1;
    public static final int SYS_CPU_CPUFREQ = 2;

    static {
        try {
            System.loadLibrary("MNN");
        } catch (UnsatisfiedLinkError ignored) {
        }
        try {
            System.loadLibrary("sherpa-mnn-c-api");
        } catch (UnsatisfiedLinkError ignored) {
        }
        System.loadLibrary("voxnexus_asr_jni");
    }

    private VoxNexusAsrBridge() {}

    public static native long nativeCreateEngine(String modelDir, String vadModelPath, int numThreads);

    public static native double nativeGetLastLoadMs(long handle);

    public static native void nativeSetMemoryBaseline(long handle, double baseAsrMemMb, double baseRssMb);

    public static native void nativeDestroyEngine(long handle);

    public static native void nativeStartStream(long handle);

    public static native void nativeStartStreamMode(long handle, boolean realtimeMic);

    /**
     * Feeds a 16kHz PCM16 chunk into Silero VAD + SherpaMnnOnlineRecognizer.
     * outMetrics (length >= 6, or >= 11 for full isolated ASR telemetry):
     *   [0] rtf
     *   [1] firstTokenLatencyMs (-1 if no token yet)
     *   [2] totalComputeMs
     *   [3] totalAudioMs
     *   [4] vadSpeechDetected (1.0 or 0.0)
     *   [5] endpointCount
     *   [6] asrCpuCurrentPct (0..100% normalized by logical cores)
     *   [7] asrCpuAvgPct
     *   [8] asrCpuPeakPct
     *   [9] asrMemAvgMb
     *  [10] asrMemPeakMb
     */
    public static native String nativeAcceptStreamChunk(
            long handle, short[] pcm16, int length, double[] outMetrics);

    public static native String nativeFinishStream(long handle, double[] outMetrics);

    /**
     * Runs Silero VAD segmentation + whole-segment offline transcription on a WAV file.
     * outMetrics (length >= 5, or >= 9 for full isolated ASR telemetry):
     *   [0] offlineRtf
     *   [1] offlineLatencyMs
     *   [2] audioDurationMs
     *   [3] vadSegmentCount
     *   [4] speechDurationMs
     *   [5] asrCpuAvgPct
     *   [6] asrCpuPeakPct
     *   [7] asrMemAvgMb
     *   [8] asrMemPeakMb
     */
    public static native String nativeTranscribeWaveFileOffline(
            long handle, String wavPath, double[] outMetrics);

    /** 1-ns monotonic clock via clock_gettime(CLOCK_MONOTONIC). */
    public static native long nativeMonotonicNs();

    /** 1-ns process CPU time across all threads via clock_gettime(CLOCK_PROCESS_CPUTIME_ID). */
    public static native long nativeProcessCpuTimeNs();

    /** Configured logical CPU core count via sysconf(_SC_NPROCESSORS_CONF). */
    public static native int nativeGetLogicalCores();

    /** Fast (~3 us) process resident memory (VmRSS) in MiB via /proc/self/statm. */
    public static native double nativeReadProcessRssMb();

    /**
     * Probes system CPU utilization:
     *   - Returns SYS_CPU_PROC_STAT (1) if /proc/stat is readable (ioProcStatTicks[0..1] = busy/total,
     *     outPct[0] = total host CPU 0..100%, or -1.0 on initial seed tick).
     *   - Returns SYS_CPU_CPUFREQ (2) if /proc/stat is SELinux-restricted and cpufreq scaling_cur_freq
     *     vs cpuinfo_max_freq is readable across CPU cores (outPct[0] = frequency-weighted 0..100%).
     *   - Returns SYS_CPU_ISOLATED (0) if both are SELinux-restricted (outPct[0] = -1.0, never faked).
     */
    public static native int nativeSampleSystemCpu(long[] ioProcStatTicks, double[] outPct);
}
