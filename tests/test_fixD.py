"""Offline fixD regressions. Real migration, telemetry and native verify code; no device."""
import os
from pathlib import Path
import subprocess
import sys

from run_host_runtime_test import linux_path
from run_native_diff_x87_test import HARNESS_OK, extract

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/fixD-tests"
PREFIX = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []


def run(command, **kw):
    return subprocess.run(command, check=True, **kw)


def compile_c(name, sources, extra=()):
    binary = OUT / name
    run(PREFIX + ["gcc", "-std=gnu11", "-O2", "-g", "-fno-strict-aliasing", "-fwrapv",
                  "-ffp-contract=off", "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                  "-I" + linux_path(OUT), "-I" + linux_path(ROOT / "android/host"),
                  "-I" + linux_path(ROOT / "android/native"), "-I" + linux_path(ROOT / "android/runtime"),
                  *extra, *map(linux_path, sources), "-pthread", "-Wl,--gc-sections", "-lm", "-o", linux_path(binary)])
    return binary


def migration():
    binary = compile_c("migration", [ROOT / "tests/fixD_migration_test.c"])
    # Filesystem fixtures must live in WSL for POSIX renameat2 and mtime semantics.
    script = r'''
import hashlib, os, pathlib, subprocess, sys, tempfile
binary=sys.argv[1]
def fingerprint(path):
    return (path.read_bytes(),path.stat().st_mtime_ns)
with tempfile.TemporaryDirectory(prefix="fixD-migration-") as temp:
    base=pathlib.Path(temp)
    for mode in ("normal","enosys","eperm","copy-error","copy-hash","published-hash","ioerror","race","interrupt","existing"):
        root=base/mode;old=root/"old";new=root/"new";old.mkdir(parents=True);new.mkdir()
        source=old/"save.sav";source.write_bytes(bytes(range(256))*300)
        os.utime(source,ns=(1234567890000000000,1234567890000000000));before=fingerprint(source)
        if mode=="existing":(new/"save.sav").write_bytes(b"new")
        p=subprocess.run([binary,mode,str(old),str(new)],capture_output=True,text=True)
        assert fingerprint(source)==before,(mode,"source changed")
        if mode=="interrupt":
            assert p.returncode==77 and not (new/".migrated").exists() and not (new/"save.sav").exists()
            p=subprocess.run([binary,"enosys",str(old),str(new)],capture_output=True,text=True,check=True)
            assert p.stdout.splitlines()[0]==str(new) and fingerprint(new/"save.sav")==before
        elif mode in ("normal","enosys","eperm","ioerror","existing"):
            assert p.returncode==0 and p.stdout.splitlines()[0]==str(new),(mode,p.stdout,p.stderr)
            assert (new/".migrated").exists()
            if mode=="existing":assert (new/"save.sav").read_bytes()==b"new" and p.stdout.splitlines()[1]=="0 1"
            else:assert fingerprint(new/"save.sav")==before and hashlib.sha256(before[0]).hexdigest() in (new/".migrated").read_text()
        else:
            assert p.returncode==0 and p.stdout.splitlines()[0]==str(old),(mode,p.stdout,p.stderr)
            assert not (new/".migrated").exists()
            if mode=="race":assert (new/"save.sav").read_bytes()==b"new"
        print("PASS migration",mode)
    old=base/"concurrent-old";new=base/"concurrent-new";old.mkdir();new.mkdir();(old/"a").write_bytes(b"abc"*100000)
    procs=[subprocess.Popen([binary,"enosys",str(old),str(new)],stdout=subprocess.PIPE,text=True) for _ in range(4)]
    for p in procs:
        out,_=p.communicate();assert p.returncode==0 and out.splitlines()[0]==str(new)
    assert (old/"a").read_bytes()==(new/"a").read_bytes()
    print("PASS migration concurrent native locks + fallback rename")
'''
    driver = OUT / "migration_driver.py"
    driver.write_text(script)
    run(PREFIX + ["python3", linux_path(driver), linux_path(binary)])


def native():
    header = (ROOT / "android/runtime/recomp_types.h").read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (OUT / "recomp_types.h").write_text(header.replace(guard, "/* Host scalar test. */"))
    parts = [b'#include "recomp_types.h"\nvoid sub_006267DF(void);']
    for unit, names in ((70, ("00614555", "0061456C", "006144F7", "006145C8")),
                        (68, ("0060E04D", "0060E030")), (65, ("005ED520",))):
        code = (ROOT / f"generated/cryostasis/functions_{unit:04d}.c").read_bytes()
        for name in names:
            parts.append(extract(code, "sub_" + name, rename=name == "005ED520"))
    (OUT / "lifted.c").write_bytes(b"\n".join(parts))
    harness = HARNESS_OK[:HARNESS_OK.index('    memset((void *)ADDR(0x30000u), 0, 0x12000u);', HARNESS_OK.index("int main(void)"))]
    harness += '''
    page=mmap((void *)(uintptr_t)(VOID_GUEST_BASE+0x100000u),0x200000u,
        PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    if(page==MAP_FAILED)return 2;
    for(i=8192;i<=8193;i++) {
        int j;uint32_t vas[1]={0x160000u},ns[1]={(uint32_t)i*12u};
        memset((void *)ADDR(0x21000u),0,0x300u);
        MEM32(0x210E4u)=i;MEM32(0x21274u)=0x100000u;MEM32(0x212A4u)=0x150000u;
        put_v(0x150000u,0,0,0,0);put_v(0x150000u,1,1,0,0);put_v(0x150000u,2,0,1,0);
        for(j=0;j<i;j++)put_tri(0x100000u,j,0,1,2);
        prime();MEM32(g_esp+4)=0x21000u;MEM32(g_esp+8)=0x160000u;
        check(sub_005ED520,sub_005ED520__lifted,"face-snapshot-cap",vas,ns,1);
    }
    if(failures)return 1; puts("PASS face differential and verify replay, including 8192/8193 triangles");return 0;
}
'''
    harness = harness.replace("uint16_t g_fpu_cw;", "uint16_t g_fpu_cw, g_fpu_sw, g_fpu_tw;\nunsigned g_fpu_top_bias;")
    # Current runtime leaves popped slots lazy. They are tagged empty, and their
    # stale payload is not an x87 value. Compare all occupied slots bit-for-bit.
    harness = harness.replace("g_fp_sp = 128; g_fp_top = 2;", "g_fp_sp = 128; g_fp_top = 0;")
    harness = harness.replace("sizeof a.st) || memcmp(a.sti, b.sti, sizeof a.sti)",
                              "a.fp_top * sizeof(double)) || memcmp(a.sti, b.sti, a.fp_top * sizeof(int64_t))")
    harness = harness.replace('void void_log(const char *fmt, ...) { (void)fmt; }',
        'void void_log(const char *fmt, ...) { va_list ap;va_start(ap,fmt);vfprintf(stderr,fmt,ap);fputc(10,stderr);va_end(ap); }')
    # check_cull of the shared harness is not called here; these are the globals its generated stubs own.
    harness = ('#include <stdarg.h>\n#include <stdint.h>\nuint32_t test_mesh_va, test_self_va, filter_result, quad_fail_call, '
               'shrink_to_count, callback_ecx_bad;\n') + harness
    harness += '''
void cryo_native_report(uint32_t va,unsigned calls,unsigned mismatches,const char *detail) {
    if(va==0x005ED520u && mismatches) {
        fprintf(stderr,"verify mismatch calls=%u count=%u %s\\n",calls,mismatches,detail);abort();
    }
}
'''
    harness = harness.replace("save(&a);", "save(&a); uint8_t args_l[12]; memcpy(args_l,(void *)ADDR(in.gpr[4]),12);")
    harness = harness.replace('if (!why && memcmp(stack_l,',
                              'if(!why && memcmp(args_l,(void *)ADDR(in.gpr[4]),12))why="caller-args";\n    if (!why && memcmp(stack_l,')
    harness = harness.replace('int main(void) {', '''
static int allocation_index, fail_allocation = -1;
void *fixD_malloc(size_t n) {
    if(allocation_index++ == fail_allocation)return NULL;
    return malloc(n);
}
int main(void) {
    const char *failure=getenv("FIXD_FAIL_ALLOC");
    if(failure)fail_allocation=atoi(failure);
''')
    (OUT / "native_harness.c").write_text(harness)
    hot = (ROOT / "android/native/hot_x87.c").read_text()
    (OUT / "hot.c").write_text('#include <stdlib.h>\nvoid *fixD_malloc(size_t);\n#define malloc fixD_malloc\n' + hot)
    # Intercept every report (the production logger is rate-limited) so no
    # register, status, occupied x87, stack or output mismatch can go unnoticed.
    rt = (ROOT / "android/native/native_rt.c").read_text()
    (OUT / "native_rt_test.c").write_text(rt.replace("void cryo_native_report(", "void fixD_unused_report("))
    sources = [OUT / "lifted.c", OUT / "native_harness.c", OUT / "native_rt_test.c", OUT / "hot.c"]
    binary = compile_c("native", sources, ["-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE"])
    for verify in ("0", "005ED520", "1"):
        run(PREFIX + ["env", "CRYO_NATIVE_VERIFY=" + verify, linux_path(binary)])
    for allocation in range(6):
        run(PREFIX + ["env", "CRYO_NATIVE_VERIFY=005ED520", "FIXD_FAIL_ALLOC=" + str(allocation), linux_path(binary)])
    if "--negative-control" in sys.argv:
        old = subprocess.check_output(["git", "show", "00c0a76:android/native/hot_x87.c"], cwd=ROOT)
        (OUT / "old_hot.c").write_bytes(old)
        negative = compile_c("native_old", sources[:-1] + [OUT / "old_hot.c"],
                             ["-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE"])
        result = subprocess.run(PREFIX + ["env", "CRYO_NATIVE_VERIFY=005ED520", linux_path(negative)], capture_output=True, text=True)
        assert result.returncode in (-11, 139), (result.returncode, result.stdout, result.stderr)
        print("PASS negative control: 00c0a76 verify wrapper crashes SIGSEGV on the same fixtures")
    clang = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if os.name == "nt":
        run([str(clang), "--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off",
             "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE", "-DRECOMP_GUEST_STATE_SEPARATE", "-DRECOMP_CALL_DIAG",
             "-include", "android/runtime/guest_state_prefix.h", "-Iandroid/runtime", "-Iandroid/native", "-c",
             "android/native/hot_x87.c", "-o", str(OUT / "hot_x87.o")], cwd=ROOT)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    migration()
    run(PREFIX + [linux_path(compile_c("loadstat", [ROOT / "tests/fixD_loadstat_test.c"]))])
    native()
    print("PASS all fixD regressions")


if __name__ == "__main__":
    main()
