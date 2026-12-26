"""P7: verify both directions between the first berths of different store groups."""
import argparse
from collections import Counter
import itertools
import json
import os
from pathlib import Path
import subprocess

from check_delivery import EDITIONS, check, network, receipt, shortest, snapshot


def sweep(program):
    results = {}
    baseline = {}
    for edition, (_, key) in EDITIONS.items():
        root = Path(os.environ["HT2_"+edition.upper()]).resolve()
        before = snapshot(root)
        docks, graph = network(root)
        groups = {}
        for depot in sorted(docks):
            groups.setdefault(depot[:2], depot)
        check(len(groups) == 14, "unexpected group count")
        outcomes = Counter()
        for a, b in itertools.permutations(groups.values(), 2):
            expected = shortest(docks, graph, start=a, target=b)
            p = subprocess.run([program, "--data", root, "--from", a, "--to", b],
                               capture_output=True, timeout=60)
            if expected is None:
                check(p.returncode == 1 and b"unreachable" in p.stderr, (a, b, "missing denial"))
                outcomes["unreachable"] += 1
                continue
            check(not p.returncode, (a, b, p.returncode, p.stderr, p.stdout[-180:]))
            row = json.loads(p.stdout)
            check(row["from"] == a and row["to"] == b and row["edition"] == key, "wrong input")
            receipt(row, expected, docks[b])
            values = [expected, row["tick"], row["paid_cents"]]
            check(baseline.setdefault(a+"-"+b, values) == values, "edition discrepancy")
            outcomes["paid"] += 1
        check(before == snapshot(root), "installation changed")
        results[edition] = dict(outcomes)
    print(json.dumps({"outcomes": results, "depots": list(groups.values()),
                      "min_mm": min(v[0] for v in baseline.values()),
                      "max_mm": max(v[0] for v in baseline.values()), "trips": baseline}, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    sweep(parser.parse_args().program.resolve())
