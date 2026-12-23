"""Single-variable M1 video cases. B changes only the separately selected transport."""

from dataclasses import dataclass


@dataclass(frozen=True)
class VideoCase:
    codec: str = "h264"
    hwdec: str = "auto"
    fps: int = 60
    bitrate_mbps: int = 12

    def argv(self):
        return (f"--video-codec={self.codec}", "--max-size=1920",
                f"--max-fps={self.fps}", f"--video-bit-rate={self.bitrate_mbps}M",
                "--video-buffer=0", f"--hwdec={self.hwdec}")


CASES = {
    "A": VideoCase(),
    "B": VideoCase(),
    "C": VideoCase(hwdec="disabled"),
    "D-HEVC": VideoCase(codec="h265"),
    "D-AV1": VideoCase(codec="av1"),
    "E": VideoCase(fps=120),
}

# Named V01 configurations are not single-variable M1 cases. Only the
# explicitly selected short hardware compatibility test may launch them.
PROFILE_SMOKES = {
    "V01-interactive": VideoCase(),
    "V01-quality": VideoCase(codec="h265", bitrate_mbps=16),
    "V01-high-refresh": VideoCase(fps=120, bitrate_mbps=24),
}
CASES.update(PROFILE_SMOKES)


def observed_codec(decoder):
    # Derive this from actual FFmpeg decoder log, never from requested case.
    return {"h264": "H.264", "hevc": "H.265", "av1": "AV1",
            "libdav1d": "AV1", "libaom-av1": "AV1"}.get(decoder)
