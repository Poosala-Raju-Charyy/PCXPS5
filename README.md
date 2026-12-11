# PCXPS5

An experimental C++20 OS and graphics translation-layer project for Windows 10.

> **Status:** early scaffold only. This project does not currently load or run
> PS5 titles. It does not emulate guest CPU instructions: the intended design
> is to execute compatible x86-64 code on the host CPU and translate supported
> Orbis OS services and graphics operations. This is not yet a syscall hook,
> executable loader, or game-compatible runtime.

The current OS layer is an explicit service dispatcher with a Windows
`SwitchToThread` mapping for the `ThreadYield` service. It does not hook
arbitrary processes or claim to implement undocumented Orbis syscall numbers.
The Vulkan backend initializes a Vulkan 1.3 graphics device when the SDK and
runtime are available; it does not yet translate PS5 graphics commands.
The current research target is firmware 10.20; version-specific Orbis imports
and ABI shims are not yet implemented.

## Build

Install CMake 3.21+, a C++20 compiler, and the Vulkan 1.3 SDK/runtime. From a
Visual Studio Developer Command Prompt on Windows 10:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The project can also be configured with a C++20 compiler on Linux for
development and testing:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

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

## Current boundaries

- The ELF64 loader supports unencrypted images only and stages segments in
  host buffers; it only applies `R_X86_64_RELATIVE` relocations and does not
  execute supplied code.
- The service dispatcher uses semantic placeholders, not actual Orbis syscall
  IDs or ABI decoding.
- The Vulkan backend creates a host graphics device only; PS5 graphics-command
  translation is not implemented.
