# PCXPS5

An experimental C++20 project for researching a PlayStation 5 compatibility
layer on Windows 10.

> **Status:** early scaffold only. This project does not currently load or run
> PS5 titles. The launcher CLI and its tests are the first development
> milestone; CPU, operating-system, graphics, and audio compatibility are not
> implemented.

## Build

Install CMake 3.21+ and a C++20 compiler. From a Visual Studio Developer
Command Prompt on Windows 10:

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

## Planned areas

- Document supported, legally obtained title and firmware inputs.
- Research the executable format and guest/host ABI boundary.
- Add isolated operating-system and graphics compatibility components.
- Add an optional launcher UI and localization after the runtime interfaces
  stabilize.
