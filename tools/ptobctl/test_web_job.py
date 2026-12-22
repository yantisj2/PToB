"""Loopback only. Synthetic receipt and zero device access."""
import json
from http.client import HTTPConnection
import threading
import time
import unittest
from unittest.mock import patch
import web_job


class TestJob(unittest.TestCase):
    def test_single_job(self):
        board = 'ht1'
        silicon = '0123456789abcdef'
        image = 'a'*64
        calls = []
        ready = threading.Event()
        server = web_job.ThreadingHTTPServer(('127.0.0.1', 0), web_job.BaseHTTPRequestHandler)
        port = server.server_port

        def create(addr, handler):
            server.RequestHandlerClass = handler
            ready.set()
            return server

        def action(progress):
            calls.append(1)
            progress('reading')
            return dict(factory=silicon, observed_binary_sha256=image, free_slots=16,
                        new_application_readback_performed=True, protected_blocks_exact=True,
                        tail_unchanged=True, fresh_boot_verified=True)

        def request(ticket=None, origin=web_job.ORIGIN, expected=200):
            headers = {'Origin': origin}
            if ticket:
                headers['X-PToB-Review'] = ticket
            connection = HTTPConnection('127.0.0.1', port, timeout=2)
            try:
                connection.request('POST' if ticket else 'GET', '/job', headers=headers)
                response = connection.getresponse()
                self.assertEqual(response.status, expected)
                if expected == 200:
                    return json.loads(response.read())
            finally:
                connection.close()

        with patch.object(web_job, 'PORT', port), patch.object(web_job, 'ThreadingHTTPServer', create):
            worker = threading.Thread(target=web_job.serve, kwargs=dict(
                board=board, silicon=silicon, version='0.15.470',
                image_sha256=image, reviewed_action=action, ttl=4, result_ttl=1))
            worker.start()
            self.assertTrue(ready.wait(1))
            request(origin='https://example.org', expected=403)
            ticket = request()['ticket']
            request('wrong', expected=409)
            self.assertEqual(calls, [])
            request(ticket)
            request(ticket, expected=409)
            for _ in range(20):
                if request()['stage'] == 'verified':
                    break
                time.sleep(.01)
            else:
                self.fail('No verified result')
            worker.join(3)
            self.assertFalse(worker.is_alive())
            self.assertEqual(calls, [1])
