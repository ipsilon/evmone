# usage: run.sh <c++> [flags]: ratio base/new per case, the best of repeated runs, > 1 is faster
cd "$(dirname "$0")"; cxx=$1; shift; o=${OUT:-.}/$(basename $cxx); mkdir -p $o
set -e; for v in base new; do $cxx -std=c++20 -O3 -DNDEBUG -w -I$v "$@" -o $o/$v b.cpp & done; wait; test -x $o/base -a -x $o/new; set +e
for i in $(seq 25); do for v in base new; do $PIN $o/$v | sed "s/^/$v /"; done; done | python3 -I -c "
import sys,collections
d=collections.defaultdict(list); o=[]
for l in sys.stdin:
    v,c,t=l.split(); d[v,c].append(float(t)); o.append(c) if c not in o else 0
for c in o:
    b,n=sorted(d['base',c]),sorted(d['new',c]); print(f'{c:10s} base {b[0]:7.2f} ns  min {b[0]/n[0]:.3f}  median {b[12]/n[12]:.3f}')"
