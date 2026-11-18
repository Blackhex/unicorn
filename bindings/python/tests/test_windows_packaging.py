import os
import runpy
import sys
import unittest
from pathlib import Path
from unittest import mock


class WindowsPackagingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        setup_path = Path(__file__).resolve().parents[1] / "setup.py"
        with mock.patch("setuptools.setup"):
            cls.namespace = runpy.run_path(str(setup_path))

    def test_build_rejects_non_windows_even_with_external_library(self):
        command = object.__new__(self.namespace["CustomBuild"])
        for platform in ("linux", "darwin", "cygwin"):
            with self.subTest(platform=platform), \
                 mock.patch.object(sys, "platform", platform), \
                 mock.patch.dict(os.environ, {"LIBUNICORN_PATH": "external"}), \
                 mock.patch("setuptools.command.build_py.build_py.run"):
                with self.assertRaisesRegex(RuntimeError, "Windows"):
                    command.run()

    def test_sdist_rejects_non_windows_before_touching_sources(self):
        command = object.__new__(self.namespace["CustomSDist"])
        globals_ = self.namespace["CustomSDist"].run.__globals__
        with mock.patch.object(sys, "platform", "linux"), \
             mock.patch.dict(globals_, {"clean_bins": mock.Mock(), "copy_sources": mock.Mock()}), \
             mock.patch("setuptools.command.sdist.sdist.run"):
            with self.assertRaisesRegex(RuntimeError, "Windows"):
                command.run()
            globals_["clean_bins"].assert_not_called()
            globals_["copy_sources"].assert_not_called()

    def test_windows_external_library_still_skips_native_build(self):
        command = object.__new__(self.namespace["CustomBuild"])
        globals_ = self.namespace["CustomBuild"].run.__globals__
        native_build = mock.Mock()
        with mock.patch.object(sys, "platform", "win32"), \
             mock.patch.dict(os.environ, {"LIBUNICORN_PATH": "external"}), \
             mock.patch.dict(globals_, {"build_libraries": native_build}), \
             mock.patch("setuptools.command.build_py.build_py.run") as parent:
            command.run()
        native_build.assert_not_called()
        parent.assert_called_once_with()

    def test_windows_sdist_still_prepares_sources(self):
        command = object.__new__(self.namespace["CustomSDist"])
        globals_ = self.namespace["CustomSDist"].run.__globals__
        clean, copy = mock.Mock(), mock.Mock()
        with mock.patch.object(sys, "platform", "win32"), \
             mock.patch.dict(globals_, {"clean_bins": clean, "copy_sources": copy}), \
             mock.patch("setuptools.command.sdist.sdist.run") as parent:
            command.run()
        clean.assert_called_once_with()
        copy.assert_called_once_with()
        parent.assert_called_once_with()


if __name__ == "__main__":
    unittest.main()
