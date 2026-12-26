#include "native_rt.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define LS_TABLE 0x0877E148u
#define LS_COUNT 0x0877E150u
#define TABLE 0x00100000u
#define REPLACEMENT_TABLE 0x00200000u
#define STRIDE 716u
#define FLAGS 0x298u
#define USAGE 0x29Cu
#define GUEST_SIZE 0x09000000u

uint32_t g_esp;
ptrdiff_t g_mem_base;
int cryo_native_plain = 1;
uint64_t cryo_native_one_off = UINT64_MAX;

int cryo_native_on_slow(uint32_t va) { return va == 0x0040A907u; }
int cryo_native_verify_slow(uint32_t va) { (void)va; return 0; }
void sub_0040A907(void);

static unsigned lifted_calls;
static int mode;
enum { WRITE_FLAGS, WRITE_USAGE, LEAVE_RECORD, ZERO_COUNT, REPLACE_TABLE };

int void_vm_readable(uint32_t address, uint32_t size)
{
    return address >= 0x10000u && (uint64_t)address + size <= GUEST_SIZE;
}

int void_vm_writable(uint32_t address, uint32_t size)
{
    return void_vm_readable(address, size);
}

void void_log(const char *fmt, ...)
{
    (void)fmt;
}

void sub_0040A907__lifted(void)
{
    ++lifted_calls;
    switch (mode) {
    case WRITE_FLAGS:
        MEM32(TABLE + FLAGS) = 0x00100050u;
        break;
    case WRITE_USAGE:
        MEM32(TABLE + USAGE) = 0x00000005u;
        break;
    case LEAVE_RECORD:
    case ZERO_COUNT:
        break;
    case REPLACE_TABLE:
        MEM32(TABLE + FLAGS) = 0x00100050u;
        MEM32(LS_TABLE) = REPLACEMENT_TABLE;
        break;
    }
}

static void check(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL load_scripts_flags: %s\n", message);
        exit(1);
    }
}

static void begin_case(unsigned count, uint32_t flags, uint32_t usage, int selected_mode)
{
    memset((void *)ADDR(TABLE), 0, 2 * STRIDE);
    MEM32(LS_TABLE) = TABLE;
    MEM32(LS_COUNT) = count;
    MEM32(TABLE + FLAGS) = flags;
    MEM32(TABLE + USAGE) = usage;
    lifted_calls = 0;
    mode = selected_mode;
}

static void run_case(uint32_t expected_flags, uint32_t expected_usage,
                     uint32_t expected_table, const char *message)
{
    sub_0040A907();
    check(lifted_calls == 1, "lifted routine was not called exactly once");
    check(MEM32(TABLE + FLAGS) == expected_flags, message);
    check(MEM32(TABLE + USAGE) == expected_usage, message);
    check(MEM32(LS_TABLE) == expected_table, "unexpected material table pointer");
}

int main(void)
{
    void *memory = mmap((void *)(uintptr_t)VOID_GUEST_BASE, GUEST_SIZE,
                        PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    check(memory == (void *)(uintptr_t)VOID_GUEST_BASE, "could not map guest memory");
    g_mem_base = (ptrdiff_t)memory;

    begin_case(1, 0x40100040u, 0, WRITE_FLAGS);
    run_case(0x40100050u, 0, TABLE, "static material flags were not preserved");

    begin_case(1, 0, 0x300u, WRITE_USAGE);
    run_case(0, 0x305u, TABLE, "parsed material usage bits were not preserved");

    begin_case(1, 0x40100040u, 0x300u, LEAVE_RECORD);
    run_case(0x40100040u, 0x300u, TABLE, "untouched material record changed");

    begin_case(0, 0, 0, ZERO_COUNT);
    sub_0040A907();
    check(lifted_calls == 1, "zero-count case did not call lifted routine exactly once");
    check(MEM32(LS_TABLE) == TABLE, "zero-count case changed table pointer");

    begin_case(1, 0x40100040u, 0x300u, REPLACE_TABLE);
    run_case(0x00100050u, 0x300u, REPLACEMENT_TABLE,
             "table replacement should leave lifted values alone");

    puts("PASS load scripts flags: 5 cases, lifted routine called exactly once per case");
    return 0;
}
