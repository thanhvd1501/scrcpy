"""Capture the synthetic workload on USB, or explicitly authorized same-LAN case B."""
import argparse
import hashlib
import http.server
import json
import math
import os
from pathlib import Path
import queue
import secrets
import shutil
import subprocess
import sys
import threading
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "benchmarks/preflight"))
from video_only import preflight
from video_cases import CASES, PROFILE_SMOKES, observed_codec
from capture_host import COLLECTOR_PROTOCOL
from benchmark_transport import CaptureTransport

HASH = 'cab1296b5b37aecaf93815be9d707aa1a1711315d8c41bd9877c64e16004a8d7'
STOCK_SERVER = '24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56'
ALLOWED = {'ready','start','active','static','end','settled','sample','hidden','error','stalled','waiting','blocked','autoplay_blocked','unsupported','stopped'}
def mono_us():
    return time.perf_counter_ns() // 1000

def dispatch(adb, *words, transport=None):
    transport = transport if transport is not None else CaptureTransport("A")
    try:
        p = subprocess.run(transport.adb_argv(adb, *words), capture_output=True, timeout=12)
    except (OSError, subprocess.SubprocessError):
        # Exception strings can contain the private LAN endpoint.
        raise RuntimeError("selected benchmark ADB operation failed") from None
    return p.returncode, p.stdout.decode(errors='replace')

class LocalServer(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = False

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, typ, data):
        self.send_response(code)
        self.send_header('Content-Type', typ)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Referrer-Policy', 'no-referrer')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        srv = self.server
        if self.path not in (srv.base, srv.base+'command', srv.base+'clip'):
            return self.reply(404, 'text/plain', b'')
        if self.path == srv.base:
            return self.reply(200, 'text/html; charset=utf-8', srv.html)
        if self.path == srv.base+'command':
            return self.reply(200, 'application/json', json.dumps(srv.cmd).encode())
        return self.reply(200, 'video/mp4', srv.clip)

    def do_POST(self):
        srv = self.server
        rx = mono_us()
        if self.path != srv.base+'event':
            return self.reply(404, 'text/plain', b'')
        try:
            n = int(self.headers.get('Content-Length', ''))
            if not 0 < n <= 1024:
                raise ValueError()
            data = json.loads(self.rfile.read(n))
            kind, run, pos = data['kind'], data['run'], data.get('pos', 0)
            if kind not in ALLOWED or type(run) is not int or not 0 <= run <= getattr(srv, 'max_runs', 5):
                raise ValueError()
            if type(pos) not in (int,float) or not math.isfinite(pos) or not 0 <= pos <= 151:
                raise ValueError()
            tick = data['t_ms']
            if type(tick) not in (int,float) or not math.isfinite(tick) or tick < 0: raise ValueError()
            row = dict(kind=kind, run=run, pos=pos, host_rx_us=rx, browser_ms=tick)
            if kind == 'ready':
                if (run != 0 or data.get('bytes') != len(srv.clip)
                        or data.get('width') != 1280 or data.get('height') != 720
                        or not isinstance(data.get('duration'), (float, int))
                        or not 149.95 <= data['duration'] <= 150.05):
                    raise ValueError()
            if srv.events.full(): raise ValueError()
            srv.events.put_nowait(row)
        except (ValueError, KeyError, TypeError, queue.Full):
            return self.reply(400, 'text/plain', b'')
        self.reply(200, 'application/json', b'{}')

def event_until(srv, deadline):
    timeout = deadline - time.monotonic()
    if timeout <= 0: raise RuntimeError('fixture deadline')
    try: return srv.events.get(timeout=min(timeout, 2.0))
    except queue.Empty: return None

def write_private_json(path, value):
    with path.open('x', encoding='utf-8') as f:
        json.dump(value, f, ensure_ascii=False, indent=2, allow_nan=False)
        f.write('\n')

def server_mode(actual_digest, source_digest):
    """Never label traces from the stock 5.2 binary as Android instrumentation."""
    if source_digest is None:
        if actual_digest != STOCK_SERVER:
            raise RuntimeError('default host-only capture requires the verified stock 5.2 server')
        return False
    expected = source_digest.lower()
    if (len(expected) != 64 or any(c not in '0123456789abcdef' for c in expected)
            or actual_digest != expected or expected == STOCK_SERVER):
        raise RuntimeError('source-server hash must match the rebuilt, non-stock server')
    return True

def run_plan(repeats, compare):
    if not compare:
        return [{'run': r} for r in range(1, repeats + 1)]
    rows = []
    for pair in range(1, repeats + 1):
        arms = ('off', 'on') if pair % 2 else ('on', 'off')
        for order, arm in enumerate(arms, 1):
            rows.append(dict(run=len(rows) + 1, pair=pair, order=order, arm=arm))
    return rows


def file_digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def commit_id():
    p = subprocess.run(['git', '-C', str(ROOT), 'rev-parse', 'HEAD'],
                       capture_output=True, text=True, check=True)
    value = p.stdout.strip()
    if len(value) != 40 or any(c not in '0123456789abcdef' for c in value):
        raise RuntimeError('invalid working-tree base commit')
    return value + ' + working-tree candidate'


def overhead_window(marks):
    from summarize_host import verify_markers
    start = next((x for x in marks if x['kind']=='active' and 30 <= x['pos'] < 31), None)
    stop = next((x for x in reversed(marks) if x['kind']=='sample' and 133 < x['pos'] < 138), None)
    if start is None or stop is None:
        raise ValueError('media-time anchors absent or late')
    window = [start['host_rx_us'], stop['host_rx_us']]
    verify_markers(marks, window)
    first = next(x for x in marks if x['kind'] == 'start')
    last = next(x for x in marks if x['kind'] == 'end')
    media_elapsed = last['pos'] - first['pos']
    if not 149 <= last['pos'] <= 150.05 or not 148.5 <= media_elapsed <= 150.05:
        raise ValueError('fixture did not play the full 150-second clip')
    for field, unit in (('host_rx_us', 1e6), ('browser_ms', 1e3)):
        if abs((last[field] - first[field]) / unit - media_elapsed) > 1.0:
            raise ValueError('full clip playback discontinuity')
    if any(row['kind'] in ('stalled', 'waiting')
           and first['host_rx_us'] < row['host_rx_us'] < last['host_rx_us']
           for row in marks):
        raise ValueError('full clip stalled or waited')
    return window


def trace_status(path, clock):
    if path is None:
        return 'disabled', None
    from summarize_host import read_trace
    try:
        records, footer = read_trace(path, clock=clock)
        if not records or footer is None:
            return 'invalid', None
        if (footer['dropped'] != 0
                or (clock == 'android' and (footer['write_errors'] or footer['dequeue_errors']))):
            return 'invalid', footer
        return 'complete', footer
    except (OSError, ValueError, TypeError):
        return 'invalid', None


def terminal_write_outside_window(manifest, host_path, android_path, window):
    """Prove a single expected terminal peer-close write, never excuse interior errors."""
    from summarize_host import read_trace, media_event
    from telemetry import correlate
    try:
        client = manifest['client']
        lifecycle = client['logs']['lifecycle_events']
        if (not client.get('complete') or client.get('forced')
                or client.get('exit_code') != 0
                or client.get('android_telemetry', {}).get('complete') is not True
                or lifecycle.count('server_video_peer_eof') != 1
                or lifecycle.count('server_screen_streaming_stopped') != 1
                or lifecycle.index('server_video_peer_eof') > lifecycle.index('server_screen_streaming_stopped')
                or any(x in lifecycle for x in ('server_video_eof_probe_error',
                                               'server_video_eof_probe_unexpected_data',
                                               'server_video_telemetry_incomplete',
                                               'host_killing_server'))):
            return None
        host, hf = read_trace(host_path, clock='host')
        android, af = read_trace(android_path, clock='android')
        if (not hf or not af or hf['dropped'] or af['dropped']
                or af['write_errors'] != 1 or af['dequeue_errors']):
            return None
        collector_summary=client['android_telemetry'].get('summary',{})
        if any(collector_summary.get(k)!=v for k,v in af.items()):
            return None
        if any(a['t_us'] > b['t_us'] for a, b in zip(android, android[1:])):
            return None
        failures = [r for r in android if r['event'] == 'write_error']
        if (len(failures) != 1 or failures[0] is not android[-1]
                or not media_event(failures[0]) or failures[0]['pts_us'] is None
                or any(r['event'] == 'dequeue_error' for r in android)):
            return None

        def key(r):
            return r['session'], r['epoch'], r['pts_us']
        failed = failures[0]
        failed_key = key(failed)
        group = [r for r in android if key(r) == failed_key and media_event(r)]
        if ([r['event'] for r in group] != ['dequeue_start', 'dequeue_out', 'write_start', 'write_error']
                or not all(r.get('bytes') == failed.get('bytes') for r in group)
                or not failed.get('bytes')
                or any(key(r) == failed_key and media_event(r) for r in host)):
            return None
        successful = [r for r in android if r['event'] == 'write_end'
                      and media_event(r) and r['pts_us'] is not None]
        if not successful:
            return None
        prior = successful[-1]
        if (key(prior)[:2] != failed_key[:2] or prior['pts_us'] >= failed['pts_us']
                or prior['t_us'] > group[0]['t_us']):
            return None
        # The preceding completed Android write maps unambiguously to a
        # packet received in host QPC after the common dynamic range and
        # after the static boundary. No cross-clock subtraction is performed.
        matches = [r for r in host if r['event'] == 'packet_recv'
                   and media_event(r) and key(r) == key(prior)]
        static = next(r for r in manifest['player_events'] if r['kind'] == 'static')
        if (len(matches) != 1 or matches[0]['t_us'] < max(window[1], static['host_rx_us'])
                or matches[0].get('bytes') != prior.get('bytes')):
            return None
        coverage = correlate(host, android)
        if not coverage['matched'] or coverage['ambiguous'] or coverage['missing']:
            return None
        return dict(kind='single_terminal_peer_eof_write_error',
                    failed_pts_us=failed['pts_us'], previous_pts_us=prior['pts_us'],
                    previous_received_host_us=matches[0]['t_us'],
                    host_stop_us=window[1], static_host_us=static['host_rx_us'],
                    matched_packets=coverage['matched'])
    except (OSError, ValueError, TypeError, KeyError, IndexError, StopIteration):
        return None


def validate_overhead(manifest, trace, android_trace, present):
    """Validate an arm without changing any existing artifact."""
    from summarize_host import QUIET_COLLECTOR, media_dimensions, verify_context, verify_settle
    import importlib.util
    validation = {}
    footer_counts = {}
    for clock, path in (('host', trace), ('android', android_trace)):
        validation[clock], footer_counts[clock] = trace_status(path, clock)
    manifest['trace_validation'] = validation
    manifest['trace_footers'] = footer_counts
    manifest['trace_loss'] = {key: value['dropped'] if value else None
                             for key, value in footer_counts.items()}
    manifest['present_validation'] = 'invalid'
    manifest['valid'] = False
    manifest.pop('validation_error', None)
    manifest.pop('terminal_write_exception', None)
    try:
        client = manifest['client']
        if (client.get('forced') or client.get('exit_code') != 0
                or client.get('complete') is not True):
            raise ValueError('incomplete capture process')
        window = overhead_window(manifest['player_events'])
        if (manifest.get('collector_protocol') == QUIET_COLLECTOR
                and manifest.get('telemetry_scope') == 'host+android'):
            verify_settle(manifest['player_events'])
        manifest['host_start_us'], manifest['host_stop_us'] = window
        if (validation['host'] == 'complete' and validation['android'] == 'invalid'
                and android_trace is not None):
            exception = terminal_write_outside_window(manifest, trace, android_trace, window)
            if exception is not None:
                manifest['terminal_write_exception'] = exception
                validation['android'] = 'complete'
        if any(value == 'invalid' for value in validation.values()):
            af = footer_counts.get('android') or {}
            if validation['android'] == 'invalid' and (af.get('write_errors') or af.get('dequeue_errors')):
                raise ValueError('Android footer recorded codec/socket errors without a valid terminal exception')
            raise ValueError('detailed telemetry footer missing, malformed or lossy')
        logs = client.get('logs', {})
        if not all(logs.get(k) for k in ('encoder', 'decoder', 'hwdec', 'width', 'height', 'renderer')):
            raise ValueError('actual negotiated render fingerprint unavailable')
        width, height = media_dimensions(logs)
        verify_context(manifest, dict(provenance='device', run=manifest['run'],
                       width=width, height=height, decoder=logs['decoder'],
                       dynamic_window_us=window), manifest['run'])
        spec = importlib.util.spec_from_file_location('present_analyzer', ROOT/'benchmarks/present/analyze.py')
        analyzer = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(analyzer)
        with present.open(encoding='utf-8') as stream:
            samples, summary = analyzer.read_samples(stream)
        measurement = analyzer.analyze(samples, summary, manifest)
        if (not measurement['frame_count'] or not measurement['present_gap_samples']
                or not isinstance(measurement['present_gap_p95_ms'], (float, int))):
            raise ValueError('present observer contains no valid dynamic samples')
        manifest['present_analysis'] = measurement
        manifest['present_validation'] = 'complete'
        manifest['valid'] = True
    except (OSError, ValueError, TypeError, KeyError, subprocess.SubprocessError) as error:
        manifest['validation_error'] = (str(error) if isinstance(error, ValueError)
                                        else 'benchmark validation could not finish')
    return manifest


def complete_overhead(prefix, manifest, trace, android_trace, present):
    manifest=validate_overhead(manifest, trace, android_trace, present)
    if manifest['valid']:
        write_private_json(prefix.with_suffix('.meta.json'), manifest)
    write_private_json(prefix.with_suffix('.capture.json'), manifest)
    if not manifest['valid']:
        raise RuntimeError('incomplete overhead arm; no A/B acceptance')


def expected_arm_files(step, paired):
    stem=f"overhead-ab-{step['run']:02d}"
    names=dict(present_samples=stem+'.present.jsonl',
               host_trace=stem+'.jsonl' if step['arm']=='on' else None,
               android_trace=stem+'.android.jsonl' if step['arm']=='on' and paired else None)
    return stem, names


def resume_overhead(source, destination, plan, fingerprint, paired):
    """Re-validate and copy a contiguous prefix; never write into its source."""
    if not source.is_dir() or source.resolve() == destination.resolve():
        raise ValueError('resume requires an existing source and new output directory')
    if fingerprint.get('collector_protocol') != COLLECTOR_PROTOCOL:
        raise ValueError('resume requires current collector protocol')
    accepted=[]
    first_missing=None
    for index, step in enumerate(plan):
        stem,names=expected_arm_files(step,paired)
        capture=source/(stem+'.capture.json')
        if first_missing is not None:
            if any(source.glob(stem+'.*')):
                raise ValueError('resume source has later artifacts beyond invalid/missing arm')
            continue
        if not capture.is_file():
            first_missing=index
            continue
        if capture.is_symlink():
            raise ValueError('resume capture must be a regular local artifact')
        try:
            manifest=json.loads(capture.read_text(encoding='utf-8'))
        except (OSError,ValueError):
            raise ValueError('resume capture manifest unreadable') from None
        if (not isinstance(manifest, dict)
                or manifest.get('collector_protocol') != COLLECTOR_PROTOCOL
                or not isinstance(manifest.get('client'),dict)
                or manifest['client'].get('collector_protocol') != COLLECTOR_PROTOCOL):
            raise ValueError('resume collector protocol mismatch (legacy or unknown)')
        if (not isinstance(manifest,dict) or any(manifest.get(k)!=v for k,v in
                {**step,**fingerprint,**names}.items())
                or manifest.get('capture_mode')!='overhead-ab'
                or manifest.get('provenance')!='device'):
            raise ValueError('resume arm fingerprint, plan or artifact names mismatch')
        inputs=[source/name if name else None for name in
                (names['host_trace'],names['android_trace'],names['present_samples'])]
        if any(path is not None and (not path.is_file() or path.is_symlink())
               for path in inputs):
            if manifest.get('valid') is True:
                raise ValueError('previously valid resume arm lacks its original trace')
            first_missing=index
            continue
        was_valid=manifest.get('valid') is True
        checked=validate_overhead(manifest,*inputs)
        if not checked['valid']:
            if was_valid:
                raise ValueError('previously valid resume arm failed independent revalidation')
            first_missing=index
            continue
        accepted.append((stem,checked,inputs))
    # No device mutation or source alteration above. Only copy after validating
    # all preceding arms and proving there is no later out-of-order result.
    for stem,manifest,inputs in accepted:
        copies=[]
        for path in inputs:
            if path is None:
                copies.append(None)
                continue
            output=destination/path.name
            original=file_digest(path)
            with path.open('rb') as reader,output.open('xb') as writer:
                shutil.copyfileobj(reader,writer)
            if file_digest(output)!=original or file_digest(path)!=original:
                raise ValueError('resume trace changed while copying')
            copies.append(output)
        manifest['resumed']=True
        complete_overhead(destination/stem,manifest,*copies)
    return plan[len(accepted):]


def verify_smoke(marks,host,android,prefix,manifest=None):
    """Verify real media, both footers and matching PTS, never benchmark a short run."""
    sys.path.insert(0, str(ROOT/'benchmarks/merge'))
    from telemetry import correlate, read_trace
    starts=[x for x in marks if x['kind']=='start']
    static=[x for x in marks if x['kind']=='static']
    ends=[x for x in marks if x['kind']=='end']
    if (len(starts)!=1 or len(static)!=1 or len(ends)!=1 or
            not 136.95<=starts[0]['pos']<138 or not 140<=static[0]['pos']<141 or
            not 149.95<=ends[0]['pos']<=150.05 or
            not starts[0]['host_rx_us']<static[0]['host_rx_us']<ends[0]['host_rx_us']):
        raise ValueError('short smoke playback markers not confirmed')
    h,hs=read_trace(host,clock='host')
    a,ads=read_trace(android,clock='android')
    if not hs or not ads or hs['dropped'] or ads['dropped']:
        raise ValueError('short smoke missing clean zero-loss footers')
    coverage=correlate(h,a)
    if not coverage['matched'] or coverage['ambiguous'] or coverage['missing']:
        raise ValueError('incomplete/ambiguous cross-device PTS evidence')
    proof = None
    if ads['write_errors'] or ads['dequeue_errors']:
        if manifest is not None:
            proof = terminal_write_outside_window(manifest, host, android,
                [starts[0]['host_rx_us'], static[0]['host_rx_us']])
        if proof is None:
            raise ValueError('unverified Android errors in short smoke')
    write_private_json(prefix.with_suffix('.diagnostic.json'),
                       dict(kind='lifecycle-only',counts=coverage,host=hs,android=ads,
                            terminal_write_exception=proof,
                            m1_baseline=False,one_way_latency_ms=None))


def verified_profile(case, logs):
    """Verify what started, not padded texture dimensions or requested FPS."""
    expected = PROFILE_SMOKES[case]
    size = logs.get("decoded_size")
    start = logs.get("encoder_start") or {}
    return (isinstance(size, list) and len(size) == 2
            and all(type(x) is int and 0 < x <= 1920 for x in size)
            and start.get("size") == size and start.get("name") == logs.get("encoder")
            and bool(start.get("name"))
            and logs.get("decoder") == {"h264": "h264", "h265": "hevc"}[expected.codec]
            and not logs.get("decoded_size_changed")
            and bool(logs.get("renderer")) and bool(logs.get("hwdec")))


def select_transport(args):
    if args.case in PROFILE_SMOKES and not args.teardown_smoke:
        raise ValueError("V01 profiles are USB compatibility smokes, not M1/overhead cases")
    transport = CaptureTransport(args.case, args.lan_endpoint)
    if transport.is_lan:
        if args.compare_overhead or args.resume_overhead is not None or args.teardown_smoke:
            raise ValueError("LAN case B is separate from USB overhead/resume/smoke captures")
        if not args.source_server_sha256:
            raise ValueError("LAN case B requires a pinned source server matching USB case A")
    return transport


def validate_lan_capture(manifest, trace, android_trace):
    # Preserve the exact existing A/B terminal-write proof; never excuse a
    # dropped event or an interior error merely because transport is LAN.
    validation = {"valid": False}
    try:
        client = manifest["client"]
        if (client.get("complete") is not True or client.get("forced")
                or client.get("exit_code") != 0
                or client.get("android_telemetry", {}).get("complete") is not True):
            return validation
        window = overhead_window(manifest["player_events"])
        host, host_footer = trace_status(trace, "host")
        android, android_footer = trace_status(android_trace, "android")
        validation["trace_footers"] = {"host": host_footer, "android": android_footer}
        if host == "complete" and android == "invalid":
            exception = terminal_write_outside_window(manifest, trace, android_trace, window)
            if exception is not None:
                validation["terminal_write_exception"] = exception
                android = "complete"
        validation["trace_validation"] = {"host": host, "android": android}
        validation["host_window_us"] = window
        validation["valid"] = host == android == "complete"
    except (ValueError, OSError, TypeError, KeyError, AttributeError):
        pass
    return validation


def execute(args):
    from capture_host import Capture, capture_config
    transport = select_transport(args)
    smoke = args.teardown_smoke
    if smoke and (args.runs != 1 or args.compare_overhead or not args.source_server_sha256):
        raise ValueError('--teardown-smoke requires one run, a pinned source server and no --compare-overhead')
    if args.resume_overhead is not None and not args.compare_overhead:
        raise ValueError('--resume-overhead requires --compare-overhead')
    if os.name != 'nt': raise RuntimeError('Windows QPC required')
    if args.clip.stat().st_size != 33836514:
        raise RuntimeError('unexpected file size for the approved synthetic fixture')
    clip = args.clip.read_bytes()
    if hashlib.sha256(clip).hexdigest() != HASH: raise RuntimeError('not the approved fixture')
    folder = args.out.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    actual_server = args.server.read_bytes()
    server_digest = hashlib.sha256(actual_server).hexdigest()
    paired = server_mode(server_digest, args.source_server_sha256)
    compare = args.compare_overhead
    plan = run_plan(args.runs, compare)
    executable_digest = file_digest(args.exe)
    base_commit = commit_id()
    total_runs=len(plan)
    if args.resume_overhead is not None:
        fingerprint=dict(server_sha256=server_digest,exe_sha256=executable_digest,
                         clip_sha256=HASH,commit=base_commit,
                         collector_protocol=COLLECTOR_PROTOCOL,
                         argv_config=list(capture_config(args.case)),
                         telemetry_scope='host+android' if paired else 'host-only',
                         requested_pairs=args.runs,pilot=args.runs < 5)
        plan=resume_overhead(args.resume_overhead.resolve(),folder,plan,fingerprint,paired)
        print(f'Preserved and revalidated {total_runs-len(plan)} arms; {len(plan)} remain.',flush=True)
        if not plan:
            return 0
    ok, msg = preflight(str(args.adb), transport=transport)
    print(msg, flush=True)
    if not ok: return 2
    srv = LocalServer(('127.0.0.1', 0), Handler)
    srv.clip, srv.html, srv.base = clip, (HERE/'playback.html').read_bytes(), '/'+secrets.token_hex(18)+'/'
    srv.events, srv.cmd = queue.Queue(256), {'action':'idle','run':0}
    srv.max_runs = total_runs
    worker = threading.Thread(target=srv.serve_forever, daemon=True)
    worker.start()
    # Random remote port and --no-rebind: never replace someone else's tunnel.
    remote = 'tcp:'+str(30000+secrets.randbelow(16000))
    port = srv.server_port
    active = None
    bound = False
    try:
        rc, _ = dispatch(args.adb,'reverse','--no-rebind',remote,'tcp:'+str(port),transport=transport)
        if rc: raise RuntimeError('cannot create private adb reverse')
        bound = True
        url = 'http://127.0.0.1:'+remote.split(':')[1]+srv.base
        rc, out = dispatch(args.adb,'shell','am','start','-W','-a','android.intent.action.VIEW',
                           '-d',url,'-p','com.android.chrome','-f','0x10000000',
                           '--ez','create_new_tab','true',transport=transport)
        if rc or 'Error:' in out: raise RuntimeError('cannot open synthetic local page')
        deadline = time.monotonic()+42
        while True:
            x = event_until(srv,deadline)
            if not x: continue
            if x['kind']=='ready': break
            if x['kind'] in ('error','unsupported','hidden'): raise RuntimeError('fixture setup '+x['kind'])
        print('Clip loaded locally; server verified. No other screen recorded.',flush=True)
        for step in plan:
            r = step['run']
            ok, msg = preflight(str(args.adb),transport=transport)
            if not ok: raise RuntimeError(msg)
            if compare or transport.is_lan:
                if file_digest(args.exe) != executable_digest or file_digest(args.server) != server_digest:
                    raise RuntimeError('candidate or server binary changed during benchmark')
            if compare:
                prefix = folder/f'overhead-ab-{r:02d}'
                trace = prefix.with_suffix('.jsonl') if step['arm'] == 'on' else None
                android_trace = prefix.with_suffix('.android.jsonl') if trace and paired else None
                present = prefix.with_suffix('.present.jsonl')
            else:
                prefix = folder/('teardown-smoke' if smoke else (
                    f'paired-{transport.name}-{r:02d}' if paired else f'host-{transport.name}-{r:02d}'))
                trace = prefix.with_suffix('.jsonl')
                android_trace = prefix.with_suffix('.android.jsonl') if paired else None
                present = None
            capture = Capture(args.exe,args.adb,args.server,args.bin_dir,ROOT/'app/data',
                              trace,android_trace_path=android_trace,
                              present_samples_path=present,case=args.case,transport=transport)
            capture.start()
            active = capture
            time.sleep(2)
            if not active.is_alive(): raise RuntimeError('client failed to start')
            srv.cmd={'action':'play','run':r,'teardown_smoke':smoke,'quiet_after_end':paired}
            deadline=time.monotonic()+(26 if smoke else 160)
            marks=[]
            while True:
                e=event_until(srv,deadline)
                if not active.is_alive(): raise RuntimeError('client exited before clip end')
                if not e: continue
                if e['run']!=r:
                    if e['kind']=='hidden': raise RuntimeError('fixture hidden')
                    continue
                marks.append(e)
                if e['kind'] in ('start','active','static','end','blocked','error','hidden'):
                    print(f"run {r}/{total_runs} {e['kind']} {e['pos']:.3f}s",flush=True)
                if e['kind'] in ('hidden','error','unsupported','blocked','autoplay_blocked'):
                    raise RuntimeError('fixture '+e['kind'])
                if e['kind']==('settled' if paired else 'end'): break
            if paired:
                from summarize_host import verify_settle
                verify_settle(marks)
            srv.cmd={'action':'idle','run':r}
            result=active.stop();active=None
            if compare:
                manifest = dict(
                    **step, provenance='device', capture_mode='overhead-ab',
                    collector_protocol=COLLECTOR_PROTOCOL,
                    telemetry_scope='host+android' if paired else 'host-only',
                    requested_pairs=args.runs, pilot=args.runs < 5,
                    player_events=marks, client=result, server_sha256=server_digest,
                    exe_sha256=executable_digest, clip_sha256=HASH, commit=base_commit,
                    argv_config=list(capture_config(args.case)), present_samples=present.name,
                    host_trace=trace.name if trace else None,
                    android_trace=android_trace.name if android_trace else None,
                )
                complete_overhead(prefix, manifest, trace, android_trace, present)
                print('overhead arm validated', r, step['arm'], flush=True)
                continue
            manifest = {
                'player_events':marks, 'client':result, 'server_sha256':server_digest,
                'exe_sha256':executable_digest, 'clip_sha256':HASH, 'commit':base_commit,
                'collector_protocol':COLLECTOR_PROTOCOL,
                ('lan_case' if transport.is_lan else 'usb_case'):args.case,
                'transport':transport.name, 'argv_config':list(capture_config(args.case,transport)),
                'capture_mode':'teardown-smoke' if smoke else ('paired-source' if paired else 'host-only-stock')}
            if transport.is_lan:
                manifest['lan_validation'] = validate_lan_capture(manifest,trace,android_trace)
            if args.case in PROFILE_SMOKES:
                manifest['native_profile_verified'] = verified_profile(args.case, result.get('logs', {}))
            write_private_json(prefix.with_suffix('.capture.json'),manifest)
            if (result.get('forced') or result.get('exit_code')!=0
                    or result.get('complete') is not True):
                raise RuntimeError('incomplete capture; inspect the capture summary, not an M1 pass')
            if smoke:
                verify_smoke(marks,trace,android_trace,prefix,manifest)
                if manifest.get('native_profile_verified') is False:
                    raise RuntimeError('requested codec and matching actual encode/decode dimensions not verified')
                print('teardown smoke verified; NOT a full M1 measurement',flush=True)
                continue
            start=next((x for x in marks if x['kind']=='active' and 30<=x['pos']<31),None)
            stop=next((x for x in reversed(marks) if x['kind']=='sample' and 133<x['pos']<138),None)
            static=next((x for x in marks if x['kind']=='static' and 140<=x['pos']<141),None)
            if not (start and stop and static): raise RuntimeError('media-time anchors absent or late')
            dt=(stop['host_rx_us']-start['host_rx_us'])/1e6
            if abs(dt-(stop['pos']-start['pos']))>1.0: raise RuntimeError('playback discontinuity')
            if transport.is_lan:
                if not manifest['lan_validation']['valid']:
                    raise RuntimeError("LAN capture lacks valid paired telemetry; inspect capture manifest")
                if manifest['lan_validation']['host_window_us'] != [start['host_rx_us'], stop['host_rx_us']]:
                    raise ValueError("LAN fixture window validation mismatch")
            connection = 'same-LAN' if transport.is_lan else 'USB'
            case = (f'{connection} paired host+Android synthetic video; source server' if paired
                    else f'{connection} host-only synthetic video; stock server, exploratory')
            info=dict(provenance='device', case=f'{args.case}: {case}',
                      commit=base_commit, run=r,host_start_us=start['host_rx_us'],host_stop_us=stop['host_rx_us'],
                      collector_protocol=COLLECTOR_PROTOCOL)
            real=result.get('logs',{})
            for k in ('width','height','decoder','codec'):
                if real.get(k) is not None: info[k]=real[k]
            if 'decoded_size' in real:
                from summarize_host import media_dimensions
                info['width'], info['height'] = media_dimensions(real)
            actual_codec = observed_codec(real.get('decoder'))
            if actual_codec: info['codec']=actual_codec
            if info.get('decoder') and real.get('hwdec'): info['decoder']+=' / '+real['hwdec']
            meta=prefix.with_suffix('.meta.json')
            write_private_json(meta, info)
            android_args = ['--android',str(android_trace)] if paired else []
            subprocess.run([sys.executable,'-B',str(ROOT/'benchmarks/report/report.py'),str(trace),*android_args,'--metadata',str(meta),
                            '--json',str(prefix.with_suffix('.report.json')),'--csv',str(prefix.with_suffix('.report.csv'))],check=True)
            print('run validated',r,flush=True)
        return 0
    finally:
        srv.cmd={'action':'stop','run':0}
        try:
            if active: active.stop()
            time.sleep(1.3)
            if bound:
                # Do not send Back into a personal browser tab or query unrelated pages.
                # Idle page receives stop; closing the private endpoint also ends callbacks.
                rc, _ = dispatch(args.adb,'reverse','--remove',remote,transport=transport)
                if transport.is_lan and rc:
                    raise RuntimeError("LAN fixture reverse cleanup could not be confirmed")
        finally:
            srv.shutdown();srv.server_close()
        print('Fixture endpoint and this benchmark tunnel closed.',flush=True)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('adb','exe','server','bin-dir','clip','out'):
        parser.add_argument('--'+name,required=True,type=Path)
    parser.add_argument('--runs',type=int,choices=range(1,6),default=5)
    parser.add_argument('--case', choices=CASES, default='A',
                        help='A=USB H.264/60, B=same-LAN (explicit endpoint), C=software decode, D=codec, E=120 FPS cap')
    parser.add_argument('--lan-endpoint',
                        help='B only: exact private IPv4:port ADB endpoint already paired and authorized')
    parser.add_argument('--compare-overhead', action='store_true',
                        help='measure OFF/ON detailed telemetry pairs (5 default; --runs=1 pilot)')
    parser.add_argument('--resume-overhead', type=Path,
                        help='revalidate contiguous arms from an older directory; use new --out')
    parser.add_argument('--source-server-sha256', help='opt into paired traces with this exact locally built server digest')
    parser.add_argument('--teardown-smoke',action='store_true',
                        help='single paired lifecycle test on only the final 13s of the clip; not a baseline')
    try: return execute(parser.parse_args())
    except (RuntimeError,OSError,subprocess.SubprocessError,ValueError) as e:
        print('Benchmark did not complete:',str(e),file=sys.stderr)
        return 1
if __name__=='__main__': raise SystemExit(main())
