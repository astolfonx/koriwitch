# Koriwitch

**Koriwitch** is a homebrew application for the Nintendo Switch (Horizon OS) that
loads the Rokori engine — an arm64-v8a `libroblox.so` from a re-signed Roblox
APK — and runs it natively on the console, the same way
[Cordial](https://github.com/luohoa97/cordial) runs it on Linux. No emulator, no
container, no virtual machine: the engine's Android bionic world is recreated
directly on Horizon's system calls.

Koriwitch is a direct descendant of the Witchbrew reference host. The port was
renamed and its network endpoints were re-pointed from Roblox's servers to
Rokori's; the engine itself, and every JNI symbol it exports, are unchanged.

> **Legal note.** This project does not contain any part of Roblox. It loads a
> user-supplied `libroblox.so` from a Rokori APK that the user extracts
> themselves. See [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).

---

## What it does

Koriwitch is a **host**: a self-contained C/C++ program linked against libnx,
newlib and libcxx. It does not run Roblox's own Android loader. Instead, it
provides the engine with a Linux-shaped world — file system, sockets, threads,
memory, time, Android NDK symbols — all built on Horizon's native services.

The engine is an **unmodified** arm64-v8a `libroblox.so` built for Android
bionic. Koriwitch gives it:

| Domain | How it works |
|---|---|
| **System calls** | Linux arm64 syscall numbers, kernel-style results, reached from `syscall()` and raw `svc #0`. Files, sockets, futex, time, memory and process calls are answered. |
| **Files** | Android paths (`/data/data/com.roblox.client/…`) map onto the SD card under `sdmc:/switch/koriwitch/`. `/proc`, `/sys` and `/dev` are answered synthetically. |
| **Memory** | Lazy reservations: pages are mapped on reservation and backed on fault, so the engine's own `mmap` and lazy code loading work. |
| **Threads** | Bionic `pthread_*` implemented over Horizon threads, each with its own TLS block and exception stack. |
| **Android NDK** | `libandroid`, `libmediandk`, `libOpenSLES`, `libEGL` and `libGLESv2` symbols the engine imports are answered. Audio plays over `audout`. |
| **Exceptions** | A custom exception entry replaces libnx's: faults and raw syscalls are caught, the context is saved, and execution resumes outside exception state. |

## Architecture

```
┌─────────────────────────────────────────────────────────────┐
│                        koriwitch.nro                         │
│                                                             │
│  main.c          Startup: thread, checks, init              │
│     │                                                        │
│     ├──► vmem.c       Reservation-backed mmap               │
│     ├──► files.c      Guest file system (Android → SD)      │
│     ├──► guest_fd.c   Virtual FD table                      │
│     ├──► guest_syscall.c  Linux arm64 syscall interface    │
│     ├──► guest_thread.c   Bionic pthread over Horizon     │
│     ├──► elf_load.c    Engine ELF loader                    │
│     ├──► jni_vm.cpp    JNI VM (over libjnivm + runtime)    │
│     ├──► start.cpp     Engine driver: configure, loop       │
│     ├──► android.c     libandroid / libEGL / libGLESv2    │
│     ├──► media.c       libmediandk                           │
│     ├──── audio.cpp    libOpenSLES over audout              │
│     ├──── exception.c + exception_entry.s  Fault handling   │
│     ├──── sockets.c    Socket passthrough                   │
│     ├──── session.cpp  Signed-in session across restarts    │
│     ├──── imports.c    Symbol import table                  │
│     ├──── host.cpp     Host-side logging                    │
│     └──── log.c        Dual log: SD card + screen           │
│                                                             │
│  ── linked against ──  libnx · newlib · libcxx · libcxxabi │
└─────────────────────────────────────────────────────────────┘
```

### Source layout

| Path | Contents |
|---|---|
| `koriwitch/source/` | All host source files (C and C++) |
| `koriwitch/toolchain/` | Cross-toolchain wrappers, linker script, CRT, patches |
| `koriwitch/compat/` | Compatibility headers (`execinfo.h`, `ifaddrs.h`) |
| `koriwitch/kernel/` | Atmosphere kernel patch (`keep-x8.patch`) |
| `koriwitch/tests/` | Host-side tests (engine, horizon, throws) |
| `koriwitch/prepare.py` | Puts a Rokori APK on the SD card in the layout Koriwitch reads |
| `koriwitch-build/` | Build directory: object files, libraries, `koriwitch.nro` |
| `native/` | C++ back-end sources the runtime calls into (shared with Cordial) |
| `crates/` | Rust runtime crates (`cordial-runtime`, `cordial-guest`, etc.) |
| `switch/` | The Witchbrew reference host (Koriwitch's ancestor) |
| `docs/` | Full documentation; `docs/koriwitch.md` is the port contract |

## Building

### Prerequisites

- **zig 0.17.1** (install with `pip install ziglang`)
- **libnx** source tree (cloned into `koriwitch-build/libnx/`)
- **newlib** sysroot (`koriwitch-build/sysroot/aarch64-none-elf/`)
- **libcxx / libcxxabi / libunwind** static libraries
  (`koriwitch-build/lib/`)
- The cross-toolchain wrappers in `koriwitch/toolchain/wrap/`

### Quick build

```bash
cd koriwitch-build
bash build.sh
```

This produces **`koriwitch.nro`** — a self-contained Nintendo Switch
homebrew executable (~5 MB).

### Build script details

`build.sh` performs four steps:

1. **Archive libnx.a** — combines all compiled libnx object files into a static library.
2. **Compile crt.o** — CRT startup code (constructors, `timespec_get`).
3. **Compile all sources** — C sources, C++ sources, and assembly sources in `koriwitch/source/`.
4. **Link koriwitch.nro** — links all objects with libcxx, libnx, newlib and the linker script `toolchain/switch.ld`.

### Build flags

All C sources are compiled with:

```
-D__SWITCH__ -DLIBNX_NO_DEPRECATION -D_POSIX_TIMERS -D_POSIX_THREADS
-D_UNIX98_THREAD_MUTEX_ATTRIBUTES -fPIC -march=armv8-a+crc+crypto
-ffunction-sections -fdata-sections
```

C++ sources additionally get:

```
-std=c++20 -include __config_site -nostdinc++
-I libcxx/include -I libcxxabi/include -I libunwind/include
```

All sources get include paths for the sysroot, libnx headers, and the source
directory.

### Cross-toolchain

The wrappers in `koriwitch/toolchain/wrap/tool` provide `aarch64-none-elf-*`
toolchain names that configure scripts expect. They route all compilation
through `zig clang` and all linking through `zig ld.lld`. The wrapper's
`compile()` function does a two-step `clang -S` → awk TLS patch → `clang -c`
for C files, patching TLS pointer reads (libnx keeps the thread pointer at
TLS+0x1F8, which clang cannot read directly).

## Running

### 1. Put a Rokori APK on the SD card

```bash
python3 koriwitch/prepare.py --sd /media/me/SWITCH roblox.xapk \
    --nro koriwitch-build/koriwitch.nro
```

This extracts the APK's `lib/arm64-v8a/libroblox.so` and the public settings
document to `sdmc:/switch/koriwitch/`. Nothing in this repository or in
`koriwitch.nro` contains any part of Roblox.

### 2. Install the kernel patch (recommended)

`libroblox.so` makes 16 raw `svc #0` Linux system calls of its own. Atmosphere's
kernel clears the call number (x8) before raising the exception, so the host
cannot see which call was made and answers `ENOSYS`. Without the patch, menus
load at best and a joined game ends after about a minute.

```bash
git clone --branch 1.12.3 https://github.com/Atmosphere-NX/Atmosphere
cd Atmosphere
git apply /path/to/koriwitch/kernel/keep-x8.patch
make -C mesosphere
```

Copy the resulting `mesosphere.bin` to `atmosphere/mesosphere.bin` on the
SD card. See [`koriwitch/kernel/README.md`](koriwitch/kernel/README.md) for
details.

### 3. Launch

- **Atmosphere (homebrew menu):** Place `koriwitch.nro` on the SD card and
  launch it from the homebrew menu. It needs the homebrew loader (hbloader)
  over a game, holding **R**.
- **EmuMMC:** Build with `--emulator` to target Eden and other yuzu descendants.

The log is written to `sdmc:/switch/koriwitch/koriwitch.log` and shown on the
screen. Press **+** to exit.

## The guest world

### Guest syscalls

`guest_syscall.c` answers Linux arm64 system calls by number, returning
kernel-style results (negative errno on failure). Files, sockets, futex, time,
memory and process calls are answered. `clone` is refused — threads come
through `g_pthread_create` instead, because Horizon threads are not Linux
processes.

### Guest files

`files.c` maps the engine's Android paths onto the SD card:

| Engine sees | Host provides |
|---|---|
| `/data/data/com.roblox.client/…` | `sdmc:/switch/koriwitch/…` |
| `/proc/…` | Synthetic (PID, maps, etc.) |
| `/sys/…` | Synthetic |
| `/dev/…` | Synthetic (`/dev/null`, `/dev/zero`, etc.) |

`guest_fd.c` manages a virtual file descriptor table that bridges guest FDs
and Horizon file handles.

### Guest memory

`vmem.c` implements a reservation-backed mmap system. `mmap` reserves a range
of address space; pages are backed (committed to physical memory) only when
the engine faults on them. This is how the engine's own lazy code loading and
its large heap work without a single large allocation.

### Guest threads

`guest_thread.c` implements bionic `pthread_*` over Horizon threads. Each
guest thread gets its own TLS block and exception stack. The thread creation
path goes through `g_pthread_create`, not Linux's `clone`.

### Android NDK

`android.c` answers `libandroid` symbols (log, property, native bridge),
`media.c` answers `libmediandk` symbols, and `audio.cpp` implements
`libOpenSLES` on top of libnx's `audout` service. EGL and GLESv2 symbols are
answered in `android.c` as well.

## Host ↔ runtime ABI

The host (C/C++ side) and the runtime (Rust side, `crates/cordial-runtime`)
communicate through a uniform `cordial_*` ABI. The Witchbrew-era `witchbrew_*`
names are gone. The runtime owns the back-ends the engine's JNI layer reaches
through it — local storage, unimplemented-call recording — and the host
registers its platform implementations via `cordial_local_storage_set_platform_impl`.

The host exports only its own logging entry points:

| Symbol | Purpose |
|---|---|
| `koriwitch_log(level, target, message)` | Write a log line through the shared log |
| `koriwitch_log_enabled(level, target)` | Whether a log level is kept |

All other `cordial_*` entry points are defined by the runtime crate, not the
host.

## Names and endpoints

The port is named **Koriwitch**; the engine and its JNI symbols keep their
original names. This is deliberate: Rokori is a re-signed Roblox APK, and the
engine's Java classes, JNI symbols and package name are unchanged.

| Original (Witchbrew / Roblox) | Koriwitch / Rokori |
|---|---|
| `witchbrew` (host brand) | `koriwitch` |
| `sdmc:/switch/witchbrew` | `sdmc:/switch/koriwitch` |
| `witchbrew.h`, `witchbrew_*` | `koriwitch.h`, `koriwitch_*` |
| `witchbrew.log`, `witchbrew.nro` | `koriwitch.log`, `koriwitch.nro` |
| `roblox.com`, `apis.roblox.com` | `rokori.com`, `apis.rokori.com` |
| `clientsettingscdn.roblox.com` | `clientsettingscdn.rokori.com` |
| `com.roblox.client` (package) | **unchanged** — the engine's own package |
| `Java_com_roblox_*`, `com/roblox/…` | **unchanged** — the engine's JNI symbols |
| `libroblox.so` | **unchanged** — the engine's library |

## Project structure

```
koriwitch/
├── source/          # Host source files
│   ├── main.c           # Startup: thread, checks, init sequence
│   ├── start.cpp        # Engine driver: configure, JNI_OnLoad, main loop
│   ├── elf_load.c       # Engine ELF loader (module_load, constructors)
│   ├── guest_syscall.c  # Linux arm64 syscall interface
│   ├── guest_fd.c       # Virtual FD table
│   ├── guest_thread.c   # Bionic pthread over Horizon threads
│   ├── files.c          # Guest file system
│   ├── vmem.c           # Reservation-backed mmap
│   ├── android.c        # libandroid / libEGL / libGLESv2
│   ├── media.c          # libmediandk
│   ├── audio.cpp        # libOpenSLES over audout
│   ├── exception.c      # Fault handler
│   ├── exception_entry.s # Exception entry stub
│   ├── sockets.c        # Socket passthrough
│   ├── session.cpp      # Signed-in session across restarts
│   ├── imports.c        # Symbol import table
│   ├── host.cpp         # Host-side logging
│   ├── jni_vm.cpp       # JNI VM bridge
│   ├── log.c            # Dual log: SD card + screen
│   ├── posix.h          # Linux-shaped types and constants
│   ├── koriwitch.h      # Shared declarations
│   ├── koriwitch_log.h  # Log level contract
│   ├── guest_thread.h   # pthread type definitions
│   └── session.h        # Session API
├── toolchain/
│   ├── wrap/tool     # Cross-toolchain wrappers
│   ├── switch.ld     # Linker script (PHDR layout, TLS)
│   ├── crt.c         # CRT startup
│   ├── include/      # Toolchain headers
│   ├── cxxcfg/       # C++ configuration (__config_site)
│   └── patches/      # Patch files for libnx and mesa
├── compat/          # Compatibility headers
├── kernel/          # Atmosphere kernel patch
├── tests/           # Host-side tests
└── prepare.py       # APK → SD card layout
```

## Documentation

- **[`docs/koriwitch.md`](docs/koriwitch.md)** — The port's contract: what the
  host does, how the guest world works, names and endpoints.
- **[`docs/status.md`](docs/status.md)** — Feature status and known issues.
- **[`cordialreadme.md`](cordialreadme.md)** — The upstream Cordial project.
- **[`AGENTS.md`](AGENTS.md)** — Repository conventions for agents and contributors.

## License

GPL-3.0-or-later. See [`LICENSE`](LICENSE) and [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md).
