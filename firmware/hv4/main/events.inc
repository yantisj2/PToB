// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// The main thread passes evidence in the same transaction as the model.
// Only the BLE owner writes the history. USB takes one bounded copy per row.
static Event ring[64], evidence, pending_evidence;
static History counters;
static uint64_t last_sample, last_poll, observed_since;
static uint32_t prior_state, prior_failure, prior_generation;

static uint32_t bounded(uint64_t n) {
    return n > UINT32_MAX ? UINT32_MAX : uint32_t(n);
}
History history() {
    portENTER_CRITICAL(&lock);
    auto copy = counters;
    portEXIT_CRITICAL(&lock);
    return copy;
}
Event event(uint32_t sequence) {
    portENTER_CRITICAL(&lock);
    auto copy = ring[sequence % 64];
    portEXIT_CRITICAL(&lock);
    return copy.sequence == sequence ? copy : Event{};
}
static Event capture(Evidence e, uint64_t now, uint64_t pps, uint64_t rmc, uint32_t gen) {
    Event row{};
    row.at = now;
    row.generation = gen;
    row.coherent = e.coherent;
    row.rejected = e.rejected;
    row.cause = e.missing;
    row.pps_us = bounded(pps / 20);
    row.rmc_us = bounded(rmc / 20);
    row.sample_us = last_sample ? bounded(now - last_sample) : 0;
    last_sample = now;
    if (e.epoch)
        for (unsigned i=0; i+1<sizeof(row.epoch) && e.epoch[i]; ++i)
            row.epoch[i] = e.epoch[i];
    return row;
}
static void trace(uint64_t now, const gm7_source& source, bool suspended=false) {
    const uint32_t state = unsigned(owner.source_observing) | (unsigned(owner.eligible)<<1) |
        (unsigned(owner.armed)<<2) | (unsigned(owner.serving)<<3) | (unsigned(owner.failed)<<4);
    const bool reset = observed_since && observed_since != owner.source_since;
    auto row = evidence;
    uint32_t backward=0;
    row.poll_us = last_poll ? bounded(now-last_poll) : 0;
    last_poll = now;
    const bool changed = reset || state != prior_state || failure != prior_failure || suspended;
    if (changed) {
        row.lag_us = bounded(now-row.at);
        row.at = now;
        row.since = observed_since;
        row.before = prior_state;
        row.after = state;
        row.reason = owner.reason;
        row.failure = failure;
        row.blockers = owner.blockers;
        row.publications = publications;
        if (suspended) row.cause |= 1024;
        else if (reset) {
            if (row.generation != prior_generation) row.cause |= 32;
            if (row.pps_us >= 1500000) row.cause |= 64;
            if (row.rmc_us >= 2200000) row.cause |= 128;
            if (source.until_us && now >= source.until_us) row.cause |= 256;
            if (!row.cause && source.utc_available && now>=source.sampled_us &&
                owner.last_utc_at && now>=owner.last_utc_at){
                const auto utc=source.utc_us+(now-source.sampled_us);
                if(utc<owner.last_utc){
                    backward=bounded(owner.last_utc-utc);
                    row.cause=4096;
                }
            }
            if (!row.cause) row.cause = 512; // owner continuity guard
        }
    }
    portENTER_CRITICAL(&lock);
    counters.max_sample = std::max(counters.max_sample,row.sample_us);
    counters.max_poll = std::max(counters.max_poll,row.poll_us);
    if (changed && counters.total != UINT32_MAX) {
        row.sequence = ++counters.total;
        ring[row.sequence % 64] = row;
        if (reset) ++counters.resets;
        if (backward){
            ++counters.regressions;
            counters.backward_us=backward;
        }
        if ((prior_state & 8) && !(state & 8)) ++counters.losses;
    }
    portEXIT_CRITICAL(&lock);
    prior_state = state;
    prior_failure = failure;
    prior_generation = row.generation;
    observed_since = owner.source_since;
}
