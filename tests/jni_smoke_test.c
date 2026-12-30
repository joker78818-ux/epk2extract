/*
 * Host smoke test for the Android JNI bridge
 * (android/app/src/main/cpp/jni/epk_jni.c).
 *
 * Compiles the real bridge against a mock JNIEnv (tests/jni_mock/)
 * and runs it against the fixture files, verifying return codes,
 * extracted outputs, streamed log lines, and cancellation behaviour.
 * No Android SDK required.
 *
 * Usage: jni_smoke_test <fixtures_dir> <keys_dir>
 * Exit code 0 = all checks passed.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "jni.h"

/* Implemented by tests/jni_mock/jni_mock.c */
JNIEnv mock_jni_env(void);
const char *mock_jni_log_buffer(void);
void mock_jni_clear_log(void);

/* Implemented by android/app/src/main/cpp/jni/epk_jni.c */
jint Java_org_openlgtv_epk2extract_NativeBridge_runExtraction(
	JNIEnv *env, jobject thiz, jstring input, jstring dest,
	jstring keys, jint flags, jobject callback);
void Java_org_openlgtv_epk2extract_NativeBridge_cancelExtraction(
	JNIEnv *env, jobject thiz);

/* Flag bits must match jni/epk_jni.c */
#define FLAG_SIG_CHECK (1 << 0)
#define FLAG_SIG_ONLY (1 << 1)
#define FLAG_NO_UNSQUASH (1 << 2)

#define RESULT_OK 0
#define RESULT_FAILED 1
#define RESULT_CANCELLED (-2)

static int g_failures = 0;
static int g_checks = 0;

static void check(int condition, const char *what)
{
	g_checks++;
	if (condition) {
		printf("[ok  ] %s\n", what);
	} else {
		g_failures++;
		printf("[FAIL] %s\n", what);
	}
}

/* Recursively searches root for a regular file named basename.
 * Returns 1 and copies the full path into out on success. */
static int find_file(const char *root, const char *basename,
	char *out, size_t out_size)
{
	DIR *dir = opendir(root);
	struct dirent *entry;
	int found = 0;

	if (dir == NULL) {
		return 0;
	}
	while (!found && (entry = readdir(dir)) != NULL) {
		char path[4096];
		struct stat st;
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		snprintf(path, sizeof(path), "%s/%s", root, entry->d_name);
		if (stat(path, &st) != 0) {
			continue;
		}
		if (S_ISDIR(st.st_mode)) {
			found = find_file(path, basename, out, out_size);
		} else if (S_ISREG(st.st_mode) && strcmp(entry->d_name, basename) == 0) {
			snprintf(out, out_size, "%s", path);
			found = 1;
		}
	}
	closedir(dir);
	return found;
}

static unsigned char *read_whole_file(const char *path, size_t *out_len)
{
	FILE *f = fopen(path, "rb");
	unsigned char *buf;
	long size;

	if (f == NULL) {
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = (unsigned char *)malloc(size > 0 ? (size_t)size : 1);
	if (buf == NULL) {
		fclose(f);
		return NULL;
	}
	*out_len = (size > 0) ? fread(buf, 1, (size_t)size, f) : 0;
	fclose(f);
	return buf;
}

/* The expected inner payload of the gzip/EPK fixtures (must match
 * INNER_TEXT in tests/make_fixtures.py). */
static size_t build_expected_inner(unsigned char *buf, size_t cap)
{
	static const char line1[] = "epk2extract integration fixture payload\n";
	static const char line2_prefix[] =
		"second line with some compressible content: ";
	static const char pattern[] = "0123456789abcdef";
	size_t len = 0;
	int i;

	memcpy(buf + len, line1, sizeof(line1) - 1);
	len += sizeof(line1) - 1;
	memcpy(buf + len, line2_prefix, sizeof(line2_prefix) - 1);
	len += sizeof(line2_prefix) - 1;
	for (i = 0; i < 32; ++i) {
		memcpy(buf + len, pattern, sizeof(pattern) - 1);
		len += sizeof(pattern) - 1;
	}
	buf[len++] = '\n';
	(void)cap;
	return len;
}

static int collected_inner_matches(const char *root)
{
	char path[4096];
	unsigned char expected[1024];
	unsigned char *actual;
	size_t expected_len, actual_len;

	if (!find_file(root, "inner.txt", path, sizeof(path))) {
		return 0;
	}
	expected_len = build_expected_inner(expected, sizeof(expected));
	actual = read_whole_file(path, &actual_len);
	if (actual == NULL) {
		return 0;
	}
	{
		int ok = (actual_len == expected_len &&
			memcmp(actual, expected, actual_len) == 0);
		free(actual);
		return ok;
	}
}

static JNIEnv g_env;

static void *cancel_after_delay(void *arg)
{
	long delay_ms = (long)(uintptr_t)arg;
	usleep((useconds_t)delay_ms * 1000);
	Java_org_openlgtv_epk2extract_NativeBridge_cancelExtraction(&g_env, NULL);
	return NULL;
}

static int run_case(const char *fixtures, const char *keys,
	const char *test_name, const char *fixture_name, jint flags,
	const char *work_root, char *dest_out, size_t dest_out_size)
{
	char input[4096];
	char dest[4096];
	static int counter = 0;
	jobject callback = (jobject)(uintptr_t)0x1234;

	snprintf(input, sizeof(input), "%s/%s", fixtures, fixture_name);
	snprintf(dest, sizeof(dest), "%s/case-%03d-%s", work_root, counter++, test_name);
	if (mkdir(dest, 0755) != 0) {
		perror("mkdir dest");
		exit(2);
	}
	if (dest_out != NULL) {
		snprintf(dest_out, dest_out_size, "%s", dest);
	}
	mock_jni_clear_log();
	return Java_org_openlgtv_epk2extract_NativeBridge_runExtraction(
		&g_env, NULL, (jstring)input, (jstring)dest,
		(jstring)keys, flags, callback);
}

int main(int argc, char **argv)
{
	const char *fixtures;
	const char *keys;
	char work_root[] = "/tmp/epk-jni-smoke-XXXXXX";
	char dest[4096];
	char found_path[4096];
	int rc;
	pthread_t tid;

	if (argc != 3) {
		fprintf(stderr, "usage: %s <fixtures_dir> <keys_dir>\n", argv[0]);
		return 2;
	}
	fixtures = argv[1];
	keys = argv[2];

	if (mkdtemp(work_root) == NULL) {
		perror("mkdtemp");
		return 2;
	}
	printf("work dir: %s\n", work_root);
	g_env = mock_jni_env();

	/* gzip */
	rc = run_case(fixtures, keys, "gzip", "hello.txt.gz", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni gzip: RESULT_OK");
	check(collected_inner_matches(dest), "jni gzip: inner.txt content");

	/* EPK2 (AES-decrypt via bundled keys) */
	rc = run_case(fixtures, keys, "epk2", "test.epk2", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni EPK2: RESULT_OK");
	check(collected_inner_matches(dest), "jni EPK2: inner.txt content");
	check(strstr(mock_jni_log_buffer(), "[EPK2]") != NULL,
		"jni EPK2: log lines streamed to callback");

	/* EPK2 with signature checking on: bogus fixture signature must
	 * warn but not wedge the scan (regression: naive bignum made
	 * this take ~40 minutes) and extraction still succeeds. */
	rc = run_case(fixtures, keys, "epk2sig", "test.epk2", FLAG_SIG_CHECK,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni EPK2+sigcheck: completes with RESULT_OK");
	check(strstr(mock_jni_log_buffer(), "Trying RSA key") != NULL,
		"jni EPK2+sigcheck: key scan ran");

	/* EPK1 */
	rc = run_case(fixtures, keys, "epk1", "test.epk1", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni EPK1: RESULT_OK");
	check(find_file(dest, "TEST.pak", found_path, sizeof(found_path)),
		"jni EPK1: TEST.pak produced");

	/* SquashFS */
	rc = run_case(fixtures, keys, "squashfs", "test.squashfs", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni squashfs: RESULT_OK");
	check(find_file(dest, "hello.txt", found_path, sizeof(found_path)),
		"jni squashfs: hello.txt extracted");

	/* SquashFS with -n: must NOT auto-extract */
	rc = run_case(fixtures, keys, "squashfs-n", "test.squashfs", FLAG_NO_UNSQUASH,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni squashfs -n: RESULT_OK");
	check(!find_file(dest, "hello.txt", found_path, sizeof(found_path)),
		"jni squashfs -n: contents not extracted");

	/* SYM -> IDC */
	rc = run_case(fixtures, keys, "sym", "test.sym", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_OK, "jni SYM: RESULT_OK");
	check(find_file(dest, "test.sym.idc", found_path, sizeof(found_path)),
		"jni SYM: IDC produced");

	/* Empty and garbage inputs: graceful failure, no crash. */
	rc = run_case(fixtures, keys, "empty", "empty.bin", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_FAILED, "jni empty: RESULT_FAILED (no crash)");

	rc = run_case(fixtures, keys, "random", "random.bin", 0,
		work_root, dest, sizeof(dest));
	check(rc == RESULT_FAILED, "jni random: RESULT_FAILED (no crash)");

	/* Cancellation: fire cancel immediately; result must be either
	 * success (finished first) or RESULT_CANCELLED, never a hang. */
	if (pthread_create(&tid, NULL, cancel_after_delay, (void *)(uintptr_t)0) == 0) {
		rc = run_case(fixtures, keys, "cancel", "test.squashfs", 0,
			work_root, dest, sizeof(dest));
		pthread_join(tid, NULL);
		check(rc == RESULT_OK || rc == RESULT_CANCELLED,
			"jni cancel: clean RESULT_OK/RESULT_CANCELLED");
	} else {
		check(0, "jni cancel: pthread_create failed");
	}

	printf("%d checks, %d failures\n", g_checks, g_failures);
	if (g_failures == 0) {
		printf("JNI SMOKE OK (work dir kept at %s)\n", work_root);
		return 0;
	}
	printf("JNI SMOKE FAILED (work dir kept at %s)\n", work_root);
	return 1;
}
