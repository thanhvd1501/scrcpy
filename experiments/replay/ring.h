#ifndef REPLAY_RING_H
#define REPLAY_RING_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <libavcodec/codec_par.h>
#include <libavcodec/packet.h>
#include <libavutil/rational.h>

/* Single producer/snapshot thread. Packets stay in input interleave order;
 * output must mux on its own stream time bases. Borrowed packets expire on
 * the next mutation. No packet data, references or side data escape the budget.
 * Supported: closed-GOP H.264 without B frames, and AAC or no audio.
 */
struct replay_ring;
enum replay_result {
    REPLAY_OK, REPLAY_DROPPED, REPLAY_RESET, REPLAY_ERROR,
};

struct replay_ring *replay_ring_create(int video_index, int audio_index,
                                     int64_t duration_us, size_t byte_cap);
void replay_ring_destroy(struct replay_ring *r);
/* Discontinuity with same config. Config changes must call configure(). */
void replay_ring_reset(struct replay_ring *r);
bool replay_ring_configure(struct replay_ring *r, const AVCodecParameters *video);
enum replay_result replay_ring_push(struct replay_ring *r, const AVPacket *packet, AVRational time_base);
size_t replay_ring_count(const struct replay_ring *r);
const AVPacket *replay_ring_packet(const struct replay_ring *r, size_t index, AVRational *tb);
bool replay_ring_ready(const struct replay_ring *r);
size_t replay_ring_bytes(const struct replay_ring *r);
size_t replay_ring_peak_bytes(const struct replay_ring *r);
uint64_t replay_ring_discarded(const struct replay_ring *r);
int64_t replay_ring_start_us(const struct replay_ring *r);
int64_t replay_ring_end_us(const struct replay_ring *r);
#endif
