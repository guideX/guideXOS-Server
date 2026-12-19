#!/usr/bin/env python3
"""Conservative GCC VCG call-graph walk. Bounds are conditional on reviewed caps.

GCC's graph is not a linked-image proof. Assembly, indirect targets, exception
entry and the completeness of the compiler report require separate review.
"""
import argparse
import collections
import hashlib
import json
import pathlib
import re
import sys

TITLE = re.compile(r'title: "([^"]+)"')
FRAME = re.compile(r'\\n(\d+) bytes \(([^)]+)\)')
EDGE = re.compile(r'sourcename: "([^"]+)" targetname: "([^"]+)"')

def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def load_graph(directory):
    frames, edges = {}, collections.defaultdict(set)
    files = sorted(directory.rglob('*.ci'))
    if not files:
        raise ValueError('no GCC .ci reports')
    for path in files:
        for line in path.read_text(encoding='utf-8', errors='strict').splitlines():
            if line.startswith('node:'):
                title, frame = TITLE.search(line), FRAME.search(line)
                if title and frame:
                    value = (int(frame[1]), frame[2])
                    if title[1] in frames and frames[title[1]] != value:
                        raise ValueError('conflicting frame: ' + title[1])
                    frames[title[1]] = value
            elif line.startswith('edge:'):
                edge = EDGE.search(line)
                if not edge:
                    raise ValueError('unrecognized edge in ' + str(path))
                edges[edge[1]].add(edge[2])
    if not frames:
        raise ValueError('no stack frames parsed')
    return frames, edges, files

def resolve_name(name, frames):
    matches = [n for n in frames if n == name or n.endswith(':' + name)]
    if len(matches) != 1:
        raise ValueError('expected one definition for ' + name + ', got ' + str(matches))
    return matches[0]

def reachable(root, edges):
    seen, todo = set(), [root]
    while todo:
        node = todo.pop()
        if node in seen:
            continue
        seen.add(node)
        todo.extend(edges.get(node, ()))
    return seen

def components(vertices, edges):
    """Tarjan strongly connected components."""
    sys.setrecursionlimit(max(20000, 4 * len(vertices)))
    index, low, active, stack, result = {}, {}, set(), [], []
    def visit(v):
        index[v] = low[v] = len(index)
        active.add(v)
        stack.append(v)
        for w in sorted(edges.get(v, ())):
            if w not in vertices:
                continue
            if w not in index:
                visit(w)
                low[v] = min(low[v], low[w])
            elif w in active:
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            group = []
            while True:
                w = stack.pop()
                active.remove(w)
                group.append(w)
                if w == v:
                    break
            result.append(sorted(group))
    for v in sorted(vertices):
        if v not in index:
            visit(v)
    return result

def is_cyclic(group, edges):
    return len(group) > 1 or group[0] in edges.get(group[0], ())

def audit(root, frames, edges, caps, abi_per_frame=0):
    if abi_per_frame < 0:
        raise ValueError('negative ABI allowance')
    frames = {n: (size + abi_per_frame, kind) for n, (size, kind) in frames.items()}
    seen = reachable(root, edges)
    unknown = sorted(n for n in seen if n not in frames or frames[n][1] != 'static')
    groups = components(seen, edges)
    owner = {n: i for i, group in enumerate(groups) for n in group}
    issues, costs, cycles = [], {}, []
    if unknown:
        issues.append({'unknown_or_nonstatic_frames': unknown})
    for i, group in enumerate(groups):
        if not is_cyclic(group, edges):
            costs[i] = frames.get(group[0], (0, 'unknown'))[0]
            continue
        capped = {n: caps[n] for n in group if n in caps}
        # Removing capped vertices must break every cycle. Otherwise no finite
        # bound follows from the supplied per-active-frame caps.
        rest = set(group) - set(capped)
        if any(is_cyclic(g, edges) for g in components(rest, edges)):
            issues.append({'uncapped_cycle': group})
        else:
            # Between capped activations each uncapped vertex occurs at most
            # once. A chain has at most sum(caps)+1 such segments.
            if all(n in frames for n in group):
                costs[i] = (sum(frames[n][0] for n in rest) *
                            (sum(capped.values()) + 1) +
                            sum(frames[n][0] * c for n, c in capped.items()))
        cycles.append({'members': group, 'active_frame_caps': capped})
    memo = {}
    def longest(i):
        if i not in memo:
            children = {owner[w] for n in groups[i] for w in edges.get(n, ())
                        if w in owner and owner[w] != i}
            memo[i] = costs[i] + max((longest(j) for j in children), default=0)
        return memo[i]
    bound = None if issues else longest(owner[root])
    return {'root': root, 'reachable_nodes': len(seen), 'conditional_bytes': bound,
            'issues': issues, 'cycles': cycles}

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--reports', type=pathlib.Path, required=True)
    p.add_argument('--caps', type=pathlib.Path, required=True)
    p.add_argument('--source-root', type=pathlib.Path, default=pathlib.Path('.'))
    p.add_argument('--output', type=pathlib.Path)
    p.add_argument('--manifest', type=pathlib.Path, help='Verify collected source and report hashes')
    args = p.parse_args()
    if args.manifest:
        manifest = json.loads(args.manifest.read_text())
        for name, digest in manifest['source_dependencies_sha256'].items():
            if sha256(args.source_root / name) != digest:
                raise SystemExit('stale compiled dependency: ' + name)
        actual = {p.name: sha256(p) for p in args.reports.iterdir() if p.is_file()}
        if actual != manifest['reports_sha256']:
            raise SystemExit('report manifest mismatch')
    spec = json.loads(args.caps.read_text())
    for file, digest in spec['source_sha256'].items():
        if sha256(args.source_root / file) != digest:
            raise SystemExit('stale reviewed source: ' + file)
    frames, edges, files = load_graph(args.reports)
    caps = {}
    for name, cap in spec['active_frame_caps'].items():
        if not isinstance(cap, int) or cap <= 0:
            raise SystemExit('invalid cap: ' + name)
        caps[resolve_name(name, frames)] = cap
    abi = spec.get('abi_allowance_bytes_per_activation', 0)
    if not isinstance(abi, int) or abi < 0:
        raise SystemExit('invalid ABI allowance')
    results = [audit(resolve_name(n, frames), frames, edges, caps, abi) for n in spec['roots']]
    result = {'schema': 'guidexos.rexx.stack-audit.v1',
              'qualification': 'CONDITIONAL_GRAPH_ONLY',
              'abi_allowance_bytes_per_activation': abi,
              'report_sha256': {str(p.relative_to(args.reports)): sha256(p) for p in files},
              'reviewed_source_sha256': spec['source_sha256'],
              'results': results}
    data = json.dumps(result, indent=2, sort_keys=True) + '\n'
    if args.output:
        args.output.write_text(data)
    else:
        print(data, end='')
    return 2 if any(r['issues'] for r in results) else 0

if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ValueError, OSError, KeyError) as exc:
        sys.exit(str(exc))
