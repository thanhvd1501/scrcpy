"""Quick, actual X07 binary integration on synthetic files (never a device).

Generate compressed H.264/AAC, compare decoded frames and packet timestamps
against independent source FFmpeg/ffprobe outputs, and exercise failure safety.
"""
import argparse
import json
import os
import shutil
import subprocess
import tempfile
from decimal import Decimal
from pathlib import Path


def run(argv, *, expect_success=True, timeout=30):
    p = subprocess.run([str(a) for a in argv], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, timeout=timeout)
    if expect_success and p.returncode != 0:
        raise AssertionError(f"{Path(argv[0]).name}: exit {p.returncode}\n"
                             + p.stdout.decode(errors="replace")[-2000:]
                             + p.stderr.decode(errors="replace")[-3000:])
    if not expect_success and p.returncode == 0:
        raise AssertionError(f"{Path(argv[0]).name}: unexpectedly succeeded")
    return p


def generate(path, width=96, height=64, duration=36, audio=True, audio_offset=0.25):
    """Predictable two-second keyframes; non-real-time encoder and no B frames."""
    args = ["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
            f"testsrc2=size={width}x{height}:rate=6:duration={duration}"]
    if audio:
        # Offset source audio PTS by a deliberate +250 ms. AAC priming and
        # container rounding mean packet-accurate offset is read from source,
        # not inferred from this requested value.
        args += ["-itsoffset", str(audio_offset), "-f", "lavfi", "-i",
                 "aevalsrc=0.2*sin(2*PI*(220*t+3*t*t))*(0.3+0.7*abs(sin(2*PI*1.3*t))*abs(sin(2*PI*1.3*t)))"
                 f":s=48000:d={duration-0.4}", "-map", "0:v", "-map", "1:a",
                 "-c:a", "aac", "-b:a", "64k"]
    else:
        args += ["-an"]
    args += ["-c:v", "libx264", "-pix_fmt", "yuv420p", "-threads", "1", "-bf", "0",
             "-g", "12", "-keyint_min", "12", "-sc_threshold", "0", str(path)]
    run(args)


def inspect(path):
    payload = run(["ffprobe", "-v", "error", "-show_streams", "-show_packets",
                   "-show_data_hash", "sha256", "-show_entries",
                   "stream=index,codec_type,codec_name,width,height,start_time:packet=stream_index,pts_time,dts_time,duration_time,flags,data_hash:packet_side_data=side_data_type,skip_samples,discard_padding",
                   "-of", "json", path]).stdout
    parsed = json.loads(payload)
    result = {}
    for stream in parsed["streams"]:
        kind = stream["codec_type"]
        assert kind not in result
        packets = [p for p in parsed["packets"] if p["stream_index"] == stream["index"]]
        result[kind] = (stream, packets)
    return result


def audio_frames(path):
    data = run(["ffprobe","-v","error","-select_streams","a:0","-show_frames",
                "-show_entries","frame=pts_time,best_effort_timestamp_time,nb_samples",
                "-of","json",path]).stdout
    return json.loads(data)["frames"]


def check_trimmed_audio_priming(source, output):
    src=inspect(source)
    dst=inspect(output)
    sa, da = src["audio"][1], dst["audio"][1]
    i=start_match([p["data_hash"] for p in sa], [p["data_hash"] for p in da])
    assert i>0
    for first in (sa[i], da[0]):
        assert not any(int(s.get("skip_samples",0)) for s in first.get("side_data_list",[])), first
    # Frame-level evidence catches container CodecDelay/initial_padding that
    # a simple packet PTS/hash comparison would miss.
    src_frames=audio_frames(source)
    out_frames=audio_frames(output)
    matching=[frame for frame in src_frames if abs(pts(frame)-pts(sa[i])) <= Decimal(".00001")]
    assert len(matching)==1 and int(matching[0]["nb_samples"])==1024, matching
    first=out_frames[0]
    frame_error=abs(pts(first)-pts(da[0]))
    stream_error=abs(Decimal(dst["audio"][0]["start_time"])-pts(da[0]))
    assert frame_error <= Decimal(".0015") and stream_error <= Decimal(".0015"), (first,da[0],dst["audio"][0])
    assert int(first["nb_samples"]) == 1024, first
    return {"source_first_retained_audio_pts":str(pts(sa[i])),
            "output_first_audio_packet_pts":str(pts(da[0])),
            "output_first_audio_frame_pts":str(pts(first)),
            "output_audio_stream_start":dst["audio"][0]["start_time"],
            "output_first_audio_frame_samples":int(first["nb_samples"]),
            "frame_start_error_ms":float(frame_error*1000),
            "stream_start_error_ms":float(stream_error*1000)}


def frames(path):
    rows = run(["ffmpeg", "-nostdin", "-v", "error", "-i", path, "-map", "0:v:0",
                "-fps_mode", "passthrough", "-f", "framehash", "-"]).stdout.splitlines()
    return [r.split(b",")[-1].strip().decode() for r in rows if r and not r.startswith(b"#")]


def pts(p):
    return Decimal(p["pts_time"])


def start_match(haystack, needle):
    assert needle and len(haystack) >= len(needle)
    matches = [i for i in range(len(haystack)-len(needle)+1)
               if haystack[i:i+len(needle)] == needle]
    assert len(matches) == 1, f"Expected unique contiguous source match, got {matches}"
    return matches[0]


def probe(binary, source, destination, *options, fail=False):
    result = run([binary, *options, source, destination], expect_success=not fail)
    if fail:
        return result.returncode
    stats = json.loads(result.stdout)
    assert stats["version"] == 1
    for field in ("packets", "used_bytes", "peak_bytes", "limit_bytes",
                  "discarded_packets", "snapshot_start_us", "snapshot_end_us"):
        assert isinstance(stats[field], int) and stats[field] >= 0, (field, stats)
    assert 0 < stats["used_bytes"] <= stats["peak_bytes"] <= stats["limit_bytes"]
    assert stats["snapshot_end_us"] >= stats["snapshot_start_us"]
    return stats


def compare(source, output, stats, *, sec=30, latest_ms=None):
    src, dst = inspect(source), inspect(output)
    assert src.keys() == dst.keys(), (src.keys(), dst.keys())
    assert stats["packets"] == sum(len(pkts) for _,pkts in dst.values())
    sv, dv = src["video"][1], dst["video"][1]
    assert "K" in dv[0]["flags"], "first video packet not keyframe"
    # Independent verification: compare *decoded* complete output sequence to
    # a contiguous interval of actual source frames, not stats or PTS alone.
    src_frames, dst_frames = frames(source), frames(output)
    idx = start_match(src_frames, dst_frames)
    assert "K" in sv[idx]["flags"], "source interval not a keyframe"
    assert len(dst_frames) == len(dv)
    start = pts(sv[idx])
    assert abs(start * 1_000_000 - stats["snapshot_start_us"]) <= 1000, (start, stats)
    assert abs(pts(dv[0])) <= Decimal(".001")
    # MKV millisecond timestamps round relative to source. All packets are
    # checked against the same origin, never reset audio independently.
    tolerance = Decimal(".0015")
    video_err = max(abs(pts(out) - (pts(orig) - start))
                    for orig,out in zip(sv[idx:idx+len(dv)],dv))
    assert video_err <= tolerance, video_err
    assert (dst["video"][0]["width"],dst["video"][0]["height"]) == (
        src["video"][0]["width"],src["video"][0]["height"])
    end = max(pts(p)+Decimal(p.get("duration_time","0")) for _,pkts in dst.values() for p in pkts)
    assert end <= Decimal(sec)+Decimal(".003"), end
    audio_offset = None
    max_audio_error = None
    if "audio" in src:
        sa, da = src["audio"][1], dst["audio"][1]
        # Packet payload hashes (AAC untouched by remux) independently locate
        # the output in source even when audio and video offsets differ.
        ai = start_match([p["data_hash"] for p in sa], [p["data_hash"] for p in da])
        source_offset = pts(sa[ai])-start
        audio_offset = pts(da[0])-pts(dv[0])
        max_audio_error = max(abs(pts(out)-(pts(orig)-start))
                              for orig,out in zip(sa[ai:ai+len(da)],da))
        assert abs(audio_offset-source_offset) <= tolerance
        assert source_offset >= 0
        assert max_audio_error <= tolerance, max_audio_error
        assert src["audio"][0]["codec_name"] == dst["audio"][0]["codec_name"] == "aac"
        if latest_ms is not None:
            assert pts(sa[ai+len(da)-1]) <= Decimal(latest_ms)/1000+Decimal(".002")
    if latest_ms is not None:
        assert pts(sv[idx+len(dv)-1]) <= Decimal(latest_ms)/1000+Decimal(".002")
    return {"source_video_start_s": str(start), "video_frames":len(dst_frames),
            "duration_s":str(end), "video_max_timestamp_error_ms":float(video_err*1000),
            "audio_first_minus_video_ms": None if audio_offset is None else float(audio_offset*1000),
            "audio_max_timestamp_error_ms": None if max_audio_error is None else float(max_audio_error*1000),
            "stats":stats}


def exercise(binary):
    assert binary.is_file()
    assert shutil.which("ffmpeg") and shutil.which("ffprobe")
    with tempfile.TemporaryDirectory(prefix="scrcpy replay smoke ") as directory:
        root=Path(directory)
        source = root/"motion.mp4"
        generate(source)
        original = inspect(source)
        src_offset = pts(original["audio"][1][0])-pts(original["video"][1][0])
        assert Decimal(".2") < src_offset < Decimal(".3"), src_offset
        print(json.dumps({"source_frames":len(original["video"][1]),
                          "source_audio_offset_ms":float(src_offset*1000)}), flush=True)

        default = root/"default.mkv"
        stats=probe(binary,source,default)
        result=compare(source,default,stats)
        # 36s clip with keyframes 0,2,...,34s. Strict age can evict the
        # previous GOP; a valid complete suffix starts at 6 or 8 seconds.
        assert Decimal(result["source_video_start_s"]) in (Decimal(6),Decimal(8)), result
        assert stats["discarded_packets"] > 0
        print("default 30s",json.dumps(result),flush=True)

        early = root/"early.mkv"
        stats=probe(binary,source,early,"--at-ms","5000")
        result=compare(source,early,stats,latest_ms=5000)
        assert Decimal(result["source_video_start_s"]) == 0
        assert result["video_frames"] == 30
        assert Decimal(result["duration_s"]) <= Decimal("5.002")
        assert stats["snapshot_end_us"] <= 5000000
        assert abs(Decimal(str(result["audio_first_minus_video_ms"]))-src_offset*1000) <= Decimal("1.5")
        first_src=audio_frames(source)[0]
        first_dst=audio_frames(early)[0]
        decode_error=abs(pts(first_dst)-pts(first_src))
        assert decode_error <= Decimal(".0015"), (first_src,first_dst)
        assert first_dst["nb_samples"] == first_src["nb_samples"]
        result["first_decoded_audio_error_ms"]=float(decode_error*1000)
        print("early snapshot",json.dumps(result),flush=True)

        primed=root/"zero-offset-primed.mp4"
        generate(primed,duration=10,audio_offset=0)
        assert pts(inspect(primed)["audio"][1][0]) < 0
        primed_out=root/"trimmed-priming.mkv"
        stats=probe(binary,primed,primed_out,"--seconds","4")
        result=compare(primed,primed_out,stats,sec=4)
        result["priming"]=check_trimmed_audio_priming(primed,primed_out)
        print("trimmed AAC priming",json.dumps(result),flush=True)

        capped=root/"capped.mkv"
        budget=262144
        stats=probe(binary,source,capped,"--max-bytes",str(budget))
        result=compare(source,capped,stats)
        assert stats["limit_bytes"]==budget
        assert Decimal(result["source_video_start_s"]) > 8
        print("budget",json.dumps(result),flush=True)

        tiny=root/"too-small.mkv"
        tiny_rc=probe(binary,source,tiny,"--max-bytes","128",fail=True)
        assert not tiny.exists()
        existing=root/"existing.mkv"
        sentinel=b"keep-existing-output"
        existing.write_bytes(sentinel)
        overwrite_rc=probe(binary,source,existing,fail=True)
        assert existing.read_bytes()==sentinel
        print("failure safety",json.dumps({"tiny_budget_exit":tiny_rc,
              "tiny_output_absent":True,"overwrite_exit":overwrite_rc,
              "existing_output_unchanged":True}),flush=True)

        video=root/"landscape.mp4"
        rotated=root/"portrait.mp4"
        generate(video,duration=8,audio=False)
        generate(rotated,width=64,height=96,duration=8,audio=False)
        no_key=root/"no-keyframes.mkv"
        run(["ffmpeg","-nostdin","-v","error","-i",video,"-c","copy",
             "-bsf:v","noise=drop=key",no_key])
        no_key_packets=inspect(no_key)["video"][1]
        assert no_key_packets and all("K" not in p["flags"] for p in no_key_packets)
        invalid_out=root/"invalid-keyframe.mkv"
        no_key_rc=probe(binary,no_key,invalid_out,fail=True)
        assert not invalid_out.exists()
        print("no-keyframe refusal",json.dumps({"input_nonkey_packets":len(no_key_packets),
              "exit":no_key_rc,"output_absent":True}),flush=True)
        video_out=root/"video-only.mkv"
        stats=probe(binary,video,video_out)
        result=compare(video,video_out,stats)
        assert result["video_frames"]==48
        print("video-only",json.dumps(result),flush=True)

        epoch_out=root/"new-epoch.mkv"
        stats=probe(binary,video,epoch_out,"--next",rotated)
        result=compare(rotated,epoch_out,stats)
        assert result["video_frames"]==48 and stats["epochs"]==2
        assert next(iter(inspect(epoch_out).values()))[0]["height"]==96
        print("portrait epoch",json.dumps(result),flush=True)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary",type=Path)
    args=parser.parse_args()
    exercise(args.binary.resolve())


if __name__=="__main__":
    main()
