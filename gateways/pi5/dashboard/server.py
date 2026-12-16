#!/usr/bin/env python3
"""Loopback-only dashboard. Copyright 2026 Jonathan Yantis. MIT."""
import argparse
import csv
import gzip
import io
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
from pathlib import Path
import re
import time
import socket
import sqlite3
import threading
from urllib.parse import urlsplit, parse_qs
from history import read as read_history, METRICS, REPORTED_METRICS, LEGACY_REPORT_FIELDS

STATIC = Path(__file__).resolve().parent / 'static'
STATE = Path('/run/ptob-dashboard/status.json')
HISTORY = Path('/var/lib/ptob-dashboard/history.sqlite3')
CLOCK_STATE = Path('/run/ptob-clocks')
BENCH_STATE = Path('/run/ptob-ptp-bench.json')
BENCH_RESULT = Path('/var/lib/ptob-dashboard/ethernet-bench-summary.json')
COMPARISON = Path('/var/lib/ptob-dashboard/comparison')
BRIDGE = Path('/run/ptob-reverse/bridge.sock')
FILES = {'/bridge': ('bridge.html', 'text/html; charset=utf-8'),
         '/bridge.css': ('bridge.css', 'text/css; charset=utf-8'),
         '/bridge.js': ('bridge.js', 'text/javascript; charset=utf-8'),
         '/comparison': ('index.html', 'text/html; charset=utf-8'),
         '/': ('index.html', 'text/html; charset=utf-8'),
         '/diagnostics': ('diagnostics.html', 'text/html; charset=utf-8'),
         '/comparison.js': ('comparison.js', 'text/javascript; charset=utf-8'),
         '/app.js': ('app.js', 'text/javascript; charset=utf-8'),
         '/charts.js': ('charts.js', 'text/javascript; charset=utf-8'),
         '/style.css': ('style.css', 'text/css; charset=utf-8')}
HISTORY_CACHE = {}
HISTORY_LOCK = threading.Lock()


def status_freshness(data):
    """UI current-source claims use the same three-second fence as serving."""
    stamp = data.get('observed_boottime_s')
    try:
        valid = type(stamp) in (int, float) and math.isfinite(stamp)
    except OverflowError:
        valid = False
    age = time.clock_gettime(time.CLOCK_BOOTTIME)-stamp if valid else None
    stale = age is None or not 0 <= age <= 3
    data.update(sample_age_s=age, stale=stale)
    if stale:
        data['chain']['complete'] = False
        data['chain']['summary'] = 'Device observations are stale'
    return data


def clock_chain_status():
    """Read the owned guards, not just their supervisor process liveness."""
    result = {}
    for name in ('transfer', 'server'):
        try:
            row = json.loads((CLOCK_STATE / (name + '.json')).read_text())
            stamp = row.get('observed_boottime_s')
            valid = type(stamp) in (int, float) and math.isfinite(stamp)
            age = time.clock_gettime(time.CLOCK_BOOTTIME) - stamp if valid else None
            result[name] = {key: row.get(key) for key in ('running', 'ready', 'reason', 'tai_offset_s')}
            result[name].update(age_s=age, fresh=age is not None and 0 <= age <= 2)
            if result[name]['fresh']:
                result[name]['capture'] = row.get('capture')
                if name == 'server' and 'source_mode' in row:
                    for field in ('source_mode', 'local_continuity_s', 'live_guard_reason', 'edge_sequence'):
                        result[name][field] = row.get(field)
        except (OSError, ValueError, TypeError, AttributeError, OverflowError):
            result[name] = dict(fresh=False, age_s=None, reason='Guard observation unavailable')
    return result


def ethernet_bench_status():
    result = {}
    for name, path in (('live', BENCH_STATE), ('last', BENCH_RESULT)):
        try:
            data = json.loads(path.read_text())
            if not isinstance(data, dict):
                continue
            if name == 'live' and not (data.get('running') and
                                       0 <= time.clock_gettime(time.CLOCK_BOOTTIME) - data['boot_s'] <= 4):
                continue
            result[name] = data
        except (OSError, ValueError, KeyError, TypeError):
            continue
    return result


def comparison(window, export=False):
    """Read the bounded paired run without taking ownership of any clock."""
    try:
        run = json.loads((COMPARISON / 'current.json').read_text())
        run_id = run['run']
        if not isinstance(run_id, str) or not re.fullmatch(r'gps-ble-[a-f0-9]{8}', run_id):
            raise ValueError('invalid comparison run')
        with (COMPARISON / (run_id + '.jsonl')).open() as stream:
            rows = []
            for line in stream:
                if not line.endswith('\n'):
                    # The writer can still be appending the last observation.
                    break
                row = json.loads(line)
                if type(row.get('t_ms')) is int:
                    rows.append(row)
    except FileNotFoundError:
        return {'run': None, 'rows': [], 'window_s': window}
    age_s = (time.time_ns() // 1_000_000 - run['t_ms']) / 1000
    if run.get('state') in ('running', 'acquiring') and not 0 <= age_s <= 5:
        run['state'] = 'stale'
    end = rows[-1]['t_ms'] if rows else run['t_ms']
    visible = rows if export else [row for row in rows if row['t_ms'] >= end - 1000 * window]
    return {'run': run, 'rows': visible, 'window_s': window, 'end_ms': end}


def history(seconds):
    with HISTORY_LOCK:
        old = HISTORY_CACHE.get(seconds)
        if old and time.monotonic()-old[0] < 5:
            value = old[1].copy()
        else:
            value = read_history(HISTORY, seconds)
            HISTORY_CACHE[seconds] = (time.monotonic(), value.copy())
        mono = value.get('newest_mono_ms')
        value['sample_age_s'] = None if mono is None else (time.clock_gettime(time.CLOCK_BOOTTIME)*1000-mono)/1000
        return value


def accepts_gzip(header):
    """Honor an explicit gzip refusal even when a wildcard is accepted."""
    choices = {}
    for item in header.lower().split(','):
        parts = [p.strip() for p in item.split(';')]
        quality = 1.0
        for parameter in parts[1:]:
            name, _, value = parameter.partition('=')
            if name.strip() == 'q':
                try:
                    quality = float(value)
                except ValueError:
                    quality = 0
        choices[parts[0]] = quality if 0 < quality <= 1 else 0
    return choices.get('gzip', choices.get('*', 0)) > 0


def bridge_query(request):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(1)
        sock.connect(str(BRIDGE))
        sock.sendall(json.dumps(request).encode()+b'\n')
        return sock.makefile('rb').readline(32768)


def bridge_status():
    try:
        return json.loads(bridge_query({'status':True}))
    except (OSError,ValueError):
        row = json.loads((BRIDGE.parent/'bridge.json').read_text())
        if row['phase'] in ('Draining','Selecting','Starting','Blocked'):
            return dict(phase=row['phase'], mode=row['mode'], fresh=False)
        raise


def switch_request(headers, data):
    origin = urlsplit(headers.get('Origin',''))
    if (not origin.hostname or origin.netloc != headers.get('Host') or
            (origin.scheme != 'https' and not (origin.scheme == 'http' and
                 origin.hostname in ('localhost','127.0.0.1','::1'))) or
            headers.get('Content-Type') != 'application/json' or
            not isinstance(data,dict) or set(data) != {'mode','token'} or
            data['mode'] not in ('ptp-shadow','receive') or
            not re.fullmatch('[0-9a-f]{32}',str(data['token'])) or type(data['token']) is not str):
        return False
    return bridge_query(data)==b'OK\n'


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        code = 403
        try:
            n = int(self.headers.get('Content-Length',0))
            if (self.path=='/api/bridge' and 0<n<=256 and BRIDGE.is_socket() and
                    switch_request(self.headers,json.loads(self.rfile.read(n)))):
                code = 202
        except (ValueError,OSError):
            pass
        self.send_response(code)
        self.send_header('Cache-Control','no-store')
        self.send_header('Content-Length','0')
        self.end_headers()

    def do_GET(self):
        route = urlsplit(self.path).path
        code = 200
        if route=='/' and BRIDGE.is_socket():
            route='/bridge'
        if route=='/api/bridge':
            mime='application/json'
            try:
                body=json.dumps(bridge_status(), allow_nan=False).encode()
            except (OSError,ValueError,KeyError):
                code,body=503,b'{"error":"Bridge observations unavailable"}'
        elif route in ('/api/comparison', '/api/comparison/export'):
            mime = 'application/json'
            try:
                seconds = int(parse_qs(urlsplit(self.path).query).get('seconds', ['1800'])[0])
                if seconds not in (300, 900, 1800, 7200, 21600):
                    raise ValueError('unsupported comparison window')
                body = json.dumps(comparison(seconds, export=route.endswith('/export')), allow_nan=False).encode()
            except (OSError, ValueError, KeyError, TypeError):
                code, body = 503, b'{"error":"Comparison unavailable; retry shortly"}'
        elif route in ('/api/history', '/api/history/export'):
            mime = 'application/json'
            try:
                seconds = int(parse_qs(urlsplit(self.path).query).get('seconds', ['300'])[0])
                if route.endswith('/export'):
                    rows = read_history(HISTORY, seconds, export=True)
                    out = io.StringIO(newline='')
                    fields = ['at_ms', 'mono_ms', 'selected', 'receiver_boot', 'receiver_uptime_ms',
                              'lineage_schema', 'parent', 'gm_admitted', 'gm_root', 'gm_boot', 'gm_epoch', 'discovery_context',
                              'pps_sequence', 'pps_interval_ns', 'pps_gap', 'metric_schema', 'complete',
                              *LEGACY_REPORT_FIELDS,
                              'source_sample_age_s', 'source_state', 'source_poll_s', 'source_fit_samples',
                              'tracking_reference', 'tracking_mode', 'source_mode', 'timing_reason',
                              'pps_fresh', 'pps_age_s', 'pps_observed_interval_s', 'pps_skipped_edges',
                              'receiver_following', 'receiver_clock_valid', 'receiver_offer_valid',
                              *METRICS, *('reported_'+k for k in REPORTED_METRICS), 'context']
                    writer = csv.DictWriter(out, fieldnames=fields, extrasaction='ignore')
                    writer.writeheader(); writer.writerows(rows)
                    body, mime = out.getvalue().encode(), 'text/csv; charset=utf-8'
                else:
                    body = json.dumps(history(seconds), allow_nan=False).encode()
            except ValueError:
                code, body = 400, b'{"error":"Choose a supported history window"}'
            except (OSError, sqlite3.Error):
                code, body = 503, b'{"error":"History is warming up; retry in 10 seconds"}'
        elif route in ('/api/status', '/api/export'):
            try:
                data = json.loads(STATE.read_text())
                status_freshness(data)
                data['clock_chain'] = clock_chain_status()
                data['ethernet_bench'] = ethernet_bench_status()
                body = json.dumps(data, allow_nan=False).encode()
            except (OSError, ValueError, KeyError):
                code, body = 503, b'{"error":"Device observations unavailable; retry shortly"}'
            mime = 'application/json'
        elif route in FILES:
            name, mime = FILES[route]
            body = (STATIC / name).read_bytes()
        else:
            code, body, mime = 404, b'Not found', 'text/plain'
        compressed = len(body) >= 1024 and accepts_gzip(self.headers.get('Accept-Encoding', ''))
        if compressed:
            # Low compression cost on CPUs0-2; much less 2.4GHz Wi-Fi airtime
            # beside the HAT's BLE receiver. No history points are discarded.
            body = gzip.compress(body, compresslevel=1, mtime=0)
        self.send_response(code)
        for k, v in {'Content-Type': mime, 'Content-Length': str(len(body)), 'Cache-Control': 'no-store',
                     'Vary': 'Accept-Encoding',
                     'X-Content-Type-Options': 'nosniff', 'Referrer-Policy': 'no-referrer',
                     'Content-Security-Policy': "default-src 'self'; frame-ancestors 'none'; base-uri 'none'; object-src 'none'"}.items():
            self.send_header(k, v)
        if compressed:
            self.send_header('Content-Encoding', 'gzip')
        if route == '/api/export':
            self.send_header('Content-Disposition', 'attachment; filename="ptob-gateway-status.json"')
        if route == '/api/history/export' and code == 200:
            self.send_header('Content-Disposition', 'attachment; filename="ptob-timing-history.csv"')
        if route == '/api/comparison/export' and code == 200:
            self.send_header('Content-Disposition', 'attachment; filename="ptob-paired-comparison.json"')
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass  # Do not retain visitor metadata.


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--port', type=int, default=8080)
    p.add_argument('--state', type=Path, default=STATE)
    args = p.parse_args()
    STATE = args.state
    ThreadingHTTPServer(('127.0.0.1', args.port), Handler).serve_forever()
