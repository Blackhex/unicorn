#include "unicorn/unicorn.h"
#include "unicorn_test.h"
#include <stdbool.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

const uint64_t code_start = 0x1000;
const uint64_t code_len = 0x4000;

static void uc_common_setup(uc_engine **uc, uc_arch arch, uc_mode mode,
                            const char *code, uint64_t size, uc_cpu_arm64 cpu)
{
    OK(uc_open(arch, mode, uc));
    OK(uc_ctl_set_cpu_model(*uc, cpu));
    OK(uc_mem_map(*uc, code_start, code_len, UC_PROT_ALL));
    OK(uc_mem_write(*uc, code_start, code, size));
}

static void test_arm64_until(void)
{
    uc_engine *uc;
    char code[] = "\x30\x00\x80\xd2\x11\x04\x80\xd2\x9c\x23\x00\x91";

    /*
    mov x16, #1
    mov x17, #0x20
    add x28, x28, 8
    */

    uint64_t r_x16 = 0x12341234;
    uint64_t r_x17 = 0x78907890;
    uint64_t r_pc = 0x00000000;
    uint64_t r_x28 = 0x12341234;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);

    // initialize machine registers
    OK(uc_reg_write(uc, UC_ARM64_REG_X16, &r_x16));
    OK(uc_reg_write(uc, UC_ARM64_REG_X17, &r_x17));
    OK(uc_reg_write(uc, UC_ARM64_REG_X28, &r_x28));

    // emulate the three instructions
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 3));

    OK(uc_reg_read(uc, UC_ARM64_REG_X16, &r_x16));
    OK(uc_reg_read(uc, UC_ARM64_REG_X17, &r_x17));
    OK(uc_reg_read(uc, UC_ARM64_REG_X28, &r_x28));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));

    TEST_CHECK(r_x16 == 0x1);
    TEST_CHECK(r_x17 == 0x20);
    TEST_CHECK(r_x28 == 0x1234123c);
    TEST_CHECK(r_pc == (code_start + sizeof(code) - 1));

    OK(uc_close(uc));
}

static void test_arm64_code_patching(void)
{
    uc_engine *uc;
    char code[] = "\x00\x04\x00\x11"; // add w0, w0, 0x1
    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    // zero out x0
    uint64_t r_x0 = 0x0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &r_x0));
    // emulate the instruction
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    // check value
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    TEST_CHECK(r_x0 == 0x1);
    // patch instruction
    char patch_code[] = "\x00\xfc\x1f\x11"; // add w0, w0, 0x7FF
    OK(uc_mem_write(uc, code_start, patch_code, sizeof(patch_code) - 1));
    // zero out x0
    r_x0 = 0x0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(patch_code) - 1, 0, 0));
    // check value
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    TEST_CHECK(r_x0 != 0x1);
    TEST_CHECK(r_x0 == 0x7ff);

    OK(uc_close(uc));
}

// Need to flush the cache before running the emulation after patching
static void test_arm64_code_patching_count(void)
{
    uc_engine *uc;
    char code[] = "\x00\x04\x00\x11"; // add w0, w0, 0x1
    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    // zero out x0
    uint64_t r_x0 = 0x0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &r_x0));
    // emulate the instruction
    OK(uc_emu_start(uc, code_start, -1, 0, 1));
    // check value
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    TEST_CHECK(r_x0 == 0x1);
    // patch instruction
    char patch_code[] = "\x00\xfc\x1f\x11"; // add w0, w0, 0x7FF
    OK(uc_mem_write(uc, code_start, patch_code, sizeof(patch_code) - 1));
    OK(uc_ctl_remove_cache(uc, code_start,
                           code_start + sizeof(patch_code) - 1));
    // zero out x0
    r_x0 = 0x0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_emu_start(uc, code_start, -1, 0, 1));
    // check value
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    TEST_CHECK(r_x0 != 0x1);
    TEST_CHECK(r_x0 == 0x7ff);

    OK(uc_close(uc));
}

static void test_arm64_v8_pac(void)
{
    uc_engine *uc;
    char code[] = "\x28\xfd\xea\xc8"; // casal x10, x8, [x9]
    uint64_t r_x9, r_x8, mem;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_MAX);

    OK(uc_mem_map(uc, 0x40000, 0x1000, UC_PROT_ALL));
    OK(uc_mem_write(uc, 0x40000, "\x00\x00\x00\x00\x00\x00\x00\x00", 8));
    r_x9 = 0x40000;
    OK(uc_reg_write(uc, UC_ARM64_REG_X9, &r_x9));
    r_x8 = 0xdeadbeafdeadbeaf;
    OK(uc_reg_write(uc, UC_ARM64_REG_X8, &r_x8));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_mem_read(uc, 0x40000, (void *)&mem, 8));

    TEST_CHECK(LEINT64(mem) == r_x8);

    OK(uc_close(uc));
}

static void test_arm64_read_sctlr(void)
{
    uc_engine *uc;
    uc_arm64_cp_reg reg;

    OK(uc_open(UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN | UC_MODE_ARM, &uc));

    // SCTLR_EL1. See arm reference.
    reg.crn = 1;
    reg.crm = 0;
    reg.op0 = 0b11;
    reg.op1 = 0;
    reg.op2 = 0;

    OK(uc_reg_read(uc, UC_ARM64_REG_CP_REG, &reg));

    TEST_CHECK((reg.val >> 58) == 0);

    OK(uc_close(uc));
}

static uint32_t test_arm64_mrs_hook_cb(uc_engine *uc, uc_arm64_reg reg,
                                       const uc_arm64_cp_reg *cp_reg)
{
    uint64_t r_x2 = 0x114514;

    OK(uc_reg_write(uc, reg, &r_x2));

    // Skip
    return 1;
}

static void test_arm64_mrs_hook(void)
{
    uc_engine *uc;
    uc_hook hk;
    uint64_t r_x2;
    // mrs        x2, tpidrro_el0
    char code[] = "\x62\xd0\x3b\xd5";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN | UC_MODE_ARM,
                    code, sizeof(code) - 1, UC_CPU_ARM64_A72);

    OK(uc_hook_add(uc, &hk, UC_HOOK_INSN, (void *)test_arm64_mrs_hook_cb, NULL,
                   1, 0, UC_ARM64_INS_MRS));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_X2, &r_x2));

    TEST_CHECK(r_x2 == 0x114514);

    OK(uc_hook_del(uc, hk));

    OK(uc_close(uc));
}

struct test_arm64_mrs_suspend_state {
    size_t calls;
};

static uint32_t test_arm64_mrs_suspend_cb(uc_engine *uc, uc_arm64_reg reg,
                                          const uc_arm64_cp_reg *cp_reg,
                                          void *user_data)
{
    struct test_arm64_mrs_suspend_state *state = user_data;
    state->calls++;
    return 1;
}

static void test_arm64_suspended_mrs_executes_instruction(void)
{
    uc_engine *uc;
    uc_hook hook;
    struct test_arm64_mrs_suspend_state state = {0};
    uint64_t r_x2 = UINT64_MAX;
    // mrs x2, tpidrro_el0
    char code[] = "\x62\xd0\x3b\xd5";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN | UC_MODE_ARM,
                    code, sizeof(code) - 1, UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_INSN,
                   (void *)test_arm64_mrs_suspend_cb, &state, 1, 0,
                   UC_ARM64_INS_MRS));
    OK(uc_hook_suspend(uc, hook));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &r_x2));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X2, &r_x2));

    TEST_CHECK(state.calls == 0);
    TEST_CHECK(r_x2 == 0);

    OK(uc_close(uc));
}

static bool test_arm64_correct_address_in_small_jump_hook_callback(
    uc_engine *uc, int type, uint64_t address, int size, int64_t value,
    void *user_data)
{
    // Check registers
    uint64_t r_x0 = 0x0;
    uint64_t r_pc = 0x0;
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));
    TEST_CHECK(r_x0 == 0x7F00);
    TEST_CHECK(r_pc == 0x7F00);

    // Check address
    // printf("%lx\n", address);
    TEST_CHECK(address == 0x7F00);

    return false;
}

static void test_arm64_correct_address_in_small_jump_hook(void)
{
    uc_engine *uc;
    // mov x0, 0x7F00;
    // br x0
    char code[] = "\x00\xe0\x8f\xd2\x00\x00\x1f\xd6";

    uint64_t r_x0 = 0x0;
    uint64_t r_pc = 0x0;
    uc_hook hook;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_MEM_UNMAPPED,
                   test_arm64_correct_address_in_small_jump_hook_callback, NULL,
                   1, 0));

    uc_assert_err(
        UC_ERR_FETCH_UNMAPPED,
        uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));
    TEST_CHECK(r_x0 == 0x7F00);
    TEST_CHECK(r_pc == 0x7F00);

    OK(uc_close(uc));
}

static bool test_arm64_correct_address_in_long_jump_hook_callback(
    uc_engine *uc, int type, uint64_t address, int size, int64_t value,
    void *user_data)
{
    // Check registers
    uint64_t r_x0 = 0x0;
    uint64_t r_pc = 0x0;
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));
    TEST_CHECK(r_x0 == 0x7FFFFFFFFFFFFF00);
    TEST_CHECK(r_pc == 0x7FFFFFFFFFFFFF00);

    // Check address
    // printf("%lx\n", address);
    TEST_CHECK(address == 0x7FFFFFFFFFFFFF00);

    return false;
}

static void test_arm64_correct_address_in_long_jump_hook(void)
{
    uc_engine *uc;
    // mov x0, 0x7FFFFFFFFFFFFF00;
    // br x0
    char code[] = "\xe0\xdb\x78\xb2\x00\x00\x1f\xd6";

    uint64_t r_x0 = 0x0;
    uint64_t r_pc = 0x0;
    uc_hook hook;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_MEM_UNMAPPED,
                   test_arm64_correct_address_in_long_jump_hook_callback, NULL,
                   1, 0));

    uc_assert_err(
        UC_ERR_FETCH_UNMAPPED,
        uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));
    TEST_CHECK(r_x0 == 0x7FFFFFFFFFFFFF00);
    TEST_CHECK(r_pc == 0x7FFFFFFFFFFFFF00);

    OK(uc_close(uc));
}

static void test_arm64_block_sync_pc_cb(uc_engine *uc, uint64_t addr,
                                        uint32_t size, void *data)
{
    uint64_t pc;
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, (void *)&pc));
    TEST_CHECK(pc == addr);
    uint64_t val = code_start;
    bool first = *(bool *)data;
    if (first) {
        OK(uc_reg_write(uc, UC_ARM64_REG_PC, (void *)&val));
        *(bool *)data = false;
    }
}

static void test_arm64_block_sync_pc(void)
{
    uc_engine *uc;
    // add x0, x0, #1234;bl t;t:mov x1, #5678;
    const char code[] = "\x00\x48\x13\x91\x01\x00\x00\x94\xc1\xc5\x82\xd2";
    uc_hook hk;
    uint64_t x0;
    bool data = true;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hk, UC_HOOK_BLOCK, test_arm64_block_sync_pc_cb,
                   (void *)&data, code_start + 8, code_start + 12));

    x0 = 0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, (void *)&x0));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_X0, (void *)&x0));

    TEST_CHECK(x0 == (1234 * 2));

    OK(uc_hook_del(uc, hk));
    OK(uc_close(uc));
}

typedef struct {
    uc_hook code_hook;
    bool nested;
    bool returned;
    size_t code_calls;
    size_t post_restore_code_calls;
    size_t outer_blocks;
    uint64_t outer_address;
    uint32_t outer_size;
    uint64_t inner_address;
    uint32_t inner_size;
    uc_err nested_error;
    uint64_t nested_pc;
    uint64_t nested_until;
    size_t nested_count;
} nested_block_state;

static void test_arm64_nested_count_code_cb(uc_engine *uc, uint64_t address,
                                            uint32_t size, void *data)
{
    nested_block_state *state = data;
    state->code_calls++;
    if (state->returned) {
        state->post_restore_code_calls++;
    }
}

static void test_arm64_nested_count_block_cb(uc_engine *uc, uint64_t addr,
                                             uint32_t size, void *data)
{
    nested_block_state *state = data;

    if (!state->nested) {
        state->outer_blocks++;
        if (addr != code_start) {
            return;
        }
        state->outer_address = addr;
        state->outer_size = size;
        state->nested = true;
        TEST_CHECK(uc_hook_suspend(uc, state->code_hook) == UC_ERR_OK);
        state->nested_error =
            uc_emu_start(uc, code_start, state->nested_until, 0,
                         state->nested_count);
        TEST_CHECK(uc_reg_read(
                       uc, UC_ARM64_REG_PC, &state->nested_pc) == UC_ERR_OK);
        TEST_CHECK(uc_hook_resume(uc, state->code_hook) == UC_ERR_OK);
        state->returned = true;
        return;
    }

    if (!state->returned) {
        state->inner_address = addr;
        state->inner_size = size;
    }
}

static void test_arm64_nested_count_case(uint64_t nested_until,
                                         size_t nested_count)
{
    uc_engine *uc;
    uc_hook block_hook;
    nested_block_state state = {0};
    state.nested_until = nested_until;
    state.nested_count = nested_count;
    const char code[65] =
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, 64,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &state.code_hook, UC_HOOK_CODE,
                   test_arm64_nested_count_code_cb, &state, 1, 0));
    OK(uc_hook_add(uc, &block_hook, UC_HOOK_BLOCK,
                   test_arm64_nested_count_block_cb, &state, 1, 0));

    OK(uc_emu_start(uc, code_start, code_start + 64, 0, 1));

    TEST_CHECK(state.outer_blocks == 1);
    TEST_CHECK(state.outer_address == code_start);
    TEST_CHECK(state.outer_size == 4);
    TEST_CHECK(state.nested_error == UC_ERR_OK);
    TEST_CHECK(state.inner_address == code_start);
    TEST_CHECK(state.inner_size == 8);
    TEST_CHECK(state.nested_pc == code_start + 8);
    TEST_CHECK(state.code_calls == 1);
    TEST_CHECK(state.post_restore_code_calls == 1);
    TEST_CHECK(state.returned);
    bool suspended;
    OK(uc_hook_is_suspended(uc, state.code_hook, &suspended));
    TEST_CHECK(!suspended);
    uint64_t final_pc;
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &final_pc));
    TEST_CHECK(final_pc == code_start + 4);
    OK(uc_hook_del(uc, block_hook));
    OK(uc_hook_del(uc, state.code_hook));
    OK(uc_close(uc));
}

static void test_arm64_nested_count_bounds_translation_block(void)
{
    test_arm64_nested_count_case(code_start + 8, 2);
}

static void test_arm64_nested_count_below_until(void)
{
    test_arm64_nested_count_case(code_start + 16, 2);
}

static void test_arm64_nested_until_below_count(void)
{
    test_arm64_nested_count_case(code_start + 8, 4);
}

typedef struct {
    uint64_t *address;
    uint32_t *size;
} block_capture;

static void test_arm64_capture_block(uc_engine *engine, uint64_t block_address,
                                     uint32_t block_size, void *user_data)
{
    block_capture *captured = user_data;
    *captured->address = block_address;
    *captured->size = block_size;
}

static void test_arm64_same_count_respects_nested_until(void)
{
    uc_engine *uc;
    uc_hook block_hook;
    uint64_t address = 0;
    uint32_t size = 0;
    const char code[] =
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5"
        "\x1f\x20\x03\xd5";

    block_capture capture = {&address, &size};

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code,
                    sizeof(code) - 1, UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &block_hook, UC_HOOK_BLOCK, test_arm64_capture_block,
                   &capture, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + 16, 0, 4));
    TEST_CHECK(size == 16);
    uint64_t pc = code_start;
    OK(uc_reg_write(uc, UC_ARM64_REG_PC, &pc));
    address = 0;
    size = 0;
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 4));
    TEST_CHECK(address == code_start);
    TEST_CHECK(size == 8);
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(pc == code_start + 8);
    address = 0;
    size = 0;
    OK(uc_emu_start(uc, code_start, code_start + 16, 0, 2));
    TEST_CHECK(address == code_start);
    TEST_CHECK(size == 8);
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(pc == code_start + 8);
    address = 0;
    size = 0;
    OK(uc_emu_start(uc, code_start, code_start + 16, 0, 0));
    TEST_CHECK(address == code_start);
    TEST_CHECK(size == 16);
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(pc == code_start + 16);
    OK(uc_hook_del(uc, block_hook));
    OK(uc_close(uc));
}

static void test_arm64_count_block(uc_engine *engine, uint64_t address,
                                   uint32_t size, void *user_data)
{
    (*(size_t *)user_data)++;
}

static void test_arm64_finite_count_stops_before_extra_block_callback(void)
{
    uc_engine *uc;
    uc_hook hook;
    size_t calls = 0;
    const char code[] = "\x00\x00\x00\x14"; // b .

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code,
                    sizeof(code) - 1, UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_count_block, &calls, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + 16, 0, 3));
    TEST_CHECK(calls == 3);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

typedef struct {
    bool entered;
    uc_err child_error;
} nested_timeout_state;

static void test_arm64_nested_timeout_block_cb(uc_engine *uc, uint64_t address,
                                               uint32_t size, void *data)
{
    nested_timeout_state *state = data;
    if (state->entered) {
        return;
    }
    state->entered = true;
    state->child_error = uc_emu_start(uc, code_start, 0, 0, 1000000);
}

static void test_arm64_outer_timeout_survives_nested_run(void)
{
    uc_engine *uc;
    uc_hook hook;
    nested_timeout_state state = {0};
    size_t timed_out = 0;
    const char code[] = "\x00\x00\x00\x14"; // b .

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code,
                    sizeof(code) - 1, UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK,
                   test_arm64_nested_timeout_block_cb, &state, 1, 0));
    OK(uc_emu_start(uc, code_start, 0, 10000, 0));
    OK(uc_query(uc, UC_QUERY_TIMEOUT, &timed_out));
    TEST_CHECK(state.entered);
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(timed_out);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_emu_start_rejects_null_engine(void)
{
    uc_assert_err(UC_ERR_HANDLE, uc_emu_start(NULL, 0, 0, 0, 0));
}

typedef struct {
    bool armed;
    bool changed;
    size_t blocks;
    uint64_t addresses[4];
} dynamic_exit_state;

static void test_arm64_dynamic_exit_block_cb(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *data)
{
    dynamic_exit_state *state = data;
    if (!state->armed) {
        return;
    }
    if (state->blocks < 4) {
        state->addresses[state->blocks] = address;
    }
    state->blocks++;
    if (!state->changed) {
        uint64_t exits[] = {code_start + 8};
        state->changed = true;
        TEST_CHECK(uc_ctl_exits_enable(uc) == UC_ERR_OK);
        TEST_CHECK(uc_ctl_set_exits(uc, exits, 1) == UC_ERR_OK);
    }
}

static void test_arm64_dynamic_exit_invalidates_cached_target(void)
{
    uc_engine *uc;
    uc_hook hook;
    dynamic_exit_state state = {0};
    uint64_t exits[] = {code_start + 16};
    uint64_t pc;
    const char code[] =
        "\x1f\x20\x03\xd5"
        "\x01\x00\x00\x14"
        "\x1f\x20\x03\xd5"
        "\x01\x00\x00\x14"
        "\x1f\x20\x03\xd5";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code,
                    sizeof(code) - 1, UC_CPU_ARM64_A72);
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK,
                   test_arm64_dynamic_exit_block_cb, &state, 1, 0));
    OK(uc_emu_start(uc, code_start, 0, 0, 0));
    state.armed = true;
    OK(uc_emu_start(uc, code_start, 0, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.changed);
    // One block entry: the restart for the exit change does not repeat the
    // block callback that made the change.
    TEST_CHECK(state.blocks == 1);
    TEST_CHECK(state.addresses[0] == code_start);
    TEST_CHECK(pc == code_start + 8);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

#define TEST_ARM64_NOP "\x1f\x20\x03\xd5"
#define TEST_ARM64_ADD_X0_1 "\x00\x04\x00\x91"
#define TEST_ARM64_B_BACK_1 "\xff\xff\xff\x17"
#define TEST_ARM64_BR_X1 "\x20\x00\x1f\xd6"
#define TEST_ARM64_B_SELF "\x00\x00\x00\x14"

// Bounds every potentially looping run below, in microseconds.
#define TEST_ARM64_RUN_BOUND_US 10000000

#if defined(_WIN32)
static uint64_t test_arm64_now_ms(void)
{
    return GetTickCount64();
}
#else
#include <time.h>
static uint64_t test_arm64_now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
}
#endif

static size_t test_arm64_query_timed_out(uc_engine *uc)
{
    size_t timed_out = 0;
    OK(uc_query(uc, UC_QUERY_TIMEOUT, &timed_out));
    return timed_out;
}

typedef struct {
    size_t blocks;
    uint64_t last_address;
    uint32_t last_size;
} block_trace;

static void test_arm64_trace_block(uc_engine *uc, uint64_t address,
                                   uint32_t size, void *data)
{
    block_trace *trace = data;
    trace->blocks++;
    trace->last_address = address;
    trace->last_size = size;
}

static void test_arm64_linked_loop_respects_count(void)
{
    uc_engine *uc;
    uc_hook hook;
    block_trace trace = {0};
    uint64_t x0 = 0;
    uint64_t pc;
    // Above CF_COUNT_MASK, so the first translation saturates its bound.
    const size_t count = 40001;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_B_BACK_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_trace_block, &trace,
                   1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + code_len,
                    TEST_ARM64_RUN_BOUND_US, count));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == (count + 1) / 2);
    TEST_CHECK(pc == code_start + 4);
    TEST_CHECK(trace.blocks == (count + 1) / 2);
    TEST_CHECK(trace.last_address == code_start);
    TEST_CHECK(trace.last_size == 4);
    TEST_MSG("last block size %u", trace.last_size);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_indirect_loop_respects_count(void)
{
    uc_engine *uc;
    uint64_t x0 = 0;
    uint64_t x1 = code_start;
    uint64_t pc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_BR_X1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));

    // An unbounded, timed run leaves an uncounted translation in the cache.
    OK(uc_emu_start(uc, code_start, code_start + code_len, 20000, 0));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 1);

    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + code_len,
                    TEST_ARM64_RUN_BOUND_US, 8));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 6);
    TEST_MSG("x0 %" PRIu64, x0);
    TEST_CHECK(pc == code_start);
    OK(uc_close(uc));
}

static void test_arm64_exhaustion_skips_generic_block_hooks(void)
{
    uc_engine *uc;
    uc_hook first_hook;
    uc_hook second_hook;
    size_t first_calls = 0;
    size_t second_calls = 0;
    const size_t count = 40000;
    const char code[] = TEST_ARM64_NOP TEST_ARM64_B_BACK_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &first_hook, UC_HOOK_BLOCK, test_arm64_count_block,
                   &first_calls, 1, 0));
    OK(uc_hook_add(uc, &second_hook, UC_HOOK_BLOCK, test_arm64_count_block,
                   &second_calls, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + code_len,
                    TEST_ARM64_RUN_BOUND_US, count));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(first_calls == count / 2);
    TEST_CHECK(second_calls == count / 2);
    OK(uc_hook_del(uc, first_hook));
    OK(uc_hook_del(uc, second_hook));
    OK(uc_close(uc));
}

typedef struct {
    size_t block_calls;
    size_t code_calls;
} combined_calls;

static void test_arm64_combined_hook_cb(uc_engine *uc, uint64_t address,
                                        uint32_t size, void *data)
{
    combined_calls *calls = data;
    // The loop block is two instructions; single instructions are 4 bytes.
    if (size == 8) {
        calls->block_calls++;
    } else {
        calls->code_calls++;
    }
}

static void test_arm64_exhaustion_skips_combined_hook_block(void)
{
    uc_engine *uc;
    uc_hook hook;
    combined_calls calls = {0};
    const size_t count = 40000;
    const char code[] = TEST_ARM64_NOP TEST_ARM64_B_BACK_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK | UC_HOOK_CODE,
                   test_arm64_combined_hook_cb, &calls, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + code_len,
                    TEST_ARM64_RUN_BOUND_US, count));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(calls.block_calls == count / 2);
    TEST_MSG("block calls %zu code calls %zu", calls.block_calls,
             calls.code_calls);
    TEST_CHECK(calls.code_calls == count);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

typedef struct {
    bool entered;
    uint64_t child_begin;
    uint64_t child_until;
    uint64_t child_timeout;
    size_t child_count;
    uc_err child_error;
    size_t child_timed_out;
    uint64_t child_elapsed_ms;
    bool stop_parent_first;
} nested_child_state;

static void test_arm64_nested_child_block_cb(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *data)
{
    nested_child_state *state = data;
    uint64_t started;

    if (state->entered) {
        return;
    }
    state->entered = true;
    if (state->stop_parent_first) {
        TEST_CHECK(uc_emu_stop(uc) == UC_ERR_OK);
    }
    started = test_arm64_now_ms();
    state->child_error =
        uc_emu_start(uc, state->child_begin, state->child_until,
                     state->child_timeout, state->child_count);
    state->child_elapsed_ms = test_arm64_now_ms() - started;
    state->child_timed_out = test_arm64_query_timed_out(uc);
}

static void test_arm64_nested_child_timeout_spares_parent(void)
{
    uc_engine *uc;
    uc_hook hook;
    nested_child_state state = {0};
    uint64_t x0 = 0;
    uint64_t pc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    const char child[] = TEST_ARM64_B_SELF;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    state.child_begin = code_start + 0x100;
    state.child_until = 0;
    state.child_timeout = 20000;
    state.child_count = 0;
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_nested_child_block_cb,
                   &state, 1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + 16, 0, 4));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.entered);
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(state.child_timed_out == 1);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 4);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 16);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_nested_child_timer_joins_promptly(void)
{
    uc_engine *uc;
    uc_hook hook;
    nested_child_state state = {0};
    uint64_t x0 = 0;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    const char child[] = TEST_ARM64_NOP;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    state.child_begin = code_start + 0x100;
    state.child_until = code_start + 0x104;
    state.child_timeout = 3000000;
    state.child_count = 1;
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_nested_child_block_cb,
                   &state, 1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 2));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(state.child_timed_out == 0);
    TEST_CHECK(state.child_elapsed_ms < 1500);
    TEST_MSG("child elapsed %" PRIu64 " ms", state.child_elapsed_ms);
    TEST_CHECK(x0 == 2);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_parent_stop_survives_nested_run(void)
{
    uc_engine *uc;
    uc_hook hook;
    nested_child_state state = {0};
    uint64_t x0 = 0;
    uint64_t pc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    const char child[] = TEST_ARM64_NOP;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    state.child_begin = code_start + 0x100;
    state.child_until = code_start + 0x104;
    state.child_count = 1;
    state.stop_parent_first = true;
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_nested_child_block_cb,
                   &state, 1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + 8, TEST_ARM64_RUN_BOUND_US,
                    0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 0);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

typedef struct {
    bool changed;
    size_t calls;
    uint64_t exits[2];
    size_t exit_count;
} exit_change_state;

static void test_arm64_exit_change_hook(uc_engine *uc, uint64_t address,
                                        uint32_t size, void *data)
{
    exit_change_state *state = data;
    state->calls++;
    if (state->changed) {
        return;
    }
    state->changed = true;
    TEST_CHECK(uc_ctl_set_exits(uc, state->exits, state->exit_count) ==
               UC_ERR_OK);
}

static void test_arm64_exit_change_keeps_counted_instruction(void)
{
    uc_engine *uc;
    uc_hook hook;
    exit_change_state state = {0};
    uint64_t exits[] = {code_start + 0x100};
    uint64_t x0 = 0;
    uint64_t pc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    state.exits[0] = code_start + 0x200;
    state.exit_count = 1;
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_exit_change_hook,
                   &state, 1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 1));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.changed);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 1);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 4);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_exit_change_block_hook(uc_engine *uc, uint64_t address,
                                              uint32_t size, void *data)
{
    test_arm64_exit_change_hook(uc, address, size, data);
}

static bool test_arm64_low_identity_tlb(uc_engine *uc, uint64_t vaddr,
                                        uc_mem_type type,
                                        uc_tlb_entry *result, void *data)
{
    if (vaddr >= code_start + code_len) {
        return false;
    }
    result->paddr = vaddr;
    result->perms = UC_PROT_ALL;
    return true;
}

static void test_arm64_unmapped_exit_case(bool virtual_tlb)
{
    uc_engine *uc;
    uc_hook hook;
    uc_hook tlb_hook;
    exit_change_state state = {0};
    uint64_t exits[] = {code_start + 8};
    uint64_t pc;
    uc_err err;
    const char code[] = TEST_ARM64_NOP TEST_ARM64_NOP TEST_ARM64_NOP;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    if (virtual_tlb) {
        OK(uc_ctl_tlb_mode(uc, UC_TLB_VIRTUAL));
        OK(uc_hook_add(uc, &tlb_hook, UC_HOOK_TLB_FILL,
                       test_arm64_low_identity_tlb, NULL, 1, 0));
    }
    state.exits[0] = code_start + 8;
    state.exits[1] = 0xdead0000;
    state.exit_count = 2;
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_BLOCK, test_arm64_exit_change_block_hook,
                   &state, 1, 0));
    err = uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 0);
    TEST_CHECK(err == UC_ERR_OK);
    TEST_MSG("err %s", uc_strerror(err));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.changed);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(pc == code_start + 8);
    TEST_MSG("pc 0x%" PRIx64, pc);
    OK(uc_hook_del(uc, hook));
    if (virtual_tlb) {
        OK(uc_hook_del(uc, tlb_hook));
    }
    OK(uc_close(uc));
}

static void test_arm64_unmapped_exit_from_hook(void)
{
    test_arm64_unmapped_exit_case(false);
}

static void test_arm64_tlb_rejected_exit_from_hook(void)
{
    test_arm64_unmapped_exit_case(true);
}

#define TEST_ARM64_STR_X1_X2 "\x41\x00\x00\xf9"
#define TEST_ARM64_DATA (code_start + 0x2000)

typedef struct {
    size_t writes;
    size_t change_on_write;
    bool every_write;
    bool disable_exits;
    uint64_t exits[2];
    size_t exit_count;
} mem_exit_state;

static void test_arm64_mem_exit_hook(uc_engine *uc, uc_mem_type type,
                                     uint64_t address, int size,
                                     int64_t value, void *data)
{
    mem_exit_state *state = data;

    state->writes++;
    if (state->every_write) {
        uint64_t exit = code_start + 0x3000 + (state->writes & 1) * 0x100;
        uc_ctl_set_exits(uc, &exit, 1);
        return;
    }
    if (state->writes != state->change_on_write) {
        return;
    }
    if (state->disable_exits) {
        TEST_CHECK(uc_ctl_exits_disable(uc) == UC_ERR_OK);
    } else {
        TEST_CHECK(uc_ctl_set_exits(uc, state->exits, state->exit_count) ==
                   UC_ERR_OK);
    }
}

static uc_engine *test_arm64_mem_exit_setup(mem_exit_state *state,
                                            uc_hook *hook)
{
    uc_engine *uc;
    uint64_t exits[] = {code_start + 0x3000};
    uint64_t data = TEST_ARM64_DATA;
    uint64_t x1 = 0x1122334455667788;
    const char code[] = TEST_ARM64_STR_X1_X2 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
            TEST_ARM64_B_SELF;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &data));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, hook, UC_HOOK_MEM_WRITE, test_arm64_mem_exit_hook,
                   state, 1, 0));
    return uc;
}

static void test_arm64_mem_hook_exit_change_counts_once(void)
{
    uc_hook hook;
    mem_exit_state state = {0};
    uint64_t x0, pc, stored = 0;
    uc_engine *uc;

    state.change_on_write = 1;
    state.exits[0] = code_start + 0x3100;
    state.exit_count = 1;
    uc = test_arm64_mem_exit_setup(&state, &hook);
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 4));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    OK(uc_mem_read(uc, TEST_ARM64_DATA, &stored, sizeof(stored)));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(state.writes == 1);
    TEST_MSG("writes %zu", state.writes);
    TEST_CHECK(stored == 0x1122334455667788);
    TEST_CHECK(x0 == 3);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 16);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_mem_hook_exit_changes_do_not_livelock(void)
{
    uc_hook hook;
    mem_exit_state state = {0};
    uint64_t x0, pc;
    uc_engine *uc;

    state.every_write = true;
    uc = test_arm64_mem_exit_setup(&state, &hook);
    // Unbounded: the final `b .` runs until this short timeout.
    OK(uc_emu_start(uc, code_start, 0, 200000, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 1);
    TEST_CHECK(state.writes == 1);
    TEST_MSG("writes %zu", state.writes);
    TEST_CHECK(x0 == 4);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 20);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_mem_hook_exit_at_next_instruction(void)
{
    uc_hook hook;
    mem_exit_state state = {0};
    uint64_t x0, pc;
    uc_engine *uc;

    state.change_on_write = 1;
    state.exits[0] = code_start + 4;
    state.exit_count = 1;
    uc = test_arm64_mem_exit_setup(&state, &hook);
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 4));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(state.writes == 1);
    TEST_MSG("writes %zu", state.writes);
    TEST_CHECK(x0 == 0);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 4);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_sleep_ms(unsigned int ms)
{
#if defined(_WIN32)
    Sleep(ms);
#else
    struct timespec delay = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&delay, NULL);
#endif
}

typedef struct {
    bool entered;
    uc_err child_error;
    uint64_t child_x5;
} late_child_state;

static void test_arm64_late_child_hook(uc_engine *uc, uint64_t address,
                                       uint32_t size, void *data)
{
    late_child_state *state = data;
    uint64_t x5 = 0;

    if (state->entered) {
        return;
    }
    state->entered = true;
    // Outlive the parent's 100 ms timeout before starting the child.
    test_arm64_sleep_ms(500);
    TEST_CHECK(uc_reg_write(uc, UC_ARM64_REG_X5, &x5) == UC_ERR_OK);
    state->child_error =
        uc_emu_start(uc, code_start + 0x100, 0, 0, 2000000);
    TEST_CHECK(uc_reg_read(uc, UC_ARM64_REG_X5, &state->child_x5) ==
               UC_ERR_OK);
}

static void test_arm64_ancestor_timeout_skips_child(void)
{
    uc_engine *uc;
    uc_hook hook;
    late_child_state state = {0};
    uint64_t x0 = 0;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_B_SELF;
    // add x5, x5, #1; b -4
    const char child[] = "\xa5\x04\x00\x91" TEST_ARM64_B_BACK_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_late_child_hook,
                   &state, code_start, code_start));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, 0, 100000, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(state.entered);
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(state.child_x5 == 0);
    TEST_MSG("child x5 %" PRIu64, state.child_x5);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 1);
    TEST_CHECK(x0 == 0);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_timed_runs_finish_promptly(void)
{
    uc_engine *uc;
    uint64_t x0 = 0;
    uint64_t started, elapsed_ms;
    size_t timed_out_runs = 0;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    started = test_arm64_now_ms();
    for (int run = 0; run < 200; run++) {
        // A 1 s timeout per run: the timer must not outlive the short run.
        OK(uc_emu_start(uc, code_start, code_start + 8, 1000000, 2));
        timed_out_runs += test_arm64_query_timed_out(uc);
    }
    elapsed_ms = test_arm64_now_ms() - started;
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 400);
    TEST_MSG("x0 %" PRIu64, x0);
    TEST_CHECK(timed_out_runs == 0);
    TEST_CHECK(elapsed_ms < 1000);
    TEST_MSG("200 timed runs took %" PRIu64 " ms", elapsed_ms);
    OK(uc_close(uc));
}

// CPU time consumed by every thread of this process, in milliseconds.
static uint64_t test_arm64_process_cpu_ms(void)
{
#if defined(_WIN32)
    FILETIME created, exited, kernel, user;
    ULARGE_INTEGER k, u;

    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return (k.QuadPart + u.QuadPart) / 10000;
#else
    struct timespec now;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
    return (uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000;
#endif
}

static void test_arm64_sleep_once_hook(uc_engine *uc, uint64_t address,
                                       uint32_t size, void *data)
{
    bool *armed = data;

    if (*armed) {
        *armed = false;
        test_arm64_sleep_ms(300);
    }
}

static void test_arm64_prompt_finish_keeps_next_timeout(void)
{
    uc_engine *uc;
    uc_hook hook;
    uint64_t x0 = 0;
    uint64_t started, elapsed_ms, cpu_ms;
    bool sleep_armed = false;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    const char loop[] = TEST_ARM64_B_SELF;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, loop, sizeof(loop) - 1));
    OK(uc_mem_write(uc, code_start + 0x200, loop, sizeof(loop) - 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_sleep_once_hook,
                   &sleep_armed, code_start + 0x200, code_start + 0x200));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    // Alternate so each timed-out run follows a promptly finished one at the
    // same level, and each prompt run follows a timer that already fired.
    for (int round = 0; round < 3; round++) {
        OK(uc_emu_start(uc, code_start, code_start + 8, 1000000, 2));
        TEST_CHECK(test_arm64_query_timed_out(uc) == 0);

        started = test_arm64_now_ms();
        OK(uc_emu_start(uc, code_start + 0x100, 0, 100000, 0));
        elapsed_ms = test_arm64_now_ms() - started;
        TEST_CHECK_(test_arm64_query_timed_out(uc) == 1,
                    "round %d reports a timeout", round);
        // 100 ms timeout, less one coarse tick of the millisecond clock.
        TEST_CHECK_(elapsed_ms >= 80, "round %d ran %" PRIu64
                    " ms (>= 80) before timing out", round, elapsed_ms);

        OK(uc_emu_start(uc, code_start, code_start + 8, 1000000, 2));
        TEST_CHECK(test_arm64_query_timed_out(uc) == 0);

        // The guest sleeps in a hook through the whole 100 ms timeout, so the
        // timer's own CPU time dominates: a timer woken by the previous run's
        // stale signal would spin for those 100 ms instead of blocking.
        sleep_armed = true;
        cpu_ms = test_arm64_process_cpu_ms();
        OK(uc_emu_start(uc, code_start + 0x200, 0, 100000, 0));
        cpu_ms = test_arm64_process_cpu_ms() - cpu_ms;
        TEST_CHECK_(test_arm64_query_timed_out(uc) == 1,
                    "round %d sleeping run reports a timeout", round);
        TEST_CHECK_(cpu_ms < 50, "round %d sleeping run used %" PRIu64
                    " ms of CPU (< 50)", round, cpu_ms);
    }
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 12);
    TEST_MSG("x0 %" PRIu64, x0);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_unbounded_timeout_run_finishes(void)
{
    uc_engine *uc;
    uint64_t x0 = 0;
    uint64_t started, elapsed_ms;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    started = test_arm64_now_ms();
    // The largest timeout must neither fire nor delay the finished run.
    OK(uc_emu_start(uc, code_start, code_start + 8, UINT64_MAX, 2));
    elapsed_ms = test_arm64_now_ms() - started;
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 2);
    TEST_MSG("x0 %" PRIu64, x0);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(elapsed_ms < 1000);
    TEST_MSG("run took %" PRIu64 " ms", elapsed_ms);
    OK(uc_close(uc));
}

// Extra wall time allowed for 2,000 short timed runs over 2,000 interleaved
// untimed ones. At the base revision (a timer thread created and joined per
// run) the extra time measured 117-142 ms on Release and 109-148 ms on Debug;
// with a persistent timer it measured -0.7 to +0.5 ms.
#define TEST_ARM64_TIMED_RUNS_EXTRA_US 20000

static uint64_t test_arm64_now_us(void)
{
#if defined(_WIN32)
    LARGE_INTEGER now, frequency;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&frequency);
    return (uint64_t)(now.QuadPart / frequency.QuadPart) * 1000000 +
           (uint64_t)(now.QuadPart % frequency.QuadPart) * 1000000 /
               (uint64_t)frequency.QuadPart;
#else
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + (uint64_t)now.tv_nsec / 1000;
#endif
}

static uint64_t test_arm64_time_short_run_us(uc_engine *uc, uint64_t timeout,
                                             size_t *timed_out_runs)
{
    uint64_t started = test_arm64_now_us();
    uint64_t elapsed;

    OK(uc_emu_start(uc, code_start, code_start + 8, timeout, 2));
    elapsed = test_arm64_now_us() - started;
    *timed_out_runs += test_arm64_query_timed_out(uc);
    return elapsed;
}

static void test_arm64_many_timed_runs_reuse_timer(void)
{
    uc_engine *uc;
    uint64_t x0 = 0;
    uint64_t untimed_us = 0, timed_us = 0;
    size_t timed_out_runs = 0;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    // Translate the code and install the count hook before measuring.
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 2));
    // Interleaved untimed runs measure this host and build under the same
    // conditions as the timed ones.
    for (int run = 0; run < 2000; run++) {
        untimed_us += test_arm64_time_short_run_us(uc, 0, &timed_out_runs);
        timed_us +=
            test_arm64_time_short_run_us(uc, 1000000, &timed_out_runs);
    }
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 8002);
    TEST_MSG("x0 %" PRIu64, x0);
    TEST_CHECK(timed_out_runs == 0);
    // A timer thread created and joined per run costs 50-70 us on Windows.
    TEST_CHECK(timed_us < untimed_us + TEST_ARM64_TIMED_RUNS_EXTRA_US);
    TEST_MSG("2000 runs took %" PRIu64 " us timed, %" PRIu64
             " us untimed (allowed extra %d us)",
             timed_us, untimed_us, TEST_ARM64_TIMED_RUNS_EXTRA_US);
    OK(uc_close(uc));
}

// add x1, x1, #1
#define TEST_ARM64_ADD_X1_1 "\x21\x04\x00\x91"

static void test_arm64_disarmed_timer_never_fires_late(void)
{
    uc_engine *uc;
    uc_hook hook;
    uint64_t x0 = 0, x1 = 0, pc = 0;
    bool sleep_armed = false;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    const char slow[] =
        TEST_ARM64_ADD_X1_1 TEST_ARM64_ADD_X1_1 TEST_ARM64_ADD_X1_1;
    const uint64_t slow_start = code_start + 0x300;
    const uint64_t slow_end = slow_start + sizeof(slow) - 1;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, slow_start, slow, sizeof(slow) - 1));
    // The first slow instruction sleeps 300 ms, outliving the 50 ms
    // deadline that the previous, promptly finished run armed.
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_sleep_once_hook,
                   &sleep_armed, slow_start, slow_start));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    for (int round = 0; round < 2; round++) {
        for (int follow_up_timeout = 0; follow_up_timeout < 2;
             follow_up_timeout++) {
            OK(uc_emu_start(uc, code_start, code_start + 8, 50000, 2));
            TEST_CHECK(test_arm64_query_timed_out(uc) == 0);

            x1 = 0;
            OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
            sleep_armed = true;
            // Untimed, then with a 2 s timeout of its own.
            OK(uc_emu_start(uc, slow_start, slow_end,
                            follow_up_timeout ? 2000000 : 0, 0));
            OK(uc_reg_read(uc, UC_ARM64_REG_X1, &x1));
            OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
            TEST_CHECK_(!sleep_armed, "round %d/%d slept", round,
                        follow_up_timeout);
            TEST_CHECK_(test_arm64_query_timed_out(uc) == 0,
                        "round %d/%d reports no timeout", round,
                        follow_up_timeout);
            TEST_CHECK_(x1 == 3 && pc == slow_end,
                        "round %d/%d ran to the end: x1 %" PRIu64
                        ", pc 0x%" PRIx64,
                        round, follow_up_timeout, x1, pc);
        }
    }
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 8);
    TEST_MSG("x0 %" PRIu64, x0);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

#if defined(_WIN32)
#include <tlhelp32.h>
#elif defined(__linux__)
#include <dirent.h>

static size_t test_arm64_count_dir_entries(const char *path)
{
    DIR *dir = opendir(path);
    struct dirent *entry;
    size_t count = 0;

    if (dir == NULL) {
        return 0;
    }
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] != '.') {
            count++;
        }
    }
    closedir(dir);
    return count;
}
#endif

static size_t test_arm64_process_thread_count(void)
{
#if defined(_WIN32)
    THREADENTRY32 entry;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    DWORD pid = GetCurrentProcessId();
    size_t count = 0;

    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    entry.dwSize = sizeof(entry);
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID == pid) {
                count++;
            }
            entry.dwSize = sizeof(entry);
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return count;
#elif defined(__linux__)
    return test_arm64_count_dir_entries("/proc/self/task");
#else
    return 0;
#endif
}

static size_t test_arm64_process_handle_count(void)
{
#if defined(_WIN32)
    DWORD count = 0;

    GetProcessHandleCount(GetCurrentProcess(), &count);
    return count;
#elif defined(__linux__)
    return test_arm64_count_dir_entries("/proc/self/fd");
#else
    return 0;
#endif
}

static void test_arm64_nested_timed_child_hook(uc_engine *uc, uint64_t address,
                                               uint32_t size, void *data)
{
    // A timed child gives the engine a second level's timer.
    TEST_CHECK(uc_emu_start(uc, code_start + 0x100, code_start + 0x104,
                            1000000, 1) == UC_ERR_OK);
}

static void test_arm64_timed_engine_cycle(void)
{
    uc_engine *uc;
    uc_hook hook;
    uint64_t x0 = 0, x5 = 0;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    // add x5, x5, #1
    const char child[] = "\xa5\x04\x00\x91";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_nested_timed_child_hook,
                   NULL, code_start + 4, code_start + 4));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + 8, 1000000, 2));
    OK(uc_emu_start(uc, code_start, code_start + 8, 1000000, 2));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X5, &x5));
    TEST_CHECK(x0 == 4 && x5 == 2);
    TEST_MSG("x0 %" PRIu64 ", x5 %" PRIu64, x0, x5);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_timed_engine_cycles_release_threads(void)
{
    size_t threads_before, handles_before, threads_after, handles_after;

    // Warm up lazily created process-wide state first.
    test_arm64_timed_engine_cycle();
    threads_before = test_arm64_process_thread_count();
    handles_before = test_arm64_process_handle_count();
    for (int cycle = 0; cycle < 100; cycle++) {
        test_arm64_timed_engine_cycle();
    }
    threads_after = test_arm64_process_thread_count();
    handles_after = test_arm64_process_handle_count();
    // Each cycle uses two timer levels; a leak of either grows by >= 100.
    TEST_CHECK(threads_after <= threads_before + 8);
    TEST_MSG("threads %zu -> %zu", threads_before, threads_after);
    TEST_CHECK(handles_after <= handles_before + 32);
    TEST_MSG("handles %zu -> %zu", handles_before, handles_after);
}

static void test_arm64_count_tb_generated(uc_engine *uc, uc_tb *cur,
                                          uc_tb *prev, void *data)
{
    (*(size_t *)data)++;
}

static size_t test_arm64_translations_for_count(size_t count)
{
    uc_engine *uc;
    uc_hook hook;
    size_t generated = 0;
    uint64_t x0 = 0;
    // add x0, x0, #1 (x3); b -12
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 "\xfd\xff\xff\x17";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_EDGE_GENERATED,
                   test_arm64_count_tb_generated, &generated, 1, 0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_emu_start(uc, code_start, code_start + code_len,
                    TEST_ARM64_RUN_BOUND_US, count));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == count / 4 * 3);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
    return generated;
}

static void test_arm64_count_bound_reuses_translations(void)
{
    size_t shorter = test_arm64_translations_for_count(2000);
    size_t longer = test_arm64_translations_for_count(4000);

    // Only the final TCG_MAX_INSNS instructions need count-specific TBs.
    TEST_CHECK(shorter == longer);
    TEST_MSG("generated %zu for 2000, %zu for 4000", shorter, longer);
    TEST_CHECK(shorter <= 512 / 4 + 2);
}

typedef struct {
    size_t block_calls;
} stale_exit_state;

static void test_arm64_stale_exit_combined_cb(uc_engine *uc, uint64_t address,
                                              uint32_t size, void *data)
{
    stale_exit_state *state = data;
    // Block callbacks report the two-instruction block at address 0.
    if (size == 8) {
        state->block_calls++;
    }
}

static void test_arm64_combined_hook_skips_stale_exit_block(void)
{
    uc_engine *uc;
    uc_hook mem_hook;
    uc_hook combined_hook;
    mem_exit_state mem_state = {0};
    stale_exit_state state = {0};
    uint64_t exits[] = {code_start + 0x3000};
    uint64_t data = TEST_ARM64_DATA;
    uint64_t pc;
    uc_err err;
    // 0x0000: nop; b 0x100
    // 0x0100: str x1, [x2]; b 0x0
    // Both blocks share a page, so the branches are direct-linked.
    const char low[] = TEST_ARM64_NOP "\x3f\x00\x00\x14";
    const char code[] = TEST_ARM64_STR_X1_X2 "\xbf\xff\xff\x17";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_map(uc, 0, 0x1000, UC_PROT_ALL));
    OK(uc_mem_write(uc, 0, low, sizeof(low) - 1));
    OK(uc_mem_write(uc, 0x100, code, sizeof(code) - 1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &data));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    // Disabling exits on the third store makes `until` (0) the exit; the run
    // must stop at 0 without a block callback there. Exit 0 is never
    // invalidated, so the block at 0 stays linked (x86 covers the case where
    // no instruction boundary precedes that link).
    mem_state.change_on_write = 3;
    mem_state.disable_exits = true;
    OK(uc_hook_add(uc, &mem_hook, UC_HOOK_MEM_WRITE, test_arm64_mem_exit_hook,
                   &mem_state, 1, 0));
    OK(uc_hook_add(uc, &combined_hook, UC_HOOK_BLOCK | UC_HOOK_CODE,
                   test_arm64_stale_exit_combined_cb, &state, 0, 0));
    err = uc_emu_start(uc, 0x100, 0, TEST_ARM64_RUN_BOUND_US, 0);
    TEST_CHECK(err == UC_ERR_OK);
    TEST_MSG("err %s", uc_strerror(err));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(mem_state.writes == 3);
    TEST_CHECK(state.block_calls == 2);
    TEST_MSG("block calls %zu", state.block_calls);
    TEST_CHECK(pc == 0);
    TEST_MSG("pc 0x%" PRIx64, pc);
    OK(uc_hook_del(uc, combined_hook));
    OK(uc_hook_del(uc, mem_hook));
    OK(uc_close(uc));
}

typedef struct {
    size_t calls;
    bool far_exit;
} code_exit_state;

static void test_arm64_code_exit_hook(uc_engine *uc, uint64_t address,
                                      uint32_t size, void *data)
{
    code_exit_state *state = data;
    // Step pattern: stop at the next instruction. Far: move a distant exit.
    uint64_t exit = state->far_exit
                        ? code_start + 0x3000 + (state->calls & 1) * 0x100
                        : address + size;

    state->calls++;
    uc_ctl_set_exits(uc, &exit, 1);
}

static void test_arm64_code_exit_run(code_exit_state *state, size_t count,
                                     uint64_t *x0, uint64_t *pc,
                                     size_t *timed_out)
{
    uc_engine *uc;
    uc_hook hook;
    uint64_t exits[] = {code_start + 0x3000};
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_B_SELF;

    *x0 = 0;
    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, x0));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_code_exit_hook, state,
                   1, 0));
    OK(uc_emu_start(uc, code_start, 0, 300000, count));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, pc));
    *timed_out = test_arm64_query_timed_out(uc);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

static void test_arm64_code_hook_step_exit_case(size_t count)
{
    code_exit_state state = {0};
    uint64_t x0, pc;
    size_t timed_out;

    test_arm64_code_exit_run(&state, count, &x0, &pc, &timed_out);
    TEST_CHECK(timed_out == 0);
    TEST_CHECK(x0 == 1);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64 " calls %zu", x0, pc,
             state.calls);
    TEST_CHECK(pc == code_start + 4);
    TEST_CHECK(state.calls == 1);
}

static void test_arm64_code_hook_step_exit_unbounded(void)
{
    test_arm64_code_hook_step_exit_case(0);
}

static void test_arm64_code_hook_step_exit_counted(void)
{
    test_arm64_code_hook_step_exit_case(3);
}

static void test_arm64_code_hook_far_exit_every_call(void)
{
    code_exit_state state = {0};
    uint64_t x0, pc;
    size_t timed_out;

    state.far_exit = true;
    test_arm64_code_exit_run(&state, 5, &x0, &pc, &timed_out);
    TEST_CHECK(timed_out == 0);
    TEST_CHECK(x0 == 4);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64 " calls %zu", x0, pc,
             state.calls);
    TEST_CHECK(pc == code_start + 16);
    TEST_CHECK(state.calls == 5);
}

typedef struct {
    bool entered;
    uc_err child_error;
} nested_exit_state;

static void test_arm64_nested_exit_child_hook(uc_engine *uc, uint64_t address,
                                              uint32_t size, void *data)
{
    uint64_t exits[] = {code_start + 8};
    TEST_CHECK(uc_ctl_set_exits(uc, exits, 1) == UC_ERR_OK);
}

static void test_arm64_nested_exit_parent_hook(uc_engine *uc, uint64_t address,
                                               uint32_t size, void *data)
{
    nested_exit_state *state = data;

    if (state->entered) {
        return;
    }
    state->entered = true;
    state->child_error = uc_emu_start(uc, code_start + 0x100, 0, 0, 1);
}

static void test_arm64_nested_child_exit_change_reaches_parent(void)
{
    uc_engine *uc;
    uc_hook parent_hook;
    uc_hook child_hook;
    nested_exit_state state = {0};
    uint64_t exits[] = {code_start + 0x3000};
    uint64_t x0 = 0;
    uint64_t pc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_B_SELF;
    const char child[] = TEST_ARM64_NOP;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &parent_hook, UC_HOOK_CODE,
                   test_arm64_nested_exit_parent_hook, &state, code_start,
                   code_start));
    OK(uc_hook_add(uc, &child_hook, UC_HOOK_CODE,
                   test_arm64_nested_exit_child_hook, NULL, code_start + 0x100,
                   code_start + 0x100));
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 50));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(state.entered);
    TEST_CHECK(state.child_error == UC_ERR_OK);
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 2);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 8);
    OK(uc_hook_del(uc, child_hook));
    OK(uc_hook_del(uc, parent_hook));
    OK(uc_close(uc));
}

static void test_arm64_mem_hook_exit_next_instruction_unbounded(void)
{
    uc_hook hook;
    mem_exit_state state = {0};
    uint64_t x0, pc;
    uc_engine *uc;

    state.change_on_write = 1;
    state.exits[0] = code_start + 8;
    state.exit_count = 1;
    uc = test_arm64_mem_exit_setup(&state, &hook);
    // No code hook and no count: only instruction-boundary checks can stop.
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(state.writes == 1);
    TEST_CHECK(x0 == 1);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 8);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

#define TEST_ARM64_BRK "\x00\x00\x20\xd4"

typedef struct {
    size_t calls;
    bool once;
    bool child;
    bool entered;
    uc_err child_error;
} block_exit_state;

static void test_arm64_block_exit_hook(uc_engine *uc, uint64_t address,
                                       uint32_t size, void *data)
{
    block_exit_state *state = data;
    uint64_t exits[] = {code_start + 16};

    state->calls++;
    if (state->child) {
        // The child's code hook changes the exits on the parent's behalf.
        if (!state->entered) {
            state->entered = true;
            state->child_error =
                uc_emu_start(uc, code_start + 0x100, 0, 0, 1);
        }
        return;
    }
    if (!state->once || state->calls == 1) {
        uc_ctl_set_exits(uc, exits, 1);
    }
}

static void test_arm64_child_sets_exits_hook(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *data)
{
    uint64_t exits[] = {code_start + 16};
    TEST_CHECK(uc_ctl_set_exits(uc, exits, 1) == UC_ERR_OK);
}

// add x0, #1 (x4); brk #0, with exits [code_start + 16]. Every block hook in
// @states re-sets the exits; the run must reach the exit with each block
// callback fired once for the single block entry.
static void test_arm64_block_exit_run(block_exit_state *states,
                                      size_t hook_count, size_t count)
{
    uc_engine *uc;
    uc_hook hooks[2];
    uc_hook child_hook = 0;
    uint64_t exits[] = {code_start + 16};
    uint64_t x0 = 0;
    uint64_t pc;
    size_t timed_out;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_BRK;
    const char child[] = TEST_ARM64_NOP;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    for (size_t i = 0; i < hook_count; i++) {
        OK(uc_hook_add(uc, &hooks[i], UC_HOOK_BLOCK,
                       test_arm64_block_exit_hook, &states[i], code_start,
                       code_start + 0xff));
    }
    if (states[0].child) {
        OK(uc_hook_add(uc, &child_hook, UC_HOOK_CODE,
                       test_arm64_child_sets_exits_hook, NULL,
                       code_start + 0x100, code_start + 0x100));
    }
    OK(uc_emu_start(uc, code_start, 0, 300000, count));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    timed_out = test_arm64_query_timed_out(uc);
    TEST_CHECK(timed_out == 0);
    TEST_CHECK(x0 == 4);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64 " calls %zu", x0, pc,
             states[0].calls);
    TEST_CHECK(pc == code_start + 16);
    for (size_t i = 0; i < hook_count; i++) {
        TEST_CHECK(states[i].calls == 1);
        TEST_MSG("hook %zu calls %zu", i, states[i].calls);
    }
    if (child_hook) {
        OK(uc_hook_del(uc, child_hook));
    }
    for (size_t i = 0; i < hook_count; i++) {
        OK(uc_hook_del(uc, hooks[i]));
    }
    OK(uc_close(uc));
}

static void test_arm64_block_hook_exit_every_call_unbounded(void)
{
    block_exit_state state = {0};
    test_arm64_block_exit_run(&state, 1, 0);
}

static void test_arm64_block_hook_exit_every_call_counted(void)
{
    block_exit_state state = {0};
    test_arm64_block_exit_run(&state, 1, 10);
}

static void test_arm64_two_block_hooks_exit_every_call(void)
{
    block_exit_state states[2] = {{0}};
    test_arm64_block_exit_run(states, 2, 0);
}

static void test_arm64_block_hook_exit_once(void)
{
    block_exit_state state = {0};
    state.once = true;
    test_arm64_block_exit_run(&state, 1, 0);
    memset(&state, 0, sizeof(state));
    state.once = true;
    test_arm64_block_exit_run(&state, 1, 50);
}

static void test_arm64_block_hook_nested_child_exit(void)
{
    block_exit_state state = {0};
    state.child = true;
    test_arm64_block_exit_run(&state, 1, 50);
    TEST_CHECK(state.entered);
    TEST_CHECK(state.child_error == UC_ERR_OK);
}

typedef struct {
    size_t block_a;
    size_t block_b;
    size_t branches;
} linked_exit_state;

static void test_arm64_linked_exit_block_cb(uc_engine *uc, uint64_t address,
                                            uint32_t size, void *data)
{
    linked_exit_state *state = data;
    if (address == code_start) {
        state->block_a++;
    } else if (address == code_start + 0x10) {
        state->block_b++;
    }
}

static void test_arm64_linked_exit_branch_cb(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *data)
{
    linked_exit_state *state = data;
    uint64_t exits[1];

    // Passes 1-2 and 4 keep the exits so A and B get direct-linked; pass 3
    // re-sets a distant exit and pass 5 stops at A's next entry.
    state->branches++;
    if (state->branches == 3) {
        exits[0] = code_start + 0x3000;
    } else if (state->branches == 5) {
        exits[0] = code_start;
    } else {
        return;
    }
    uc_ctl_set_exits(uc, exits, 1);
}

static void test_arm64_linked_block_counts_with_exit_changes(void)
{
    uc_engine *uc;
    uc_hook block_hook;
    uc_hook branch_hook;
    linked_exit_state state = {0};
    uint64_t exits[] = {code_start + 0x3000};
    uint64_t x0 = 0, x1 = 0, pc;
    // A 0x1000: add x0, #1; b 0x1010
    // B 0x1010: add x1, x1, #1; b 0x1000
    const char code[] = TEST_ARM64_ADD_X0_1 "\x03\x00\x00\x14"
        TEST_ARM64_NOP TEST_ARM64_NOP "\x21\x04\x00\x91"
            "\xfb\xff\xff\x17";

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    OK(uc_hook_add(uc, &block_hook, UC_HOOK_BLOCK,
                   test_arm64_linked_exit_block_cb, &state, 1, 0));
    OK(uc_hook_add(uc, &branch_hook, UC_HOOK_CODE,
                   test_arm64_linked_exit_branch_cb, &state, code_start + 4,
                   code_start + 4));
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == 5);
    TEST_CHECK(x1 == 5);
    TEST_CHECK(pc == code_start);
    TEST_CHECK(state.block_a == x0);
    TEST_CHECK(state.block_b == x1);
    TEST_MSG("A %zu B %zu x0 %" PRIu64 " x1 %" PRIu64, state.block_a,
             state.block_b, x0, x1);
    OK(uc_hook_del(uc, branch_hook));
    OK(uc_hook_del(uc, block_hook));
    OK(uc_close(uc));
}

static void test_arm64_enable_exits_hook(uc_engine *uc, uint64_t address,
                                         uint32_t size, void *data)
{
    uint64_t exits[] = {code_start + 8, code_start + 16};

    if ((*(size_t *)data)++ != 0) {
        return;
    }
    TEST_CHECK(uc_ctl_exits_enable(uc) == UC_ERR_OK);
    TEST_CHECK(uc_ctl_set_exits(uc, exits, 2) == UC_ERR_OK);
}

// Documented carve-out (unicorn.h): enabling exits from a hook takes effect at
// the next translated block, so code_start + 8 in the current block is passed.
static void test_arm64_enable_exits_from_hook_next_block(void)
{
    uc_engine *uc;
    uc_hook hook;
    size_t calls = 0;
    uint64_t x0 = 0, pc;
    uc_err err;
    // 0x1000: add x0 (x3); b 0x1010   0x1010: add x0 (x2); brk
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 "\x01\x00\x00\x14" TEST_ARM64_ADD_X0_1
            TEST_ARM64_ADD_X0_1 TEST_ARM64_BRK;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_enable_exits_hook,
                   &calls, code_start, code_start));
    err = uc_emu_start(uc, code_start, code_start + 0x100,
                       TEST_ARM64_RUN_BOUND_US, 0);
    TEST_CHECK(err == UC_ERR_OK);
    TEST_MSG("err %s", uc_strerror(err));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(calls == 1);
    TEST_CHECK(x0 == 3);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    TEST_CHECK(pc == code_start + 16);
    OK(uc_hook_del(uc, hook));
    OK(uc_close(uc));
}

enum {
    CONT_CODE_ONCE,  // code hook at hook_at sets the exits once
    CONT_CODE_LOOP,  // code hook at the loop head sets the exits every pass
    CONT_MEM,        // memory hook of a mid-block str sets the exits once
    CONT_CHILD,      // code hook at hook_at runs a child that sets the exits
};

typedef struct {
    uint64_t addresses[16];
    size_t blocks;
} block_list;

typedef struct {
    int kind;
    uint64_t hook_at;
    bool done;
    uc_err child_error;
} continuation_state;

static void test_arm64_record_block(uc_engine *uc, uint64_t address,
                                    uint32_t size, void *data)
{
    block_list *list = data;
    if (list->blocks < 16) {
        list->addresses[list->blocks] = address;
    }
    list->blocks++;
}

static void test_arm64_continuation_set_exits(uc_engine *uc, uint64_t exit)
{
    TEST_CHECK(uc_ctl_set_exits(uc, &exit, 1) == UC_ERR_OK);
}

static void test_arm64_continuation_code_cb(uc_engine *uc, uint64_t address,
                                            uint32_t size, void *data)
{
    continuation_state *state = data;

    if (state->kind == CONT_CODE_LOOP) {
        test_arm64_continuation_set_exits(uc, code_start + 12);
        return;
    }
    if (state->done) {
        return;
    }
    state->done = true;
    if (state->kind == CONT_CHILD) {
        state->child_error = uc_emu_start(uc, code_start + 0x100, 0, 0, 1);
    } else {
        test_arm64_continuation_set_exits(uc, code_start + 16);
    }
}

static void test_arm64_continuation_child_cb(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *data)
{
    test_arm64_continuation_set_exits(uc, code_start + 16);
}

static void test_arm64_continuation_mem_cb(uc_engine *uc, uc_mem_type type,
                                           uint64_t address, int size,
                                           int64_t value, void *data)
{
    continuation_state *state = data;
    if (!state->done) {
        state->done = true;
        test_arm64_continuation_set_exits(uc, code_start + 16);
    }
}

// A hook changes the exits mid-block. The exit change restarts the TB at the
// next instruction, which continues the same block entry: block callbacks
// must fire only at real block starts, once per entry.
static void test_arm64_continuation_case(int kind, uint64_t hook_at,
                                         size_t count, size_t block_hooks,
                                         uint64_t expected_x0,
                                         uint64_t expected_pc,
                                         size_t expected_blocks)
{
    uc_engine *uc;
    uc_hook hooks[2], code_hook, extra_hook = 0;
    block_list lists[2] = {{{0}}};
    continuation_state state = {0};
    uint64_t exits[1];
    uint64_t x0 = 0, x1 = 5, pc;
    uint64_t data = TEST_ARM64_DATA;
    const char straight[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_BRK;
    // add x0, #1; subs x1, x1, #1; b.ne code_start; brk
    const char loop[] = TEST_ARM64_ADD_X0_1 "\x21\x04\x00\xf1"
        "\xc1\xff\xff\x54" TEST_ARM64_BRK;
    // add x0, #1; str x1, [x2]; add x0, #1; add x0, #1; brk
    const char store[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_STR_X1_X2
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_BRK;
    const char child[] = TEST_ARM64_NOP;
    const char *code = kind == CONT_CODE_LOOP ? loop
                       : kind == CONT_MEM     ? store
                                              : straight;
    size_t code_size = kind == CONT_CODE_LOOP ? sizeof(loop) - 1
                       : kind == CONT_MEM     ? sizeof(store) - 1
                                              : sizeof(straight) - 1;

    state.kind = kind;
    state.hook_at = hook_at;
    exits[0] = kind == CONT_CODE_LOOP ? code_start + 12 : code_start + 16;
    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, code_size,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, code_start + 0x100, child, sizeof(child) - 1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &data));
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 1));
    for (size_t i = 0; i < block_hooks; i++) {
        OK(uc_hook_add(uc, &hooks[i], UC_HOOK_BLOCK, test_arm64_record_block,
                       &lists[i], code_start, code_start + 0xff));
    }
    if (kind == CONT_MEM) {
        OK(uc_hook_add(uc, &code_hook, UC_HOOK_MEM_WRITE,
                       test_arm64_continuation_mem_cb, &state, 1, 0));
    } else {
        OK(uc_hook_add(uc, &code_hook, UC_HOOK_CODE,
                       test_arm64_continuation_code_cb, &state, hook_at,
                       hook_at));
    }
    if (kind == CONT_CHILD) {
        OK(uc_hook_add(uc, &extra_hook, UC_HOOK_CODE,
                       test_arm64_continuation_child_cb, NULL,
                       code_start + 0x100, code_start + 0x100));
    }
    OK(uc_emu_start(uc, code_start, 0, TEST_ARM64_RUN_BOUND_US, count));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
    TEST_CHECK(test_arm64_query_timed_out(uc) == 0);
    TEST_CHECK(x0 == expected_x0);
    TEST_CHECK(pc == expected_pc);
    TEST_MSG("x0 %" PRIu64 " pc 0x%" PRIx64, x0, pc);
    if (kind == CONT_CHILD) {
        TEST_CHECK(state.child_error == UC_ERR_OK);
    }
    for (size_t i = 0; i < block_hooks; i++) {
        TEST_CHECK(lists[i].blocks == expected_blocks);
        TEST_MSG("hook %zu blocks %zu: 0x%" PRIx64 " 0x%" PRIx64
                 " 0x%" PRIx64,
                 i, lists[i].blocks, lists[i].addresses[0],
                 lists[i].addresses[1], lists[i].addresses[2]);
        for (size_t b = 0; b < expected_blocks && b < 16; b++) {
            TEST_CHECK(lists[i].addresses[b] == code_start);
        }
    }
    if (extra_hook) {
        OK(uc_hook_del(uc, extra_hook));
    }
    OK(uc_hook_del(uc, code_hook));
    for (size_t i = 0; i < block_hooks; i++) {
        OK(uc_hook_del(uc, hooks[i]));
    }
    OK(uc_close(uc));
}

static void test_arm64_continuation_straight(size_t block_hooks)
{
    const size_t counts[] = {0, 50};
    const uint64_t hook_at[] = {code_start, code_start + 4};

    for (size_t h = 0; h < 2; h++) {
        for (size_t c = 0; c < 2; c++) {
            test_arm64_continuation_case(CONT_CODE_ONCE, hook_at[h], counts[c],
                                         block_hooks, 4, code_start + 16, 1);
        }
    }
}

static void test_arm64_exit_change_continues_block_inline(void)
{
    test_arm64_continuation_straight(1);
}

static void test_arm64_exit_change_continues_block_generic(void)
{
    test_arm64_continuation_straight(2);
}

static void test_arm64_exit_change_loop_blocks(void)
{
    for (size_t hooks = 1; hooks <= 2; hooks++) {
        test_arm64_continuation_case(CONT_CODE_LOOP, code_start, 0, hooks, 5,
                                     code_start + 12, 5);
    }
}

static void test_arm64_mem_exit_change_continues_block(void)
{
    for (size_t hooks = 1; hooks <= 2; hooks++) {
        test_arm64_continuation_case(CONT_MEM, 0, 0, hooks, 3,
                                     code_start + 16, 1);
    }
}

static void test_arm64_child_exit_change_continues_block(void)
{
    for (size_t hooks = 1; hooks <= 2; hooks++) {
        test_arm64_continuation_case(CONT_CHILD, code_start + 4, 50, hooks, 4,
                                     code_start + 16, 1);
    }
}

static bool
test_arm64_block_invalid_mem_read_write_sync_cb(uc_engine *uc, int type,
                                                uint64_t address, int size,
                                                int64_t value, void *user_data)
{
    return 0;
}

static void test_arm64_block_invalid_mem_read_write_sync(void)
{
    uc_engine *uc;
    // mov x0, #1
    // mov x1, #2
    // ldr x0, [x1]
    const char code[] = "\x20\x00\x80\xd2\x41\x00\x80\xd2\x20\x00\x40\xf9";
    uint64_t r_pc, r_x0, r_x1;
    uc_hook hk;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);

    OK(uc_hook_add(uc, &hk, UC_HOOK_MEM_READ,
                   test_arm64_block_invalid_mem_read_write_sync_cb, NULL, 1,
                   0));

    uc_assert_err(
        UC_ERR_READ_UNMAPPED,
        uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_PC, &r_pc));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &r_x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X1, &r_x1));

    TEST_CHECK(r_pc == code_start + 8);
    TEST_CHECK(r_x0 == 1);
    TEST_CHECK(r_x1 == 2);

    OK(uc_close(uc));
}

static void test_arm64_mmu(void)
{
    uc_engine *uc;
    char *data;
    char tlbe[8];
    uint64_t x0, x1, x2;
    /*
     * Not exact the binary, but aarch64-linux-gnu-as generate this code and
     reference sometimes data after ttb0_base.
     * // Read data from physical address
     * ldr X0, =0x40000000
     * ldr X1, [X0]

     * // Initialize translation table control registers
     * ldr X0, =0x180803F20
     * msr TCR_EL1, X0
     * ldr X0, =0xFFFFFFFF
     * msr MAIR_EL1, X0

     * // Set translation table
     * adr X0, ttb0_base
     * msr TTBR0_EL1, X0

     * // Enable caches and the MMU
     * mrs X0, SCTLR_EL1
     * orr X0, X0, #(0x1 << 2) // The C bit (data cache).
     * orr X0, X0, #(0x1 << 12) // The I bit (instruction cache)
     * orr X0, X0, #0x1 // The M bit (MMU).
     * msr SCTLR_EL1, X0
     * dsb SY
     * isb

     * // Read the same memory area through virtual address
     * ldr X0, =0x80000000
     * ldr X2, [X0]
     *
     * // Stop
     * b .
     */
    char code[] = "\x00\x81\x00\x58\x01\x00\x40\xf9\x00\x81\x00\x58\x40\x20\x18"
                  "\xd5\x00\x81\x00\x58\x00\xa2\x18\xd5\x40\x7f\x00\x10\x00\x20"
                  "\x18\xd5\x00\x10\x38\xd5\x00\x00\x7e\xb2\x00\x00\x74\xb2\x00"
                  "\x00\x40\xb2\x00\x10\x18\xd5\x9f\x3f\x03\xd5\xdf\x3f\x03\xd5"
                  "\xe0\x7f\x00\x58\x02\x00\x40\xf9\x00\x00\x00\x14\x1f\x20\x03"
                  "\xd5\x1f\x20\x03\xd5\x1F\x20\x03\xD5\x1F\x20\x03\xD5";

    data = malloc(0x1000);
    TEST_CHECK(data != NULL);

    OK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &uc));
    OK(uc_ctl_tlb_mode(uc, UC_TLB_CPU));
    OK(uc_mem_map(uc, 0, 0x2000, UC_PROT_ALL));
    OK(uc_mem_write(uc, 0, code, sizeof(code) - 1));

    // generate tlb entries
    tlbe[0] = 0x41;
    tlbe[1] = 0x07;
    tlbe[2] = 0;
    tlbe[3] = 0;
    tlbe[4] = 0;
    tlbe[5] = 0;
    tlbe[6] = 0;
    tlbe[7] = 0;
    OK(uc_mem_write(uc, 0x1000, tlbe, sizeof(tlbe)));
    tlbe[3] = 0x40;
    OK(uc_mem_write(uc, 0x1008, tlbe, sizeof(tlbe)));
    OK(uc_mem_write(uc, 0x1010, tlbe, sizeof(tlbe)));
    OK(uc_mem_write(uc, 0x1018, tlbe, sizeof(tlbe)));

    // mentioned data referenced by the asm generated my aarch64-linux-gnu-as
    tlbe[0] = 0;
    tlbe[1] = 0;
    OK(uc_mem_write(uc, 0x1020, tlbe, sizeof(tlbe)));
    tlbe[0] = 0x20;
    tlbe[1] = 0x3f;
    tlbe[2] = 0x80;
    tlbe[3] = 0x80;
    tlbe[4] = 0x1;
    OK(uc_mem_write(uc, 0x1028, tlbe, sizeof(tlbe)));
    tlbe[0] = 0xff;
    tlbe[1] = 0xff;
    tlbe[2] = 0xff;
    tlbe[3] = 0xff;
    tlbe[4] = 0x00;
    OK(uc_mem_write(uc, 0x1030, tlbe, sizeof(tlbe)));
    tlbe[0] = 0x00;
    tlbe[1] = 0x00;
    tlbe[2] = 0x00;
    tlbe[3] = 0x80;
    OK(uc_mem_write(uc, 0x1038, tlbe, sizeof(tlbe)));

    for (size_t i = 0; i < 0x1000; i++) {
        data[i] = 0x44;
    }
    OK(uc_mem_map_ptr(uc, 0x40000000, 0x1000, UC_PROT_READ, data));

    OK(uc_emu_start(uc, 0, 0x44, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_read(uc, UC_ARM64_REG_X2, &x2));

    TEST_CHECK(x0 == 0x80000000);
    TEST_CHECK(x1 == 0x4444444444444444);
    TEST_CHECK(x2 == 0x4444444444444444);
    free(data);
    OK(uc_close(uc));
}

static void test_arm64_pc_wrap(void)
{
    uc_engine *uc;
    // add x1 x2
    char add_x1_x2[] = "\x20\x00\x02\x8b";
    // add x1 x3
    char add_x1_x3[] = "\x20\x00\x03\x8b";
    uint64_t x0, x1, x2, x3;
    uint64_t pc = 0xFFFFFFFFFFFFFFFCULL;
    uint64_t page = 0xFFFFFFFFFFFFF000ULL;

    OK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &uc));
    OK(uc_mem_map(uc, page, 4096, UC_PROT_READ | UC_PROT_EXEC));
    OK(uc_mem_write(uc, pc, add_x1_x2, sizeof(add_x1_x2) - 1));

    x1 = 1;
    x2 = 2;
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &x2));

    OK(uc_emu_start(uc, pc, pc + 4, 0, 1));

    OK(uc_mem_unmap(uc, page, 4096));

    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));

    TEST_CHECK((x0 == 1 + 2));

    OK(uc_mem_map(uc, page, 4096, UC_PROT_READ | UC_PROT_EXEC));
    OK(uc_mem_write(uc, pc, add_x1_x3, sizeof(add_x1_x3) - 1));

    x1 = 5;
    x2 = 0;
    x3 = 5;
    OK(uc_reg_write(uc, UC_ARM64_REG_X1, &x1));
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &x2));
    OK(uc_reg_write(uc, UC_ARM64_REG_X3, &x3));

    OK(uc_emu_start(uc, pc, pc + 4, 0, 1));

    OK(uc_mem_unmap(uc, page, 4096));

    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));

    TEST_CHECK((x0 == 5 + 5));

    OK(uc_close(uc));
}

static void test_arm64_mem_prot_regress_hook_mem(uc_engine *uc,
                                                 uc_mem_type type,
                                                 uint64_t address, int size,
                                                 int64_t value, void *user_data)
{
    // fprintf(stderr, "%s %p %d\n", (type == UC_MEM_WRITE) ? "UC_MEM_WRITE" :
    // "UC_MEM_READ", (void *)address, size);
}

static bool test_arm64_mem_prot_regress_hook_prot(uc_engine *uc,
                                                  uc_mem_type type,
                                                  uint64_t address, int size,
                                                  int64_t value,
                                                  void *user_data)
{
    // fprintf(stderr, "%s %p %d\n", (type == UC_MEM_WRITE_PROT) ?
    // "UC_MEM_WRITE_PROT" : ((type == UC_MEM_FETCH_PROT) ? "UC_MEM_FETCH_PROT"
    // : "UC_MEM_READ_PROT"), (void *)address, size);
    return false;
}

static bool test_arm64_mem_prot_regress_hook_unm(uc_engine *uc,
                                                 uc_mem_type type,
                                                 uint64_t address, int size,
                                                 int64_t value, void *user_data)
{
    // fprintf(stderr, "%s %p %d\n", (type == UC_MEM_WRITE_UNMAPPED) ?
    // "UC_MEM_WRITE_UNMAPPED" : ((type == UC_MEM_FETCH_UNMAPPED) ?
    // "UC_MEM_FETCH_UNMAPPED" : "UC_MEM_READ_UNMAPPED"), (void *)address,
    // size);
    return false;
}

// https://github.com/unicorn-engine/unicorn/issues/2078
static void test_arm64_mem_prot_regress(void)
{
    const uint8_t code[] = {
        0x08, 0x40, 0x5e, 0x78, // ldurh w8, [x0, #-0x1c]
    };

    uc_engine *uc;
    OK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &uc));

    OK(uc_mem_map(uc, 0, 0x4000, UC_PROT_READ | UC_PROT_EXEC));
    OK(uc_mem_map(uc, 0x4000, 0xC000, UC_PROT_READ | UC_PROT_WRITE));
    OK(uc_mem_write(uc, 0, code, sizeof(code)));
    uc_hook hh_mem;
    OK(uc_hook_add(uc, &hh_mem, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE,
                   test_arm64_mem_prot_regress_hook_mem, NULL, 1, 0));

    uc_hook hh_prot;
    OK(uc_hook_add(uc, &hh_prot, UC_HOOK_MEM_PROT,
                   test_arm64_mem_prot_regress_hook_prot, NULL, 1, 0));

    uc_hook hh_unm;
    OK(uc_hook_add(uc, &hh_unm, UC_HOOK_MEM_UNMAPPED,
                   test_arm64_mem_prot_regress_hook_unm, NULL, 1, 0));

    const uint64_t value = 0x801b;
    OK(uc_reg_write(uc, UC_ARM64_REG_X0, &value));

    OK(uc_emu_start(uc, 0, sizeof(code), 0, 0));

    OK(uc_close(uc));
}

static bool test_arm64_mem_read_write_cb(uc_engine *uc, int type,
                                         uint64_t address, int size,
                                         int64_t value, void *user_data)
{
    uint64_t *count = (uint64_t *)user_data;
    switch (type) {
    case UC_MEM_READ:
        count[0]++;
        break;
    case UC_MEM_WRITE:
        count[1]++;
        break;
    }

    return 0;
}
static void test_arm64_mem_hook_read_write(void)
{
    uc_engine *uc;
    // ldp x1, x2, [sp]
    // stp x1, x2,[sp]
    // ldp x1, x2, [sp]
    // stp x1, x2,[sp]
    const char code[] = {0xe1, 0x0b, 0x40, 0xa9, 0xe1, 0x0b, 0x00, 0xa9,
                         0xe1, 0x0b, 0x40, 0xa9, 0xe1, 0x0b, 0x00, 0xa9};
    uint64_t r_sp;
    r_sp = 0x16db6a040;
    uc_hook hk;
    uint64_t counter[2] = {0, 0};

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code),
                    UC_CPU_ARM64_A72);

    uc_reg_write(uc, UC_ARM64_REG_SP, &r_sp);
    uc_mem_map(uc, 0x16db68000, 1024 * 16, UC_PROT_ALL);

    OK(uc_hook_add(uc, &hk, UC_HOOK_MEM_READ, test_arm64_mem_read_write_cb,
                   counter, 1, 0));
    OK(uc_hook_add(uc, &hk, UC_HOOK_MEM_WRITE, test_arm64_mem_read_write_cb,
                   counter, 1, 0));

    uc_assert_err(UC_ERR_OK, uc_emu_start(uc, code_start,
                                          code_start + sizeof(code), 0, 0));

    TEST_CHECK(counter[0] == 4 && counter[1] == 4);
    OK(uc_close(uc));
}

static void test_arm64_pc_guarantee(void)
{
    uc_engine *uc;
    // ks.asm("mov x0, #1; mov x1, #2; ldr x0, [x1]")
    const char code[] = "\x20\x00\x80\xd2\x41\x00\x80\xd2\x20\x00\x40\xf9";
    uint64_t rip;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code),
                    UC_CPU_ARM64_A72);

    uc_assert_err(UC_ERR_READ_UNMAPPED, uc_emu_start(uc, code_start,
                                          code_start + sizeof(code) - 1, 0, 0));

    OK(uc_reg_read(uc, UC_ARM64_REG_PC, (void*)&rip));
    TEST_CHECK(rip == code_start + 8);
    OK(uc_close(uc));
}

static void test_arm64_suspended_code_hook_cb(uc_engine *uc, uint64_t address,
                                               uint32_t size, void *user_data)
{
    size_t *count = user_data;
    (*count)++;
}

static void test_arm64_suspended_code_hook_across_tb(void)
{
    uc_engine *uc;
    const char code[] =
        "\x1f\x20\x03\xd5" // nop
        "\x02\x00\x00\x14" // b #8
        "\x1f\x20\x03\xd5" // skipped nop
        "\x1f\x20\x03\xd5"; // nop in the second translation block
    uc_hook hook;
    size_t count = 0;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE,
                   test_arm64_suspended_code_hook_cb, &count, 1, 0));

    OK(uc_hook_suspend(uc, hook));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK_(count == 0, "suspended hook count was %zu", count);

    OK(uc_hook_resume(uc, hook));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK_(count == 3, "resumed hook count was %zu", count);

    OK(uc_close(uc));
}

#if defined(_WIN32)
#include <psapi.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

// Private (committed) bytes of this process, or 0 if unknown.
static size_t test_arm64_private_bytes(void)
{
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters;

    memset(&counters, 0, sizeof(counters));
    counters.cb = sizeof(counters);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(),
                                 (PROCESS_MEMORY_COUNTERS *)&counters,
                                 sizeof(counters))) {
        return 0;
    }
    return counters.PrivateUsage;
#elif defined(__linux__)
    unsigned long size = 0, resident = 0, shared = 0, text = 0, lib = 0,
                  data = 0;
    FILE *statm = fopen("/proc/self/statm", "r");

    if (statm == NULL) {
        return 0;
    }
    if (fscanf(statm, "%lu %lu %lu %lu %lu %lu", &size, &resident, &shared,
               &text, &lib, &data) != 6) {
        data = 0;
    }
    fclose(statm);
    return (size_t)data * (size_t)sysconf(_SC_PAGESIZE);
#else
    return 0;
#endif
}

struct test_arm64_hook_round_state {
    size_t block_calls;
    size_t code_calls;
    size_t deleted_calls;
};

static void test_arm64_hook_round_block_cb(uc_engine *uc, uint64_t address,
                                           uint32_t size, void *user_data)
{
    ((struct test_arm64_hook_round_state *)user_data)->block_calls++;
}

static void test_arm64_hook_round_code_cb(uc_engine *uc, uint64_t address,
                                          uint32_t size, void *user_data)
{
    ((struct test_arm64_hook_round_state *)user_data)->code_calls++;
}

static void test_arm64_hook_round_deleted_code_cb(uc_engine *uc,
                                                  uint64_t address,
                                                  uint32_t size,
                                                  void *user_data)
{
    ((struct test_arm64_hook_round_state *)user_data)->deleted_calls++;
}

static bool test_arm64_hook_round_deleted_mem_cb(uc_engine *uc,
                                                 uc_mem_type type,
                                                 uint64_t address, int size,
                                                 int64_t value,
                                                 void *user_data)
{
    ((struct test_arm64_hook_round_state *)user_data)->deleted_calls++;
    return true;
}

#define TEST_ARM64_HOOK_ROUNDS 8
#define TEST_ARM64_HOOK_ROUND_ITERATIONS 2000
// Keeping every deleted hook (several hundred bytes each, 16,000 per round)
// grows private memory by tens of MiB over the rounds; freeing them keeps it
// flat.
#define TEST_ARM64_HOOK_ROUNDS_MEMORY_SLACK (4 * 1024 * 1024)
// Each round does the same work. Retained hooks made the deletion
// bookkeeping grow with every round (82 ms to 1.2 s by the last round on
// Release); freed hooks keep the rounds equal, up to host noise.
#define TEST_ARM64_HOOK_ROUNDS_TIME_FACTOR 3
#define TEST_ARM64_HOOK_ROUNDS_TIME_SLACK_US 100000

static void test_arm64_hook_add_delete_rounds_stay_bounded(void)
{
    uc_engine *uc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    struct test_arm64_hook_round_state state = {0, 0, 0};
    uint64_t round_us[TEST_ARM64_HOOK_ROUNDS];
    size_t memory_after_first = 0, memory_after_last = 0;
    const size_t runs =
        TEST_ARM64_HOOK_ROUNDS * TEST_ARM64_HOOK_ROUND_ITERATIONS;
    uint64_t x0 = 0;
    bool all_ok = true;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    for (int round = 0; round < TEST_ARM64_HOOK_ROUNDS; round++) {
        uint64_t started = test_arm64_now_us();

        for (int i = 0; i < TEST_ARM64_HOOK_ROUND_ITERATIONS; i++) {
            uc_hook deleted_code, deleted_mem, live_block, live_code;

            // Two hooks deleted before any translation uses them.
            all_ok &= uc_hook_add(uc, &deleted_code, UC_HOOK_CODE,
                                  test_arm64_hook_round_deleted_code_cb,
                                  &state, 1, 0) == UC_ERR_OK;
            all_ok &= uc_hook_add(uc, &deleted_mem, UC_HOOK_MEM_READ,
                                  test_arm64_hook_round_deleted_mem_cb,
                                  &state, 1, 0) == UC_ERR_OK;
            all_ok &= uc_hook_del(uc, deleted_code) == UC_ERR_OK;
            all_ok &= uc_hook_del(uc, deleted_mem) == UC_ERR_OK;
            // The only block and code hooks: the translation inlines both.
            all_ok &= uc_hook_add(uc, &live_block, UC_HOOK_BLOCK,
                                  test_arm64_hook_round_block_cb, &state, 1,
                                  0) == UC_ERR_OK;
            all_ok &= uc_hook_add(uc, &live_code, UC_HOOK_CODE,
                                  test_arm64_hook_round_code_cb, &state,
                                  code_start, code_start) == UC_ERR_OK;
            all_ok &= uc_emu_start(uc, code_start, code_start + 8, 0, 0) ==
                      UC_ERR_OK;
            all_ok &= uc_hook_del(uc, live_block) == UC_ERR_OK;
            all_ok &= uc_hook_del(uc, live_code) == UC_ERR_OK;
        }
        round_us[round] = test_arm64_now_us() - started;
        if (round == 0) {
            memory_after_first = test_arm64_private_bytes();
        }
    }
    memory_after_last = test_arm64_private_bytes();

    TEST_CHECK(all_ok);
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(x0 == 2 * runs);
    TEST_CHECK(state.block_calls == runs && state.code_calls == runs &&
               state.deleted_calls == 0);
    TEST_MSG("x0 %" PRIu64 ", block %zu, code %zu, deleted %zu (runs %zu)",
             x0, state.block_calls, state.code_calls, state.deleted_calls,
             runs);

    TEST_CHECK(memory_after_first != 0 &&
               memory_after_last <=
                   memory_after_first + TEST_ARM64_HOOK_ROUNDS_MEMORY_SLACK);
    TEST_MSG("private bytes %zu after the first round, %zu after the last "
             "(allowed growth %d)",
             memory_after_first, memory_after_last,
             TEST_ARM64_HOOK_ROUNDS_MEMORY_SLACK);

    TEST_CHECK(round_us[TEST_ARM64_HOOK_ROUNDS - 1] <=
               TEST_ARM64_HOOK_ROUNDS_TIME_FACTOR * round_us[0] +
                   TEST_ARM64_HOOK_ROUNDS_TIME_SLACK_US);
    for (int round = 0; round < TEST_ARM64_HOOK_ROUNDS; round++) {
        TEST_MSG("round %d took %" PRIu64 " us", round, round_us[round]);
    }
    OK(uc_close(uc));
}

struct test_arm64_deleted_handle_state {
    uc_hook self;
    size_t calls;
    uc_err del, query, suspend, resume, del_again;
};

static void test_arm64_delete_self_cb(uc_engine *uc, uint64_t address,
                                      uint32_t size, void *user_data)
{
    struct test_arm64_deleted_handle_state *state = user_data;
    bool suspended = false;

    if (state->calls++ != 0) {
        return;
    }
    state->del = uc_hook_del(uc, state->self);
    state->query = uc_hook_is_suspended(uc, state->self, &suspended);
    state->suspend = uc_hook_suspend(uc, state->self);
    state->resume = uc_hook_resume(uc, state->self);
    state->del_again = uc_hook_del(uc, state->self);
}

static void test_arm64_deleted_hook_handles_stay_rejected(void)
{
    uc_engine *uc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    uc_hook idle, replacement;
    size_t idle_calls = 0, replacement_calls = 0;
    struct test_arm64_deleted_handle_state self = {0, 0, UC_ERR_ARG,
                                                   UC_ERR_ARG, UC_ERR_ARG,
                                                   UC_ERR_ARG, UC_ERR_ARG};
    bool suspended = true;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);

    // A suspended hook deleted while no emulation runs.
    OK(uc_hook_add(uc, &idle, UC_HOOK_CODE, test_arm64_suspended_code_hook_cb,
                   &idle_calls, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 0));
    TEST_CHECK(idle_calls == 2);
    OK(uc_hook_suspend(uc, idle));
    OK(uc_hook_del(uc, idle));
    uc_assert_err(UC_ERR_HOOK, uc_hook_is_suspended(uc, idle, &suspended));
    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, idle));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, idle));
    OK(uc_hook_del(uc, idle));

    // A new hook, possibly at the freed hook's address, gets a new handle;
    // the deleted handle neither finds nor controls it.
    OK(uc_hook_add(uc, &replacement, UC_HOOK_CODE,
                   test_arm64_suspended_code_hook_cb, &replacement_calls, 1,
                   0));
    TEST_CHECK(replacement != idle);
    uc_assert_err(UC_ERR_HOOK, uc_hook_is_suspended(uc, idle, &suspended));
    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, idle));
    OK(uc_hook_del(uc, idle));
    OK(uc_hook_is_suspended(uc, replacement, &suspended));
    TEST_CHECK(!suspended);
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 0));
    TEST_CHECK(idle_calls == 2 && replacement_calls == 2);
    TEST_MSG("idle %zu, replacement %zu", idle_calls, replacement_calls);
    OK(uc_hook_del(uc, replacement));

    // A hook deleted by its own callback during a run.
    OK(uc_hook_add(uc, &self.self, UC_HOOK_CODE, test_arm64_delete_self_cb,
                   &self, 1, 0));
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 0));
    TEST_CHECK(self.calls == 1);
    TEST_CHECK(self.del == UC_ERR_OK && self.query == UC_ERR_HOOK &&
               self.suspend == UC_ERR_HOOK && self.resume == UC_ERR_HOOK &&
               self.del_again == UC_ERR_OK);
    TEST_MSG("calls %zu, del %d, query %d, suspend %d, resume %d, del %d",
             self.calls, self.del, self.query, self.suspend, self.resume,
             self.del_again);
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, self.self, &suspended));
    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, self.self));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, self.self));
    OK(uc_hook_del(uc, self.self));
    OK(uc_emu_start(uc, code_start, code_start + 8, 0, 0));
    TEST_CHECK(self.calls == 1);
    TEST_MSG("calls after the run %zu", self.calls);

    OK(uc_close(uc));
}

#define TEST_ARM64_NESTED_DELETE_CHILD (code_start + 0x100)
#define TEST_ARM64_NESTED_DELETE_UNUSED (code_start + 0x800)

struct test_arm64_nested_delete_state {
    uc_hook parent, neighbor, child, late;
    size_t parent_calls, neighbor_calls, child_calls, late_calls;
    uc_err child_run, late_add, child_del[2];
};

static void test_arm64_nested_delete_late_cb(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *user_data)
{
    ((struct test_arm64_nested_delete_state *)user_data)->late_calls++;
}

static void test_arm64_nested_delete_parent_cb(uc_engine *uc,
                                               uint64_t address,
                                               uint32_t size, void *user_data)
{
    struct test_arm64_nested_delete_state *state = user_data;

    state->parent_calls++;
    if (address != code_start + 4) {
        return;
    }
    // The child deletes this hook and the next one in this dispatch.
    state->child_run =
        uc_emu_start(uc, TEST_ARM64_NESTED_DELETE_CHILD,
                     TEST_ARM64_NESTED_DELETE_CHILD + 8, 0, 0);
    // New hooks may reuse freed memory: a hook freed too early would be
    // reached through the stale references of this dispatch and this block.
    state->late_add = uc_hook_add(
        uc, &state->late, UC_HOOK_CODE, test_arm64_nested_delete_late_cb,
        state, TEST_ARM64_NESTED_DELETE_UNUSED,
        TEST_ARM64_NESTED_DELETE_UNUSED);
}

static void test_arm64_nested_delete_neighbor_cb(uc_engine *uc,
                                                 uint64_t address,
                                                 uint32_t size,
                                                 void *user_data)
{
    ((struct test_arm64_nested_delete_state *)user_data)->neighbor_calls++;
}

static void test_arm64_nested_delete_child_cb(uc_engine *uc, uint64_t address,
                                              uint32_t size, void *user_data)
{
    struct test_arm64_nested_delete_state *state = user_data;

    if (state->child_calls++ == 0) {
        state->child_del[0] = uc_hook_del(uc, state->parent);
        state->child_del[1] = uc_hook_del(uc, state->neighbor);
    }
}

static void test_arm64_nested_deleted_hooks_outlive_outer_run(void)
{
    uc_engine *uc;
    const char code[] = TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1;
    // add x5, x5, #1
    const char child[] = "\xa5\x04\x00\x91\xa5\x04\x00\x91";
    struct test_arm64_nested_delete_state state;
    uint64_t x0 = 0, x5 = 0, pc = 0;
    bool suspended = false;

    memset(&state, 0, sizeof(state));
    state.child_run = state.late_add = UC_ERR_ARG;
    state.child_del[0] = state.child_del[1] = UC_ERR_ARG;
    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, TEST_ARM64_NESTED_DELETE_CHILD, child,
                    sizeof(child) - 1));
    // Three code hooks: every instruction goes through the generic dispatch
    // loop, which walks the parent and neighbor hooks in order.
    OK(uc_hook_add(uc, &state.parent, UC_HOOK_CODE,
                   test_arm64_nested_delete_parent_cb, &state, code_start,
                   code_start + 12));
    OK(uc_hook_add(uc, &state.neighbor, UC_HOOK_CODE,
                   test_arm64_nested_delete_neighbor_cb, &state, code_start,
                   code_start + 12));
    OK(uc_hook_add(uc, &state.child, UC_HOOK_CODE,
                   test_arm64_nested_delete_child_cb, &state,
                   TEST_ARM64_NESTED_DELETE_CHILD,
                   TEST_ARM64_NESTED_DELETE_CHILD + 4));

    for (int run = 0; run < 2; run++) {
        x0 = 0;
        OK(uc_reg_write(uc, UC_ARM64_REG_X0, &x0));
        OK(uc_emu_start(uc, code_start, code_start + 16, 0, 0));
        OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
        OK(uc_reg_read(uc, UC_ARM64_REG_PC, &pc));
        TEST_CHECK_(x0 == 4 && pc == code_start + 16,
                    "run %d: x0 %" PRIu64 ", pc 0x%" PRIx64, run, x0, pc);
    }
    OK(uc_reg_read(uc, UC_ARM64_REG_X5, &x5));

    TEST_CHECK(state.child_run == UC_ERR_OK && state.late_add == UC_ERR_OK &&
               state.child_del[0] == UC_ERR_OK &&
               state.child_del[1] == UC_ERR_OK);
    TEST_MSG("child run %d, late add %d, deletes %d/%d", state.child_run,
             state.late_add, state.child_del[0], state.child_del[1]);
    // The parent hook ran at +0 and +4, the neighbor only at +0: the child
    // deleted it before the dispatch reached it. Neither ran again.
    TEST_CHECK(state.parent_calls == 2 && state.neighbor_calls == 1 &&
               state.child_calls == 2 && state.late_calls == 0 && x5 == 2);
    TEST_MSG("parent %zu, neighbor %zu, child %zu, late %zu, x5 %" PRIu64,
             state.parent_calls, state.neighbor_calls, state.child_calls,
             state.late_calls, x5);
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, state.parent, &suspended));
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, state.neighbor, &suspended));
    OK(uc_hook_is_suspended(uc, state.late, &suspended));
    TEST_CHECK(!suspended);

    OK(uc_hook_del(uc, state.late));
    OK(uc_hook_del(uc, state.child));
    OK(uc_close(uc));
}

#define TEST_ARM64_STALE_REPLACEMENTS 64
// b #0x38: from code_start + 8 to code_start + 0x40
#define TEST_ARM64_B_FORWARD_0X38 "\x0e\x00\x00\x14"
#define TEST_ARM64_STALE_TAIL (code_start + 0x40)
#define TEST_ARM64_STALE_DELETED_TOKEN 1
#define TEST_ARM64_STALE_LIVE_TOKEN 2
#define TEST_ARM64_STALE_DECOY_TOKEN 100

// Which hooks ran, in order. Each hook's user_data carries its own token.
struct test_arm64_token_log {
    int tokens[8];
    size_t count;
};

struct test_arm64_token_hook {
    struct test_arm64_token_log *log;
    int token;
};

static void test_arm64_token_record(void *user_data)
{
    struct test_arm64_token_hook *hook = user_data;

    if (hook->log->count < 8) {
        hook->log->tokens[hook->log->count] = hook->token;
    }
    hook->log->count++;
}

static void test_arm64_token_code_cb(uc_engine *uc, uint64_t address,
                                     uint32_t size, void *user_data)
{
    test_arm64_token_record(user_data);
}

static uint32_t test_arm64_token_mrs_cb(uc_engine *uc, uc_arm64_reg reg,
                                        const uc_arm64_cp_reg *cp_reg,
                                        void *user_data)
{
    uint64_t value =
        0x1000 + (uint64_t)((struct test_arm64_token_hook *)user_data)->token;

    test_arm64_token_record(user_data);
    TEST_CHECK(uc_reg_write(uc, reg, &value) == UC_ERR_OK);
    // Skip the instruction.
    return 1;
}

// The stale-translation tests delete a hook that the translated block at
// code_start embeds while no emulation runs, then run the block again:
// - The live replacement covers the same instruction. It is added before the
//   deletion, so it cannot occupy the deleted hook's memory, and only a new
//   translation can call it.
// - Decoys added after the deletion may take that memory; their range is
//   never executed.
// So the old translation can call the freed hook or a decoy, never the live
// replacement: the only correct log is the live token, once.
static bool test_arm64_token_log_is(const struct test_arm64_token_log *log,
                                    int token)
{
    return log->count == 1 && log->tokens[0] == token;
}

static void test_arm64_freed_inline_hook_leaves_no_stale_translation(void)
{
    uc_engine *uc;
    // The hooked block branches to a separate block that ends at the exit;
    // a run invalidates the block ending at its exit, not this one.
    const char code[] =
        TEST_ARM64_ADD_X0_1 TEST_ARM64_ADD_X0_1 TEST_ARM64_B_FORWARD_0X38;
    const char tail[] = TEST_ARM64_ADD_X0_1;
    struct test_arm64_token_log log = {{0}, 0};
    struct test_arm64_token_hook deleted = {&log,
                                            TEST_ARM64_STALE_DELETED_TOKEN};
    struct test_arm64_token_hook live = {&log, TEST_ARM64_STALE_LIVE_TOKEN};
    struct test_arm64_token_hook decoys[TEST_ARM64_STALE_REPLACEMENTS];
    uc_hook hook, live_hook, replacements[TEST_ARM64_STALE_REPLACEMENTS];
    uint64_t x0 = 0;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, TEST_ARM64_STALE_TAIL, tail, sizeof(tail) - 1));
    // The only code hook, inlined into the block at code_start. Its range
    // excludes the block start, so deleting it does not invalidate the block.
    OK(uc_hook_add(uc, &hook, UC_HOOK_CODE, test_arm64_token_code_cb,
                   &deleted, code_start + 4, code_start + 4));
    OK(uc_emu_start(uc, code_start, TEST_ARM64_STALE_TAIL + 4, 0, 0));
    TEST_CHECK(test_arm64_token_log_is(&log, TEST_ARM64_STALE_DELETED_TOKEN));

    OK(uc_hook_add(uc, &live_hook, UC_HOOK_CODE, test_arm64_token_code_cb,
                   &live, code_start + 4, code_start + 4));
    OK(uc_hook_del(uc, hook));
    for (int i = 0; i < TEST_ARM64_STALE_REPLACEMENTS; i++) {
        decoys[i].log = &log;
        decoys[i].token = TEST_ARM64_STALE_DECOY_TOKEN + i;
        OK(uc_hook_add(uc, &replacements[i], UC_HOOK_CODE,
                       test_arm64_token_code_cb, &decoys[i],
                       TEST_ARM64_NESTED_DELETE_UNUSED,
                       TEST_ARM64_NESTED_DELETE_UNUSED));
    }
    log.count = 0;
    OK(uc_emu_start(uc, code_start, TEST_ARM64_STALE_TAIL + 4, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X0, &x0));
    TEST_CHECK(test_arm64_token_log_is(&log, TEST_ARM64_STALE_LIVE_TOKEN) &&
               x0 == 6);
    TEST_MSG("calls %zu, first token %d, x0 %" PRIu64, log.count,
             log.count != 0 ? log.tokens[0] : 0, x0);

    for (int i = 0; i < TEST_ARM64_STALE_REPLACEMENTS; i++) {
        OK(uc_hook_del(uc, replacements[i]));
    }
    OK(uc_hook_del(uc, live_hook));
    OK(uc_close(uc));
}

static void test_arm64_freed_mrs_hook_leaves_no_stale_translation(void)
{
    uc_engine *uc;
    const char code[] = TEST_ARM64_NOP
        "\x62\xd0\x3b\xd5" // mrs x2, tpidrro_el0
        TEST_ARM64_B_FORWARD_0X38;
    const char tail[] = TEST_ARM64_NOP;
    struct test_arm64_token_log log = {{0}, 0};
    struct test_arm64_token_hook deleted = {&log,
                                            TEST_ARM64_STALE_DELETED_TOKEN};
    struct test_arm64_token_hook live = {&log, TEST_ARM64_STALE_LIVE_TOKEN};
    struct test_arm64_token_hook decoys[TEST_ARM64_STALE_REPLACEMENTS];
    uc_hook hook, live_hook, replacements[TEST_ARM64_STALE_REPLACEMENTS];
    uint64_t x2 = 0;

    uc_common_setup(&uc, UC_ARCH_ARM64, UC_MODE_ARM, code, sizeof(code) - 1,
                    UC_CPU_ARM64_A72);
    OK(uc_mem_write(uc, TEST_ARM64_STALE_TAIL, tail, sizeof(tail) - 1));
    // The block at code_start embeds this hook's address for the MRS at +4.
    // Instruction hooks record no regions, so deleting it invalidates no
    // block.
    OK(uc_hook_add(uc, &hook, UC_HOOK_INSN, test_arm64_token_mrs_cb, &deleted,
                   code_start + 4, code_start + 4, UC_ARM64_INS_MRS));
    OK(uc_emu_start(uc, code_start, TEST_ARM64_STALE_TAIL + 4, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X2, &x2));
    TEST_CHECK(test_arm64_token_log_is(&log, TEST_ARM64_STALE_DELETED_TOKEN) &&
               x2 == 0x1000 + TEST_ARM64_STALE_DELETED_TOKEN);

    OK(uc_hook_add(uc, &live_hook, UC_HOOK_INSN, test_arm64_token_mrs_cb,
                   &live, code_start + 4, code_start + 4, UC_ARM64_INS_MRS));
    OK(uc_hook_del(uc, hook));
    for (int i = 0; i < TEST_ARM64_STALE_REPLACEMENTS; i++) {
        decoys[i].log = &log;
        decoys[i].token = TEST_ARM64_STALE_DECOY_TOKEN + i;
        OK(uc_hook_add(uc, &replacements[i], UC_HOOK_INSN,
                       test_arm64_token_mrs_cb, &decoys[i],
                       TEST_ARM64_NESTED_DELETE_UNUSED,
                       TEST_ARM64_NESTED_DELETE_UNUSED, UC_ARM64_INS_MRS));
    }
    log.count = 0;
    x2 = 0;
    OK(uc_reg_write(uc, UC_ARM64_REG_X2, &x2));
    OK(uc_emu_start(uc, code_start, TEST_ARM64_STALE_TAIL + 4, 0, 0));
    OK(uc_reg_read(uc, UC_ARM64_REG_X2, &x2));
    TEST_CHECK(test_arm64_token_log_is(&log, TEST_ARM64_STALE_LIVE_TOKEN) &&
               x2 == 0x1000 + TEST_ARM64_STALE_LIVE_TOKEN);
    TEST_MSG("calls %zu, first token %d, x2 0x%" PRIx64, log.count,
             log.count != 0 ? log.tokens[0] : 0, x2);

    for (int i = 0; i < TEST_ARM64_STALE_REPLACEMENTS; i++) {
        OK(uc_hook_del(uc, replacements[i]));
    }
    OK(uc_hook_del(uc, live_hook));
    OK(uc_close(uc));
}

TEST_LIST = {{"test_arm64_until", test_arm64_until},
             {"test_arm64_code_patching", test_arm64_code_patching},
             {"test_arm64_code_patching_count", test_arm64_code_patching_count},
             {"test_arm64_v8_pac", test_arm64_v8_pac},
             {"test_arm64_read_sctlr", test_arm64_read_sctlr},
             {"test_arm64_mrs_hook", test_arm64_mrs_hook},
             {"test_arm64_suspended_mrs_executes_instruction",
              test_arm64_suspended_mrs_executes_instruction},
             {"test_arm64_correct_address_in_small_jump_hook",
              test_arm64_correct_address_in_small_jump_hook},
             {"test_arm64_correct_address_in_long_jump_hook",
              test_arm64_correct_address_in_long_jump_hook},
             {"test_arm64_block_sync_pc", test_arm64_block_sync_pc},
             {"test_arm64_nested_count_bounds_translation_block",
              test_arm64_nested_count_bounds_translation_block},
             {"test_arm64_nested_count_below_until",
              test_arm64_nested_count_below_until},
             {"test_arm64_nested_until_below_count",
              test_arm64_nested_until_below_count},
             {"test_arm64_same_count_respects_nested_until",
              test_arm64_same_count_respects_nested_until},
             {"test_arm64_finite_count_stops_before_extra_block_callback",
              test_arm64_finite_count_stops_before_extra_block_callback},
             {"test_arm64_outer_timeout_survives_nested_run",
              test_arm64_outer_timeout_survives_nested_run},
             {"test_arm64_emu_start_rejects_null_engine",
              test_arm64_emu_start_rejects_null_engine},
             {"test_arm64_dynamic_exit_invalidates_cached_target",
              test_arm64_dynamic_exit_invalidates_cached_target},
             {"test_arm64_linked_loop_respects_count",
              test_arm64_linked_loop_respects_count},
             {"test_arm64_indirect_loop_respects_count",
              test_arm64_indirect_loop_respects_count},
             {"test_arm64_exhaustion_skips_generic_block_hooks",
              test_arm64_exhaustion_skips_generic_block_hooks},
             {"test_arm64_exhaustion_skips_combined_hook_block",
              test_arm64_exhaustion_skips_combined_hook_block},
             {"test_arm64_nested_child_timeout_spares_parent",
              test_arm64_nested_child_timeout_spares_parent},
             {"test_arm64_nested_child_timer_joins_promptly",
              test_arm64_nested_child_timer_joins_promptly},
             {"test_arm64_parent_stop_survives_nested_run",
              test_arm64_parent_stop_survives_nested_run},
             {"test_arm64_exit_change_keeps_counted_instruction",
              test_arm64_exit_change_keeps_counted_instruction},
             {"test_arm64_unmapped_exit_from_hook",
              test_arm64_unmapped_exit_from_hook},
             {"test_arm64_tlb_rejected_exit_from_hook",
              test_arm64_tlb_rejected_exit_from_hook},
             {"test_arm64_mem_hook_exit_change_counts_once",
              test_arm64_mem_hook_exit_change_counts_once},
             {"test_arm64_mem_hook_exit_changes_do_not_livelock",
              test_arm64_mem_hook_exit_changes_do_not_livelock},
             {"test_arm64_mem_hook_exit_at_next_instruction",
              test_arm64_mem_hook_exit_at_next_instruction},
             {"test_arm64_ancestor_timeout_skips_child",
              test_arm64_ancestor_timeout_skips_child},
             {"test_arm64_timed_runs_finish_promptly",
              test_arm64_timed_runs_finish_promptly},
             {"test_arm64_prompt_finish_keeps_next_timeout",
              test_arm64_prompt_finish_keeps_next_timeout},
             {"test_arm64_unbounded_timeout_run_finishes",
              test_arm64_unbounded_timeout_run_finishes},
             {"test_arm64_many_timed_runs_reuse_timer",
              test_arm64_many_timed_runs_reuse_timer},
             {"test_arm64_disarmed_timer_never_fires_late",
              test_arm64_disarmed_timer_never_fires_late},
             {"test_arm64_timed_engine_cycles_release_threads",
              test_arm64_timed_engine_cycles_release_threads},
             {"test_arm64_count_bound_reuses_translations",
              test_arm64_count_bound_reuses_translations},
             {"test_arm64_combined_hook_skips_stale_exit_block",
              test_arm64_combined_hook_skips_stale_exit_block},
             {"test_arm64_code_hook_step_exit_unbounded",
              test_arm64_code_hook_step_exit_unbounded},
             {"test_arm64_code_hook_step_exit_counted",
              test_arm64_code_hook_step_exit_counted},
             {"test_arm64_code_hook_far_exit_every_call",
              test_arm64_code_hook_far_exit_every_call},
             {"test_arm64_nested_child_exit_change_reaches_parent",
              test_arm64_nested_child_exit_change_reaches_parent},
             {"test_arm64_mem_hook_exit_next_instruction_unbounded",
              test_arm64_mem_hook_exit_next_instruction_unbounded},
             {"test_arm64_block_hook_exit_every_call_unbounded",
              test_arm64_block_hook_exit_every_call_unbounded},
             {"test_arm64_block_hook_exit_every_call_counted",
              test_arm64_block_hook_exit_every_call_counted},
             {"test_arm64_two_block_hooks_exit_every_call",
              test_arm64_two_block_hooks_exit_every_call},
             {"test_arm64_block_hook_exit_once",
              test_arm64_block_hook_exit_once},
             {"test_arm64_block_hook_nested_child_exit",
              test_arm64_block_hook_nested_child_exit},
             {"test_arm64_linked_block_counts_with_exit_changes",
              test_arm64_linked_block_counts_with_exit_changes},
             {"test_arm64_enable_exits_from_hook_next_block",
              test_arm64_enable_exits_from_hook_next_block},
             {"test_arm64_exit_change_continues_block_inline",
              test_arm64_exit_change_continues_block_inline},
             {"test_arm64_exit_change_continues_block_generic",
              test_arm64_exit_change_continues_block_generic},
             {"test_arm64_exit_change_loop_blocks",
              test_arm64_exit_change_loop_blocks},
             {"test_arm64_mem_exit_change_continues_block",
              test_arm64_mem_exit_change_continues_block},
             {"test_arm64_child_exit_change_continues_block",
              test_arm64_child_exit_change_continues_block},
             {"test_arm64_block_invalid_mem_read_write_sync",
              test_arm64_block_invalid_mem_read_write_sync},
             {"test_arm64_mmu", test_arm64_mmu},
             {"test_arm64_pc_wrap", test_arm64_pc_wrap},
             {"test_arm64_mem_prot_regress", test_arm64_mem_prot_regress},
             {"test_arm64_mem_hook_read_write", test_arm64_mem_hook_read_write},
             {"test_arm64_pc_guarantee", test_arm64_pc_guarantee},
             {"test_arm64_suspended_code_hook_across_tb",
              test_arm64_suspended_code_hook_across_tb},
             {"test_arm64_hook_add_delete_rounds_stay_bounded",
              test_arm64_hook_add_delete_rounds_stay_bounded},
             {"test_arm64_deleted_hook_handles_stay_rejected",
              test_arm64_deleted_hook_handles_stay_rejected},
             {"test_arm64_nested_deleted_hooks_outlive_outer_run",
              test_arm64_nested_deleted_hooks_outlive_outer_run},
             {"test_arm64_freed_inline_hook_leaves_no_stale_translation",
              test_arm64_freed_inline_hook_leaves_no_stale_translation},
             {"test_arm64_freed_mrs_hook_leaves_no_stale_translation",
              test_arm64_freed_mrs_hook_leaves_no_stale_translation},
             {NULL, NULL}};
