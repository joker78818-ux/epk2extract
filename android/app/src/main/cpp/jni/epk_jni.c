/*
 * JNI bridge between the Kotlin UI and the epk2extract engine.
 *
 * Design notes:
 *  - Extraction runs in a forked child process. The C engine calls
 *    exit() on many error paths (err_exit) and processes untrusted
 *    firmware files, so isolating it means a crash or exit can never
 *    take the Android app process down, and cancellation is simply
 *    SIGKILL to the child.
 *  - The child's stdout/stderr are redirected to a pipe; the parent
 *    forwards complete lines to the Kotlin LogSink callback as they
 *    arrive, giving the UI a live extraction console.
 *  - The global config_opts must be filled (not a local copy):
 *    util_crypto.c/mediatek_pkg.c read it directly for key-file
 *    lookup, exactly as the desktop main() arranges.
 *
 * Return codes: 0 = success, 1 = extraction failed (unsupported or
 * corrupt input), -2 = cancelled by user, -3 = child died by signal,
 * -4 = internal error (fork/pipe failure).
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <jni.h>

#include "config.h"
#include "main.h"

#define FLAG_SIG_CHECK (1 << 0)
#define FLAG_SIG_ONLY (1 << 1)
#define FLAG_NO_UNSQUASH (1 << 2)

#define RESULT_OK 0
#define RESULT_FAILED 1
#define RESULT_CANCELLED (-2)
#define RESULT_CRASHED (-3)
#define RESULT_INTERNAL (-4)

static JavaVM *g_vm = NULL;
static volatile pid_t g_child_pid = 0;
static volatile int g_cancelled = 0;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
	(void)reserved;
	g_vm = vm;
	return JNI_VERSION_1_6;
}

/* ------------------------------------------------------------------ */
/* Log line sanitising                                                 */
/* ------------------------------------------------------------------ */

/* Produces a NUL-terminated modified-UTF-8-safe copy of buf[0..len):
 * ANSI escape sequences are dropped, control bytes become spaces,
 * valid 2/3-byte UTF-8 sequences pass through (they are also valid
 * modified UTF-8), everything else becomes '?'. */
static char *sanitize_line(const char *buf, size_t len, size_t *out_len)
{
	char *out = (char *)malloc(len + 1);
	size_t i = 0, o = 0;

	if (out == NULL) {
		*out_len = 0;
		return NULL;
	}
	while (i < len) {
		unsigned char c = (unsigned char)buf[i];

		if (c == 0x1Bu) {
			/* Escape sequence: skip CSI ("ESC [ ... final") or
			 * a two-byte escape. */
			if (i + 1 < len && buf[i + 1] == '[') {
				i += 2;
				while (i < len) {
					unsigned char d = (unsigned char)buf[i++];
					if (d >= 0x40u && d <= 0x7Eu) {
						break;
					}
				}
			} else {
				i += (i + 1 < len) ? 2 : 1;
			}
			continue;
		}
		if (c == '\t') {
			out[o++] = '\t';
			i++;
			continue;
		}
		if (c < 0x20u) {
			out[o++] = ' ';
			i++;
			continue;
		}
		if (c < 0x80u) {
			out[o++] = (char)c;
			i++;
			continue;
		}
		/* Multibyte UTF-8: accept 2- and 3-byte sequences only;
		 * 4-byte sequences are not valid modified UTF-8. */
		{
			int need = 0;
			int valid = 1;
			int k;
			if (c >= 0xC2u && c <= 0xDFu) {
				need = 1;
			} else if (c >= 0xE0u && c <= 0xEFu) {
				need = 2;
			} else {
				valid = 0;
			}
			if (valid && i + (size_t)need >= len) {
				valid = 0;
			}
			for (k = 1; valid && k <= need; ++k) {
				unsigned char d = (unsigned char)buf[i + (size_t)k];
				if (d < 0x80u || d > 0xBFu) {
					valid = 0;
				}
			}
			if (valid) {
				int k2;
				for (k2 = 0; k2 <= need; ++k2) {
					out[o++] = buf[i + (size_t)k2];
				}
				i += (size_t)need + 1;
			} else {
				out[o++] = '?';
				i++;
			}
		}
	}
	out[o] = '\0';
	*out_len = o;
	return out;
}

static void emit_line(JNIEnv *env, jobject callback, jmethodID on_log,
	const char *buf, size_t len)
{
	size_t out_len = 0;
	char *clean;
	jstring line;

	if (len == 0) {
		return;
	}
	clean = sanitize_line(buf, len, &out_len);
	if (clean == NULL) {
		return;
	}
	line = (*env)->NewStringUTF(env, clean);
	free(clean);
	if (line == NULL) {
		if ((*env)->ExceptionCheck(env)) {
			(*env)->ExceptionClear(env);
		}
		return;
	}
	(*env)->CallVoidMethod(env, callback, on_log, line);
	(*env)->DeleteLocalRef(env, line);
	if ((*env)->ExceptionCheck(env)) {
		(*env)->ExceptionClear(env);
	}
}

/* ------------------------------------------------------------------ */
/* JNI entry points                                                    */
/* ------------------------------------------------------------------ */

JNIEXPORT void JNICALL
Java_org_openlgtv_epk2extract_NativeBridge_cancelExtraction(
	JNIEnv *env, jobject thiz)
{
	(void)env;
	(void)thiz;
	if (g_child_pid > 0) {
		g_cancelled = 1;
		kill(g_child_pid, SIGKILL);
	}
}

JNIEXPORT jint JNICALL
Java_org_openlgtv_epk2extract_NativeBridge_runExtraction(
	JNIEnv *env, jobject thiz, jstring input_j, jstring dest_j,
	jstring keys_j, jint flags, jobject callback)
{
	const char *input_path;
	const char *dest_dir;
	const char *keys_dir;
	jclass callback_class;
	jmethodID on_log;
	jobject callback_ref;
	int pipefd[2];
	pid_t pid;
	int status = 0;
	int reaped = 0;
	int eof = 0;
	int result;
	char *acc = NULL;
	size_t acc_len = 0, acc_cap = 0;
	struct timespec last_data_ts;

	(void)thiz;
	(void)g_vm;

	input_path = (*env)->GetStringUTFChars(env, input_j, NULL);
	dest_dir = (*env)->GetStringUTFChars(env, dest_j, NULL);
	keys_dir = (*env)->GetStringUTFChars(env, keys_j, NULL);
	if (input_path == NULL || dest_dir == NULL || keys_dir == NULL ||
		callback == NULL) {
		goto fail_internal;
	}

	callback_class = (*env)->GetObjectClass(env, callback);
	if (callback_class == NULL) {
		goto fail_internal;
	}
	on_log = (*env)->GetMethodID(env, callback_class, "onLog",
		"(Ljava/lang/String;)V");
	(*env)->DeleteLocalRef(env, callback_class);
	if (on_log == NULL) {
		if ((*env)->ExceptionCheck(env)) {
			(*env)->ExceptionClear(env);
		}
		goto fail_internal;
	}
	callback_ref = (*env)->NewGlobalRef(env, callback);
	if (callback_ref == NULL) {
		goto fail_internal;
	}

	if (pipe2(pipefd, O_CLOEXEC) != 0) {
		(*env)->DeleteGlobalRef(env, callback_ref);
		goto fail_internal;
	}

	fflush(stdout);
	fflush(stderr);

	g_cancelled = 0;
	pid = fork();
	if (pid < 0) {
		close(pipefd[0]);
		close(pipefd[1]);
		(*env)->DeleteGlobalRef(env, callback_ref);
		goto fail_internal;
	}

	if (pid == 0) {
		/* ---- child: run the extraction engine ---- */
		char *input_copy = strdup(input_path);

		close(pipefd[0]);
		dup2(pipefd[1], STDOUT_FILENO);
		dup2(pipefd[1], STDERR_FILENO);
		if (pipefd[1] > STDERR_FILENO) {
			close(pipefd[1]);
		}
		setvbuf(stdout, NULL, _IONBF, 0);
		setvbuf(stderr, NULL, _IONBF, 0);
		signal(SIGPIPE, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);

		/* Fill the GLOBAL config_opts (see file header) and pass
		 * its address, mirroring the desktop main(). */
		config_opts.config_dir = strdup(keys_dir);
		config_opts.dest_dir = strdup(dest_dir);
		config_opts.enableSignatureChecking =
			(flags & FLAG_SIG_CHECK) ? 1 : 0;
		config_opts.signatureOnly = (flags & FLAG_SIG_ONLY) ? true : false;
		if (flags & FLAG_SIG_ONLY) {
			config_opts.enableSignatureChecking = 1;
		}
		config_opts.noAutoUnsquashfs =
			(flags & FLAG_NO_UNSQUASH) ? true : false;

		if (input_copy != NULL && config_opts.config_dir != NULL &&
			config_opts.dest_dir != NULL) {
			int rc = handle_file(input_copy, &config_opts);
			fflush(NULL);
			_exit(rc == 0 ? 0 : 1);
		}
		_exit(1);
	}

	/* ---- parent: stream child output to the callback ---- */
	close(pipefd[1]);
	g_child_pid = pid;
	clock_gettime(CLOCK_MONOTONIC, &last_data_ts);

	while (1) {
		struct pollfd pfd;
		int pr;

		if (!reaped) {
			pid_t r = waitpid(pid, &status, WNOHANG);
			if (r == pid) {
				reaped = 1;
			}
		}
		if (eof && reaped) {
			break;
		}

		pfd.fd = pipefd[0];
		pfd.events = POLLIN;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 100);

		if (pr > 0 && (pfd.revents & POLLIN)) {
			char chunk[8192];
			ssize_t n = read(pipefd[0], chunk, sizeof(chunk));
			if (n > 0) {
				size_t off = 0;
				if (acc_len + (size_t)n > acc_cap) {
					size_t new_cap = acc_cap ? acc_cap : 16384;
					char *grown;
					while (new_cap < acc_len + (size_t)n) {
						new_cap *= 2;
					}
					grown = (char *)realloc(acc, new_cap);
					if (grown == NULL) {
						break;
					}
					acc = grown;
					acc_cap = new_cap;
				}
				memcpy(acc + acc_len, chunk, (size_t)n);
				acc_len += (size_t)n;
				clock_gettime(CLOCK_MONOTONIC, &last_data_ts);

				/* Emit every complete line (\n or \r ended). */
				while (off < acc_len) {
					size_t i = off;
					while (i < acc_len && acc[i] != '\n' && acc[i] != '\r') {
						i++;
					}
					if (i >= acc_len) {
						break;
					}
					emit_line(env, callback_ref, on_log,
						acc + off, i - off);
					off = i + 1;
				}
				if (off > 0) {
					memmove(acc, acc + off, acc_len - off);
					acc_len -= off;
				}
				/* Flush very long lines in chunks so the UI
				 * buffer stays bounded. */
				if (acc_len >= 65536) {
					emit_line(env, callback_ref, on_log, acc, acc_len);
					acc_len = 0;
				}
			} else if (n == 0) {
				eof = 1;
				close(pipefd[0]);
			} else if (errno != EINTR) {
				eof = 1;
				close(pipefd[0]);
			}
		} else if (pr == 0) {
			/* No data for 100 ms: if the child is gone and the
			 * pipe stays open (a grandchild inherited stdout),
			 * stop waiting after a short grace period. */
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			if (reaped && !eof) {
				long idle_ms = (long)(now.tv_sec - last_data_ts.tv_sec) * 1000L +
					(long)(now.tv_nsec - last_data_ts.tv_nsec) / 1000000L;
				if (idle_ms > 300) {
					eof = 1;
					close(pipefd[0]);
				}
			}
		} else if (errno != EINTR) {
			break;
		}
	}

	if (!reaped) {
		if (waitpid(pid, &status, 0) < 0) {
			status = 0;
		}
	}
	g_child_pid = 0;

	/* Flush any partial final line. */
	if (acc_len > 0) {
		emit_line(env, callback_ref, on_log, acc, acc_len);
	}
	free(acc);
	(*env)->DeleteGlobalRef(env, callback_ref);

	if (g_cancelled) {
		result = RESULT_CANCELLED;
	} else if (WIFEXITED(status)) {
		result = (WEXITSTATUS(status) == 0) ? RESULT_OK : RESULT_FAILED;
	} else if (WIFSIGNALED(status)) {
		result = RESULT_CRASHED;
	} else {
		result = RESULT_FAILED;
	}

	(*env)->ReleaseStringUTFChars(env, input_j, input_path);
	(*env)->ReleaseStringUTFChars(env, dest_j, dest_dir);
	(*env)->ReleaseStringUTFChars(env, keys_j, keys_dir);
	return result;

fail_internal:
	if (input_path != NULL) {
		(*env)->ReleaseStringUTFChars(env, input_j, input_path);
	}
	if (dest_dir != NULL) {
		(*env)->ReleaseStringUTFChars(env, dest_j, dest_dir);
	}
	if (keys_dir != NULL) {
		(*env)->ReleaseStringUTFChars(env, keys_j, keys_dir);
	}
	return RESULT_INTERNAL;
}
