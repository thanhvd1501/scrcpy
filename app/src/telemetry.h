#ifndef SC_TELEMETRY_H
#define SC_TELEMETRY_H

#include "common.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/tick.h"

#define SC_TELEMETRY_NO_PTS INT64_MIN

struct sc_telemetry;

enum sc_telemetry_event_type {
    SC_TELEMETRY_PACKET_RECV,
    SC_TELEMETRY_ENQUEUE,
    SC_TELEMETRY_DEQUEUE,
    SC_TELEMETRY_DECODE_OUT,
    SC_TELEMETRY_FRAME_DROP,
    SC_TELEMETRY_PRESENT,
    SC_TELEMETRY_SESSION,
    SC_TELEMETRY_CONFIG,
    SC_TELEMETRY_FRAME_ACCEPT,
};

// Create a new JSON Lines file exclusively; never truncate existing files.
// Returning NULL indicates an error, which has already been logged.
struct sc_telemetry *
sc_telemetry_open(const char *filename);

// Compare an existing file with the open trace by filesystem identity.
// Returns true also when identity cannot safely be determined. This guards
// against a recorder truncating its own concurrently open telemetry output,
// including alternative spellings and links. NULL arguments are distinct.
bool
sc_telemetry_conflicts_with_file(struct sc_telemetry *t, const char *filename);

// Stop producers before calling close. Drain the queue, join the writer and
// free resources even on a write/flush error; false means incomplete output.
// Passing NULL is safe.
bool
sc_telemetry_close(struct sc_telemetry *t);

// Best-effort measurement (a full queue or exhausted producer reservation
// budget drops the newest sample). No producer waits for the writer.
// NULL is a no-op and does not read the clock. PTS must be in microseconds.
// Config packets must have no PTS, regardless of the passed value.
void
sc_telemetry_record(struct sc_telemetry *t,
                    enum sc_telemetry_event_type type, uint32_t session,
                    uint32_t epoch, int64_t pts_us, size_t bytes, bool config);

// Record a timestamp taken at an earlier observation point.
void
sc_telemetry_record_at(struct sc_telemetry *t,
                       enum sc_telemetry_event_type type, uint32_t session,
                       uint32_t epoch, int64_t pts_us, size_t bytes, bool config,
                       sc_tick now);

#ifdef SC_TEST
// Test seam: open does not start the writer, for deterministic queue tests.
// Start it before closing. Only the writer invokes the sink; true means
// written and flushed.
typedef bool (*sc_telemetry_test_sink)(void *userdata, const char *data,
                                       size_t len);
typedef sc_tick (*sc_telemetry_test_clock)(void *userdata);
typedef void (*sc_telemetry_test_reserve_hook)(void *userdata, size_t ticket);

struct sc_telemetry *
sc_telemetry_open_test(size_t capacity, sc_telemetry_test_sink sink,
                       sc_telemetry_test_clock clock, void *userdata);

bool
sc_telemetry_start_test(struct sc_telemetry *t);

// Seed an empty ring before producers/writer start, to test counter rollover.
void
sc_telemetry_seed_ticket_test(struct sc_telemetry *t, size_t ticket);

// Install before producers start; simulate a producer preempted after reserve.
void
sc_telemetry_set_reserve_hook_test(struct sc_telemetry *t,
                                  sc_telemetry_test_reserve_hook hook);
#endif

#endif
