# `isa` — Standalone `x86_64` & `aarch64` Encode / Decode / Disassemble Libraries

Freestanding Tess `0.2` libraries providing **machine-code encoding**, **decoding**, and **text disassembly** from a single declarative source of truth per architecture, alongside standalone, zero-allocation **C11 static and shared libraries** (`libx86_64` and `libaarch64`) with generated C11 headers (`x86_64.h`, `aarch64.h`).

## Documentation

- **[Tess Usage Guide](docs/tess-usage.md)** — adding `isa` to `package.tess`, encoding, decoding, streaming `Disassembler`, Intel/AT&T and ARM UAL formatting, and `native`/`wasm32` usage.
- **[C / C++ Usage Guide](docs/c-usage.md)** — building and linking `libx86_64` and `libaarch64` (`.a`/`.so`/`.dylib`), caller-owned zero-alloc instruction buffers, full C11 examples, and flags/error reference.

## Highlights

- **Single source of truth per ISA:**
  - `src/x86_64/table.tess` — declarative `EncodingDesc` table (inspired by `kubkon/zig-dis-x86_64`) driving `encode`, `decode`, and Intel/AT&T `format` across GP 8/16/32/64-bit, REX/ModRM/SIB/RIP-rel, CMOVcc/SETcc/Jcc, shifts/bitops, POPCNT/LZCNT/TZCNT/CRC32/MOVBE, VEX BMI1/BMI2, atomics/`LOCK`/fences, CET/traps/syscalls, and SSE/SSE2/SSE3/SSSE3/SSE4.1/SSE4.2 scalar & 128-bit vector instructions.
  - `src/aarch64/table.tess` & `src/aarch64/bits.tess` — bitpacked 32-bit A64 hardware layouts (mirroring Zig's `arch/aarch64/bits.zig`), exact ARMv8-A logical bitmask & FP8 immediate codecs, and ARM UAL alias disassembly across GP immediate/register, branches/exceptions/system/barriers, literal/pair/single/unscaled/pre/post/reg-offset loads & stores, LL/SC exclusives, ARMv8.1 LSE atomics, scalar FP, and AdvSIMD (NEON).
- **Zero dynamic allocation & freestanding:** Core codecs compile and pass all tests on both `native` and `wasm32`.
- **Standalone C11 ABI (`libx86_64` & `libaarch64`):** Emitted via `tess build libs` with clean `x86_64_*` / `aarch64_*` symbols and zero symbol collisions when both static libraries are linked into the same C/C++/Rust/Tess binary.

## Build & Verification

```sh
# List all build steps
tess build --list-steps

# Build libx86_64 (.a/.so + x86_64.h) and libaarch64 (.a/.so + aarch64.h)
tess build libs -Dmode=release-safe

# Run full verification suite (libs, native tests, wasm32 tests, GNU+LLVM differential oracles, C11 static/shared consumer, fmt-check)
tess build
```
