/* QEMU 6.2 TCG plugin: instructions executed between "hint #(80+k)" (start of slot k) and "hint #(96+k)" (end), k 0-15.
 * Declarations by hand, API version 1. */
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
typedef uint64_t qemu_plugin_id_t;
typedef struct qemu_info_t qemu_info_t;
struct qemu_plugin_tb; struct qemu_plugin_insn;
extern void qemu_plugin_register_vcpu_tb_trans_cb(qemu_plugin_id_t, void (*)(qemu_plugin_id_t, struct qemu_plugin_tb *));
extern size_t qemu_plugin_tb_n_insns(const struct qemu_plugin_tb *);
extern struct qemu_plugin_insn *qemu_plugin_tb_get_insn(const struct qemu_plugin_tb *, size_t);
extern const void *qemu_plugin_insn_data(const struct qemu_plugin_insn *);
extern void qemu_plugin_register_vcpu_insn_exec_inline(struct qemu_plugin_insn *, int, void *, uint64_t);
extern void qemu_plugin_register_vcpu_insn_exec_cb(struct qemu_plugin_insn *, void (*)(unsigned, void *), int, void *);
extern void qemu_plugin_register_atexit_cb(qemu_plugin_id_t, void (*)(qemu_plugin_id_t, void *), void *);
extern void qemu_plugin_outs(const char *);
__attribute__((visibility("default"))) int qemu_plugin_version = 1;
static uint64_t count, start[16], total[16], runs[16];
static void mark(unsigned cpu, void *u) {
    unsigned k = (unsigned)(uintptr_t)u;
    if (k < 16) start[k] = count;
    else { total[k - 16] += count - start[k - 16]; ++runs[k - 16]; }
}
static void trans(qemu_plugin_id_t id, struct qemu_plugin_tb *tb) {
    size_t n = qemu_plugin_tb_n_insns(tb);
    for (size_t i = 0; i < n; ++i) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        uint32_t w = *(const uint32_t *)qemu_plugin_insn_data(insn);
        if ((w & 0xFFFFF01F) == 0xD503201F) {
            unsigned h = w >> 5 & 127;
            if (h >= 80 && h < 112) { qemu_plugin_register_vcpu_insn_exec_cb(insn, mark, 0, (void *)(uintptr_t)(h - 80)); continue; }
        }
        qemu_plugin_register_vcpu_insn_exec_inline(insn, 0, &count, 1);
    }
}
static void done(qemu_plugin_id_t id, void *u) {
    char s[160];
    for (int k = 0; k < 16; ++k) if (runs[k]) {
        snprintf(s, sizeof s, "icount slot %d: runs %llu, instructions %llu, per run %.1f\n", k, (unsigned long long)runs[k], (unsigned long long)total[k], (double)total[k] / runs[k]);
        qemu_plugin_outs(s);
    }
}
__attribute__((visibility("default"))) int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv) {
    qemu_plugin_register_vcpu_tb_trans_cb(id, trans);
    qemu_plugin_register_atexit_cb(id, done, 0);
    return 0;
}
