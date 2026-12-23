#ifndef SC_TELEMETRY_FRAME_H
#define SC_TELEMETRY_FRAME_H

#include "telemetry.h"

#include <libavutil/avutil.h>
#include <libavutil/frame.h>
#include <libavutil/mathematics.h>

static inline int64_t
sc_telemetry_frame_pts_us(const AVFrame *frame) {
    if (frame->pts == AV_NOPTS_VALUE) {
        return SC_TELEMETRY_NO_PTS;
    }
    if (frame->time_base.num > 0 && frame->time_base.den > 0) {
        return av_rescale_q(frame->pts, frame->time_base, AV_TIME_BASE_Q);
    }
    // Packet PTS from MediaCodec is in microseconds; scrcpy's video
    // regulator uses this value when FFmpeg leaves time_base unspecified.
    return frame->pts;
}

#endif
