"""Validate human-editable PToB node preferences offline. Requires Python 3.11+.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
from dataclasses import asdict, dataclass
import json
from pathlib import Path
import tomllib

from codec import Kind, Record, Target, display, enrollment, projection
from store_model import valid_name


@dataclass(frozen=True)
class Preferences:
    name: str
    boot_mode: str = 'RC'
    battery_installed: bool | None = None
    screen_rotation: str | None = None
    lora: str = "default"
    lora_profile: str = "lr"


def parse(text, target):
    target = Target(target)
    try:
        data = tomllib.loads(text)
    except tomllib.TOMLDecodeError:
        raise ValueError('Invalid TOML. Check quotes and duplicate options.') from None
    allowed = {'name', 'boot_mode'}
    if target in (Target.T096, Target.HT1, Target.HV4, Target.N30, Target.W12, Target.TWATCH):
        allowed.update(('lora','lora_profile'))
    if target == Target.T096:
        allowed.add('battery_installed')
    if target == Target.N30:
        allowed.add('screen_rotation')
        data.setdefault('screen_rotation', 'clockwise')
    if data.keys() - allowed:
        raise ValueError(f'Unknown option. {target.name} accepts ' + ', '.join(sorted(allowed)))
    name = data.get('name')
    if not isinstance(name, str) or not name.strip() or not valid_name(name):
        raise ValueError('name requires 1–24 UTF-8 bytes of visible text')
    prefs = Preferences(**data)
    if prefs.boot_mode not in ('RC', 'GM'):
        raise ValueError('boot_mode must be RC or GM')
    if prefs.boot_mode == 'GM' and target not in (Target.T096, Target.HT1, Target.HV4):
        raise ValueError('This target supports only boot_mode = "RC"')
    if prefs.battery_installed is not None and type(prefs.battery_installed) is not bool:
        raise ValueError('battery_installed must be true or false')
    if prefs.screen_rotation not in (None, 'clockwise', 'counterclockwise'):
        raise ValueError('screen_rotation must be clockwise or counterclockwise')
    if prefs.lora not in ('default','rx','tx','off') or (prefs.lora == 'tx' and (prefs.boot_mode != 'GM' or target not in (Target.T096, Target.HT1))):
        raise ValueError('Use rx, off or tx (GM only) for lora')
    if prefs.lora_profile not in ('lr', 'mr', 'sr', 'hf') or (prefs.lora_profile != 'lr' and prefs.lora == 'default'):
        raise ValueError('Select lr, mr, sr or hf. Specify the radio mode for mr, sr or hf.')
    return prefs


def stage(text, target, *, device, generation, group_id, epoch, psk, names,
          map_generation=None, prefs_generation=None):
    """Encode uncommitted records in memory. A trusted caller supplies all bindings."""
    target = Target(target)
    cfg = parse(text, target)
    mode = ('default','rx','tx','off').index(cfg.lora)
    record = Record(generation, device, group_id, epoch, kind=1,
                    role=1 if cfg.boot_mode == 'GM' else 2, name=cfg.name, psk=psk)
    if target == Target.HT1:
        return {Kind.ENROLL: enrollment(target, record, names=names, lora=mode, lora_profile=cfg.lora_profile)}
    pages = {Kind.ENROLL: enrollment(target, record, lora=mode, lora_profile=cfg.lora_profile),
             Kind.MAP: display(target, Kind.MAP, map_generation, device, generation,
                               names=names, battery={None:0, False:1, True:2}[cfg.battery_installed])}
    if target == Target.N30:
        pages[Kind.PREFS] = display(target, Kind.PREFS, prefs_generation, device, generation,
                                    rotation=int(cfg.screen_rotation == 'counterclockwise'))
    return pages


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('target', choices=[t.name.lower() for t in Target])
    cli.add_argument('config', type=Path)
    cli.add_argument('--name-map', type=Path, help='Validate a separate display registry')
    args = cli.parse_args()
    target = Target[args.target.upper()]
    try:
        prefs = parse(args.config.read_text(encoding='utf-8'), target)
        result = {k:v for k,v in asdict(prefs).items() if v is not None}
        if args.name_map:
            try:
                result['aliases'] = len(projection(args.name_map))
            except (TypeError, AttributeError, ValueError):
                cli.error('Invalid name map. Use a schema-1 registry with up to 128 aliases.')
    except (OSError, UnicodeError):
        cli.error('Cannot read UTF-8 configuration or name map')
    except ValueError as error:
        cli.error(str(error))
    print(json.dumps(dict(target=args.target, **result), ensure_ascii=False))


if __name__ == '__main__':
    main()
