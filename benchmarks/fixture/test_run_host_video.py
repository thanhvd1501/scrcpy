"""Validate the synthetic player's event contract without touching Android."""
import http.client
import json
import queue
import threading
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch, Mock

import run_host_video as driver


class ServerPinTest(unittest.TestCase):
    def test_native_smoke_requires_real_agreeing_encoder_and_decoded_frames(self):
        args = Mock(case="V01-quality", lan_endpoint=None, teardown_smoke=False)
        with self.assertRaisesRegex(ValueError, "not M1"):
            driver.select_transport(args)
        args.teardown_smoke = True
        self.assertEqual(driver.select_transport(args).selector, ("-d",))
        import capture_host
        logs = capture_host.TechnicalLogs()
        for line in ("[server] DEBUG: Using video encoder: 'c2.qti.hevc.encoder'",
                     "DEBUG: Decoder 'video': hevc", "INFO: Renderer: direct3d11",
                     "INFO: Texture (D3D11VA): 896x1920",
                     "[server] DEBUG: Video encoder started: c2.qti.hevc.encoder at 864x1920",
                     "DEBUG: Decoded video size: 864x1920",
                     "DEBUG: Decoded video size: 3x3 private-identifier"):
            logs.feed(line)
        snapshot = logs.snapshot()
        self.assertEqual(snapshot["width"], 896)
        from summarize_host import media_dimensions
        self.assertEqual(media_dimensions(snapshot), (864, 1920))
        self.assertEqual(media_dimensions({"width": 896, "height": 1920}), (896, 1920))
        with self.assertRaisesRegex(ValueError, "invalid decoded"):
            media_dimensions(dict(snapshot, decoded_size=[900, 1920]))
        self.assertNotIn("private", str(snapshot))
        self.assertTrue(driver.verified_profile("V01-quality", snapshot))
        self.assertFalse(driver.verified_profile("V01-interactive", snapshot))
        self.assertFalse(driver.verified_profile("V01-quality", dict(snapshot, decoded_size=[896, 1920])))
        self.assertFalse(driver.verified_profile("V01-quality", dict(snapshot, encoder_start=None)))
        logs.feed("DEBUG: Decoded video size: 856x1920")
        self.assertFalse(driver.verified_profile("V01-quality", logs.snapshot()))
        with self.assertRaisesRegex(ValueError, "changed"):
            media_dimensions(logs.snapshot())

    def test_requires_explicit_nonstock_matching_hash_to_capture_android(self):
        self.assertFalse(driver.server_mode(driver.STOCK_SERVER, None))
        self.assertTrue(driver.server_mode('a' * 64, 'A' * 64))
        for actual, supplied in [(driver.STOCK_SERVER, driver.STOCK_SERVER),
                                 ('a' * 64, None), ('a' * 64, 'b' * 64),
                                 ('short', 'short')]:
            with self.assertRaises(RuntimeError):
                driver.server_mode(actual, supplied)


class OverheadPlanTest(unittest.TestCase):
    def test_quiet_teardown_is_required_only_for_new_paired_fingerprints(self):
        from summarize_host import QUIET_COLLECTOR, collector_protocol, verify_settle
        marks = self.markers()
        with self.assertRaisesRegex(ValueError, 'static dwell'):
            verify_settle(marks)
        end = marks[-1]
        settled = dict(end, kind='settled', host_rx_us=end['host_rx_us'] + 1250000,
                       browser_ms=end['browser_ms'] + 1250)
        verify_settle([*marks, settled])
        for bad in (dict(settled, run=2), dict(settled, pos=149),
                    dict(settled, browser_ms=end['browser_ms'] + 500),
                    dict(settled, host_rx_us=end['host_rx_us'] - 1)):
            with self.assertRaisesRegex(ValueError, 'static dwell'):
                verify_settle([*marks, bad])
        with self.assertRaisesRegex(ValueError, 'static dwell'):
            verify_settle([*marks, dict(end, kind='hidden'), settled])
        for same in ('split-stdio-v2', QUIET_COLLECTOR):
            self.assertEqual(collector_protocol(dict(collector_protocol=same,
                client=dict(collector_protocol=same))), same)
        with self.assertRaisesRegex(ValueError, 'inconsistent'):
            collector_protocol(dict(collector_protocol=QUIET_COLLECTOR,
                                    client=dict(collector_protocol='split-stdio-v2')))

    @staticmethod
    def markers(run=1):
        def mark(kind, pos):
            return dict(kind=kind, run=run, pos=pos, host_rx_us=1000000+pos*1000000,
                        browser_ms=100+pos*1000)
        return [mark('start', 0), mark('active', 30),
                *(mark('sample', pos) for pos in range(35, 136, 5)),
                mark('static', 140), mark('end', 150)]

    def test_alternating_pairs_and_pilot(self):
        rows = driver.run_plan(5, True)
        self.assertEqual([row['run'] for row in rows], list(range(1, 11)))
        self.assertEqual([row['arm'] for row in rows],
                         ['off','on','on','off','off','on','on','off','off','on'])
        self.assertEqual([row['pair'] for row in rows], [1,1,2,2,3,3,4,4,5,5])
        self.assertEqual([row['order'] for row in rows], [1,2]*5)
        self.assertEqual(len(driver.run_plan(1, True)), 2)
        self.assertEqual(driver.run_plan(1, False), [{'run':1}])

    def test_full_playback_window_and_stalls(self):
        self.assertEqual(driver.overhead_window(self.markers()), [31000000, 136000000])
        marks = self.markers()
        marks[-1]['pos'] = 149
        marks[-1]['host_rx_us'] = 155000000
        with self.assertRaises(ValueError):
            driver.overhead_window(marks)
        marks = self.markers()
        marks.insert(1, dict(marks[0], kind='waiting', host_rx_us=2000000, browser_ms=1100, pos=1))
        with self.assertRaisesRegex(ValueError, 'stalled'):
            driver.overhead_window(marks)

    def test_host_footer_complete_loss_and_missing(self):
        row = dict(v=1, event="present", clock="host", session=1, epoch=0,
                   t_us=123, pts_us=456, config=False)
        footer = dict(v=1, event='summary', clock='host', written=1, dropped=0)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'trace.jsonl'
            path.write_text(json.dumps(row) + '\n' + json.dumps(footer) + '\n', encoding='utf-8')
            self.assertEqual(driver.trace_status(path, 'host')[0], 'complete')
            path.write_text(json.dumps(row) + '\n' + json.dumps(dict(footer, dropped=1)) + '\n',
                            encoding='utf-8')
            self.assertEqual(driver.trace_status(path, 'host')[0], 'invalid')
            path.write_text(json.dumps(row) + '\n', encoding='utf-8')
            self.assertEqual(driver.trace_status(path, 'host'), ('invalid', None))
            self.assertEqual(driver.trace_status(None, 'host'), ('disabled', None))

    def test_completed_off_arm_and_bad_present_footer(self):
        logs = dict(width=864, height=1920, decoder='h264', hwdec='D3D11VA',
                    encoder='c2.qti.avc.encoder', renderer='direct3d11')
        client = dict(complete=True, forced=False, exit_code=0, logs=logs)
        for returncode in (0, 1):
            with self.subTest(returncode=returncode), tempfile.TemporaryDirectory() as tmp:
                prefix = Path(tmp) / 'overhead-ab-01'
                manifest = dict(run=1, provenance='device', player_events=self.markers(), client=client)
                present=prefix.with_suffix('.present.jsonl')
                self.present_fixture(present, lost=returncode)
                if returncode == 0:
                    driver.complete_overhead(prefix, manifest, None, None, present)
                else:
                    with self.assertRaisesRegex(RuntimeError, 'incomplete overhead arm'):
                        driver.complete_overhead(prefix, manifest, None, None, present)
                result = json.loads(prefix.with_suffix('.capture.json').read_text(encoding='utf-8'))
                self.assertEqual(result['valid'], returncode == 0)
                self.assertEqual(result['trace_validation'], {'host':'disabled', 'android':'disabled'})

    @staticmethod
    def present_fixture(path,lost=0):
        rows=[dict(v=1,event='present',clock='host',session=1,epoch=0,t_us=t)
              for t in (31000000,31017000,31034000)]
        rows.append(dict(v=1,event='summary',clock='host',written=3,dropped=lost))
        path.write_text('\n'.join(map(json.dumps,rows))+'\n',encoding='utf-8')

    @staticmethod
    def trace_fixture(path,clock,rows,**extra):
        footer=dict(v=1,event='summary',clock=clock,written=len(rows),dropped=0,**extra)
        path.write_text('\n'.join(map(json.dumps,[*rows,footer]))+'\n',encoding='utf-8')

    def terminal_case(self,tmp):
        host=tmp/'host.jsonl';android=tmp/'android.jsonl'
        def event(clock,kind,pts,t):
            return dict(v=1,clock=clock,event=kind,session=1,epoch=0,pts_us=pts,
                        t_us=t,bytes=12,config=False)
        h=[event('host','packet_recv',10,142000000)]
        a=[event('android','write_end',10,10),event('android','dequeue_start',11,11),
           event('android','dequeue_out',11,12),event('android','write_start',11,13),
           event('android','write_error',11,14)]
        self.trace_fixture(host,'host',h)
        self.trace_fixture(android,'android',a,write_errors=1,dequeue_errors=0)
        manifest=dict(client=dict(complete=True,forced=False,exit_code=0,
                                  android_telemetry=dict(complete=True,summary=dict(
                                      written=len(a),dropped=0,write_errors=1,dequeue_errors=0)),
                                  logs=dict(lifecycle_events=['server_video_peer_eof',
                                                              'server_screen_streaming_stopped'])),
                      player_events=self.markers())
        return manifest,host,android,h,a

    def test_only_proven_final_write_exception(self):
        with tempfile.TemporaryDirectory() as tmp:
            manifest,host,android,h,a=self.terminal_case(Path(tmp))
            self.assertIsNotNone(driver.terminal_write_outside_window(
                manifest,host,android,[31000000,136000000]))
            self.assertEqual(driver.trace_status(android,'android')[0],'invalid')
            for modifier in ('within_window','no_eof','interior','duplicate','loss','host_has_failed',
                             'preceding_success_not_received'):
                manifest,host,android,h,a=self.terminal_case(Path(tmp))
                if modifier=='within_window':
                    h[0]['t_us']=100000000
                elif modifier=='no_eof':
                    manifest['client']['logs']['lifecycle_events']=[]
                elif modifier=='interior':
                    a.append(dict(a[0],pts_us=12,t_us=15))
                elif modifier=='duplicate':
                    a.insert(3,a[2].copy())
                elif modifier=='host_has_failed':
                    h.append(dict(h[0],pts_us=11,t_us=143000000))
                elif modifier=='preceding_success_not_received':
                    # USB v2 arm 3: an earlier packet reached the host, the
                    # final successful Android write before EPIPE did not.
                    h[0]['pts_us'] = 9
                    a.insert(0, dict(a[0], pts_us=9, t_us=9))
                    manifest['client']['android_telemetry']['summary']['written'] = len(a)
                self.trace_fixture(host,'host',h)
                self.trace_fixture(android,'android',a,write_errors=1,dequeue_errors=(1 if modifier=='loss' else 0))
                self.assertIsNone(driver.terminal_write_outside_window(
                    manifest,host,android,[31000000,136000000]),modifier)

    def test_resume_preserves_contiguous_valid_arm_and_rejects_gaps(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);source=root/'old';target=root/'new'
            source.mkdir();target.mkdir()
            plan=driver.run_plan(2,True)
            fingerprint=dict(commit='pinned',server_sha256='a'*64,exe_sha256='b'*64,
                             clip_sha256='c'*64,argv_config=['-d'],telemetry_scope='host-only',
                             requested_pairs=2,pilot=True,collector_protocol=driver.COLLECTOR_PROTOCOL)
            stem,names=driver.expected_arm_files(plan[0],False)
            logs=dict(width=864,height=1920,decoder='h264',hwdec='D3D11VA',
                      encoder='c2.qti.avc.encoder',renderer='direct3d11')
            manifest=dict(**plan[0],**fingerprint,**names,capture_mode='overhead-ab',
                          provenance='device',player_events=self.markers(),
                          client=dict(complete=True,forced=False,exit_code=0,logs=logs,
                                      collector_protocol=driver.COLLECTOR_PROTOCOL))
            present=source/names['present_samples']
            self.present_fixture(present)
            driver.complete_overhead(source/stem,manifest,None,None,present)
            original=(source/(stem+'.capture.json')).read_bytes()
            remaining=driver.resume_overhead(source,target,plan,fingerprint,False)
            self.assertEqual(remaining,plan[1:])
            self.assertEqual((source/(stem+'.capture.json')).read_bytes(),original)
            self.assertEqual((target/present.name).read_bytes(),present.read_bytes())
            self.assertTrue(json.loads((target/(stem+'.capture.json')).read_text())['resumed'])
            (source/'overhead-ab-03.present.jsonl').touch()
            with self.assertRaisesRegex(ValueError,'later artifacts'):
                driver.resume_overhead(source,target,plan,fingerprint,False)
            with self.assertRaisesRegex(ValueError,'fingerprint'):
                driver.resume_overhead(source,target,plan,dict(fingerprint,commit='changed'),False)

    def test_resume_refuses_legacy_or_mixed_protocol(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);source=root/'old';target=root/'new'
            source.mkdir();target.mkdir()
            plan=driver.run_plan(1,True)
            fingerprint=dict(commit='pinned',server_sha256='a'*64,exe_sha256='b'*64,
                             clip_sha256='c'*64,argv_config=['-d'],telemetry_scope='host-only',
                             requested_pairs=1,pilot=True,collector_protocol=driver.COLLECTOR_PROTOCOL)
            stem,names=driver.expected_arm_files(plan[0],False)
            manifest=dict(**plan[0],**fingerprint,**names,capture_mode='overhead-ab',
                          provenance='device',client={})
            # Same binary/server/clip hashes do not excuse old combined pipes.
            manifest.pop('collector_protocol')
            capture=source/(stem+'.capture.json')
            capture.write_text(json.dumps(manifest),encoding='utf-8')
            with self.assertRaisesRegex(ValueError,'collector protocol mismatch'):
                driver.resume_overhead(source,target,plan,fingerprint,False)
            manifest['collector_protocol']=driver.COLLECTOR_PROTOCOL
            capture.write_text(json.dumps(manifest),encoding='utf-8')
            with self.assertRaisesRegex(ValueError,'collector protocol mismatch'):
                driver.resume_overhead(source,target,plan,fingerprint,False)
            self.assertEqual(list(target.iterdir()),[])


class LocalProtocolTest(unittest.TestCase):
    def setUp(self):
        self.server = driver.LocalServer(('127.0.0.1', 0), driver.Handler)
        self.server.base, self.server.clip = '/test/', b'mp4'
        self.server.html, self.server.cmd = b'<video>', {'action': 'idle', 'run': 0}
        self.server.events = queue.Queue(2)
        self.worker = threading.Thread(target=self.server.serve_forever)
        self.worker.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.worker.join()

    def request(self, path, data=None):
        connection = http.client.HTTPConnection('127.0.0.1', self.server.server_port, timeout=2)
        try:
            connection.request('GET' if data is None else 'POST', path,
                               None if data is None else json.dumps(data))
            response = connection.getresponse()
            return response.status, response.read()
        finally:
            connection.close()

    def test_ready_checks_clip_identity_and_media_metadata(self):
        ready = dict(kind='ready', run=0, pos=0, t_ms=10, bytes=3,
                     width=1280, height=720, duration=150)
        self.assertEqual(self.request('/test/event', {**ready, 'duration': 15})[0], 400)
        self.assertEqual(self.request('/test/event', {**ready, 'bytes': 4})[0], 400)
        self.assertEqual(self.request('/test/event', ready)[0], 200)
        event = self.server.events.get_nowait()
        self.assertEqual(event['kind'], 'ready')
        self.assertNotIn('duration', event)  # only numeric, needed marker fields retained

    def test_fixed_paths_and_valid_marker_only(self):
        self.assertEqual(self.request('/elsewhere/clip')[0], 404)
        self.assertEqual(self.request('/test/clip'), (200, b'mp4'))
        event = dict(kind='active', run=1, pos=30, t_ms=32010)
        self.assertEqual(self.request('/test/event', {**event, 'kind': 'unknown'})[0], 400)
        self.assertEqual(self.request('/test/event', {**event, 'pos': -1})[0], 400)
        self.assertEqual(self.request('/test/event', event)[0], 200)
        self.assertEqual(self.server.events.get_nowait()['browser_ms'], 32010)

    def test_overhead_ten_run_marker_limit(self):
        event = dict(kind='active', run=10, pos=30, t_ms=32010)
        self.assertEqual(self.request('/test/event', event)[0], 400)
        self.server.max_runs = 10
        self.assertEqual(self.request('/test/event', event)[0], 200)
        self.assertEqual(self.request('/test/event', {**event, 'run':11})[0], 400)


if __name__ == '__main__':
    unittest.main()
