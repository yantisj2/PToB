// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
namespace diagnostics {
using namespace hv4::diag;
static Journal journal;
[[gnu::noinline]] static void tx_report(uint64_t nonce,uint64_t now) {
    v12::frame_begin(response,nonce,ticket.issue(now),now,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);
    auto row=hv4::gm::tx_observation(0);
    const auto top=row.sequence;
    response.format("HV4_TX version=2 latest=%u residual_ns=%u estimated=1\n",
                    unsigned(top),unsigned(HV4_GM_TX_RESIDUAL_NS));
    for(unsigned i=0;i<8;++i){
        if(i)row=i<top?hv4::gm::tx_observation(top-i):hv4::gm::TxObservation{};
        response.format("HV4_TX%u seq=%u train=%u pub=%u cookie=%u event=%u channel=%u ",
            i,unsigned(row.sequence),unsigned(row.train),unsigned(row.publication),unsigned(row.cookie),
            unsigned(row.event),unsigned(row.channel));
        response.format("tick=%" PRIu64 " utc=%" PRId64 " wire=%" PRIu64 " pps=%" PRIu64 " second=%" PRId64 " ",
            row.programmed,row.utc,row.wire,row.pps,row.pps_second);
        response.format("adjust_ns=%d samples=%u ",int(row.adjustment),row.samples);
        response.format("gen=%u width=%u p0=%d p1=%d p2=%d p3=%d\n",
            unsigned(row.generation),unsigned(row.width),int(row.projection[0]),int(row.projection[1]),
            int(row.projection[2]),int(row.projection[3]));
    }
    v12::frame_submit(response);
}
static hv4::gm::PairStats pairs;
static RTC_NOINIT_ATTR Record retained[2], pending;
static Record work;
static uint32_t reset;
static unsigned next;
struct Storage {
    const esp_partition_t* part;
    bool read(unsigned i, Slot& s) {
        return i<128 && part && esp_partition_read(part,i*512,&s,512)==ESP_OK;
    }
    bool write(unsigned i, const Slot& s) {
        return i<128 && part && esp_partition_write(part,i*512,&s,512)==ESP_OK;
    }
};
static Storage flash;
static void checkpoint(uint64_t now) {
    static uint64_t due;
    if(now<due)return;
    due=now+250000;
    const auto wd=v12::fault_watchdog_status();
    work.main=wd.main_at_us;
    work.host=wd.host_at_us;
    work.at=now;
    work.watchdog=wd.mask;
    const auto h=hv4::gm::history();
    for(uint32_t i=work.stats.total;i<h.total && h.total-i<=64;++i) {
        auto e=hv4::gm::event(i+1);
        if(e.sequence && (e.cause || (e.before&8 && !(e.after&8))))work.interruption=e;
    }
    work.last=hv4::gm::event(h.total);
    work.stats={h.total,h.resets,h.losses,h.max_sample,h.max_poll};
    work.check=crc(work);
    std::memcpy(&retained[next],&work,sizeof(work));
    next^=1;
}
static void start() {
    reset=esp_reset_reason();
    const auto wd=v12::fault_watchdog_status();
    const Record* last=nullptr;
    for(auto& r:retained) if(valid(r,factory_text) && (!last || r.at>last->at))last=&r;
    bool fault=reset==ESP_RST_PANIC || reset==ESP_RST_INT_WDT || reset==ESP_RST_TASK_WDT ||
               reset==ESP_RST_WDT || (last && reset==ESP_RST_SW && wd.previous_boot==last->boot);
    if(last && fault && !valid(pending,factory_text)) {
        std::memcpy(&pending,last,sizeof(pending));
        pending.reset=reset;
        pending.watchdog|=wd.previous_mask;
        pending.check=crc(pending);
    }
    journal.appended=-1;
    auto p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_COREDUMP,"coredump");
    if(HV4_FAULT_JOURNAL && p && p->address==0x3f0000 && p->size==65536 && !p->encrypted) {
        flash.part=p;
        journal.scan(flash,factory_text,valid(pending,factory_text)?&pending:nullptr);
        if(journal.appended>=0)pending.magic=0;
    } else journal.error=5;
    retained[0].magic=0;
    retained[1].magic=0;
    work.magic=0x48563401;
    work.boot=session;
    std::memcpy(work.factory,factory_text,18);
    static_assert(sizeof(V12_BUILD_ID)==65 && sizeof(V12_SOURCE_REVISION)==41);
    std::memcpy(work.build,V12_BUILD_ID,65);
    std::memcpy(work.source,V12_SOURCE_REVISION,41);
    checkpoint(micros());
}
static void row(unsigned i,const hv4::gm::Event& e) {
    response.format("HV4_EVENT%u seq=%u at=%" PRIu64 " since=%" PRIu64
        " before=%u after=%u cause=%u blockers=%u reason=%u failure=%u pubs=%u gen=%u coherent=%u rejected=%u pps_us=%u rmc_us=%u sample_us=%u poll_us=%u lag_us=%u epoch=%s\n",
        i,unsigned(e.sequence),e.at,e.since,unsigned(e.before),unsigned(e.after),unsigned(e.cause),
        unsigned(e.blockers),unsigned(e.reason),unsigned(e.failure),unsigned(e.publications),
        unsigned(e.generation),unsigned(e.coherent),unsigned(e.rejected),unsigned(e.pps_us),
        unsigned(e.rmc_us),unsigned(e.sample_us),unsigned(e.poll_us),unsigned(e.lag_us),e.epoch[0]?e.epoch:"NONE");
}
[[gnu::noinline]] static void report(uint64_t nonce,uint64_t now,unsigned page) {
    v12::frame_begin(response,nonce,ticket.issue(now),now,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);
    const auto h=hv4::gm::history();
    const Record* r=nullptr;
    if(page==136 && valid(pending,factory_text))r=&pending;
    else if(page>=8 && page<136 && flash.read(page-8,journal.buffer) && valid(journal.buffer.record,factory_text))
        r=&journal.buffer.record;
    const auto arrival=gnss_pps::arrival();
    response.format("HV4_FAULTS pair_retries=%u pair_refused=%u pair_max_us=%u accepted_max_us=%u regressions=%u backward_us=%u ",
        unsigned(pairs.retries),unsigned(pairs.refused),unsigned(pairs.worst_us),unsigned(pairs.accepted_us),
        unsigned(h.regressions),unsigned(h.backward_us));
    response.format("rmc_lag_us=%u max_rmc_us=%u late=%u last_late_us=%u gap_us=%u late_gap_us=%u buffered=%u ",
        unsigned(arrival.lag_us),unsigned(arrival.max_us),unsigned(arrival.late),unsigned(arrival.last_late_us),
        unsigned(arrival.gap_us),unsigned(arrival.late_gap_us),unsigned(arrival.buffered));
    response.format("page=%u reset=%u total=%u resets=%u losses=%u max_sample_us=%u max_poll_us=%u blank=%u used=%u foreign=%u error=%u appended=%d pending=%u"
        " crash=%016" PRIx64 " fault_reset=%u fault_at=%" PRIu64 " main=%" PRIu64 " host=%" PRIu64 " wd=%u image=%s revision=%s\n",
        page,unsigned(reset),unsigned(h.total),unsigned(h.resets),unsigned(h.losses),unsigned(h.max_sample),unsigned(h.max_poll),
        journal.blank,journal.used,journal.foreign,journal.error,journal.appended,unsigned(valid(pending,factory_text)),
        r?r->boot:UINT64_C(0),unsigned(r?r->reset:0),r?r->at:UINT64_C(0),r?r->main:UINT64_C(0),r?r->host:UINT64_C(0),
        unsigned(r?r->watchdog:0),r?r->build:"NONE",r?r->source:"NONE");
    for(unsigned i=0;i<8;i++){
        unsigned age=8*page+i;
        if(page<8 && age<h.total)row(i,hv4::gm::event(h.total-age));
        else if(r && i<2)row(i,i?r->interruption:r->last);
        else row(i,{});
    }
    v12::frame_submit(response);
}
}
