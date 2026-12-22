import collections, os, statistics as st, subprocess, sys
# Sweeps the stack offset for the squarings modulo a power of two.
run, libs = sys.argv[1], sys.argv[4:]
cases = "4:254:256:q,5:318:256:q,6:382:256:q,7:446:256:q,8:510:256:q,9:574:256:q,10:638:128:q,12:766:128:q,16:1022:128:q,17:1086:128:q,24:1534:64:q,32:2046:64:q"
name = lambda l: os.path.basename(l).split(".")[0]
names = list(dict.fromkeys(map(name, libs))); d = collections.defaultdict(list)
for pad in range(0, 16384, int(sys.argv[2])):
    r = subprocess.run([run, sys.argv[3], "1", cases, *libs], capture_output=True, text=True, env=dict(os.environ, STACKPAD=str(pad)))
    if r.returncode: sys.exit(r.stderr)
    for l in r.stdout.splitlines():
        c, lib, med, lo = l.split(","); d[c, name(lib)].append(float(med))
print("stack offset sweep: ns min / q1 / median / q3 / max")
for c in cases.split(","):
    for n in names:
        v = sorted(d[c, n]); q = st.quantiles(v, n=4)
        print(f"sweep {c:14s} {n:6s} {v[0]:9.0f} {q[0]:9.0f} {q[1]:9.0f} {q[2]:9.0f} {v[-1]:9.0f}  n={len(v)}")
