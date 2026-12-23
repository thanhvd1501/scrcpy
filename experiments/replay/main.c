/* X07 local-file-only prototype. No dependency on the scrcpy session path. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L

#include "ring.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
# include <io.h>
# include <share.h>
# include <windows.h>
# define file_stat struct _stat64
# define file_fstat _fstat64
# define file_stat_path _stat64
# define file_tell _ftelli64
# define file_seek _fseeki64
# define file_fd _fileno
# define file_close _close
#else
# include <unistd.h>
# define file_stat struct stat
# define file_fstat fstat
# define file_stat_path stat
# define file_tell ftello
# define file_seek fseeko
# define file_fd fileno
# define file_close close
#endif

#include <libavcodec/version.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/mem.h>
#include <libavutil/time.h>

#define DEFAULT_BYTES (64u * 1024u * 1024u)
#define MAX_BYTES (256u * 1024u * 1024u)
#define INPUT_LIMIT INT64_C(1073741824)
#define IO_BUFFER 32768

struct source {
    FILE *file;
    AVIOContext *io;
    AVFormatContext *format;
    int video;
    int audio;
    int64_t first_audio_dts;
};

struct arguments {
    const char *input, *output, *next;
    int64_t duration_us, at_us;
    size_t bytes;
};

static bool report_error(const char *what, int code) {
    if (code < 0) {
        char error[AV_ERROR_MAX_STRING_SIZE];
        av_strerror(code, error, sizeof(error));
        fprintf(stderr, "%s: %s\n", what, error);
    } else {
        fprintf(stderr, "%s\n", what);
    }
    return false;
}

static bool path_is_local(const char *path) {
    if (!path || !path[0] || path[0] == '-') return false;
    if ((path[0] == '/' || path[0] == '\\')
            && (path[1] == '/' || path[1] == '\\')) return false;
    const char *colon = strchr(path, ':');
#ifdef _WIN32
    if (colon && (colon != path + 1 || !((path[0] >= 'a' && path[0] <= 'z')
                || (path[0] >= 'A' && path[0] <= 'Z'))
                || (colon[1] != '/' && colon[1] != '\\')
                || strchr(colon + 1, ':'))) return false;
    // Resolve relative paths too; refuse remote/mapped drives and all
    // reparse ancestors before traversing a link or junction.
    DWORD size = GetFullPathNameA(path, 0, NULL, NULL);
    if (!size || size > 32767) return false;
    char *full = malloc(size);
    if (!full) return false;
    DWORD length = GetFullPathNameA(path, size, full, NULL);
    bool ok = length >= 3 && length < size && full[1] == ':' && full[2] == '\\';
    if (ok) {
        char drive[4] = {full[0], ':', '\\', 0};
        UINT type = GetDriveTypeA(drive);
        ok = type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK;
    }
    if (ok) for (char *p = full + 3; ; ++p) {
        if (*p == '\\' || !*p) {
            char saved = *p;
            *p = 0;
            DWORD attrs = GetFileAttributesA(full);
            DWORD error = GetLastError();
            *p = saved;
            // A non-existent last component is valid for an exclusive output.
            if (attrs == INVALID_FILE_ATTRIBUTES) {
                ok = !saved && error == ERROR_FILE_NOT_FOUND;
                break;
            }
            if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) { ok = false; break; }
            if (!saved) break;
        }
    }
    free(full);
    if (!ok) return false;
#else
    if (colon) return false; // not a URL, including file: and concat:
#endif
    return true;
}

static bool extension_is(const char *path, const char *ext) {
    const char *p = strrchr(path, '.');
    if (!p) return false;
    while (*p && *ext) {
        char ch = *p++;
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ch != *ext++) return false;
    }
    return !*p && !*ext;
}

static bool regular_file(const file_stat *st) {
#ifdef _WIN32
    return (st->st_mode & _S_IFMT) == _S_IFREG;
#else
    return S_ISREG(st->st_mode);
#endif
}

static FILE *input_open(const char *path) {
    file_stat st;
    if (file_stat_path(path, &st) || !regular_file(&st) || st.st_size <= 0
            || st.st_size > INPUT_LIMIT) return NULL;
#ifdef _WIN32
    DWORD attrs = GetFileAttributesA(path);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return NULL;
    int fd = _sopen(path, _O_RDONLY | _O_BINARY | _O_NOINHERIT, _SH_DENYWR);
#else
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
#endif
    if (fd < 0) return NULL;
    if (file_fstat(fd, &st) || !regular_file(&st) || st.st_size <= 0 || st.st_size > INPUT_LIMIT) {
        file_close(fd);
        return NULL;
    }
#ifdef _WIN32
    if (GetFileType((HANDLE)_get_osfhandle(fd)) != FILE_TYPE_DISK) {
        file_close(fd);
        return NULL;
    }
    FILE *f = _fdopen(fd, "rb");
#else
    FILE *f = fdopen(fd, "rb");
#endif
    if (!f) file_close(fd);
    return f;
}

static void delete_created_output(int fd, const char *path) {
#ifdef _WIN32
    (void)path;
    HANDLE handle = (HANDLE)_get_osfhandle(fd);
    FILE_DISPOSITION_INFO disposition = {.DeleteFile = TRUE};
    // Mark the precise opened handle for deletion, not a pathname that may
    // have been replaced. The handle was created with DELETE access.
    if (!SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition)))
        fprintf(stderr, "Could not clean up newly created incomplete output\n");
#else
    file_stat original, current;
    if (file_fstat(fd, &original) || lstat(path, &current) || !regular_file(&current)
            || original.st_dev != current.st_dev || original.st_ino != current.st_ino) {
        fprintf(stderr, "Output identity changed; incomplete output not removed\n");
        return;
    }
    if (unlink(path)) fprintf(stderr, "Could not clean up newly created incomplete output\n");
#endif
}

static FILE *output_open(const char *path) {
#ifdef _WIN32
    HANDLE handle = CreateFileA(path, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) return NULL;
    int fd = _open_osfhandle((intptr_t)handle, _O_WRONLY | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) {
        FILE_DISPOSITION_INFO disposition = {.DeleteFile = TRUE};
        SetFileInformationByHandle(handle, FileDispositionInfo, &disposition, sizeof(disposition));
        CloseHandle(handle);
        return NULL;
    }
    FILE *f = _fdopen(fd, "wb");
#else
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, "wb");
#endif
    if (!f) {
        delete_created_output(fd, path);
        file_close(fd);
    }
    return f;
}

static int read_file(void *opaque, uint8_t *buf, int size) {
    FILE *file = opaque;
    size_t n = fread(buf, 1, size, file);
    if (n) return (int)n;
    return ferror(file) ? AVERROR(EIO) : AVERROR_EOF;
}
#if LIBAVFORMAT_VERSION_MAJOR >= 61
static int write_file(void *opaque, const uint8_t *buf, int size) {
#else
static int write_file(void *opaque, uint8_t *buf, int size) {
#endif
    FILE *file = opaque;
    return fwrite(buf, 1, size, file) == (size_t)size ? size : AVERROR(EIO);
}

static int64_t seek_file(void *opaque, int64_t offset, int whence) {
    FILE *file = opaque;
    whence &= ~AVSEEK_FORCE;
    if (whence == AVSEEK_SIZE) {
        file_stat st;
        if (file_fstat(file_fd(file), &st)) return AVERROR(EIO);
        return st.st_size;
    }
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) return AVERROR(EINVAL);
    if (file_seek(file, offset, whence)) return AVERROR(EIO);
    int64_t pos = file_tell(file);
    return pos < 0 ? AVERROR(EIO) : pos;
}

static AVIOContext *file_io(FILE *file, bool writing) {
    uint8_t *buffer = av_malloc(IO_BUFFER);
    if (!buffer) return NULL;
    AVIOContext *io = avio_alloc_context(buffer, IO_BUFFER, writing, file,
                                        writing ? NULL : read_file,
                                        writing ? write_file : NULL, seek_file);
    if (!io) av_free(buffer);
    return io;
}

static void file_io_free(AVIOContext **io) {
    if (*io) av_freep(&(*io)->buffer);
    avio_context_free(io);
}

static int refuse_nested_io(AVFormatContext *ctx, AVIOContext **io,
                            const char *url, int flags, AVDictionary **opts) {
    (void)ctx; (void)io; (void)url; (void)flags; (void)opts;
    return AVERROR(EACCES);
}

static bool source_open(struct source *src, const char *path) {
    src->video = src->audio = -1;
    src->first_audio_dts = AV_NOPTS_VALUE;
    if (!path_is_local(path) || (!extension_is(path, ".mp4") && !extension_is(path, ".mkv")))
        return report_error("Input must be a local regular .mp4 or .mkv file", 0);
    src->file = input_open(path);
    if (!src->file) return report_error("Cannot open bounded regular local input (max 1 GiB)", 0);
    src->io = file_io(src->file, false);
    src->format = avformat_alloc_context();
    if (!src->io || !src->format) return report_error("Input allocation failed", 0);
    src->format->pb = src->io;
    src->format->flags |= AVFMT_FLAG_CUSTOM_IO;
    src->format->io_open = refuse_nested_io;
    src->format->probesize = 16 * 1024 * 1024;
    src->format->max_analyze_duration = 10 * AV_TIME_BASE;
    const AVInputFormat *format = av_find_input_format(extension_is(path, ".mp4") ? "mov" : "matroska");
    if (!format) return report_error("Input demuxer unavailable", 0);
    // Explicit demuxer + private AVIO and a nested-open deny callback. Do not
    // pass the user's filename to FFmpeg (it cannot interpret it as a URL).
    AVDictionary *options = NULL;
    if (extension_is(path, ".mp4")) av_dict_set(&options, "enable_drefs", "0", 0);
    int ret = avformat_open_input(&src->format, NULL, format, &options);
    av_dict_free(&options);
    if (ret < 0) return report_error("Cannot parse input container", ret);
    ret = avformat_find_stream_info(src->format, NULL);
    if (ret < 0) return report_error("Cannot read input stream info", ret);
    if (src->format->nb_streams < 1 || src->format->nb_streams > 2)
        return report_error("Exactly one H264 video and optional one AAC audio stream are supported", 0);
    for (unsigned i = 0; i < src->format->nb_streams; ++i) {
        AVStream *stream = src->format->streams[i];
        AVCodecParameters *par = stream->codecpar;
        if (stream->time_base.num <= 0 || stream->time_base.den <= 0) return report_error("Invalid stream time base", 0);
        if (par->codec_type == AVMEDIA_TYPE_VIDEO && par->codec_id == AV_CODEC_ID_H264 && src->video < 0
                && par->width > 0 && par->height > 0 && !(stream->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
            src->video = (int)i;
            if (par->video_delay != 0 || av_dict_get(stream->metadata, "rotate", NULL, 0))
                return report_error("B-frames and rotation metadata are unsupported; transcode a fixture or use a separate epoch", 0);
#if LIBAVCODEC_VERSION_MAJOR >= 61
            if (av_packet_side_data_get(par->coded_side_data, par->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX))
                return report_error("Static display matrix is unsupported; use a pre-oriented fixture", 0);
#else
            if (av_stream_get_side_data(stream, AV_PKT_DATA_DISPLAYMATRIX, NULL))
                return report_error("Static display matrix is unsupported; use a pre-oriented fixture", 0);
#endif
        } else if (par->codec_type == AVMEDIA_TYPE_AUDIO && par->codec_id == AV_CODEC_ID_AAC && src->audio < 0
                && par->extradata_size > 0 && par->sample_rate > 0) {
            src->audio = (int)i;
        } else return report_error("Unsupported codec or additional stream (H264 + optional AAC only)", 0);
    }
    return src->video >= 0 || report_error("Video stream required", 0);
}

static void source_close(struct source *src) {
    avformat_close_input(&src->format);
    file_io_free(&src->io);
    if (src->file) fclose(src->file);
    memset(src, 0, sizeof(*src));
}

static bool capture(struct source *src, struct replay_ring *ring, int64_t at_us) {
    if (!replay_ring_configure(ring, src->format->streams[src->video]->codecpar))
        return report_error("Unsupported H264 configuration", 0);
    AVPacket *packet = av_packet_alloc();
    if (!packet) return report_error("Packet allocation failed", 0);
    bool ok = true;
    int64_t origin = AV_NOPTS_VALUE;
    bool past_video = false, past_audio = src->audio < 0;
    int ret;
    while ((ret = av_read_frame(src->format, packet)) >= 0) {
        if (packet->stream_index != src->video && packet->stream_index != src->audio) {
            ok = report_error("Unexpected stream", 0);
            break;
        }
        if (packet->pts == AV_NOPTS_VALUE || packet->dts == AV_NOPTS_VALUE || packet->pts != packet->dts
                || packet->duration <= 0) {
            ok = report_error("Missing timestamp/duration or reordered frame is unsupported", 0);
            break;
        }
        if (av_packet_get_side_data(packet, AV_PKT_DATA_NEW_EXTRADATA, NULL)
            || av_packet_get_side_data(packet, AV_PKT_DATA_PARAM_CHANGE, NULL)
            || av_packet_get_side_data(packet, AV_PKT_DATA_DISPLAYMATRIX, NULL)) {
            ok = report_error("Mid-stream codec/size/rotation change; use --next for a separate file epoch", 0);
            break;
        }
        if (packet->stream_index == src->audio && src->first_audio_dts == AV_NOPTS_VALUE)
            src->first_audio_dts = packet->dts;
        AVRational tb = src->format->streams[packet->stream_index]->time_base;
        if (packet->dts > INT64_MAX - packet->duration) {
            ok = report_error("Media timestamp overflow", 0);
            break;
        }
        int64_t stamp = av_rescale_q_rnd(packet->dts, tb, AV_TIME_BASE_Q, AV_ROUND_DOWN);
        int64_t packet_end = av_rescale_q_rnd(packet->dts + packet->duration, tb, AV_TIME_BASE_Q, AV_ROUND_UP);
        // Restrict absurd/tampered media timestamps before doing arithmetic.
        if (stamp < -INT64_C(86400000000) || stamp > INT64_C(172800000000)
                || packet_end < stamp || packet_end > INT64_C(172800000000)) {
            ok = report_error("Timestamp outside prototype range", 0);
            break;
        }
        if (origin == AV_NOPTS_VALUE) origin = stamp;
        if (at_us >= 0 && packet_end - origin > at_us) {
            if (packet->stream_index == src->video) past_video = true;
            else past_audio = true;
            av_packet_unref(packet);
            if (past_video && past_audio) break;
            continue;
        }
        enum replay_result result = replay_ring_push(ring, packet, tb);
        av_packet_unref(packet);
        if (result == REPLAY_ERROR) {
            ok = report_error("Replay ring rejected packet/configuration", 0);
            break;
        }
    }
    if (ok && ret < 0 && ret != AVERROR_EOF) ok = report_error("Input read failed", ret);
    av_packet_free(&packet);
    return ok;
}

static bool mux_output(struct source *src, const struct replay_ring *ring, const char *path) {
    if (!path_is_local(path) || !extension_is(path, ".mkv"))
        return report_error("Output must be a new local .mkv file", 0);
    if (!replay_ring_ready(ring) || !replay_ring_count(ring))
        return report_error("No decodable keyframe-bounded snapshot retained", 0);
    // Allocate all muxing state prior to exclusively creating the final path.
    AVFormatContext *out = NULL;
    int ret = avformat_alloc_output_context2(&out, NULL, "matroska", NULL);
    if (ret < 0 || !out) return report_error("Matroska muxer unavailable", ret);
    int map[2] = {-1, -1};
    bool ok = true;
    for (unsigned i = 0; i < src->format->nb_streams; ++i) {
        AVStream *stream = avformat_new_stream(out, NULL);
        if (!stream || avcodec_parameters_copy(stream->codecpar, src->format->streams[i]->codecpar) < 0) {
            ok = report_error("Output stream allocation failed", 0);
            break;
        }
        stream->codecpar->codec_tag = 0;
        if ((int)i == src->audio) {
            // Encoder priming describes the beginning of the original audio,
            // not an arbitrary retained AAC packet. Matroska otherwise
            // synthesizes a second priming skip when the replay begins mid-song.
            // Keep genuine packet-level skip/discard padding (incl. terminal
            // padding) on copied packets; only clear stale stream-level padding.
            const AVPacket *first = NULL;
            for (size_t j = 0; j < replay_ring_count(ring); ++j) {
                AVRational tb;
                const AVPacket *candidate = replay_ring_packet(ring, j, &tb);
                if (candidate && candidate->stream_index == src->audio) {
                    first = candidate;
                    break;
                }
            }
            if (!first || first->dts != src->first_audio_dts)
                stream->codecpar->initial_padding = 0;
        }
        stream->time_base = src->format->streams[i]->time_base;
        map[i] = stream->index;
    }
    FILE *file = NULL;
    AVIOContext *io = NULL;
    if (ok) {
        file = output_open(path);
        if (!file) ok = report_error("Cannot create output exclusively (existing path not overwritten)", 0);
        else {
            io = file_io(file, true);
            if (!io) ok = report_error("Output AVIO allocation failed", 0);
        }
    }
    if (ok) {
        out->pb = io;
        out->flags |= AVFMT_FLAG_CUSTOM_IO;
        out->io_open = refuse_nested_io;
        ret = avformat_write_header(out, NULL);
        if (ret < 0) ok = report_error("Cannot write output header", ret);
    }
    int64_t start_us = replay_ring_start_us(ring);
    if (ok) for (size_t i = 0; i < replay_ring_count(ring); ++i) {
        AVRational tb;
        const AVPacket *p = replay_ring_packet(ring, i, &tb);
        AVPacket *copy = p ? av_packet_clone(p) : NULL;
        if (!copy) { ok = report_error("Cannot copy retained packet", 0); break; }
        int next = map[copy->stream_index];
        AVRational to = out->streams[next]->time_base;
        int64_t pts_us = av_rescale_q(copy->pts, tb, AV_TIME_BASE_Q) - start_us;
        int64_t dts_us = av_rescale_q(copy->dts, tb, AV_TIME_BASE_Q) - start_us;
        if (pts_us < 0 || dts_us < 0) {
            av_packet_free(&copy);
            ok = report_error("Ring contained packet before common keyframe origin", 0);
            break;
        }
        copy->pts = av_rescale_q(pts_us, AV_TIME_BASE_Q, to);
        copy->dts = av_rescale_q(dts_us, AV_TIME_BASE_Q, to);
        copy->duration = av_rescale_q(copy->duration, tb, to);
        copy->stream_index = next;
        copy->pos = -1;
        ret = av_interleaved_write_frame(out, copy);
        av_packet_free(&copy);
        if (ret < 0) { ok = report_error("Cannot mux retained packet", ret); break; }
    }
    if (ok) {
        ret = av_write_trailer(out);
        if (ret < 0) ok = report_error("Cannot finalize Matroska", ret);
    }
    if (io) {
        avio_flush(io);
        if (io->error < 0) ok = report_error("Output I/O error", io->error);
    }
    avformat_free_context(out);
    file_io_free(&io);
    if (file) {
        if (fflush(file)) ok = report_error("Cannot flush output file", 0);
        if (!ok) delete_created_output(file_fd(file), path);
        if (fclose(file)) ok = report_error("Cannot close output file", 0);
    }
    return ok;
}

static void usage(FILE *out) {
    fputs("scrcpy-replay-probe [--seconds 1..30] [--max-bytes N] [--at-ms N] [--next FILE] INPUT OUTPUT\n"
          "Offline H264 (+AAC) MP4/MKV fixture only, no reordered video or network.\n"
          "Default: 30 seconds, 67108864 ring bytes. OUTPUT must be a new MKV.\n"
          "--at-ms retains only complete packets ending by the elapsed final-epoch trigger.\n"
          "--next discards the previous epoch and snapshots the second file.\n", out);
}

static bool number(const char *s, int64_t min, int64_t max, int64_t *value) {
    if (!s || !*s) return false;
    for (const char *p = s; *p; ++p) if (*p < '0' || *p > '9') return false;
    char *end;
    errno = 0;
    int64_t n = strtoll(s, &end, 10);
    if (errno || *end || n < min || n > max) return false;
    *value = n;
    return true;
}

static bool parse_args(struct arguments *args, int argc, char **argv) {
    args->duration_us = 30 * AV_TIME_BASE;
    args->at_us = -1;
    args->bytes = DEFAULT_BYTES;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--seconds") || !strcmp(arg, "--max-bytes") || !strcmp(arg, "--at-ms")) {
            if (++i == argc) return false;
            int64_t n;
            if (!strcmp(arg, "--seconds")) {
                if (!number(argv[i], 1, 30, &n)) return false;
                args->duration_us = n * AV_TIME_BASE;
            } else if (!strcmp(arg, "--max-bytes")) {
                if (!number(argv[i], 1, MAX_BYTES, &n)) return false;
                args->bytes = (size_t)n;
            } else {
                if (!number(argv[i], 0, 86400000, &n)) return false;
                args->at_us = n * 1000;
            }
        } else if (!strcmp(arg, "--next")) {
            if (++i == argc || args->next) return false;
            args->next = argv[i];
        } else if (arg[0] == '-') return false;
        else if (!args->input) args->input = arg;
        else if (!args->output) args->output = arg;
        else return false;
    }
    return args->input && args->output;
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--help")) { usage(stdout); return 0; }
    struct arguments args = {0};
    if (!parse_args(&args, argc, argv)) { usage(stderr); return 2; }
    if (!path_is_local(args.output) || !extension_is(args.output, ".mkv")) {
        report_error("Output must be a new local .mkv file", 0);
        return 2;
    }
    struct source src = {0};
    struct replay_ring *ring = NULL;
    bool ok = true;
    const char *paths[2] = {args.input, args.next};
    unsigned epochs = args.next ? 2 : 1;
    for (unsigned i = 0; i < epochs; ++i) {
        if (i) { replay_ring_destroy(ring); ring = NULL; source_close(&src); }
        if (!source_open(&src, paths[i])) { ok = false; break; }
        ring = replay_ring_create(src.video, src.audio, args.duration_us, args.bytes);
        if (!ring) { ok = report_error("Replay ring allocation failed", 0); break; }
        ok = capture(&src, ring, i + 1 == epochs ? args.at_us : -1);
        if (!ok) break;
    }
    if (ok) ok = mux_output(&src, ring, args.output);
    if (ok) {
        printf("{\"version\":1,\"epochs\":%u,\"packets\":%zu,\"used_bytes\":%zu,\"peak_bytes\":%zu,"
               "\"limit_bytes\":%zu,\"discarded_packets\":%" PRIu64 ",\"snapshot_start_us\":%" PRId64 ",\"snapshot_end_us\":%" PRId64 "}\n",
               epochs, replay_ring_count(ring), replay_ring_bytes(ring), replay_ring_peak_bytes(ring),
               args.bytes, (uint64_t)replay_ring_discarded(ring), replay_ring_start_us(ring), replay_ring_end_us(ring));
    }
    replay_ring_destroy(ring);
    source_close(&src);
    return ok ? 0 : 1;
}
