#ifndef SC_SESSION_IPC_H
#define SC_SESSION_IPC_H

#include "common.h"
#include <stdbool.h>
#include <SDL3/SDL_timer.h>

// Only used by the local session manager. Closing its dedicated stdin pipe
// requests normal SDL shutdown, including recorder finalization.
SDL_TimerID
sc_session_watch_parent(void);

// One-shot ready notification. path is owned by scrcpy(), not the sink.
// The file lives in a new private directory for this child generation.
void
sc_session_ready(const char **path, bool audio);

#endif
