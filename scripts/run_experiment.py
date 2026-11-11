"""Replay bounded input definitions and preserve local reproducibility evidence."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path
from agent_client import AgentClient
from memory_search import compare


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def replay(cli, sequence):
    if len(sequence) > 10000:
        raise ValueError('Too many input segments')
    for segment in sequence:
        frames = segment['frames']
        if type(frames) is not int or not 0 <= frames <= 36000:
            raise ValueError('Invalid segment frame count')
        # Each segment specifies both ports; omitted ports mean released.
        cli.call('input.set', port=1, buttons=segment.get('buttons', []))
        cli.call('input.set', port=2, buttons=segment.get('buttons2', []))
        cli.call('emulation.step', frames=frames)
    cli.call('input.set', port=1, buttons=[])
    cli.call('input.set', port=2, buttons=[])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[1]
    p.add_argument('--exe', type=Path, default=root / 'build-windows/cli/Release/snes9x-cli.exe')
    p.add_argument('--rom', required=True, type=Path)
    p.add_argument('--definition', required=True, type=Path)
    p.add_argument('--output', required=True, type=Path)
    args = p.parse_args()
    definition = json.loads(args.definition.read_text(encoding='utf-8'))
    sequences = definition['branches']
    if not sequences or len(sequences) > 16:
        raise ValueError('Specify 1..16 branches')
    # Preflight limits before creating a running instance.
    for sequence in [definition.get('setup', [])] + list(sequences.values()):
        if len(sequence) > 10000 or sum(s['frames'] for s in sequence) > 36000:
            raise ValueError('Sequence exceeds 36000-frame budget')
    args.output.mkdir(parents=True, exist_ok=True)
    out = args.output.resolve()
    def git(*cmd):
        return subprocess.check_output(['git','-C',str(root),*cmd], text=True).strip()
    manifest = {'format':'snes9x-agent-experiment-1', 'rom_sha256':sha(args.rom),
        'executable_sha256':sha(args.exe), 'core_commit':git('rev-parse','HEAD'),
        'working_tree_status':git('status','--short'), 'definition':definition,
        'definition_sha256':sha(args.definition), 'branches':{}, 'files':{}, 'passed':False}
    try:
        with (out/'core.log').open('w',encoding='utf-8') as log:
            cli = AgentClient(args.exe.resolve(), log)
            try:
                manifest['capabilities'] = cli.call('capabilities')
                for key,value in definition.get('config',{}).items():
                    cli.call('config.set',key=key,value=value)
                manifest['config'] = cli.call('config.get')
                cli.call('rom.load',path=str(args.rom.resolve()))
                replay(cli,definition.get('setup',[]))
                state = out/'start.cbor'
                cli.call('state.save',path=str(state),overwrite=True)
                manifest['start_state_sha256']=sha(state)
                cli.call('memory.export',space='wram',path=str(out/'start.wram'),overwrite=True)
                for index,(name,sequence) in enumerate(sequences.items()):
                    runs=[]
                    for repeat in range(2):
                        cli.call('state.load',path=str(state))
                        replay(cli,sequence)
                        prefix=f'branch-{index}-{repeat}'
                        image=cli.call('video.capture',path=str(out/(prefix+'.png')),overwrite=True)
                        cli.call('video.capture',path=str(out/(prefix+'.rgb')),format='rgb',overwrite=True)
                        ram=cli.call('memory.export',space='wram',path=str(out/(prefix+'.wram')),overwrite=True)
                        runs.append({'pixel_sha256':image['pixel_sha256'],'wram_sha256':ram['sha256'],
                                     'status':cli.call('status'),'stop_reason':'sequence_complete'})
                        diff=compare((out/'start.wram').read_bytes(),(out/(prefix+'.wram')).read_bytes())
                        (out/(prefix+'.diff.json')).write_text(json.dumps({'matches':diff},indent=2))
                    equal = (out/f'branch-{index}-0.rgb').read_bytes()==(out/f'branch-{index}-1.rgb').read_bytes() and (out/f'branch-{index}-0.wram').read_bytes()==(out/f'branch-{index}-1.wram').read_bytes()
                    manifest['branches'][name]={'sequence':sequence,'runs':runs,'equal':equal}
                manifest['passed']=all(b['equal'] for b in manifest['branches'].values())
            finally:
                cli.close()
    except Exception as exc:
        manifest['error']=repr(exc)
        raise
    finally:
        manifest['files']={f.name:sha(f) for f in out.iterdir() if f.is_file() and f.name!='manifest.json'}
        (out/'manifest.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding='utf-8')
    if not manifest['passed']:
        raise RuntimeError('Replay mismatch; inspect saved evidence')
    print(f'PASS: {out / "manifest.json"}')


if __name__ == '__main__':
    main()
