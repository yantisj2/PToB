"""Observe SR transmitter continuity without changing radio state.
Copyright (c) 2026 Jonathan Yantis. MIT.
"""


def sample(p):
    result = {k: p[k] for k in (
        'at_us', 'boot', 'stream', 'cursor', 'pending', 'sent', 'late',
        'source_gate', 'source_epoch', 'source_event_counts', 'restart_hold_ms',
        'active', 'fault', 'error', 'tx_gate', 'tx_due_us', 'pair_age_ms',
        'last_pair_us', 'owed')}
    if 'sr_stage_us' in p:
        result['sr_stage_us'] = p['sr_stage_us']
    if 'sr_busy' in p:
        result['sr_busy'] = p['sr_busy']
    return result


def detect(a, b):
    """Compare adjacent SR polls. A SYNC in flight advances only half a pair."""
    if a['boot'] != b['boot']:
        return 'context changed'
    if b['fault'] or b['error']:
        return 'transmitter fault'
    if 'sr_busy' in a and 'sr_busy' in b and b['sr_busy'][0] > a['sr_busy'][0]:
        return 'SetTx BUSY abort'
    if (a['source_event_counts'][:2] != b['source_event_counts'][:2]
            or a['source_epoch'] != b['source_epoch'] or b['source_gate'] != 'READY'):
        return 'source interruption'
    if a['stream'] != b['stream'] or not b['requested']:
        return 'context changed'
    if b['restart_hold_ms'] > a['restart_hold_ms']:
        return 'restart hold'
    if b['late'] > a['late']:
        return 'launch deadline missed'
    if b['cursor']//2 - a['cursor']//2 > b['sent'][3] - a['sent'][3]:
        return 'retired without FOLLOW'
    if a['active'] and not b['active']:
        return 'owner stopped'
    if b['pair_age_ms'] > 8500 and b['last_pair_us']:
        return 'completed pair overdue'
    return None


def describe(a, b, initial, final):
    reason = detect(a, b)
    if not reason:
        return None
    report = dict(reason=reason, before=sample(a), after=sample(b))
    if a['boot'] == b['boot']:
        for name, index in [('launch_aborts', 9), ('busy_aborts', 10)]:
            report[name] = final['hw'][index] - initial['hw'][index]
        report['source_withdrawals'] = b['source_event_counts'][0]-a['source_event_counts'][0]
        report['source_changes'] = b['source_event_counts'][1]-a['source_event_counts'][1]
    return report


class TransmitterWatch:
    """Capture long hardware counters at baseline and on the first failure."""

    def __init__(self):
        self.previous = None
        self.hardware = None

    def observe(self, query, p):
        if p.get('schedule') != 10 or not p.get('transmitter'):
            raise ValueError('Expected an SR transmitter')
        if self.previous is None:
            self.hardware = query('lora')
            if (not p['active'] or not p['requested'] or p['restart_hold_ms']
                    or p['source_gate'] != 'READY' or p['fault'] or p['error']):
                raise ValueError('SR transmitter unavailable at baseline')
        elif detect(self.previous, p):
            return describe(self.previous, p, self.hardware, query('lora'))
        self.previous = p
        return None
