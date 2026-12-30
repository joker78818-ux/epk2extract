package org.openlgtv.epk2extract

/**
 * JNI bridge to the epk2extract native engine (libepk2extract.so).
 *
 * The native side runs every extraction in a forked child process and
 * streams the engine's stdout/stderr back line-by-line through
 * [LogSink.onLog], so:
 *  - engine `exit()` calls and crashes can never kill the app process;
 *  - cancellation is a plain SIGKILL to the child ([cancelExtraction]);
 *  - [runExtraction] may block for a long time and must be called from
 *    a background thread (Dispatchers.IO).
 *
 * The JNI method names are derived from this class, and referenced by
 * name from native code; see proguard-rules.pro for the R8 keeps.
 */
object NativeBridge {

    init {
        System.loadLibrary("epk2extract")
    }

    /** Receives extraction log lines as the engine produces them. */
    interface LogSink {
        fun onLog(line: String)
    }

    // Option flags (mirror FLAG_* in jni/epk_jni.c).
    const val FLAG_SIG_CHECK = 1
    const val FLAG_SIG_ONLY = 2
    const val FLAG_NO_UNSQUASH = 4

    // Result codes (mirror RESULT_* in jni/epk_jni.c).
    const val RESULT_OK = 0
    const val RESULT_FAILED = 1
    const val RESULT_CANCELLED = -2
    const val RESULT_CRASHED = -3
    const val RESULT_INTERNAL = -4

    /**
     * Extracts [inputPath] into [destDir] using keys from [keysDir].
     * Blocks until the extraction child finishes. [flags] is a bitmask
     * of FLAG_* values. Returns one of the RESULT_* codes.
     */
    external fun runExtraction(
        inputPath: String,
        destDir: String,
        keysDir: String,
        flags: Int,
        callback: LogSink
    ): Int

    /** Kills the running extraction child, if any. Thread-safe. */
    external fun cancelExtraction()
}
