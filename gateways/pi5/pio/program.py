"""RP1 PIO input-capture program, counter arithmetic and instruction model.

Copyright (c) 2026 Jonathan Yantis. MIT. Pure arithmetic; opens no hardware.

Two state machines share one 22-word program and one synchronous enable. Both
decrement X once per exactly eight cycles on every branch, so their counters
stay equal. The PPS machine pushes X when GPIO16 is first seen high after a
low. The query machine pushes X when the host writes a token to its TX FIFO.
X is 32 bits and one tick is 40 ns at the nominal 200 MHz, so labels repeat
every 2**32 ticks (about 171.8 s). `Unwrap` extends them with host arrival time.
"""
WORDS=(0x0041,0x00c4,0x0500,0xa042,0xa0c1,0x8000,0x0087,0x0208,
       0x0049,0x00cc,0x0500,0xa042,0x0508,
       0x004e,0x8080,0xa047,0x00b3,0x030d,0xa042,0xa0c1,0x8000,0x010d)
MASK=0xffffffff
CLOCK_HZ_NOMINAL=200_000_000
CYCLE_NS=5
TICK_CYCLES=8
TICK_NS=CYCLE_NS*TICK_CYCLES
WRAP_TICKS=1<<32
PPS_START,PPS_WRAP=8,(0,12)
QUERY_START,QUERY_WRAP=13,(13,21)
# The host token must differ from X when it is consumed; X is treated as "TX
# empty". A token half a counter range from the last seen X is 85.9 s away.
TOKEN_FLIP=0x80000000


def tick(x):
    """Completed-tick label, modulo 2**32, of a pushed X."""
    return (MASK-x-1)&MASK


def event_cycle(tick_unwrapped):
    """Cycle since enable at which the pushed event was sampled."""
    return TICK_CYCLES*tick_unwrapped+1


def token_for(last_x):
    return (last_x^TOKEN_FLIP)&MASK


class Discontinuity(ValueError):
    """Counter labels cannot be extended across this host observation gap."""


class Unwrap:
    """Extend 32-bit tick labels with host time.

    Host markers are the anchors: their request time is within microseconds of
    the event. The prediction uses the nominal rate from the last anchor and
    `rate_ppm` bounds the RP1/host rate difference. An event read `latency_ns`
    or less after it happened is placed at the newest congruent tick that is
    not after its receipt. Placement is refused once the bound reaches a
    quarter of the 2**32-tick ambiguity.
    """
    def __init__(self,start_raw_ns,rate_ppm=1000,slack_ns=1_000_000):
        self.tick=0;self.raw=start_raw_ns;self.rate_ppm=rate_ppm;self.slack_ns=slack_ns

    def extend(self,x,raw_ns,latency_ns=0,anchor=False):
        gap=raw_ns-self.raw
        if gap<-self.slack_ns:raise Discontinuity('host time reversed')
        drift=(abs(gap)*self.rate_ppm//1_000_000+self.slack_ns)//TICK_NS
        late=latency_ns//TICK_NS
        if drift+late>=WRAP_TICKS//4:raise Discontinuity('observation gap exceeds the counter ambiguity margin')
        newest=self.tick+gap//TICK_NS+drift
        value=newest-((newest-tick(x))&MASK)
        if newest-value>2*drift+late:raise Discontinuity('counter label disagrees with host time')
        if anchor:self.tick=value;self.raw=raw_ns
        return value

    def rebase(self,x,raw_ns):
        """Start a new segment: the number of wraps since the last anchor is unknown."""
        predicted=self.tick+(raw_ns-self.raw)//TICK_NS
        value=predicted-((predicted-tick(x))&MASK)
        if predicted-value>WRAP_TICKS//2:value+=WRAP_TICKS
        self.tick=value;self.raw=raw_ns
        return value


def simulate(start,cycles,pin=None,tx=None,x=MASK,y=MASK):
    """Instruction/delay model of the actual words.

    `pin(cycle)` gives the sampled input level and `tx` maps a cycle to a
    token written to the TX FIFO. Returns the decrement cycles, the sampled
    event cycles, FIFO pushes, unanswered tokens and final X/Y.
    """
    pc=start;isr=osr=0;delay=0;queue=[];ticks=[];events=[];fifo=[];unanswered=[];pending=None
    tx=tx or {}
    for cycle in range(cycles):
        if cycle in tx:queue.append(tx[cycle])
        if delay:delay-=1;continue
        instr=WORDS[pc];op=instr>>13;next_pc=pc+1;delay=(instr>>8)&31
        if op==0:
            cond=(instr>>5)&7;target=instr&31
            if cond==0:take=True
            elif cond==2:take=x!=0;x=(x-1)&MASK;ticks.append(cycle)
            elif cond==4:take=y!=0;y=(y-1)&MASK
            elif cond==5:
                take=x!=y
                if pending is not None and not take:unanswered.append(pending)
                pending=None
            elif cond==6:take=bool(pin(cycle)) if pin else False
            else:raise AssertionError(cond)
            if take:next_pc=target
            if pc==1 and take:events.append(cycle)
        elif op==4:
            if instr==0x8080:
                if queue:osr=queue.pop(0);pending=(cycle,osr);events.append(cycle)
                else:osr=x
            elif instr==0x8000:fifo.append((isr,cycle))
            else:raise AssertionError(instr)
        elif op==5:
            if (instr>>3)&3:raise AssertionError(instr)
            value={1:x,2:y,7:osr}[instr&7];dest=(instr>>5)&7
            if dest==2:y=value
            elif dest==6:isr=value
            else:raise AssertionError(dest)
        else:raise AssertionError(instr)
        pc=next_pc
    return dict(ticks=ticks,events=events,fifo=fifo,unanswered=unanswered,x=x,y=y)
