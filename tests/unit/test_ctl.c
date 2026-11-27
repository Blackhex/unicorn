#include "unicorn_test.h"
#include <time.h>
#include <string.h>

// We have to copy this for Android.
#ifdef _WIN32

#include "windows.h"

#define NANOSECONDS_PER_SECOND 1000000000LL

static inline uint64_t muldiv64(uint64_t a, uint32_t b, uint32_t c)
{
    union {
        uint64_t ll;
        struct {
            uint32_t low, high;
        } l;
    } u, res;
    uint64_t rl, rh;

    u.ll = a;
    rl = (uint64_t)u.l.low * (uint64_t)b;
    rh = (uint64_t)u.l.high * (uint64_t)b;
    rh += (rl >> 32);
    res.l.high = rh / c;
    res.l.low = (((rh % c) << 32) + (rl & 0xffffffff)) / c;
    return res.ll;
}

static int64_t get_freq(void)
{
    LARGE_INTEGER freq;
    int ret = QueryPerformanceFrequency(&freq);
    if (ret == 0) {
        fprintf(stderr, "Could not calibrate ticks\n");
        exit(1);
    }
    return freq.QuadPart;
}

static inline int64_t get_clock_realtime(void)
{
    LARGE_INTEGER ti;
    QueryPerformanceCounter(&ti);
    return muldiv64(ti.QuadPart, NANOSECONDS_PER_SECOND, get_freq());
}

#else

#include <pthread.h>
#include <sched.h>
#include <sys/time.h>
#include "sys/mman.h"

/* get host real time in nanosecond */
static inline int64_t get_clock_realtime(void)
{
    struct timeval tv;

    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000000000LL + (tv.tv_usec * 1000);
}

#endif

const uint64_t code_start = 0x1000;
const uint64_t code_len = 0x4000;

#ifdef _WIN32
typedef HANDLE test_thread_t;
typedef LPTHREAD_START_ROUTINE test_thread_fn_t;
#define TEST_THREAD_ENTRY DWORD WINAPI
#define TEST_THREAD_RETURN return 0

static bool test_thread_start(test_thread_t *thread, test_thread_fn_t entry,
                              void *opaque)
{
    *thread = CreateThread(NULL, 0, entry, opaque, 0, NULL);
    return *thread != NULL;
}

static void test_thread_join(test_thread_t thread)
{
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
}

static long test_atomic_load(volatile long *value)
{
    return InterlockedCompareExchange(value, 0, 0);
}

static void test_atomic_increment(volatile long *value)
{
    InterlockedIncrement(value);
}

static void test_atomic_store(volatile long *value, long desired)
{
    InterlockedExchange(value, desired);
}

static void test_thread_yield(void)
{
    SwitchToThread();
}
#else
typedef pthread_t test_thread_t;
typedef void *(*test_thread_fn_t)(void *);
#define TEST_THREAD_ENTRY void *
#define TEST_THREAD_RETURN return NULL

static bool test_thread_start(test_thread_t *thread, test_thread_fn_t entry,
                              void *opaque)
{
    return pthread_create(thread, NULL, entry, opaque) == 0;
}

static void test_thread_join(test_thread_t thread)
{
    pthread_join(thread, NULL);
}

static long test_atomic_load(volatile long *value)
{
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
}

static void test_atomic_increment(volatile long *value)
{
    __atomic_add_fetch(value, 1, __ATOMIC_ACQ_REL);
}

static void test_atomic_store(volatile long *value, long desired)
{
    __atomic_store_n(value, desired, __ATOMIC_RELEASE);
}

static void test_thread_yield(void)
{
    sched_yield();
}
#endif

static void uc_common_setup(uc_engine **uc, uc_arch arch, uc_mode mode,
                            const char *code, uint64_t size)
{
    OK(uc_open(arch, mode, uc));
    OK(uc_mem_map(*uc, code_start, code_len, UC_PROT_ALL));
    OK(uc_mem_write(*uc, code_start, code, size));
}

#define GEN_SIMPLE_READ_TEST(field, ctl_type, arg_type, expected)              \
    static void test_uc_ctl_##field(void)                                      \
    {                                                                          \
        uc_engine *uc;                                                         \
        arg_type arg;                                                          \
        OK(uc_open(UC_ARCH_X86, UC_MODE_32, &uc));                             \
        OK(uc_ctl(uc, UC_CTL_READ(ctl_type, 1), &arg));                        \
        TEST_CHECK(arg == expected);                                           \
        OK(uc_close(uc));                                                      \
    }

GEN_SIMPLE_READ_TEST(mode, UC_CTL_UC_MODE, int, 4)
GEN_SIMPLE_READ_TEST(arch, UC_CTL_UC_ARCH, int, 4)
GEN_SIMPLE_READ_TEST(page_size, UC_CTL_UC_PAGE_SIZE, uint32_t, 4096)
GEN_SIMPLE_READ_TEST(time_out, UC_CTL_UC_TIMEOUT, uint64_t, 0)

static void test_uc_ctl_exits(void)
{
    uc_engine *uc;
    //   cmp eax, 0;
    //   jg lb;
    //   inc eax;
    //   nop;       <---- exit1
    // lb:
    //   inc ebx;
    //   nop;      <---- exit2
    char code[] = "\x83\xf8\x00\x7f\x02\x40\x90\x43\x90";
    int r_eax;
    int r_ebx;
    uint64_t exits[] = {code_start + 6, code_start + 8};

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_ctl_exits_enable(uc));
    OK(uc_ctl_set_exits(uc, exits, 2));
    r_eax = 0;
    r_ebx = 0;
    OK(uc_reg_write(uc, UC_X86_REG_EAX, &r_eax));
    OK(uc_reg_write(uc, UC_X86_REG_EBX, &r_ebx));

    // Run two times.
    OK(uc_emu_start(uc, code_start, 0, 0, 0));
    OK(uc_emu_start(uc, code_start, 0, 0, 0));

    OK(uc_reg_read(uc, UC_X86_REG_EAX, &r_eax));
    OK(uc_reg_read(uc, UC_X86_REG_EBX, &r_ebx));

    TEST_CHECK(r_eax == 1);
    TEST_CHECK(r_ebx == 1);

    OK(uc_close(uc));
}

double time_emulation(uc_engine *uc, uint64_t start, uint64_t end)
{
    int64_t t1, t2;

    t1 = get_clock_realtime();

    OK(uc_emu_start(uc, start, end, 0, 0));

    t2 = get_clock_realtime();

    return t2 - t1;
}

#define TB_COUNT (8)
#define TCG_MAX_INSNS (512) // from tcg.h
#define CODE_LEN TB_COUNT *TCG_MAX_INSNS

static void test_uc_ctl_tb_cache(void)
{
    uc_engine *uc;
    char code[CODE_LEN + 1];
    double standard, cached, evicted;

    memset(code, 0x90, CODE_LEN);
    code[CODE_LEN] = 0;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);

    standard = time_emulation(uc, code_start, code_start + sizeof(code) - 1);

    for (int i = 0; i < TB_COUNT; i++) {
        OK(uc_ctl_request_cache(uc, code_start + i * TCG_MAX_INSNS, NULL));
    }

    cached = time_emulation(uc, code_start, code_start + sizeof(code) - 1);

    for (int i = 0; i < TB_COUNT; i++) {
        OK(uc_ctl_remove_cache(uc, code_start + i * TCG_MAX_INSNS,
                               code_start + i * TCG_MAX_INSNS + 1));
    }
    evicted = time_emulation(uc, code_start, code_start + sizeof(code) - 1);

    // In fact, evicted is also slightly faster than standard but we don't do
    // this guarantee.
    TEST_CHECK(cached < standard);
    TEST_CHECK(evicted > cached);

    OK(uc_close(uc));
}

// Test requires UC_ARCH_ARM.
#ifdef UNICORN_HAS_ARM
static void test_uc_ctl_change_page_size(void)
{
    uc_engine *uc;
    uc_engine *uc2;
    uint32_t pg = 0;

    OK(uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc));
    OK(uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc2));

    OK(uc_ctl_set_page_size(uc, 4096));
    OK(uc_ctl_get_page_size(uc, &pg));
    TEST_CHECK(pg == 4096);

    OK(uc_mem_map(uc2, 1 << 10, 1 << 10, UC_PROT_ALL));
    uc_assert_err(UC_ERR_ARG, uc_mem_map(uc, 1 << 10, 1 << 10, UC_PROT_ALL));

    OK(uc_close(uc));
    OK(uc_close(uc2));
}
#endif

// Test requires UC_ARCH_ARM64.
#ifdef UNICORN_HAS_ARM64
static void test_uc_ctl_change_page_size_arm64(void)
{
    uc_engine *uc;
    uc_engine *uc2;
    uint32_t pg = 0;

    OK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &uc));
    OK(uc_open(UC_ARCH_ARM64, UC_MODE_ARM, &uc2));

    OK(uc_ctl_set_page_size(uc, 16384));
    OK(uc_ctl_get_page_size(uc, &pg));
    TEST_CHECK(pg == 16384);

    OK(uc_mem_map(uc2, 1 << 10, 1 << 10, UC_PROT_ALL));
    uc_assert_err(UC_ERR_ARG, uc_mem_map(uc, 1 << 10, 1 << 10, UC_PROT_ALL));

    OK(uc_close(uc));
    OK(uc_close(uc2));
}
#endif

// Test requires UC_ARCH_ARM.
#ifdef UNICORN_HAS_ARM
// Copy from test_arm.c but with new API.
static void test_uc_ctl_arm_cpu(void)
{
    uc_engine *uc;
    int r_control, r_msp, r_psp;

    OK(uc_open(UC_ARCH_ARM, UC_MODE_THUMB, &uc));

    OK(uc_ctl_set_cpu_model(uc, UC_CPU_ARM_CORTEX_M7));

    r_control = 0; // Make sure we are using MSP.
    OK(uc_reg_write(uc, UC_ARM_REG_CONTROL, &r_control));

    r_msp = 0x1000;
    OK(uc_reg_write(uc, UC_ARM_REG_R13, &r_msp));

    r_control = 0b10; // Make the switch.
    OK(uc_reg_write(uc, UC_ARM_REG_CONTROL, &r_control));

    OK(uc_reg_read(uc, UC_ARM_REG_R13, &r_psp));
    TEST_CHECK(r_psp != r_msp);

    r_psp = 0x2000;
    OK(uc_reg_write(uc, UC_ARM_REG_R13, &r_psp));

    r_control = 0; // Switch again
    OK(uc_reg_write(uc, UC_ARM_REG_CONTROL, &r_control));

    OK(uc_reg_read(uc, UC_ARM_REG_R13, &r_msp));
    TEST_CHECK(r_psp != r_msp);
    TEST_CHECK(r_msp == 0x1000);

    OK(uc_close(uc));
}
#endif

static void test_uc_hook_cached_cb(uc_engine *uc, uint64_t addr, size_t size,
                                   void *user_data)
{
    uint64_t *p = (uint64_t *)user_data;
    (*p)++;
    return;
}

static void test_uc_hook_cached_uaf(void)
{
    uc_engine *uc;
    // "INC ecx; DEC edx; jmp t; t: nop"
    char code[] = "\x41\x4a\xeb\x00\x90";
    uc_hook h;
    uint64_t count = 0;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);

    OK(uc_hook_add(uc, &h, UC_HOOK_CODE, (void *)test_uc_hook_cached_cb,
                   (void *)&count, 1, 0));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    // Move the hook to the deleted hooks list.
    OK(uc_hook_del(uc, h));

    // This will clear deleted hooks and SHOULD clear cache.
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    // Now hooks are deleted and thus this _should not_ call
    // test_uc_hook_cached_cb anymore. If the hook is allocated like from
    // malloc, and the code region is free-ed, this call _shall not_ call the
    // hook anymore to avoid UAF.
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    // Only 4 calls
    TEST_CHECK(count == 4);

    OK(uc_close(uc));
}

static void test_uc_hook_count_cb(uc_engine *uc, uint64_t address,
                                  uint32_t size, void *user_data)
{
    size_t *count = user_data;
    (*count)++;
}

struct hook_self_suspend_state {
    uc_hook hook;
    uc_err result;
};

static void test_uc_hook_self_suspend_cb(uc_engine *uc, uint64_t address,
                                         uint32_t size, void *user_data)
{
    struct hook_self_suspend_state *state = user_data;
    state->result = uc_hook_suspend(uc, state->hook);
}

static void test_uc_hook_suspend_lifecycle(void)
{
    uc_engine *uc;
    char code[] = "\x90";
    uc_hook suspended_hook, neighbor_hook;
    size_t suspended_count = 0;
    size_t neighbor_count = 0;
    bool suspended = false;
    struct hook_self_suspend_state self_suspend = {0, UC_ERR_OK};
    uc_hook self_suspend_hook;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_hook_add(uc, &suspended_hook, UC_HOOK_CODE,
                   test_uc_hook_count_cb, &suspended_count, 1, 0));
    OK(uc_hook_add(uc, &neighbor_hook, UC_HOOK_CODE, test_uc_hook_count_cb,
                   &neighbor_count, 1, 0));

    OK(uc_hook_suspend(uc, suspended_hook));
    OK(uc_hook_suspend(uc, suspended_hook));
    OK(uc_hook_is_suspended(uc, suspended_hook, &suspended));
    TEST_CHECK(suspended);
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(suspended_count == 0);
    TEST_CHECK(neighbor_count == 1);

    OK(uc_hook_resume(uc, suspended_hook));
    OK(uc_hook_resume(uc, suspended_hook));
    OK(uc_hook_is_suspended(uc, suspended_hook, &suspended));
    TEST_CHECK(!suspended);
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(suspended_count == 1);
    TEST_CHECK(neighbor_count == 2);

    OK(uc_hook_add(uc, &self_suspend_hook, UC_HOOK_CODE,
                   test_uc_hook_self_suspend_cb, &self_suspend, 1, 0));
    self_suspend.hook = self_suspend_hook;
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(self_suspend.result == UC_ERR_RESOURCE);
    OK(uc_hook_is_suspended(uc, self_suspend_hook, &suspended));
    TEST_CHECK(!suspended);

    OK(uc_hook_suspend(uc, suspended_hook));
    OK(uc_hook_del(uc, suspended_hook));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, suspended_hook));
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, suspended_hook, &suspended));

    OK(uc_close(uc));
}

struct hook_order_recorder {
    int events[8];
    size_t count;
};

struct hook_order_state {
    struct hook_order_recorder *recorder;
    int marker;
};

static void test_uc_hook_order_cb(uc_engine *uc, uint64_t address,
                                  uint32_t size, void *user_data)
{
    struct hook_order_state *state = user_data;
    state->recorder->events[state->recorder->count++] = state->marker;
}

static void test_uc_hook_suspend_preserves_order(void)
{
    uc_engine *uc;
    char code[] = "\x90";
    uc_hook first, middle, last;
    struct hook_order_recorder recorder = {{0}, 0};
    struct hook_order_state states[] = {
        {&recorder, 1},
        {&recorder, 2},
        {&recorder, 3},
    };

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_hook_add(uc, &first, UC_HOOK_CODE, test_uc_hook_order_cb, &states[0],
                   1, 0));
    OK(uc_hook_add(uc, &middle, UC_HOOK_CODE, test_uc_hook_order_cb, &states[1],
                   1, 0));
    OK(uc_hook_add(uc, &last, UC_HOOK_CODE, test_uc_hook_order_cb, &states[2],
                   1, 0));

    OK(uc_hook_suspend(uc, middle));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(recorder.count == 2);
    TEST_CHECK(recorder.events[0] == 1);
    TEST_CHECK(recorder.events[1] == 3);

    recorder.count = 0;
    OK(uc_hook_resume(uc, middle));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(recorder.count == 3);
    TEST_CHECK(recorder.events[0] == 1);
    TEST_CHECK(recorder.events[1] == 2);
    TEST_CHECK(recorder.events[2] == 3);

    OK(uc_close(uc));
}

static void test_uc_hook_suspend_invalid_handle(void)
{
    uc_engine *uc, *foreign_uc, *closed_uc;
    char code[] = "\x90";
    uc_hook local_hook, foreign_hook, closed_hook;
    size_t count = 0;
    bool suspended = false;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    uc_common_setup(&foreign_uc, UC_ARCH_X86, UC_MODE_32, code,
                    sizeof(code) - 1);
    uc_common_setup(&closed_uc, UC_ARCH_X86, UC_MODE_32, code,
                    sizeof(code) - 1);
    OK(uc_hook_add(uc, &local_hook, UC_HOOK_CODE, test_uc_hook_count_cb,
                   &count, 1, 0));
    OK(uc_hook_add(foreign_uc, &foreign_hook, UC_HOOK_CODE,
                   test_uc_hook_count_cb, &count, 1, 0));
    OK(uc_hook_add(closed_uc, &closed_hook, UC_HOOK_CODE,
                   test_uc_hook_count_cb, &count, 1, 0));
    OK(uc_close(closed_uc));

    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, 0));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, 0));
    uc_assert_err(UC_ERR_HOOK, uc_hook_is_suspended(uc, 0, &suspended));
    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, foreign_hook));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, foreign_hook));
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, foreign_hook, &suspended));
    uc_assert_err(UC_ERR_HOOK, uc_hook_suspend(uc, closed_hook));
    uc_assert_err(UC_ERR_HOOK, uc_hook_resume(uc, closed_hook));
    uc_assert_err(UC_ERR_HOOK,
                  uc_hook_is_suspended(uc, closed_hook, &suspended));

    OK(uc_hook_suspend(uc, local_hook));
    OK(uc_hook_resume(uc, local_hook));
    OK(uc_close(foreign_uc));
    OK(uc_close(uc));
}

struct hook_in_state {
    uint32_t value;
    size_t calls;
};

static uint32_t test_uc_hook_in_cb(uc_engine *uc, uint32_t port, int size,
                                   void *user_data)
{
    struct hook_in_state *state = user_data;
    state->calls++;
    return state->value;
}

static void test_uc_hook_suspend_skips_in_result(void)
{
    uc_engine *uc;
    char code[] =
        "\xba\x34\x12\x00\x00" // mov edx, 0x1234
        "\xec";                // in al, dx
    uc_hook suspended_hook, active_hook;
    struct hook_in_state suspended = {0x11, 0};
    struct hook_in_state active = {0x5a, 0};
    uint32_t eax = 0;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_hook_add(uc, &suspended_hook, UC_HOOK_INSN, test_uc_hook_in_cb,
                   &suspended, 1, 0, UC_X86_INS_IN));
    OK(uc_hook_add(uc, &active_hook, UC_HOOK_INSN, test_uc_hook_in_cb, &active,
                   1, 0, UC_X86_INS_IN));
    OK(uc_hook_suspend(uc, suspended_hook));

    OK(uc_reg_write(uc, UC_X86_REG_EAX, &eax));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    OK(uc_reg_read(uc, UC_X86_REG_EAX, &eax));

    TEST_CHECK(suspended.calls == 0);
    TEST_CHECK(active.calls == 1);
    TEST_CHECK((eax & 0xff) == active.value);

    OK(uc_close(uc));
}

static bool test_uc_hook_unmapped_cb(uc_engine *uc, uc_mem_type type,
                                     uint64_t address, int size, int64_t value,
                                     void *user_data)
{
    size_t *calls = user_data;
    (*calls)++;
    return true;
}

static void test_uc_hook_suspend_does_not_handle_unmapped_memory(void)
{
    uc_engine *uc;
    char code[] = "\xa1\x00\x00\x20\x00"; // mov eax, dword ptr [0x200000]
    uc_hook hook;
    size_t calls = 0;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_hook_add(uc, &hook, UC_HOOK_MEM_READ_UNMAPPED,
                   test_uc_hook_unmapped_cb, &calls, 1, 0));
    OK(uc_hook_suspend(uc, hook));

    uc_assert_err(
        UC_ERR_READ_UNMAPPED,
        uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(calls == 0);

    OK(uc_close(uc));
}

static bool test_uc_hook_tlb_fill_cb(uc_engine *uc, uint64_t vaddr,
                                     uc_mem_type type, uc_tlb_entry *result,
                                     void *user_data)
{
    size_t *calls = user_data;
    (*calls)++;
    result->paddr = vaddr;
    result->perms = UC_PROT_ALL;
    return true;
}

static void test_uc_hook_suspend_uses_default_tlb(void)
{
    uc_engine *uc;
    char code[] = "\x90";
    uc_hook hook;
    size_t calls = 0;

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_32, code, sizeof(code) - 1);
    OK(uc_ctl_tlb_mode(uc, UC_TLB_VIRTUAL));
    OK(uc_hook_add(uc, &hook, UC_HOOK_TLB_FILL, test_uc_hook_tlb_fill_cb,
                   &calls, 1, 0));
    OK(uc_hook_suspend(uc, hook));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    TEST_CHECK(calls == 0);

    OK(uc_close(uc));
}

enum close_race_operation {
    CLOSE_RACE_EMULATE,
    CLOSE_RACE_SUSPEND,
    CLOSE_RACE_RESUME,
    CLOSE_RACE_QUERY,
    CLOSE_RACE_DELETE,
};

struct close_race_state {
    uc_engine *uc;
    uc_hook hook;
    enum close_race_operation operation;
    volatile long ready;
    volatile long start;
    uc_err operation_result;
    uc_err close_result;
};

static void test_close_race_wait(struct close_race_state *state)
{
    test_atomic_increment(&state->ready);
    while (!test_atomic_load(&state->start)) {
        test_thread_yield();
    }
}

static TEST_THREAD_ENTRY test_close_race_operation_thread(void *opaque)
{
    struct close_race_state *state = opaque;
    bool suspended;

    test_close_race_wait(state);
    switch (state->operation) {
    case CLOSE_RACE_EMULATE:
        state->operation_result =
            uc_emu_start(state->uc, code_start, code_start + 2, 0, 10000);
        break;
    case CLOSE_RACE_SUSPEND:
        state->operation_result = uc_hook_suspend(state->uc, state->hook);
        break;
    case CLOSE_RACE_RESUME:
        state->operation_result = uc_hook_resume(state->uc, state->hook);
        break;
    case CLOSE_RACE_QUERY:
        state->operation_result =
            uc_hook_is_suspended(state->uc, state->hook, &suspended);
        break;
    case CLOSE_RACE_DELETE:
        state->operation_result = uc_hook_del(state->uc, state->hook);
        break;
    }

    TEST_THREAD_RETURN;
}

static TEST_THREAD_ENTRY test_close_race_close_thread(void *opaque)
{
    struct close_race_state *state = opaque;

    test_close_race_wait(state);
    state->close_result = uc_close(state->uc);
    TEST_THREAD_RETURN;
}

static void test_uc_hook_close_race(void)
{
    const enum close_race_operation operations[] = {
        CLOSE_RACE_EMULATE, CLOSE_RACE_SUSPEND, CLOSE_RACE_RESUME,
        CLOSE_RACE_QUERY,   CLOSE_RACE_DELETE,
    };
    char code[] = "\xeb\xfe"; // jmp $

    for (size_t i = 0; i < 40; i++) {
        struct close_race_state state = {
            NULL, 0, operations[i % 5], 0, 0, UC_ERR_OK, UC_ERR_OK,
        };
        test_thread_t operation_thread, close_thread;
        size_t calls = 0;

        uc_common_setup(&state.uc, UC_ARCH_X86, UC_MODE_32, code,
                        sizeof(code) - 1);
        OK(uc_hook_add(state.uc, &state.hook, UC_HOOK_CODE,
                       test_uc_hook_count_cb, &calls, 1, 0));
        if (state.operation == CLOSE_RACE_EMULATE ||
            state.operation == CLOSE_RACE_RESUME) {
            OK(uc_hook_suspend(state.uc, state.hook));
        }

        TEST_ASSERT(test_thread_start(&operation_thread,
                                      test_close_race_operation_thread,
                                      &state));
        TEST_ASSERT(test_thread_start(&close_thread, test_close_race_close_thread,
                                      &state));
        while (test_atomic_load(&state.ready) != 2) {
            test_thread_yield();
        }
        test_atomic_store(&state.start, 1);
        test_thread_join(operation_thread);
        test_thread_join(close_thread);

        TEST_CHECK(state.close_result == UC_ERR_OK);
        if (state.operation == CLOSE_RACE_DELETE) {
            TEST_CHECK(state.operation_result == UC_ERR_OK);
        } else if (state.operation == CLOSE_RACE_EMULATE) {
            TEST_CHECK(state.operation_result == UC_ERR_OK ||
                       state.operation_result == UC_ERR_HANDLE);
            TEST_CHECK(calls == 0);
        } else {
            TEST_CHECK(state.operation_result == UC_ERR_OK ||
                       state.operation_result == UC_ERR_HOOK);
        }
    }
}

static void test_uc_emu_stop_set_ip_callback(uc_engine *uc, uint64_t address,
                                             uint32_t size, void *userdata)
{
    uint64_t rip = code_start + 0xb;

    if (address == code_start + 0x7) {
        uc_emu_stop(uc);
        uc_reg_write(uc, UC_X86_REG_RIP, &rip);
    }
}

static void test_uc_emu_stop_set_ip(void)
{
    uc_engine *uc;
    uc_hook h;
    uint64_t rip;

    char code[] =
        "\x48\x31\xc0" // 0x0    xor rax, rax    : rax = 0
        "\x90"         // 0x3    nop             :
        "\x48\xff\xc0" // 0x4    inc rax         : rax++
        "\x90"         // 0x7    nop             : <-- going to stop here
        "\x48\xff\xc0" // 0x8    inc rax         : rax++
        "\x90"         // 0xb    nop             :
        "\x0f\x0b"     // 0xc    ud2             : <-- will raise
                       // UC_ERR_INSN_INVALID, but should not never be reached
        "\x90"         // 0xe    nop             :
        "\x90";        // 0xf    nop             :

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_64, code, sizeof(code) - 1);
    OK(uc_hook_add(uc, &h, UC_HOOK_CODE, test_uc_emu_stop_set_ip_callback, NULL,
                   1, 0));
    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));
    OK(uc_reg_read(uc, UC_X86_REG_RIP, &rip));
    TEST_CHECK(rip == code_start + 0xb);
    OK(uc_close(uc));
}

static bool test_tlb_clear_tlb(uc_engine *uc, uint64_t addr, uc_mem_type type,
                               uc_tlb_entry *result, void *user_data)
{
    size_t *tlbcount = (size_t *)user_data;
    *tlbcount += 1;
    result->paddr = addr;
    result->perms = UC_PROT_ALL;
    return true;
}

static void test_tlb_clear_syscall(uc_engine *uc, void *user_data)
{
    OK(uc_ctl_flush_tlb(uc));
}

static void test_tlb_clear(void)
{
    uc_engine *uc;
    uc_hook hook1, hook2;
    size_t tlbcount = 0;
    char code[] =
        "\xa3\x00\x00\x20\x00\x00\x00\x00\x00\x0f\x05\xa3\x00\x00\x20\x00\x00"
        "\x00\x00\x00"; // movabs  dword ptr [0x200000], eax; syscall; movabs
                        // dword ptr [0x200000], eax

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_64, code, sizeof(code) - 1);
    OK(uc_mem_map(uc, 0x200000, 0x1000, UC_PROT_ALL));

    OK(uc_ctl_tlb_mode(uc, UC_TLB_VIRTUAL));
    OK(uc_hook_add(uc, &hook1, UC_HOOK_TLB_FILL, test_tlb_clear_tlb, &tlbcount,
                   1, 0));
    OK(uc_hook_add(uc, &hook2, UC_HOOK_INSN, test_tlb_clear_syscall, NULL, 1, 0,
                   UC_X86_INS_SYSCALL));

    OK(uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    TEST_CHECK(tlbcount == 4);

    OK(uc_close(uc));
}

static void test_noexec(void)
{
    uc_engine *uc;
    /* mov al, byte ptr[rip]
     * nop
     */
    char code[] = "\x8a\x05\x00\x00\x00\x00\x90";

    uc_common_setup(&uc, UC_ARCH_X86, UC_MODE_64, code, sizeof(code) - 1);
    OK(uc_ctl_tlb_mode(uc, UC_TLB_VIRTUAL));
    OK(uc_mem_protect(uc, code_start, code_start + 0x1000, UC_PROT_EXEC));

    uc_assert_err(
        UC_ERR_READ_PROT,
        uc_emu_start(uc, code_start, code_start + sizeof(code) - 1, 0, 0));

    OK(uc_close(uc));
}

TEST_LIST = {
    {"test_uc_ctl_mode", test_uc_ctl_mode},
    {"test_uc_ctl_page_size", test_uc_ctl_page_size},
    {"test_uc_ctl_arch", test_uc_ctl_arch},
    {"test_uc_ctl_time_out", test_uc_ctl_time_out},
    {"test_uc_ctl_exits", test_uc_ctl_exits},
    {"test_uc_ctl_tb_cache", test_uc_ctl_tb_cache},
#ifdef UNICORN_HAS_ARM
    {"test_uc_ctl_change_page_size", test_uc_ctl_change_page_size},
    {"test_uc_ctl_arm_cpu", test_uc_ctl_arm_cpu},
#endif
#ifdef UNICORN_HAS_ARM64
    {"test_uc_ctl_change_page_size_arm64", test_uc_ctl_change_page_size_arm64},
#endif
    {"test_uc_hook_cached_uaf", test_uc_hook_cached_uaf},
    {"test_uc_hook_suspend_lifecycle", test_uc_hook_suspend_lifecycle},
    {"test_uc_hook_suspend_preserves_order",
     test_uc_hook_suspend_preserves_order},
    {"test_uc_hook_suspend_invalid_handle",
     test_uc_hook_suspend_invalid_handle},
    {"test_uc_hook_suspend_skips_in_result",
     test_uc_hook_suspend_skips_in_result},
    {"test_uc_hook_suspend_does_not_handle_unmapped_memory",
     test_uc_hook_suspend_does_not_handle_unmapped_memory},
    {"test_uc_hook_suspend_uses_default_tlb",
     test_uc_hook_suspend_uses_default_tlb},
    {"test_uc_hook_close_race", test_uc_hook_close_race},
    {"test_uc_emu_stop_set_ip", test_uc_emu_stop_set_ip},
    {"test_tlb_clear", test_tlb_clear},
    {"test_noexec", test_noexec},
    {NULL, NULL}};
