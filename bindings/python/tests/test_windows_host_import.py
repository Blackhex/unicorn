import os
import subprocess
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class WindowsHostImportTests(unittest.TestCase):
    def test_non_windows_import_rejects_before_native_load(self):
        code = """
import ctypes
import sys
sys.path.insert(0, {root!r})
sys.platform = {platform!r}
def forbidden_load(path):
    raise AssertionError("native load attempted: " + str(path))
ctypes.cdll.LoadLibrary = forbidden_load
try:
    import unicorn
except ImportError as error:
    if "Windows" not in str(error):
        raise
else:
    raise AssertionError("non-Windows import succeeded")
""".strip()
        for platform in ("linux", "darwin", "cygwin"):
            with self.subTest(platform=platform):
                result = subprocess.run(
                    [sys.executable, "-c", code.format(root=str(ROOT), platform=platform)],
                    env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"},
                    capture_output=True, text=True,
                )
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_windows_loader_tries_only_windows_library(self):
        code = """
import ctypes
import os
import sys
sys.path.insert(0, {root!r})
attempts = []
def unavailable(path):
    attempts.append(str(path))
    raise OSError("not available")
ctypes.cdll.LoadLibrary = unavailable
try:
    import unicorn
except ImportError:
    pass
else:
    raise AssertionError("unexpected import success")
if not any(path.endswith("unicorn.dll") for path in attempts):
    raise AssertionError("unicorn.dll was not attempted")
dlls = [path for path in attempts if os.path.basename(path) == "unicorn.dll"]
if dlls[0] != os.path.join(os.environ["LIBUNICORN_PATH"], "unicorn.dll"):
    raise AssertionError("external DLL path was not tried first: " + repr(dlls))
if any(path.endswith((".so", ".so.2", ".dylib")) for path in attempts):
    raise AssertionError("non-Windows library attempted: " + repr(attempts))
""".strip()
        result = subprocess.run(
            [sys.executable, "-c", code.format(root=str(ROOT))],
            env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1",
                 "LIBUNICORN_PATH": str(ROOT / "__missing_host_admission_backend__")},
            capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)


if __name__ == "__main__":
    unittest.main()
