"""Executed aarch64 instructions of one call, by a small plugin of qemu-aarch64 6.2 (API version 1, declared by hand).
The program takes a call count as its last argument; the difference of two runs removes start-up and set-up.
This is an instruction count, not a phone time: cache misses and pairing are not in it."""
import os, subprocess
from pathlib import Path
from run_host_runtime_test import ROOT, linux_path

PREFIX = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
PLUGIN = """#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
typedef uint64_t id_t_;
extern void qemu_plugin_register_vcpu_tb_trans_cb(id_t_, void (*)(id_t_, void *));
extern size_t qemu_plugin_tb_n_insns(const void *);
extern void qemu_plugin_register_vcpu_tb_exec_inline(void *, int, void *, uint64_t);
extern void qemu_plugin_register_atexit_cb(id_t_, void (*)(id_t_, void *), void *);
extern void qemu_plugin_outs(const char *);
__attribute__((visibility("default"))) int qemu_plugin_version = 1;
static uint64_t count;
static void trans(id_t_ id, void *tb) { qemu_plugin_register_vcpu_tb_exec_inline(tb, 0, &count, qemu_plugin_tb_n_insns(tb)); }
static void done(id_t_ id, void *u) { char s[64]; snprintf(s, sizeof s, "instructions %llu\\n", (unsigned long long)count); qemu_plugin_outs(s); }
__attribute__((visibility("default"))) int qemu_plugin_install(id_t_ id, const void *info, int argc, char **argv)
{ qemu_plugin_register_vcpu_tb_trans_cb(id, trans); qemu_plugin_register_atexit_cb(id, done, 0); return 0; }
"""


def plugin():
    out = ROOT / "build/qemu_total/libtotal.so"
    if not out.is_file():
        out.parent.mkdir(parents=True, exist_ok=True)
        out.with_suffix(".c").write_text(PLUGIN, newline="\n")
        subprocess.run(PREFIX + ["gcc", "-shared", "-fPIC", "-O2", "-w", "-Wl,--unresolved-symbols=ignore-all", linux_path(out.with_suffix(".c")), "-o", linux_path(out)], check=True)
    return out


def run_total(program, arguments):
    out = subprocess.run(PREFIX + ["qemu-aarch64", "-plugin", linux_path(plugin()), "-d", "plugin", linux_path(program), *map(str, arguments)],
                         check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout
    return int(out.rsplit("instructions ", 1)[1].split()[0])


def per_call(program, arguments, low=500, high=2500):
    return (run_total(program, [*arguments, high]) - run_total(program, [*arguments, low])) / (high - low)
