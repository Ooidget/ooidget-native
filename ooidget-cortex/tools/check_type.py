# SPDX-License-Identifier: MIT
"""Check native optical-size axes against the shared look's type parameters."""
import argparse
import gzip
import json
from pathlib import Path

OPSZ = int.from_bytes(b'opsz', 'little')


def check(trace, tokens):
    em_by_thread = {}
    samples = []
    body = tokens['winui']['type']['body']['$value']
    expected = tokens['winui']['type']['opszPerPx']['$value']
    for event in trace['events']:
        thread = event.get('thread')
        if event['event'] == 'glyph-run':
            em_by_thread[thread] = event['emSize']
        if event['event'] == 'font-axis' and event['tag'] == OPSZ and em_by_thread.get(thread) == body:
            actual = event['value'] / body
            samples.append({'emSize': body, 'nativeOpticalSize': event['value'],
                            'nativeOpszPerPx': actual, 'lookOpszPerPx': expected,
                            'equal': actual == expected})
    if not samples:
        raise ValueError('No native body-font optical-axis observations')
    return samples


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('trace', type=Path)
    args = parser.parse_args()
    trace = json.loads(gzip.decompress(args.trace.read_bytes()))
    tokens = json.loads((Path(__file__).parents[2] / 'kit/winui.tokens.json').read_text())
    result = check(trace, tokens)
    print(json.dumps(result, indent=2))
    raise SystemExit(0 if all(r['equal'] for r in result) else 1)
