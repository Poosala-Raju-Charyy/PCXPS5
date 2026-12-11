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
pcxps5 --launch <title-path>
```

`--launch` currently reports that title loading is not implemented. It is
reserved for future compatibility-layer work; it does not execute the supplied
file.

Without Vulkan development files, the project still builds with a backend stub
that reports Vulkan as unavailable.

## Current boundaries

- The launcher CLI does not load or execute supplied title files.
- The service dispatcher uses semantic placeholders, not actual Orbis syscall
  IDs or ABI decoding.
- The Vulkan backend creates a host graphics device only; PS5 graphics-command
  translation is not implemented.
