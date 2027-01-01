# Koriwitch on Horizon

Koriwitch is the Switch port of Cordial: it loads the Rokori engine
(`libroblox.so`, the arm64-v8a build from a Rokori APK) on Nintendo Switch
Horizon, the same way Cordial loads it on Linux. This document is the port's
contract; the code in [`../koriwitch/source/`](../koriwitch/source/) is its
implementation.

The port is a direct descendant of the Witchbrew reference host (see
[`../switch/`](../switch/)). The two differ in name and in the network
endpoints the host hands the engine; the engine itself, and every JNI symbol
it exports, are unchanged. See [Names and endpoints](#names-and-endpoints).

## What the host does

The host is a self-contained C/C++ program linked against libnx, newlib and
libcxx. It does not run Roblox's own loader. Its jobs, in the order
`main.c` starts them:

1. **Startup** (`main.c`). A thread runs `engine_main`. It checks the
   loader's process handle and the Atmosphere syscall hints, then calls
   `vmem_init`, `fd_init`, `files_make_dirs`, `guest_attach`, and
   `socketInitializeDefault`.
2. **Load the engine** (`elf_load.c`). `module_load` reads
   `sdmc:/switch/koriwitch/lib/libroblox.so` and maps its segments with the
   reservation-backed `vmem`. Constructors run; `JNI_OnLoad` is looked up.
3. **The JNI VM** (`jni_vm.cpp`). `jni_create_vm` and `jni_call_onload`
   come from the runtime crate (`crates/cordial-runtime`), over libjnivm.
4. **The engine driver** (`start.cpp`). `start_engine` does everything after
   `JNI_OnLoad`: it configures the engine's directories, base URLs, device
   info, refresh rates and asset manager; starts the game activity; and
   drives the main loop — pad, touch, keyboard, looper — until the applet
   ends. The order and arguments mirror
   `crates/cordial-runtime/src/bin/load/{activity,configure,bootstrap,
   app_bridge,late_post,session}.rs`.

The runtime crate exports the `cordial_*` entry points the host calls
(game activity, input, flags, storage, identity, cookies, audio, JNI). The
host↔runtime ABI is uniformly `cordial_*`; the Witchbrew-era `witchbrew_*`
names are gone. The runtime owns the back-ends the engine's JNI layer
reaches through it — `cordial_local_storage_*` (dispatching to a platform
impl the host registers via `cordial_local_storage_set_platform_impl`) and
`cordial_unimplemented_record` — so the host defines neither. The host
exports only its own logging entry points, `koriwitch_log` /
`koriwitch_log_enabled`, for the host-internal pieces that write through the
shared log (`audio.cpp`).

## The guest

The engine is an unmodified arm64-v8a `libroblox.so` built for Android
bionic. The host gives it a Linux-shaped world:

- **Guest syscalls** (`guest_syscall.c`). Linux arm64 system-call numbers,
  kernel-style results. Reached from `syscall()` and from a raw `svc #0`
  (see [the kernel patch](#the-kernel-patch)). Files, sockets, futex, time,
  memory and process calls are answered; `clone` is refused (threads come
  through `g_pthread_create`).
- **Guest files** (`files.c`, `guest_fd.c`). Android paths
  (`/data/data/com.roblox.client/...`) map onto the SD card under
  `sdmc:/switch/koriwitch/`. `/proc`, `/sys` and `/dev` are answered
  synthetically.
- **Guest memory** (`vmem.c`). Reservations are mapped lazily; a fault
  backs the page. This is how the engine's own `mmap` and the lazy loading
  of code work.
- **Guest threads** (`guest_thread.c`). Bionic `pthread_*` over Horizon
  threads, each with its own TLS block and exception stack.
- **The Android NDK** (`android.c`, `media.c`, `audio.cpp`). `libandroid`,
  `libmediandk`, `libOpenSLES`, `libEGL` and `libGLESv2` symbols the engine
  imports are answered here. Audio plays over `audout`.
- **The exception entry** (`exception_entry.s`, `exception.c`). Replaces
  libnx's. A fault or a raw syscall is caught, the context is saved onto the
  thread's exception stack, and `guest_exception` resumes it outside
  exception state — so a lazily-backed page or a syscall can carry on.

## Names and endpoints

The port is named **Koriwitch**; the engine and its JNI symbols keep their
original names. This is deliberate: Rokori is a re-signed Roblox APK, and
the engine's Java classes, JNI symbols and package name are unchanged. The
Rokori patches change only the network endpoints Cordial talks to, not the
engine's internal structure.

| Original (Witchbrew / Roblox) | Koriwitch / Rokori |
| --- | --- |
| `witchbrew` (host brand) | `koriwitch` |
| `WITCHBREW_DIR` = `sdmc:/switch/witchbrew` | `KORIWITCH_DIR` = `sdmc:/switch/koriwitch` |
| `witchbrew.h`, `witchbrew_*` exports | `koriwitch.h`, `koriwitch_*` exports |
| `witchbrew.log`, `witchbrew.nro` | `koriwitch.log`, `koriwitch.nro` |
| `roblox.com`, `apis.roblox.com`, `auth.roblox.com` | `rokori.com`, `apis.rokori.com`, `auth.rokori.com` |
| `clientsettingscdn.roblox.com` | `clientsettingscdn.rokori.com` |
| `com.roblox.client` (package) | **unchanged** — the engine's own package |
| `Java_com_roblox_*`, `com/roblox/...` | **unchanged** — the engine's JNI symbols |
| `libroblox.so` | **unchanged** — the engine's library |

The host's cookie and base-URL endpoints point at `rokori.com`, matching
`crates/cordial-runtime`'s own endpoints. The engine's JNI class names and
package name stay `com.roblox.*`, because that is what `libroblox.so`
exports.

## The kernel patch

`libroblox.so` makes 16 raw `svc #0` Linux system calls of its own, with the
call number in x8. Atmosphere's kernel clears x8 before raising the
exception, so the host's exception handler cannot see the number and answers
`ENOSYS`. `koriwitch/kernel/keep-x8.patch` changes two instructions in
Atmosphere's `SvcHandler64` so x8 survives; see
[`koriwitch/kernel/README.md`](../koriwitch/kernel/README.md). Without it,
expect the menus to load at best and a joined game to end after about a
minute.

## Building and running

See [`koriwitch/prepare.py`](../koriwitch/prepare.py) for putting a Rokori
APK on the SD card, and the toolchain notes in [`koriwitch/toolchain/`](../koriwitch/toolchain/).
The host is built with the devkitA64 cross-toolchain (clang, lld, newlib,
libnx, libcxx) for target `aarch64-none-elf`, and produces `koriwitch.nro`.
