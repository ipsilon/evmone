import collections, os, statistics as st, subprocess, sys
run, libs = sys.argv[1], sys.argv[4:]
cases = "1:0:256:r,4:0:256:r,16:0:17:s,17:0:17:s,24:0:17:s,32:0:17:s,33:0:17:s,48:0:2:d"
name = lambda l: os.path.basename(l).split(".")[0]
names = list(dict.fromkeys(map(name, libs))); d = collections.defaultdict(list)
for pad in range(0, 16384, int(sys.argv[2])):
    r = subprocess.run([run, "7", "1", cases, *libs], capture_output=True, text=True, env=dict(os.environ, STACKPAD=str(pad)))
    if r.returncode: sys.exit(r.stderr)
    for l in r.stdout.splitlines():
        c, lib, med, lo = l.split(","); d[c, name(lib)].append(float(med))
print("stack offset sweep, 64 offsets x 2 code offsets: ns min / median / mean / max, share of samples > 1.1 min")
for c in cases.split(","):
    for n in names:
        v = d[c, n]; m = min(v)
        print(f"sweep {c:10s} {n:6s} {m:9.0f} {st.median(v):9.0f} {st.mean(v):9.0f} {max(v):9.0f} {sum(x > 1.1 * m for x in v) / len(v):6.2f}")
