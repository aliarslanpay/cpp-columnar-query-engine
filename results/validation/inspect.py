import csv
import statistics as stats
import sys
from collections import defaultdict
from pathlib import Path

base = Path(__file__).parent

def load(file):
    groups = defaultdict(list)
    with (base / file).open(newline='') as stream:
        for r in csv.DictReader(stream):
            if not r['elapsed_ns'] or not r['checksum']:
                continue
            case = (r['experiment'], r['fixture'], int(r['rows']), int(r['capacity']),
                    int(r['index_candidates']), int(r['rows_matched']))
            key = (case, r['operation'], int(r['budget']))
            groups[key].append((int(r['elapsed_ns']) / int(r['repetitions']), r))
    return {key: (stats.median(x for x, _ in vals), min(x for x, _ in vals),
                  max(x for x, _ in vals), vals[0][1]) for key, vals in groups.items() if len(vals) == 7}

def fmt(value):
    return f'{value[0] / 1000:.3f}[{value[1] / 1000:.3f},{value[2] / 1000:.3f}]'

def fastest(data, case, budget):
    counts = {'full': int(case[2] // case[3]), 'zone_map': None, 'index': case[4]}
    allowed = []
    for (c, op, t), result in data.items():
        if c != case or op not in counts or t > budget:
            continue
        blocks = int(result[3]['blocks_scanned'])
        if t == 1 or t <= blocks:
            allowed.append((result[0], op, t))
    return min(allowed)

data = load(sys.argv[1])
new = load(sys.argv[2]) if len(sys.argv) > 2 else None
cases = sorted({case for case, _, _ in data})
for case in cases:
    exp, fixture, rows, cap, idx, matches = case
    keys = [(op, t) for c, op, t in data if c == case]
    if new:
        print(case)
        for op, t in sorted(keys):
            key = (case, op, t)
            if op != 'auto' or key not in new:
                continue
            old_v, new_v = data[key], new[key]
            old_plan = old_v[3]['selected_strategy'], int(old_v[3]['selected_threads'])
            new_plan = new_v[3]['selected_strategy'], int(new_v[3]['selected_threads'])
            best_old, best_new = fastest(data, case, t), fastest(new, case, t)
            selected = new[case, *new_plan]
            print(f'  b={t} {fmt(old_v)} -> {fmt(new_v)} ({new_v[0]/old_v[0]:.3f}x) '
                  f'{old_plan}->{new_plan}, selected forced {fmt(selected)}, '
                  f'best {best_old[0]/1000:.3f}/{best_new[0]/1000:.3f} ({best_new[1:]})')
        continue
    print(case, 'zone=', data[case, 'auto', 1][3]['zone_candidates'])
    for op in sorted({op for op, _ in keys}):
        values = [f'{t}: {fmt(data[case, op, t])}' +
                  (f' ({data[case,op,t][3]["selected_strategy"]},{data[case,op,t][3]["selected_threads"]})' if op == 'auto' else '')
                  for o, t in sorted(keys) if o == op]
        print('  ', op, ', '.join(values))
