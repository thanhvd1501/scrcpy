/* Offline, synthetic packet input A/B only. Not a scrcpy latency test. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "ring.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>

#define MAX_SAMPLES 16384u
#define LIMIT_BYTES (64u * 1024u * 1024u)

static uint64_t clock_ns(void) {
#ifdef _WIN32
    static LARGE_INTEGER frequency;
    LARGE_INTEGER now;
    if (!frequency.QuadPart && !QueryPerformanceFrequency(&frequency)) abort();
    if (!QueryPerformanceCounter(&now)) abort();
    return (uint64_t) ((long double) now.QuadPart * 1000000000.0L / frequency.QuadPart);
#else
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) abort();
    return (uint64_t) now.tv_sec * UINT64_C(1000000000) + (uint64_t) now.tv_nsec;
#endif
}

static int compare_u64(const void *a, const void *b) {
    uint64_t aa = *(const uint64_t *) a, bb = *(const uint64_t *) b;
    return aa < bb ? -1 : aa > bb;
}

static uint64_t peak_working_set(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pc = {0};
    pc.cb = sizeof(pc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pc, sizeof(pc))) return (uint64_t) pc.PeakWorkingSetSize;
#endif
    return 0; /* not measured on this platform */
}

int main(int argc, char **argv) {
    if (argc != 3 || (strcmp(argv[1], "demux") && strcmp(argv[1], "ring"))) {
        fprintf(stderr, "Usage: replay_bench demux|ring LOCAL_SYNTHETIC_INPUT\n");
        return 2;
    }
    bool enabled = !strcmp(argv[1], "ring");
    AVFormatContext *fmt = NULL;
    AVPacket *packet = NULL;
    AVDictionary *options = NULL;
    struct replay_ring *ring = NULL;
    int result = 1;
    int status = 0;
    if (av_dict_set(&options, "protocol_whitelist", "file", 0) < 0
            || avformat_open_input(&fmt, argv[2], NULL, &options) < 0
            || avformat_find_stream_info(fmt, NULL) < 0) {
        fputs("Could not open local fixture\n", stderr);
        goto cleanup;
    }
    int video = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    int audio = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, video, NULL, 0);
    if (audio < 0) audio = -1;
    if (video < 0 || fmt->streams[video]->codecpar->codec_id != AV_CODEC_ID_H264
            || (audio >= 0 && fmt->streams[audio]->codecpar->codec_id != AV_CODEC_ID_AAC)) {
        fputs("Expected closed-GOP H264 and optional AAC synthetic input\n", stderr);
        goto cleanup;
    }
    packet = av_packet_alloc();
    if (!packet) goto cleanup;
    if (enabled) {
        ring = replay_ring_create(video, audio, INT64_C(30000000), LIMIT_BYTES);
        if (!ring || !replay_ring_configure(ring, fmt->streams[video]->codecpar)) {
            fputs("Could not configure packet ring\n", stderr);
            goto cleanup;
        }
    }
    /* Static sample buffer is identical in A/B and capped independently of media length. */
    static uint64_t samples[MAX_SAMPLES];
    size_t count = 0;
    uint64_t payload_bytes = 0, work_total = 0;
    unsigned dropped = 0, resets = 0, errors = 0;
    uint64_t started = clock_ns();
    while ((status = av_read_frame(fmt, packet)) >= 0) {
        if (packet->stream_index == video || packet->stream_index == audio) {
            if (count >= MAX_SAMPLES || packet->size < 0) {
                fputs("Benchmark sample bound reached or invalid packet\n", stderr);
                goto cleanup;
            }
            payload_bytes += (uint64_t) packet->size;
            uint64_t before = clock_ns();
            if (enabled) {
                enum replay_result pushed = replay_ring_push(ring, packet, fmt->streams[packet->stream_index]->time_base);
                dropped += pushed == REPLAY_DROPPED;
                resets += pushed == REPLAY_RESET;
                errors += pushed == REPLAY_ERROR;
            }
            uint64_t after = clock_ns();
            samples[count++] = after - before;
            work_total += after - before;
        }
        av_packet_unref(packet);
    }
    uint64_t capture_ns = clock_ns() - started;
    if (status != AVERROR_EOF || !count || errors || resets || (enabled && !replay_ring_ready(ring))) {
        fprintf(stderr, "Incomplete benchmark: packets=%zu resets=%u errors=%u\n", count, resets, errors);
        goto cleanup;
    }
    qsort(samples, count, sizeof(samples[0]), compare_u64);
    uint64_t p95 = samples[(count * 95 + 99) / 100 - 1];
    printf("{\"mode\":\"%s\",\"input_packets\":%zu,\"payload_bytes\":%" PRIu64
           ",\"capture_ns\":%" PRIu64 ",\"timed_work_ns\":%" PRIu64 ",\"timed_p95_ns\":%" PRIu64
           ",\"peak_working_set_bytes\":%" PRIu64 ",\"ring_peak_accounted_bytes\":%zu,\"ring_end_accounted_bytes\":%zu"
           ",\"ring_retained_packets\":%zu,\"ring_discarded_packets\":%" PRIu64 ",\"dropped\":%u}\n",
           argv[1], count, payload_bytes, capture_ns, work_total, p95, peak_working_set(),
           enabled ? replay_ring_peak_bytes(ring) : 0,
           enabled ? replay_ring_bytes(ring) : 0,
           enabled ? replay_ring_count(ring) : 0,
           enabled ? replay_ring_discarded(ring) : 0, dropped);
    result = 0;
cleanup:
    replay_ring_destroy(ring);
    av_packet_free(&packet);
    avformat_close_input(&fmt);
    av_dict_free(&options);
    return result;
}
