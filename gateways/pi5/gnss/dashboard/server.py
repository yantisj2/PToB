#!/usr/bin/env python3
"""Read-only standalone GPS timing monitor. Copyright 2026 Jonathan Yantis. MIT."""

import argparse
import csv
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
import math
from pathlib import Path
import socket
import subprocess
import sys
import threading
import time
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from gnss_status import chrony_reason, pps_device
from pps_capture import timestamp

STATIC = Path(__file__).resolve().parent / 'static'
CLOCKS = Path('/run/ptob-gnss-clocks')
BENCH = Path('/run/ptob-ptp-bench.json')
LAST_BENCH = Path('/var/lib/ptob/timing-bench/latest-summary.json')
FILES = {'/': ('index.html', 'text/html'), '/style.css': ('style.css', 'text/css'),
         '/app.js': ('app.js', 'text/javascript')}


def boottime():
    return time.clock_gettime(time.CLOCK_BOOTTIME)


def load(path):
    try:
        value = json.loads(path.read_text())
        return value if isinstance(value, dict) else {}
    except (OSError, ValueError):
        return {}


def fresh(row, key, age):
    stamp = row.get(key)
    return type(stamp) in (int, float) and 0 <= boottime() - stamp <= age


def finite(value):
    return value if math.isfinite(value) else None


class Monitor:
    def __init__(self):
        self.fix = {}
        self.sky = {}
        self.rows = deque(maxlen=360)
        self.current = None
        self.last_edge = None
        self.lock = threading.Lock()

    def gpsd(self):
        while True:
            try:
                with socket.create_connection(('127.0.0.1', 2947), timeout=4) as sock, sock.makefile('rb') as stream:
                    sock.sendall(b'?WATCH={"enable":true,"json":true};\n')
                    for line in stream:
                        packet = json.loads(line)
                        if packet.get('class') == 'TPV':
                            self.fix = {'mode': packet.get('mode'), 'gnss_utc': packet.get('time'), 'at': boottime()}
                        if packet.get('class') == 'SKY' and (packet.get('satellites') or packet.get('uSat') == 0):
                            self.sky = {'visible': packet.get('nSat'), 'used': packet.get('uSat'), 'at': boottime()}
            except (OSError, ValueError):
                time.sleep(2)

    def sample(self):
        wall = time.time_ns()
        try:
            edge, seq = timestamp((pps_device() / 'assert').read_text().strip())
            pps_age = (time.time_ns() - edge) / 1e9
            edge_fresh = seq > 0 and 0 <= pps_age < 1.75
            key = (edge, seq)
            phase = (edge + 500_000_000) % 1_000_000_000 - 500_000_000 if edge_fresh else None
        except (OSError, ValueError, ArithmeticError):
            key, seq, pps_age, edge_fresh, phase = None, None, None, False, None

        sources, tracking = {}, {}
        reason = 'chrony status unavailable'
        try:
            output = subprocess.check_output(['/usr/bin/chronyc', '-n', '-c', '-m', 'sources', 'tracking'],
                                             text=True, stderr=subprocess.DEVNULL, timeout=0.45)
            for row in csv.reader(output.splitlines()):
                if len(row) == 10 and row[0] == '#' and row[2] in ('GPPS', 'NMEA'):
                    last_rx = int(row[6])
                    sources[row[2]] = {'selected': row[1] == '*', 'reach': row[5],
                                       'age_s': last_rx if last_rx < 60 else None}
                if len(row) == 14:
                    tracking = {'stratum': int(row[2]), 'leap': row[13],
                                'rms_ns': finite(float(row[6]) * 1e9), 'system_ns': finite(float(row[4]) * 1e9)}
            reason = chrony_reason(output)
        except (OSError, ValueError, subprocess.SubprocessError):
            pass

        gps = self.fix.copy() if fresh(self.fix, 'at', 4) else {}
        if fresh(self.sky, 'at', 5):
            gps.update({k: self.sky[k] for k in ('visible', 'used')})
        transfer, server, live = load(CLOCKS / 'transfer.json'), load(CLOCKS / 'server.json'), load(BENCH)
        phase_for_plot = phase if key != self.last_edge else None
        self.last_edge = key
        transfer_fresh = fresh(transfer, 'observed_boottime_s', 2) and transfer.get('running') is True
        server_fresh = fresh(server, 'observed_boottime_s', 2)
        phc = transfer.get('capture', {}) if transfer_fresh else {}
        phc_source = 'local' if transfer_fresh else None
        live = live if live.get('running') and fresh(live, 'boot_s', 4) else {}
        if live.get('role') == 'client' and live.get('peer_verified'):
            phc = {'offset_ns': live.get('residual_ns'), 'bracket_ns': live.get('bracket_ns')}
            phc_source = live.get('grandmasterIdentity')
        elif live.get('role') == 'client':
            phc = {}
            phc_source = None
        carrier = Path('/sys/class/net/eth0/carrier')
        try:
            link = carrier.read_text().strip() == '1'
        except OSError:
            link = None
        current = dict(t=wall // 1_000_000, boot_s=boottime(), phase_ns=phase, phc_ns=phc.get('offset_ns'),
                       bracket_ns=phc.get('bracket_ns'), seq=seq, pps_fresh=edge_fresh, pps_age_s=pps_age,
                       gps=gps, tracking=tracking, sources=sources, gnss_reason=reason,
                       phc_source=phc_source, tai_s=transfer.get('tai_offset_s') if transfer_fresh else live.get('tai_offset_s'),
                       ethernet_link=link, ptp_serving=server_fresh and server.get('running') is True,
                       ptp_reason=server.get('reason') if server_fresh else 'Guard observation unavailable',
                       bench_live=live, bench_last=load(LAST_BENCH))
        history = {k: current[k] for k in ('t', 'boot_s', 'phc_ns', 'phc_source', 'bracket_ns', 'seq')}
        history['phase_ns'] = phase_for_plot
        return current, history

    def collect(self):
        while True:
            started = time.monotonic()
            current, history = self.sample()
            with self.lock:
                self.rows.append(history)
                self.current = current
            time.sleep(max(0, 1 - (time.monotonic() - started)))

    def response(self):
        with self.lock:
            current = self.current if self.current and fresh(self.current, 'boot_s', 4) else None
            return {'current': current, 'rows': list(self.rows)}

    def start(self):
        for task in (self.gpsd, self.collect):
            threading.Thread(target=task, daemon=True).start()


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        route = urlsplit(self.path).path
        if not any(ipaddress.IPv4Address(self.client_address[0]) in cidr for cidr in self.server.allow):
            self.send_error(403)
            return
        if route in FILES:
            filename, mime = FILES[route]
            body = (STATIC / filename).read_bytes()
        elif route in ('/api/status', '/api/export'):
            mime = 'application/json'
            body = json.dumps(self.server.monitor.response(), allow_nan=False).encode()
        else:
            self.send_error(404)
            return
        self.send_response(200)
        for name, value in {'Content-Type': mime + '; charset=utf-8', 'Content-Length': str(len(body)),
                            'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff',
                            'Referrer-Policy': 'no-referrer',
                            'Content-Security-Policy': "default-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'"}.items():
            self.send_header(name, value)
        if route == '/api/export':
            self.send_header('Content-Disposition', 'attachment; filename="gps-timing-observations.json"')
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def log_message(self, *_args):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bind', type=ipaddress.IPv4Address, default=ipaddress.IPv4Address('127.0.0.1'))
    parser.add_argument('--port', type=int, default=8080)
    parser.add_argument('--allow', type=ipaddress.IPv4Network, action='append', default=[])
    args = parser.parse_args()
    if not args.bind.is_loopback and not args.allow:
        parser.error('a LAN bind needs explicit allowed client networks')
    monitor = Monitor()
    with ThreadingHTTPServer((str(args.bind), args.port), Handler) as server:
        server.allow = [ipaddress.IPv4Network('127.0.0.0/8'), *args.allow]
        server.monitor = monitor
        monitor.start()
        server.serve_forever()


if __name__ == '__main__':
    main()
