# Using `libx86_64` and `libaarch64` from C / C++

`isa` publishes two standalone, zero-allocation C11 libraries with generated C11/C++17 headers:

- **`libx86_64`** (`libx86_64.a` / `libx86_64.so` / `libx86_64.dylib` + `x86_64.h`)
- **`libaarch64`** (`libaarch64.a` / `libaarch64.so` / `libaarch64.dylib` + `aarch64.h`)

Both libraries expose typed opaque instruction handles (`X86_64Inst*`, `Aarch64Inst*`), fixed-width C11 enum constants (`X86_64_TAG_*`, `X86_64_REG_*`, `AARCH64_OP_*`, `AARCH64_REG_*`, ...), `const`-qualified inputs and `const char*` strings, perform **zero dynamic heap allocations**, are thread-safe when callers supply per-thread instruction buffers, and have **zero symbol or typedef collisions** when both headers and libraries are used in the same C11 or C++17 translation unit.

---

## 1. Building the Libraries & Headers

From the `isa/` directory:

```sh
tess build libs -Dmode=release-safe
```

Artifacts are emitted to:
- `tess-out/include/x86_64.h`
- `tess-out/include/aarch64.h`
- `tess-out/lib/libx86_64.a` and `tess-out/lib/libx86_64.so` (`.dylib` on macOS, `x86_64.lib` on Windows)
- `tess-out/lib/libaarch64.a` and `tess-out/lib/libaarch64.so` (`.dylib` on macOS, `aarch64.lib` on Windows)

---

## 2. Linking into a C11 / C++17 Project

### Static linking (single or both ISAs)

```sh
cc -std=c11 -Wall -Wextra -Werror -Wpedantic \
    -I isa/tess-out/include \
    app.c \
    isa/tess-out/lib/libx86_64.a \
    isa/tess-out/lib/libaarch64.a \
    -lm -lpthread -o app
```

### Shared linking (Linux / macOS)

```sh
cc -std=c11 -Wall -Wextra -Werror -Wpedantic \
    -I isa/tess-out/include \
    app.c \
    isa/tess-out/lib/libx86_64.so \
    isa/tess-out/lib/libaarch64.so \
    -Wl,-rpath,isa/tess-out/lib \
    -lm -lpthread -o app
```

---

## 3. Caller-Owned Opaque Instruction Buffers

To avoid heap allocation and keep the ABI stable across compiler versions, decoded and constructed instructions live in a caller-provided buffer accessed through a distinct opaque pointer (`X86_64Inst*` or `Aarch64Inst*`). Query the required size and alignment at runtime (both fit comfortably in a 256-byte, 16-byte-aligned stack buffer):

```c
#include <assert.h>
#include <stdint.h>
#include "x86_64.h"

_Alignas(16) uint8_t storage[256];
assert(x86_64_inst_size() <= sizeof(storage));
X86_64Inst* inst = (X86_64Inst*)storage;
x86_64_inst_reset(inst);
```

---

## 4. `libx86_64` C11 Example

### One-shot & Streaming Disassembly, Inspection, and Encoding

```c
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "x86_64.h"

int main(void) {
    /* 1. One-shot disassembly loop over a machine-code stream */
    const uint8_t code[] = {
        0x55,                         /* push rbp */
        0x48, 0x89, 0xE5,             /* mov rbp, rsp */
        0x48, 0x8D, 0x05, 0x34, 0x12, 0x00, 0x00, /* lea rax, [rip + 0x1234] */
        0x5D,                         /* pop rbp */
        0xC3                          /* ret */
    };

    uint64_t rip = 0x401000;
    size_t off = 0;
    char text[128];

    while (off < sizeof(code)) {
        uint64_t text_len = 0;
        int32_t n = x86_64_disasm_one(
            code + off, sizeof(code) - off,
            rip + off, X86_64_FORMAT_FLAGS_RESOLVE_RIP,
            text, sizeof(text), &text_len
        );
        if (n < 0) {
            fprintf(stderr, "decode error %d at +0x%zx\n", n, off);
            return 1;
        }
        printf("0x%llx: %s\n", (unsigned long long)(rip + off), text);
        off += (size_t)n;
    }

    /* 2. Decode -> inspect -> format (Intel & AT&T) -> re-encode */
    _Alignas(16) uint8_t storage[256];
    X86_64Inst* inst = (X86_64Inst*)storage;
    const uint8_t mov_bytes[3] = { 0x48, 0x89, 0xC3 }; /* mov rbx, rax */
    int32_t consumed = x86_64_decode(mov_bytes, sizeof(mov_bytes), inst);
    if (consumed != 3) return 2;

    printf("mnemonic=%s op0=%s op1=%s\n",
        x86_64_tag_name(x86_64_inst_tag(inst)),
        x86_64_reg_name(x86_64_inst_operand_reg(inst, 0)),
        x86_64_reg_name(x86_64_inst_operand_reg(inst, 1)));

    x86_64_format(inst, 0, 3, X86_64_FORMAT_FLAGS_ATT, text, sizeof(text));
    printf("AT&T: %s\n", text); /* mov %rax, %rbx */

    /* 3. Construct `lea rax, [rip + 0x1234]` and encode */
    x86_64_inst_reset(inst);
    x86_64_inst_set_tag(inst, X86_64_TAG_LEA);
    x86_64_inst_add_reg(inst, X86_64_REG_RAX);
    x86_64_inst_add_mem(inst, X86_64_MEM_SIZE_NONE, X86_64_REG_RIP, 0xFF, 1, 0x1234, 0xFF, false);

    uint8_t out[15];
    int32_t elen = x86_64_encode(inst, out, sizeof(out));
    printf("encoded %d bytes\n", elen);
    return 0;
}
```

### `libx86_64` Reference

- **`X86_64FormatFlags` bitmask** (`x86_64_format`, `x86_64_disasm_one`):
  - `X86_64_FORMAT_FLAGS_NONE` (`0`) — default Intel syntax
  - `X86_64_FORMAT_FLAGS_ATT` (`1`) — AT&T syntax
  - `X86_64_FORMAT_FLAGS_RESOLVE_RIP` (`2`) — resolve relative branch targets using `rip`
  - `X86_64_FORMAT_FLAGS_NO_HEX_PREFIX` (`4`) — omit `0x` hex prefix
  - `X86_64_FORMAT_FLAGS_UPPERCASE_HEX` (`8`) — uppercase hexadecimal digits
- **Enums in `x86_64.h`**: `X86_64Tag` (`X86_64_TAG_*`), `X86_64Reg` (`X86_64_REG_*`), `X86_64OperandKind` (`X86_64_OPERAND_KIND_*`), and `X86_64MemSize` (`X86_64_MEM_SIZE_*`).
- **Absent register sentinel**: `0xFF` (for optional `base`, `index`, or `seg` in `x86_64_inst_add_mem` and `x86_64_inst_operand_mem_*`).
- **Return values**:
  - `x86_64_decode` / `x86_64_encode` / `x86_64_disasm_one`: positive byte count (`1..15`) on success; negative error code on failure (`-100` for null required pointer; `-1..-8` map to `DecodeError` / `EncodeError`).

---

## 5. `libaarch64` C11 Example

```c
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "aarch64.h"

int main(void) {
    /* 1. One-shot disassembly of 32-bit A64 words */
    const uint32_t words[] = {
        0xA9BF7BFDu, /* stp x29, x30, [sp, #-16]! */
        0x910003FDu, /* mov x29, sp */
        0x9100A820u, /* add x0, x1, #0x2a */
        0xA8C17BFDu, /* ldp x29, x30, [sp], #16 */
        0xD65F03C0u  /* ret */
    };

    char text[128];
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
        int32_t n = aarch64_disasm_word(
            words[i], 0x10000 + i * 4, AARCH64_FORMAT_FLAGS_RESOLVE_PC,
            text, sizeof(text)
        );
        if (n < 0) return 1;
        printf("0x%llx: %s\n", (unsigned long long)(0x10000 + i * 4), text);
    }

    /* 2. Decode -> inspect -> re-encode */
    _Alignas(16) uint8_t storage[256];
    Aarch64Inst* inst = (Aarch64Inst*)storage;
    if (aarch64_decode(0x9100A820u, inst) != 0) return 2;
    printf("op=%s rd=%s rn=%s imm=%lld\n",
        aarch64_op_name(aarch64_inst_op(inst)),
        aarch64_reg_name(aarch64_inst_rd(inst)),
        aarch64_reg_name(aarch64_inst_rn(inst)),
        (long long)aarch64_inst_imm(inst));

    uint32_t encoded_word = 0;
    if (aarch64_encode(inst, &encoded_word) != 0) return 3;
    printf("re-encoded: 0x%08x\n", encoded_word);

    /* 3. Construct `ret` and encode as 4 LE bytes */
    aarch64_inst_reset(inst);
    aarch64_inst_set_op(inst, AARCH64_OP_RET);
    aarch64_inst_set_rn(inst, AARCH64_REG_X30);
    uint8_t out4[4];
    if (aarch64_encode_bytes(inst, out4, sizeof(out4)) != 4) return 4;

    /* 4. ARMv8-A logical bitmask immediate codec */
    uint32_t packed = 0;
    if (aarch64_encode_bitmask_imm(0x00FF00FF00FF00FFull, true, &packed)) {
        uint64_t val = 0;
        aarch64_decode_bitmask_imm(
            (uint8_t)((packed >> 12) & 1u),
            (uint8_t)((packed >> 6) & 63u),
            (uint8_t)(packed & 63u),
            true, &val
        );
        printf("bitmask round-trip: 0x%016llx\n", (unsigned long long)val);
    }
    return 0;
}
```

### `libaarch64` Reference

- **`Aarch64FormatFlags` bitmask** (`aarch64_format`, `aarch64_disasm_word`):
  - `AARCH64_FORMAT_FLAGS_NONE` (`0`) — canonical ARM UAL aliases enabled
  - `AARCH64_FORMAT_FLAGS_NO_ALIASES` (`1`) — disable ARM UAL aliases
  - `AARCH64_FORMAT_FLAGS_RESOLVE_PC` (`2`) — resolve PC-relative targets (`b`/`bl`/`b.cond`/`cbz`/`adr`/`adrp`/`ldr` literal) using `pc`
  - `AARCH64_FORMAT_FLAGS_UPPERCASE_HEX` (`4`) — uppercase hexadecimal digits
- **Enums in `aarch64.h`**: `Aarch64Op` (`AARCH64_OP_*`), `Aarch64Reg` (`AARCH64_REG_*`), `Aarch64Cond` (`AARCH64_COND_*`), `Aarch64AddrMode` (`AARCH64_ADDR_MODE_*`), and `Aarch64Arrangement` (`AARCH64_ARRANGEMENT_*`).
- **Return values**:
  - `aarch64_decode` / `aarch64_encode`: `0` on success, negative error code on failure (`-100` for null pointer).
  - `aarch64_decode_bytes` / `aarch64_encode_bytes`: `4` on success, negative error code on failure.
  - `aarch64_format` / `aarch64_disasm_word`: formatted byte count (excluding NUL) on success, negative error code on failure.

See [test/c_consumer.c](../test/c_consumer.c) for a complete runnable C11 test program compiled with `-std=c11 -Wall -Wextra -Werror -Wpedantic` (and verified under C++17).
