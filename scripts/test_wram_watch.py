"""Intervention-only generated public-domain LoROM fixtures; never edits user ROM/state."""
import argparse
import hashlib
import json
from pathlib import Path
from agent_client import AgentClient


def rom_image(code, table=b''):
    # libretro probes both 7FC0 and FFC0 before copying the image.
    # Supply 64KiB so its HiROM/BS-X header probe is inside the fixture.
    image = bytearray([0xea] * 65536)
    image[:len(code)] = code
    image[0x1000:0x1000+len(table)] = table
    image[0x7fc0:0x7fd5] = b'WRAM WATCH FIXTURE   '
    image[0x7fd5:0x7fdc] = bytes([0x20, 0, 6, 0, 1, 0, 0])
    image[0x7fdc:0x7fe0] = bytes([0xff, 0xff, 0, 0])
    for offset in (0x7ffa, 0x7ffc, 0x7ffe):
        image[offset:offset+2] = bytes([0, 0x80])
    return image


def store(value, address):
    return bytes([0xa9, value, 0x8f, address & 255, (address >> 8) & 255, address >> 16])


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--exe', type=Path, required=True)
    parser.add_argument('--out', type=Path, default=Path('build-windows/wram-watch-tests'))
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    evidence = []
    prefix = bytes([0x78, 0x18, 0xfb, 0xe2, 0x30])
    port = store(0xf2, 0x2181)+store(0x3f, 0x2182)+store(0, 0x2183)
    dma = store(0, 0x4300)+store(0x80, 0x4301)+store(0, 0x4302)+store(0x90, 0x4303)+store(0, 0x4304)+store(2, 0x4305)+store(0, 0x4306)
    reverse = store(0x80, 0x4300)+store(0x3f, 0x4301)+store(0xf2, 0x4302)+store(0x3f, 0x4303)+store(0x7e, 0x4304)+store(2, 0x4305)+store(0, 0x4306)
    hdma = store(0, 0x4300)+store(0x80, 0x4301)+store(0, 0x4302)+store(0x90, 0x4303)+store(0, 0x4304)
    reverse_hdma = store(0x80, 0x4300)+store(0x3f, 0x4301)+store(0xf1, 0x4302)+store(0x3f, 0x4303)+store(0x7e, 0x4304)
    # Enable HDMA during vblank, before next frame's S9xStartHDMA loads
    # the table. Mid-scanline enable uses the channel's stale current address.
    wait_vblank = bytes([0xad, 0x12, 0x42, 0x10, 0xfb])
    cases = [
        ('cpu', store(0x42, 0x7e3ff2), b'', 0x3ff2, 'cpu', 'direct', 0x7e3ff2, 0x42),
        ('mirror', store(0x43, 0x800100), b'', 0x100, 'cpu', 'direct', 0x800100, 0x43),
        ('word', bytes([0xc2, 0x20, 0xa9, 0x34, 0x12, 0x8f, 0xf2, 0x3f, 0x7e]), b'', 0x3ff3, 'cpu', 'direct', 0x7e3ff3, 0x12),
        ('word_first', bytes([0xc2, 0x20, 0xa9, 0x34, 0x12, 0x8f, 0xf2, 0x3f, 0x7e]), b'', 0x3ff2, 'cpu', 'direct', 0x7e3ff2, 0x34),
        ('word_reverse', bytes([0xc2, 0x20, 0xee, 0xf2, 0x03]), b'', 0x3f3, 'cpu', 'direct', 0x3f3, 0x55),
        ('word_cross', bytes([0xc2, 0x20, 0xa9, 0x34, 0x12, 0x8f, 0xff, 0x0f, 0x7e]), b'', 0x1000, 'cpu', 'direct', 0x7e1000, 0x12),
        ('zero', store(0x49, 0x7e0000), b'', 0, 'cpu', 'direct', 0x7e0000, 0x49),
        ('last', store(0x4a, 0x7fffff), b'', 0x1ffff, 'cpu', 'direct', 0x7fffff, 0x4a),
        ('same_value', store(0x55, 0x7e3ff2), b'', 0x3ff2, 'cpu', 'direct', 0x7e3ff2, 0x55),
        ('port_wrap', store(0xff, 0x2181)+store(0xff, 0x2182)+store(1, 0x2183)+store(0x48, 0x2180)+store(0x49, 0x2180), b'', 0, 'cpu', 'wram_port', 0x2180, 0x49),
        ('port', port+store(0x44, 0x802180), b'', 0x3ff2, 'cpu', 'wram_port', 0x802180, 0x44),
        ('dma', port+dma+store(1, 0x420b), bytes([0x45, 0x46]), 0x3ff2, 'dma', 'wram_port', 0x2180, 0x45),
        ('reverse_dma', reverse+store(1, 0x420b), b'', 0x3ff2, 'dma', 'direct', 0x7e3ff2, None),
        ('hdma', port+hdma+wait_vblank+store(1, 0x420c), bytes([1, 0x47, 0]), 0x3ff2, 'hdma', 'wram_port', 0x2180, 0x47),
        ('reverse_hdma', reverse_hdma+wait_vblank+store(1, 0x420c), b'', 0x3ff2, 'hdma', 'direct', 0x7e3ff2, None),
    ]
    with (args.out/'core.log').open('w') as log:
        cli = AgentClient(args.exe.resolve(), log)
        try:
            for name, code, table, offset, source, path, bus, value in cases:
                rom = args.out/(name+'.sfc')
                rom.write_bytes(rom_image(prefix+code+bytes([0x80, 0xfe]), table))
                cli.call('rom.load', path=str(rom.resolve()))
                end=offset if name != 'word_reverse' else offset
                start=offset-1 if name == 'word_reverse' else offset
                cli.call('debug.configure', watch=None, wram_watch={'start':start, 'end':end}, trace=True, trace_limit=16)
                if name == 'reverse_hdma':
                    # Explicit fixture intervention: HDMA line count and destination in WRAM.
                    cli.call('memory.write', space='wram', offset=0x3ff1, bytes=[1, 0, 0])
                bad = cli.request('debug.configure', wram_watch={'start':0x20000, 'end':0x20000})
                assert not bad['ok'], bad
                config = cli.call('debug.configure', trace=True)
                assert config['wram_watch'] == {'start':start, 'end':end}
                for invalid in ({'start':2,'end':1}, {'start':-1,'end':0}, {'start':0}, []):
                    assert not cli.request('debug.configure', wram_watch=invalid)['ok']
                assert cli.call('debug.configure')['wram_watch']==config['wram_watch']
                result = cli.call('debug.run', max_frames=3, max_instructions=1000000)
                assert result['stop_reason'] == 'write_watchpoint', (name, result)
                hit = result['hit']
                assert (hit['offset'], hit['source'], hit['path'], hit['bus_address']) == (offset, source, path, bus), (name, hit)
                if value is not None:
                    assert hit['new'] == value, (name, hit)
                assert (hit['instruction_pc'] is None) == (source == 'hdma'), (name, hit)
                if source != 'hdma':
                    assert hit['instruction_pc'] in [r['instruction']['address'] for r in result['trace']]
                if name == 'dma':
                    assert cli.call('memory.read', space='wram', offset=0x3ff3, length=1)['bytes'] == [0x46]
                if name == 'same_value':
                    assert hit['old']==hit['new']==0x55
                if name == 'word_first':
                    assert cli.call('memory.read', space='wram', offset=0x3ff2, length=2)['bytes']==[0x34,0x12]
                assert cli.call('debug.configure', wram_watch=None)['wram_watch'] is None
                evidence.append({'case':name, 'hit':hit})
            # Both watches: legacy format wins a shared CPU direct store.
            cli.call('rom.load', path=str((args.out/'cpu.sfc').resolve()))
            cli.call('debug.configure', watch={'start':0x7e3ff2,'end':0x7e3ff2}, wram_watch={'start':0x3ff2,'end':0x3ff2})
            legacy=cli.call('debug.run', max_frames=1, max_instructions=1000)
            assert legacy['hit']['address']==0x7e3ff2 and 'space' not in legacy['hit']
            cli.call('debug.configure', watch=None, wram_watch=None)
            cli.call('emulation.reset')
            disabled=cli.call('debug.run', max_frames=1, max_instructions=100)
            assert disabled['stop_reason']=='instruction_budget' and disabled['hit'] is None
            evidence.append({'case':'legacy_priority_and_disabled', 'passed':True})
        finally:
            cli.close()
    (args.out/'results.json').write_text(json.dumps({'passed':True, 'intervention':True, 'evidence':evidence}, indent=2))
    print('PASS', args.out/'results.json', hashlib.sha256(args.exe.read_bytes()).hexdigest())


if __name__ == '__main__':
    main()
