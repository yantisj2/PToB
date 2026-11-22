"""Map RP1 PIO cycle counts to host clocks from marker brackets.

Copyright (c) 2026 Jonathan Yantis. MIT. Pure arithmetic; opens no hardware.

A marker is a host request the PIO answers with its own counter. The host
knows only that the answer was taken between two of its clock reads. A direct
marker stores the token and loads the reply through the FIFO registers, so its
bracket holds two register accesses. A firmware marker has a `put` bracket,
which ends when the call that delivered the token returns, and a `wide`
bracket, which ends after the reply was fetched and matches the first
experiment. Bracket midpoints give a point estimate. The path's asymmetry is
unknown. Half the bracket is an association floor under the local affine
model, not a complete error bound: a small scatter does not establish accuracy.

PIO cycles are first mapped to CLOCK_MONOTONIC_RAW, which no servo adjusts,
over a long window. CLOCK_REALTIME minus RAW is then read from the adjacent
clock reads of the nearest few markers, because chrony slews it.
"""
import bisect

if globals().get('__package__'):
    from .program import CYCLE_NS

BRACKETS=dict(put=('rawp','rtp'),wide=('raw1','rt1'))
SECOND=1_000_000_000


def line(points):
    """Least-squares intercept and slope of [(x,y)], x and y already centred near zero."""
    n=len(points);mx=sum(p[0] for p in points)/n;my=sum(p[1] for p in points)/n
    sxx=sum((p[0]-mx)**2 for p in points)
    if not sxx:return my,0.0
    slope=sum((p[0]-mx)*(p[1]-my) for p in points)/sxx
    return my-slope*mx,slope


def phase_ns(reference,delta):
    """Signed distance of reference+delta from the nearest whole second."""
    return (reference%SECOND+delta+SECOND//2)%SECOND-SECOND//2


class Map:
    """Marker-only mapping for one unbroken counter segment."""
    def __init__(self,marks,bracket='put',map_marks=64,rt_marks=8,minimum=8,max_age_ns=5*SECOND):
        end,rt_end=BRACKETS[bracket]
        self.cycles=[m['cycle'] for m in marks]
        if any(b<=a for a,b in zip(self.cycles,self.cycles[1:])):raise ValueError('marker cycles must increase')
        # Doubled values keep half-nanosecond midpoints in exact integers.
        self.mid2=[m['raw0']+m[end] for m in marks]
        self.width=[m[end]-m['raw0'] for m in marks]
        # rt0 is read before raw0 and the closing realtime read after the raw
        # one; averaging the two pairs cancels the read-order gap.
        self.offset2=[(m['rt0']-m['raw0'])+(m[rt_end]-m[end]) for m in marks]
        self.map_marks=map_marks;self.rt_marks=rt_marks;self.minimum=minimum;self.max_age_ns=max_age_ns

    def _span(self,index,count,causal):
        if causal:return max(0,index-count),index
        low=max(0,index-count//2);high=min(len(self.cycles),low+count)
        return max(0,high-count),high

    def at(self,cycle,causal=True):
        """Estimate host time of a PIO cycle; None while the mapping is not ready.

        Causal estimates use only markers before the cycle, as a live feed
        must. Centred estimates also use markers after it, for offline replay.
        """
        index=bisect.bisect_left(self.cycles,cycle)
        low,high=self._span(index,self.map_marks,causal)
        if high-low<self.minimum:return None
        # Staleness is judged on the markers the estimate may use.
        around=(index-1,) if causal else (max(index-1,0),min(index,len(self.cycles)-1))
        nearest=min(abs(self.cycles[i]-cycle) for i in around)*CYCLE_NS
        if nearest>self.max_age_ns:return None
        reference=self.mid2[high-1]//2
        points=[((self.cycles[i]-cycle)*CYCLE_NS,(self.mid2[i]-2*reference)/2) for i in range(low,high)]
        raw_delta,rate=line(points)
        low_rt,high_rt=self._span(index,self.rt_marks,causal)
        offset_reference=self.offset2[high_rt-1]//2
        rt_points=[((self.mid2[i]-2*reference)/2-raw_delta,(self.offset2[i]-2*offset_reference)/2) for i in range(low_rt,high_rt)]
        offset_delta,slew=line(rt_points)
        return dict(raw_reference=reference,raw_delta=raw_delta,
                    rt_reference=reference+offset_reference,rt_delta=raw_delta+offset_delta,
                    rate_ppm=(rate-1)*1e6,slew_ppm=slew*1e6,markers=high-low,
                    # Identifiability limit under an affine relation, not a confidence interval.
                    half_bracket_ns=min(self.width[low:high])/2,nearest_marker_ns=nearest)


def select(marks,via):
    """Usable markers of one kind. Kinds are never mixed in one map: their biases differ."""
    return [m for m in marks if m.get('via','mailbox')==via and m.get('usable',True)]


def source(marks,markers='auto'):
    """`auto` prefers direct markers whenever the capture has any."""
    if markers=='auto':return 'direct' if select(marks,'direct') else 'mailbox'
    return markers


def maps(marks,**options):
    """One map per counter segment; estimates never cross a segment break."""
    by={}
    for mark in marks:by.setdefault(mark['segment'],[]).append(mark)
    return {segment:Map(group,**options) for segment,group in by.items()}
