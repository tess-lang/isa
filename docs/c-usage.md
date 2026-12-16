# Using `libx86_64` and `libaarch64` from C / C++

`isa` publishes two standalone, zero-allocation C11 libraries with generated headers:

- **`libx86_64`** (`libx86_64.a` / `libx86_64.so` / `libx86_64.dylib` + `x86_64.h`)
- **`libaarch64`** (`libaarch64.a` / `libaarch64.so` / `libaarch64.dylib` + `aarch64.h`)

Both libraries expose plain C11 symbols (`x86_64_*` and `aarch64_*`), perform **zero dynamic heap allocations**, are thread-safe when callers supply per-thread instruction buffers, and have **zero symbol collisions** when both static or shared libraries are linked into the same binary.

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

## 2. Linking into a C11 / C++ Project

### Static linking (single or both ISAs)

```sh
cc -std=c11 -Wall -Wextra -Werror \
    -I isa/tess-out/include \
    app.c \
    isa/tess-out/lib/libx86_64.a \
    isa/tess-out/lib/libaarch64.a \
    -lm -lpthread -o app
```

### Shared linking (Linux / macOS)

```sh
cc -std=c11 -Wall -Wextra -Werror \
    -I isa/tess-out/include \
    app.c \
    isa/tess-out/lib/libx86_64.so \
    isa/tess-out/lib/libaarch64.so \
    -Wl,-rpath,isa/tess-out/lib \
    -lm -lpthread -o app
```

---

## 3. Caller-Owned Opaque Instruction Buffers

To avoid heap allocation and keep the ABI stable across compiler versions, decoded and constructed instructions live in a small caller-provided buffer (`void*`). Query the required size and alignment at runtime (both fit comfortably in a 256-byte, 16-byte-aligned stack buffer):

```c
#include <stdint.h>
#include <assert.h>
#include "x86_64.h"

_Alignas(16) uint8_t inst_buf[256];
assert(x86_64_inst_size() <= sizeof(inst_buf));
x86_64_inst_reset(inst_buf);
```

---

## 4. `libx86_64` C11 Example

### One-shot & Streaming Disassembly, Inspection, and Encoding

```c
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "x86_64.h"

int main(void) {
    /* 1. One-shot disassembly loop over a machine-code stream */
    uint8_t code[] = {
        0x55,                         /* push rbp */
        0x48, 0x89, 0xE5,             /* mov rbp, rsp */
        0x48, 0x8D, 0x05, 0x34, 0x12, 0x00, 0x00, /* lea rax, [rip + 0x1234] */
        0x5D,                         /* pop rbp */
        0xC3                          /* ret */
    };

    uint64_t rip = 0x401000;
    size_t off = 0;
    uint8_t text[128];

    while (off < sizeof(code)) {
        uint64_t text_len = 0;
        /* flags = 0x2: resolve relative targets using rip; bit 0 = 0 (Intel syntax) */
        int32_t n = x86_64_disasm_one(
            code + off, sizeof(code) - off,
            rip + off, 0x2,
            text, sizeof(text), &text_len
        );
        if (n < 0) {
            fprintf(stderr, "decode error %d at +0x%zx\n", n, off);
            return 1;
        }
        printf("0x%llx: %s\n", (unsigned long long)(rip + off), (const char*)text);
        off += (size_t)n;
    }

    /* 2. Decode -> inspect -> format (Intel & AT&T) -> re-encode */
    _Alignas(16) uint8_t inst[256];
    uint8_t mov_bytes[3] = { 0x48, 0x89, 0xC3 }; /* mov rbx, rax */
    int32_t consumed = x86_64_decode(mov_bytes, sizeof(mov_bytes), inst);
    if (consumed != 3) return 2;

    printf("mnemonic=%s op0=%s op1=%s\n",
        (const char*)x86_64_tag_name(x86_64_inst_tag(inst)),
        (const char*)x86_64_reg_name(x86_64_inst_operand_reg(inst, 0)),
        (const char*)x86_64_reg_name(x86_64_inst_operand_reg(inst, 1)));

    x86_64_format(inst, 0, 3, 1 /* AT&T */, text, sizeof(text));
    printf("AT&T: %s\n", (const char*)text); /* mov %rax, %rbx */

    /* 3. Construct `lea rax, [rip + 0x1234]` and encode */
    x86_64_inst_reset(inst);
    x86_64_inst_set_tag(inst, 5 /* .lea */);
    x86_64_inst_add_reg(inst, 0 /* .rax */);
    x86_64_inst_add_mem(inst, 0 /* .none */, 84 /* .rip */, 0xFF, 1, 0x1234, 0xFF, 0);

    uint8_t out[15];
    int32_t elen = x86_64_encode(inst, out, sizeof(out));
    printf("encoded %d bytes\n", elen);
    return 0;
}
```

### `libx86_64` Reference

- **Format `flags` bitmask** (`x86_64_format`, `x86_64_disasm_one`):
  - `1u << 0` — AT&T syntax (`0` = Intel syntax)
  - `1u << 1` — resolve relative branch targets using `rip`
  - `1u << 2` — omit `0x` hex prefix
  - `1u << 3` — uppercase hexadecimal digits
- **Operand kinds** (`x86_64_inst_operand_kind`): `0 = none`, `1 = reg`, `2 = mem`, `3 = imm`, `4 = rel`.
- **Absent register sentinel**: `0xFF` (for optional `base`, `index`, or `seg` in `x86_64_inst_add_mem` and `x86_64_inst_operand_mem_*`).
- **Memory size enum** (`size` parameter): `0 = none`, `1 = byte`, `2 = word`, `3 = dword`, `4 = qword`, `5 = xmmword`.
- **Return values**:
  - `x86_64_decode` / `x86_64_encode` / `x86_64_disasm_one`: positive byte count (`1..15`) on success; negative error code on failure (`-100` for null required pointer; `-1..-8` map to `DecodeError` / `EncodeError`).

---

## 5. `libaarch64` C11 Example

```c
#include <stdint.h>
#include <stdio.h>
#include "aarch64.h"

int main(void) {
    /* 1. One-shot disassembly of 32-bit A64 words */
    uint32_t words[] = {
        0xA9BF7BFDu, /* stp x29, x30, [sp, #-16]! */
        0x910003FDu, /* mov x29, sp */
        0x9100A820u, /* add x0, x1, #0x2a */
        0xA8C17BFDu, /* ldp x29, x30, [sp], #16 */
        0xD65F03C0u  /* ret */
    };

    uint8_t text[128];
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
        int32_t n = aarch64_disasm_word(words[i], 0x10000 + i * 4, 0x2, text, sizeof(text));
        if (n < 0) return 1;
        printf("0x%llx: %s\n", (unsigned long long)(0x10000 + i * 4), (const char*)text);
    }

    /* 2. Decode -> inspect -> re-encode */
    _Alignas(16) uint8_t inst[256];
    if (aarch64_decode(0x9100A820u, inst) != 0) return 2;
    printf("op=%s rd=%s rn=%s imm=%lld\n",
        (const char*)aarch64_op_name(aarch64_inst_op(inst)),
        (const char*)aarch64_reg_name(aarch64_inst_rd(inst)),
        (const char*)aarch64_reg_name(aarch64_inst_rn(inst)),
        (long long)aarch64_inst_imm(inst));

    uint32_t encoded_word = 0;
    if (aarch64_encode(inst, &encoded_word) != 0) return 3;
    printf("re-encoded: 0x%08x\n", encoded_word);

    /* 3. Construct `ret` (`x30` = 30) and encode as 4 LE bytes */
    aarch64_inst_reset(inst);
    aarch64_inst_set_op(inst, 26 /* .ret */);
    aarch64_inst_set_rn(inst, 30 /* .x30 */);
    uint8_t out4[4];
    if (aarch64_encode_bytes(inst, out4, sizeof(out4)) != 4) return 4;

    /* 4. ARMv8-A logical bitmask immediate codec */
    uint32_t packed = 0;
    if (aarch64_encode_bitmask_imm(0x00FF00FF00FF00FFull, 1, &packed)) {
        uint64_t val = 0;
        aarch64_decode_bitmask_imm(
            (uint8_t)((packed >> 12) & 1u),
            (uint8_t)((packed >> 6) & 63u),
            (uint8_t)(packed & 63u),
            1, &val
        );
        printf("bitmask round-trip: 0x%016llx\n", (unsigned long long)val);
    }
    return 0;
}
```

### `libaarch64` Reference

- **Format `flags` bitmask** (`aarch64_format`, `aarch64_disasm_word`):
  - `1u << 0` — disable ARM UAL aliases (`0` = canonical aliases enabled)
  - `1u << 1` — resolve PC-relative targets (`b`/`bl`/`b.cond`/`cbz`/`adr`/`adrp`/`ldr` literal) using `pc`
  - `1u << 2` — uppercase hexadecimal digits
- **Addressing modes** (`aarch64_inst_addr_mode` / `aarch64_inst_set_addr_mode`):
  `0 = uoff`, `1 = unscaled`, `2 = pre`, `3 = post`, `4 = reg_off`, `5 = signed_off`, `6 = literal`.
- **Vector arrangements** (`aarch64_inst_arr` / `aarch64_inst_set_arr`):
  `0 = none`, `1 = 8b`, `2 = 16b`, `3 = 4h`, `4 = 8h`, `5 = 2s`, `6 = 4s`, `7 = 1d`, `8 = 2d`.
- **Return values**:
  - `aarch64_decode` / `aarch64_encode`: `0` on success, negative error code on failure (`-100` for null pointer).
  - `aarch64_decode_bytes` / `aarch64_encode_bytes`: `4` on success, negative error code on failure.
  - `aarch64_format` / `aarch64_disasm_word`: formatted byte count (excluding NUL) on success, negative error code on failure.

See [test/c_consumer.c](../test/c_consumer.c) for a complete runnable C11 test program compiled with `-std=c11 -Wall -Wextra -Werror`.
