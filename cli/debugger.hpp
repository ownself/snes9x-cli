// CLI debugger; Snes9x LICENSE. Included in the frontend translation unit.
#pragma once
#include "cpuexec.h"
#include "opcode_names.hpp"
#include <deque>
#include <set>
struct AgentDebugState {
    bool running=false, trace=false, skip_once=false;
    uint64_t remaining=0, executed=0;
    uint32_t current_pc=0, skip_pc=0, watch_start=0, watch_end=0;
    bool watch=false, condition=false, wram_watch=false;
    uint32_t wram_start=0, wram_end=0;
    uint32_t condition_address=0;
    uint8_t condition_value=0;
    size_t trace_limit=256;
    uint32_t trace_start=0,trace_end=0xffffff;
    std::string reason;
    json hit=nullptr;
    std::set<uint32_t> breakpoints;
    std::deque<json> records;
};
static AgentDebugState debugger;
bool AgentInstructionActive=false;
unsigned AgentPPUBus=0xffffffff;
void AgentBeforeWRAMWrite(const unsigned char* destination,unsigned value,unsigned bus,bool port) {
    if(!debugger.running || !debugger.wram_watch || !debugger.reason.empty())return;
    auto p=reinterpret_cast<uintptr_t>(destination), base=reinterpret_cast<uintptr_t>(Memory.RAM);
    if(p<base || p-base>=sizeof(Memory.RAM))return;
    auto offset=p-base;
    if(offset<debugger.wram_start || offset>debugger.wram_end)return;
    const char* source=CPU.InHDMA ? "hdma" : (CPU.InDMA ? "dma" : "cpu");
    bool attributed=AgentInstructionActive && !CPU.InHDMA;
    json actual_bus=bus<=0xffffff ? json(bus&0xffffff) : json(nullptr);
    if(port && CPU.InDMAorHDMA)actual_bus=0x2180;
    debugger.reason="write_watchpoint";
    debugger.hit={{"space","wram"},{"offset",offset},{"old",*destination},{"new",value&255},
        {"source",source},{"path",port?"wram_port":"direct"},{"bus_address",actual_bus},
        {"instruction_pc",attributed?json(debugger.current_pc):json(nullptr)},
        {"context_pc",Registers.PBPC&0xffffff},{"pc_kind",attributed?"instruction":"event_context"},
        {"channel",CPU.InDMAorHDMA?json(CPU.CurrentDMAorHDMAChannel):json(nullptr)},
        {"timing","captured_before_write_stopped_at_next_debug_check"}};
    if(port)debugger.hit["port_address"]=0x2180;
}
static uint8_t* safe_pointer(uint32_t address,bool write=false) {
    address&=0xffffff;auto* base=(write?Memory.WriteMap:Memory.Map)[address>>MEMMAP_SHIFT];
    if(reinterpret_cast<uintptr_t>(base)>=CMemory::MAP_LAST) {
        auto p=reinterpret_cast<uintptr_t>(base)+(address&0xffff);
        auto within=[&](const uint8_t* b,size_t n){auto v=reinterpret_cast<uintptr_t>(b);return p>=v && p-v<n;};
        if(within(Memory.RAM,sizeof(Memory.RAM)) || within(Memory.VRAM,sizeof(Memory.VRAM)) || within(Memory.SRAM,0x20000) || (!write && within(Memory.ROM,Memory.CalculatedSize)))return reinterpret_cast<uint8_t*>(p);
    }
    auto kind=reinterpret_cast<uintptr_t>(base);
    if(Memory.SRAMMask && kind==CMemory::MAP_LOROM_SRAM)return Memory.SRAM+((((address&0xff0000)>>1)|(address&0x7fff))&Memory.SRAMMask);
    if(Memory.SRAMMask && kind==CMemory::MAP_HIROM_SRAM)return Memory.SRAM+(((address&0x7fff)-0x6000+((address&0x1f0000)>>3))&Memory.SRAMMask);
    return nullptr;
}
static uint8_t peek(uint32_t address) {
    auto* p=safe_pointer(address);if(!p)throw Error("UNOBSERVABLE_ADDRESS","Address is not safe RAM/ROM; hardware reads not supported");return *p;
}
static json registers_json() {
    S9xPackStatus();return {{"pc",Registers.PBPC&0xffffff},{"a",Registers.A.W},{"x",Registers.X.W},{"y",Registers.Y.W},{"s",Registers.S.W},{"d",Registers.D.W},{"db",Registers.DB},{"p",Registers.PL},{"e",bool(CheckEmulation())},{"m",bool(CheckMemory())},{"x_flag",bool(CheckIndex())}};
}
static json decode(uint32_t address,bool m,bool x,bool e) {
    uint8_t op=peek(address);auto* lengths=(m||e)?((x||e)?S9xOpLengthsM1X1:S9xOpLengthsM1X0):((x||e)?S9xOpLengthsM0X1:S9xOpLengthsM0X0);
    unsigned n=lengths[op];std::vector<uint8_t> bytes;for(unsigned i=0;i<n;i++)bytes.push_back(peek((address&0xff0000)|((address+i)&0xffff)));
    uint32_t operand=0;for(unsigned i=1;i<n;i++)operand|=uint32_t(bytes[i])<<((i-1)*8);
    return {{"address",address},{"mnemonic",S9xMnemonics[op]},{"bytes",bytes},{"length",n},{"operand_raw",operand},{"m",m||e},{"x_flag",x||e},{"e",e}};
}
bool AgentBeforeInstruction() {
    if(!debugger.running)return false;
    if(!debugger.reason.empty())return true;
    if(debugger.condition) {
        auto* p=safe_pointer(debugger.condition_address);
        if(p && *p==debugger.condition_value){debugger.reason="memory_condition";debugger.hit={{"address",debugger.condition_address},{"value",*p}};return true;}
    }
    if(!debugger.remaining){debugger.reason="instruction_budget";return true;}
    auto pc=Registers.PBPC&0xffffff;
    bool skip=debugger.skip_once && debugger.skip_pc==pc;debugger.skip_once=false;
    if(!skip && debugger.breakpoints.count(pc)){debugger.reason="breakpoint";debugger.hit={{"pc",pc}};debugger.skip_pc=pc;debugger.skip_once=true;return true;}
    debugger.current_pc=pc;
    if(!CPU.WaitingForInterrupt) {
        if(debugger.trace && pc>=debugger.trace_start && pc<=debugger.trace_end) {
            json record={{"registers",registers_json()}};
            try{record["instruction"]=decode(pc,CheckMemory(),CheckIndex(),CheckEmulation());}catch(const Error&){record["instruction"]={{"address",pc},{"unobservable",true}};}
            if(debugger.records.size()==debugger.trace_limit)debugger.records.pop_front();
            debugger.records.push_back(record);
        }
        ++debugger.executed;
    }
    --debugger.remaining;return false;
}
void AgentBeforeWrite(unsigned address,unsigned value,unsigned size) {
    if(!debugger.running || !debugger.watch || CPU.InDMAorHDMA || !debugger.reason.empty())return;
    for(unsigned i=0;i<size;i++){
        auto a=(address+i)&0xffffff;
        if(a<debugger.watch_start || a>debugger.watch_end)continue;
        auto* p=safe_pointer(a,true);if(!p)continue;
        debugger.reason="write_watchpoint";debugger.hit={{"address",a},{"old",*p},{"new",(value>>(8*i))&255},{"instruction_pc",debugger.current_pc},{"source","cpu"},{"timing","captured_before_write_stopped_after_instruction"}};return;
    }
}
static void clear_debug_runtime() {AgentInstructionActive=false;AgentPPUBus=0xffffffff;debugger.running=false;debugger.reason.clear();debugger.hit=nullptr;debugger.records.clear();debugger.skip_once=false;}
static json debug_command(const std::string& cmd,const json& q) {
    require_rom();
    if(cmd=="debug.registers")return registers_json();
    if(cmd=="debug.configure") {
        auto candidate=debugger;
        if(q.contains("breakpoints")){candidate.breakpoints.clear();for(auto& a:q.at("breakpoints")){json v={{"address",a}};candidate.breakpoints.insert(uint32_t(bounded(v,"address",0xffffff)));}if(candidate.breakpoints.size()>256)throw Error("OUT_OF_RANGE","Too many breakpoints");}
        if(q.contains("watch")) {
            auto w=q.at("watch");candidate.watch=!w.is_null();
            if(candidate.watch){candidate.watch_start=uint32_t(bounded(w,"start",0xffffff));candidate.watch_end=uint32_t(bounded(w,"end",0xffffff));if(candidate.watch_start>candidate.watch_end)throw Error("OUT_OF_RANGE","Invalid watch range");}
        }
        if(q.contains("wram_watch")) {
            const auto& w=q.at("wram_watch");candidate.wram_watch=!w.is_null();
            if(candidate.wram_watch){
                if(!w.is_object() || !w.contains("start") || !w.contains("end"))throw Error("INVALID_ARGUMENT","wram_watch requires start and end");
                candidate.wram_start=uint32_t(bounded(w,"start",0x1ffff));
                candidate.wram_end=uint32_t(bounded(w,"end",0x1ffff));
                if(candidate.wram_start>candidate.wram_end)throw Error("OUT_OF_RANGE","Invalid WRAM watch range");
            }
        }
        if(q.contains("condition")) {
            const auto& c=q.at("condition");candidate.condition=!c.is_null();
            if(candidate.condition){candidate.condition_address=uint32_t(bounded(c,"address",0xffffff));candidate.condition_value=uint8_t(bounded(c,"value",255));if(!safe_pointer(candidate.condition_address))throw Error("UNOBSERVABLE_ADDRESS","Condition requires safe physical mapping");}
        }
        candidate.trace=q.value("trace",candidate.trace);candidate.trace_limit=size_t(bounded(q,"trace_limit",10000,candidate.trace_limit));if(!candidate.trace_limit)throw Error("OUT_OF_RANGE","trace_limit must be positive");
        candidate.trace_start=uint32_t(bounded(q,"trace_start",0xffffff,candidate.trace_start));candidate.trace_end=uint32_t(bounded(q,"trace_end",0xffffff,candidate.trace_end));if(candidate.trace_start>candidate.trace_end)throw Error("OUT_OF_RANGE","Invalid trace range");
        debugger=candidate;return {{"breakpoints",debugger.breakpoints},{"watch",debugger.watch},{"wram_watch",debugger.wram_watch?json{{"start",debugger.wram_start},{"end",debugger.wram_end}}:json(nullptr)},{"wram_watch_coverage","CPU direct/mirrors, WRAM port, DMA/HDMA; first hit only, next debug check stop"},{"trace_limit",debugger.trace_limit},{"watch_coverage","CPU S9xSetByte and direct-memory S9xSetWord; excludes DMA/HDMA, PPU ports and special-chip/SRAM word paths"}};
    }
    if(cmd=="debug.disassemble") {
        auto address=uint32_t(bounded(q,"address",0xffffff,Registers.PBPC&0xffffff));auto count=bounded(q,"count",256,1);
        bool m=q.value("m",bool(CheckMemory())),x=q.value("x_flag",bool(CheckIndex())),e=q.value("e",bool(CheckEmulation()));
        json rows=json::array();for(uint64_t i=0;i<count;i++){
            auto row=decode(address,m,x,e);auto bytes=row["bytes"].get<std::vector<uint8_t>>();rows.push_back(row);address=(address&0xff0000)|((address+bytes.size())&0xffff);
            if(bytes[0]==0xc2 && !e){if(bytes[1]&32)m=false;if(bytes[1]&16)x=false;}
            if(bytes[0]==0xe2){if(bytes[1]&32)m=true;if(bytes[1]&16)x=true;}
            // PLP/RTI/XCE change width state dynamically; stop rather than guess.
            if(bytes[0]==0x28 || bytes[0]==0x40 || bytes[0]==0xfb)break;
        }return {{"instructions",rows},{"state_policy","explicit/current initial M/X/E; propagate REP/SEP; stop at PLP/RTI/XCE"}};
    }
    if(cmd=="address.resolve") {
        auto a=uint32_t(bounded(q,"address",0xffffff));auto* ptr=safe_pointer(a);
        if(!ptr)throw Error("UNOBSERVABLE_ADDRESS","No safe memory mapping");
        auto p=reinterpret_cast<uintptr_t>(ptr),r=reinterpret_cast<uintptr_t>(Memory.ROM),w=reinterpret_cast<uintptr_t>(Memory.RAM);
        if(p>=r && p-r<Memory.CalculatedSize)return {{"space","rom"},{"offset",p-r},{"address",a},{"file_offset_note","Headerless unpatched ROM only; offset is core ROM buffer"}};
        if(p>=w && p-w<sizeof(Memory.RAM))return {{"space","wram"},{"offset",p-w},{"address",a}};
        return {{"space","sram"},{"offset",p-reinterpret_cast<uintptr_t>(Memory.SRAM)},{"address",a}};
    }
    if(cmd=="memory.write") {
        auto space=q.at("space").get<std::string>();if(space!="wram" && space!="sram")throw Error("INVALID_ARGUMENT","Writes limited to physical wram/sram");
        auto n=space=="wram"?size_t(131072):retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);auto offset=bounded(q,"offset",n);
        std::vector<uint8_t> bytes;for(auto& item:q.at("bytes")){json v={{"byte",item}};bytes.push_back(uint8_t(bounded(v,"byte",255)));}
        if(bytes.size()>65536 || bytes.size()>n-offset)throw Error("OUT_OF_RANGE","Write exceeds range/limit");
        auto* p=space=="wram"?Memory.RAM:Memory.SRAM;std::vector<uint8_t> old(p+offset,p+offset+bytes.size());std::copy(bytes.begin(),bytes.end(),p+offset);
        return {{"space",space},{"offset",offset},{"before",old},{"after",bytes},{"intervention",true}};
    }
    if(cmd=="debug.run") {
        auto maxframes=bounded(q,"max_frames",36000,60),budget=bounded(q,"max_instructions",10000000,1000000);
        if(!maxframes || !budget)throw Error("OUT_OF_RANGE","Budgets must be positive");
        debugger.reason.clear();debugger.hit=nullptr;debugger.records.clear();debugger.remaining=budget;debugger.executed=0;debugger.running=true;
        uint64_t completed=0;
        while(completed<maxframes && debugger.reason.empty()) {
            retro_run();if(CPU.Flags&SCAN_KEYS_FLAG){++frame;++completed;}
            if(Settings.StopEmulation){debugger.reason="core_halted";break;}
        }
        debugger.running=false;if(debugger.reason.empty())debugger.reason="frame_budget";
        return {{"stop_reason",debugger.reason},{"hit",debugger.hit},{"frames_executed",completed},{"instructions_executed",debugger.executed},{"budget_ticks_used",budget-debugger.remaining},{"registers",registers_json()},{"frame",frame},{"trace",debugger.records}};
    }
    throw Error("UNKNOWN_COMMAND","Unknown debug command");
}
