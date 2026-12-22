import collections, os, statistics as st, subprocess, sys
S = {
 "kernel (odd, > 4 words)": "5:0:256:r,6:0:256:r,7:0:256:r,8:0:256:r,9:0:256:r,10:0:256:r,12:0:256:r,16:0:256:r,17:0:256:r,24:0:256:r,32:0:256:r,33:0:128:r,48:0:64:r,64:0:64:r,128:0:64:r",
 "small (1-4 words)": "1:0:256:r,2:0:256:r,3:0:256:r,4:0:256:r,4:0:33:r",
 "short exponents": "4:0:2:p,4:0:2:d,4:0:17:s,8:0:2:p,8:0:2:d,8:0:17:s,16:0:2:p,16:0:2:d,16:0:17:s,32:0:2:d,32:0:17:s,64:0:2:d,64:0:17:s,128:0:2:p,128:0:2:d,128:0:17:s",
 "powers of two and near (odd base)": "1:62:256:q,2:126:256:q,3:190:256:q,4:254:256:q,4:254:256:A,4:192:256:q,5:318:256:q,6:382:256:q,8:510:256:q,16:1022:256:q,32:2046:256:q,64:4094:256:q,128:8190:64:q",
 "even moduli": "4:127:33:r,4:8:256:r,8:8:256:r,8:256:256:r,16:8:2:d,16:8:256:r,16:512:2:d,16:512:256:r,32:1:2:d,32:1024:2:d,32:1024:256:r,64:2048:2:d,64:4032:256:r,128:1:2:d,128:4096:2:d,128:8128:2:d,128:8128:64:r",
}
run, rounds, procs, libs = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
name = lambda l: os.path.basename(l).split(".")[0]
names = list(dict.fromkeys(map(name, libs)))
rc = 0
for title, cases in S.items():
    d = collections.defaultdict(list)
    for p in range(procs):
        r = subprocess.run([run, rounds, str(p + 1), cases, *libs], capture_output=True, text=True)
        if r.returncode: print(r.stderr); rc = 1
        for l in r.stdout.splitlines():
            c, lib, med, lo = l.split(","); d[c, lib].append(float(med))
    print(f"\n{title}: time(main) / time(variant), > 1 is faster")
    print(f"{'case':14s}{'main ns':>11s}" + "".join(f"{n:>8s}" for n in names[1:]))
    g = collections.defaultdict(list)
    for c in cases.split(","):
        t = {n: st.mean(st.median(d[c, l]) for l in libs if name(l) == n) for n in names}
        for n in names[1:]: g[n].append(t["main"] / t[n])
        print(f"{c:14s}{t['main']:11.0f}" + "".join(f"{t['main'] / t[n]:8.3f}" for n in names[1:]))
    print(f"{'geomean':25s}" + "".join(f"{st.geometric_mean(g[n]):8.3f}" for n in names[1:]), flush=True)
sys.exit(rc)
