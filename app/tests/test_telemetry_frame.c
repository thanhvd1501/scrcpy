#include "telemetry_frame.h"

#include <assert.h>

int
main(void) {
    AVFrame *frame = av_frame_alloc();
    assert(frame);

    // Unspecified decoder time base: the scrcpy packet PTS is already us.
    frame->pts = 123456;
    assert(sc_telemetry_frame_pts_us(frame) == 123456);

    // Never silently interpret decoder ticks as microseconds.
    frame->time_base = (AVRational) {1, 90000};
    frame->pts = 45000;
    assert(sc_telemetry_frame_pts_us(frame) == 500000);
    frame->pts = -90000;
    assert(sc_telemetry_frame_pts_us(frame) == -1000000);
    frame->pts = AV_NOPTS_VALUE;
    assert(sc_telemetry_frame_pts_us(frame) == SC_TELEMETRY_NO_PTS);

    av_frame_free(&frame);
    return 0;
}
