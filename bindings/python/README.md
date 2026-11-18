# Unicorn

Unicorn is a lightweight, multi-architecture CPU emulator framework
based on [QEMU](http://qemu.org). This workspace supports Windows hosts.

Unicorn offers some unparalleled features:

- Multi-architecture: ARM, ARM64 (ARMv8), M68K, MIPS, PowerPC, RISCV, SPARC, S390X, TriCore and X86 (16, 32, 64-bit)
- Clean/simple/lightweight/intuitive architecture-neutral API
- Implemented in pure C language, with bindings for Crystal, Clojure, Visual Basic, Perl, Rust, Ruby, Python, Java, .NET, Go, Delphi/Free Pascal, Haskell, Pharo, and Lua.
- Windows-host builds and distribution; the CPU engines are OS-neutral
- High performance via Just-In-Time compilation
- Support for fine-grained instrumentation at various levels
- Thread-safety by design
- Distributed under free software license GPLv2

Further information is available at http://www.unicorn-engine.org

# Python Bindings for Unicorn

Originally written by Nguyen Anh Quynh, polished and redesigned by elicn, maintained by all community contributors.

## Install

On Windows, install a compatible prebuilt wheel from PyPI:

```powershell
python -m pip install unicorn
```

This installs the published package, not the checked-out workspace sources.

In case you would like to develop the bindings:

```powershell
$env:DEBUG = "1"
$env:THREADS = "4"
python -m pip install --user -e .
# Workaround for Pylance
python -m pip install --user -e . --config-settings editable_mode=strict
```

or install it by building it by yourself:

```powershell
$env:THREADS = "4"
python -m pip install --user .
```

Explanations for arguments:

- `THREADS=4` will use 4 threads for building.
- `DEBUG=1` will build debug version of unicorn.
- `--user` installs the bindings to your user directory.
- `-e` infers the editable mode, which gives your instant feedback instead of re-compiling every time.

Set up the Windows build environment described in [COMPILE.md](../../docs/COMPILE.md).
The CI wheel jobs produce Windows x86 and x64 wheels; native Windows ARM64
wheel publication is not currently configured. `LIBUNICORN_PATH` can select
an existing compatible Windows backend instead of building one. Source imports
and Python distribution builds require a Windows host.

## Python2 compatibility

By default, Unicorn python bindings works with Python3.7 and above, as it offers more powerful features which improves developing efficiency compared to Python2. However, Unicorn will only keep compatible with all features Unicorn1 offers regarding Python2 because it has reached end-of-life for more than 3 years at the time of writing this README. While offering all features for both Python2 & Python3 is desirable and doable, it inevitably costs too much efforts to maintain and few users really rely on this. Therefore, we assume that if users still stick to Python2, previous Unicorn1 features should be enough. If you really want some new features Unicorn2 offers, please check and pull request to `unicorn/unicorn_py2`. We are happy to review and accept!
Even though the build of wheel packages requires Python3, it's still possible to re-tag the wheel produced from Python3 with `py2` tag and then run `python2 -m pip install <retagged-wheel-py>`. For detailed commands please refer to our workflow files.
