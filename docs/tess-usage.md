# Using `isa` from Tess

`isa` is a freestanding, zero-allocation Tess `0.2` package providing single-source-of-truth machine-code **encoding**, **decoding**, and **text disassembly** for `x86_64` and `aarch64`. Because the core codecs require no heap allocator and no OS/libc calls, they compile and run identically on both `native` and `wasm32` targets.

---

## 1. Adding `isa` as a Package Dependency

In your project's `package.tess`, add `isa` as either a local path or a hash-pinned git dependency:

```tess
{
    .name = "my_compiler"
    .version = "0.1.0"
    .src = "src"
    .entry = "src/main.tess"
    .target = "native"
    .deps = {
        .isa = "../isa"
        ;; Or pin from git:
        ;; .isa = { .git = "https://github.com/tess-lang/isa.git", .tag = "v0.1.0", .hash = "sha256-..." }
    }
}
```

Import either architecture module (or both) via `/isa/x86_64` and `/isa/aarch64`:

```tess
x86 = /isa/x86_64
a64 = /isa/aarch64
```

---

## 2. `x86_64` Usage

### Constructing & Encoding Instructions

Build instructions with `Instruction.zero`, `Instruction.unary`, `Instruction.binary`, `Instruction.ternary`, or struct literals, and encode to `EncodedBytes` (`1..15` bytes) or directly into a caller-provided slice with `encodeInto`:

```tess
x86 = /isa/x86_64

private regOp = fun r: x86/Register -> x86/Operand. x86/Operand{ .reg = r }
private immOp = fun v: I64 -> x86/Operand. x86/Operand{ .imm = v }
private memOp = fun m: x86/Mem -> x86/Operand. x86/Operand{ .mem = m }

public encodePrologue = fun dst: ptr $R slice U8 -> USize
    with [/mem/Write R, /ctrl/Err].
        pos = local USize 0

        ;; push rbp
        ix0 = x86/Instruction.unary .push (regOp .rbp)
        n0 = (x86/encodeInto dst[pos ..< dst.len] ix0).unwrap () catch /ctrl/fail 'Encode "push failed"
        pos <- pos + USize n0

        ;; mov rbp, rsp
        ix1 = x86/Instruction.binary .mov (regOp .rbp) (regOp .rsp)
        n1 = (x86/encodeInto dst[pos ..< dst.len] ix1).unwrap () catch /ctrl/fail 'Encode "mov failed"
        pos <- pos + USize n1

        ;; lea rax, [rip + 0x1234]
        ix2 = x86/Instruction.binary .lea (regOp .rax) (memOp (x86/Mem.ripRel .none 0x1234))
        n2 = (x86/encodeInto dst[pos ..< dst.len] ix2).unwrap () catch /ctrl/fail 'Encode "lea failed"
        pos <- pos + USize n2

        ;; lock cmpxchg dword ptr [rdi], esi
        cas_mem = x86/Mem.baseDisp .dword .rdi 0
        ix3 = (x86/Instruction.binary .cmpxchg (memOp cas_mem) (regOp .esi)).withPrefix x86/bits/PFX_LOCK
        n3 = (x86/encodeInto dst[pos ..< dst.len] ix3).unwrap () catch /ctrl/fail 'Encode "cmpxchg failed"
        pos <- pos + USize n3

        pos
```

Memory addressing helpers on `x86/Mem`:
- `x86/Mem.baseDisp size base disp` — `[base + disp]` (automatically handles `rsp`/`r12` SIB and `rbp`/`r13` zero-displacement encoding)
- `x86/Mem.ripRel size disp` — `[rip + disp]`
- `x86/Mem.sib size base index scale disp` — `[base + index*scale + disp]` (`scale` in `{1, 2, 4, 8}`)

### Decoding & Streaming Disassembly

Decode a single instruction with `x86/decode`, or iterate through a code buffer with `x86/disassembler` (inspired by `kubkon/zig-dis-x86_64`):

```tess
x86 = /isa/x86_64

public dumpX86 = fun code: ptr $R slice U8, base_rip: U64 -> ()
    with [/mem/Read R, /io/Out 'Stdout].
        dis = local x86/disassembler code base_rip
        while dis.next () is val res.
            match res.
                .error _ => do
                    /io/writeLine 'Stdout "<invalid>"
                    break
                .okay item => do
                    opts = x86/FormatOptions{
                        .syntax = .intel
                        .rip = item.rip
                        .inst_len = item.len
                    }
                    x86/formatWith 'Stdout item.inst opts
                    /io/writeByte 'Stdout '\n'
```

### Formatting Options & Zero-Alloc Buffer Formatting

- `x86/format Tag ix` — formats into any `/io/Out Tag` stream in Intel syntax.
- `x86/formatWith Tag ix opts` — supports:
  - `.syntax = .intel` (default) or `.att`
  - `.rip = opt U64` + `.inst_len = U8` (resolves relative `jmp`/`jcc`/`call` targets to absolute addresses)
  - `.hex_prefix = Bool` (default `true`)
  - `.uppercase_hex = Bool` (default `false`)
- `x86/formatToSlice buf ix opts -> USize` — formats directly into a stack/caller slice with zero heap allocations.
- `x86/fmt/inst_format` — `/io/Format` instance for `x86/Instruction` (usable with `use x86/fmt/inst_format`).

---

## 3. `aarch64` Usage

### Constructing & Encoding Instructions

AArch64 instructions always encode to a fixed 32-bit little-endian word (`U32`):

```tess
a64 = /isa/aarch64

public emitAddRet = fun dst: ptr $R slice U8 -> USize
    with [/mem/Write R, /ctrl/Err].
        pos = local USize 0

        ;; stp x29, x30, [sp, #-16]!
        ix0 = a64/Instruction{
            .op = .stp
            .rd = .x29
            .rm = .x30
            .rn = .sp
            .imm = -16
            .addr_mode = .pre
        }
        ;; add x0, x0, x1
        ix1 = a64/Instruction{ .op = .add_reg, .rd = .x0, .rn = .x0, .rm = .x1 }
        ;; fadd v0.4s, v1.4s, v2.4s
        ix2 = a64/Instruction{ .op = .fadd_vec, .rd = .v0, .rn = .v1, .rm = .v2, .arr = .s4 }
        ;; ldp x29, x30, [sp], #16
        ix3 = a64/Instruction{
            .op = .ldp
            .rd = .x29
            .rm = .x30
            .rn = .sp
            .imm = 16
            .addr_mode = .post
        }
        ;; ret
        ix4 = a64/Instruction.ret .x30

        seq = local [ix0, ix1, ix2, ix3, ix4]
        i = local USize 0
        while i < 5.
            n = (a64/encodeBytes dst[pos ..< dst.len] seq[i]).unwrap () catch /ctrl/fail 'Encode "a64 encode failed"
            pos <- pos + USize n
            i <- i + 1
        pos
```

Convenience alias constructors on `a64/Instruction`:
- `Instruction.nop ()`, `Instruction.ret rn`
- `Instruction.movReg rd rm` (selects `add rd, rm, #0` for `sp`/`wsp` and `orr rd, xzr/wzr, rm` otherwise)
- `Instruction.cmpImm rn imm`, `Instruction.cmpReg rn rm`
- `Instruction.mul rd rn rm`
- `Instruction.cset rd cond`
- `Instruction.lslImm rd rn shift`, `Instruction.lsrImm rd rn shift`, `Instruction.asrImm rd rn shift`

### Decoding, Streaming Disassembly & UAL Aliases

Decode a single 32-bit word with `a64/decode`, 4 LE bytes with `a64/decodeBytes`, or iterate over a byte buffer with `a64/disassembler`:

```tess
a64 = /isa/aarch64

public dumpA64 = fun code: ptr $R slice U8, base_pc: U64 -> ()
    with [/mem/Read R, /io/Out 'Stdout].
        dis = local a64/disassembler code base_pc
        while dis.next () is val res.
            match res.
                .error _ => do
                    /io/writeLine 'Stdout "<invalid>"
                    break
                .okay item => do
                    opts = a64/FormatOptions{
                        .pc = item.pc
                        .use_aliases = true
                    }
                    a64/formatWith 'Stdout item.inst opts
                    /io/writeByte 'Stdout '\n'
```

Set `.use_aliases = false` in `a64/FormatOptions` to print canonical base mnemonics (`subs xzr, ...`, `csinc ...`, `ubfm ...`, `ldaddl ..., xzr, [...]`) instead of ARM UAL aliases (`cmp`, `cset`, `lsl`, `staddl`).

### Immediate Codecs (`aarch64/bits`)

- `a64/bits/encodeBitmaskImm val is_64 -> opt BitmaskImm` & `a64/bits/decodeBitmaskImm n immr imms is_64 -> opt U64` — exact ARMv8-A logical immediate codec (`and`/`orr`/`eor`/`ands` immediate).
- `a64/bits/encodeFpImm8 f64_val -> opt U8` & `a64/bits/decodeFpImm8 imm8 -> F64` — exact ARMv8-A 8-bit FP immediate codec (`fmov Sd/Dd, #imm`).

---

## 4. Handling Errors

Both ISAs return `/ctrl/Result EncodeError ...` and `/ctrl/Result DecodeError ...` with zero panics or exceptions:
- Match explicitly on `.okay v` / `.error e`, or call `.unwrap ()` inside a handler catching `/ctrl/Unwind EncodeError` / `/ctrl/Unwind DecodeError`.
- Invalid inputs (truncated streams, >15-byte x86_64 sequences, high-8 registers mixed with REX, misaligned AArch64 branch/load offsets, unencodable bitmask immediates) always return typed `.error` values cleanly.
