#include "unicorn_test.h"
#ifndef _WIN32
#include <unistd.h>
#endif

const uint64_t code_start = 0x10000000;
const uint64_t code_len = 0x4000;

static void uc_common_setup(uc_engine **uc, uc_arch arch, uc_mode mode,
                            const char *code, uint64_t size)
{
    OK(uc_open(arch, mode, uc));
    OK(uc_mem_map(*uc, code_start, code_len, UC_PROT_ALL));
    OK(uc_mem_write(*uc, code_start, code, size));
}

static void test_mips_el_ori(void)
{
    uc_engine *uc;
    char code[] = "\x56\x34\x21\x34"; // ori $at, $at, 0x3456;
    int r_r1 = 0x6789;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_reg_write(uc, UC_MIPS_REG_1, &r_r1));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_1, &r_r1));

    TEST_CHECK(r_r1 == 0x77df);

    OK(uc_close(uc));
}

static void test_mips_eb_ori(void)
{
    uc_engine *uc;
    char code[] = "\x34\x21\x34\x56"; // ori $at, $at, 0x3456;
    int r_r1 = 0x6789;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_BIG_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_reg_write(uc, UC_MIPS_REG_1, &r_r1));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_1, &r_r1));

    TEST_CHECK(r_r1 == 0x77df);

    OK(uc_close(uc));
}

static void test_mips_stop_at_branch(void)
{
    uc_engine *uc;
    char code[] =
        "\x02\x00\x00\x08\x21\x10\x62\x00"; // j 0x8; addu $v0, $v1, $v0;
    int r_pc = 0x0;
    uint32_t v1 = 5;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN,
                    code, sizeof(code) - 1);

    OK(uc_reg_write(uc, UC_MIPS_REG_V1, &v1));
    // Execute one instruction with branch delay slot.
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 1));

    OK(uc_reg_read(uc, UC_MIPS_REG_PC, &r_pc));
    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v1));

    // Even if we just execute one instruction, the instruction in the
    // delay slot would also be executed.
    TEST_CHECK(r_pc == code_start + 0x8);
    TEST_CHECK(v1 == 0x5);

    OK(uc_close(uc));
}

static void test_mips_stop_at_delay_slot(void)
{
    uc_engine *uc;
    char code[] =
        "\x02\x00\x00\x08\x00\x00\x00\x00\x00\x00\x00\x00"; // j 0x8; nop;
    int r_pc = 0x0;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN,
                    code, sizeof(code) - 1);

    // Stop at the delay slot by design.
    OK(uc_emu_start(uc, code_start, code_start + 4, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_PC, &r_pc));

    // The branch instruction isn't committed and the PC is not updated.
    // Users is responsible to restart emulation at the branch instruction.
    TEST_CHECK(r_pc == code_start);

    OK(uc_close(uc));
}

static void test_mips_stop_delay_slot_from_qiling(void)
{
    uc_engine *uc;
    // 24 06 00 03          addiu                $a2, $zero, 3
    // 10 a6 00 79          beq                  $a1, $a2, 0x1e8
    // 30 42 00 fc          andi                 $v0, $v0, 0xfc
    // 10 40 00 32          beqz                 $v0, 0x47c8c90
    // 24 ab ff da          addiu                $t3, $a1, -0x26
    // 2d 62 00 02          sltiu                $v0, $t3, 2
    // 10 40 00 32          beqz                 $v0, 0x47c8c9c
    // 00 00 00 00          nop
    char code[] =
        "\x24\x06\x00\x03\x10\xa6\x00\x79\x30\x42\x00\xfc\x10\x40\x00\x32\x24"
        "\xab\xff\xda\x2d\x62\x00\x02\x10\x40\x00\x32\x00\x00\x00\x00";
    uint32_t r_pc = 0x0;
    uint32_t r_v0 = 0xff;
    uint32_t r_a1 = 0x3;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_BIG_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_reg_write(uc, UC_MIPS_REG_V0, &r_v0));
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &r_a1));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) + 16, 0, 2));

    OK(uc_reg_read(uc, UC_MIPS_REG_PC, &r_pc));
    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &r_v0));
    TEST_CHECK(r_pc == code_start + 4 + 0x1e8);
    TEST_CHECK(r_v0 == 0xfc);

    OK(uc_close(uc));
}

static void test_mips_lwx_exception_issue_1314(void)
{
    uc_engine *uc;
    char code[] = "\x0a\xc8\x79\x7e"; // lwx $t9, $t9($s3)
    int reg;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_mem_map(uc, 0x10000, 0x4000, UC_PROT_ALL));

    // Enable DSP
    // https://s3-eu-west-1.amazonaws.com/downloads-mips/documents/MD00090-2B-MIPS32PRA-AFP-06.02.pdf
    OK(uc_reg_read(uc, UC_MIPS_REG_CP0_STATUS, &reg));
    reg |= (1 << 24);
    OK(uc_reg_write(uc, UC_MIPS_REG_CP0_STATUS, &reg));

    reg = 0;
    OK(uc_reg_write(uc, UC_MIPS_REG_1, &reg));
    OK(uc_reg_write(uc, UC_MIPS_REG_T9, &reg));
    reg = LEINT32(0xdeadbeef);
    OK(uc_mem_write(uc, 0x10000, &reg, 4));
    reg = 0x10000;
    OK(uc_reg_write(uc, UC_MIPS_REG_S3, &reg));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_T9, &reg));

    TEST_CHECK(reg == 0xdeadbeef);

    OK(uc_close(uc));
}

static void test_mips_mips16(void)
{
    uc_engine *uc;
    char code[] = "\xC4\x6B\x49\xE3"; // li $v1, 0xC4;  addu $v0, $v1, $v0
    int r_v0 = 0x6789;
    int mips16_lowbit = 1;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_reg_write(uc, UC_MIPS_REG_V0, &r_v0));

    OK(uc_emu_start(uc, code_start | mips16_lowbit,
                    code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &r_v0));

    TEST_CHECK(r_v0 == 0x684D);

    OK(uc_close(uc));
}

static void test_mips_mips_fpr(void)
{
    uc_engine *uc;
    uint64_t r_f1;
    // ks.asm("li $t1, 0x42f6e979;mtc1 $t1, $f1")
    const char code[] = "\xf6\x42\x09\x3c\x79\xe9\x29\x35\x00\x08\x89\x44";
    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32, code, sizeof(code) - 1);

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_F1, (void *)&r_f1));

    TEST_CHECK(r_f1 = 0x42f6e979);

    OK(uc_close(uc));
}

static void test_mips_simple_coredump_2134(void)
{
    uc_engine *uc;
    const char code[] = "\x25\xc8\x80\x03\x25\x78\xe0\x03\x09\xf8\x20\x03\x10\x00\x18\x24";
    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32, code, sizeof(code) - 1);

    uc_assert_err(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0), UC_ERR_FETCH_UNMAPPED);

    OK(uc_close(uc));
}

static void test_mips_simple_coredump_2137(void)
{
    uc_engine *uc;
    const char code[] = "\x1c\x00\x40\x54\xe8\x00\xc4\xaf";
    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32, code, sizeof(code) - 1);

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_close(uc));
}

#define DMFC0(rt, rd, sel) (0x40200000 | (rt) << 16 | (rd) << 11 | (sel))
#define DMTC0(rt, rd, sel) (0x40a00000 | (rt) << 16 | (rd) << 11 | (sel))
#define MFC0(rt, rd, sel) (0x40000000 | (rt) << 16 | (rd) << 11 | (sel))
#define MTC0(rt, rd, sel) (0x40800000 | (rt) << 16 | (rd) << 11 | (sel))
#define TLBR 0x42000001
#define TLBWI 0x42000002
#define SD_A0_A1 0xfca40000 // sd $a0, 0($a1)
#define LD_V0_A1 0xdca20000 // ld $v0, 0($a1)

static void write_insns(uc_engine *uc, uc_mode mode, uint64_t address,
                        const uint32_t *insns, size_t count)
{
    uint8_t code[4];
    size_t i;
    int j;

    for (i = 0; i < count; i++) {
        for (j = 0; j < 4; j++) {
            code[j] =
                insns[i] >> (mode & UC_MODE_BIG_ENDIAN ? 24 - 8 * j : 8 * j);
        }
        OK(uc_mem_write(uc, address + i * 4, code, 4));
    }
}

static uc_err run_insns(uc_engine *uc, uc_mode mode, const uint32_t *insns,
                        size_t count)
{
    // The code runs through kseg0, which needs no TLB entry.
    const uint64_t pc = 0xffffffff80000000 | code_start;

    write_insns(uc, mode, code_start, insns, count);
    OK(uc_ctl_remove_cache(uc, pc, pc + code_len));
    return uc_emu_start(uc, pc, pc + count * 4, 0, 0);
}

static void open_mips64_cpu(uc_engine **uc, uc_mode mode, int model)
{
    uint64_t status = 0x344000e0; // CU1 CU0 FR BEV KX SX UX

    OK(uc_open(UC_ARCH_MIPS, UC_MODE_MIPS64 | mode, uc));
    OK(uc_ctl_set_cpu_model(*uc, model));
    OK(uc_mem_map(*uc, code_start, code_len, UC_PROT_ALL));
    OK(uc_reg_write(*uc, UC_MIPS_REG_CP0_STATUS, &status));
}

typedef struct {
    uint64_t address[4];
    int count;
} access_log;

static void log_access(uc_engine *uc, uc_mem_type type, uint64_t address,
                       int size, int64_t value, void *user_data)
{
    access_log *log = user_data;

    if (log->count < 4) {
        log->address[log->count] = address;
    }
    log->count++;
}

static bool log_unmapped(uc_engine *uc, uc_mem_type type, uint64_t address,
                         int size, int64_t value, void *user_data)
{
    log_access(uc, type, address, size, value, user_data);
    return false;
}

static uint64_t mmio_read(uc_engine *uc, uint64_t offset, unsigned size,
                          void *user_data)
{
    return *(uint64_t *)user_data + offset;
}

static void mmio_write(uc_engine *uc, uint64_t offset, unsigned size,
                       uint64_t value, void *user_data)
{
    *(uint64_t *)user_data = value;
}

static void check_r10000_xkphys(uc_mode mode)
{
    const uint32_t access[] = {SD_A0_A1, LD_V0_A1};
    const uint32_t access32[] = {0xaca40000,  // sw $a0, 0($a1)
                                 0x8ca20000}; // lw $v0, 0($a1)
    const uint32_t movz[] = {0x0080100a};     // movz $v0, $a0, $zero
    // Uncached with attribute 1, 2 and 3, and cached on node 1.
    const uint64_t vaddr[] = {0x9200000001000008, 0x9400000001000008,
                              0x9600000001000008, 0xa800000101000008};
    const uint64_t paddr[] = {0x0200000001000008, 0x0400000001000008,
                              0x0600000001000008, 0x0000000101000008};
    uc_engine *uc;
    uc_hook hh, hh_unmapped;
    access_log log, unmapped;
    uint64_t a0, v0, a1, pc, device = 0;
    uint8_t bytes[8];
    int i, j;

    open_mips64_cpu(&uc, mode, UC_CPU_MIPS64_R10000);
    OK(uc_hook_add(uc, &hh, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, log_access,
                   &log, 1, 0));
    OK(uc_hook_add(uc, &hh_unmapped, UC_HOOK_MEM_UNMAPPED, log_unmapped,
                   &unmapped, 1, 0));

    for (i = 0; i < 4; i++) {
        OK(uc_mem_map(uc, paddr[i] & ~0xfffULL, 0x1000, UC_PROT_ALL));
    }
    for (i = 0; i < 4; i++) {
        a0 = 0x0102030405060708 + i;
        a1 = vaddr[i];
        v0 = 0;
        log.count = 0;
        OK(uc_reg_write(uc, UC_MIPS_REG_A0, &a0));
        OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
        OK(run_insns(uc, mode, access, 2));
        OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v0));
        TEST_CHECK(v0 == a0);
        TEST_CHECK(log.count == 2);
        TEST_CHECK(log.address[0] == paddr[i]);
        TEST_CHECK(log.address[1] == paddr[i]);
    }
    // Each store reached its own mapping, in the CPU's byte order.
    for (i = 0; i < 4; i++) {
        a0 = 0x0102030405060708 + i;
        OK(uc_mem_read(uc, paddr[i], bytes, 8));
        for (j = 0; j < 8; j++) {
            TEST_CHECK(bytes[j] ==
                       (uint8_t)(a0 >> (mode & UC_MODE_BIG_ENDIAN ? 56 - 8 * j
                                                                  : 8 * j)));
        }
    }

    OK(uc_mmio_map(uc, 0x0200000010000000, 0x1000, mmio_read, &device,
                   mmio_write, &device));
    a1 = 0x9200000010000010;
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
    OK(run_insns(uc, mode, access32, 2));
    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v0));
    TEST_CHECK(device == (uint32_t)a0);
    TEST_CHECK(v0 == (uint32_t)a0 + 0x10);

    a1 = 0x9600000020000000;
    unmapped.count = 0;
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
    uc_assert_err(UC_ERR_WRITE_UNMAPPED, run_insns(uc, mode, access, 2));
    TEST_CHECK(unmapped.count == 1);
    TEST_CHECK(unmapped.address[0] == 0x0600000020000000);

    // Run code there too, with a MIPS IV instruction.
    pc = 0x9600000001000100;
    write_insns(uc, mode, 0x0600000001000100, movz, 1);
    OK(uc_emu_start(uc, pc, pc + 4, 0, 0));
    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v0));
    TEST_CHECK(v0 == a0);

    // Bits 56:40 are not address bits, and a cached access has no attribute.
    a1 = 0x9000010000000000;
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
    uc_assert_err(UC_ERR_EXCEPTION, run_insns(uc, mode, access, 2));
    a1 = 0xaa00000001000008;
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
    uc_assert_err(UC_ERR_EXCEPTION, run_insns(uc, mode, access, 2));

    OK(uc_close(uc));
}

static void test_mips_r10000_xkphys(void)
{
    check_r10000_xkphys(UC_MODE_BIG_ENDIAN);
    check_r10000_xkphys(UC_MODE_LITTLE_ENDIAN);
}

static void check_r10000_tlb(uc_mode mode)
{
    const uint32_t insns[] = {
        MTC0(0, 0, 0),   // Index = 0
        MTC0(0, 5, 0),   // PageMask = 4K
        DMTC0(5, 10, 0), // EntryHi = $a1
        DMTC0(6, 2, 0),  // EntryLo0 = $a2
        DMTC0(7, 3, 0),  // EntryLo1 = $a3
        TLBWI,           DMTC0(0, 2, 0), DMTC0(0, 3, 0), TLBR,
        DMFC0(8, 2, 0), // $t0 = EntryLo0
        DMFC0(9, 3, 0), // $t1 = EntryLo1
        SD_A0_A1,        LD_V0_A1,
        0xfca41000, // sd $a0, 0x1000($a1)
    };
    uc_engine *uc;
    uc_hook hh;
    access_log log = {{0}, 0};
    uint64_t a0 = 0x1122334455667788;
    uint64_t a1 = 0xc000000000002000;
    uint64_t lo0 = 0x4000000000040017; // UC 1, PFN 0x1000, uncached, D V G
    uint64_t lo1 = 0x400000000004005f; // UC 1, PFN 0x1001, cached, D V G
    uint64_t v0 = 0, t0 = 0, t1 = 0;

    open_mips64_cpu(&uc, mode, UC_CPU_MIPS64_R10000);
    OK(uc_mem_map(uc, 0x0200000001000000, 0x1000, UC_PROT_ALL));
    OK(uc_mem_map(uc, 0x0000000001001000, 0x1000, UC_PROT_ALL));
    OK(uc_hook_add(uc, &hh, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, log_access,
                   &log, 1, 0));
    OK(uc_reg_write(uc, UC_MIPS_REG_A0, &a0));
    OK(uc_reg_write(uc, UC_MIPS_REG_A1, &a1));
    OK(uc_reg_write(uc, UC_MIPS_REG_A2, &lo0));
    OK(uc_reg_write(uc, UC_MIPS_REG_A3, &lo1));
    OK(run_insns(uc, mode, insns, sizeof(insns) / sizeof(insns[0])));
    OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v0));
    OK(uc_reg_read(uc, UC_MIPS_REG_T0, &t0));
    OK(uc_reg_read(uc, UC_MIPS_REG_T1, &t1));

    TEST_CHECK(v0 == a0);
    TEST_CHECK(t0 == lo0);
    TEST_CHECK(t1 == lo1);
    TEST_CHECK(log.count == 3);
    TEST_CHECK(log.address[0] == 0x0200000001000000);
    TEST_CHECK(log.address[1] == 0x0200000001000000);
    TEST_CHECK(log.address[2] == 0x0000000001001000);

    OK(uc_close(uc));
}

static void test_mips_r10000_tlb(void)
{
    check_r10000_tlb(UC_MODE_BIG_ENDIAN);
    check_r10000_tlb(UC_MODE_LITTLE_ENDIAN);
}

typedef struct {
    int reg;
    int sel;
    uint64_t written;
    uint64_t expected;
} cp0_case;

static void check_cp0_cases(uc_mode mode, int model, const cp0_case *cases,
                            size_t count)
{
    uc_engine *uc;
    uint64_t a0, v0, v1, expected;
    uc_err err;
    size_t i;

    for (i = 0; i < count; i++) {
        const cp0_case *c = &cases[i];
        const uint32_t insns[] = {
            DMTC0(4, c->reg, c->sel), DMFC0(2, c->reg, c->sel),
            MTC0(0, c->reg, c->sel), // clear it, then move the low word
            MTC0(4, c->reg, c->sel), MFC0(3, c->reg, c->sel)};

        a0 = c->written;
        v0 = v1 = 0;
        expected = c->expected;
        if (c->reg == 16 && (mode & UC_MODE_BIG_ENDIAN)) {
            expected |= 1 << 15; // Config.BE
        }

        open_mips64_cpu(&uc, mode, model);
        OK(uc_reg_write(uc, UC_MIPS_REG_A0, &a0));
        err = run_insns(uc, mode, insns, 5);
        OK(uc_reg_read(uc, UC_MIPS_REG_V0, &v0));
        OK(uc_reg_read(uc, UC_MIPS_REG_V1, &v1));
        TEST_CHECK_(err == UC_ERR_OK, "$%d,%d runs: %s", c->reg, c->sel,
                    uc_strerror(err));
        TEST_CHECK_(v0 == expected, "$%d,%d dmfc0 %llx, want %llx", c->reg,
                    c->sel, (unsigned long long)v0,
                    (unsigned long long)expected);
        expected = (int64_t)(int32_t)expected;
        TEST_CHECK_(v1 == expected, "$%d,%d mfc0 %llx, want %llx", c->reg,
                    c->sel, (unsigned long long)v1,
                    (unsigned long long)expected);
        OK(uc_close(uc));
    }
}

static void test_mips_count_compare(void)
{
    const cp0_case cases[] = {{9, 0, 0x12345678, 0x12345678},
                              {11, 0, 0x12345678, 0x12345678}};

    check_cp0_cases(UC_MODE_BIG_ENDIAN, UC_CPU_MIPS64_R4000, cases, 2);
    check_cp0_cases(UC_MODE_LITTLE_ENDIAN, UC_CPU_MIPS64_R4000, cases, 2);
}

static void test_mips_r10000_cp0(void)
{
    const cp0_case cases[] = {
        {0, 0, 5, 5},                                    // Index
        {2, 0, 0xc00000033fffffff, 0xc00000033fffffff},  // EntryLo0
        {3, 0, 0xc00000033fffffff, 0xc00000033fffffff},  // EntryLo1
        {4, 0, 0xffffffffff800000, 0xffffffffff800000},  // Context
        {5, 0, 0x01ffe000, 0x01ffe000},                  // PageMask
        {6, 0, 3, 3},                                    // Wired
        {7, 0, 5, ~0ULL},                                // reserved
        {8, 0, 5, 0},                                    // BadVAddr, read-only
        {9, 0, 0x12345678, 0x12345678},                  // Count
        {10, 0, 0xc0000fffffffe0aa, 0xc0000fffffffe0aa}, // EntryHi
        {11, 0, 0x12345678, 0x12345678},                 // Compare
        {12, 0, 0x344100e0, 0x344100e0},                 // Status
        {13, 0, 0x300, 0x300},                           // Cause
        {14, 0, 0xa800000000001234, 0xa800000000001234}, // EPC
        {15, 0, 5, 0x926},                               // PRId, read-only
        {16, 0, 2, 0x6c192602},                          // Config, only K0
        {17, 0, 0x7badcafe, 0x7badcafe},                 // LLAddr
        {18, 0, 0x1234567b, 0x1234567b},                 // WatchLo
        {19, 0, 0xf, 0xf},                               // WatchHi
        {20, 0, 0xffffffe000000000, 0xffffffe000000000}, // XContext
        {21, 0, 0xffff, 0xffff},                         // FrameMask
        {22, 0, ~0ULL, 0x3cffb},                         // Diagnostic
        {24, 0, 0x12345678, 0x12345678},                 // reserved
        {25, 0, 0x7ff, 0x1ff},                           // counter 0 control
        {25, 1, 0x12345678, 0x12345678},                 // counter 0
        {25, 2, 0x7ff, 0x1ff},                           // counter 1 control
        {25, 3, 0x12345678, 0x12345678},                 // counter 1
        {25, 5, 0x12345678, ~0ULL},                      // no counter 2
        {26, 0, 0x7ff, 0x3ff},                           // ECC
        {27, 0, 5, 0},                                   // CacheErr, read-only
        {28, 0, 0x7fffffff, 0x7fffffff},                 // TagLo
        {29, 0, 0x6000000f, 0x6000000f},                 // TagHi
        {30, 0, 0xa800000000001234, 0xa800000000001234}, // ErrorEPC
        {31, 0, 0x12345678, 0x12345678},                 // reserved
    };
    size_t count = sizeof(cases) / sizeof(cases[0]);

    check_cp0_cases(UC_MODE_BIG_ENDIAN, UC_CPU_MIPS64_R10000, cases, count);
    check_cp0_cases(UC_MODE_LITTLE_ENDIAN, UC_CPU_MIPS64_R10000, cases, count);
}

static void test_mips_r12000_cp0(void)
{
    const cp0_case r12000[] = {
        {15, 0, 5, 0xe23},               // PRId
        {22, 0, ~0ULL, 0x403fffb},       // Diagnostic
        {25, 0, 0x7ff, 0x3ff},           // counter 0 control
        {25, 6, 0x7ff, 0x3ff},           // counter 3 control
        {25, 7, 0x12345678, 0x12345678}, // counter 3
    };
    const cp0_case r14000[] = {
        {15, 0, 5, 0xf24},
        {25, 7, 0x12345678, 0x12345678},
    };

    check_cp0_cases(UC_MODE_BIG_ENDIAN, UC_CPU_MIPS64_R12000, r12000, 5);
    check_cp0_cases(UC_MODE_LITTLE_ENDIAN, UC_CPU_MIPS64_R12000, r12000, 5);
    check_cp0_cases(UC_MODE_BIG_ENDIAN, UC_CPU_MIPS64_R14000, r14000, 2);
    check_cp0_cases(UC_MODE_LITTLE_ENDIAN, UC_CPU_MIPS64_R14000, r14000, 2);
}

static void test_mips_mem_hook_in_delay_slot_cb(uc_engine *uc, uc_mem_type type,
                                               uint64_t address, int size,
                                               int64_t value, void *user_data)
{
}

// A memory hook restores the CPU state inside a delay slot. The branch must
// still leave the delay slot, or a jump at its target is a reserved instruction.
static void test_mips_mem_hook_in_delay_slot(void)
{
    uc_engine *uc;
    uc_hook hook;
    char code[] = "\x0c\x00\x00\x04"  // jal 0x10000010
                  "\x8d\x28\x00\x00"  // lw $t0, 0($t1)
                  "\x24\x0a\x00\x01"  // addiu $t2, $zero, 1
                  "\x00\x00\x00\x00"  // nop
                  "\x03\xe0\x00\x08"  // jr $ra
                  "\x00\x00\x00\x00"; // nop
    int t1 = code_start + 0x2000;
    int t2 = 0;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_BIG_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_reg_write(uc, UC_MIPS_REG_T1, &t1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_MEM_READ,
                   test_mips_mem_hook_in_delay_slot_cb, NULL, 1, 0));

    OK(uc_emu_start(uc, code_start, code_start + 0xc, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_T2, &t2));
    TEST_CHECK(t2 == 1);

    OK(uc_close(uc));
}

static void test_mips_remap(uc_engine *uc, int *mapped)
{
    // the TLB only moves its tables once its 100 ms usage window has passed
#ifdef _WIN32
    Sleep(150);
#else
    usleep(150 * 1000);
#endif
    OK(uc_mem_map(uc, 0x100000 + 0x1000 * (*mapped)++, 0x1000, UC_PROT_ALL));
}

static void test_mips_remap_hook_cb(uc_engine *uc, uc_mem_type type,
                                    uint64_t address, int size, int64_t value,
                                    void *user_data)
{
    test_mips_remap(uc, user_data);
}

static bool test_mips_remap_fault_cb(uc_engine *uc, uc_mem_type type,
                                     uint64_t address, int size, int64_t value,
                                     void *user_data)
{
    test_mips_remap(uc, user_data);
    OK(uc_mem_protect(uc, 0x40000, 0x1000, UC_PROT_ALL));
    return true;
}

// Loads, stores and loads again through a hook of `type` that maps memory.
static void test_mips_map_in_hook(int type, uint32_t perms)
{
    uc_engine *uc;
    uc_hook hook;
    int mapped = 0;
    char code[] = "\x8d\x28\x00\x00"  // lw $t0, 0($t1)
                  "\xad\x28\x00\x04"  // sw $t0, 4($t1)
                  "\x8d\x2a\x00\x04"; // lw $t2, 4($t1)
    uint32_t stored = LEINT32(0x78563412);
    int t1 = 0x40000, t2 = 0;
    void *callback = (type & (UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE))
                         ? (void *)test_mips_remap_hook_cb
                         : (void *)test_mips_remap_fault_cb;

    uc_common_setup(&uc, UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_BIG_ENDIAN,
                    code, sizeof(code) - 1);
    OK(uc_mem_map(uc, 0x40000, 0x1000, perms));
    OK(uc_mem_write(uc, 0x40000, &stored, sizeof(stored)));
    OK(uc_hook_add(uc, &hook, type, callback, &mapped, 1, 0));
    OK(uc_reg_write(uc, UC_MIPS_REG_T1, &t1));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_MIPS_REG_T2, &t2));
    TEST_CHECK(t2 == 0x12345678);

    OK(uc_close(uc));
}

static void test_mips_map_in_read_hook(void)
{
    test_mips_map_in_hook(UC_HOOK_MEM_READ, UC_PROT_ALL);
}

static void test_mips_map_in_write_hook(void)
{
    test_mips_map_in_hook(UC_HOOK_MEM_WRITE, UC_PROT_ALL);
}

static void test_mips_map_in_read_prot_hook(void)
{
    test_mips_map_in_hook(UC_HOOK_MEM_READ_PROT, UC_PROT_WRITE);
}

static void test_mips_map_in_write_prot_hook(void)
{
    test_mips_map_in_hook(UC_HOOK_MEM_WRITE_PROT, UC_PROT_READ);
}

TEST_LIST = {
    {"test_mips_stop_at_branch", test_mips_stop_at_branch},
    {"test_mips_stop_at_delay_slot", test_mips_stop_at_delay_slot},
    {"test_mips_el_ori", test_mips_el_ori},
    {"test_mips_eb_ori", test_mips_eb_ori},
    {"test_mips_lwx_exception_issue_1314", test_mips_lwx_exception_issue_1314},
    {"test_mips_mips16", test_mips_mips16},
    {"test_mips_mips_fpr", test_mips_mips_fpr},
    {"test_mips_stop_delay_slot_from_qiling",
     test_mips_stop_delay_slot_from_qiling},
     {"test_mips_simple_coredump_2134", test_mips_simple_coredump_2134},
     {"test_mips_simple_coredump_2137", test_mips_simple_coredump_2137},
    {"test_mips_count_compare", test_mips_count_compare},
    {"test_mips_r10000_xkphys", test_mips_r10000_xkphys},
    {"test_mips_r10000_tlb", test_mips_r10000_tlb},
    {"test_mips_r10000_cp0", test_mips_r10000_cp0},
    {"test_mips_mem_hook_in_delay_slot", test_mips_mem_hook_in_delay_slot},
    {"test_mips_r12000_cp0", test_mips_r12000_cp0},
    {"test_mips_map_in_read_hook", test_mips_map_in_read_hook},
    {"test_mips_map_in_write_hook", test_mips_map_in_write_hook},
    {"test_mips_map_in_read_prot_hook", test_mips_map_in_read_prot_hook},
    {"test_mips_map_in_write_prot_hook", test_mips_map_in_write_prot_hook},
    {NULL, NULL}};