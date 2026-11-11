"""Integration tests; requires a user-provided ROM, never writes beside it."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import time
from agent_client import AgentClient


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--rom', required=True, type=Path)
    parser.add_argument('--exe', type=Path, default=Path(__file__).resolve().parents[1] / 'build-windows/cli/Release/snes9x-cli.exe')
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1] / 'build-windows/integration')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    work = args.output.resolve() / '中文 空格'
    work.mkdir(exist_ok=True)
    rom = work / '游戏 ROM.sfc'
    shutil.copyfile(args.rom, rom)
    evidence = []
    with (args.output / 'core.log').open('w', encoding='utf-8') as log:
        cli = AgentClient(args.exe.resolve(), log)
        def ok(command, **kw):
            r = cli.call(command, **kw)
            evidence.append(dict(command=command, result=r))
            return r
        def bad(command, **kw):
            r = cli.request(command, **kw)
            assert not r['ok'], r
            evidence.append(dict(command=command, error=r['error']))
        try:
            bad('emulation.step', frames=1)
            bad('rom.load', path=str(work / 'missing.sfc'))
            bad('unknown')
            ok('config.set', key='snes9x_region', value='auto')
            bad('config.set', key='snes9x_region', value='invalid')
            ok('rom.load', path=str(rom))
            bad('config.set', key='snes9x_region', value='pal')
            assert ok('emulation.step', frames=180)['frame'] == 180
            before = ok('status')
            time.sleep(0.3)
            assert ok('status') == before
            bad('emulation.step', frames=-1)
            bad('memory.read', space='wram', offset=131071, length=2)
            bad('input.set', buttons=['LEFT', 'RIGHT'])
            ok('input.set', buttons=['START'])
            assert ok('status')['buttons'][0] != 0
            ok('input.set', buttons=[])
            assert ok('status')['buttons'] == [0, 0]
            state = work / '起点 state.cbor'
            ok('state.save', path=str(state), overwrite=True)
            first = ok('video.capture', path=str(work / 'first.png'), overwrite=True)
            assert (work / 'first.png').read_bytes().startswith(b'\x89PNG\r\n\x1a\n')
            ok('memory.export', space='wram', path=str(work / 'before.bin'), overwrite=True)
            ok('input.set', buttons=['START'])
            ok('emulation.step', frames=60)
            ok('state.load', path=str(state))
            restored = ok('video.capture', path=str(work / 'restored.png'), overwrite=True)
            assert restored['pixel_sha256'] == first['pixel_sha256']
            assert ok('status')['buttons'] == [0, 0]
            ok('memory.export', space='wram', path=str(work / 'after.bin'), overwrite=True)
            assert (work / 'before.bin').read_bytes() == (work / 'after.bin').read_bytes()
            ok('sram.save', path=str(work / 'save.srm'), overwrite=True)
            ok('sram.load', path=str(work / 'save.srm'))
            bad('state.load', path=str(work / 'first.png'))
            bad('video.capture', path=str(work / 'first.png'))
            # Replay both input and no-input branches twice from an identical state.
            for name, buttons in [('input', ['START']), ('control', [])]:
                signatures = []
                for run in range(2):
                    ok('state.load', path=str(state))
                    ok('input.set', buttons=buttons)
                    ok('emulation.step', frames=90)
                    image = ok('video.capture', path=str(work / f'{name}-{run}.png'), overwrite=True)
                    ram = ok('memory.export', space='wram', path=str(work / f'{name}-{run}.bin'), overwrite=True)
                    signatures.append((image['pixel_sha256'], ram['sha256']))
                assert signatures[0] == signatures[1], (name, signatures)
                evidence.append(dict(experiment=name, repeats=signatures))
            assert not list(work.glob('*.srm')) == []
            assert not rom.with_suffix('.srm').exists(), 'Unexpected automatic SRAM beside ROM'
            ok('emulation.reset')
            assert ok('status')['frame'] == 0
        finally:
            cli.close()
    (args.output / 'results.json').write_text(json.dumps({'passed': True, 'rom_sha256': hashlib.sha256(args.rom.read_bytes()).hexdigest(), 'evidence': evidence}, indent=2, ensure_ascii=False), encoding='utf-8')
    print(f'PASS: {args.output / "results.json"}')


if __name__ == '__main__':
    main()
