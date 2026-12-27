#pragma once
#include <stdint.h>

// Primary-thread segments delimited by call sites in the pinned guest.
// The task join may also execute work or pump events. It is not all sleep.
enum SMPhase { SM_OTHER, SM_INPUT, SM_UPDATE, SM_RENDER, SM_JOIN, SM_POST,
               SM_DRAW, SM_FINISH, SM_PRESENT, SM_PHASE_COUNT };
extern int sm_diag;
extern _Thread_local uint64_t sm_cursor_ticks;
extern _Thread_local unsigned sm_cursor_sets;
extern _Thread_local unsigned sm_gate_retries;
extern _Thread_local double sm_gate_fps;
void sm_phase_change(enum SMPhase next);
void sm_phase_present(uint64_t now, uint64_t previous, uint64_t wait_ticks);
void sm_phase_resume(void);
