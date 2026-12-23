#include "session_ipc.h"
#include <stdio.h>
#include <SDL3/SDL_events.h>
#ifdef _WIN32
# include <windows.h>
#else
# include <poll.h>
# include <unistd.h>
#endif
#include "events.h"
#include "util/benchmark_file.h"
#include "util/log.h"

static uint32_t SDLCALL
sc_session_check_parent(void *userdata, SDL_TimerID id, uint32_t interval) {
    (void) userdata;
    (void) id;
#ifdef _WIN32
    // The manager owns the only write end. No shared console control events.
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    bool closed = !PeekNamedPipe(input, NULL, 0, NULL, NULL, NULL);
#else
    struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN };
    bool closed = poll(&pfd, 1, 0) > 0
               && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL));
#endif
    return closed && sc_push_event(SDL_EVENT_QUIT) ? 0 : interval;
}

SDL_TimerID
sc_session_watch_parent(void) {
    return SDL_AddTimer(100, sc_session_check_parent, NULL);
}

void
sc_session_ready(const char **path, bool audio) {
    FILE *file = sc_benchmark_file_open(*path);
    *path = NULL;
    if (!file) {
        LOGE("Could not create session ready marker");
        return;
    }
    const char *msg = audio ? "{\"version\":1,\"type\":\"first_audio\"}\n"
                            : "{\"version\":1,\"type\":\"first_frame\"}\n";
    bool written = fputs(msg, file) >= 0;
    if (fclose(file) || !written) {
        LOGE("Could not publish session ready marker");
    }
}
