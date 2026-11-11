"""Reproduce the first menu-navigation finding using a local user ROM."""
import argparse
import json
import hashlib
import subprocess
from pathlib import Path
from agent_client import AgentClient


def main():
    p=argparse.ArgumentParser();p.add_argument('--rom',required=True,type=Path)
    root=Path(__file__).resolve().parents[1]
    p.add_argument('--output',type=Path,default=root/'build-windows/menu-validation')
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True);out=a.output.resolve()
    exe=root/'build-windows/cli/Release/snes9x-cli.exe'
    sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
    manifest={'rom_sha256':sha(a.rom),'exe_sha256':sha(exe),'passed':False,'experiments':[],'commands':[]}
    with (out/'core.log').open('w') as log:
        c=AgentClient(exe,log)
        def call(cmd,**kw):
            result=c.call(cmd,**kw);manifest['commands'].append({'command':cmd,'arguments':kw,'result':result});return result
        def step(n):call('emulation.step',frames=n)
        def press(b,wait=60):
            call('input.set',buttons=[b]);step(2);call('input.set',buttons=[]);step(wait)
        def fields():return call('memory.read',space='wram',offset=0x1b28,length=2)['bytes']
        def selected():
            x=fields();return sum(x)
        try:
            manifest['core_commit']=subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True).strip()
            manifest['working_tree']=subprocess.check_output(['git','-C',str(root),'status','--short'],text=True)
            call('rom.load',path=str(a.rom.resolve()));step(1800);press('START',120);step(3600)
            for _ in range(4):press('START',120)
            for _ in range(4):press('A',90)
            for _ in range(20):press('A',60)
            for _ in range(10):press('START',180)
            for _ in range(8):press('A',60)
            press('Y',30);press('A',30)
            assert fields()==[0,0],fields()
            call('video.capture',path=str(out/'menu.png'),overwrite=True)
            call('state.save',path=str(out/'start.cbor'),overwrite=True)
            call('memory.export',space='wram',path=str(out/'start.wram'),overwrite=True)
            manifest['config']=call('config.get');manifest['start_state_sha256']=sha(out/'start.cbor')
            for repeat in range(2):
                call('state.load',path=str(out/'start.cbor'));rows=[fields()]
                for _ in range(13):press('DOWN',10);rows.append(fields())
                call('video.capture',path=str(out/f'bottom-{repeat}.png'),overwrite=True)
                for _ in range(13):press('UP',10);rows.append(fields())
                assert [sum(v) for v in rows]==list(range(11))+[10]*3+list(range(9,-1,-1))+[0]*3
                manifest['experiments'].append({'type':'discrete-boundaries','repeat':repeat,'fields':rows})
                call('state.load',path=str(out/'start.cbor'));call('input.set',buttons=['DOWN']);changes=[];last=0
                for f in range(1,61):
                    step(1);v=selected()
                    if v!=last:changes.append([f,v]);last=v
                call('input.set',buttons=[])
                assert changes==[[1,1],[19,2],[22,3],[25,4],[28,5],[31,6],[34,7],[38,8],[42,9],[45,10]],changes
                manifest['experiments'].append({'type':'held-down','repeat':repeat,'changes':changes})
                call('state.load',path=str(out/'start.cbor'));step(60);assert selected()==0
                manifest['experiments'].append({'type':'no-input-control','repeat':repeat,'selected':selected()})
            # Interventions validate the field interpretation at interior and lower bound.
            for start in [0,1,2,3,7]:
                call('state.load',path=str(out/'start.cbor'))
                call('memory.write',space='wram',offset=0x1b28,bytes=[start,3])
                press('DOWN',10);observed=fields();assert observed==[min(start+1,7),3],observed
                manifest['experiments'].append({'type':'intervention','initial':[start,3],'down':observed})
            for button in ['DOWN','UP']:
                call('state.load',path=str(out/'start.cbor'))
                if button=='UP':press('DOWN',10)
                call('debug.configure',watch={'start':0x1b29,'end':0x1b29},trace=True,trace_limit=40)
                call('input.set',buttons=[button]);hit=call('debug.run',max_frames=5,max_instructions=200000)
                assert hit['stop_reason']=='write_watchpoint',hit['stop_reason']
                call('input.set',buttons=[])
                manifest['experiments'].append({'type':'write-trace','button':button,'hit':hit})
                mapping=call('address.resolve',address=hit['hit']['instruction_pc'])
                manifest['experiments'].append({'type':'rom-mapping','button':button,'mapping':mapping})
            call('debug.configure',watch=None,trace=False)
            call('state.load',path=str(out/'start.cbor'))
            manifest['passed']=True
        finally:
            c.close();manifest['files']={p.name:sha(p) for p in out.iterdir() if p.is_file() and p.name!='manifest.json'}
            (out/'manifest.json').write_text(json.dumps(manifest,indent=2,ensure_ascii=False),encoding='utf-8')
    print('PASS:',out/'manifest.json')


if __name__=='__main__':main()
