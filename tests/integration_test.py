#!/usr/bin/env python3
"""End-to-end tests for the epk2extract engine via host_harness.

host_harness drives handle_file() exactly like the Android JNI bridge.
Fixtures come from tests/make_fixtures.py (run it first, or rely on the
committed fixtures in tests/fixtures/).

Usage: python3 tests/integration_test.py <build_dir>
"""

import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FIXTURES = ROOT / "tests" / "fixtures"

INNER_TEXT = (b"epk2extract integration fixture payload\n"
              b"second line with some compressible content: " +
              b"0123456789abcdef" * 32 + b"\n")

FAILURES = []


def check(cond, message):
    status = "ok  " if cond else "FAIL"
    print(f"[{status}] {message}")
    if not cond:
        FAILURES.append(message)


def run_harness(harness, fixture, workdir, keys_dir, flags=""):
    dest = workdir / "out"
    dest.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        [str(harness), str(fixture), str(dest), str(keys_dir), flags],
        capture_output=True, text=True, timeout=120)
    return proc, dest


def find_files(dest: Path, name: str):
    return [p for p in dest.rglob(name) if p.is_file()]


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    harness = Path(sys.argv[1]) / "host_harness"
    if not harness.exists():
        print(f"host_harness not found at {harness}; build tests/ first")
        return 2
    missing = [n for n in ("hello.txt.gz", "test.epk1", "test.epk2",
                           "test.sym", "random.bin", "empty.bin",
                           "truncated.gz") if not (FIXTURES / n).exists()]
    if missing:
        print(f"missing fixtures {missing}; run tests/make_fixtures.py")
        return 2

    tmp = Path(tempfile.mkdtemp(prefix="epk2test-"))
    keys_dir = tmp / "keys"
    shutil.copytree(ROOT / "keys", keys_dir)
    # The upstream keys/README.md is harmless; extractor only reads
    # *.pem and AES.key/MTK.key.
    empty_keys = tmp / "empty-keys"
    empty_keys.mkdir()

    try:
        # --- gzip -------------------------------------------------------
        proc, dest = run_harness(harness, FIXTURES / "hello.txt.gz",
                                 tmp / "gzip", keys_dir)
        check(proc.returncode == 0, f"gzip: exit code 0 (got {proc.returncode})")
        extracted = find_files(dest, "inner.txt")
        check(len(extracted) == 1 and extracted[0].read_bytes() == INNER_TEXT,
              "gzip: inner.txt content extracted correctly")

        # --- EPK1 -------------------------------------------------------
        proc, dest = run_harness(harness, FIXTURES / "test.epk1",
                                 tmp / "epk1", keys_dir)
        check(proc.returncode == 0, f"EPK1: exit code 0 (got {proc.returncode})")
        check("EPK1" in proc.stdout, "EPK1: log mentions EPK1")
        paks = find_files(dest, "TEST.pak")
        check(len(paks) == 1, "EPK1: TEST.pak produced")
        inners = find_files(dest, "inner.txt")
        check(len(inners) == 1 and inners[0].read_bytes() == INNER_TEXT,
              "EPK1: nested gzip payload extracted")

        # --- EPK2 (AES-encrypted header + payload) ----------------------
        proc, dest = run_harness(harness, FIXTURES / "test.epk2",
                                 tmp / "epk2", keys_dir)
        check(proc.returncode == 0, f"EPK2: exit code 0 (got {proc.returncode})")
        check("EPK v2 Detected" in proc.stdout, "EPK2: detected as v2")
        inners = find_files(dest, "inner.txt")
        check(len(inners) == 1 and inners[0].read_bytes() == INNER_TEXT,
              "EPK2: AES-decrypted + gunzipped payload matches")

        # --- EPK2 without keys must fail gracefully (no crash) ----------
        proc, dest = run_harness(harness, FIXTURES / "test.epk2",
                                 tmp / "epk2-nokeys", empty_keys)
        check(proc.returncode >= 0, f"EPK2/no-keys: no crash (rc={proc.returncode})")
        check(not find_files(dest, "inner.txt"),
              "EPK2/no-keys: nothing extracted without the AES key")
        check("Cannot decrypt" in proc.stdout or "Cannot decrypt" in proc.stderr,
              "EPK2/no-keys: failure is reported in the log")

        # --- SYM -> IDC ---------------------------------------------------
        proc, dest = run_harness(harness, FIXTURES / "test.sym",
                                 tmp / "sym", keys_dir)
        check(proc.returncode == 0, f"SYM: exit code 0 (got {proc.returncode})")
        idcs = find_files(dest, "test.sym.idc")
        idc_text = idcs[0].read_text() if idcs else ""
        check("main_entry" in idc_text and "0x1000" in idc_text,
              "SYM: IDC contains main_entry at 0x1000")
        check("helper_func" in idc_text and "0x2000" in idc_text,
              "SYM: IDC contains helper_func at 0x2000")

        # --- squashfs (fixture optional) ---------------------------------
        squash = FIXTURES / "test.squashfs"
        if squash.exists():
            proc, dest = run_harness(harness, squash, tmp / "squashfs", keys_dir)
            check(proc.returncode == 0,
                  f"squashfs: exit code 0 (got {proc.returncode})")
            hellos = find_files(dest, "hello.txt")
            check(len(hellos) == 1 and hellos[0].read_bytes() == b"squashfs fixture file\n",
                  "squashfs: hello.txt extracted")
            datas = find_files(dest, "data.bin")
            check(len(datas) == 1 and
                  datas[0].read_bytes() == bytes(range(256)) * 100,
                  "squashfs: data.bin extracted byte-exact")
        else:
            print("[skip] squashfs fixture not present")

        # --- robustness: unsupported / corrupt inputs must not crash -----
        for name in ("random.bin", "empty.bin", "truncated.gz"):
            proc, dest = run_harness(harness, FIXTURES / name,
                                     tmp / ("robust-" + name), keys_dir)
            check(proc.returncode >= 0,
                  f"{name}: handled without crash (rc={proc.returncode})")

        # --- robustness sweep: tiny/odd-sized inputs of every flavour ----
        # Regression coverage for detectors that used to dereference
        # zero-length mappings or read past small files.
        import random as _random
        rng = _random.Random(42)
        sweep_ok = True
        for kind in ("zero", "random"):
            for size in (0, 1, 3, 4, 8, 16, 17, 64, 100, 240, 241, 500, 4096):
                if kind == "zero":
                    data = b"\x00" * size
                else:
                    data = bytes(rng.randrange(256) for _ in range(size))
                probe = tmp / f"sweep-{kind}-{size}.bin"
                probe.write_bytes(data)
                proc, _dest = run_harness(harness, probe,
                                          tmp / f"sweep-out-{kind}-{size}",
                                          keys_dir)
                if proc.returncode < 0:
                    sweep_ok = False
                    print(f"       sweep crash: kind={kind} size={size} "
                          f"rc={proc.returncode}")
        check(sweep_ok, "robustness sweep: no crashes on tiny/odd inputs")
    finally:
        if FAILURES:
            print(f"\nworkspace kept for inspection: {tmp}")
        else:
            shutil.rmtree(tmp, ignore_errors=True)

    if FAILURES:
        print(f"\n{len(FAILURES)} integration check(s) FAILED")
        return 1
    print("\nall integration checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
