"""Check linked common-image budgets. Copyright (c) 2026 Jonathan Yantis. MIT."""
from pathlib import Path
import re

from elftools.elf.elffile import ELFFile

# Maximum bytes, including the initial values of writable data in image_bytes.
# Leave at least 8 KiB (HT1) and 13 KiB (T096) within the current partitions.
# Each grouped text budget includes only separate, non-LTO application units.
# Read-only data, initialized data and linker padding count towards the total.
# Allocate part of the read-only allowance to the three-profile radio and
# profile-aware UI. Per-board aggregate, image and RAM limits are unchanged.
MESH_TEXT_BYTES = 117736
# T096 shares 128 bytes of its LoRa code allowance with the timing table.
LIMITS = {
    'ht1': dict(image_bytes=700*1024, static_ram=252428, ui=61440,
                mesh=MESH_TEXT_BYTES, lora=27904, rodata=30464),
    't096': dict(image_bytes=687*1024, static_ram=252012, ui=52992,
                 mesh=MESH_TEXT_BYTES, lora=29312, rodata=28288),
}
UNITS = {'ui': ('ui_render', 'ui_service'),
         'mesh': ('rc_dynamic_service', 'gm7_service', 'radio_service'),
         'lora': ('lora_passive_service',)}
REQUIRED = ('ASSERT=y', 'EXTRA_EXCEPTION_INFO=y', 'ARCH_STACKWALK=y',
            'ARCH_STACKWALK_MAX_FRAMES=8', 'MPU_STACK_GUARD=y',
            'HW_STACK_PROTECTION=y', 'INIT_STACKS=y', 'THREAD_STACK_INFO=y',
            'BT_CTLR_OPTIMIZE_FOR_SPEED=y', 'BT_ASSERT=y', 'MAIN_STACK_SIZE=8192')


def check_budget(bundle, board, image_bytes, static_ram):
    directory = Path(bundle)/'target/zephyr'
    config = set((directory/'.config').read_text().splitlines())
    missing = [key for key in REQUIRED if 'CONFIG_'+key not in config]
    if missing:
        raise ValueError(f'{board} missing required settings {missing}')
    with (directory/'zephyr.elf').open('rb') as stream:
        elf = ELFFile(stream)
        section = elf.get_section_by_name('text')
        start = section['sh_addr']
        end = start + section.data_size
        rodata = elf.get_section_by_name('rodata').data_size
        unwind = sum(elf.get_section_by_name(name).data_size
                     for name in ('.ARM.extab', '.ARM.exidx'))
    if unwind <= 8:
        raise ValueError(f'{board} missing unwind tables')
    # GNU ld also lists discarded sections and debug records at zero.
    linked = (directory/'zephyr.map').read_text().split('Linker script and memory map')[-1]
    text = re.search(r'^text\s+0x[\da-f]+\s+0x[\da-f]+\n(.*?)^\.ARM\.extab\b',
                     linked, re.MULTILINE | re.DOTALL)
    if not text:
        raise ValueError(f'{board} missing linked text in GNU map')
    units = {}
    for address, size, name in re.findall(
            r'\s(0x[\da-f]+)\s+(0x[\da-f]+) app/libapp\.a\((\w+)\.c\.obj\)', text.group(1)):
        if start <= int(address, 16) < end:
            units[name] = units.get(name, 0) + int(size, 16)
    used = dict(image_bytes=image_bytes, static_ram=static_ram, rodata=rodata)
    for group, names in UNITS.items():
        if not all(units.get(name) for name in names):
            raise ValueError(f'{board} missing linked objects for {group}')
        used[group] = sum(units[name] for name in names)
    excess = {key: used[key]-limit for key, limit in LIMITS[board].items()
              if used[key] > limit}
    if excess:
        raise ValueError(f'{board} over budget by {excess} bytes')
    return dict(used=used, limits=LIMITS[board], unwind_bytes=unwind)
