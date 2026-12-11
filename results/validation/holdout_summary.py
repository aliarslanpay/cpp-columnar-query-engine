import csv
import importlib.util
import math
import statistics as stat
import sys
from collections import defaultdict
from pathlib import Path

base = Path(__file__).resolve().parent
for parent in base.parents:
    analyzer_path = parent / 'bench' / 'analyze.py'
    if analyzer_path.is_file():
        break
else:
    raise FileNotFoundError(f'Could not find bench/analyze.py above {base}')
spec = importlib.util.spec_from_file_location('analyze', analyzer_path)
a = importlib.util.module_from_spec(spec)
spec.loader.exec_module(a)


def collect(file):
    groups = defaultdict(list)
    for r in a.read_run(base / file):
        groups[a.comparison_key(r)].append(r)
    result = {}
    for key, group in groups.items():
        auto, = (r for r in group if r['strategy'] == 'auto')
        forced = {(r['strategy'], r['threads']): r for r in group if r['strategy'] != 'auto'}
        assert all(a.same_result(auto, r) for r in forced.values())
        eligible = {plan: r for plan, r in forced.items()
                    if plan[1] == '1' or int(plan[1]) <= int(r['blocks_scanned'])}
        oracle_plan, oracle = min(eligible.items(), key=lambda p: p[1]['median'])
        plan = (auto['auto_strategy'], auto['auto_threads'])
        chosen = forced[plan]
        result[key] = (auto, plan, chosen, oracle_plan, oracle, forced)
    return result


def stats(values):
    v = sorted(values)
    if not v:
        return 'no cases'
    return f'n={len(v)} min={v[0]:.3f} median={stat.median(v):.3f} p90={v[math.ceil(0.9*len(v))-1]:.3f} max={v[-1]:.3f}'


old = collect(sys.argv[1])
new = collect(sys.argv[2])
assert set(old) == set(new)
categories = defaultdict(list)
for k, (b, bp, bs, bo, bf, bforced) in old.items():
    n, np, ns, no, nf, nforced = new[k]
    assert a.same_result(b, n)
    item = (b, n, bp, np, bs, ns, bo, no, bf, nf, bforced, nforced)
    categories['all'].append(item)
    categories[b['predicate']].append(item)
    categories[b['predicate'] + ' budget=' + b['max_threads']].append(item)
    if b['predicate'] == 'equals':
        categories['device ' + b['query_id']].append(item)
        if int(b['rows_matched']) != 0:
            categories['present device'].append(item)


for category, pairs in categories.items():
    print(category)
    print('  new/old auto     ', stats([n['median']/b['median'] for b,n,*_ in pairs]))
    print('  before auto/best ', stats([b['median']/bf['median'] for b,n,bp,np,bs,ns,bo,no,bf,nf,*_ in pairs]))
    print('  after auto/best  ', stats([n['median']/nf['median'] for b,n,bp,np,bs,ns,bo,no,bf,nf,*_ in pairs]))
    print('  old/new misses  ',sum(p[2] != p[6] for p in pairs),sum(p[3] != p[7] for p in pairs),
          'plan changes', sum(p[2] != p[3] for p in pairs), 'flagged auto',
          sum(p[0]['flagged'] for p in pairs),sum(p[1]['flagged'] for p in pairs))
    print('  same forced new/old',stats([p[11][p[2]]['median']/p[4]['median'] for p in pairs]))
    print('  new/old unflagged',stats([p[1]['median']/p[0]['median'] for p in pairs
          if not p[0]['flagged'] and not p[1]['flagged']]))

print('Equality candidate counts, budget 1')
for b,n,bp,np,bs,ns,bo,no,bf,nf,bforced,nforced in categories['equals budget=1']:
    print(*(b[k] for k in ('distribution','ordering','query_id','rows_matched')), bforced['zone_map','1']['blocks_scanned'],
            bforced['index','1']['blocks_scanned'], f"{b['median']/1000:.3f}->{n['median']/1000:.3f}")

print('Largest updated holdout effects')
for b,n,bp,np,bs,ns,bo,no,bf,nf,bforced,nforced in sorted(categories['all'],
        key=lambda p:p[1]['median']/p[0]['median'],reverse=True)[:12]:
    print(*(b[k] for k in ('predicate','distribution','ordering','query_id','max_threads')),
          f"auto {b['median']/1000:.3f}->{n['median']/1000:.3f}x ({n['median']/b['median']:.3f})",
          f"same forced {nforced[bp]['median']/bs['median']:.3f}", bp, np,
          'ranges-overlap', b['high'] >= n['low'] and n['high'] >= b['low'],
          'flags', b['flagged'], n['flagged'])
