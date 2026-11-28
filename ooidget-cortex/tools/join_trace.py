# SPDX-License-Identifier: MIT
"""Retain bounded owned-reference Direct2D observations with their producer hashes."""
import argparse
from collections import Counter
import gzip
import hashlib
import json
from pathlib import Path


def validate_lifecycle(events):
    starts = [e for e in events if e['event'] == 'trace-start']
    stops = [e for e in events if e['event'] == 'trace-stop']
    if len(starts) != 1 or starts[0].get('hookStatus') != 0:
        raise ValueError('Trace hooks did not initialize successfully')
    if len(stops) != 1 or stops[0].get('truncated') is not False or events[-1] != stops[0]:
        raise ValueError('Trace is truncated or did not terminate cleanly')


def validate(events):
    validate_lifecycle(events)
    if any(e['event'] == 'hook-error' for e in events):
        raise ValueError('A requested trace hook could not be installed')
    observed = Counter(e['event'] for e in events)
    if not all(observed[name] for name in ('fill-geometry', 'glyph-run', 'arc')):
        raise ValueError('Trace did not observe the required drawing families')
    return dict(sorted(observed.items()))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verified_producer(log, producer):
    sidecar = Path(str(log) + ".producer.json")
    if not sidecar.is_file():
        raise ValueError("Missing trace-start producer fingerprints")
    declared = json.loads(sidecar.read_text())["files"]
    actual = {name: digest(producer / name) for name in
              ("WinuiRef.dll", "Microsoft.ui.xaml.dll", "ooidget_winui_trace.dll")}
    if actual != declared:
        raise ValueError("Trace producer changed since the owned capture")
    return actual


def join(log, producer, definition):
    events = [json.loads(line) for line in log.read_text().splitlines() if line.strip()]
    counts = validate(events)
    return {
        'format': 'org.ooidget.cortex.native-drawcalls/0.1',
        'status': 'observed-not-certified',
        'sourceSha256': definition['provenance']['sha256'],
        'producer': verified_producer(log, producer), 'producerVerifiedAtStart': True,
        'logSha256': digest(log), 'eventCounts': counts, 'events': events,
        'limitations': [
            'Selected Direct2D COM methods only; overloads and other drawing APIs may be unobserved.',
            'D3D commands, GPU pixels and proprietary glyph outlines are not exported.',
            'Case markers delimit requests; asynchronous threads can cross marker boundaries.',
            'Observed atlas coordinates require Composition transforms before surface reconstruction.',
            'Tracer neutrality must be checked against an untraced run of the same executable.'
        ]}


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('log', type=Path)
    parser.add_argument('producer', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    spec_path = Path(__file__).parents[1] / 'cortex-redmond/native-definition.json.gz'
    definition = json.loads(gzip.decompress(spec_path.read_bytes()))
    result = join(args.log, args.producer, definition)
    args.output.write_bytes(gzip.compress((json.dumps(result, indent=2) + '\n').encode(), mtime=0))
