#ifndef SC_PRESENTATION_H
#define SC_PRESENTATION_H

#include <stdbool.h>
#include <stdint.h>
#include <SDL3/SDL.h>
#include <libavutil/frame.h>

struct sc_presentation;

// All calls, including frame submission, belong to the SDL/UI thread.
// display_index: 0 = control window display, 1..N = SDL display order.
struct sc_presentation *
sc_presentation_open(int display_index, SDL_Window *control);

void sc_presentation_close(struct sc_presentation *p);
bool sc_presentation_is_closed(const struct sc_presentation *p);

// Consumes all presentation-window events, before the normal input manager.
// May also invalidate the presentation on global display/reset events.
bool sc_presentation_handle_event(struct sc_presentation *p,
                                  const SDL_Event *event);

void sc_presentation_submit(struct sc_presentation *p, const AVFrame *frame,
                            unsigned orientation, uint32_t epoch);

// Immediate black present; retain the editable preview for manual reconfirm.
void sc_presentation_blackout(struct sc_presentation *p);

// Geometry/source invalidation: black before dropping all previous geometry,
// source, masks and marks. Requires a valid new frame and manual confirmation.
void sc_presentation_invalidate(struct sc_presentation *p);

// Coordinates normalized in source crop, before client orientation.
void sc_presentation_click(struct sc_presentation *p, double x, double y);

#endif
