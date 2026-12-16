"""Synthetic GPIO16 Ethernet continuity checks. Copyright 2026 Jonathan Yantis. MIT."""
from pathlib import Path
from contextlib import ExitStack
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch
from gateways.pi5.tools import clock_chain as chain


def report(n, gate=0, last=0):
    live = gate == 0
    source = dict(boot='hat', root='root', root_boot='incarnation', parent='parent',
                  epoch=7, context='local', selections=1, restarts=0, current=live,
                  periodic_sync=True, control_admitted=True, discovery_state=2, stale=False)
    origin = {k: source[k] for k in ('root', 'root_boot', 'parent', 'epoch')}
    origin.update(valid=live, last_valid_ms=(100+n if live else 100+last)*1000)
    hold = dict(active=bool(gate & 16), tracking_dip=gate == 2, hard_stops=0,
                local_only_pulses=0, limit_us=2_000_000)
    loss = dict(gate=gate, windows=8, missed=0, run=0, revoked=0, cut_short=0, hold=hold)
    rx = dict(boot='hat', source='bound', path=['parent', 'self'], clock_source=origin,
              active=True, following=True, clock_valid=live, offer_valid=int(live),
              uptime_ms=(100+n)*1000, authenticated=700+n*10, pps_loss=loss,
              error=0, receiver_error=0, capture_error=0, uart_error=0,
              age_policy=dict(limit_us=300000, sample_us=350000 if gate & 16 else 120000),
              fit=dict(age_valid=True, age_ms=350 if gate & 16 else 120))
    return dict(observed_boottime_s=100.+n, ethernet_link=True,
                chrony_boottime_s=100.+n, uart_generation=1, uart_sequence=1+n,
                pps=dict(fresh=True, present=True, pin=16, gap_interval=False,
                         skipped_edges=0, sequence=50+n, gap_count=0, sequence_breaks=0),
                receiver=dict(fresh=True, error=None, data=rx, age_s=0.25), source_status=source,
                tracking=dict(reference='PTOB', leap='Normal'),
                chain=dict(complete=live, admitted=live, pps_selected=True,
                           selected=dict(kind='#', state='*', name='PTOB', reach='377')))


def check(policy, n, s, running=True, edge=None, now=None, generation=1):
    token = chain.source_token(s, dict(generation=generation), 37)
    stamp = (500+n)*chain.NS
    return policy.check(s, token, now or 100.+n, running,
                        edge or (50+n, stamp, stamp+100_000_000))[0]


class ContinuityTests(unittest.TestCase):
    def seeded(self):
        p = chain.PPSContinuity()
        self.assertEqual(check(p, 0, report(0), running=False), 'live')
        return p

    def test_26_seconds_and_recovery(self):
        p = self.seeded()
        for n in range(1, 27):
            self.assertIn(check(p, n, report(n, (2, 16, 18)[n % 3])),
                          ('local RF tracking', 'local PPS holdover'))
        self.assertEqual(check(p, 27, report(27)), 'live')

    def test_no_extension_by_progress_or_repeated_read(self):
        p = self.seeded()
        for n in range(1, 30):
            check(p, n, report(n, 2))
            check(p, n, report(n, 2), now=100+n+.25)
        with self.assertRaisesRegex(ValueError, 'budget'):
            check(p, 30, report(30, 2))

    def test_no_bootstrap_or_restart_from_pin(self):
        for p, running in ((chain.PPSContinuity(), True), (self.seeded(), False)):
            with self.assertRaises(ValueError):
                check(p, 1, report(1, 16), running)
        with self.assertRaises(ValueError):
            check(self.seeded(), 1, report(1, 2), generation=2)

    def test_bad_edge_age_step_or_jump(self):
        for seq, tick, age in ((51, 501, 1.5), (52, 501, .1), (51, 502, .1),
                               (51, 501.001, .1), (51, 501, -.01), (50, 500, 1.6)):
            stamp = round(tick*chain.NS)
            with self.subTest(seq=seq, tick=tick, age=age), self.assertRaises(ValueError):
                check(self.seeded(), 1, report(1, 16), edge=(seq, stamp, stamp+round(age*chain.NS)))

    def test_hard_fences(self):
        for path, value in (
                ('chrony_boottime_s', 97.99), ('chrony_boottime_s', 102),
                ('uart_generation', 2), ('uart_sequence', 3), ('uart_sequence', 0),
                ('pps.fresh', False), ('pps.gap_count', 1), ('pps.skipped_edges', 1),
                ('receiver.fresh', False), ('receiver.error', 'bad UART'), ('receiver.age_s', 2.5),
                ('receiver.data.authenticated', 700), ('receiver.data.following', False),
                ('receiver.data.pps_loss.hold.active', False), ('receiver.data.pps_loss.windows', 7),
                ('receiver.data.pps_loss.hold.local_only_pulses', 1),
                ('receiver.data.pps_loss.hold.hard_stops', 1), ('receiver.data.age_policy.sample_us', 2000000),
                ('receiver.data.capture_error', 1), ('receiver.data.pps_loss.missed', 1),
                ('receiver.data.clock_source.last_valid_ms', 99999), ('receiver.data.path', ['new']),
                ('tracking.reference', 'NTP'), ('chain.pps_selected', False), ('ethernet_link', False),
                ('source_status.control_admitted', False), ('source_status.periodic_sync', False),
                ('source_status.context', 'changed'), ('source_status.restarts', 1),
                ('source_status.parent', 'other'), ('source_status.epoch', 8),
                ('source_status.root_boot', 'changed'), ('source_status.root', 'new')):
            with self.subTest(path=path), self.assertRaises(ValueError):
                s = report(1, 16)
                target = s
                *keys, name = path.split('.')
                for key in keys:
                    target = target[key]
                target[name] = value
                check(self.seeded(), 1, s)
        for gate in (1, 4, 8, 20, 24, 32, 48, 2048, 4096):
            with self.subTest(gate=gate), self.assertRaises(ValueError):
                check(self.seeded(), 1, report(1, gate))

    def test_bench_profile(self):
        pi = Path(__file__).parents[1]
        config = (pi/'config/ptp4l.conf').read_text()
        self.assertIn('BMCA noop', config.splitlines())
        self.assertIn('serve --pps-continuity', (pi/'config/ptob-ptp4l.service').read_text())
        self.assertNotIn('BMCA noop', (pi/'gnss/config/ptp4l.conf').read_text())
        self.assertNotIn('--pps-continuity', (pi/'gnss/config/ptob-gnss-ptp.service').read_text())
        chain.check_continuity_profile(config)
        with self.assertRaises(ValueError):
            chain.check_continuity_profile(config.replace('clockClass 248', 'clockClass 6'))

    def test_supervisor_keeps_qualified_child_and_stops_on_hard_failure(self):
        config = (Path(__file__).parents[1]/'config/ptp4l.conf').read_text()
        for failure in ('leap', 'transfer', 'phase', 'expired', 'identity', 'collector'):
            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as tmp, ExitStack() as ctx:
                handlers, records = {}, []
                tick = 0

                def read(path):
                    n = tick // 4
                    if str(path).endswith('transfer.json'):
                        return dict(observed_boottime_s=100+n, running=not (n == 31 and failure == 'transfer'),
                                    tai_offset_s=37, device='/dev/ptp0', generation=1)
                    s = report(n, 0 if n < 5 else 2, last=4)
                    if n == 31:
                        if failure == 'leap':
                            s['tracking']['leap'] = 'Not synchronised'
                        if failure == 'identity':
                            s['source_status']['context'] = 'changed'
                        if failure == 'collector':
                            s['observed_boottime_s'] -= 4
                        if failure == 'expired':
                            s['receiver']['data']['pps_loss']['hold']['hard_stops'] = 1
                    return s

                def edge():
                    n = tick // 4
                    stamp = (500+n)*chain.NS
                    step = 100_000 if n == 31 and failure == 'phase' else 0
                    return 50+n, stamp+step, stamp+100_000_000+tick%4*250_000_000

                def sleep(_):
                    nonlocal tick
                    tick += 1
                    if tick == 125:
                        handlers[chain.signal.SIGTERM](None, None)

                def replace(obj, key, value):
                    ctx.enter_context(patch.object(obj, key, value))

                proc = Mock()
                proc.poll.return_value = None
                launch = Mock(return_value=proc)
                replace(chain, 'STATE', Path(tmp))
                replace(chain, 'phc_device', lambda: '/dev/ptp0')
                replace(chain, 'tai_offset', lambda: 37)
                replace(chain, 'phc_observation', lambda *_: dict(offset_ns=12, bracket_ns=55))
                replace(chain, 'read_json', read)
                replace(chain, 'boottime', lambda: 100+tick/4)
                replace(chain, 'kernel_edge', edge)
                replace(chain, 'atomic_json', lambda _, r: records.append(r))
                replace(chain, 'notify', lambda *_: None)
                replace(Path, 'read_text', lambda _: config)
                replace(chain.signal, 'signal', lambda sig, cb: handlers.update({sig:cb}))
                replace(chain.time, 'sleep', sleep)
                replace(chain.subprocess, 'Popen', launch)
                replace(sys, 'argv', ['clock_chain.py', 'serve', '--pps-continuity'])
                chain.main()
                launch.assert_called_once()
                proc.terminate.assert_called_once()
                self.assertFalse(any(x['running'] for x in records[:12]))
                self.assertTrue(all(x['running'] for x in records[12:124]))
                self.assertTrue(all(x['source_mode'] == 'local RF tracking' for x in records[20:124]))
                self.assertFalse(records[124]['running'])
                self.assertEqual(records[124]['source_mode'], 'withdrawn')
