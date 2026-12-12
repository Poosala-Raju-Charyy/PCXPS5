# PCXPS5

An experimental C++20 OS and graphics translation-layer project for Windows 10.

> **Status:** early scaffold only. This project does not currently load or run
> PS5 titles. It does not emulate guest CPU instructions: the intended design
> is to execute compatible x86-64 code on the host CPU and translate supported
> Orbis OS services and graphics operations. This is not yet a syscall hook,
> executable loader, or game-compatible runtime.

The current OS layer is an explicit service dispatcher with host-backed
semantic services for thread yielding, timed sleeping, and process/thread
identity. It does not hook arbitrary processes or claim to implement
undocumented Orbis syscall numbers.
The Vulkan backend initializes a Vulkan 1.3 device and accepts an experimental
`PCXG` version-1 buffer-command stream. The stream supports only 32-bit pattern
clears and non-overlapping buffer copies; resources must be explicitly created
and commands complete synchronously. The backend also accepts SPIR-V compute
pipelines with storage-buffer bindings and basic offscreen vertex/fragment
pipelines that draw bufferless triangle lists into RGBA8 render targets.
Shaders execute synchronously and render targets can be read back to host
memory. These are experimental host-facing APIs, not PS5 GNM/GNMX decoding,
shader translation, or a game-compatible graphics implementation.
The current research target is firmware 10.20; version-specific Orbis imports
and ABI shims are not yet implemented.

## Build

Install CMake 3.21+, a C++20 compiler, the Vulkan 1.3 SDK/runtime, and Qt 6
Widgets to build the GUI launcher. From a Visual Studio Developer Command
Prompt on Windows 10:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The GUI application is `pcxps5_gui.exe`. Qt 6 is optional for building the
core and CLI; when Qt 6 Widgets is not installed, CMake omits the GUI target.
The `pcxps5` CLI and available GUI target are installed to `bin`; CPack can
create a Debian package with `cpack --config build/CPackConfig.cmake -G DEB`.
Pushing a `v*` tag builds a Windows Qt bundle and a Debian package, then
publishes them to a GitHub Release. The `.dpkg` release asset is the same
Debian binary package as the `.deb`, provided as a filename alias. The Windows
release includes `pcxps5_gui.exe` and a ZIP with its Qt runtime dependencies.

The project can also be configured with a C++20 compiler on Linux for
development and testing:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Run the GUI launcher with:

```sh
./build/pcxps5_gui
```

The launcher uses the shared core library to inspect ELF64 files, initialize
the host Vulkan backend, and check host-backed services. The title-launch
control is intentionally disabled: title execution and PS5 compatibility
remain unimplemented.

## CLI

```text
pcxps5 --help
pcxps5 --version
pcxps5 --inspect <elf64-path>
pcxps5 --launch <title-path>
```

`--inspect` accepts unencrypted little-endian x86-64 `ET_EXEC` and `ET_DYN`
ELF64 images, validates their loadable segments, copies segment bytes into
zero-filled host buffers, and prints the entry point and segment layout.
`map_elf64_image` can arrange these buffers at guest virtual addresses and
rebase `ET_DYN` images. It applies `R_X86_64_RELATIVE` entries from a `DT_RELA`
table, but does not request host virtual-memory pages.
Encrypted/protected SELF containers, symbol-based imports, and Orbis runtime
services are not handled by this loader; relocations other than
`R_X86_64_RELATIVE` are rejected.

`--launch` currently reports that title loading is not implemented. It is
reserved for future compatibility-layer work; it does not execute the supplied
file.

Without Vulkan development files, the project still builds with a backend stub
that reports Vulkan as unavailable.

## Experimental Vulkan buffer command stream

The binary format is little-endian. Its 8-byte header contains the four-byte
magic `PCXG`, a 16-bit version (`1`), and a 16-bit command count (up to 4096).
Each command is 48 bytes: 32-bit opcode, destination buffer ID, source buffer
ID, and reserved-zero word; 64-bit destination offset, source offset, and size;
then a 32-bit clear pattern and reserved-zero word.

Opcode `1` clears a destination buffer with the 32-bit pattern. Its source ID
and source offset must be zero. Opcode `2` copies between buffers; its clear
pattern must be zero. Both operations require non-empty, four-byte-aligned
ranges. Buffer IDs are created through `VulkanBackend::create_buffer`. The
decoder validates format and ranges before Vulkan command recording.

Compute shaders are supplied as SPIR-V words to
`create_compute_pipeline`; storage-buffer bindings are assigned in order from
the buffer IDs passed to `dispatch_compute`. Graphics pipelines take vertex
and fragment SPIR-V and are tied to an RGBA8 offscreen target. They currently
use no vertex buffers, fixed triangle-list topology, and clear the target to
black before each `draw`. `read_render_target` returns tightly packed RGBA8
pixels.

Vulkan memory uses a simple per-memory-type suballocator with 16 MiB blocks,
reusing freed buffer and render-target ranges. Storage and readback buffers
require host-visible coherent memory; render images use device-local memory.
This intentionally small allocator is not a replacement for Vulkan Memory
Allocator and does not implement budgets, eviction, or non-coherent flushing.

## Current boundaries

- The ELF64 loader supports unencrypted images only and stages segments in
  host buffers; it only applies `R_X86_64_RELATIVE` relocations and does not
  execute supplied code.
- The service dispatcher uses semantic placeholders, not actual Orbis syscall
  IDs or ABI decoding.
- Vulkan translation is limited to the project-defined clear/copy protocol,
  explicit SPIR-V compute dispatch, and offscreen triangle-list rendering;
  PS5 GNM/GNMX decoding, PS5 shader translation, textures, and presentation
  are not implemented.
