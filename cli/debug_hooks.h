// CLI-only instrumentation; Snes9x LICENSE.
#pragma once
#ifdef SNES9X_AGENT_DEBUG
bool AgentBeforeInstruction();
extern bool AgentInstructionActive;
extern unsigned AgentPPUBus;
struct AgentPPUBusScope {
    unsigned previous;
    explicit AgentPPUBusScope(unsigned address): previous(AgentPPUBus) { AgentPPUBus=address & 0xffffff; }
    ~AgentPPUBusScope() { AgentPPUBus=previous; }
};
void AgentBeforeWRAMWrite(const unsigned char* destination, unsigned value, unsigned bus, bool port=false);
void AgentBeforeWrite(unsigned address, unsigned value, unsigned size);
#endif
