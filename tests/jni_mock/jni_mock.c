/*
 * Mock JNIEnv implementation for the JNI bridge smoke test.
 *
 * jstring values are plain C strings cast to jstring. Every line the
 * bridge forwards to the LogSink callback is appended to an in-memory
 * buffer (retrievable via mock_jni_log_buffer()) and echoed to stdout
 * with a "LOG|" prefix so test output shows what the app UI would see.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jni.h"

static char *g_log_buffer = NULL;
static size_t g_log_len = 0;
static size_t g_log_cap = 0;

static void log_append(const char *line)
{
	size_t need = g_log_len + strlen(line) + 1;

	if (need > g_log_cap) {
		size_t new_cap = g_log_cap ? g_log_cap : 16384;
		char *grown;
		while (new_cap < need) {
			new_cap *= 2;
		}
		grown = (char *)realloc(g_log_buffer, new_cap);
		if (grown == NULL) {
			return;
		}
		g_log_buffer = grown;
		g_log_cap = new_cap;
	}
	memcpy(g_log_buffer + g_log_len, line, strlen(line) + 1);
	g_log_len += strlen(line);
}

static const char *mock_get_string_utf_chars(JNIEnv *env, jstring str,
	jboolean *is_copy)
{
	(void)env;
	(void)is_copy;
	return (const char *)str;
}

static void mock_release_string_utf_chars(JNIEnv *env, jstring str,
	const char *chars)
{
	(void)env;
	(void)str;
	(void)chars;
}

static jstring mock_new_string_utf(JNIEnv *env, const char *chars)
{
	(void)env;
	return (jstring)strdup(chars);
}

static jclass mock_get_object_class(JNIEnv *env, jobject obj)
{
	(void)env;
	return (jclass)obj;
}

static jmethodID mock_get_method_id(JNIEnv *env, jclass clazz,
	const char *name, const char *sig)
{
	(void)env;
	(void)clazz;
	(void)name;
	(void)sig;
	return (jmethodID)(uintptr_t)1;
}

static void mock_call_void_method(JNIEnv *env, jobject obj, jmethodID method, ...)
{
	va_list ap;
	jstring line;

	(void)env;
	(void)obj;
	(void)method;
	va_start(ap, method);
	line = va_arg(ap, jstring);
	va_end(ap);

	if (line != NULL) {
		printf("LOG|%s\n", (const char *)line);
		fflush(stdout);
		log_append((const char *)line);
		log_append("\n");
	}
}

static jobject mock_new_global_ref(JNIEnv *env, jobject obj)
{
	(void)env;
	return obj;
}

static void mock_delete_global_ref(JNIEnv *env, jobject obj)
{
	(void)env;
	(void)obj;
}

static void mock_delete_local_ref(JNIEnv *env, jobject obj)
{
	(void)env;
	(void)obj;
}

static jboolean mock_exception_check(JNIEnv *env)
{
	(void)env;
	return 0;
}

static void mock_exception_clear(JNIEnv *env)
{
	(void)env;
}

static struct JNINativeInterface g_mock_table = {
	.reserved1 = NULL, .reserved2 = NULL, .reserved3 = NULL,
	.reserved4 = NULL, .reserved5 = NULL, .reserved6 = NULL,
	.reserved7 = NULL, .reserved8 = NULL, .reserved9 = NULL,
	.reserved10 = NULL, .reserved11 = NULL, .reserved12 = NULL,
	.GetStringUTFChars = mock_get_string_utf_chars,
	.ReleaseStringUTFChars = mock_release_string_utf_chars,
	.NewStringUTF = mock_new_string_utf,
	.GetObjectClass = mock_get_object_class,
	.GetMethodID = mock_get_method_id,
	.CallVoidMethod = mock_call_void_method,
	.NewGlobalRef = mock_new_global_ref,
	.DeleteGlobalRef = mock_delete_global_ref,
	.DeleteLocalRef = mock_delete_local_ref,
	.ExceptionCheck = mock_exception_check,
	.ExceptionClear = mock_exception_clear,
};

/* The mock JNIEnv value (a pointer to the function table). Store it
 * in a variable and pass its address to the bridge entry points. */
JNIEnv mock_jni_env(void)
{
	return &g_mock_table;
}

/* All lines forwarded so far, separated by '\n' (empty string if none). */
const char *mock_jni_log_buffer(void)
{
	return g_log_buffer ? g_log_buffer : "";
}

void mock_jni_clear_log(void)
{
	g_log_len = 0;
	if (g_log_buffer != NULL) {
		g_log_buffer[0] = '\0';
	}
}
