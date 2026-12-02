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

    public static native void nativeDestroyEngine(long handle);

    public static native void nativeStartStream(long handle);

    /**
     * Feeds a 16kHz PCM16 chunk into Silero VAD + SherpaMnnOnlineRecognizer.
     * outMetrics (length >= 6):
     *   [0] rtf
     *   [1] firstTokenLatencyMs (-1 if no token yet)
     *   [2] totalComputeMs
     *   [3] totalAudioMs
     *   [4] vadSpeechDetected (1.0 or 0.0)
     *   [5] endpointCount
     */
    public static native String nativeAcceptStreamChunk(
            long handle, short[] pcm16, int length, double[] outMetrics);

    public static native String nativeFinishStream(long handle, double[] outMetrics);

    /**
     * Runs Silero VAD segmentation + whole-segment offline transcription on a WAV file.
     * outMetrics (length >= 5):
     *   [0] offlineRtf
     *   [1] offlineLatencyMs
     *   [2] audioDurationMs
     *   [3] vadSegmentCount
     *   [4] speechDurationMs
     */
    public static native String nativeTranscribeWaveFileOffline(
            long handle, String wavPath, double[] outMetrics);
}
