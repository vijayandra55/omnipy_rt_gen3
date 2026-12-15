# Contributing to OmniPy RT Gen3 (`omnipy_rt_gen3`)

Thank you for your interest in contributing to **OmniPy RT Gen3**!

## Getting Started

1. Fork this repository and clone your fork locally.
2. Create a feature or bugfix branch from `main`:
   ```bash
   git checkout -b fix/my-improvement
   ```
3. Build and run the automated host test suite:
   ```bash
   make test
   make all
   ```
4. If you modified the Qt JTAG/SWD Mass Programmer GUI, also verify:
   ```bash
   make jtag-gui
   ```
5. If you modified `user_transparent_lib`, verify the CMake build as well:
   ```bash
   cmake -S user_transparent_lib -B build_lib && cmake --build build_lib
   ```

## Guidelines

- Keep `user_transparent_lib` **zero-dependency C11** (standard libc/POSIX/Winsock only) and C++ header-compatible.
- Keep `user_transparent_app` projects self-contained with the standard `config.opt` / `config.inc` / `config.src` / `Makefile` layout.
- Do not commit compiled binaries, `.o`/`.a`/`.so`/`.elf`/`.bin` build artifacts, or captured thermal output files (`.ppm`, `.bmp`, `.csv`).
- Add or update unit/loopback tests in `user_transparent_lib/lib/test/test_all.c` when changing protocol or peripheral APIs.
- All contributions are licensed under the repository's [MIT License](LICENSE).
