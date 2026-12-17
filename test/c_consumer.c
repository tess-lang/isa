/* Strict C11 consumer linking BOTH standalone libx86_64 and libaarch64 simultaneously. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "x86_64.h"
#include "aarch64.h"

static int check_x86_64(void) {
    if (strcmp(x86_64_version(), "0.1.0") != 0) return 1;
    uint64_t sz = x86_64_inst_size();
    uint64_t al = x86_64_inst_align();
    if (sz == 0 || sz > 256 || al == 0) return 2;

    /* Zero-allocation stack storage for decoded/constructed instruction. */
    _Alignas(16) uint8_t inst_storage[256];
    memset(inst_storage, 0, sizeof(inst_storage));
    X86_64Inst* inst = (X86_64Inst*)inst_storage;
    x86_64_inst_reset(inst);

    /* Decode `mov rbx, rax` (48 89 c3) */
    const uint8_t mov_bytes[3] = { 0x48, 0x89, 0xC3 };
    int32_t consumed = x86_64_decode(mov_bytes, sizeof(mov_bytes), inst);
    if (consumed != 3) return 3;
    if (x86_64_inst_tag(inst) != X86_64_TAG_MOV) return 4;
    if (strcmp(x86_64_tag_name(x86_64_inst_tag(inst)), "mov") != 0) return 4;
    if (x86_64_inst_operand_count(inst) != 2) return 5;
    if (x86_64_inst_operand_kind(inst, 0) != X86_64_OPERAND_KIND_REG) return 5;
    if (x86_64_inst_operand_reg(inst, 0) != X86_64_REG_RBX) return 6;
    if (strcmp(x86_64_reg_name(x86_64_inst_operand_reg(inst, 0)), "rbx") != 0) return 6;
    if (x86_64_inst_operand_reg(inst, 1) != X86_64_REG_RAX) return 7;
    if (strcmp(x86_64_reg_name(x86_64_inst_operand_reg(inst, 1)), "rax") != 0) return 7;

    /* Format Intel & AT&T */
    char text[128];
    int32_t tlen = x86_64_format(inst, 0, 3, X86_64_FORMAT_FLAGS_NONE, text, sizeof(text));
    if (tlen <= 0 || strcmp(text, "mov rbx, rax") != 0) return 8;
    int32_t tlen_att = x86_64_format(inst, 0, 3, X86_64_FORMAT_FLAGS_ATT, text, sizeof(text));
    if (tlen_att <= 0 || strcmp(text, "mov %rax, %rbx") != 0) return 9;

    /* Re-encode and verify byte-for-byte identity */
    uint8_t out_bytes[16];
    int32_t elen = x86_64_encode(inst, out_bytes, sizeof(out_bytes));
    if (elen != 3 || memcmp(out_bytes, mov_bytes, 3) != 0) return 10;

    /* Construct `lea rax, [rip + 0x1234]` from scratch via C API */
    x86_64_inst_reset(inst);
    if (!x86_64_inst_set_tag(inst, X86_64_TAG_LEA)) return 11;
    if (!x86_64_inst_add_reg(inst, X86_64_REG_RAX)) return 12;
    if (!x86_64_inst_add_mem(inst, X86_64_MEM_SIZE_NONE, X86_64_REG_RIP, 0xFF, 1, 0x1234, 0xFF, false)) return 13;
    elen = x86_64_encode(inst, out_bytes, sizeof(out_bytes));
    const uint8_t want_lea[7] = { 0x48, 0x8D, 0x05, 0x34, 0x12, 0x00, 0x00 };
    if (elen != 7 || memcmp(out_bytes, want_lea, 7) != 0) return 14;

    /* One-shot disasm helper */
    uint64_t out_len = 0;
    int32_t dlen = x86_64_disasm_one(
        want_lea, sizeof(want_lea), 0x1000, X86_64_FORMAT_FLAGS_NONE,
        text, sizeof(text), &out_len
    );
    if (dlen != 7 || out_len == 0 || strcmp(text, "lea rax, [rip + 0x1234]") != 0) return 15;

    return 0;
}

static int check_aarch64(void) {
    if (strcmp(aarch64_version(), "0.1.0") != 0) return 21;
    uint64_t sz = aarch64_inst_size();
    uint64_t al = aarch64_inst_align();
    if (sz == 0 || sz > 256 || al == 0) return 22;

    _Alignas(16) uint8_t inst_storage[256];
    memset(inst_storage, 0, sizeof(inst_storage));
    Aarch64Inst* inst = (Aarch64Inst*)inst_storage;
    aarch64_inst_reset(inst);

    /* Decode `add x0, x1, #0x2a` (0x9100A820) */
    uint32_t add_word = 0x9100A820u;
    if (aarch64_decode(add_word, inst) != 0) return 23;
    if (aarch64_inst_op(inst) != AARCH64_OP_ADD_IMM) return 24;
    if (strcmp(aarch64_op_name(aarch64_inst_op(inst)), "add") != 0) return 24;
    if (aarch64_inst_rd(inst) != AARCH64_REG_X0) return 25;
    if (strcmp(aarch64_reg_name(aarch64_inst_rd(inst)), "x0") != 0) return 25;
    if (aarch64_inst_rn(inst) != AARCH64_REG_X1) return 26;
    if (strcmp(aarch64_reg_name(aarch64_inst_rn(inst)), "x1") != 0) return 26;
    if (aarch64_inst_imm(inst) != 42) return 27;

    /* Re-encode and verify exact 32-bit word identity */
    uint32_t reenc = 0;
    if (aarch64_encode(inst, &reenc) != 0 || reenc != add_word) return 28;

    /* Format and one-shot word disassembly */
    char text[128];
    int32_t tlen = aarch64_format(inst, 0, AARCH64_FORMAT_FLAGS_NONE, text, sizeof(text));
    if (tlen <= 0 || strcmp(text, "add x0, x1, #0x2a") != 0) return 29;

    /* One-shot disasm on `stp x29, x30, [sp, #-16]!` (0xA9BF7BFD) */
    tlen = aarch64_disasm_word(0xA9BF7BFDu, 0, AARCH64_FORMAT_FLAGS_NONE, text, sizeof(text));
    if (tlen <= 0 || strcmp(text, "stp x29, x30, [sp, #-16]!") != 0) return 30;

    /* Bitmask immediate C API round-trip */
    uint32_t packed = 0;
    if (!aarch64_encode_bitmask_imm(0x00FF00FF00FF00FFull, true, &packed)) return 31;
    uint64_t decoded_bm = 0;
    if (!aarch64_decode_bitmask_imm(
            (uint8_t)((packed >> 12) & 1u),
            (uint8_t)((packed >> 6) & 63u),
            (uint8_t)(packed & 63u),
            true,
            &decoded_bm)) {
        return 32;
    }
    if (decoded_bm != 0x00FF00FF00FF00FFull) return 33;

    /* Construct `ret` from scratch and encode bytes */
    aarch64_inst_reset(inst);
    if (!aarch64_inst_set_op(inst, AARCH64_OP_RET)) return 34;
    if (!aarch64_inst_set_rn(inst, AARCH64_REG_X30)) return 35;
    uint8_t ret_bytes[4] = { 0, 0, 0, 0 };
    if (aarch64_encode_bytes(inst, ret_bytes, sizeof(ret_bytes)) != 4) return 36;
    const uint8_t want_ret[4] = { 0xC0, 0x03, 0x5F, 0xD6 };
    if (memcmp(ret_bytes, want_ret, 4) != 0) return 37;

    return 0;
}

int main(void) {
    int rc = check_x86_64();
    if (rc != 0) {
        fprintf(stderr, "check_x86_64 failed with rc=%d\n", rc);
        return rc;
    }
    rc = check_aarch64();
    if (rc != 0) {
        fprintf(stderr, "check_aarch64 failed with rc=%d\n", rc);
        return rc;
    }
    puts("C11_DUAL_ISA_OK");
    return 0;
}
