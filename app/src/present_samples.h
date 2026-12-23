#ifndef SC_PRESENT_SAMPLES_H
#define SC_PRESENT_SAMPLES_H

#include "common.h"

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "util/tick.h"

struct sc_present_samples;

// Independent host present-return observer. A new file and fixed-size buffer
// are prepared at startup; I/O is deferred until the UI has stopped.
struct sc_present_samples *
sc_present_samples_open(const char *filename);

bool
sc_present_samples_conflicts_with_file(struct sc_present_samples *samples,
                                       const char *filename);

// UI thread only, once per successfully submitted new video frame.
void
sc_present_samples_record(struct sc_present_samples *samples, uint32_t epoch);

// Flush after the UI has stopped. Returns false on I/O error or sample loss.
// A complete loss footer is still written on overflow when I/O succeeds.
bool
sc_present_samples_close(struct sc_present_samples *samples);

#ifdef SC_TEST
struct sc_present_samples *
sc_present_samples_open_test(const char *filename, size_t capacity);

void
sc_present_samples_record_at_test(struct sc_present_samples *samples,
                                  uint32_t epoch, sc_tick time);
#endif

#endif
