#!/usr/bin/env python3
"""N30 ten-row CRC console parser. Import opens no hardware.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import importlib.util,re,zlib
from pathlib import Path
p=Path(__file__).resolve().parents[2]/'w12/tools/framed_console.py'
spec=importlib.util.spec_from_file_location('n30_w12_console',p);base=importlib.util.module_from_spec(spec);spec.loader.exec_module(base)
fields=base.fields;fresh_nonce=base.fresh_nonce;status_command=base.status_command

# New N30 TX-only LOGv2. The wire CRC excludes only its own field; the
# protected bytes include the leading delimiter, deterministic header, exact
# normalized payload byte length and final newline. Partial expiry is invalid.
_TX_LOG=re.compile(rb'W12_V12_LOG version=2 mode=TX capture_id=([0-9a-f]{16}) log_seq=([1-9][0-9]*) enqueue_us=([1-9][0-9]*) record_bytes=([1-9][0-9]*) record_crc32=([0-9a-f]{8}) record=(.*)\Z',re.S)
def parse_tx_log(line,capture_id=None):
 base.require(isinstance(line,bytes) and len(line)<1536,'TX LOG bounded complete bytes required')
 match=_TX_LOG.fullmatch(line);base.require(match is not None,'TX LOGv2 envelope required')
 cid,seq,enqueue,length,crc,payload=match.groups();seq,enqueue,length=int(seq),int(enqueue),int(length)
 base.require(int(cid,16)>0 and seq<2**64 and enqueue<2**64 and length==len(payload) and 0<length<1536,'TX LOG identity/length bounds')
 base.require(capture_id is None or cid.decode()==capture_id,'TX LOG capture scope changed')
 base.require(payload.endswith(b'\n') and b'\n' not in payload[:-1] and all(32<=b<127 or b==10 for b in payload),'TX LOG normalized single line required')
 base.require(payload.startswith((b'W12_G1_TX_EST ',b'W12_G1_TX_PATH ',b'N30_CARRIER ')) and payload.endswith(b' bound=UNKNOWN\n'),'TX LOG complete selected record required')
 header=line.split(b' record_crc32=',1)[0]
 base.require(zlib.crc32(b'\n'+header+b' record='+payload)==int(crc,16),'TX LOG header/payload CRC mismatch')
 return dict(capture_id=cid.decode(),log_seq=seq,enqueue_us=enqueue,record_bytes=length,record_crc32=crc.decode(),record=payload.decode().rstrip('\n'))

# Alternate frame carries logical receiver diagnostics under the same envelope.
LORA_NUMBERS={
 'CONTEXT':'source_epoch kind scale metadata_known',
 'ORIGINAL':'sequence corrected captured_tick16 capture_epoch event_local_us event_ns created_ns expires_ns map_generation map_age_us until_us age_ms assurance authority BLE_update',
 'QUALITY':'companion snapshot_age_ms received_us events time_valid known values role hop class accuracy parent_bound_ns correction_age_ms map_life_ms rate_ppb residual_ns losses recoveries link_samples link_rms_ns parent_quality_current',
 'COUNTERS':'accepted rejected replayed unmatched overflow metadata metadata_misses RXdone CRCbad malformed SPIok SPIerror invalid_capture capture_overflow map_accepted map_rejected map_soft_refused map_hard_reset',
 'HARDWARE':'requested active fault error stage opcode generation off_ack_generation off_ack SPI_retired capture_released reset_asserted capture_enclosure_ns work_max_us stack_unused heartbeat_ms RSSI_dbm SNR_quarter_db',
 'POLICY':'remaining_ms acquire_us recover_us state sampled_us UTC_us frequency_hz SF BW_hz CR preamble RX_ONLY'}
LORA_HEX='emitter emitter_boot stream root root_boot parent parent_boot'.split()
LORA_FIXED={'ORIGINAL':{'bound':'UNKNOWN','BLE_update':'0'},'COUNTERS':{'TX':'FORBIDDEN'},'HARDWARE':{'timestamp':'HARDWARE_HEADER_VALID_MAPPED','physical_bias':'UNKNOWN','durable_fault_journal':'UNAVAILABLE'},'POLICY':{'acquire_us':'0','recover_us':'0','wire':'3','schedule':'8','frequency_hz':'922400000','SF':'11','BW_hz':'500000','CR':'8','model_delay_ns':'99328000','calibration':'ENGINEERING_UNVERIFIED','preamble':'12','RX_ONLY':'1','GPS':'ABSENT','source_freshness':'UNKNOWN','uncertainty':'UNKNOWN'}}
DUAL_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_DUAL_STATE','N30_DUAL_EVENT0','N30_DUAL_EVENT1','N30_PARENT_EVENT0','N30_PARENT_EVENT1','N30_DUAL_CONTRACT','W12_V12_COMMAND','N30_UI')
RC1_ROWS=('W12_R2_STATUS','W12_V12_STATUS',*(f'N30_RC1_EVENT{i}' for i in range(4)),'N30_RC1_STATUS','N30_RC1_CONTRACT','W12_V12_COMMAND','N30_UI')
TIMING_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_TIMING_STATUS',*(f'N30_TIMING_SAMPLE{i}' for i in range(4)),'N30_TIMING_CONTRACT','W12_V12_COMMAND','N30_UI')
FINE_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_FINE_STATUS',*(f'N30_FINE_EDGE{i}' for i in range(4)),'N30_FINE_CONTRACT','W12_V12_COMMAND','N30_UI')
WINDOW_PACKET_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_WINDOW_STATUS','N30_WINDOW_PACKET','N30_WINDOW_STAMP','N30_WINDOW_BRIDGE','N30_WINDOW_PAIR','N30_WINDOW_CONTRACT','W12_V12_COMMAND','N30_UI')
WINDOW_EDGE_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_WINDOW_STATUS',*(f'N30_WINDOW_EDGE{i}' for i in range(4)),'N30_WINDOW_CONTRACT','W12_V12_COMMAND','N30_UI')
WINDOW_LATE_ROWS=('W12_R2_STATUS','W12_V12_STATUS','N30_WINDOW_STATUS',*(f'N30_WINDOW_LATE{i}' for i in range(4)),'N30_WINDOW_CONTRACT','W12_V12_COMMAND','N30_UI')
def validate_window(rows,edges=False,late=False):
 s=rows['N30_WINDOW_STATUS'];base.require(s.get('schema')=='1' and bool(base.HEX16.fullmatch(s.get('id',''))),'Window schema/id')
 for k in ('active','ready','owner_active','contained','from_origin'):base.require(s.get(k) in ('0','1'),'Window boolean '+k)
 for k in ('state','goal','selected','acked','window','reason','incarnation','hz','current_incarnation','timeout','invalid','inactive','fault','total_edges','begin_seq','seal_seq','oldest','overwritten','pending','IRQ','channels','late_mask','seen','candidates','decimated','refused','prelease','occupied','cache_overwritten','cache_missing','pair_missing','pair_ambiguous','pair_late','after','count','late_count','late_callbacks'):timing_number(s,k)
 for k in ('until_us','origin80','current80','lower80','upper80','capture_from80','seal80','armed_us'):timing_number(s,k,64)
 timing_number(s,'prearm')
 timing_number(s,'owner_error',32,True)
 base.require(0<=int(s['state'])<=5 and int(s['selected'])<=int(s['goal'])<=128 and int(s['acked'])<=int(s['selected']) and s['window']==s['selected'],'Window cohort bounds')
 base.require(int(s['count'])<=4 and int(s['total_edges'])<=64 and int(s['pending'])<=3 and int(s['IRQ'])<=3 and int(s['channels'])<=7,'Window hardware/storage bounds')
 base.require(bool(re.fullmatch('[0-9a-f]{8}',s.get('packet_crc',''))),'Window packet CRC format')
 for k,n,bits in [('pred',2,32),('succ',2,32),('pred80',2,64),('succ80',2,64),('late',8,32),('late_words',4,32),('queue',3,32)]:
  a=s.get(k,'').split('/');base.require(len(a)==n,'Window vector '+k)
  for v in a:timing_number({'v':v},'v',bits)
 words=list(map(int,s['late_words'].split('/')))
 base.require(int(s['late_mask'])==words[0] and int(s['late_count'])==sum(bin(v).count('1') for v in words) and int(s['late_callbacks'])>=int(s['late_count']),'Sticky128 late bitmap/count')
 if s['active']=='1':base.require(int(s['id'],16)>0 and s['hz']=='80000000' and int(s['incarnation'])>0 and s['incarnation']==s['current_incarnation'],'Window active counter identity')
 if late:
  count=0;after=int(s['after']);base.require(after<=128,'Late ID cursor bounds')
  for i in range(4):
   e=rows[f'N30_WINDOW_LATE{i}'];base.require(e.get('present') in ('0','1'),'Late presence')
   if e['present']=='0':continue
   base.require(i==count,'Holed late page');count+=1
   for k in ('window','sequence'):timing_number(e,k)
   ident=int(e['window']);base.require(after<ident<=128 and int(e['sequence'])>0 and words[(ident-1)//32]&(1<<((ident-1)%32)),'Late ID/bitmap/firstsequence');after=ident
  base.require(count==int(s['count']),'Late count')
 elif edges:
  count=0;after=int(s['after'])
  for i in range(4):
   e=rows[f'N30_WINDOW_EDGE{i}'];base.require(e.get('present') in ('0','1'),'Window edge presence')
   if e['present']=='0':continue
   base.require(s['ready']=='1' and i==count,'Window unready/holed edges');count+=1
   for k in ('window','n','raw32','incarnation'):timing_number(e,k)
   for k in ('raw80','tick20','seen_us'):timing_number(e,k,64)
   base.require(e['window']==s['window'] and e.get('packet_crc')==s['packet_crc'] and e['incarnation']==s['incarnation'],'Window edge identity')
   raw=int(e['raw80']);base.require(after<int(e['n'])<=int(s['seal_seq']) and e.get('kind') in ('0','1') and e.get('polarity') in ('0','1') and e.get('extended')=='1','Window edge order/polarity')
   base.require(int(s['lower80'])<=raw<=int(s['upper80']) and raw%2**32==int(e['raw32']) and int(e['tick20'])==1000000+(raw-int(s['origin80']))//4,'Window same-counter edge arithmetic');after=int(e['n'])
  base.require(count==int(s['count']),'Window edge count')
 else:
  p=rows['N30_WINDOW_PACKET'];base.require(p.get('present')==s['ready'],'Window packet readiness')
  for tag in ('STAMP','BRIDGE','PAIR'):base.require(rows['N30_WINDOW_'+tag].get('present')==p['present'],'Window metadata readiness')
  if p['present']=='1':
   for k in ('window','length','actual_length','handle','status','refusal','address_type'):timing_number(p,k)
   for k in ('callback_us','selected_us'):timing_number(p,k,64)
   base.require(int(s['armed_us'])<=int(p['callback_us'])<=int(p['selected_us']),'Window original arm/callback order')
   timing_number(p,'rssi',8,True)
   base.require(p['window']==s['window'] and p.get('crc')==s['packet_crc'] and p['length']==p['actual_length'] and int(p['length']) in (158,190),'Window complete packet identity')
   ad=p.get('ad','');base.require(bool(re.fullmatch('[0-9a-f]{'+str(2*int(p['length']))+'}',ad)) and bool(re.fullmatch('[0-9a-f]{12}',p.get('address_le',''))),'Window AD/address hex')
   data=bytes.fromhex(ad);base.require(data[:4]==bytes([len(data)-1,255,255,255]) and zlib.crc32(data)==int(p['crc'],16),'Window complete AD CRC')
   c=rows['N30_WINDOW_STAMP']
   for k in ('tick20','raw20','available20'):timing_number(c,k,64)
   for k in ('epoch','seq','coarse','enclosure_ns','fine','metadata','activity','event','channel','phy','extra_us','pdu_length','ext_header','descriptor_status'):timing_number(c,k)
   timing_number(c,'refine20',8,True)
   for k in ('actual','association','event_valid','channel_valid','calibrated','refined','reference_valid','reference_applied','pdu_known'):base.require(c.get(k) in ('0','1'),'Window stamp boolean '+k)
   base.require(c['actual']==c['association']=='1' and int(c['epoch'])>0 and int(c['seq'])>0 and int(c['event'])%16==0 and int(c['channel'])<=36,'Window deterministic capture selection')
   base.require(int(c['tick20'])>0 and int(c['available20'])>=int(c['tick20']) and int(c['raw20'])==int(c['tick20'])+(int(c['extra_us'])*20 if c['reference_applied']=='1' else 0),'Window original stamp arithmetic')
   if c['pdu_known']=='1':base.require(int(c['pdu_length'])==len(data)+1+(int(c['ext_header'])&63) and int(c['pdu_length'])<=195 and int(c['ext_header'])&192==0 and int(c['descriptor_status'])&0x603d==0,'Window retained accepted descriptor scalars')
   b=rows['N30_WINDOW_BRIDGE']
   for k in ('anchor_valid','main_valid'):base.require(b.get(k) in ('0','1'),'Window bridge boolean')
   for k in ('before20','after20','cache_us','workerA80','workerG20','workerB80','mainA80','mainG20','mainB80'):timing_number(b,k,64)
   for k in ('bt_slot','bt_hus','worker_incarnation','main_incarnation'):timing_number(b,k)
   if b['anchor_valid']=='1':base.require(0<int(b['before20'])<=int(b['after20']),'Window anchor order')
   a=rows['N30_WINDOW_PAIR'];base.require(a.get('matched') in ('0','1') and a.get('causal') in ('0','1'),'Window Pair validity')
   for k in ('root','boot'):base.require(bool(base.HEX16.fullmatch(a.get(k,''))),'Window Pair identity')
   for k in ('source','train','publication','epoch','event','channel'):timing_number(a,k)
   for k in ('local20','available20','remote_ns','created_ns','expires_ns'):timing_number(a,k,64)
   timing_number(a,'predicted_ns',64,True)
   if a['matched']=='1':base.require(a['epoch']==c['epoch'] and a['local20']==c['tick20'] and a['event']==c['event'] and a['channel']==c['channel'],'Window exact Pair join')
 contract={'observer':'PACKET_CANDIDATES_ONLY','domain':'MCPWM1_80MHZ','marker':'RW238_237','edge':'BOTH','selection':'FIRST_EVENT_AND15_ZERO','slots':'128','callback_capacity':'64','search_us':'3100_PLUS_OLD_ENCLOSURE','bridge':'SEARCH_ONLY','cursor':'NONCONSUMING','capture_between_windows':'QUIESCED','counter':'CONTINUOUS','polarity':'UNSELECTED','endpoint':'UNKNOWN','coalesced':'UNKNOWN','RF_bound':'UNKNOWN','UTC_bound':'UNKNOWN','clock_update':'NONE','production':'GPTIMER20','offset':'LEGACY_ONLY','PDU':'ORIGINAL_LOADED_SCALARS_ONLY','flags':'UNKNOWN','late':'FIRST_SEQUENCE_STICKY128'}
 if rows['N30_WINDOW_CONTRACT'].get('production')=='MCPWM1_20':contract.update(production='MCPWM1_20',offset='FINE_SPECIFIC')
 for k,v in contract.items():base.require(rows['N30_WINDOW_CONTRACT'].get(k)==v,'Window contract '+k)
def validate_fine(rows):
 s=rows['N30_FINE_STATUS'];base.require(s.get('schema')=='1' and bool(base.HEX16.fullmatch(s.get('id',''))),'Fine schema/id')
 for key in ('every','seen','RX','TX','sampled','overwritten','oldest','after','count','incarnation','hz','current','timeout','invalid','poll_max','cycles_max','service_max_us','first32','latest32','wraps','callbacks','budget_refused','expired_refused','inactive_callbacks','rx_out','tx_out','rx_in','tx_in','OE','channels','IRQ'):timing_number(s,key)
 for key in ('until_us','latest80','first_us','last_us'):timing_number(s,key,64)
 timing_number(s,'error',32,True)
 for key in ('active','pins','released','contained'):base.require(s.get(key) in ('0','1'),'Fine boolean '+key)
 base.require(int(s['OE'])<=3 and int(s['channels'])<=7 and int(s['IRQ'])<=3,'Fine hardware masks')
 base.require(int(s['every'])<=64 and int(s['count'])<=4 and int(s['RX'])+int(s['TX'])==int(s['seen']) and int(s['sampled'])<=int(s['seen']),'Fine bounds/counters')
 if s['active']=='1':base.require(s['hz']=='80000000' and s['error']=='0' and int(s['current'])>=2 and int(s['incarnation'])>0,'Fine active latch/domain')
 mode=s.get('mode')
 if mode is not None:
  base.require(mode in ('NATIVE_SIGNAL','NATIVE_RW_SIGNAL','SYNTHETIC_GPIO','CURRENT_ONLY') and s.get('start_mode') in ('NATIVE_SIGNAL','NATIVE_RW_SIGNAL','SYNTHETIC_GPIO','CURRENT_ONLY'),'Fine provenance mode')
  for key in ('probe_spacing_ms','probe_goal','attempted','issued0','issued1','rise0','fall0','rise1','fall1','initial_low','verified_levels','input_levels','level_poll_max','start_reads','start_timeouts','start_poll_max','start_cycles_max'):timing_number(s,key)
  for key in ('last_issue_us','stopped_us','quiet_us'):timing_number(s,key,64)
  base.require(all(int(s[k])<=3 for k in ('initial_low','verified_levels','input_levels')) and int(s['level_poll_max'])<=128,'Probe level masks/polls')
  base.require(int(s['issued0'])==int(s['rise0'])+int(s['fall0']) and int(s['issued1'])==int(s['rise1'])+int(s['fall1']) and int(s['attempted'])>=int(s['issued0'])+int(s['issued1']),'Probe issued/polarity counts')
  if mode=='SYNTHETIC_GPIO':
   base.require(s['pins']=='1' and s['every']=='1' and 50<=int(s['probe_spacing_ms'])<=1000 and 4<=int(s['probe_goal'])<=24 and int(s['probe_goal'])%4==0 and int(s['attempted'])<=int(s['probe_goal']),'Probe fixed bounded pattern')
  else:base.require(all(s[k]=='0' for k in ('probe_spacing_ms','probe_goal','attempted','issued0','issued1','initial_low','verified_levels','last_issue_us','stopped_us','quiet_us')),'Nonprobe carries synthetic intent')
 count=0;last=int(s['after'])
 for i in range(4):
  r=rows[f'N30_FINE_EDGE{i}'];base.require(r.get('present') in ('0','1'),'Fine edge presence')
  if r['present']=='0':continue
  base.require(i==count,'Fine batch hole');count+=1
  for key in ('n','raw32','incarnation'):timing_number(r,key)
  for key in ('raw80','tick20','seen_us'):timing_number(r,key,64)
  for key in ('kind','extended'):base.require(r.get(key) in ('0','1'),'Fine edge boolean '+key)
  base.require(r.get('polarity') in ('0','1','2') and r.get('association')=='UNESTABLISHED','Fine polarity/association')
  base.require(last<int(r['n'])<=int(s['sampled']) and r['incarnation']==s['incarnation'],'Fine cursor/incarnation');last=int(r['n'])
  if mode is not None:base.require(r.get('provenance')==mode,'Edge immutable provenance')
  if r['extended']=='1':base.require(int(r['raw80'])%2**32==int(r['raw32']) and int(r['tick20'])>=1000000,'Fine raw counter identity')
 base.require(count==int(s['count']),'Fine count')
 contract={'observer':'RAW_ONLY','domain':'MCPWM1_80MHZ','RX':'SYNCFOUND_230','TX':'PKT_TX_ON_235','CURRENT':'CH2_SW128','capture_channels':'0/1/2','edge':'RISING_AND_FALLING','endpoint':'UNKNOWN','coalesced':'UNKNOWN','packet_association':'NONE','RF_bound':'UNKNOWN','UTC_bound':'UNKNOWN','clock_update':'NONE','production':'GPTIMER20','offset':'LEGACY_ONLY'}
 if mode=='SYNTHETIC_GPIO':contract.update(RX='GPIO4_SYNTHETIC',TX='GPIO5_SYNTHETIC')
 if mode=='NATIVE_RW_SIGNAL':contract.update(RX='RW_RX_ON_238',TX='RW_TX_ON_237')
 if rows['N30_FINE_CONTRACT'].get('backend')=='1':
  base.require(mode=='NATIVE_RW_SIGNAL','Fine backend requires fixed RW provenance')
  contract.update(observer='RAW_AND_G1',packet_association='EMPIRICAL_CLASS_UNIQUE_FALL',clock_update='G1_RX',production='MCPWM1_20',offset='FINE_SPECIFIC')
  base.require(rows['N30_FINE_CONTRACT'].get('phase80')=='125440','Fine empirical phase convention')
  for key in ('claimed','callback_history','callback_overwritten','late','receiver_fault','receive_calls','pending_calls','missing_calls','ambiguous_calls','unsupported_calls'):timing_number(rows['N30_FINE_CONTRACT'],key)
  for key in ('fall80','stamp20','available20'):timing_number(rows['N30_FINE_CONTRACT'],key,64)
 if mode is not None:contract.update(provenance=mode,expected='SYNTHETIC_VERIFIED_PAD_TRANSITIONS_ONLY' if mode=='SYNTHETIC_GPIO' else 'NONE')
 for key,value in contract.items():base.require(rows['N30_FINE_CONTRACT'].get(key)==value,'Fine contract '+key)

def timing_number(row,key,bits=32,signed=False):
 value=row.get(key,'');base.require(bool(re.fullmatch(r'-?(?:0|[1-9][0-9]*)' if signed else r'(?:0|[1-9][0-9]*)',value)),'Invalid timing number: '+key)
 n=int(value);base.require(-(2**(bits-1))<=n<2**(bits-1) if signed else 0<=n<2**bits,'Timing number range: '+key);return n
def ble_refusal_name(refusal):
 reasons=((1,'DISABLED'),(2,'FAULT'),(4,'MODE_DRAIN'),(32,'STALE_SNAPSHOT'),(2048,'RETAINED_HOLD'),
          (64,'COARSE_PERMISSION'),(128,'CORRECTED_PERMISSION'),(256,'REPLAY_CONTEXT'),(16,'NO_CONTEXT'),
          (8,'NO_CURRENT_FOLLOW'),(512,'RAW_QUALITY'),(1024,'QUALITY_FORECAST'))
 return next((name for bit,name in reasons if refusal&bit),'READY')

def validate_rc1(rows):
 status=rows['N30_RC1_STATUS'];contract=rows['N30_RC1_CONTRACT']
 base.require(status.get('schema')=='1' and contract==dict(capacity='32',batch='4',observer='RC1_QUALIFICATION_EDGE',clock_update='NONE'),'RC1 schema/contract')
 after,cursor,losses,overwritten,lost=(timing_number(status,k) for k in ('after','next','losses','overwritten','lost'))
 base.require(overwritten==max(0,losses-32) and lost==max(0,overwritten-after),'RC1 overwrite accounting')
 expected=list(range(max(after,overwritten)+1,min(losses,max(after,overwritten)+4)+1))
 for i in range(4):
  row=rows[f'N30_RC1_EVENT{i}']
  if i>=len(expected):
   base.require(row=={'valid':'0'},'RC1 empty event');continue
  base.require(row.get('valid')=='1' and timing_number(row,'seq')==expected[i],'RC1 loss sequence')
  mask=timing_number(row,'refusal',12)
  base.require(mask and row.get('why')==ble_refusal_name(mask),'RC1 refusal reason')
  for key in ('peer','peer_boot','root','root_boot'):
   base.require(base.HEX16.fullmatch(row.get(key,'')),'RC1 route identity')
  for key in ('source_epoch','capture_epoch','train','observed_epoch','pa_since_map','drops','missed','ambiguous'):timing_number(row,key)
  for key in ('at_us','good_us','owner_us','map_us'):timing_number(row,key,64)
  for name in ('good_deadlines','loss_deadlines'):
   values=row.get(name,'').split('/')
   base.require(len(values)==5,'RC1 deadline vector')
   for value in values:timing_number({'deadline':value},'deadline',64)
  for key in ('synced','bound','same_rx'):base.require(row.get(key) in ('0','1'),'RC1 flags')
  rx={k:timing_number(row,k) for k in ('publication','reports','authenticated','stamped','carriers','pairs','permission_only','clock_refused','finalize_failed')}
  if row['same_rx']=='1':
   base.require(row['bound']=='1' and row['capture_epoch']==row['observed_epoch']!='0','RC1 evidence scope')
   base.require(rx['reports']>=rx['authenticated']>=max(rx['stamped'],rx['carriers']) and rx['carriers']>=rx['pairs']>=max(rx['permission_only'],rx['clock_refused'],rx['finalize_failed']),'RC1 receive stages')
  else:base.require(not any(rx.values()) and row['map_us']==row['pa_since_map']=='0','RC1 out-of-scope activity')
 base.require(cursor==(expected[-1] if expected else after),'RC1 next cursor')

def validate_dual(rows,max_depth):
 s=rows['N30_DUAL_STATE'];k=rows['N30_DUAL_CONTRACT']
 for key in ('schema','epoch','publication','quality_scope','refusal','remaining_us','first_reason','first_refusal','first_epoch','first_publication'):timing_number(s,key)
 for key in ('sampled_us','observed_us','since_us','max_gap_us','first_problem_us'):timing_number(s,key,64)
 for key in ('root','boot','origin','first_root','first_boot'):base.require(bool(base.HEX16.fullmatch(s.get(key,''))),'Dual source identity '+key)
 for key in ('qualified','presentation','lora_latched','main_observer'):base.require(s.get(key) in ('0','1'),'Dual source boolean '+key)
 refusal=int(s['refusal'])
 base.require(s['schema'] in ('1','2','3') and s.get('why')==ble_refusal_name(refusal) and refusal&~4095==0 and int(s['first_refusal'])&~4095==0,'Dual refusal/schema')
 base.require(0<=int(s['first_reason'])<=7 and int(s['remaining_us'])<=30000000,'Dual reason/dwell')
 for key,value in dict(schema=s['schema'],observer='MAIN_OWNER',authority='UNCHANGED',source_records='8',parent_records='8',batch='2',nonconsuming='1',dwell_us='30000000',first_problem='RETAINED_FOR_BOOT').items():base.require(k.get(key)==value,'Dual contract '+key)
 if s['schema'] in ('2','3'):
  base.require(timing_number(s,'permission_gap_us',64)<(1500000 if s['schema']=='3' else 250000),'Bounded permission pause')
  for key,value in dict(permission_gap_us='1500000' if s['schema']=='3' else '250000',gap_credit='PAUSED',output_permission='UNCHANGED').items():base.require(k.get(key)==value,'Dual pause contract '+key)
 for key in ('after','next','sequence','overwritten','losses','scope_changes','observation_gaps','backwards','parent_after','parent_next','parent_lost'):timing_number(k,key)
 base.require(int(k['overwritten'])==max(0,int(k['sequence'])-8),'Dual journal coverage')
 cursor=int(k['after']);parent=int(k['parent_after']);lost=0
 for family in ('DUAL','PARENT'):
  hole=False
  for i in range(2):
   r=rows[f'N30_{family}_EVENT{i}'];base.require(r.get('valid') in ('0','1'),'Dual event validity')
   if r['valid']=='0':hole=True;continue
   base.require(not hole,'Dual event batch hole')
   n=timing_number(r,'seq');timing_number(r,'at_us',64);reason=timing_number(r,'reason')
   if family=='DUAL':
    base.require(cursor<n<=int(k['sequence']) and 1<=reason<=7,'Dual source event ordering/reason');cursor=n
    for key in ('root','boot','origin'):base.require(bool(base.HEX16.fullmatch(r.get(key,''))),'Dual event identity '+key)
    for key in ('epoch','publication','quality_scope','refusal'):timing_number(r,key)
    timing_number(r,'since_us',64)
    base.require(int(r['refusal'])&~4095==0 and r.get('qualified') in ('0','1') and r.get('lora_latched') in ('0','1'),'Dual source event flags')
   else:
    base.require(parent<n and reason<=19,'Parent event ordering/reason');base.require(r.get('why')==('SCOPE_CHANGE','STARTUP','HOLD_GM','RECOVER_GM','RETURN_GM','LINK_POOR','CLOCK_UNAVAILABLE','CLOCK_STEP','SOURCE_CHANGE','REPLAY_EXPIRED','ROOT_HINT','MANUAL_PARENT','RELAY_ONLY','STOP','BEST_CANDIDATE','LOCK_TRIAL_EXPIRED','PERMISSION_GAP','REPLAY_CONTEXT','SUCCESSOR','PACKET_SCOPE')[reason],'Parent reason label');lost+=n-parent-1;parent=n
    base.require(r.get('poor') in ('0','1') and timing_number(r,'decision',8)<=11,'Parent decision flags')
    for key in ('score','best'):timing_number(r,key,16,True)
    for prefix in ('from','to'):
     for key in ('peer','boot','root'):base.require(bool(base.HEX16.fullmatch(r.get(prefix+'_'+key,''))),'Parent event identity')
     for key in ('epoch','train'):timing_number(r,prefix+'_'+key)
     base.require(timing_number(r,prefix+'_depth',8)<=max_depth,'Parent path depth')
    base.require(bool(base.HEX16.fullmatch(r.get('to_root_boot',''))),'Parent root boot')
 base.require(cursor==int(k['next']) and parent==int(k['parent_next']) and lost==int(k['parent_lost']),'Dual nonconsuming cursor/loss accounting')

def validate_timing(rows):
 s=rows['N30_TIMING_STATUS'];base.require(s.get('schema')=='1' and bool(base.HEX16.fullmatch(s.get('id',''))),'Timing schema/id')
 for key in ('every','seen','sampled','matched','overwritten','pair_missing','oldest','after','count'):timing_number(s,key)
 for key in ('active','queued'):timing_number(s,key,8)
 timing_number(s,'until_us',64)
 base.require(int(s['active'])<=1 and int(s['queued'])<=16 and int(s['count'])<=4 and int(s['every'])<=64,'Timing configuration bounds')
 count=0;last=int(s['after'])
 for i in range(4):
  r=rows[f'N30_TIMING_SAMPLE{i}'];base.require(r.get('valid') in ('0','1'),'Timing validity')
  if r['valid']=='0':continue
  base.require(i==count,'Timing batch has a hole');count+=1
  for key in ('n','epoch','seq','coarse','bt_slot','bt_hus','enclosure_ns','source','train','publication'):timing_number(r,key)
  for key in ('received_us','local20','available20','before20','after20','remote_ns','corrected20','created_ns','expires_ns'):timing_number(r,key,64)
  timing_number(r,'predicted_ns',64,True)
  for key in ('fine','event','raw_metadata'):timing_number(r,key,16)
  for key in ('channel','phy','extra_us'):timing_number(r,key,8)
  for key in ('refine20','rssi'):timing_number(r,key,8,True)
  for key in ('refined','matched','causal','associated'):base.require(r.get(key) in ('0','1'),'Timing boolean: '+key)
  for key in ('root','boot'):base.require(bool(base.HEX16.fullmatch(r.get(key,''))),'Timing identity: '+key)
  base.require(int(r['n'])>last and int(r['n'])<=int(s['sampled']),'Timing cursor/order');last=int(r['n'])
  base.require(0<int(r['local20'])<=int(r['available20']) and 0<int(r['before20'])<=int(r['after20']),'Timing timestamp order')
  base.require(int(r['bt_hus'])<=624 and int(r['coarse'])<2**28 and int(r['bt_slot'])<2**28 and (int(r['fine'])&1023)<=624 and (int(r['channel'])<=36 or r['channel']=='255'),'Timing descriptor range')
  if 'delivered20' in r:timing_number(r,'delivered20',64)
  if r['matched']=='1':base.require(int(r['corrected20'])>=int(r.get('delivered20',r['available20']))>0 and int(r['created_ns'])<=int(r['remote_ns'])<int(r['expires_ns']),'Timing correction causality/envelope')
  base.require(r['matched']=='1' or (r['causal']=='0' and r['remote_ns']=='0'),'Unmatched timing sample supplied a correction')
 base.require(count==int(s['count']),'Timing batch count')
 contract={'observer':'WORKER_ONLY','cursor':'NONCONSUMING','records':'16','batch':'4','max_ms':'600000','timestamp':'DESCRIPTOR_500NS_TO_TIMER_50NS','RF_bias':'UNKNOWN','UTC_bound':'UNKNOWN','clock_update':'NONE'}
 for key,value in contract.items():base.require(rows['N30_TIMING_CONTRACT'].get(key)==value,'Timing contract: '+key)
def validate_lora(rows,require_map_classification=False):
 base.require(rows['N30_LORA_HARDWARE'].get('timestamp') in ('HARDWARE_HEADER_VALID_MAPPED','HARDWARE_HEADER_VALID_NATIVE80'),'LoRa hardware capture coordinate required')
 h=rows['N30_LORA_HARDWARE']
 p=rows['N30_LORA_POLICY']
 probe_keys=[key for key in p if re.fullmatch(r'rx[0-9]+_v[0-9]+',key)]
 if 'rx_probe' in p or probe_keys:
  base.require(p.get('rx_probe')=='RAW80_HEADER_DONE_STATUS5_V1' and set(probe_keys)=={'rx24_v1','rx32_v1','rx112_v1'},'Unknown/incomplete raw RX probe contract')
  for size in (24,32,112):
   key=f'rx{size}_v1';raw=p[key];values=raw.split('/')
   base.require(f'rx{size}_probe' not in p,'Ambiguous raw RX probe fields')
   base.require(len(values)==8 and re.fullmatch(r'[0-9a-f]{10}',values[-1]) is not None,'Raw RX probe V1 fixed8/status5 encoding')
   names=('count','epoch','tick16','header80','done80','span80','span_valid');probe=dict(zip(names,values))
   for name in names:timing_number(probe,name,64 if name in ('epoch','tick16') else 32)
   base.require(probe['span_valid'] in ('0','1'),'Raw RX probe span validity')
   if probe['span_valid']=='1':
    base.require(int(probe['count'])>0 and int(probe['epoch'])>0 and int(probe['tick16'])>0 and 0<int(probe['span80'])<=80000000 and ((int(probe['done80'])-int(probe['header80']))&0xffffffff)==int(probe['span80']),'Raw RX probe capture/span consistency')
   probe['status_bytes']=[int(values[-1][i:i+2],16) for i in range(0,10,2)]
   p[f'rx{size}_probe']=probe # Preserve original raw vector alongside expansion.
 if 'current_rc' in h:
  timing_number(h,'current_rc',32,True);timing_number(h,'current_reason',8)
  for key in ('current_raw','current_prev_raw'):timing_number(h,key)
  for key in ('current_us','current_prev_us','current_available_us','current_epoch'):timing_number(h,key,64)
  base.require(int(h['current_reason'])<=8,'LoRa native counter failure classification')
 for suffix,names in LORA_NUMBERS.items():
  row=rows['N30_LORA_'+suffix]
  for key in names.split():
   if key in ('map_soft_refused','map_hard_reset') and key not in row and not require_map_classification:continue
   value=row.get(key,'');signed=key in ('rate_ppb','error','RSSI_dbm','SNR_quarter_db')
   base.require(bool(__import__('re').fullmatch(r'-?(?:0|[1-9][0-9]*)' if signed else r'(?:0|[1-9][0-9]*)',value)),'Invalid LoRa number: '+key)
   number=int(value);limit=2**64 if key in ('captured_tick16','capture_epoch','event_local_us','event_ns','created_ns','expires_ns','until_us','received_us','sampled_us','UTC_us') else 2**32
   base.require(-(2**31) <= number < 2**31 if signed else 0 <= number < limit,'LoRa number range: '+key)
  for key,value in LORA_FIXED.get(suffix,{}).items():
   if suffix=='POLICY' and row.get('schedule')=='9':
    value={'schedule':'9','SF':'10','model_delay_ns':'49664000'}.get(key,value)
   if key!='timestamp':base.require(row.get(key)==value,'LoRa contract mismatch: '+key)
 for key in LORA_HEX:base.require(bool(base.HEX16.fullmatch(rows['N30_LORA_CONTEXT'].get(key,''))),'LoRa identity syntax: '+key)
 base.require(bool(__import__('re').fullmatch('[0-9a-f]{32}',rows['N30_LORA_CONTEXT'].get('context',''))),'LoRa context syntax')
 if 'ble_locked' in rows['N30_LORA_POLICY']:base.require(rows['N30_LORA_POLICY']['ble_locked'] in ('0','1'),'LoRa actual BLE lock input')
 base.require(rows['N30_LORA_POLICY'].get('mode') in ('AUTO','KEEP_ON','KEEP_OFF'),'LoRa override mode')
 for suffix,keys in [('CONTEXT','metadata_known'),('ORIGINAL','BLE_update'),('QUALITY','time_valid parent_quality_current'),('HARDWARE','requested active fault off_ack SPI_retired capture_released reset_asserted')]:
  for key in keys.split():base.require(rows['N30_LORA_'+suffix][key] in ('0','1'),'LoRa boolean: '+key)
 base.require(int(rows['N30_LORA_POLICY']['state'])<=3 and int(rows['N30_LORA_QUALITY']['link_samples'])<=16,'LoRa state/fit range')
 q=rows['N30_LORA_QUALITY']
 base.require(all(k=='watch_v1' for k in q if re.fullmatch(r'watch_v[0-9]+',k)),'Unknown watch vector version')
 if 'watch_v1' in q:
  keys=('watch_valid','watch_state','watch_reason','watch_mode','watch_sampled_us','watch_UTC_us','watch_pairs','watch_rejected','watch_missing','watch_unmatched','watch_age_ms','watch_error_age_ms','watch_span_ms','watch_prediction_age_ms','watch_prediction_n','watch_total_prediction_n','watch_rms_ns','watch_total_rms_ns','watch_max_ns','watch_over1us','watch_last_ns','watch_rate_ppb')
  raw_vector=q.pop('watch_v1');values=raw_vector.split('/')
  base.require(len(values)==len(keys) and not any(k in q for k in keys),'Watch V1 fixed22/ambiguous field encoding')
  q.update(zip(keys,values));q['watch_wire_encoding']='FIXED22_V1';q['watch_v1_raw']=raw_vector
 if any(k in q for k in ('trained','slow_fit','model_valid','phase_ns','reference_age_ms')):
  for key in ('trained','slow_fit','model_valid'):base.require(q.get(key) in ('0','1'),'LoRa model boolean: '+key)
  timing_number(q,'phase_ns',32,True);timing_number(q,'reference_age_ms')
  if q.get('raw_trained',q['trained'])=='0':base.require(q['link_rms_ns']==str(2**32-1),'Untrained LoRa fit retains old RMS')
 if 'model_kind' in q:
  base.require(q['model_kind'] in ('0','1') and q.get('raw_trained') in ('0','1'),'N30 delivered/raw model classification')
  for key in ('model_rate_milli_ppb','model_accel_micro_ppb_s'):timing_number(q,key,64,True)
  for key in ('model_samples','model_span_ms','prediction_n','prediction_rms_ns','prediction_recent_rms_ns','prediction_max_ns','prediction_over1us','frozen60_n','frozen60_rms_ns','frozen60_max_ns','frozen60_over1us'):timing_number(q,key)
  timing_number(q,'prediction_last_ns',32,True)
 if 'watch_valid' in q:
  base.require(q['watch_valid'] in ('0','1') and rows['N30_LORA_CONTEXT'].get('metadata_cached') in ('0','1'),'Human watch/cache booleans')
  for key in ('watch_sampled_us','watch_UTC_us'):timing_number(q,key,64)
  for key in ('watch_pairs','watch_rejected','watch_missing','watch_unmatched','watch_age_ms','watch_error_age_ms','watch_span_ms','watch_prediction_age_ms','watch_prediction_n','watch_total_prediction_n','watch_rms_ns','watch_total_rms_ns','watch_max_ns','watch_over1us'):timing_number(q,key)
  for key in ('watch_last_ns','watch_rate_ppb'):timing_number(q,key,32,True)
  for key,limit in (('watch_state',5),('watch_reason',7),('watch_mode',4)):base.require(0<=timing_number(q,key,8)<=limit,'Human watch state/reason/mode')
  for key in ('model_fast_accel_micro_ppb_s','model_slow_accel_micro_ppb_s'):timing_number(q,key,64,True)
  base.require(int(q['watch_prediction_n'])<=int(q['watch_total_prediction_n']) and (int(q['watch_prediction_n'])!=0 or q['watch_rms_ns']==str(2**32-1)),'Human watch causal count/error unknown')
 if 'hold_state' in q:
  for key in ('hold_id','hold_requested_id'):base.require(bool(base.HEX16.fullmatch(q.get(key,''))),'Invalid LoRa hold request ID')
  for key in ('hold_start_us','hold_until_us','hold_grant_until_us'):timing_number(q,key,64)
  for key in ('hold_runs','hold60_n','hold60_rms_ns','hold60_max_ns','hold60_over1us'):timing_number(q,key)
  base.require(q['hold_state'] in ('0','1','2','3') and q.get('hold_abort') in ('0','1','2','3','4','5','6','7') and q.get('hold_result') in ('0','1','2'),'LoRa hold state/result syntax')
  if q['hold_state']=='1':base.require(int(q['hold_until_us'])-int(q['hold_start_us'])==60000000 and int(q['hold_grant_until_us'])>int(q['hold_until_us']),'LoRa finite original grant bound')

def validate_rc9(rows, relay=False):
 for name,keys in {'STATUS':'sampled_us UTC_us until_us valid following fault','ORIGIN':'source_epoch','QUALITY':'assurance authority metadata_known upstream_link_rms_ns','COUNTERS':'sequence accepted rejected','LEASE':'until_us clients serving'}.items():
  for key in keys.split():
   value=rows['N30_RC9_'+name].get(key,'');base.require(value.isdigit() and 0<=int(value)<2**64,'RC9 numeric '+key)
 for key in ('server','server_boot','root','root_boot','emitter','emitter_boot'):base.require(base.HEX16.fullmatch(rows['N30_RC9_ORIGIN'].get(key,'')),'RC9 identity '+key)
 for row,keys in [('STATUS','valid following fault'),('QUALITY','metadata_known'),('LEASE','serving')]:
  for key in keys.split():base.require(rows['N30_RC9_'+row][key] in ('0','1'),'RC9 boolean '+key)
 base.require(int(rows['N30_RC9_QUALITY']['assurance'])<=2 and int(rows['N30_RC9_QUALITY']['authority'])<=2,'RC9 assurance range')
 base.require(rows['N30_RC9_QUALITY'].get('bound')=='UNKNOWN','RC9 bound')
 lease=rows['N30_RC9_LEASE']
 if relay:
  flags=lease.get('service_flags','')
  base.require(flags.isdigit() and int(flags)<=15 and int(lease['clients'])<=8,'RC9 server state')
  if lease['serving']=='1':
   base.require(int(lease['until_us'])>0 and int(lease['clients'])>0 and int(flags)&2,'RC9 serving without an owner and lease')
 else:
  base.require(lease['clients']=='0' and lease['serving']=='0','N30 RC9 client-only state')
 for key,value in dict(wire='2' if relay else '1',source='RC8',hops='1',precision='UNKNOWN',BLE_training='NONE',relay='PASSIVE_LORA' if relay else 'NONE',GM='NONE',RX_ONLY='1').items():base.require(rows['N30_RC9_CONTRACT'].get(key)==value,'RC9 contract '+key)

class Parser(base.Parser):
 def __init__(self,nonce,manifest,session=None,capture_base=None):
  manifest=dict(manifest)
  manifest.setdefault('console_frame_bytes',8704)
  manifest.setdefault('fault_watchdog','SUSTAINED_FAULT_120S_V1')
  super().__init__(nonce,manifest,session,capture_base);base.require(manifest.get('r2_profile')=='r2-g1','N30 G1 only')
  self.expected_rows=(*self.expected_rows,'N30_UI')
  if manifest.get('n30_frame_kind')=='RC9':self.expected_rows=('W12_R2_STATUS','W12_V12_STATUS','N30_RC9_STATUS','N30_RC9_ORIGIN','N30_RC9_QUALITY','N30_RC9_COUNTERS','N30_RC9_LEASE','N30_RC9_CONTRACT','W12_V12_COMMAND','N30_UI')
  if manifest.get('n30_frame_kind')=='LORA':self.expected_rows=('W12_R2_STATUS','W12_V12_STATUS','N30_LORA_CONTEXT','N30_LORA_ORIGINAL','N30_LORA_QUALITY','N30_LORA_COUNTERS','N30_LORA_HARDWARE','N30_LORA_POLICY','W12_V12_COMMAND','N30_UI')
  if manifest.get('n30_frame_kind')=='DUAL':self.expected_rows=DUAL_ROWS
  if manifest.get('n30_frame_kind')=='RC1':self.expected_rows=RC1_ROWS
  if manifest.get('n30_frame_kind')=='TIMING':self.expected_rows=TIMING_ROWS
  if manifest.get('n30_frame_kind')=='FINE':self.expected_rows=FINE_ROWS
  if manifest.get('n30_frame_kind')=='WINDOW_PACKET':self.expected_rows=WINDOW_PACKET_ROWS
  if manifest.get('n30_frame_kind')=='WINDOW_EDGES':self.expected_rows=WINDOW_EDGE_ROWS
  if manifest.get('n30_frame_kind')=='WINDOW_LATE':self.expected_rows=WINDOW_LATE_ROWS
 def feed(self,data):
  frames=super().feed(data)
  for f in frames:
   if self.manifest.get('n30_frame_kind')=='RC9':validate_rc9(f['rows'],self.manifest.get('n30_rc9_server') is True)
   if self.manifest.get('n30_frame_kind')=='LORA':validate_lora(f['rows'],bool(self.manifest.get('lora_map_refusal_contract')))
   if self.manifest.get('n30_frame_kind')=='DUAL':validate_dual(f['rows'],4 if self.manifest.get('n30_ui_revision',0)>=6 else 2)
   if self.manifest.get('n30_frame_kind')=='RC1':validate_rc1(f['rows'])
   if self.manifest.get('n30_frame_kind')=='TIMING':validate_timing(f['rows'])
   if self.manifest.get('n30_frame_kind')=='FINE':
    validate_fine(f['rows'])
    if 'clock_backend' in self.manifest:base.require(f['rows']['N30_FINE_CONTRACT'].get('backend')==str(int(self.manifest['clock_backend']['mode']=='MCPWM1_EMPIRICAL_RX_FALL')),'Fine backend differs from compiled manifest')
   if self.manifest.get('n30_frame_kind') in ('WINDOW_PACKET','WINDOW_EDGES','WINDOW_LATE'):validate_window(f['rows'],self.manifest['n30_frame_kind']=='WINDOW_EDGES',self.manifest['n30_frame_kind']=='WINDOW_LATE')
   mesh=f['rows']['W12_R2_STATUS'];ui=f['rows']['N30_UI'];status=f['rows']['W12_V12_STATUS'];m=self.manifest
   if 'xf' in f['end']:base.require(f['end']['xf'].isdigit() and 0<=int(f['end']['xf'])<2**32,'TX filtered counter range')
   if m.get('n30_tx_capture_crc'):base.require('xf' in f['end'],'TX capture mode/counter missing')
   # The inherited whole-frame/nonce/CRC/boot/source/deadline checks still run.
   # Its historical nine-row G1 branch does not apply to this ten-row target;
   # validate the exact N30 G1 identity/capability separately here.
   for key,value in [('profile','r2-g1'),('enrollment_sha',m['r2_enrollment_sha256']),('self','3'),('client_capabilities','0'),('client_control','0'),('source','0'),('serving','0'),('group_id',m['r2_group_id']),('key_epoch',str(m['r2_key_epoch'])),('client_identity',m['r2_client_identity'])]:base.require(mesh.get(key)==value,'N30 G1 identity/capability mismatch: '+key)
   base.validate_provisional_profile(mesh,m)
   base.require(ui.get('profile')=='RC' and ui.get('GPS')=='ABSENT' and ui.get('display')=='64x128' and ui.get('page') in (('0','1','2','3') if m.get('n30_ui_revision',0)>=4 else ('0','1','2') if m.get('n30_ui_revision',0)>=3 else ('0','1')),'N30 display/capability mismatch')
   base.require(status.get('GPS_inputs')=='0','N30 physical GNSS unexpectedly enabled')
   if m.get('n30_ui_revision',0)>=2 or 'path' in ui or 'upstream' in ui:
    revision=m.get('n30_ui_revision',0)
    paths={'BLE','RC1','RC2','HOLD','WAIT','--'}
    if revision>=3:paths.add('LOR')
    if revision>=5:paths.add('RC9')
    if revision>=6:paths.update(('RC3','RC4'))
    base.require(ui.get('path') in paths and ui.get('upstream') in ('AUTO','RELAY','PENDING'),'Invalid N30 source/upstream mode')
  return frames

def mutation_command(frame,nonce,action):
 dual=bool(re.fullmatch(r'dual read (?:0|[1-9][0-9]*) (?:0|[1-9][0-9]*)',action))
 if dual:base.require(all(int(x)<2**32 for x in action.split()[2:]),'Dual uint32 cursor bounds')
 rc1=bool(re.fullmatch(r'rc1 read (?:0|[1-9][0-9]*)',action))
 if rc1:base.require(int(action.split()[2])<2**32,'RC1 uint32 cursor bounds')
 window=action in ('window packet','window stop') or bool(re.fullmatch(r'window (?:edges|ack|late) (?:0|[1-9][0-9]*)',action)) or bool(re.fullmatch(r'window start [1-9][0-9]* [1-9][0-9]*',action))
 if window:
  nums=[int(x) for x in action.split()[2:]]
  if action.startswith('window start '):base.require(1000<=nums[0]<=600000 and 1<=nums[1]<=128,'Window finite cohort bounds')
  elif action.startswith('window late '):base.require(nums[0]<=128,'Window late cursor bounds')
  elif action.startswith('window ack '):base.require(1<=nums[0]<=128,'Window ACK bounds')
  elif nums:base.require(0<=nums[0]<2**32,'Window cursor bounds')
 tx_capture=bool(re.fullmatch(r'capture tx [1-9][0-9]*',action))
 if tx_capture:base.require(1000<=int(action.split()[2])<=10000,'TX capture duration bound')
 fine=action.startswith('fine ')
 probe=bool(re.fullmatch(r'fine probe [1-9][0-9]* [1-9][0-9]*',action))
 if probe:
  spacing,edges=map(int,action.split()[2:]);base.require(50<=spacing<=1000 and 4<=edges<=24 and edges%4==0,'Fixed synthetic probe bounds')
 checked='timing '+action[5:] if fine else action
 timing=checked=='timing stop' or bool(re.fullmatch(r'timing read (0|[1-9][0-9]*)',checked)) or bool(re.fullmatch(r'timing start [1-9][0-9]* [1-9][0-9]*',checked))
 if timing:
  nums=[int(x) for x in checked.split()[2:]]
  base.require(not nums or (0<=nums[0]<2**32 if checked.startswith('timing read ') else 1000<=nums[0]<=600000 and 1<=nums[1]<=64),'Timing command bounds')
 rc9_parent=bool(re.fullmatch(r'rc9-parent (?:auto|[0-9a-f]{16})',action))
 if not dual and not rc1 and not rc9_parent and not window and not timing and not probe and not tx_capture and action not in ('ui page 0','ui page 1','ui page 2','ui page 3','lora diag','lora hold60','rc9 diag','lora auto','lora on','lora off','lora lr','lora mr','lora sr','lora scan lr'):return base.mutation_command(frame,nonce,action)
 base.require(base.HEX16.fullmatch(nonce) and int(nonce,16) and nonce!=frame['begin']['nonce'],'Fresh UI request nonce required')
 b=frame['begin'];return f"v12 do {b['ticket']} {nonce} {b['factory']} {b['session']} {action}\n".encode()
