"""Operator endpoint checks. MIT Jonathan Yantis."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import server
sys.path.pop(0)


class BridgeTests(unittest.TestCase):
    headers={'Host':'example.test','Origin':'https://example.test','Content-Type':'application/json'}
    body={'mode':'receive','token':'a'*32}

    def test_restricted_dispatch(self):
        with patch.object(server,'bridge_query',return_value=b'OK\n') as send:
            for body in ({},dict(self.body,mode='gm'),dict(self.body,token=''),
                         dict(self.body,role='gm'),dict(self.body,mode='announce')):
                self.assertFalse(server.switch_request(self.headers,body))
            for origin in ('','https://wrong.test','http://example.test','null'):
                self.assertFalse(server.switch_request(dict(self.headers,Origin=origin),self.body))
            send.assert_not_called()
            for role in ('receive','ptp-shadow'):
                self.assertTrue(server.switch_request(self.headers,dict(self.body,mode=role)))
            self.assertEqual(send.call_count,2)

    def test_key_denied(self):
        with patch.object(server,'bridge_query',return_value=b''):
            self.assertFalse(server.switch_request(self.headers,self.body))
