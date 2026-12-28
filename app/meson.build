src = [
    'src/adb/adb.c',
    'src/adb/adb_device.c',
    'src/adb/adb_parser.c',
    'src/adb/adb_tunnel.c',
    'src/audio_player.c',
    'src/audio_regulator.c',
    'src/cli.c',
    'src/clock.c',
    'src/compat.c',
    'src/control_msg.c',
    'src/controller.c',
    'src/decoder.c',
    'src/demuxer.c',
    'src/device_msg.c',
    'src/disconnect.c',
    'src/egl.c',
    'src/events.c',
    'src/file_pusher.c',
    'src/fps_counter.c',
    'src/frame_buffer.c',
    'src/hwdec.c',
    'src/icon.c',
    'src/input_manager.c',
    'src/keyboard_sdk.c',
    'src/mouse_capture.c',
    'src/mouse_sdk.c',
    'src/opengl.c',
    'src/options.c',
    'src/packet_merger.c',
    'src/present_samples.c',
    'src/presentation/geometry.c',
    'src/presentation/presentation.c',
    'src/ocr/protocol.c',
    'src/ocr/host.c',
    'src/ocr/frame.c',
    'src/ocr/result_window.c',
    'src/receiver.c',
    'src/recorder.c',
    'src/scrcpy.c',
    'src/screen.c',
    'src/sdl_hints.c',
    'src/server.c',
    'src/session_ipc.c',
    'src/session_metrics.c',
    'src/telemetry.c',
    'src/texture.c',
    'src/version.c',
    'src/video_regulator.c',
    'src/hid/hid_gamepad.c',
    'src/hid/hid_keyboard.c',
    'src/hid/hid_mouse.c',
    'src/interop/interop.c',
    'src/interop/interop_software.c',
    'src/trait/frame_source.c',
    'src/trait/packet_source.c',
    'src/uhid/gamepad_uhid.c',
    'src/uhid/keyboard_uhid.c',
    'src/uhid/mouse_uhid.c',
    'src/uhid/uhid_output.c',
    'src/util/acksync.c',
    'src/util/audiobuf.c',
    'src/util/average.c',
    'src/util/benchmark_file.c',
    'src/util/env.c',
    'src/util/file.c',
    'src/util/intmap.c',
    'src/util/intr.c',
    'src/util/log.c',
    'src/util/memory.c',
    'src/util/net.c',
    'src/util/net_intr.c',
    'src/util/process.c',
    'src/util/process_intr.c',
    'src/util/rand.c',
    'src/util/sdl.c',
    'src/util/strbuf.c',
    'src/util/str.c',
    'src/util/term.c',
    'src/util/thread.c',
    'src/util/tick.c',
    'src/util/timeout.c',
]

feature_test_macros = [
    '-D_GNU_SOURCE',
    '-D_POSIX_C_SOURCE=200809L',
    '-D_XOPEN_SOURCE=700',
]

conf = configuration_data()
if get_option('decoder_probe')
    conf.set('SC_DECODER_PROBE', 1)
endif

app_resources = []
if host_machine.system() == 'windows'
    windows = import('windows')
    app_resources = windows.compile_resources('scrcpy-windows.rc')
    src += [
        'src/util/command.c',
        'src/sys/win/file.c',
        'src/sys/win/process.c',
    ]
    feature_test_macros += [
        '-D_WIN32_WINNT=0x0600',
        '-DWINVER=0x0600',
    ]
else
    src += [
        'src/sys/unix/file.c',
        'src/sys/unix/process.c',
    ]
    if host_machine.system() == 'darwin'
        feature_test_macros += '-D_DARWIN_C_SOURCE'
    endif
endif


add_project_arguments(feature_test_macros, language: 'c')

v4l2_support = get_option('v4l2') and host_machine.system() == 'linux'
if v4l2_support
    src += [ 'src/v4l2_sink.c' ]
endif

vaapi_support = get_option('vaapi') and host_machine.system() == 'linux'
if vaapi_support
    src += [ 'src/interop/interop_vaapi.c' ]
endif

d3d11va_support = get_option('d3d11va') and host_machine.system() == 'windows'
if d3d11va_support
    src += [ 'src/interop/interop_d3d11va.c' ]
endif

videotoolbox_support = get_option('videotoolbox') \
                       and host_machine.system() == 'darwin'
if videotoolbox_support
    src += [ 'src/interop/interop_videotoolbox.c' ]
endif

usb_support = get_option('usb')
if usb_support
    src += [
        'src/usb/aoa_hid.c',
        'src/usb/gamepad_aoa.c',
        'src/usb/keyboard_aoa.c',
        'src/usb/mouse_aoa.c',
        'src/usb/scrcpy_otg.c',
        'src/usb/usb.c',
    ]
endif

cc = meson.get_compiler('c')

static = get_option('static')

dependencies = [
    dependency('libavformat', version: '>= 60.3', static: static),
    dependency('libavcodec', version: '>= 60.3', static: static),
    dependency('libavutil', version: '>= 58.2', static: static),
    dependency('libswresample', static: static),
    dependency('libswscale', static: static),
    dependency('sdl3', version: '>= 3.2.0', static: static),
]
math_dep = cc.find_library('m', required: false)
if math_dep.found()
    dependencies += math_dep
endif
if host_machine.system() == 'windows'
    dependencies += [cc.find_library('user32'), cc.find_library('gdi32')]
endif

if v4l2_support
    dependencies += dependency('libavdevice', static: static)
endif

if vaapi_support
    libdrm_dep = dependency('libdrm')
    dependencies += libdrm_dep.partial_dependency(compile_args: true,
                                                  includes: true)
    if static
        # libva and libdrm are loaded at runtime by a shim (which only needs
        # their headers), so that the static binary does not depend on them
        libva_drm_dep = dependency('libva-drm')
        dependencies += libva_drm_dep.partial_dependency(compile_args: true,
                                                         includes: true)
        # "required: false" because dlopen() may be provided by libc itself
        dependencies += cc.find_library('dl', required: false)
        src += [ 'src/vaapi_shim.c' ]
    endif
endif

if usb_support
    dependencies += dependency('libusb-1.0', static: static)
endif

if host_machine.system() == 'windows'
    dependencies += cc.find_library('mingw32')
    dependencies += cc.find_library('ws2_32')
endif

check_functions = [
    'strdup',
    'asprintf',
    'vasprintf',
    'nrand48',
    'jrand48',
    'reallocarray',
]

foreach f : check_functions
  if cc.has_function(f)
    define = 'HAVE_' + f.underscorify().to_upper()
    conf.set(define, true)
  endif
endforeach

conf.set('HAVE_SOCK_CLOEXEC', host_machine.system() != 'windows' and
                              cc.has_header_symbol('sys/socket.h', 'SOCK_CLOEXEC'))

# the version, updated on release
conf.set_quoted('SCRCPY_VERSION', meson.project_version())

# the prefix used during configuration (meson --prefix=PREFIX)
conf.set_quoted('PREFIX', get_option('prefix'))

# build a "portable" version (with scrcpy-server accessible from the same
# directory as the executable)
conf.set('PORTABLE', get_option('portable'))

# the default client TCP port range for the "adb reverse" tunnel
# overridden by option --port
conf.set('DEFAULT_LOCAL_PORT_RANGE_FIRST', '27183')
conf.set('DEFAULT_LOCAL_PORT_RANGE_LAST', '27199')

# run a server debugger and wait for a client to be attached
conf.set('SERVER_DEBUGGER', get_option('server_debugger'))

# enable V4L2 support (linux only)
conf.set('HAVE_V4L2', v4l2_support)

# enable VA-API hardware decoding (linux only)
conf.set('HAVE_VAAPI', vaapi_support)

# enable D3D11 hardware decoding (windows only)
conf.set('HAVE_D3D11VA', d3d11va_support)

# enable VideoToolbox hardware decoding (macOS only)
conf.set('HAVE_VIDEOTOOLBOX', videotoolbox_support)

# enable HID over AOA support (linux only)
conf.set('HAVE_USB', usb_support)

configure_file(configuration: conf, output: 'config.h')

src_dir = include_directories('src')

scrcpy_bin = executable('scrcpy', ['src/main.c'] + src, app_resources,
           dependencies: dependencies,
           include_directories: src_dir,
           install: true,
           c_args: [])

# <https://mesonbuild.com/Builtin-options.html#directories>
datadir = get_option('datadir') # by default 'share'

install_man('scrcpy.1')
install_data('data/scrcpy.png',
             install_dir: datadir / 'icons/hicolor/256x256/apps')
install_data('data/disconnected.png',
             install_dir: datadir / 'icons/hicolor/256x256/apps')
install_data('data/zsh-completion/_scrcpy',
             install_dir: datadir / 'zsh/site-functions')
install_data('data/bash-completion/scrcpy',
             install_dir: datadir / 'bash-completion/completions')

# Desktop entry file for application launchers
if host_machine.system() == 'linux'
    # Install a launcher (ex: /usr/local/share/applications/scrcpy.desktop)
    install_data('data/scrcpy.desktop',
                 install_dir: datadir / 'applications')
    install_data('data/scrcpy-console.desktop',
                 install_dir: datadir / 'applications')
endif


### TESTS

# do not build tests in release (assertions would not be executed at all)
if get_option('buildtype') == 'debug'
    # Exercise the same compiled decoder, screen and renderer as the client.
    native_video_test = executable('test_native_video', 'tests/test_native_video.c',
        objects: scrcpy_bin.extract_objects(src),
        include_directories: src_dir, dependencies: dependencies)
    test('test_native_video', native_video_test,
         env: ['SCRCPY_ICON_DIR=' + meson.current_source_dir() / 'data'])
    presentation_window_test = executable('test_presentation_window',
        ['tests/test_presentation_window.c', 'src/presentation/presentation.c',
         'src/presentation/geometry.c'],
        include_directories: src_dir, dependencies: dependencies,
        c_args: ['-DSC_PRESENTATION_TEST', '-DSC_TEST'])
    test('test_presentation_window', presentation_window_test,
         env: ['SDL_VIDEO_DRIVER=offscreen', 'SDL_VIDEODRIVER=offscreen'])
    if host_machine.system() == 'windows'
        ocr_window_test = executable('test_ocr_result_window',
            ['tests/test_ocr_result_window.c','src/ocr/result_window.c'],
            include_directories: src_dir, dependencies: dependencies,
            c_args: ['-DSC_OCR_RESULT_TEST','-DSC_TEST'])
        test('test_ocr_result_window', ocr_window_test)
        ocr_host_test = executable('test_ocr_host',
            ['tests/test_ocr_host.c','src/ocr/host.c','src/ocr/protocol.c'],
            objects: scrcpy_bin.extract_objects([
                'src/sys/win/process.c','src/util/process.c','src/util/command.c',
                'src/util/str.c','src/util/strbuf.c','src/util/log.c',
                'src/util/thread.c','src/util/tick.c','src/compat.c']),
            include_directories: src_dir, dependencies: dependencies,
            c_args: ['-DSC_OCR_TEST','-DSC_TEST'])
        # Optional worker supplied explicitly via SCRCPY_TEST_OCR_WORKER.
        # The test returns Meson's skip code 77 on installs without it.
        test('test_ocr_host', ocr_host_test)
    endif
    tests = [
        ['test_ocr_frame', [
            'tests/test_ocr_frame.c','src/ocr/frame.c','src/presentation/geometry.c',
        ]],
        ['test_ocr_protocol', [
            'tests/test_ocr_protocol.c','src/ocr/protocol.c',
        ]],
        ['test_presentation_geometry', [
            'tests/test_presentation_geometry.c',
            'src/presentation/geometry.c',
        ]],
        ['test_adb_parser', [
            'tests/test_adb_parser.c',
            'src/adb/adb_device.c',
            'src/adb/adb_parser.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_binary', [
            'tests/test_binary.c',
        ]],
        ['test_audiobuf', [
            'tests/test_audiobuf.c',
            'src/util/audiobuf.c',
            'src/util/memory.c',
        ]],
        ['test_cli', [
            'tests/test_cli.c',
            'src/cli.c',
            'src/options.c',
            'src/util/log.c',
            'src/util/net.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/term.c',
        ]],
        ['test_command_windows', [
          'tests/test_command_windows.c',
          'src/util/command.c',
          'src/util/str.c',
          'src/util/strbuf.c',
        ]],
        ['test_control_msg_serialize', [
            'tests/test_control_msg_serialize.c',
            'src/control_msg.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_device_msg_deserialize', [
            'tests/test_device_msg_deserialize.c',
            'src/device_msg.c',
        ]],
        ['test_orientation', [
            'tests/test_orientation.c',
            'src/options.c',
        ]],
        ['test_present_samples', [
            'tests/test_present_samples.c',
            'src/present_samples.c',
            'src/util/benchmark_file.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_strbuf', [
            'tests/test_strbuf.c',
            'src/util/strbuf.c',
        ]],
        ['test_str', [
            'tests/test_str.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_telemetry', [
            'tests/test_telemetry.c',
            'src/telemetry.c',
            'src/util/benchmark_file.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_telemetry_frame', [
            'tests/test_telemetry_frame.c',
        ]],
        ['test_timeout', [
            'tests/test_timeout.c',
            'src/util/timeout.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_vecdeque', [
            'tests/test_vecdeque.c',
            'src/util/memory.c',
        ]],
        ['test_vector', [
            'tests/test_vector.c',
        ]],
    ]

    foreach t : tests
        sources = t[1] + ['src/compat.c']
        exe = executable(t[0], sources,
                         include_directories: src_dir,
                         dependencies: dependencies,
                         c_args: ['-DSC_TEST'])
        test(t[0], exe)
    endforeach
endif

if meson.version().version_compare('>= 0.58.0')
       devenv = environment()
       devenv.set('SCRCPY_ICON_DIR', meson.current_source_dir() / 'data')
       meson.add_devenv(devenv)
endif
