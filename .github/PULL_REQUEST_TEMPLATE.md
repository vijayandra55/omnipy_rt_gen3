## Summary
Briefly describe what this pull request changes and why.

## Verification
- [ ] `make test` passes (`user_transparent_lib` loopback suite)
- [ ] `make all` builds cleanly with no new warnings
- [ ] `cmake -S user_transparent_lib -B build_lib && cmake --build build_lib` succeeds (if library changed)
- [ ] `make jtag-gui` builds cleanly (if Qt GUI changed)
- [ ] Tested on hardware or Omnipy RT emulator (describe setup below, if applicable)
