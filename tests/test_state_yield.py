"""Does a loop give the machine away at its next pass when another thread asks for it? Short form against guest state in C locals.

A waiting thread writes RECOMP_YIELD_EVERY into g_backedges (threads.c) and expects the hand-over at the next backward jump. The test runs the
loops without calls of a unit in unicorn, writes the counter after a random number of instructions, and calls the request lost if the run
ends without a hand-over and without the request still standing in the counter.

    CRYO_TEST_UNICORN=1 python tests/test_state_yield.py [-plant] [-cases N] <module/functions_NNNN.c> ...
-plant   the loops count in a variable of their own: the test has to report lost requests"""
import os
from pathlib import Path
import pickle
import random
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tests"), str(ROOT / "tools")]
import test_forms as T
import state_locals as S
import test_state_locals as X

EVERY = 0x10000
LONG = 30000            # instructions of one run; the request comes before 20000


class Runner(X.Runner):
    asked, limit = None, 0

    def count(self, start, size):
        self.ran, end = 0, start + size

        def block(uc, address, size, data):
            if start <= address < end:
                return
            self.ran += size // 4
            if self.ran > LONG:
                uc.emu_stop()
            if self.limit and self.ran >= self.limit and not self.asked:
                self.asked = True
                uc.mem_write(self.symbols["g_backedges"], EVERY.to_bytes(4, "little"))
        self.uc.hook_add(X.UC_HOOK_BLOCK, block)


def main():
    arguments, plant, cases = sys.argv[1:], "-plant" in sys.argv, 40
    arguments = [a for a in arguments if a != "-plant"]
    if "-cases" in arguments:
        at = arguments.index("-cases")
        cases = int(arguments[at + 1])
        del arguments[at:at + 2]
    T.FLAGS = [f"-DRECOMP_YIELD_EVERY={EVERY}u" if f.startswith("-DRECOMP_YIELD_EVERY") else f for f in T.FLAGS]
    table = max((X.WORK / "work").glob("tables-*.pickle"), key=lambda p: p.stat().st_mtime)
    program = S.Program.of_tables(pickle.loads(table.read_bytes()))
    total = {"old": [0, 0, 0], "new": [0, 0, 0]}      # answered, still standing (no loop came after it), lost
    X.BUILD = ROOT / "build/state_yield_test"
    for unit in arguments:
        exe, symbols, bodies, index, _, _ = X.build(unit, program, X.pops(X.WORK / "in" / unit.split("/")[0]), False, "counter" if plant else None)
        text = (X.WORK / "src" / unit).read_text(encoding="utf-8", errors="surrogateescape")
        loops = [b for b in bodies if "RC_BACKEDGE_QUIET();" in text[(m := re.search(r"^void sub_%s\(void\) \{" % b, text, re.M)).start():
                                                                     S.BODY_END.search(text, m.end()).end()]]
        runner = Runner(exe, symbols)
        runner.count(*symbols[".harness"])
        lost = set()
        for body in loops:
            source = random.Random(int(body, 16))
            for k in range(cases):
                seed = 1000003 + int(body, 16) * 31 + k
                for i, form in enumerate(("old", "new")):
                    runner.ran = runner.limit = 0
                    runner.case(seed, f"{form}_{body}", i, index[body], runner.round)
                    if runner.ran < 60:
                        continue
                    runner.ran, runner.limit, runner.asked = 0, source.randrange(20, min(runner.ran, 20000)), False
                    runner.case(seed, f"{form}_{body}", i, index[body], runner.round)
                    if runner.asked:
                        word = lambda name: int.from_bytes(runner.uc.mem_read(symbols[name], 4), "little")
                        state = 0 if word("passes") else 1 if word("g_backedges") >= EVERY else 2
                        total[form][state] += 1
                        if state == 2:
                            lost.add(form + "_" + body)
        print(f"{unit}: {len(loops)} bodies with such loops, requests lost in: {' '.join(sorted(lost)) or 'none'}", flush=True)
    for form, (answered, standing, gone) in total.items():
        print(f"{form}: requests answered at the next pass {answered}, lost {gone}, no loop behind them {standing}")
    if total["new"][2] or not total["new"][0]:
        raise SystemExit("FAILED")


if __name__ == "__main__":
    main()
