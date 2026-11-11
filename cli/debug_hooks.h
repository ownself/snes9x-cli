// CLI-only instrumentation; Snes9x LICENSE.
#pragma once
#ifdef SNES9X_AGENT_DEBUG
bool AgentBeforeInstruction();
void AgentBeforeWrite(unsigned address, unsigned value, unsigned size);
#endif
