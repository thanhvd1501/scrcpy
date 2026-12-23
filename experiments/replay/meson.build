project('scrcpy-replay-experiment', 'c', version: '0.1.0',
  default_options: ['c_std=c11', 'warning_level=3', 'werror=false'])

avformat = dependency('libavformat')
avcodec = dependency('libavcodec')
avutil = dependency('libavutil')
ffmpeg_deps = [avformat, avcodec, avutil]
ring = static_library('replay_ring', 'ring.c', dependencies: [avcodec, avutil])
executable('scrcpy-replay-probe', 'main.c', dependencies: ffmpeg_deps, link_with: ring)
ring_test = executable('ring_test', 'ring_test.c', dependencies: [avcodec, avutil], link_with: ring,
  override_options: ['b_ndebug=false'])
test('packet_ring', ring_test, timeout: 30)

# Independent short synthetic demux-vs-ring probe; no mux or physical latency.
bench_deps = ffmpeg_deps
if host_machine.system() == 'windows'
  bench_deps += [meson.get_compiler('c').find_library('psapi')]
endif
executable('replay_bench', 'replay_bench.c', dependencies: bench_deps, link_with: ring)
