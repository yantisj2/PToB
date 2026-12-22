"""One reviewed local maintenance action for the PToB development site.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

The trusted operator adapter owns the job, locks, archive, readback and
recovery. Browser input cannot specify a path, command, port or image.
"""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import re
import secrets
import threading
import time

ORIGIN = 'http://127.0.0.1:8350'
PORT = 8366
STAGES = ('checking', 'journal', 'draining', 'writing', 'reading', 'booting')


def serve(*, board, silicon, version, image_sha256, reviewed_action, ttl=300, result_ttl=60):
    """Offer a single trusted adapter. Keep running through client disconnects.

    reviewed_action(progress) returns a verified receipt. HT1 adapters must
    call control.update_firmware and retain its archived final journal.
    """
    if (board not in ('ht1', 't096') or not re.fullmatch('[a-f0-9]{16}', silicon)
            or silicon == '0'*16 or not re.fullmatch('[a-f0-9]{64}', image_sha256)
            or not re.fullmatch(r'\d+\.\d+\.\d+', version) or not callable(reviewed_action)):
        raise ValueError('Missing reviewed image or device')
    token = secrets.token_hex(32)
    lock = threading.Lock()
    state = dict(board=board, silicon=silicon, version=version, sha256=image_sha256,
                 stage='ready', ticket=token)
    expires = time.monotonic()+ttl

    def progress(stage):
        if stage not in STAGES:
            raise ValueError('Unknown maintenance stage')
        with lock:
            state['stage'] = stage

    def run():
        nonlocal expires
        result = 'stopped'
        try:
            r = reviewed_action(progress)
            if (r['factory'] == silicon and r['observed_binary_sha256'] == image_sha256
                    and r['new_application_readback_performed'] is True
                    and r['protected_blocks_exact'] is True and r['tail_unchanged'] is True
                    and r['free_slots'] == 16 and r['fresh_boot_verified'] is True):
                result = 'verified'
        finally:
            with lock:
                state['stage'] = result
                expires = time.monotonic()+result_ttl

    class Handler(BaseHTTPRequestHandler):
        def setup(self):
            super().setup()
            self.connection.settimeout(3)

        def log_message(self, *args):
            pass

        def respond(self):
            if (self.headers.get('Host') != f'127.0.0.1:{PORT}'
                    or self.headers.get('Origin') != ORIGIN or self.path != '/job'):
                return self.send_error(403)
            with lock:
                if self.command == 'POST':
                    if (state['stage'] != 'ready' or time.monotonic() >= expires
                            or self.headers.get('X-PToB-Review') != token
                            or self.headers.get('Content-Length', '0') != '0'
                            or 'Transfer-Encoding' in self.headers):
                        return self.send_error(409)
                    state['stage'] = 'checking'
                    threading.Thread(target=run, daemon=False).start()
                data = b'' if self.command == 'OPTIONS' else json.dumps(state).encode()
            self.send_response(200)
            self.send_header('Access-Control-Allow-Origin', ORIGIN)
            self.send_header('Access-Control-Allow-Headers', 'X-PToB-Review')
            self.send_header('Access-Control-Allow-Methods', 'GET, POST')
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(data)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(data)

        do_GET = do_POST = do_OPTIONS = respond

    with ThreadingHTTPServer(('127.0.0.1', PORT), Handler) as server:
        server.timeout = .5
        while True:
            server.handle_request()
            with lock:
                if state['stage'] not in STAGES and time.monotonic() >= expires:
                    return state['stage']
