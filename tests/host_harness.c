/*
 * Host harness driving handle_file() exactly the way the Android JNI
 * bridge does: config_opts is filled from arguments, then the shared
 * extraction entry point runs. Used by tests/integration_test.py.
 *
 * Usage: host_harness <input> <dest_dir> <keys_dir> <flags>
 *   flags is a string that may contain:
 *     s  enable signature checking
 *     S  signature only (implies s)
 *     n  do not auto-unsquashfs
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "main.h"

int main(int argc, char *argv[])
{
	/* NOTE: fill the global config_opts (declared in config.h), not a
	 * local copy. Parts of the engine (setKeyFile_LG/find_AES_key in
	 * util_crypto.c, mediatek_pkg.c) read the global directly; on the
	 * desktop main() passes &config_opts so the two coincide. The
	 * Android JNI bridge must do the same. */
	config_opts_t *opts = &config_opts;
	const char *flags;
	char *input_copy;

	if (argc != 5) {
		fprintf(stderr, "usage: %s <input> <dest_dir> <keys_dir> <flags>\n", argv[0]);
		return 2;
	}

	memset(opts, 0, sizeof(*opts));
	opts->config_dir = strdup(argv[3]);
	opts->dest_dir = argv[2];
	opts->enableSignatureChecking = 0;
	opts->noAutoUnsquashfs = false;
	opts->signatureOnly = false;

	flags = argv[4];
	if (strchr(flags, 's') != NULL) {
		opts->enableSignatureChecking = 1;
	}
	if (strchr(flags, 'S') != NULL) {
		opts->enableSignatureChecking = 1;
		opts->signatureOnly = true;
	}
	if (strchr(flags, 'n') != NULL) {
		opts->noAutoUnsquashfs = true;
	}

	if (opts->config_dir == NULL) {
		return 2;
	}
	/* handle_file() mutates dest_dir (appending the firmware version
	 * directory for EPK extraction), so hand it a writable copy. */
	opts->dest_dir = strdup(argv[2]);
	if (opts->dest_dir == NULL) {
		return 2;
	}
	input_copy = strdup(argv[1]);
	if (input_copy == NULL) {
		return 2;
	}

	{
		int rc = handle_file(input_copy, opts);
		free(opts->dest_dir);
		free(input_copy);
		return rc;
	}
}
