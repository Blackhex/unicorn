This guide describes Windows-host builds of Unicorn2. Qiling in this
workspace supports Windows guests only; Unicorn's CPU engines remain
OS-neutral. See the [workspace README](../../README.md) for the configured
Visual Studio tasks and backend selection.

CMake and the Rust sys build require both a Windows host and a Windows target.

By default, CMake builds shared and static libraries; only static libraries
are built when Unicorn is used as a CMake subdirectory. Set
`BUILD_SHARED_LIBS=no` only if you understand the consequences.

## Native build on Windows, with MSVC

This builds Unicorn2 on Windows, using Microsoft MSVC compiler.

- Require `cmake` & `Microsoft Visual Studio` (>=16.8).

- From Visual Studio Command Prompt, build with the following commands.

```cmd
mkdir build
cd build
cmake .. -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
nmake
```

Note, other generators like `Ninja` and `Visual Studio 16 2019` would also work.

```cmd
mkdir build
cd build
cmake .. -G "Visual Studio 16 2019" -A x64
cmake --build . --config Release
```

For 32-bit Windows targets, use `-A Win32` with the corresponding Visual
Studio tools installed. Native Windows ARM64 host builds are unverified and
may not work. This is separate from Windows ARM64 guest emulation on a
supported x86/x64 host. Current CI artifacts cover x86 and x64 hosts.

## Building from vcpkg on Windows

The Unicorn port in [vcpkg](https://github.com/Microsoft/vcpkg) is maintained
by Microsoft and community contributors. From a Windows PowerShell terminal:

```powershell
git clone https://github.com/Microsoft/vcpkg.git
cd vcpkg
.\bootstrap-vcpkg.bat
.\vcpkg.exe integrate install
.\vcpkg.exe install unicorn
```

This installs the vcpkg port; the workspace tasks instead use the checked-out
Unicorn sources and the selected local backend.
