import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import subprocess
import time
import unittest


NATIVE_DIR = os.environ.get("ARM64EMU_NATIVE_TEST_DIR")
CAP_ENV = "ARM64EMU_CTEST_HARD_WORKING_SET"
CAP_BYTES = 3 * 1024 ** 3


@unittest.skipUnless(os.name == "nt" and NATIVE_DIR, "requires a prepared Windows native test directory")
class WindowsNativeWorkingSetTests(unittest.TestCase):
    def test_invalid_cap_request_fails_before_running_case(self):
        executable = Path(NATIVE_DIR) / "test_arm64.exe"
        env = {**os.environ, CAP_ENV: "invalid"}
        result = subprocess.run(
            [str(executable), "--no-color", "test_arm64_until"],
            env=env, capture_output=True, text=True, timeout=30, check=False,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid", (result.stdout + result.stderr).lower())
        self.assertNotIn("[ OK ]", result.stdout)

    def test_large_case_runs_with_requested_hard_working_set(self):
        executable = Path(NATIVE_DIR) / "test_mem.exe"
        env = {**os.environ, CAP_ENV: "1"}
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.GetProcessWorkingSetSizeEx.argtypes = [
            wintypes.HANDLE, ctypes.POINTER(ctypes.c_size_t),
            ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(wintypes.DWORD),
        ]
        kernel.GetProcessWorkingSetSizeEx.restype = wintypes.BOOL
        process = subprocess.Popen(
            [str(executable), "--no-color", "test_mem_read_and_write_large_memory_block"],
            env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        )
        try:
            observed = False
            deadline = time.monotonic() + 120
            while process.poll() is None and time.monotonic() < deadline:
                minimum, maximum, flags = ctypes.c_size_t(), ctypes.c_size_t(), wintypes.DWORD()
                if not kernel.GetProcessWorkingSetSizeEx(
                        int(process._handle), ctypes.byref(minimum), ctypes.byref(maximum), ctypes.byref(flags)):
                    error = ctypes.get_last_error()
                    if process.poll() is not None:
                        break
                    raise ctypes.WinError(error)
                if maximum.value == CAP_BYTES and flags.value & 4:
                    observed = True
                time.sleep(0.05)
            stdout, stderr = process.communicate(timeout=10)
        finally:
            if process.poll() is None:
                stopped = subprocess.run(
                    ["pwsh", "-NoProfile", "-Command", f"Stop-Process -Id {process.pid} -ErrorAction Stop"],
                    capture_output=True, text=True, timeout=10, check=False,
                )
                if stopped.returncode and process.poll() is None:
                    raise RuntimeError(f"unable to stop owned native test process: {stopped.stderr}")
                process.wait(timeout=10)
        self.assertEqual(process.returncode, 0, stdout + stderr)
        self.assertTrue(observed, "the native case never exposed the requested hard working-set cap")
        self.assertIn("SUCCESS: All unit tests have passed.", stdout)


if __name__ == "__main__":
    unittest.main()
