"""Pure physical-memory snapshot comparison; no bus reads or game data bundled."""
import argparse
import json
from pathlib import Path


def compare(before, after, *, width=1, endian='little', relation='changed',
            value=None, delta=None, candidates=None, stride=1, signed=False):
    if width not in (1, 2, 3, 4) or endian not in ('little', 'big'):
        raise ValueError('width must be 1..4 bytes and endian little/big')
    if len(before) != len(after) or stride < 1:
        raise ValueError('Snapshots must have equal size and stride must be positive')
    relations = {'changed', 'unchanged', 'increased', 'decreased', 'equal', 'delta'}
    if relation not in relations:
        raise ValueError('Unknown relation')
    if relation == 'equal' and value is None or relation == 'delta' and delta is None:
        raise ValueError('equal requires value; delta requires delta')
    offsets = range(0, len(before) - width + 1, stride) if candidates is None else candidates
    result = []
    for offset in offsets:
        if not isinstance(offset, int) or isinstance(offset, bool) or not 0 <= offset <= len(before)-width:
            raise ValueError('Candidate offset out of range')
        a = int.from_bytes(before[offset:offset+width], endian, signed=signed)
        b = int.from_bytes(after[offset:offset+width], endian, signed=signed)
        match = {'changed': a != b, 'unchanged': a == b, 'increased': b > a,
                 'decreased': b < a, 'equal': b == value, 'delta': b-a == delta}[relation]
        if match:
            result.append({'offset': offset, 'before': a, 'after': b, 'delta': b-a})
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('before', type=Path)
    p.add_argument('after', type=Path)
    p.add_argument('--width', type=int, default=1)
    p.add_argument('--endian', choices=['little', 'big'], default='little')
    p.add_argument('--relation', choices=['changed','unchanged','increased','decreased','equal','delta'], default='changed')
    p.add_argument('--value', type=int)
    p.add_argument('--delta', type=int)
    p.add_argument('--signed', action='store_true')
    p.add_argument('--stride', type=int, default=1)
    p.add_argument('--candidates', type=Path, help='Previous result JSON for iterative narrowing')
    p.add_argument('--output', required=True, type=Path)
    args = p.parse_args()
    candidates = None
    if args.candidates:
        candidates = [row['offset'] for row in json.loads(args.candidates.read_text())['matches']]
    matches = compare(args.before.read_bytes(), args.after.read_bytes(), width=args.width,
                      endian=args.endian, relation=args.relation, value=args.value,
                      delta=args.delta, candidates=candidates, stride=args.stride, signed=args.signed)
    args.output.write_text(json.dumps({'width':args.width,'endian':args.endian,'signed':args.signed,
        'relation':args.relation,'count':len(matches),'matches':matches}, indent=2), encoding='utf-8')
    print(f'{len(matches)} candidates -> {args.output}')


if __name__ == '__main__':
    main()
