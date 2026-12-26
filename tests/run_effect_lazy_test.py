"""Deferred effect publication against the immediate one: same draws, getters, reference counts and buffer contents.
   python tests/run_effect_lazy_test.py [seeds] [rounds]"""
import os, shutil, subprocess, sys, tempfile
from pathlib import Path
from run_host_runtime_test import ROOT, linux_path
import qemu_count

seeds, rounds = (int(sys.argv[1]) if len(sys.argv) > 1 else 24), (int(sys.argv[2]) if len(sys.argv) > 2 else 40000)
scratch = Path(tempfile.gettempdir()) / "cryo98/opB/efflazy"
scratch.mkdir(parents=True, exist_ok=True)
header = (ROOT / "android/runtime/recomp_types.h").read_text()
guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard) == 1
(scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC test: existing scalar backend. */"))
shutil.copyfile(ROOT / "android/runtime/instruction_math.h", scratch / "instruction_math.h")
prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
exe = linux_path(scratch / "effect_lazy_test")
render = ROOT / "android/render10"
subprocess.run(prefix + ["gcc", "-std=gnu11", "-O1", "-g", "-w", "-fno-strict-aliasing", "-DCRYO_COM_EXTERNAL", "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/host"),
    "-I" + linux_path(ROOT / "android/runtime"), "-I" + linux_path(render), "-DRECOMP_X87_WINDOW", "-DVOID_GUEST_BASE=0x2000000000ull",
    *(linux_path(p) for p in (ROOT / "tests/effect_lazy_test.c", render / "r10_device.c", render / "r10_objects.c")),
    "-no-pie", "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", exe], check=True)
# The runs and the comparison stay inside Linux: wsl.exe sometimes drops the end of a long output.
script = scratch / "effect_lazy_test.sh"
script.write_text(r"""exe=$1; seeds=$2; rounds=$3; d=$(mktemp -d)
one() {
    seed=$1
    for lazy in 0 1 2 3; do
        CRYO_EFFECT_LAZY=$lazy $exe $seed $rounds > $d/$seed.$lazy 2> $d/$seed.$lazy.err || { echo "seed $seed lazy $lazy: exit $?"; tail -n 2 $d/$seed.$lazy | cut -c1-600; return 1; }
        [ $seed -le 2 ] && echo "$(cat $d/$seed.$lazy.err), $(wc -l < $d/$seed.$lazy) lines"
        [ $lazy = 0 ] && continue
        n=$(cmp $d/$seed.0 $d/$seed.$lazy | sed "s/.*line //")
        [ -z "$n" ] && continue
        echo "seed $seed lazy $lazy: line $n differs"
        sed -n "$((n > 3 ? n - 3 : 1)),${n}p" $d/$seed.0 | cut -c1-1200
        diff <(sed -n ${n}p $d/$seed.0 | tr ' ' '\n') <(sed -n ${n}p $d/$seed.$lazy | tr ' ' '\n')
        return 1
    done
    rm $d/$seed.*
}
bad=0; first=1
while [ $first -le $seeds ]; do
    jobs=""; for k in 0 1 2 3; do s=$((first + k)); [ $s -le $seeds ] && { one $s & jobs="$jobs $!"; }; done
    for j in $jobs; do wait $j || bad=1; done
    [ $bad = 1 ] && break
    first=$((first + 4))
done
rm -r $d; exit $bad
""", newline="\n")
if subprocess.run(prefix + ["bash", linux_path(script), exe, str(seeds), str(rounds)]).returncode: sys.exit(1)
print(f"effect publication: {seeds} seeds x {rounds} calls, modes 1, 2 and 3 equal to 0")

# aarch64 instructions for one mesh of the engine: 6 state calls, 3 textures, 8 numbers, Apply, DrawIndexed (mock COM and backend).
clang = next(Path(os.environ["LOCALAPPDATA"], "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin").glob("clang.exe"))
arm = scratch / "effect_lazy_arm"
subprocess.run([str(clang), "--target=aarch64-linux-android29", "-std=gnu11", "-O2", "-w", "-static", "-fno-strict-aliasing", "-ffp-contract=off", "-DCRYO_COM_EXTERNAL",
    "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/host"), "-I" + str(render), "-DRECOMP_X87_WINDOW",
    *(str(p) for p in (ROOT / "tests/effect_lazy_test.c", render / "r10_device.c", render / "r10_objects.c")),
    "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", str(arm)], check=True)
for lazy in "0123":
    print(f"CRYO_EFFECT_LAZY={lazy}: {qemu_count.per_call(arm, ['bench', lazy]):.0f} aarch64 instructions per mesh", flush=True)
