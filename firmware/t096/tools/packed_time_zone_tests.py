"""Compare the C decoder with canonical TZ03 cells and manifest spans.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import copy
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory

from pack_time_zone import DATA, generate, pack


def cells(data):
    directory, count = struct.unpack_from('<HH', data, 24)
    for base in struct.unpack_from(f'<{count}H', data, directory):
        lat, lon, height, width, scale = struct.unpack_from('<hh3B', data, base)
        step = 10000000 // scale
        offsets = struct.unpack_from(f'<{height+1}H', data, base+8)
        for row, (begin, end) in enumerate(zip(offsets, offsets[1:])):
            # Independent point lookup in the original row, including its implicit final run.
            for col in range(width):
                i = base+begin
                while i+1 < base+end and col >= data[i]:
                    i += 2
                zone = data[i+1] if i+1 < base+end else data[i]
                yield lat*10000000+row*step, lon*10000000+col*step, step, zone if zone != 255 else 65535


def reject(call):
    try:
        call()
    except ValueError:
        return
    raise AssertionError('Invalid data accepted')


def main():
    generate()
    app = DATA.parent
    manifest = json.loads((DATA/'manifest.json').read_bytes())
    data = bytes.fromhex(''.join(re.findall(r'0x([0-9a-f]{2})', (DATA/'time_zone_data.h').read_text())))
    broken = copy.deepcopy(manifest)
    next(z for z in broken['zones'] if z['transitions'])['transitions'][0][0] += 1
    reject(lambda:pack(data, broken))
    with TemporaryDirectory() as directory:
        tmp = Path(directory)
        for name in ('time_zone_data.h','manifest.json'):
            shutil.copy(DATA/name, tmp)
        generate(tmp, write=True)
        for name in ('time_zone_packed.h','packed.json','time_zone_data.h','manifest.json'):
            original = (tmp/name).read_bytes()
            (tmp/name).write_bytes(original+b' ')
            reject(lambda:generate(tmp))
            (tmp/name).write_bytes(original)

        test = tmp/'test.c'
        test.write_text(r"""
#include "time_zone_selector.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 int lat,lon,step;
 unsigned id,count=0,spans=0;
 while(scanf("%d%d%d%u",&lat,&lon,&step,&id)==4 && step){
  assert(r2_tz_db_geo(lat,lon)==id);
  assert(r2_tz_db_geo(lat+step-1,lon+step-1)==id);
  count++;
 }
 unsigned long long first,until;
 int offset;
 while(scanf("%u%llu%llu%d",&id,&first,&until,&offset)==4){
  uint64_t a,b;
  int16_t value;
  for(unsigned i=0;i<2;i++){
   assert(r2_tz_db_offset_span(id,i?until-1:first,&value,&a,&b));
   assert(a==first && b==until && value==offset);
  }
  spans++;
 }
 assert(feof(stdin) && count && spans);
 printf("PASS %u geographic cells and %u offset intervals at both endpoints\n",count,spans);
}
""")
        subprocess.run([os.getenv('CC','clang'), '-std=c11', '-O1', '-Wall','-Werror',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                        '-I'+str(app/'include'), test, app/'src/time_zone_database.c',
                        '-o', tmp/'test'], check=True)
        with (tmp/'samples').open('w+') as samples:
            for cell in cells(data):
                print(*cell, file=samples)
            print(0,0,0,0, file=samples)
            for zone in manifest['zones']:
                start = manifest['sources']['valid_from']
                offset = zone['initial_offset_min']
                for end, new in [*zone['transitions'], (manifest['sources']['valid_until'], None)]:
                    print(zone['id'], start*1000000, end*1000000, offset, file=samples)
                    start, offset = end, new
            samples.seek(0)
            subprocess.run([tmp/'test'], stdin=samples, check=True, timeout=30)


if __name__ == '__main__':
    main()
