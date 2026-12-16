"""Exercise the private UART selector without hardware. MIT Jonathan Yantis."""
from pathlib import Path
import json
import sys
import unittest
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import bridge_mode as bridge
sys.path.pop(0)


class RoleTests(unittest.TestCase):
    cfg=dict(device_id='0000000000000001',particle_id='test',version='0.7.0-bridge',source='hash')

    def row(self,mode,boot,**extra):
        r=dict(self.cfg,mode=mode,boot=boot,nonce='22',gm=False,target='mhat-b504e',
               count=0,ready=False,armed=False,serving=False,ble_tx=False,
               error=0,codec_fail=0,utc_traceable=False)
        r.update(extra)
        return json.dumps(r).encode()+b'\n'

    def switch(self,mode,rows):
        sent=[]
        def send(fd,data):
            sent.append(data[:4])
            return len(data)
        with patch.object(bridge.select,'select',return_value=([1],[],[])), \
             patch.object(bridge.os,'read',side_effect=rows),patch.object(bridge.os,'write',send):
            result=bridge.transition(1,self.cfg,mode)
        self.assertEqual(result['mode'],mode)
        return sent

    def test_drain_before_selection(self):
        self.assertEqual(self.switch('receive',[
            self.row('ptp-shadow','11',ready=True,count=20),self.row('ptp-shadow','11'),
            self.row('ptp-shadow','11'),self.row('select','12'),
            self.row('select','12'),self.row('receive','13')]),[b'SWP1',b'RCV1'])

    def test_passive_return(self):
        self.assertEqual(self.switch('ptp-shadow',[self.row('receive','11'),
            self.row('select','12'),self.row('ptp-shadow','12')]),[b'SWP1'])

    def test_no_activation(self):
        for mode in ('gm','announce','server',''):
            with self.assertRaises(RuntimeError):
                bridge.switch(mode)

    def test_reject_untrusted_or_active(self):
        for changes in (dict(gm=True),dict(armed=True),dict(source='other'),dict(ble_tx=True),
                        dict(device_id='a'),dict(serving=True),dict(error=1),dict(nonce='0')):
            with self.assertRaises(RuntimeError):
                self.switch('receive',[self.row('ptp-shadow','11',**changes)])
