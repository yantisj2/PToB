"""Population and stability statistics for one-second pulse series.

Copyright (c) 2026 Jonathan Yantis. MIT. Pure arithmetic.

A phase series is a list indexed by nominal second; a missing pulse is None.
Nothing is interpolated: a deviation uses only complete sample sets and
reports how many it had. Phase is in nanoseconds and tau0 is one second.
"""
import collections
import math

TAU0_NS=1_000_000_000


def summary(values,thresholds=(100,1000,2000,5000)):
    """Mean, spread and every tail of a population; exceedances are strict."""
    if not values:return dict(n=0)
    n=len(values);mean=sum(values)/n;centred=sorted(abs(v-mean) for v in values)
    def rank(q):return centred[min(n-1,math.ceil(q*n)-1)]
    return dict(n=n,mean_ns=mean,centered_sd_ns=math.sqrt(sum((v-mean)**2 for v in values)/n),
                rms_ns=math.sqrt(sum(v*v for v in values)/n),min_ns=min(values),max_ns=max(values),
                centered_abs_p50_ns=rank(.5),centered_abs_p99_ns=rank(.99),centered_abs_p999_ns=rank(.999),
                centered_abs_max_ns=centred[-1],
                centered_abs_over_ns={str(t):sum(v>t for v in centred) for t in thresholds})


def octaves(n):
    """Averaging factors 1, 2, 4, ... while at least five complete samples can remain."""
    out=[];m=1
    while 2*m+5<=n:out.append(m);m*=2
    return out


def allan(phase,factors=None):
    """Overlapping Allan deviation, dimensionless, with its sample count per tau."""
    rows=[]
    for m in factors or octaves(len(phase)):
        total=0;count=0
        for i in range(len(phase)-2*m):
            a,b,c=phase[i],phase[i+m],phase[i+2*m]
            if a is None or b is None or c is None:continue
            total+=(c-2*b+a)**2;count+=1
        if count:rows.append(dict(tau_s=m,n=count,adev=math.sqrt(total/(2*count))/(m*TAU0_NS)))
    return rows


def modified(phase,factors=None):
    """Modified Allan and time deviation; a window with any missing pulse is skipped."""
    rows=[];n=len(phase)
    for m in factors or octaves(n):
        second=[None if phase[i] is None or phase[i+m] is None or phase[i+2*m] is None
                else phase[i+2*m]-2*phase[i+m]+phase[i] for i in range(n-2*m)]
        total=0;count=0;window=0;missing=0
        for i,value in enumerate(second):
            if value is None:missing+=1
            else:window+=value
            if i>=m:
                old=second[i-m]
                if old is None:missing-=1
                else:window-=old
            if i>=m-1 and not missing:total+=window*window;count+=1
        if count:
            mdev=math.sqrt(total/(2*count))/(m*m*TAU0_NS)
            rows.append(dict(tau_s=m,n=count,mdev=mdev,tdev_ns=m*TAU0_NS*mdev/math.sqrt(3)))
    return rows


def mtie(phase,factors=None):
    """Maximum time interval error over windows with no missing pulse."""
    rows=[];n=len(phase)
    for m in factors or octaves(n):
        high=collections.deque();low=collections.deque();worst=None;count=0;last_missing=-1
        for i,value in enumerate(phase):
            if value is None:last_missing=i;high.clear();low.clear();continue
            while high and phase[high[-1]]<=value:high.pop()
            while low and phase[low[-1]]>=value:low.pop()
            high.append(i);low.append(i)
            while high[0]<i-m:high.popleft()
            while low[0]<i-m:low.popleft()
            if i-m>last_missing:
                span=phase[high[0]]-phase[low[0]];count+=1
                if worst is None or span>worst:worst=span
        if count:rows.append(dict(tau_s=m,n=count,mtie_ns=worst))
    return rows


def blocks(values,size=60):
    """Centred SD inside consecutive complete blocks: scatter without slow wander."""
    spreads=[]
    for start in range(0,len(values)-size+1,size):
        block=values[start:start+size]
        if any(v is None for v in block):continue
        mean=sum(block)/size;spreads.append(math.sqrt(sum((v-mean)**2 for v in block)/size))
    if not spreads:return dict(blocks=0,block_size=size)
    spreads.sort()
    return dict(blocks=len(spreads),block_size=size,sd_median_ns=spreads[len(spreads)//2],sd_min_ns=spreads[0],
                sd_p95_ns=spreads[min(len(spreads)-1,math.ceil(.95*len(spreads))-1)],sd_max_ns=spreads[-1])
