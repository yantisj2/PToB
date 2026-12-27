#!/usr/bin/env python3
"""Offline source/image/layout validation; not deployment authorization.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse,contextlib,hashlib,importlib.util,json,re,struct,sys,tempfile
from pathlib import Path
from elftools.elf.elffile import ELFFile
from uf2 import verify
from ble_channels import channel_map
from tz_compile_mode import require_tz_compile_mode
import ht1_inputs
from fixed500 import event_delay_ns, profiles as radio_profiles
import ht1_map_asset

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def require(ok,message):
    if not ok:raise ValueError(message)

def crash_static_allowance(gm7,profile,version,config,symbols):
    """Separate the .180-.186 GM diagnostic allocation from the RC8 ceiling.

    Fail closed for other images/versions. The allowance is earned by the
    linked allocations, not by a receipt flag or an estimated C object size.
    """
    if not(gm7 and profile=='GM' and version in ((0,15,180),(0,15,181),(0,15,182),(0,15,183),(0,15,184),(0,15,185),(0,15,186))):return 0
    for line in ('CONFIG_ISR_STACK_SIZE=3072','CONFIG_MP_MAX_NUM_CPUS=1',
                 'CONFIG_MPU_STACK_GUARD=y'):
        require(line in config.splitlines(),'Crash allocation configuration: '+line)
    for name,size in (('r2_crash_record',512),('z_interrupt_stacks',3136)):
        entries=symbols.get(name,[])
        require(len(entries)==1,'Missing/duplicate crash allocation: '+name)
        q=entries[0]
        require(q['size']==size and q['section']=='noinit' and
                q['type']=='SHT_NOBITS' and
                0x20002000<=q['address']<=0x20040000-size,
                'Invalid linked crash allocation: '+name)
    if version in ((0,15,182),(0,15,183),(0,15,184),(0,15,185),(0,15,186)):
        for name,size in (('pt_input',1128),('pt_output',728)):
            entries=symbols.get(name,[])
            require(len(entries)==1,'Missing/duplicate PT mailbox: '+name)
            q=entries[0]
            require(q['size']==size and q['type']=='SHT_NOBITS' and
                    0x20002000<=q['address']<=0x20040000-size,
                    'GM7 recovery must retain linked PT mailbox size: '+name)
    # One CPU, actual64B guard/prefix:3136-(2176+64)=896 new ISR bytes.
    return symbols['r2_crash_record'][0]['size']+symbols['z_interrupt_stacks'][0]['size']-(2176+64)

def object_mutable_bytes(out,owner):
    path=Path(out)/'target/CMakeFiles/app.dir/src'/(owner+'.obj')
    require(path.is_file(),'Missing fault owner object: '+owner)
    with path.open('rb') as stream:
        elf=ELFFile(stream)
        return sum(int(q['sh_size'])for q in elf.iter_sections()
                   if q['sh_flags']&3==3)

def fault_only_retention(gm7,version,symbols):
    """Exact diagnostic allocation, never an operational RAM-state allowance."""
    if not(gm7 and version>=(0,15,308)):return None
    expected={'r2_watchdog_capsule':(136,'noinit'),'r2_crash_record':(512,'noinit'),
              'r2_fault_capsule':(256,'bss'),'uf2_intent':(88,'noinit')}
    if version>=(0,15,309):expected['r2_watchdog_pending']=(136,'noinit')
    for name,(size,section) in expected.items():
        entries=symbols.get(name,[])
        require(len(entries)==1,'Missing/duplicate fault-only allocation: '+name)
        q=entries[0]
        require(q['size']==size and q['section']==section and q['type']=='SHT_NOBITS' and
                0x20002000<=q['address']<=0x20040000-size,
                'Fault-only retention allocation: '+name)
    records={'r2_watchdog_capsule':136,'r2_crash_record':512}
    if version>=(0,15,309):records['r2_watchdog_pending']=136
    return dict(records=records,bytes=sum(records.values()),
                current_boot_fault_bytes=256,separate_one_shot_uf2_intent_bytes=88,
                binding='CRC_SCHEMA_FACTORY_ORIGINAL_BUILD_TAGS'if version>=(0,15,309)else'CRC_SCHEMA_EXACT_SOURCE_PRIVATE_BUILD_FACTORY',
                prior_boot_identity='EXPLICIT_RECORD_HEADER',operational_restore=False,
                flash_persistence=version>=(0,15,309),ram_survival='CONDITIONAL',
                cross_image_ram_layout='CONDITIONAL_NO_FIXED_REGION_OR_PRE_CRT_COPY',
                pending_old_image=version>=(0,15,309),
                usb_observation=version>=(0,15,359),
                usb_observation_is_reset_cause=False,
                observation_runtime_flash_writer=False)

def ui_partial_accounting(out,enabled,objects,passive,compact_shadow=False,compact_ui=False,ht1=False,minimap=False,proximity_bytes=0,saver_power=False,zephyr45=False,always_visible=False):
    """All new writable UI objects, independently of the old LoRa composite."""
    if not enabled:
        names={'ui_partial_state','ui_raster','ui_region_budget_mode','ui_rf_optional_cache','ui_shadow_observer','ui_query_scratch','ui_worker_phase','ui_critical_dirty','ui_read_owner','ui_control_revision','ui_policy_revision','ui_urgent_revision'}
        require(not any(n in names for unit in objects.values()for n in unit),'Partial UI allocation without production build definition')
        return {'bytes':0,'composite_bytes':0,'allocations':{},'budget_bytes':0}
    path=out/'source/tools/ui_partial_baseline.json'
    require(path.is_file(),'Missing explicit UI mutable-object baseline')
    baseline=json.loads(path.read_text())
    require(baseline.get('schema')==1 and baseline.get('source_sha256')==
        '896e7536f9d719df9e2391f44cd3ca0856d759f99055c9ab16d203fe92d8e944','Unknown UI baseline identity')
    units=baseline['units']
    scalar_names={'ui_worker_phase','ui_critical_dirty','ui_read_owner',
                  'ui_control_revision','ui_policy_revision','ui_urgent_revision'}
    service_source=(out/'source/src/ui_service.c').read_text()
    if 'unsigned r2_ui_take_ble_hop(void)' in service_source:
        scalar_names.add('ble_hop')
    if saver_power or ht1 and 'static atomic_t panel_dark;' in service_source:
        scalar_names.add('saver_loss_since')
        # T096 keeps outage detection but has no idle panel power state.
        if ht1 or not always_visible:
            scalar_names.add('panel_dark')
    expected={('ui_service.c',n):4 for n in scalar_names}
    expected.update({('ui_service.c','ui_partial_state'):None,
                     ('ui_service.c','ui_shadow_observer'):64,
                     ('ui_render.c','ui_raster'):32,
                     ('display.c','ui_region_budget_mode'):1})
    if 'union ui_query_data {' in service_source:
        # The only caller is the clock reply on main. Require a bounded,
        # static GCC frame and reject any retained writable scratch below.
        usage = out/'target/CMakeFiles/app.dir/src/ui_service.c.su'
        require(usage.is_file(), 'Missing clock query stack usage')
        frames = re.findall(r':r2_ui_critical_append\s+(\d+)\s+static$',
                            usage.read_text(), re.MULTILINE)
        require(len(frames)==1 and int(frames[0])<=512, 'Clock query frame exceeds 512 bytes')
    else:
        expected[('ui_service.c','ui_query_scratch')]=None
    if passive:expected[('ui_service.c','ui_rf_optional_cache')]=48
    if ht1 and 'bool ht1_portrait;' in (out/'source/src/ui_render.c').read_text():
        expected[('ui_render.c','ht1_portrait')]=1
    ht1_hold_bytes=0
    if ht1 and 'void r2_ui_ht1_rf_scope(' in (out/'source/src/ui_ht1.inc').read_text():
        # Dedicated HT1 value retention. The common UI budget,
        # owner stacks, framebuffer and absolute free-RAM floor still apply.
        ht1_hold_bytes=80
        expected[('ui_render.c','ht1_rf_hold')]=ht1_hold_bytes
    added={}
    for unit,old in units.items():
        current=objects[unit]
        for name,allocation in old.items():
            actual=current.get(name)
            if unit=='ui_service.c' and name=='shadow_scope':
                # The statistical source-population key grows40->56B. Attribute
                # only its exact16B increment; retain the frozen baseline file.
                require(allocation['bytes']==40 and actual==dict(allocation,bytes=56),
                        'Shadow population key must grow by exactly16B')
                added[unit+':'+name]=dict(actual,bytes=16,actual_bytes=56,baseline_bytes=40)
            elif unit=='ui_service.c' and name=='status' and ht1 and 'HT1 preferences snapshot' in service_source:
                require(allocation['bytes']==248 and actual==dict(allocation,bytes=264),
                        'HT1 settings add exactly 16 bytes to status')
                added[unit+':'+name]=dict(actual,bytes=16,actual_bytes=264,baseline_bytes=248)
                expected[(unit,name)]=16
            elif unit=='ui_service.c' and name=='shadow_session' and compact_shadow:
                require(allocation['bytes']==4272 and actual==dict(allocation,bytes=3616),
                        'Compact shadow session must save exactly656B')
            elif unit=='ui_service.c' and name=='thread' and zephyr45:
                # The new kernel's k_thread grows by 16 bytes for every owner.
                # Keep the stack and all UI-specific allocation checks separate.
                require(allocation['bytes']==160 and actual==dict(allocation,bytes=176),
                        'Unexpected Zephyr 4.5 UI thread control block')
            elif unit=='ui_service.c' and name=='model' and compact_ui:
                size=(752 if minimap else 728)+proximity_bytes
                require(allocation['bytes']==752 and actual==dict(allocation,bytes=size),
                        'UI model must preserve its exact base and optional HT1 position bounds')
            else:require(actual==allocation,'Existing UI allocation changed/missing: '+unit+':'+name)
        for name,allocation in current.items():
            if name in old:continue
            key=(unit,name)
            require(key in expected,'Unreviewed writable UI object: '+unit+':'+name)
            size=expected[key]
            require(allocation['bytes']>0 and (size is None or allocation['bytes']==size),'UI object bound: '+unit+':'+name)
            added[unit+':'+name]=allocation
    require(set(added)=={u+':'+n for u,n in expected}|{'ui_service.c:shadow_scope'},'Missing explicitly bounded partial UI object')
    total=sum(a['bytes']for a in added.values())
    composite=sum(a['bytes']for n,a in added.items()if n.startswith('ui_service.c:'))
    budget=1024+ht1_hold_bytes
    require(total<=budget,'Partial UI state exceeds the reviewed feature allocation')
    return {'bytes':total,'composite_bytes':composite,'allocations':added,'budget_bytes':budget,
            'baseline_sha256':sha(path),'baseline_source_sha256':baseline['source_sha256']}


def inspect(out,allow_development=False):
    out=Path(out);r=json.loads((out/'receipt.json').read_text())
    dc=r['profile']=='DC'
    pc=r['profile']=='PC'
    gm7=r.get('gm7_native',False)
    require(gm7 is (not (dc or pc)), 'Mesh profiles require GM7')
    slow=r.get('lora_passive_slow',False)
    passive=r.get('lora_passive_fast',False) or slow
    require(type(passive) is bool and (not passive or gm7 and not(dc or pc)), 'Invalid passive variant')
    ht1 = r['artifact_class'] == 'PTOB_HT1_GMRC'
    chart = r.get('flash_layout') == 'HT1_CHART_TEST'
    require(not chart or (ht1 and r.get('common_image') and allow_development and
            r['status']=='DEVELOPMENT_NOT_FLASHABLE'), 'USB chart prototype is for offline sizing only')
    executable_end=0xd7000 if passive else 0xdf000
    require(type(gm7) is bool and not (gm7 and (dc or pc)),'Invalid GM7 profile selection')
    fit = r.get('provisioning_fit', False)
    common = r.get('common_image', False)
    require(type(common) is bool and (r['profile']=='MESH') == common, 'Invalid common profile')
    version=tuple(map(int,r['version'].split('.')))
    standard=version >= (0,15,534) and r.get('lora_fixed500_experiment',False)
    lr62=standard or (common and version >= (0,15,524))
    if common:
        require(not fit and gm7 and slow and
                ((r['status']=='BUILD_COMPLETE_PHYSICAL_UNKNOWN' and r['source_dirty'] is False)
                 or (allow_development and r['status']=='DEVELOPMENT_NOT_FLASHABLE'))
                and r.get('runtime_modes')==['GM','RC'] and r.get('enrollment_mode')=='RUNTIME_STORAGE_V1'
                and r.get('storage_access')=='USB_SETUP_V1' and r.get('lora_fixed500_experiment')
                and r['fixed500_experiment']['event_delay_ns']==(0 if lr62 else event_delay_ns('ht1' if ht1 else 't096'))
                and r['lora_boot_rx'] and not r['lora_boot_tx'] and r.get('rc1_preferred')==ht1
                and r['lora_transmitter_factory']=='0'*16 and not r.get('timing_checkpoint')
                and r.get('flash_layout')==('HT1_CHART_TEST' if chart else 'HT1_COMBINED' if ht1 else 'T096_SPLIT'),
                'Invalid common mesh settings')
        require(not any((out/name).exists() for name in ('device.json','registry.json','registry_generator.py'))
                and r['device_config_sha256'] is None and r['registry_sha256'] is None
                and (out/'target/ptob_registry.h').read_text().strip()=='#include "mesh_boot.h"'
                and '#define PTOB_DEVICE_ID r2_runtime_silicon()' in (out/'target/ptob_device.h').read_text()
                and re.fullmatch(r'/\* Runtime-only enrollment[.] No embedded group[.] \*/\n(?:/\* time-zone-config-sha256: [0-9a-f]{64} \*/\n)?',
                                 (out/'r2_enrollment.h').read_text()), 'Unexpected common build input')
        if not ht1 or chart:
            executable_end = 0xd5000
    if fit:
        require(fit is True and gm7 and allow_development and
                r['status']=='DEVELOPMENT_NOT_FLASHABLE' and
                (not ht1 or r['enrollment_mode']==ht1_inputs.FIXTURE_MODE),
                'Provisioning fit is an offline test only')
        if not ht1:
            executable_end = 0xd5000
    proximity = ht1 and (out/'source/src/ui_ht1_proximity.inc').is_file()
    proximity_bytes = 32 if proximity else 0
    minimap = r.get('ht1_minimap_sha256')
    # The GNSS instrument consumes the local position even without a chart.
    position = bool(minimap) or ht1 and (out/'source/src/ui_ht1_instrument.inc').is_file()
    minimap_bytes = 24 if position else 0
    if minimap:
        require(ht1 and sha(out/'ht1_minimap.json')==minimap,'HT1 map asset receipt mismatch')
        require((out/'target/ht1_map_data.h').read_text()==ht1_map_asset.header((out/'ht1_minimap.json').read_bytes()),
                'HT1 generated map header mismatch')
        require(f'/* ht1-minimap-sha256: {minimap} */' in (out/'r2_enrollment.h').read_text(),
                'HT1 map asset must be bound to the build')
    if ht1:
        require(gm7 and r['profile'] in ('GM','RC','MESH') and (common or r['status']=='DEVELOPMENT_NOT_FLASHABLE') and
                r.get('board')=='ht1' and (common or r.get('enrollment_mode') in (ht1_inputs.FIXTURE_MODE, ht1_inputs.BOUND_MODE)),
                'Unknown HT1 profile')
    else:
        require(r['artifact_class']==('PTOB_T096_DC1' if dc else 'PTOB_T096_PC1' if pc else 'PTOB_T096_RC7'),
                'Unknown T096 profile')
        require(r['profile'] in ('GM','RC','DC','PC','MESH'),'Unknown T096 boot role')
    require(r['usb_source_stream'] is True,'Standard USB source stream missing')
    require(r['status']=='BUILD_COMPLETE_PHYSICAL_UNKNOWN' or allow_development and r['status']=='DEVELOPMENT_NOT_FLASHABLE','Unreviewable build')
    require(not r['source_dirty'] or allow_development,'Dirty source')
    for name,h in r['artifacts'].items():require(sha(out/name)==h,'Changed artifact: '+name)
    for name,h in r['sources'].items():require(sha(out/'source'/name)==h,'Changed source snapshot: '+name)
    version=re.search(r'^project\(ptob_t096 VERSION ([0-9]+\.[0-9]+\.[0-9]+)\)',
                      (out/'source/CMakeLists.txt').read_text(),re.M)
    require(version is not None and version[1]==r['version'],'Receipt/application version mismatch')
    require(hashlib.sha256(json.dumps(r['sources'],sort_keys=True,separators=(',',':')).encode()).hexdigest()==r['source_sha256'],'Source binding')
    binary=(out/'target/zephyr/zephyr.bin').read_bytes()
    if chart:
        require(executable_end-0x26000-len(binary) >= 4096,
                'HT1 USB chart requires a full application page free before the chart banks')
    if ht1:
        require(r.get('application')=='target/zephyr/zephyr.bin' and not list(out.glob('*.uf2')) and
                0 < len(binary) <= executable_end-0x26000 and r.get('lora_boot_rx') and slow,
                'HT1 offline link envelope or RX default')
        initial_sp, reset_vector = struct.unpack_from('<II', binary)
        require(0x20002000 <= initial_sp <= 0x20040000 and reset_vector & 1 and
                0x26000 <= (reset_vector & ~1) < 0x26000+len(binary), 'HT1 application vector table')
        header = (out/'target/ptob_device.h').read_text().splitlines()
        if 'ht1_compass_offset' in r or any('HT1_MAG_OFFSET_' in line for line in header):
            offsets = r.get('ht1_compass_offset')
            require(isinstance(offsets,list) and len(offsets)==3 and
                    all(type(v) is int and abs(v)<=32767 for v in offsets) and
                    [line for line in header if 'HT1_MAG_OFFSET_' in line] ==
                    [f'#define HT1_MAG_OFFSET_{axis} ({v})' for axis,v in zip('XYZ',offsets)],
                    'HT1 magnetic offsets differ from receipt')
        if not common:
            device = json.loads((out/'device.json').read_text())
            identity, label = device['device_id'], device['label']
            fixture = r['enrollment_mode'] == ht1_inputs.FIXTURE_MODE
            require((identity == ht1_inputs.OFFLINE_ID) == fixture and (not fixture or label == ht1_inputs.LABEL) and
                    device == ht1_inputs.device_config(identity, label) and
                    f'#define PTOB_DEVICE_ID "{identity}"' in header and
                    f'#define PTOB_DEVICE_OFFLINE {int(fixture)}' in header and
                    f'#define PTOB_DEVICE_LABEL "{label}"' in header,
                    'HT1 compiled identity differs from the review mode or device receipt')
            entries = json.loads((out/'registry.json').read_text())['devices']
            entry = entries.get(identity, {})
            require((entry.get('target'), entry.get('alias')) == ('ht1', label) and
                    (ht1_inputs.OFFLINE_ID in entries) == fixture, 'HT1 registry identity mismatch')
    else:
        image=out/'t096.uf2';verify(image,0x26000)
        data=image.read_bytes();require(0x26000+len(data)//512*256<=executable_end,'UF2 enters credential reservation')
        payload=b''.join(data[i+32:i+288] for i in range(0,len(data),512))
        require(payload[:len(binary)]==binary and all(x==0 for x in payload[len(binary):]),'UF2/BIN mismatch')
    flash_end=0;ram_end=0;allocations={};ui_mutable_bytes=0;linked_names=set();holdover_mutable_bytes=0;audit_mutable_bytes=0
    lora_display_mutable={name:0 for name in (('main.c','ui_service.c','lora_passive_service.c','lora_hw.c') if passive else ('main.c','ui_service.c','lora_service.c','lora_hw.c'))}
    power_objects={};manual_role_objects={};lab_audit_bytes=0;rf_objects={};rf_ui_model_bytes=0;rc_check_allocation=None
    # Compare only the linked allocations changed by the RX reserve, phase
    # retry and per-channel diagnostics. The absolute RAM floor still applies.
    rx_memory_layout={
        ('ull.c','mem_pdu_rx'):(9348,10516),
        ('ull.c','mem_link_rx'):(304,336),
        ('ull.c','mfifo_fifo_pdu_rx_free'):(56,72),
        ('rc_dynamic_service.c','phase_retry'):(0,16),
        ('radio_capture.c','channels'):(0,592),
    }
    fixed_acl=common and tuple(map(int,r['version'].split('.'))) >= (0,15,538)
    if fixed_acl:
        # ull.c LL_PDU_RX_CNT reserves one fewer completion per LLCP
        # connection without PHY negotiation. Keep all 12 data buffers
        # and the original four-buffer recovery increment in both totals.
        rx_memory_layout.update({
            ('ull.c','mem_pdu_rx'):(7596,8764),
            ('ull.c','mem_link_rx'):(256,288),
            ('ull.c','mfifo_fifo_ll_pdu_rx_free'):(32,32),
        })
    rx_memory={}
    if slow:lora_display_mutable['gm7_admission']=0
    ui_label_cache_allocation=None
    ui_partial_objects={n:{} for n in ("ui_service.c","ui_render.c","display.c")}
    with (out/'target/zephyr/zephyr.elf').open('rb') as f:
        elf=ELFFile(f)
        for seg in elf.iter_segments():
            if seg['p_type']!='PT_LOAD':continue
            if seg['p_filesz']:
                require(0x26000<=seg['p_paddr'] and seg['p_paddr']+seg['p_filesz']<=executable_end,'ELF load bounds')
                flash_end=max(flash_end,seg['p_paddr']+seg['p_filesz'])
            if seg['p_vaddr']>=0x20000000 and seg['p_memsz']:
                require(0x20002000<=seg['p_vaddr'] and seg['p_vaddr']+seg['p_memsz']<=0x20040000,'ELF RAM bounds')
                ram_end=max(ram_end,seg['p_vaddr']+seg['p_memsz'])
        causal_mutable_bytes=0;causal_allocations={}
        symbol_owner=''
        for symbol in elf.get_section_by_name('.symtab').iter_symbols():
            linked_names.add(symbol.name)
            if symbol['st_info']['type']=='STT_FILE':symbol_owner=symbol.name
            index=symbol['st_shndx']
            if symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int) and elf.get_section(index)['sh_flags']&1:
                key=(symbol_owner,symbol.name)
                if key in rx_memory_layout:
                    section=elf.get_section(index)
                    require(key not in rx_memory,'Duplicate linked RX allocation: '+symbol.name)
                    rx_memory[key]=(int(symbol['st_size']),section.name,section['sh_type'])
                if symbol_owner=='lora_passive_service.c' and symbol.name in ('power','power_view'):
                    require(symbol.name not in power_objects and elf.get_section(index)['sh_type']=='SHT_NOBITS',
                            'Invalid standby diagnostic allocation')
                    power_objects[symbol.name]=int(symbol['st_size'])
                if symbol_owner=='lora_passive_service.c' and symbol.name in ('role','mode_request','replay','replay_emitters'):manual_role_objects[symbol.name]=int(symbol['st_size'])
                if (symbol_owner,symbol.name) in (('lora_passive_service.c','rf_observer'),('rc_dynamic_service.c','rf_rc')):
                    rf_objects[symbol_owner+':'+symbol.name]=int(symbol['st_size'])
                if symbol_owner=='ui_service.c' and symbol.name=='model':rf_ui_model_bytes=int(symbol['st_size'])
            # Global objects follow the local STT_FILE groups in the linked ELF.
            ui_owner='ui_render.c' if ht1 and symbol.name=='ht1_portrait' else symbol_owner
            if ui_owner in ui_partial_objects and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                section=elf.get_section(index)
                if section['sh_flags']&1:ui_partial_objects[ui_owner][symbol.name]=dict(bytes=int(symbol['st_size']),section=section.name,type=section['sh_type'])
            if symbol_owner=='rc_dynamic_service.c' and symbol.name=='first_check_site' and isinstance(index,int):
                section=elf.get_section(index)
                rc_check_allocation=dict(bytes=int(symbol['st_size']),section=section.name,type=section['sh_type'])
            if symbol_owner=='ble_causal_events.c' and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                if elf.get_section(index)['sh_flags']&1:causal_mutable_bytes+=int(symbol['st_size'])
            if symbol_owner=='radio_service.c' and symbol.name in ('pt_output','gm7_direct') and isinstance(index,int):
                causal_allocations[symbol.name]=int(symbol['st_size'])
            if symbol_owner=='rc_dynamic_service.c' and symbol.name.startswith('hold_') and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                if elf.get_section(index)['sh_flags']&1:holdover_mutable_bytes+=int(symbol['st_size'])
            if symbol_owner=='radio_audit.c' and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                if elf.get_section(index)['sh_flags']&1:audit_mutable_bytes+=int(symbol['st_size'])
            if symbol_owner=='ui_service.c' and symbol.name=='model_labels' and isinstance(index,int):
                section=elf.get_section(index)
                ui_label_cache_allocation=dict(bytes=int(symbol['st_size']),section=section.name,type=section['sh_type'])
            if symbol_owner=='ui_service.c' and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                if elf.get_section(index)['sh_flags']&1:ui_mutable_bytes+=int(symbol['st_size'])
            if slow and symbol_owner=='gm7_service.c' and symbol.name in ('lora_admitted_epoch','lora_readmission'):
                require(symbol['st_size']>0 and elf.get_section(index)['sh_flags']&1,'GM7 LoRa admission allocation')
                lora_display_mutable['gm7_admission']+=int(symbol['st_size'])
            if symbol_owner in lora_display_mutable and symbol['st_info']['type']=='STT_OBJECT' and isinstance(index,int):
                if elf.get_section(index)['sh_flags']&1:lora_display_mutable[symbol_owner]+=int(symbol['st_size'])
            if r.get('lora_bw_experiment') and symbol_owner=='lora_passive_service.c' and symbol.name=='audits':
                require(isinstance(index,int) and elf.get_section(index)['sh_flags']&1,'Missing writable laboratory packet audits')
                lab_audit_bytes+=int(symbol['st_size'])
            allocation_name='r2_watchdog_pending'if symbol.name=='previous'and symbol_owner=='watchdog.c'else symbol.name
            if allocation_name not in ('hf_records','r2_fault_capsule','r2_watchdog_capsule','r2_crash_record','z_interrupt_stacks','pt_input','pt_output','r2_tz_data','tz_selector','uf2_intent','r2_watchdog_pending'):continue
            index=symbol['st_shndx']
            require(isinstance(index,int),'Unallocated crash symbol')
            section=elf.get_section(index)
            allocations.setdefault(allocation_name,[]).append(dict(
                size=int(symbol['st_size']),address=int(symbol['st_value']),
                section=section.name,type=section['sh_type']))
    hf_watch = lr62 and not ht1 and (out/'source/src/lora_hf_watch.c').is_file()
    hf_slots = allocations.get('hf_records',[])
    require(len(hf_slots)==int(hf_watch),'Unexpected HF watchdog observation storage')
    if hf_watch:
        q=hf_slots[0]
        require(q['size']==592 and q['section']=='noinit' and q['type']=='SHT_NOBITS' and
                0x20002000<=q['address']<=0x20040000-592,'HF watchdog observation allocation')
    if r.get('rc_check_site_encoding'):
        require(r['rc_check_site_encoding']=='RC_CHECK_LINE12_EIO_V1','Unknown RC first-check encoding')
        require(rc_check_allocation==dict(bytes=4,section='bss',type='SHT_NOBITS'),'RC first-check allocation differs from4B')
        from rc_check_sites import resolve
        mapped=json.loads((out/'rc_check_sites.json').read_text())
        require(mapped.get('sites') and mapped.get('count')==len(mapped['sites']),'RC source map population')
        for entry in mapped['sites']:
            require(resolve(out,r['watchdog_binding_sha256'],entry['site'],allow_development=allow_development)['resolved'],'RC map not bound to original source')
    config=(out/'target/zephyr/.config').read_text()
    if 'ble_tx_dbm' in r:
        dbm = r['ble_tx_dbm']
        require(gm7 and type(dbm) is int and dbm in (0, 4, 8) and
                f'CONFIG_BT_CTLR_TX_PWR_DBM={dbm}' in config.splitlines(), 'BLE transmit power mismatch')
    if fixed_acl:
        require({'CONFIG_BT_CTLR_RX_BUFFERS=12','CONFIG_BT_CTLR_LLCP_CONN=6',
                 'CONFIG_BT_CTLR_DATA_LENGTH=y','# CONFIG_BT_PHY_UPDATE is not set',
                 '# CONFIG_BT_CTLR_SYNC_PERIODIC_ADV_LIST is not set',
                 '# CONFIG_BT_CTLR_SYNC_PERIODIC_CTE_TYPE_FILTERING is not set'} <= set(config.splitlines())
                and 'CONFIG_BT_CTLR_PHY=y' not in config.splitlines(), 'Unexpected fixed ACL configuration')
    rx_recovery_added=0
    if gm7 and tuple(map(int,r['version'].split('.')))>=(0,15,375):
        for key,(before,after) in rx_memory_layout.items():
            require(rx_memory.get(key)==(after,'bss','SHT_NOBITS'),
                    'Unexpected linked RX allocation: '+key[1])
            rx_recovery_added+=after-before
    fault_retention=fault_only_retention(gm7,tuple(map(int,r['version'].split('.'))),allocations)
    boot_fault_store=None
    timing_checkpoint=None
    causal_expected=gm7 and tuple(map(int,r['version'].split('.')))>=(0,15,302)
    causal_added=causal_mutable_bytes
    if causal_expected:
        require(causal_allocations.get('pt_output')==752 and causal_allocations.get('gm7_direct')==72,'Causal descriptive publications differ from reviewed752/72 bytes')
        require(0<causal_mutable_bytes<=984,'Causal recorder/state/lock exceeds984B')
        causal_added+=causal_allocations['pt_output']-736+causal_allocations['gm7_direct']-48
        require(causal_added<=1024,'Causal diagnostics exceed1024B added mutable allocation')
    else:require(causal_mutable_bytes==0,'Causal recorder leaked into unsupported image')
    if tuple(map(int,r['version'].split('.')))>=(0,15,290):
        require(r.get('lora_rx_gain')==('SX1262_BOOSTED_08AC_96_READBACK_DIO2_RF_SWITCH' if ht1 else 'SX1262_BOOSTED_08AC_96_READBACK_KCT8103L_RX_LNA_V1'),'LoRa boosted RX gain/LNA contract missing')
    if gm7 and r['profile'] in ('GM','RC','MESH') and tuple(map(int,r['version'].split('.')))>=(0,15,269):
        require(1000<=holdover_mutable_bytes<=1280,'Complete local HOLD state exceeds1280B or is missing')
    if tuple(map(int,r['version'].split('.')))>=(0,15,271) and not dc:
        require(0<audit_mutable_bytes<=1108,'Shared audit capture exceeds its existing1108B mutable storage')
    crash_allowance=crash_static_allowance(gm7,r['profile'],tuple(map(int,r['version'].split('.'))),config,allocations)
    # .194 adds64B of linked HOT retention/transition diagnostics (including alignment).
    # Account for it separately from the unchanged RC8 ceiling and absolute RAM floor.
    # .197 adds one durable callback word per slot (24B with struct alignment).
    hot_allowance=(104 if tuple(map(int,r['version'].split('.'))) >= (0,15,197) else 80 if tuple(map(int,r['version'].split('.'))) >= (0,15,196) else 64) if gm7 and tuple(map(int,r['version'].split('.'))) >= (0,15,194) else 0
    commands=(out/'target/compile_commands.json').read_text()
    # .306 adds only descriptive RF-page snapshots:72B LoRa +56B RC and
    # one40B field in the existing UI model. Charge exact linked symbols,
    # not a blanket increase to the older sparse-servo/TZ/menu allocations.
    # The original1024B absolute floor and all stack/buffer sizes remain.
    rf_enabled=tuple(map(int,r['version'].split('.')))>=(0,15,306) and 'R2_LORA=1' in commands
    rf_ui_added=40 if rf_enabled else 0
    if rf_enabled:
        require(rf_ui_model_bytes>=40,'Missing linked RF UI comparison model')
        for name,size in rf_objects.items():
            require(size=={'lora_passive_service.c:rf_observer':72,'rc_dynamic_service.c:rf_rc':56}[name],'RF scalar snapshot size changed: '+name)
        if passive:
            require(rf_objects=={'lora_passive_service.c:rf_observer':72,'rc_dynamic_service.c:rf_rc':56},'Missing passive RF owner snapshots')
            require({'r2_lora_rf_clock','r2_ui_rf_requested'}<=linked_names,'Missing on-demand RF comparison integration')
    else:require(not rf_objects,'RF observer allocation outside selected LoRa feature')
    rf_added=sum(rf_objects.values())+rf_ui_added
    require(rf_added<=192,'RF presentation exceeds192B descriptive allocation')
    rf_group_added=rf_ui_added+rf_objects.get('lora_passive_service.c:rf_observer',0)
    require(('R2_BLE_CAUSAL_EVENTS=1' in commands)==causal_expected,'Causal diagnostic compile membership differs')
    require(('/src/ble_causal_events.c' in commands)==causal_expected,'Causal diagnostic source membership differs')
    if tuple(map(int,r['version'].split('.')))>=(0,15,288):
        usb=r.get('usb_cdc_recovery')
        if dc or pc:
            require(usb is None and '/r2_usb_cdc_recovery/' not in commands,'USB recovery leaked into DC/PC')
        else:
            require(usb=={'manifest_sha256':sha(out/'source/cmake/usb-cdc-recovery.json'),
                'generator_sha256':sha(out/'source/tools/usb_cdc_recovery.py'),
                'patch_sha256':sha(out/'source/cmake/usb-cdc-recovery.patch')},'USB recovery receipt')
            pinned_usb=json.loads((out/'source/cmake/usb-cdc-recovery.json').read_text())
            require(json.loads((out/'target/r2_usb_cdc_recovery/manifest.json').read_text())==pinned_usb,'USB generated manifest')
            require(sha(out/'source/cmake/usb-cdc-recovery.patch')==pinned_usb['patch_sha256'],'USB patch hash')
            for entry in pinned_usb['files']:
                candidates=[c['file']for c in json.loads(commands)if c['file'].endswith('/'+entry['leaf'])]
                require(len(candidates)==1 and candidates[0].endswith('/r2_usb_cdc_recovery/'+entry['leaf']),'Unique USB compiled owner: '+entry['leaf'])
                require(sha(out/'target/r2_usb_cdc_recovery'/entry['leaf'])==entry['output_sha256'],'USB generated output hash')
            require('R2_USB_CDC_RECOVERY=1' in commands,'Periodic console RX readiness integration')
    if r.get('usb_source_stream') and tuple(map(int,r['version'].split('.'))) >= (0,15,353):
        usb_common=out/'target/r2_nrf_usbd_common.c'
        pinned=json.loads((out/'source/cmake/usb-dma-health.json').read_text())
        require(sha(usb_common)==pinned['fixed'],'USB common/resume generated hash')
        require('#define NRF_USBD_COMMON_USE_WORKAROUND_FOR_ANOMALY_211 1' in usb_common.read_text(),
                'Nordic supported USB frame-only resume workaround disabled')
        common_commands=[c for c in json.loads(commands) if c['file'].endswith('/r2_nrf_usbd_common.c')]
        require(len(common_commands)==1,'Unique USB common compiled owner')
        require('NRF_USBD_COMMON_USE_WORKAROUND_FOR_ANOMALY_211=' not in str(common_commands),
                'USB resume workaround overridden by compiler flags')
        awake_control=r.get('usb_awake_control',False)
        require(('R2_USB_AWAKE_CONTROL=1' in str(common_commands))==awake_control,'USB PHY power policy compile binding')
        main_commands=[c for c in json.loads(commands) if c['file'].endswith('/src/main.c')]
        require(len(main_commands)==1 and ('R2_USB_AWAKE_CONTROL=1' in str(main_commands))==awake_control,'USB awake status compile binding')
        if awake_control:
            require(gm7 and r['profile'] in ('GM','RC','MESH'),'USB awake control profile')
            require(r.get('usb_power_policy')=='PHY_AWAKE_DIAGNOSTIC_BUS_SUSPEND_PRESERVED','USB awake control declaration')
    if r.get('rc1_preferred', False):
        rc_commands=[c for c in json.loads(commands) if c['file'].endswith('/src/rc_dynamic_service.c')]
        require(gm7 and r['profile'] in ('RC','MESH') and len(rc_commands)==1 and 'R2_RC1_PREFERRED=1' in str(rc_commands),
                'RC1 preference compile binding')
    else:
        require('R2_RC1_PREFERRED=1' not in commands, 'Unexpected RC1 preference')
    if gm7 and tuple(map(int,r['version'].split('.'))) >= (0,15,202):
        require_tz_compile_mode(json.loads(commands))
    ui_partial_enabled='R2_UI_PARTIAL_JOBS=1' in commands
    ui_partial_expected=gm7 and r['profile'] in ('GM','RC','MESH') and tuple(map(int,r['version'].split('.')))>=(0,15,324)
    require(ui_partial_enabled==ui_partial_expected,'Production partial UI definition mismatch')
    compact_shadow=tuple(map(int,r['version'].split('.')))>=(0,15,366)
    ui_partial=ui_partial_accounting(out,ui_partial_enabled,ui_partial_objects,passive,compact_shadow,
                                     tuple(map(int,r['version'].split('.')))>=(0,15,370),ht1=ht1,minimap=position,proximity_bytes=proximity_bytes,
                                     saver_power='-DR2_TIMING_DIAGNOSTICS=1' in commands,
                                     always_visible=not ht1 and tuple(map(int,r['version'].split('.')))>=(0,15,469),
                                     zephyr45=tuple(map(int,r['version'].split('.')))>=(0,15,447))
    # TZ1 wire/cache allocation is208B versus the inspected .201 GM/RC image.
    # Source205 adds a bounded64B for leased TZ snapshots used by the UI.
    # Charge it to its own bounded feature allocation, not the RC8 allowance.
    # Radio/USB buffers, stacks and the absolute1024B floor stay unchanged.
    tz_allowance=(272 if tuple(map(int,r['version'].split('.'))) >= (0,15,205) else 208) if gm7 and 'R2_TZ_WIRE=1' in commands else 0
    auto_tz_allowance=256 if gm7 and 'R2_TZ_AUTO=1' in commands else 0
    # .210 UI mutable symbols total18145B (including the unchanged12800B
    # framebuffer). Bound the new menu/control state separately from TZ/RC8;
    # existing stacks, buffers and the absolute1024B floor do not increase.
    menu_allowance=128 if gm7 and tuple(map(int,r['version'].split('.')))>=(0,15,211) else 0
    # .213 own-device GM/RC ELF writable totals: main3711, UI18193,
    # LoRa service1247, driver455 =23606B. .215 adds bounded OTA-name,
    # actual packet strength/activity and coarse-display/fit provenance state.
    # Count all affected linked objects (including every copied model), cap the
    # whole addition at256B, and retain the original RC8/TZ/menu/stack floors.
    lora_display_allowance=256 if gm7 and tuple(map(int,r['version'].split('.')))>=(0,15,215) and (common or int(r.get('lora_transmitter_factory','0'),16)) else 0
    # .215 actual GM/RC affected objects total23795B. Bound the entire new
    # half-duplex/probe/TZ/rate addition, including all copied UI snapshots.
    lora_stage2_allowance=(1536 if passive and tuple(map(int,r['version'].split('.')))>=(0,15,251) else 512) if lora_display_allowance and tuple(map(int,r['version'].split('.')))>=(0,15,216) else 0
    # .272's exact affected-object increment is1510B. Schedule3 adds only
    # sparse-fit scalars and a copied committed model, with no history array,
    # stack or buffer increase. Charge this separately, bounded at128B; the
    # original stage2 ceiling and absolute1024B RAM floor remain visible.
    lora_enhanced_allowance=128 if (slow or r.get('lora_bw_experiment')) and tuple(map(int,r['version'].split('.')))>=(0,15,273) else 0
    # LAB fast keeps4x48B audits; LAB slow keeps1x48B. Compare with the
    # unchanged40B SLOW baseline and bound each explicit profile increment.
    lab_audit_allowance=(8 if slow else 160) if r.get('lora_bw_experiment') else 0
    if lab_audit_allowance:require(lab_audit_bytes==(48 if slow else 192),'Laboratory selected-profile audit allocation')
    lab_audit_added=max(0,lab_audit_bytes-40) if lab_audit_allowance else 0
    require(lab_audit_added<=lab_audit_allowance,'Laboratory audit exceeds its selected-profile increment')
    # .320 descriptive label keys reuse the existing75B model strings.
    # Charge exactly the new24B factory tuple independently of LoRa servo state.
    ui_label_cache_added=0
    if ui_label_cache_allocation is not None:
        require(tuple(map(int,r['version'].split('.')))>=(0,15,320),'Unexpected UI label cache')
        require(ui_label_cache_allocation==dict(bytes=24,section='bss',type='SHT_NOBITS'),'UI descriptive factory tags exceed24B')
        ui_label_cache_added=24
    if gm7 and r['profile'] in ('GM','RC','MESH') and tuple(map(int,r['version'].split('.')))>=(0,15,320):
        require(ui_label_cache_added==24,'Missing independently bounded UI label keys')
    manual_role_added=0
    if passive and tuple(map(int,r['version'].split('.')))>=(0,15,347):
        require(manual_role_objects.get('mode_request')==4,'Missing bounded manual role request')
        peers=4 if slow and not r.get('lora_bw_experiment') else 1
        require(manual_role_objects.get('replay')==96*peers and manual_role_objects.get('replay_emitters')==8*peers,'Emitter replay allocation changed')
        manual_role_added=(manual_role_objects.get('role',0)-1280 if slow and r.get('lora_fixed500_experiment') else 0)+4+manual_role_objects.get('replay',0)-96+manual_role_objects.get('replay_emitters',0)
        require(0<manual_role_added<=1792,'Separate RX/TX role storage and emitter replay exceed1792B')
    # The RX standby observer and its published snapshot are independent
    # of the sparse clock servo. Charge only their exact linked objects.
    power_enabled=standard and tuple(map(int,r['version'].split('.'))) >= (0,15,536)
    require(power_objects==({'power':80,'power_view':80} if power_enabled else {}),
            'Unexpected standby shadow memory layout')
    require(('r2_lora_power_json' in linked_names)==power_enabled,'Standby diagnostic membership')
    power_bytes=sum(power_objects.values())
    lora_stage2_total=max(0,sum(lora_display_mutable.values())-23795)
    lora_stage2_added=max(0,sum(lora_display_mutable.values())-23795-rf_group_added-ui_label_cache_added-ui_partial['composite_bytes']-manual_role_added-minimap_bytes-proximity_bytes-power_bytes)
    lora_enhanced_added=max(0,lora_stage2_added-1510-lab_audit_added) if lora_enhanced_allowance else 0
    require(lora_enhanced_added<=lora_enhanced_allowance,'Sparse LoRa servo exceeds128B added native state')
    if lora_stage2_allowance:
        require(lora_stage2_added<=lora_stage2_allowance+lora_enhanced_allowance+lab_audit_allowance,'LoRa runtime exceeds its bounded mutable state allocation: '+str(lora_display_mutable))
        require((({'lp_decode','lp_tx_reserve_control','lp_rx_follow','lp_tx_start','r2_lora_hw_passive_configure','r2_lora_shadow_publish'}| (set() if r.get('lora_tx_diagnostic') else {'lp_encode'})) if passive else {'rc8_probe_encode','rc8_probe_decode','r2_lora_hw_idle','r2_lora_tz_publish'})<=linked_names,'Missing selected LoRa integration')
    lora_display_added=max(0,sum(lora_display_mutable.values())-23606-rf_group_added-ui_label_cache_added-ui_partial['composite_bytes']-manual_role_added-minimap_bytes-proximity_bytes-power_bytes)
    if lora_display_allowance:
        require(({'r2_lora_name_publish','lp_context'} if passive else {'r2_lora_name_publish','rc8_name_encode','rc8_name_decode'})<=linked_names,'Missing authenticated LoRa metadata')
        require(all(lora_display_mutable.values()),'Missing linked LoRa display allocation accounting')
        require(lora_display_added<=lora_display_allowance+lora_stage2_allowance+lora_enhanced_allowance+lab_audit_allowance,'LoRa name/display state exceeds bounded addition')
    if menu_allowance:
        require({'r2_ui_press','r2_ui_menu_result','r2_service_ble_rx'}<=linked_names,'Missing ordinary menu/receive controls')
        require(0<ui_mutable_bytes-ui_partial['composite_bytes']-proximity_bytes<=18145+menu_allowance+lora_stage2_allowance+rf_ui_added,'Menu exceeds128B added mutable UI state')
    if auto_tz_allowance:
        require(tuple(map(int,r['version'].split('.')))>=(0,15,206),'Unexpected automatic TZ version')
        data=allocations.get('r2_tz_data',[]);state=allocations.get('tz_selector',[])
        require(len(data)==1 and 0<data[0]['size']<=16384,'Automatic TZ flash data budget')
        require(len(state)==1 and state[0]['size']<=40,'Automatic TZ selector state budget')
        with (out/'target/zephyr/zephyr.elf').open('rb') as stream:
            selected=ELFFile(stream);symbol=data[0]
            section=selected.get_section_by_name(symbol['section'])
            require(section is not None and not (section['sh_flags']&1),'TZ image must be read-only')
            begin=symbol['address']-section['sh_addr']
            image=section.data()[begin:begin+symbol['size']]
            require(len(image)==symbol['size'],'Truncated linked TZ image')
        require(hashlib.sha256(image).hexdigest()==r.get('time_zone',{}).get('database_sha256'),'Linked TZ image identity mismatch')
        if (out/'source/data/packed.json').exists():
            packed = json.loads((out/'source/data/packed.json').read_text())
            require(packed['image_bytes']==len(image) and
                    packed['header_sha256']==sha(out/'source/data/time_zone_packed.h') and
                    packed['manifest_sha256']==sha(out/'source/data/manifest.json') and
                    all(r['time_zone'].get(k)==v for k,v in packed.items()),
                    'Packed TZ source or receipt mismatch')
        # .205 same normal configuration leaves4372B. Charge at most256B for
        # the complete auto feature, including position, queue and snapshots.
        require(0x20040000-ram_end+menu_allowance+lora_display_allowance+lora_stage2_allowance+rf_added+manual_role_added+rx_recovery_added+proximity_bytes>=4372-256,'Automatic TZ exceeds256B added static state')
        require(r.get('time_zone',{}).get('mode') in ('auto','manual-zone','manual-offset'),'Missing TZ build binding')
        tz=r['time_zone']
        require(tz['mode_number']=={'manual-offset':0,'manual-zone':1,'auto':2}[tz['mode']],'TZ mode binding disagreement')
        for option,key in [('MODE','mode_number'),('MANUAL_ID','id'),('MANUAL_MIN','offset_min')]:
            require('-DR2_TZ_'+option+'='+str(tz[key]) in commands,'TZ compiled configuration disagreement')
    if not dc and tuple(map(int,r['version'].split('.'))) >= (0,15,63):
        rx=re.search(r'^CONFIG_BT_CTLR_RX_BUFFERS=(\d+)$',config,re.M)
        work=re.search(r'^CONFIG_SYSTEM_WORKQUEUE_STACK_SIZE=(\d+)$',config,re.M)
        minimum_rx = 12 if gm7 and tuple(map(int,r['version'].split('.'))) >= (0,15,375) else 8
        require(rx is not None and int(rx[1])>=minimum_rx,'Insufficient native RX reserve')
        require(work is not None and int(work[1])>=5120,'Insufficient workqueue stack')
        require(0x20040000-ram_end>=1024,'Insufficient static RAM margin')
    if gm7:
        isr=re.search(r'^CONFIG_ISR_STACK_SIZE=(\d+)$',config,re.M)
        require(isr is not None and int(isr[1])>=(3072 if tuple(map(int,r['version'].split('.'))) >= (0,15,180) else 2176),'Insufficient GM7 ISR stack')
        if tuple(map(int,r['version'].split('.'))) >= (0,15,180):
            require('# CONFIG_FPU is not set' in config,'Crash capture requires FPU disabled')
        if tuple(map(int,r['version'].split('.'))) >= (0,15,175):
            require('CONFIG_EXTRA_EXCEPTION_INFO=y' in config,'Missing GM7 integer fault capture')
    for line in [('CONFIG_ROM_END_OFFSET=0' if passive or fit else 'CONFIG_ROM_END_OFFSET=0x6000'),'CONFIG_FLASH=y','CONFIG_USB_DEVICE_STACK=y','CONFIG_WATCHDOG=y']:
        require(line in config,'Required configuration: '+line)
    if gm7 and tuple(map(int,r['version'].split('.'))) >= (0,15,188):
        require(sum(q['file'].endswith('/src/gm7_snapshot_witness.S')for q in json.loads(commands))==1,'Missing/duplicate snapshot witness translation unit')
    if tuple(map(int,r['version'].split('.'))) >= (0,15,166):
        require(('/protocol/gnss_diagnostics.c' in commands)==(not dc and not pc),
                'GNSS diagnostic codec membership mismatch')
    if not dc and tuple(map(int,r['version'].split('.'))) >= (0,15,101):
        units=json.loads(commands)
        aux=[x['file'] for x in units if x['file'].endswith('/lll_scan_aux.c')]
        require(len(aux)==1 and aux[0].endswith('/gm7_controller/lll_scan_aux.c' if gm7 else '/r2_radio_controller/lll_scan_aux.c'),
                'Missing/duplicate pinned AUX initiation diagnostic source')
    diagnostic=r.get('controller_diagnostics',False)
    require(type(diagnostic) is bool,'Invalid diagnostic variant flag')
    require(not diagnostic or not (dc or pc),'Diagnostic variant leaked into DC/PC')
    prepare_capture=tuple(map(int,r['version'].split('.'))) >= (0,15,156) and not (dc or pc)
    observer=diagnostic or prepare_capture
    require(('/src/controller_diag.c' in commands)==observer,'Diagnostic observer source mismatch')
    require(('/gm7_controller/ull.c' in commands if gm7 else '/r2_controller_diag/ull.c' in commands)==observer,'Diagnostic controller hook mismatch')
    require(('R2_CONTROLLER_FAULT_CAPTURE=1' in commands)==prepare_capture,'Prepare capture compiler mode mismatch')
    require(('R2_CONTROLLER_DIAGNOSTICS=1' in commands)==diagnostic,'Diagnostic compiler mode mismatch')
    if tuple(map(int,r['version'].split('.'))) >= (0,15,155):
        fault_diag=r.get('controller_fault_diagnostics')
        if dc or pc:
            require(fault_diag is None,'Fault diagnostics leaked into DC/PC receipt')
            require('/src/controller_snapshot.c' not in commands and '/r2_controller/ll_sw/ull_peripheral.c' not in commands,
                    'Fault diagnostics leaked into DC/PC controller')
        else:
            require(fault_diag=={'manifest_sha256':sha(out/'source/cmake/controller-fault-diag.json'),
                                'patch_sha256':sha(out/'source/cmake/controller-fault-diag.patch')},
                    'Fault diagnostic patch/manifest receipt mismatch')
            manifest=json.loads((out/'source/cmake/controller-fault-diag.json').read_text())
            require(manifest['patch_sha256']==fault_diag['patch_sha256'],'Fault diagnostic patch identity mismatch')
            units=json.loads(commands)
            for suffix,expected in [('ticker/ticker.c','/r2_controller/ticker/ticker.c'),
                                    ('ll_sw/ull_peripheral.c','/r2_controller/ll_sw/ull_peripheral.c'),
                                    ('ll_sw/ull.c','/gm7_controller/ull.c' if gm7 else '/r2_controller_diag/ull.c' if observer else '/r2_controller/ll_sw/ull.c')]:
                candidates=[c['file'] for c in units if c['file'].endswith('/'+suffix) or
                            suffix=='ll_sw/ull.c' and c['file'].endswith('/gm7_controller/ull.c' if gm7 else '/r2_controller_diag/ull.c')]
                require(len(candidates)==1 and candidates[0].endswith(expected),'Fault diagnostic controller membership: '+suffix)
            for name,hashes in manifest['files'].items():
                relative=Path(name).relative_to('subsys/bluetooth/controller')
                generated=(out/'target/r2_controller'/relative).read_bytes()
                if name.endswith('ticker/ticker.c') and (0,15,194) <= tuple(map(int,r['version'].split('.'))) < (0,15,447):
                    # Verify the upstream correction, then the pinned diagnostic body.
                    before=b'while (user->first != user->last)'
                    after=b'while (user->first != user->middle)'
                    require(generated.count(after)==1 and before not in generated,'Ticker inquiry boundary correction missing')
                    generated=generated.replace(after,before)
                require(hashlib.sha256(generated).hexdigest()==hashes['after'],'Generated fault diagnostic hash: '+name)
    if tuple(map(int,r['version'].split('.'))) >= (0,15,156):
        prepare=r.get('controller_prepare_capture')
        if dc or pc:
            require(prepare is None,'Prepare capture leaked into DC/PC receipt')
        else:
            mode='verbose' if diagnostic else 'failure-only'
            expected_prepare={'mode':mode,
                'manifest_sha256':sha(out/'source/cmake/controller-prepare-diag.json'),
                'patch_sha256':sha(out/'source/cmake/controller-prepare-fault.patch'),
                'generator_sha256':sha(out/'source/tools/controller_diag_hooks.py')}
            context=tuple(map(int,r['version'].split('.'))) >= (0,15,163) and not diagnostic
            if tuple(map(int,r['version'].split('.'))) >= (0,15,163):
                expected_prepare['lll_context']=None if diagnostic else {
                    'manifest_sha256':sha(out/'source/cmake/controller-prepare-context.json'),
                    'generator_sha256':sha(out/'source/tools/controller_prepare_context.py')}
            require(prepare==expected_prepare,'Prepare observer receipt mismatch')
            if tuple(map(int,r['version'].split('.'))) >= (0,15,163):
                pipeline='lll_prepare_pipeline.c' if tuple(map(int,r['version'].split('.'))) >= (0,15,447) else 'lll.c'
                if pipeline!='lll.c':
                    require(sum(c['file'].endswith('/nordic/lll/lll.c') for c in json.loads(commands))==1,'Unique Nordic LLL')
                require((('/r2_controller_diag/'+pipeline) in commands)==context,'LLL context source mode mismatch')
                candidates=[c['file'] for c in json.loads(commands) if c['file'].endswith('/'+pipeline)]
                require(len(candidates)==1,'Missing/duplicate LLL core')
                if context:
                    pinned_context=json.loads((out/'source/cmake/controller-prepare-context.json').read_text())
                    require(json.loads((out/'target/r2_controller_diag/lll-context-manifest.json').read_text())==pinned_context,'LLL generated manifest mismatch')
                    require(sha(out/'target/r2_controller_diag'/pipeline)==pinned_context['output_sha256'],'LLL context hash mismatch')
                    require(sha(out/'source/cmake/controller-prepare-context.patch')==pinned_context['patch_sha256'],'LLL context patch hash mismatch')
            pinned=json.loads((out/'source/cmake/controller-prepare-diag.json').read_text())
            generated=json.loads((out/'target/r2_controller_diag/manifest.json').read_text())
            require(pinned['failure_patch_sha256']==prepare['patch_sha256'],'Prepare patch hash mismatch')
            require(generated=={'input_sha256':pinned['input_sha256'],
                'output_sha256':pinned['output_sha256'][mode],'class':'PREPARE_FIFO_OBSERVATION_ONLY',
                'mode':mode,'capacity':7,'assertion_unchanged':True,
                'manifest_sha256':prepare['manifest_sha256']},'Prepare generated manifest/mode mismatch')
            require(sha(out/'target/r2_controller_diag/ull.c')==pinned['output_sha256'][mode],
                    'Prepare generated ULL hash mismatch')
    if tuple(map(int,r['version'].split('.'))) >= (0,15,163):
        radio_fixes=r.get('controller_radio_fixes')
        if tuple(map(int,r['version'].split('.'))) >= (0,15,447):
            require(radio_fixes is None and '/r2_radio_fixes/' not in commands,'Unexpected legacy radio patch')
            if not dc:
                for leaf in ('radio.c','lll_conn.c'):
                    require(sum(c['file'].endswith('/'+leaf) and '/ll_sw/nordic/' in c['file'] for c in json.loads(commands))==1,'Unique Nordic radio source: '+leaf)
        elif dc or pc:
            require(radio_fixes is None,'Radio fixes leaked into DC/PC')
            require('/r2_radio_fixes/' not in commands,'Radio fixes source leaked into DC/PC')
        else:
            require(radio_fixes=={'manifest_sha256':sha(out/'source/cmake/controller-radio-fixes.json'),
                'generator_sha256':sha(out/'source/tools/controller_radio_fixes.py')},'Radio fixes receipt mismatch')
            pinned_radio=json.loads((out/'source/cmake/controller-radio-fixes.json').read_text())
            require(json.loads((out/'target/r2_radio_fixes/manifest.json').read_text())==pinned_radio,'Radio fixes generated manifest mismatch')
            require(sha(out/'source/cmake/controller-radio-fixes.patch')==pinned_radio['patch_sha256'],'Combined radio patch identity mismatch')
            for upstream in pinned_radio['upstream']:
                require(sha(out/'source/cmake'/upstream['patch'])==upstream['patch_sha256'],'Upstream radio patch identity mismatch')
            for name,hashes in pinned_radio['files'].items():
                leaf=Path(name).name
                candidates=[c['file']for c in json.loads(commands)if c['file'].endswith('/'+leaf)]
                require(len(candidates)==1 and candidates[0].endswith('/r2_radio_fixes/'+leaf),'Radio fixes source membership: '+leaf)
                require(sha(out/'target/r2_radio_fixes'/leaf)==hashes['output_sha256'],'Radio fixes generated hash: '+leaf)
    if tuple(map(int,r['version'].split('.'))) >= (0,15,190):
        aux=r.get('scan_aux_context')
        if dc or pc:
            require(aux is None and '/r2_scan_aux_context/' not in commands,'Periodic AUX correction leaked into DC/PC')
        else:
            require(aux=={'manifest_sha256':sha(out/'source/cmake/scan-aux-context.json'),
                'generator_sha256':sha(out/'source/tools/scan_aux_context.py'),
                'patch_sha256':sha(out/'source/cmake/scan-aux-context.patch')},'Periodic AUX correction receipt')
            pinned_aux=json.loads((out/'source/cmake/scan-aux-context.json').read_text())
            require(json.loads((out/'target/r2_scan_aux_context/manifest.json').read_text())==pinned_aux,'Periodic AUX generated manifest')
            require(sha(out/'source/cmake/scan-aux-context.patch')==pinned_aux['patch_sha256'],'Periodic AUX patch hash')
            candidates=[c['file']for c in json.loads(commands)if c['file'].endswith('/ull_scan_aux.c')]
            require(len(candidates)==1 and candidates[0].endswith('/r2_scan_aux_context/ull_scan_aux.c'),'Unique periodic AUX source')
            require(sha(out/'target/r2_scan_aux_context/ull_scan_aux.c')==pinned_aux['output_sha256'],'Periodic AUX output hash')
            require('CONFIG_BT_CTLR_SYNC_PERIODIC=y' in config.splitlines() and 'CONFIG_BT_CTLR_SCAN_AUX_USE_CHAINS=y' not in config.splitlines(),'Reviewed non-chain periodic AUX configuration')
    if gm7:
        require(r.get('gm7_controller')=={
            'manifest_sha256':sha(out/'source/cmake/gm7-controller.json'),
            'generator_sha256':sha(out/'source/tools/gm7_controller_hooks.py')},'GM7 generator/manifest binding')
        gm7_inputs=[out/'target/r2_controller_diag/ull.c',
                    out/'target/r2_radio_controller/lll_scan.c',
                    out/'target/r2_radio_controller/lll_scan_aux.c',
                    out/'target/r2_precision_controller/ull_adv_sync.c']
        spec=importlib.util.spec_from_file_location('gm7_bound_generator',out/'source/tools/gm7_controller_hooks.py')
        module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory(prefix='ptob-gm7-inspect-') as tmp:
            hci_input=Path(tmp)/'input/hci_driver.c'
            hci_input.parent.mkdir()
            hci_input.write_bytes((out/'target/gm7_controller/hci_driver.input').read_bytes())
            generated=module.generate(*gm7_inputs,Path(tmp),hci_input)
            require(generated==json.loads((out/'target/gm7_controller/manifest.json').read_text()),'GM7 composed controller manifest')
            for leaf,entry in generated.items():
                require(sha(out/'target/gm7_controller'/leaf)==entry['output_sha256'],'GM7 exact composed hook: '+leaf)
                candidates=[c['file']for c in json.loads(commands)if c['file'].endswith('/'+leaf)]
                require(len(candidates)==1 and candidates[0].endswith('/gm7_controller/'+leaf),'GM7 unique compiled owner: '+leaf)
        if 'tools/flash_thread_guard.py' in r['sources']:
            require(r.get('flash_thread_guard')=={'generator_sha256':sha(out/'source/tools/flash_thread_guard.py')},'Flash THREAD guard generator binding')
            require('CONFIG_SOC_FLASH_NRF_RADIO_SYNC_TICKER=y' in config.splitlines(),'Native GM flash synchronization backend')
            spec=importlib.util.spec_from_file_location('flash_thread_bound_generator',out/'source/tools/flash_thread_guard.py')
            module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
            with tempfile.TemporaryDirectory(prefix='ptob-flash-thread-inspect-') as tmp:
                original=Path(tmp)/'input/soc_flash_nrf_ticker.c';original.parent.mkdir()
                original.write_bytes((out/'target/gm7_flash/soc_flash_nrf_ticker.input').read_bytes())
                generated=module.generate(original,Path(tmp)/'output')
                require(generated==json.loads((out/'target/gm7_flash/manifest.json').read_text()),'Flash THREAD generated manifest')
                require(sha(out/'target/gm7_flash/soc_flash_nrf_ticker.c')==generated['output_sha256'],'Flash THREAD exact composed source')
                candidates=[c['file']for c in json.loads(commands)if c['file'].endswith('/soc_flash_nrf_ticker.c')]
                require(len(candidates)==1 and candidates[0].endswith('/gm7_flash/soc_flash_nrf_ticker.c'),'Flash THREAD unique compiled owner')
        for leaf in ['gm7_service.c','gm7_controller.c','gm7_clock.c','gm7_capture.c','gm7_owner.c','gm7_control.c','gm7_codec.c']:
            require(sum(c['file'].endswith('/'+leaf)for c in json.loads(commands))==1,'GM7 production membership: '+leaf)
        require('/src/ble_service.c' not in commands,'Retired GM coordinator owner compiled in GM7')
        require('CONFIG_BT_CTLR_PHY_2M=y' not in config,'GM7 management PHY changed ordinary ACL feature mask')
        with (out/'target/zephyr/zephyr.elf').open('rb') as f:
            symbols={s.name for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
        require('r2_gm7_controller_submit' in symbols and 'r2_network_tick' not in symbols,'GM7 live owner closure')
    else:
        require(r.get('gm7_controller') is None and r.get('flash_thread_guard') is None and '/gm7_controller/' not in commands and '/gm7_flash/' not in commands,'GM7 backend leaked into separate image')
    dts=(out/'target/zephyr/zephyr.dts').read_text()
    require(('/shared_provisioning/store.c' in commands) == (fit or common), 'Unexpected storage code membership')
    require(('R2_COMMON_IMAGE=1' in commands)==common, 'Common build flag mismatch')
    require(('R2_USB_MINIMAP=1' in commands)==chart, 'Unexpected chart writer')
    if chart:
        require('R2_HT1_MINIMAP=1' in commands and not minimap and
                re.search(r'ptob_map: partition@d5000\s*\{[^}]*reg\s*=\s*<\s*0xd5000\s+0x2000\s*>',dts),
                'Missing chart renderer or banks')
    if common:
        for label in (['ptob_enrollment'] if ht1 and not chart else ['ptob_enrollment','ptob_map']):
            node=re.search(label+r': partition@[a-f0-9]+\s*\{([^}]*)\}',dts)
            require(node and 'read-only;' not in node[1], 'Invalid setup partition')
        setup=(out/'source/src/provision.c').read_text()
        require(setup.count('flash_erase(')==setup.count('flash_write(')==1 and
                'address(s,k,bank,&base) && !flash_erase(nv,base,PS_PAGE)' in setup and
                'address(s,k,bank,&base) && !flash_write(nv,base+off,buf,n)' in setup and
                '!nrf_flash_sync_is_required()' in setup, 'Unreviewed setup write bounds')
        require({'ps_boot','ps_alias'} <= linked_names and {'ps_replace','ps_reconcile','ps_candidate'} <= linked_names
                and '/src/provision.c' in commands and 'CONFIG_FLASH_PAGE_LAYOUT=y' in config,
                'Common storage reader or writer mismatch')
    if fit:
        require({'ps_offset','ps_replace','ps_reconcile','ps_lookup','ps_scan'} <= linked_names,
                'Storage link test lost required code')
    if fit or common:
        require('CONFIG_FLASH_LOAD_SIZE='+('0xb1000' if ht1 and not chart else '0xaf000') in config.splitlines(),
                'Incorrect provisioning linker envelope')
        for start, size in [(0xdf000,0x2000),(0xd7000,0x8000),
                            (0xe4000,0x1000) if ht1 else (0xd5000,0x2000)]:
            require(re.search(r'partition@%x\s*\{[^}]*reg\s*=\s*<\s*0x%x\s+0x%x\s*>' %
                              (start,start,size), dts), 'Missing storage boundary '+hex(start))
    require(('R2_HT1=1' in commands)==ht1,'HT1 application definition mismatch')
    require(('R2_HT1_MINIMAP=1' in commands)==bool(minimap or chart),'HT1 minimap compile membership mismatch')
    if ht1:
        require('CONFIG_BOARD_HT1=y' in config and 'heltec,mesh-node-t1' in dts and
                'CONFIG_USB_DEVICE_PRODUCT="PToB HT1 GM/RC Development"' in config,
                'HT1 board, device tree or USB product mismatch')
        require(all(label in dts for label in ('gnss_reset:', 'tft_button_aux:', 'lora_dio1:')) and
                not any(label in dts for label in ('lora_ctx:', 'lora_csd:', 'lora_fem_power:')),
                'HT1 radio/display wiring owner mismatch')
        require(('.rc7_boot_rc=true' in (out/'r2_enrollment.h').read_text()) == (r['profile']=='RC'),
                'HT1 boot role mismatch')
    if dc and 'src/dc_gnss.c' in r['sources']:
        require(r.get('dc_gnss_bridge') is True,'Missing DC GNSS bridge receipt')
        require('/src/dc_gnss.c' in commands and '/src/dc_gnss_transport.c' in commands and 'cdc_acm_gnss' in dts,'Missing DC GNSS serial function')
    else:
        require('/src/dc_gnss.c' not in commands and '/src/dc_gnss_transport.c' not in commands and 'cdc_acm_gnss' not in dts,'DC GNSS bridge leaked into GM/RC')
    for feature in [('R2_DC_PROFILE=1' if dc else 'R2_RC_PROFILE=1'),'R2_USB_SOURCE_STREAM=1','R2_USB_SOF_PROBE=1']:
        require(feature in commands,'Missing standard RC7 feature: '+feature)
    if pc:
        require(r.get('awake_only') is True and r.get('profile_toggleable') is False and r.get('relay_transmit') is False,'PC receipt contract')
        require('R2_PC_PROFILE=1' in commands and '/src/pc_profile_service.c' in commands and '/src/pc_experiment.c' in commands,'Missing PC owner')
        require(not any(x in commands for x in ['/src/rc_profile_service.c','/src/ble_service.c','/src/radio_service.c','/src/relay_service.c','/src/direct_connect.c']),'PC contains ordinary profile owners')
        enrollment=(out/'r2_enrollment.h').read_text()
        auto=r.get('pc_auto_direct_gm',False)
        require(auto == (r['pc_parent']=='auto'),'PC automatic-parent receipt mismatch')
        parent='0000000000000000' if auto else r['pc_parent']
        require('.rc7_leaf=true' in enrollment and '.rc7_boot_rc=true' in enrollment and
                '.rc7_boot_parent=UINT64_C(0x'+parent+')' in enrollment,'PC leaf/parent binding')
        require(('R2_PC_AUTO_PARENT=1' in commands)==auto,'PC automatic-parent build mismatch')
        with (out/'target/zephyr/zephyr.elf').open('rb') as f:
            symbols={s.name for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
        require(not any(x in symbols for x in ['r2_normal_service_configure','r2_normal_service_run','r2_radio_service_gm_start','r2_dc_poll']),'PC linked ordinary timing owner')
        require('CONFIG_CLOCK_CONTROL_NRF_K32SRC_SYNTH=y' in config,'PC awake clock configuration changed')
    else:
        require('R2_PC_PROFILE=1' not in commands and '/src/pc_' not in commands,'PC leaked into ordinary image')
    if dc:
        require('# CONFIG_BT is not set' in config and not re.search(r'^CONFIG_BT\w*=y$',config,re.M),'DC Bluetooth enabled')
        require(r.get('enrollment_mode')=='NONE_DC_LOCAL_GNSS' and r.get('ble_enabled') is False and
                r.get('profile_toggleable') is False and r.get('relay_hops')==0,'DC profile contract')
        require(not any(x in commands for x in ['R2_RC_PROFILE=1','R2_NATIVE_BLE=1','R2_SWITCHABLE_FIELD=1',
                '/src/ble_service.c','/src/rc_dynamic_service.c','/src/radio_capture.c',
                '/protocol/group_auth.c','/subsys/bluetooth/']),'DC contains mesh/controller owners')
        require('psk' not in (out/'r2_enrollment.h').read_text().lower(),'DC enrollment contains a group key')
        with (out/'target/zephyr/zephyr.elf').open('rb') as f:
            symbols={s.name for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
        require(not any(x in symbols for x in ['bt_enable','bt_le_scan_start','bt_le_adv_start',
                'r2_service_profile','r2_radio_capture_enable','r2_uc_start']),'DC radio/switch symbols')
        require('r2_dc_poll' in symbols and 'r2_usb_source_request' in symbols,'Missing DC publisher/USB interface')
        usb_stack=re.search(r'^CONFIG_USB_NRFX_WORK_QUEUE_STACK_SIZE=(\d+)$',config,re.M)
        require(usb_stack is not None and int(usb_stack[1])>=2048,'Insufficient DC USB worker stack')
        require(0x20040000-ram_end>=1024,'Insufficient DC static RAM margin')
    private_sha=sha(out/'r2_enrollment.h')
    transmitter=r.get('lora_transmitter_factory','0000000000000000')
    require(isinstance(transmitter,str) and re.fullmatch('[0-9a-f]{16}',transmitter),'Invalid LoRa binding')
    if common or int(transmitter,16):
        require(not dc and not pc,'LoRa binding outside ordinary GM/RC')
        if not common:
            entry=json.loads((out/'registry.json').read_text())['devices'].get(transmitter)
            require(entry is not None and entry['target'] in (('ht1','t096') if ht1 else ('t096',)),
                    'LoRa TX factory missing board metadata')
        macro='#define R2_LORA_TRANSMITTER_FACTORY UINT64_C(0x'+transmitter+')'
        require(macro in (out/'target/build_identity.h').read_text(),'LoRa private binding mismatch')
        require('/src/lora_hw.c' in commands and 'R2_LORA=1' in commands,'Missing LoRa owner')
        if tuple(map(int,r['version'].split('.'))) >= (0,15,447):
            require(all(k+'=y' in config for k in ['CONFIG_NRFX_SPIM','CONFIG_NRFX_TIMER','CONFIG_NRFX_GPPI']),'Missing LoRa peripheral owner')
        else:
            require('CONFIG_NRFX_SPIM1=y' in config and 'CONFIG_NRFX_TIMER4=y' in config,'Missing LoRa peripheral owner')
        # The measured0.15.122 normal-image margin is8740B. Preserve the
        # separately agreed4096B incremental RC8 ceiling as well as1024B gate.
        # .180-.186 GM have a separately verified512B retained crash record and
        #896B ISR allocation; neither changes the RC8 budget or absolute floor.
        require(0x20040000-ram_end+crash_allowance+hot_allowance+tz_allowance+auto_tz_allowance+menu_allowance+lora_display_allowance+lora_stage2_allowance+rf_added+manual_role_added+rx_recovery_added>=8740-4096,'RC8 exceeds4096B incremental static budget')
        if not common:
            private_sha=hashlib.sha256((private_sha+':lora-tx:'+transmitter).encode()).hexdigest()
    if dc or pc:
        with (out/'target/zephyr/zephyr.elf').open('rb') as f:
            names={s.name for s in ELFFile(f).get_section_by_name('.symtab').iter_symbols()}
        require(not any(s.startswith('r2_lora_') for s in names),'LoRa owner leaked into DC/PC')
        require('CONFIG_NRFX_SPIM1=y' not in config and 'CONFIG_NRFX_TIMER4=y' not in config,'LoRa peripherals leaked into DC/PC')
    if passive:
        profile='RAM_30_120_300' if slow else 'RAM_LAB_4_12'
        fixed=r.get('lora_fixed500_experiment',False)
        fixed_meta_360=fixed and tuple(map(int,r['version'].split('.')))>=(0,15,330)
        require(lr62==('R2_LORA_LR62=1' in commands),'LR62 native profile binding')
        fixed_profile='RAM_LR62_30_180' if lr62 else 'RAM_FIXED500_30_360' if fixed_meta_360 else 'RAM_FIXED500_30_300'
        if slow:
            require(r.get('passive_schedule')==dict(id=12 if lr62 else 8 if fixed else 7 if r.get('lora_bw_experiment') else 3,precision_us=30000000,discovery_us=0 if fixed else 120000000,
                    metadata_us=180000000 if lr62 else 360000000 if fixed_meta_360 else 300000000,rolling_hour_cap_us=90000000 if fixed else 108000000),'Enhanced passive schedule/cap binding')
        require(r.get('secondary_lora_class')==(fixed_profile if fixed else ('RAM_BW_SWEEP_30' if slow else 'RAM_BW_AB_4_12') if r.get('lora_bw_experiment') else 'RAM_DIAG_4_12' if r.get('lora_tx_diagnostic') else profile) and ('R2_LORA_PASSIVE_SLOW=1' if slow else 'R2_LORA_PASSIVE_FAST=1') in commands, 'Passive profile binding')
        require(r.get('runtime_state')=='RAM_ONLY' and r.get('passive_wire_version')==3,'RAM/wire cohort receipt')
        require(not ({'lp_store_load','lp_store_save','lp_store_prepare','lp_tx_restore','lp_checkpoint_carry'}&linked_names),'Persistence leaked into native LoRa owner')
        require(int(r['lora_backup_transmitter_factory'],16)==0,'Automatic backup emitter prohibited')
        # Application compilation units may not reference any NV driver API.
        # Zephyr's generic flash driver can remain linked; it is not a writer caller.
        import subprocess
        entries=json.loads(commands)
        compiler=(entries[0].get('arguments') or __import__('shlex').split(entries[0]['command']))[0]
        nm=str(Path(compiler).with_name('arm-zephyr-eabi-nm'))
        archive=out/'target/app/libapp.a'
        undefined=subprocess.check_output([nm,'-u',str(archive)],text=True)
        if tuple(map(int,r['version'].split('.')))<(0,15,309):
            require(not re.search(r'(?:flash_(?:read|write|erase)|nvs_(?:read|write|delete)|settings_(?:load|save|delete))\b',undefined),'Application NV dependency remains')
        else:
            require('/src/fault_boot.c' in commands and '/src/fault_store.c' in commands and
                    '-DR2_FAULT_DURABLE=1' in commands,'Missing startup-only fault store membership')
            checkpoint=r.get('timing_checkpoint',False)
            require(type(checkpoint) is bool and checkpoint==('-DR2_TIMING_CHECKPOINT=1' in commands),
                    'Timing checkpoint build binding')
            if checkpoint:
                require(slow and not ht1 and '/src/timing_checkpoint.c' in commands and
                        '/src/ht1_timing_store.c' in commands,'Dedicated timing checkpoint owner')
                tree=(out/'target/zephyr/zephyr.dts').read_text()
                require(re.search(r'partition@e3000\s*\{[^}]*reg\s*=\s*<\s*0xe3000\s+0x1000\s*>',tree),
                        'Missing exact diagnostic checkpoint page')
                require('CONFIG_SOC_FLASH_NRF_RADIO_SYNC_TICKER=y' in config,
                        'Timing checkpoints require the radio-synchronized flash driver')
                source=(Path(__file__).resolve().parents[1]/'src/timing_checkpoint.c').read_text()
                require('||!nrf_flash_sync_is_required()' in source and 'flash_erase(' not in source,
                        'Timing write must use the synchronized driver and never erase')
                timing_checkpoint=dict(start_address='0xe3000',bytes=4096,slots=64,automatic_erase=False,
                                       owner='timing_checkpoint.c',driver='RADIO_SYNC_TICKER')
            preferences=ht1 and 'src/ht1_preferences.c' in r['sources']
            require(('/src/ht1_preferences.c' in commands)==preferences,'HT1 preferences membership')
            if preferences:
                source=(out/'source/src/ht1_preferences.c').read_text()
                require('CONFIG_SOC_FLASH_NRF_RADIO_SYNC_TICKER=y' in config and
                        re.search(r'partition@e4000\s*\{[^}]*reg\s*=\s*<\s*0xe4000\s+0x1000\s*>',dts),
                        'HT1 dedicated preferences page and synchronized driver')
                require('||!nrf_flash_sync_is_required()' in source and 'flash_erase(' not in source and
                        source.count('flash_write(')==1 and 'DT_REG_ADDR(TIMER_PAGE)+4*slot,&value,4' in source,
                        'HT1 preferences require one synchronized word and no erase')
            # Restrict each NV owner to its own partition.
            owner_undefined=subprocess.check_output([nm,'-A','-u',str(archive)],text=True)
            for row in owner_undefined.splitlines():
                hit=re.search(r'\b(?:z_impl_|z_vrfy_)?((?:flash_(?:read|write|erase)|nvs_(?:read|write|delete)|settings_(?:load|save|delete)))\b',row)
                if hit:
                    known='fault_boot.c.obj' in row or checkpoint and 'timing_checkpoint.c.obj' in row
                    known=known or preferences and 'ht1_preferences.c.obj' in row and hit[1]=='flash_write'
                    if common and 'provision.c.obj' in row and hit[1] in ('flash_write','flash_erase'):
                        continue
                    require(known and hit[1] in ('flash_read','flash_write'),'Unapproved NV owner/call: '+row)
            require('flash_erase(' not in (Path(__file__).resolve().parents[1]/'src/fault_boot.c').read_text() and
                    'flash_write(' not in (Path(__file__).resolve().parents[1]/'src/fault_store.c').read_text(),'Boot-only no-erase boundary')
            metadata=object_mutable_bytes(out,'fault_boot.c')
            engine=object_mutable_bytes(out,'fault_store.c')
            require(metadata<=24 and engine==0,'Boot-only fault mutable budget')
            boot_fault_store=dict(sole_owner='fault_boot.c',calls=['flash_read','flash_write'],
                boot_metadata_bytes=metadata,erase_forbidden=True,
                metadata_mutable_bytes=metadata,metadata_budget_bytes=24,
                engine_mutable_bytes=engine,slots=16,bytes=8192,start_address='0xe1000',
                automatic_erase=False,runtime_writer=False,write_phase='STARTUP_BEFORE_RADIO_THEN_SEALED',
                transaction_budget_ms=500,driver_timeout='CHECKED_AROUND_CALLS_NOT_HARD_PREEMPTION',
                app_undefined_owners=owner_undefined,
                app_undefined_owners_sha256=hashlib.sha256(owner_undefined.encode()).hexdigest())


        if fault_retention is None:
            for name in ('r2_fault_capsule','r2_crash_record','r2_watchdog_capsule'):
                for q in allocations.get(name,[]):require(q['section']!='noinit','Operational retained state: '+name)
        require('rc8_probe_encode' not in linked_names and 'rc8_name_encode' not in linked_names,'Active RC8 companion leaked into passive image')
        require('/src/lora_service.c' not in commands and '/src/lora_passive_store.c' not in commands,'Passive owner membership')
        dts=(out/'target/zephyr/zephyr.dts').read_text()
        require('passive_lora_state' in dts and '0xd7000' in dts and '0x8000' in dts,'Missing dedicated passive ledger partition')
        suffix=':lora-passive:'+profile
        private_sha=hashlib.sha256((private_sha+suffix).encode()).hexdigest()
    if r.get('lora_tx_diagnostic'):
        require(not slow and r['profile']=='GM' and json.loads((out/'device.json').read_text())['device_id']==transmitter and 'R2_LORA_TX_DIAGNOSTIC=1' in commands,'Diagnostic TX exact/profile binding')
        private_sha=hashlib.sha256((private_sha+':tx-diagnostic:1').encode()).hexdigest()
    else:require('R2_LORA_TX_DIAGNOSTIC=1' not in commands,'Unexpected diagnostic TX')
    if r.get('lora_fixed500_experiment'):
        require(slow and not r.get('lora_bw_experiment') and not r.get('lora_tx_diagnostic') and 'R2_LORA_FIXED500_EXPERIMENT=1' in commands,'Fixed500 experiment binding')
        if tuple(map(int,r['version'].split('.')))>=(0,15,484):
            expected = radio_profiles('ht1' if ht1 else 't096', lr62, historical=not standard)
            version = tuple(map(int, r['version'].split('.')))
            if version < (0, 15, 510):
                expected.pop('HF')
            elif version < (0, 15, 513):
                # Original HF receivers shipped with the symbol-derived prior.
                expected['HF'].update(calibration='SYMBOL_PRIOR_UNQUALIFIED', rx_delay_ns=1680000)
            require('R2_LORA_DUAL_PROFILE=1' in commands and r.get('lora_profiles') == expected,
                    'Standard LoRa profiles for this firmware version')
            for name in ('MR', 'SR'):
                macro = 'R2_LORA_'+name+'_DELAY_NS'
                require(set(re.findall(macro+r'=(\d+)(?!\d)', commands)) ==
                        {str(expected[name]['rx_delay_ns'])}, 'Board profile delay binding')
        elif tuple(map(int,r['version'].split('.')))>=(0,15,475):
            require('R2_LORA_DUAL_PROFILE=1' in commands and r.get('lora_profiles')==dict(
                wire=3,default='LR',meta_s=360,LR=dict(schedule=8,sf=11,pair_s=30,train_s=180,fit_s=300),
                MR=dict(schedule=9,sf=10,pair_s=15,train_s=90,fit_s=150,calibration='USB_REQUIRED')),
                'Standard LoRa profile binding')
        event_delay=r.get('fixed500_experiment',{}).get('event_delay_ns')
        require(type(event_delay) is int and abs(event_delay)<=1000000000,'Fixed500 event correction range')
        require(set(re.findall(r'R2_LORA_FIXED500_EVENT_DELAY_NS=(-?\d+)(?!\d)',commands))=={str(event_delay)},'Fixed500 native event correction binding')
        require(r.get('fixed500_experiment')==dict(frequency_hz=922400000,sf=11,bandwidth_hz=500000,
            coding_rate='4/8',preamble=12,explicit_header=True,crc=True,source_hold_us=5000000,
            rx='META_HEADER_VALID_HOPPED_PAIR' if lr62 else 'CONTINUOUS_HEADER_VALID_CRC_CONFIRMED',event_delay_ns=event_delay,default_on=not lr62),'Fixed500 receipt')
        if standard:
            require(event_delay==0,'LR62 requires raw event timestamps')
        else:
            profile_binding='922400000_LR8_MR9_CR8_P30_15_M360' if tuple(map(int,r['version'].split('.')))>=(0,15,475) else '922400000_SF11_CR8_P30_M300'
            private_sha=hashlib.sha256((private_sha+':fixed500:'+profile_binding).encode()).hexdigest()
            private_sha=hashlib.sha256((private_sha+':event-delay-ns:'+str(event_delay)).encode()).hexdigest()
        if lr62:
            private_sha=hashlib.sha256((private_sha+':LR62_S12_P30_M180').encode()).hexdigest()
        if tuple(map(int,r['version'].split('.')))>=(0,15,288):
            expected_runtime=dict(ble_return_dwell_us=30000000,deferred_fault_ms=300000,
                precharge_lead_us=4000000,meta_launch_late_us=1000000 if lr62 else 3000000,operator_rearm=True,
                source_gap='EXACT_AUTHENTICATED_SCOPE_FUTURE_PRECISION',normal_export_authority=False)
            if tuple(map(int,r['version'].split('.')))>=(0,15,291):
                expected_runtime.update(context_change='FRESH_TRAIN_META_AFTER_QUIESCENCE',
                    unannounced_context_retry=True,train_indicator='COMPLETED_FOLLOW_CADENCE')
                require('r2_lora_console_poll' in linked_names,'Passive console health integration')
            if tuple(map(int,r['version'].split('.')))>=(0,15,292):
                expected_runtime.update(restart_hold_us=30000000,display_source_freshness='ORIGINAL_CAPTURE_INTERVAL')
            if tuple(map(int,r['version'].split('.')))>=(0,15,293):
                expected_runtime.update(ble_source_gate='FRESH_AUTHENTICATED_DELIVERED_ACQUISITION',
                    ble_source_quality_ns=1000,ble_source_phase_ns=1000,train_permission_indicator=True)
                require('r2_lora_source_status' in linked_names,'LoRa source refusal visibility')
            if tuple(map(int,r['version'].split('.')))>=(0,15,296):
                expected_runtime.update(receiver_watch='BOOT_CONTEXT_CACHE_PHYSICAL_PAIR_OBSERVER_V1',
                    early_time_pairs=1,causal_error_pairs=2,observer_export_authority=False)
                require('/src/lora_receiver_watch.c' in commands,'Compiled receiver watch missing')
                require({'lp_receiver_watch_meta','lp_receiver_watch_follow','lp_receiver_watch_time',
                    'lp_receiver_watch_fence','lp_rx_watch_sync','lp_rx_watch_follow'}<=linked_names,
                    'Linked physical receiver watch missing')
            if tuple(map(int,r['version'].split('.')))>=(0,15,367):
                expected_runtime.update(rc_ble_return_dwell_us=0)
            require(r.get('fixed500_runtime')==expected_runtime,'Fixed500 runtime policy binding')
            require({'lp_tx_rearm','r2_lora_ble_observe','r2_lora_ble_shadow_allowed'}<=linked_names,'Fixed500 runtime integration')
    else:require('R2_LORA_FIXED500_EXPERIMENT=1' not in commands,'Unexpected fixed500 experiment')
    if r.get('lora_bw_experiment'):
        require(passive and not r.get('lora_tx_diagnostic') and 'R2_LORA_BW_EXPERIMENT=1' in commands,'Bandwidth experiment profile binding')
        expected_experiment=dict(schedule=7 if slow else 5,arm_us=600000000 if slow else 240000000,one_arm_per_boot=True,common_grid_phase_us=400000,
            default_on=False,precision_sf=7,precision_bandwidth_hz=[41667,500000],
            assignment='ABBA_CURSOR_DIV2',control='SF12_BW500',hopping='UNCHANGED_64',
            accounting='CONSERVATIVE_NARROW_BOTH_ARMS',purpose='RAW_ENDPOINT_CHARACTERIZATION_ONLY')
        if slow:expected_experiment.update(precision_bandwidth_hz=[41667,62500,125000,250000,500000],assignment='FWD_REV_CURSOR_DIV2',hopping='FIXED_2_ACTUAL_ACCOUNTING',precision_channels=[16,48],arm_phy=[2,4,5,6,3],precision_us=30000000,sync_offset_us=7000000,follow_offset_us=2500000,follow_latest_us=4500000,frame_us=15000000,source_hold_us=5000000)
        require(r.get('bandwidth_experiment')==expected_experiment,'Bandwidth experiment receipt')
        private_sha=hashlib.sha256((private_sha+(':bw-experiment:SWEEP_SF7_SLOW30_600S_FIXED16_48' if slow else ':bw-experiment:ABBA_SF7_240S')).encode()).hexdigest()
    else:require('R2_LORA_BW_EXPERIMENT=1' not in commands,'Unexpected bandwidth experiment')
    if diagnostic:private_sha=hashlib.sha256((private_sha+':controller-diag:1').encode()).hexdigest()
    boot_rx=r.get('lora_boot_rx',False)
    require(('R2_LORA_BOOT_RX=1' in commands)==boot_rx,'LoRa boot RX definition binding')
    if boot_rx:
        require(slow and not r.get('lora_bw_experiment') and not r.get('lora_tx_diagnostic') and r['profile'] in ('GM','RC','MESH'),'LoRa boot RX profile')
        private_sha=hashlib.sha256((private_sha+':lora-boot-rx:1').encode()).hexdigest()
    boot_tx=r.get('lora_boot_tx',False)
    require(('R2_LORA_BOOT_TX=1' in commands)==boot_tx,'LoRa boot TX definition binding')
    if boot_tx:
        require(slow and gm7 and r['profile']=='GM' and not boot_rx and not r.get('lora_bw_experiment') and not r.get('lora_tx_diagnostic'),'LoRa boot TX profile')
        private_sha=hashlib.sha256((private_sha+':lora-boot-tx:1').encode()).hexdigest()
    if r.get('usb_awake_control',False):
        private_sha=hashlib.sha256((private_sha+':usb-awake-control:1').encode()).hexdigest()
    if r.get('rc1_preferred', False):
        private_sha=hashlib.sha256((private_sha+':rc1-preferred:1').encode()).hexdigest()
    if r.get('timing_checkpoint',False):
        require(timing_checkpoint is not None,'Timing checkpoint audit missing')
        private_sha=hashlib.sha256((private_sha+':timing-checkpoint:1').encode()).hexdigest()
    diversity = r.get('rc_diversity', False)
    require(('R2_RC_DIVERSITY=1' in commands) is diversity, 'RC relay cadence mismatch')
    if diversity:
        require(gm7 and r['profile'] == 'RC', 'RC relay cadence profile')
        private_sha=hashlib.sha256((private_sha+':rc-diversity:1').encode()).hexdigest()
    overrides=set(re.findall(r'-DR2_BLE_CHANNEL_MAP=([^\s"]+)',commands))
    if 'ble_channel_map' in r:
        mask=channel_map(r['ble_channel_map'])
        require(gm7 and overrides=={'0x'+mask+'ULL'},'BLE host classification mismatch')
        private_sha=hashlib.sha256((private_sha+':ble-channel-map:'+mask).encode()).hexdigest()
    else:
        require(not overrides,'Unexpected BLE host classification')
    binding=hashlib.sha256((r['source_sha256']+':'+private_sha+':'+sha(out/'target/zephyr/.config')).encode()).hexdigest()
    require(binding==r['watchdog_binding_sha256'],'Watchdog binding')
    return {'setup_storage':dict(protocol=4, phase='BEFORE_SERVICE', enrollment=[0xdf000,0xe1000],
                                  name_map=None if ht1 else [0xd5000,0xd7000],
                                  chart_banks=[0xd5000,0xd7000] if chart else None,
                                  automatic_erase=False,owner='provision.c') if common else None,
            'timing_checkpoint':timing_checkpoint,'rx_recovery_added_bytes':rx_recovery_added,
            'ht1_proximity_mutable_bytes':proximity_bytes,
            'lora_standby_shadow_bytes':power_bytes,'lora_standby_shadow_allocations':power_objects,
            'lora_manual_role_added_bytes':manual_role_added,'lora_manual_role_allocations':manual_role_objects,'ui_partial':ui_partial,'ui_partial_build_definition':('R2_UI_PARTIAL_JOBS=1' if ui_partial_enabled else None),'ui_label_cache_mutable_bytes':ui_label_cache_added,'ui_label_cache_allocation':ui_label_cache_allocation,'ui_label_cache_budget_bytes':24 if ui_label_cache_added else 0,'fault_durable_NV_boundary':boot_fault_store,'boot_fault_store':boot_fault_store,'fault_only_retention':fault_retention,'rf_presentation_mutable_bytes':rf_added,'rf_presentation_mutable_budget_bytes':192 if rf_enabled else 0,'rf_presentation_owner_allocations':rf_objects,'rf_presentation_UI_copy_bytes':rf_ui_added,'rf_presentation_UI_model_bytes':rf_ui_model_bytes,'lora_stage2_total_including_rf_bytes':lora_stage2_total,'ble_causal_mutable_bytes':causal_mutable_bytes,'ble_causal_added_mutable_bytes':causal_added,'ble_causal_budget_bytes':1024 if causal_expected else 0,'lab_audit_mutable_bytes':lab_audit_bytes,'lab_audit_added_mutable_bytes':lab_audit_added,'lab_audit_increment_budget_bytes':lab_audit_allowance,'lora_enhanced_added_mutable_bytes':lora_enhanced_added,'lora_enhanced_mutable_budget_bytes':lora_enhanced_allowance,'audit_mutable_bytes':audit_mutable_bytes,'audit_mutable_budget_bytes':1108,'holdover_mutable_bytes':holdover_mutable_bytes,'holdover_mutable_budget_bytes':1280,'status':'PASS','flash_load_end':flash_end,'ram_allocated_end':ram_end,'static_unallocated_bytes':0x20040000-ram_end,'crash_diagnostic_static_allowance_bytes':crash_allowance,'rc8_incremental_static_budget_bytes':4096,'hot_diagnostic_static_budget_bytes':hot_allowance,'tz_static_budget_bytes':tz_allowance,'auto_tz_static_budget_bytes':auto_tz_allowance,'menu_static_budget_bytes':menu_allowance,'ui_mutable_symbol_bytes':ui_mutable_bytes,'lora_stage2_static_budget_bytes':lora_stage2_allowance,'lora_stage2_added_mutable_bytes':lora_stage2_added,'lora_display_static_budget_bytes':lora_display_allowance,'lora_display_added_mutable_bytes':lora_display_added,'lora_display_mutable_by_unit':lora_display_mutable,'lora_passive_fast':r.get('lora_passive_fast',False),'lora_passive_slow':slow,'executable_end_exclusive':executable_end,'hardware':'NOT_TESTED','deployment_authorized':False}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out',type=Path,help='Existing build output directory')
    args=parser.parse_args()
    with contextlib.redirect_stdout(sys.stderr):
        result=inspect(args.out)
    print(json.dumps(result,indent=2))

if __name__=='__main__':
    main()
