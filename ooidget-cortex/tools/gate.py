# SPDX-License-Identifier: MIT
"""Complete-matrix fidelity target. Missing evidence is a failure, never a waiver."""
import argparse
import hashlib
import json
import math
from pathlib import Path

from matrix import cases
from measure import measure_case


def capture_problems(folder, name, coordinate, scale):
    case = folder / (name + '.case.json')
    origin = folder / (name + '.provenance.json')
    tree = folder / (name + '.ref.json')
    if not origin.is_file() or not tree.is_file():
        return ['missing native runtime tree/provenance']
    content = case.read_text(encoding='utf-8-sig')
    provenance = json.loads(origin.read_text())
    signature = hashlib.sha256((provenance.get('referenceExecutableSha256', '') +
                                provenance.get('nativeRuntimeSha256', '') + content).encode()).hexdigest().upper()
    failures = []
    if signature != provenance.get('signature') or provenance.get('visualStateVerified') is not True:
        failures.append('stale or unverified native capture')
    if json.loads(content).get('fidelityCoordinate') != coordinate:
        failures.append('case does not identify this matrix coordinate')
    if provenance.get('capture', {}).get('actualRasterizationScale') != scale:
        failures.append('actual native DPI differs from matrix coordinate')
    return failures


def numeric(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def checked_geometry(checks, limits):
    """Each required measurement must carry both values in physical pixels."""
    failures = []
    for name in limits['required']:
        check = checks.get(name, {})
        native, actual = check.get('native'), check.get('ooidget')
        if not isinstance(native, list) or not native or not isinstance(actual, list) or len(native) != len(actual):
            failures.append(f'geometry.{name}: missing paired measurements')
        elif not all(numeric(v) for v in native + actual):
            failures.append(f'geometry.{name}: invalid measurement')
        elif max(abs(a - b) for a, b in zip(native, actual)) > limits['maxAbsoluteError']:
            failures.append(f'geometry.{name}: exceeds threshold')
    return failures


def checked_evidence(evidence, limits):
    failures = checked_geometry(evidence.get('geometry', {}), limits['geometry'])
    colors = evidence.get('colors', [])
    if not colors:
        failures.append('colors: no resolved native/token comparisons')
    for check in colors:
        delta = check.get('deltaE76')
        if not numeric(delta) or delta >= limits['color']['maxDeltaE'] or check.get('rgbaEqual') is not True:
            failures.append('colors: unresolved or outside threshold')
    behavior = evidence.get('behavior', {})
    for name in ('keyboard', 'focus', 'motion', 'placement'):
        check = behavior.get(name, {})
        if check.get('status') != 'pass' or not check.get('test') or not check.get('nativeSource'):
            failures.append(f'behavior.{name}: missing conformance evidence')
    return failures


def evaluate(folder, rows, limits, profile="full"):
    expected = {r['id']: r for r in cases(profile)}
    indexed = {}
    for row in rows:
        key = row['id']
        if key not in expected or key in indexed:
            raise ValueError(f'Unknown or duplicated matrix coordinate: {key}')
        indexed[key] = row
    results = []
    for key in sorted(expected):
        row = indexed.get(key, {})
        failures = []
        name = row.get('case')
        if not name or Path(name).name != name:
            failures.append('missing local case mapping')
        else:
            case = folder / (name + '.case.json')
            if not case.is_file():
                failures.append('missing case input')
            else:
                failures.extend(capture_problems(folder, name, key, expected[key]['scale']))
                pixels = measure_case(folder, case, limits['pixels'], False)
                if pixels['status'] != 'pixel-pass':
                    failures.append('pixel thresholds failed or capture missing')
            failures.extend(checked_evidence(row.get('evidence', {}), limits))
        results.append({'id': key, 'status': 'failed' if failures else 'pass', 'failures': failures})
    return results


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('folder', type=Path)
    parser.add_argument("--profile", choices=("full", "round3"), default="full")
    args = parser.parse_args()
    limits = json.loads((Path(__file__).parents[1] / 'cortex-redmond/thresholds.json').read_text())
    matrix = args.folder / 'matrix.json'
    rows = json.loads(matrix.read_text()) if matrix.exists() else []
    results = evaluate(args.folder, rows, limits, args.profile)
    args.folder.mkdir(parents=True, exist_ok=True)
    (args.folder / 'fidelity-results.json').write_text(json.dumps(results, indent=2) + '\n')
    passed = sum(r['status'] == 'pass' for r in results)
    print(f'Complete fidelity: {passed}/{len(results)}; report: fidelity-results.json')
    return 0 if passed == len(results) else 1


if __name__ == '__main__':
    raise SystemExit(main())
