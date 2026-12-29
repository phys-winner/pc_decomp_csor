"""The save writer (android/host/cryo_save_gather.h, save_commit in files.c) on the PC: the shipped arm64 code in Unicorn.
python tests/test_save_gather.py random [seeds] [files] [kills]
python tests/test_save_gather.py replay <log with "[io] write" lines> <a real save .dat, only read>
"""
import errno, hashlib, random, re, sys, tempfile, time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from linux_unicorn import Files, MALLOC, Program, WRAP
from run_save_gather_test import build

ROOT, SLOT, TEMP = "/t/game", "/t/game/Data/Save/100.dat", "/t/game/Data/Save/saving.tmp"


def one_random(job):
    elf, seed, files, kills = job
    rng, t = random.Random(seed), time.time()
    first, second = 2, 2 + kills + 1 + 4                    # the children of killed(), one by one and gathered
    kill_at = lambda n: rng.randrange(60200) if first <= n < first + kills else rng.randrange(16) if second <= n < second + kills else None
    fs = Files(); fs.folder("/t")
    p = Program(elf, ["test", ROOT, str(seed), str(files), str(kills)], files=fs, kill_at=kill_at, quiet=True, full=errno.ENOSPC if seed % 2 else errno.EFBIG)
    p.run()
    return "seed %d (%.0f s, full = %s): exit %d\n%s" % (seed, time.time() - t, "ENOSPC" if seed % 2 else "EFBIG", p.status >> 8, p.out.decode()), p.status


def one_replay(job):
    """Returns the text of the program, the final files, how often each state of the slot was seen, and the number of system calls of a kind."""
    elf, sizes, data, env, fault = job
    fs = Files(); fs.folder("/t"); fs.put("/t/calls", "\n".join(map(str, sizes)).encode()); fs.put("/t/bytes", data)
    size = sum(sizes) - 4                          # the last 4 bytes go to offset 4, where the game has written 100 before
    first, last = data[:size], data[:4] + data[size:] + data[8:size]
    seen, state, writes = {"old": 0, "new, bar 100": 0, "new": 0, "broken": 0}, {}, [0]

    def after(p, name):
        if b"begin\n" not in p.out:
            state["old"] = fs.get(SLOT)
            return
        node = fs.names.get(SLOT)
        if node is None:
            what = "broken"
        elif state.get("key") == (node.ino, node.changed):
            what = state["what"]
        else:
            n = len(node.data)
            what = "old" if n == len(state["old"]) and node.data == state["old"] else "broken" if n != size else "new" if node.data == last else "new, bar 100" if node.data == first else "broken"
            state["key"], state["what"] = (node.ino, node.changed), what
        seen[what] += 1

    def fail(p, name, path):
        if b"begin\n" not in p.out or not path.startswith("/t/game/Data/Save/"):
            return 0
        if name == "write" and (path == TEMP or "CRYO_SAVE_GATHER=0" in env):
            writes[0] += 1
        kind, number, e = fault
        # Fail one operation. The recovery save uses the same temporary name.
        if state.get("injected") or name != kind:
            return 0
        if kind in ("open", "sync", "close") and path != TEMP:
            return 0
        if kind == "write" and (path != TEMP or writes[0] != number):
            return 0
        if kind == "rename" and path != SLOT:
            return 0
        state["injected"] = True
        return e
    p = Program(elf, ["test", ROOT, "replay", "/t/calls", "/t/bytes"], env, fs, after, fail=fail, quiet=True)
    p.run()
    final = fs.get(SLOT)
    return {"fault": fault, "text": p.out.decode().split("begin\n")[1].strip(), "exit": p.status, "seen": seen, "writes": writes[0], "left": fs.get(TEMP) is not None,
            "slot": "old" if final == state["old"] else "new" if final == last else "broken", "md5": hashlib.md5(final or b"").hexdigest(), "size": len(final or b"")}


def recorded(log):
    runs, last = [], None
    for line in open(log, encoding="utf-8", errors="replace"):
        m = re.search(r"\[io\] write [\d.]+ ms \(machine [\d.]+\) (\d+) B at \S+ tid \d+ (\S+)", line)
        if m and "/Save/" in m[2]:
            if m[2] != last:
                runs.append((m[2].rsplit("/", 1)[1], []))
            last = m[2]
            runs[-1][1].append(int(m[1]))
    return [r for r in runs if r[0].endswith(".dat")]


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("random", "replay") or (sys.argv[1] == "replay" and len(sys.argv) != 4):
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as folder, ProcessPoolExecutor(3) as pool:
        elf = Path(folder) / "cryo_save_gather"
        build(elf, MALLOC, WRAP)
        elf, bad = str(elf), 0
        if sys.argv[1] == "random":
            seeds, files, kills = (list(map(int, sys.argv[2:])) + [4, 60, 40][len(sys.argv) - 2:])[:3]
            for text, status in pool.map(one_random, [(elf, s + 1, files, kills) for s in range(seeds)]):
                print(text, flush=True)
                bad += status != 0
        else:
            real = Path(sys.argv[3]).read_bytes()
            runs = recorded(sys.argv[2])
            if not runs:
                sys.exit("no recorded .dat writes")
            for name, sizes in runs:
                total = sum(sizes); data = bytearray(real[:total])
                data[4:8] = b"\x64\0\0\0"; data[-4:] = b"\x15\x03\0\0"; data = bytes(data)
                print("recorded save %s: %d calls, %d bytes, the first %s" % (name, len(sizes), total, sizes[:8]), flush=True)
                if len(data) < total:
                    print("  the .dat is too short"); bad += 1; continue
                job = lambda env, fault=(None, 0, 0): (elf, sizes, data, env, fault)
                old, new, both = pool.map(one_replay, [job(["CRYO_SAVE_GATHER=0"]), job(["CRYO_SAVE_GATHER=3"]), job(["CRYO_SAVE_GATHER=7"])])
                for title, r in (("old way", old), ("new way", new), ("both ways", both)):
                    print("  %-9s: %s\n             slot %s, %d bytes, md5 %s, %d writes; killed after any one of the system calls: %s" % (title, r["text"].replace("\n", "; "), r["slot"], r["size"], r["md5"], r["writes"], r["seen"]), flush=True)
                # two comparisons: the save before it, and this one
                same = old["md5"] == new["md5"] == both["md5"] and old["slot"] == new["slot"] == "new"
                ok = same and not new["seen"]["broken"] and not both["seen"]["broken"] and not new["left"] and "compared 2," in both["text"] and not (old["exit"] or new["exit"] or both["exit"])
                print("  bytes equal: %s, no kill can hurt the slot: %s" % (same, not new["seen"]["broken"]), flush=True)
                faults = [("write", k + 1, e) for k in range(new["writes"]) for e in ((errno.ENOSPC,) if k % 8 else (errno.ENOSPC, errno.EIO))]
                faults += [(kind, 0, e) for kind in ("open", "sync", "close", "rename") for e in (errno.ENOSPC, errno.EIO)]
                n = 0
                for r in pool.map(one_replay, [job(["CRYO_SAVE_GATHER=3"], f) for f in faults]):
                    told = r["text"].startswith("open 0") or "opened again 0 error %d" % {errno.ENOSPC: 112}.get(r["fault"][2], 5) in r["text"]
                    fine = r["slot"] == "old" and told and not r["left"] and not r["seen"]["broken"] and not r["exit"]
                    n += fine
                    if not fine or r["fault"][0] != "write" or r["fault"][1] in (1, new["writes"]):
                        print("  %s %s: %s; slot %s, temp left %s" % (r["fault"], "ok" if fine else "BAD", r["text"].replace("\n", "; "), r["slot"], r["left"]), flush=True)
                print("  %d of %d injected errors: the game is told, the old save stays, nothing is left over" % (n, len(faults)), flush=True)
                bad += not ok or n != len(faults)
        print("PASS" if not bad else "FAILED: %d" % bad)
        return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
