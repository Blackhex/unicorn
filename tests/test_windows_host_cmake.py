import os
import shutil
import subprocess
import unittest
import uuid
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CMAKE = os.environ.get("CMAKE_COMMAND", "cmake")
NINJA = os.environ.get("NINJA_COMMAND", "ninja")


class WindowsHostCMakeTests(unittest.TestCase):
    def test_windows_target_reaches_compiler_selection(self):
        scratch = ROOT / (".host-admission-" + uuid.uuid4().hex)
        scratch.mkdir()
        try:
            missing = scratch / "not-a-compiler.exe"
            result = subprocess.run(
                [CMAKE, "-S", str(ROOT), "-B", str(scratch / "build"),
                 "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + NINJA,
                 "-DCMAKE_C_COMPILER=" + str(missing), "-DCMAKE_SYSTEM_NAME=Windows"],
                capture_output=True, text=True,
            )
            output = result.stdout + result.stderr
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("compiler identification", output.lower())
            self.assertNotIn("requires a Windows", output)
        finally:
            shutil.rmtree(scratch)

    def test_non_windows_targets_rejected_before_compiler_detection(self):
        for use_toolchain in (False, True):
            with self.subTest(use_toolchain=use_toolchain):
                scratch = ROOT / (".host-admission-" + uuid.uuid4().hex)
                scratch.mkdir()
                try:
                    missing = scratch / "not-a-compiler.exe"
                    args = [
                        CMAKE, "-S", str(ROOT), "-B", str(scratch / "build"),
                        "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + NINJA,
                        "-DCMAKE_C_COMPILER=" + str(missing),
                    ]
                    if use_toolchain:
                        toolchain = scratch / "toolchain.cmake"
                        toolchain.write_text('set(CMAKE_SYSTEM_NAME Linux)\n', encoding="utf-8")
                        args.append("-DCMAKE_TOOLCHAIN_FILE=" + str(toolchain))
                    else:
                        args.append("-DCMAKE_SYSTEM_NAME=Linux")
                    result = subprocess.run(args, capture_output=True, text=True)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("Windows", result.stdout + result.stderr)
                    self.assertNotIn("compiler identification", (result.stdout + result.stderr).lower())
                finally:
                    shutil.rmtree(scratch)

    def test_guard_rejects_non_windows_host_and_accepts_windows(self):
        scratch = ROOT / (".host-admission-" + uuid.uuid4().hex)
        scratch.mkdir()
        try:
            script = scratch / "check.cmake"
            script.write_text(
                'set(CMAKE_HOST_SYSTEM_NAME "${TEST_HOST}")\n'
                'set(CMAKE_SYSTEM_NAME "${TEST_TARGET}")\n'
                'include("${GUARD_FILE}")\n',
                encoding="utf-8",
            )
            for host, target, allowed in (
                ("Linux", "Windows", False),
                ("Darwin", "Windows", False),
                ("Windows", "Windows", True),
                ("Windows", "Linux", False),
            ):
                with self.subTest(host=host, target=target):
                    result = subprocess.run(
                        [CMAKE, "-DTEST_HOST=" + host, "-DTEST_TARGET=" + target,
                         "-DGUARD_FILE=" + str(ROOT / "cmake" / "windows-host.cmake"),
                         "-P", str(script)],
                        capture_output=True, text=True,
                    )
                    self.assertEqual(result.returncode == 0, allowed, result.stderr)
                    if not allowed:
                        self.assertIn("requires a Windows", result.stderr)
        finally:
            shutil.rmtree(scratch)


if __name__ == "__main__":
    unittest.main()
