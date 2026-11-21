"""Debugger regression using user ROM and controlled WRAM instruction fixtures."""
import argparse
import json
from pathlib import Path
from agent_client import AgentClient


def main():
    parser=argparse.ArgumentParser()
    root=Path(__file__).resolve().parents[1]
    parser.add_argument('--rom',required=True,type=Path)
    parser.add_argument('--exe',type=Path,default=root/'build-windows/cli/Release/snes9x-cli.exe')
    parser.add_argument('--out',type=Path,default=root/'build-windows/debug-tests')
    args=parser.parse_args()
    out=args.out
    out.mkdir(exist_ok=True,parents=True)
    evidence=[]
    with (out/'core.log').open('w') as log:
        cli=AgentClient(args.exe.resolve(),log)
        def call(cmd,**kw):
            r=cli.call(cmd,**kw);evidence.append({'command':cmd,'result':r});return r
        try:
            call('rom.load',path=str(args.rom.resolve()))
            call('emulation.step',frames=180)
            call('state.save',path=str(out/'start.cbor'),overwrite=True)
            regs=call('debug.registers')
            address=call('address.resolve',address=regs['pc'])
            assert address['space']=='rom'
            rom=args.rom.read_bytes()
            ins=call('debug.disassemble',address=regs['pc'],count=1)['instructions'][0]
            assert ins['bytes']==list(rom[address['offset']:address['offset']+ins['length']])
            call('debug.configure',breakpoints=[regs['pc']],trace=True,trace_limit=8)
            hit=call('debug.run',max_frames=2,max_instructions=10000)
            assert hit['stop_reason']=='breakpoint' and hit['instructions_executed']==0
            again=call('debug.run',max_frames=1,max_instructions=5)
            assert again['instructions_executed']>0 and len(again['trace'])<=8
            call('debug.configure',breakpoints=[],watch={'start':0,'end':0xffffff},trace=True,trace_limit=16)
            hits=[]
            for _ in range(2):
                call('state.load',path=str(out/'start.cbor'))
                hit=call('debug.run',max_frames=5,max_instructions=100000)
                assert hit['stop_reason']=='write_watchpoint',hit
                w=hit['hit'];assert w['source']=='cpu'
                mapping=call('address.resolve',address=w['address'])
                assert mapping['space']=='wram'
                value=call('memory.read',space='wram',offset=mapping['offset'],length=1)['bytes'][0]
                assert value==w['new']
                assert len(hit['trace'])<=16
                hits.append(w)
            assert hits[0]==hits[1]
            call('debug.configure',breakpoints=[],watch=None,trace=True,trace_limit=3)
            hit=call('debug.run',max_frames=10,max_instructions=20)
            assert hit['stop_reason']=='instruction_budget' and hit['instructions_executed']<=20
            assert len(hit['trace'])==3
            call('debug.configure',condition={'address':0x7ff100,'value':123})
            call('memory.write',space='wram',offset=0x1f100,bytes=[123])
            condition=call('debug.run',max_frames=1,max_instructions=100)
            assert condition['stop_reason']=='memory_condition' and condition['instructions_executed']==0
            call('debug.configure',condition=None)
            # Real core memory mapping, no ROM modification: fixtures are physical WRAM.
            fixtures=[0xa9,0x34,0x12,0xa2,0x78,0x56,0xc2,0x30,0xa9,0xbc,0x9a,0xe2,0x30,0xa9,0x12,0xea]
            call('memory.write',space='wram',offset=0x1f000,bytes=fixtures)
            for m in [False,True]:
                for x in [False,True]:
                    rows=call('debug.disassemble',address=0x7ff000,count=1,m=m,x_flag=x,e=False)['instructions']
                    assert rows[0]['length']==(2 if m else 3)
                    rows=call('debug.disassemble',address=0x7ff003,count=1,m=m,x_flag=x,e=False)['instructions']
                    assert rows[0]['length']==(2 if x else 3)
            assert call('debug.disassemble',address=0x7ff000,count=1,m=False,x_flag=False,e=True)['instructions'][0]['length']==2
            rows=call('debug.disassemble',address=0x7ff006,count=4,m=True,x_flag=True,e=False)['instructions']
            assert [r['length'] for r in rows]==[2,3,2,2]
            call('state.load',path=str(out/'start.cbor'))
            call('debug.configure',breakpoints=[],watch=None,trace=False)
            hit=call('debug.run',max_frames=2,max_instructions=1000000)
            assert hit['stop_reason']=='frame_budget' and hit['frames_executed']==2
        finally:
            cli.close()
    (out/'results.json').write_text(json.dumps({'passed':True,'evidence':evidence},indent=2),encoding='utf-8')
    print('PASS:',out/'results.json')


if __name__=='__main__':main()
