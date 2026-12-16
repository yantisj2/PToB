"""One-marker-ahead RP1 comparisons using only previously available anchors.

Copyright (c) 2026 Jonathan Yantis. MIT. Prediction residuals are internal
consistency checks. Absolute output accuracy and read asymmetry are unknown.
"""
from collections import deque
from .mapping import line
from .program import CYCLE_NS


def project(points, x):
    """Centered subtraction before converting to float preserves nanoseconds."""
    base=points[-1][1]
    intercept,_=line([(a-x,b-base) for a,b in points])
    return base+round(intercept)


class Predictor:
    version='causal-16-v1'

    def __init__(self, window=16, minimum=8):
        self.history=deque(maxlen=window)
        self.minimum=minimum

    def sample(self, m):
        if not all(k in m for k in ('phc0','phcp','phc1')) or not m['usable']:
            self.history.clear()
            return dict(reason='unavailable')
        a,p,b=(m['phc'+k] for k in '0p1')
        if any(v[3] for v in (a,p,b)) or not (0<a[1]<=p[1]<=b[1] and
              a[0]<=a[2]<=m['raw0']<=m['rawp']<=p[0]<=p[2]<=m['raw1']<=b[0]<=b[2]):
            self.history.clear()
            return dict(reason='read or ordering failure')
        x=m['cycle']*CYCLE_NS
        midpoint=(a[1]+p[1])//2
        raw=(m['raw0']+m['rawp'])//2
        anchors=[((v[0]+v[2])//2,v[1]) for v in (a,p,b)]
        reason='warmup'
        if self.history:
            prev=self.history[-1]
            if prev[0]!=m['segment'] or prev[1]>=x or not 0<m['raw0']-prev[-1]<=2_000_000_000:
                reason='discontinuity'
                self.history.clear()
            elif abs((midpoint-prev[2])-(raw-prev[3]))>1_000_000:
                reason='PHC step candidate'
                self.history.clear()
        result=dict(reason=reason,half_width_ns=(p[1]-a[1])/2,wide_ns=b[1]-a[1],
                    short_ns=p[1]-a[1],raw_put_ns=m['rawp']-m['raw0'],
                    raw_full_ns=m['raw1']-m['raw0'],n=len(self.history))
        if len(self.history)>=self.minimum:
            # No readings from the withheld marker enter either fit.
            direct=project([(r[1],r[2]) for r in self.history],x)
            host=project([(r[1],r[3]) for r in self.history],x)
            indirect=project([pair for r in self.history for pair in r[4]],host)
            result.update(reason=None,age_ns=m['raw0']-self.history[-1][-1])
            for key,y in (('direct',direct),('host',indirect)):
                result[key+'_ns']=y-midpoint
                result[key+'_outside_ns']=max(0,a[1]-y,y-p[1])
        self.history.append((m['segment'],x,midpoint,raw,anchors,b[2]))
        return result
