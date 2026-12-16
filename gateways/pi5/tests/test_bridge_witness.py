"""Synthetic witness populations. Copyright 2026 Jonathan Yantis. MIT."""
import unittest
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from bridge_witness import summarize
sys.path.pop(0)


def sample(seq, **changes):
    row = dict(schema=2,result=0,silicon='1'*16,boot='2'*16,source='3'*64,found=True,edges=seq,
               sequence=seq,enabled=True,reason=0,map_valid=True,input='BLE',root='4'*16,
               root_boot='5'*16,reference_seen=True,reference_pps=True,reference_fix=True,
               edge_epoch=1,root_epoch=2,parent='4'*16,parent_boot='5'*16,parent_epoch=2,
               train=3,applied_phase_correction_ns=0,phase_ns=-12)
    return dict(op='shadow 00000000',r=dict(row,**changes))


class Witness(unittest.TestCase):
    def result(self,*items):
        return summarize(items,'4'*16,'5'*16,0)

    def test_empty_and_missing(self):
        x=self.result(sample(2,found=False))
        self.assertEqual((x['accepted'],x['unread_or_missing'],x['populations']),(0,2,[]))

    def test_reject_and_split(self):
        x=self.result(sample(1),sample(2,input='BLE_LOCAL_HOLD'),sample(4,train=4),
                      sample(5,root_boot='7'*16),sample(6,reference_seen=False),sample(7,map_valid=False))
        self.assertEqual((x['edges'],x['accepted'],x['unread_or_missing']),(7,2,1))
        self.assertEqual(sum(x['rejected'].values()),4)
        self.assertEqual(len(x['populations']),2)
        self.assertEqual(x['populations'][0]['rms_ns'],12)
        self.assertIsNone(x['absolute_utc_error_ns'])

    def test_wrong_witness_or_cursor(self):
        for second in (sample(2,silicon='4'*16),sample(2,boot='b'*16),sample(1)):
            with self.assertRaises(ValueError):
                self.result(sample(1),second)

    def test_projection_accounted_separately(self):
        def hold(i,n,**kw):
            return sample(i,input='BLE_LOCAL_HOLD',accepted=n,edge_tick=16000000*i,
                          discipline_tick=16000000*i-160000,**kw)
        x=self.result(hold(1,10),hold(2,11),hold(3,11),hold(4,13,reference_fix=False),
                      hold(5,17),hold(6,19,root_boot='8'*16))
        self.assertEqual((x['accepted'],x['populations'],sum(x['rejected'].values())),(0,[],6))
        group,=x['projected_ble_local_hold']
        self.assertEqual((group['n'],group['adjacent_pairs'],group['advanced_pairs']),(4,2,1))
        self.assertEqual(group['max_map_age_ms'],10)
