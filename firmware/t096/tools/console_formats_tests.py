"""Compare every compiled USB template against libc. MIT, Jonathan Yantis."""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

from ht1_console_formats import generate, read_formats

APP = Path(__file__).resolve().parents[1]
ARGS = {'%s': '"%s data"', '%d': 'INT_MIN', '%u': 'UINT_MAX',
        '%ld': 'LONG_MIN', '%llu': 'ULLONG_MAX', '%lld': 'LLONG_MIN',
        '%08x': '23u', '%02x': '1u', '%016llx': '123ULL'}


def main():
    source = '\n'.join(path.read_text() for path in sorted((APP/'src').iterdir())
                       if path.suffix in ('.c', '.inc'))
    formats = read_formats(source)
    for bad in ('%n', '%lu', '%*s', r'\001'):
        try:
            generate(f'r2_console_snprintf(out,cap,bad,"{bad}",0)')
        except ValueError:
            continue
        raise AssertionError(f'Unrecognized conversion accepted: {bad}')
    cases = []
    for name, value in formats.items():
        text = value.decode('ascii')
        args = ','.join(ARGS[spec] for spec in re.findall(r'%[0-9l]*[a-z]', text))
        cases.append(f'CHECK({name},{json.dumps(text)},{args});')
    keys = sorted(set(re.findall(r'\bR2_KEY\((\w+)\)', source)))
    assert keys
    fields = ','.join(f'R2_JSON_FIELD(R2_J_U32,R2_KEY({key}),7,struct sample,value)'
                      for key in keys)
    fields += ',R2_JSON_ARRAY(R2_J_U32_ARRAY,16,R2_KEY(startup),7,struct sample,values)'
    expected = json.dumps(','.join(f'"{key}":123' for key in keys) +
                          ',"startup":[' + ','.join(map(str, range(16))) + ']')
    test = r'''
#include <assert.h>
#include <errno.h>
#include <string.h>
#include "bounded_json.h"
#define R2_CONSOLE_FORMAT_OWNER
#include "console_formats.h"
#define CHECK(name,fmt,...) do { \
 char ref[4096], buf[4096]; \
 int n=snprintf(ref,sizeof ref,fmt,__VA_ARGS__); \
 assert(n>0 && (size_t)n+2<sizeof ref); \
 for(size_t cap=0;cap<=(size_t)n+2;cap++){ \
  memset(buf,0x7f,sizeof buf); \
  assert(r2_console_snprintf(cap?buf:NULL,cap,name,fmt,__VA_ARGS__)==n); \
  size_t used=cap<=(size_t)n?cap:((size_t)n+1); \
  if(cap)assert(!memcmp(buf,ref,used-1)&&!buf[used-1]); \
  assert(buf[used]==0x7f); \
 } \
 struct r2_json j; \
 for(size_t cap=0;cap<=(size_t)n+3;cap++){ \
  memset(buf,0x7f,sizeof buf); \
  r2_json_init(&j,cap?buf:NULL,cap); \
  r2_json_text(&j,"x"); \
  r2_json_packed(&j,name,fmt,__VA_ARGS__); \
  assert(r2_json_result(&j)==n+1); \
  size_t used=cap<=(size_t)n+1?cap:((size_t)n+2); \
  if(cap)assert(!buf[used-1]); \
  if(cap>1)assert(buf[0]=='x'&&!memcmp(buf+1,ref,used-2)); \
  assert(buf[used]==0x7f); \
 } \
 r2_json_init(&j,NULL,0);j.used=INT_MAX; \
 r2_json_packed(&j,name,fmt,__VA_ARGS__); \
 assert(r2_json_result(&j)==-EOVERFLOW); \
 j.error=-EINVAL; \
 r2_json_packed(&j,name,fmt,__VA_ARGS__); \
 assert(r2_json_result(&j)==-EINVAL&&j.used==INT_MAX); \
}while(0)
int main(void){
''' + '\n'.join(cases) + r'''
 struct sample {char padding[952];uint32_t value,values[16];};
 static const struct r2_json_field fields[]={''' + fields + r'''};
 static const char ref[]=''' + expected + r''';
 char buf[sizeof ref+2];
 struct sample sample={.value=123};
 for(unsigned i=0;i<16;i++)sample.values[i]=i;
 const void *bases[]={[7]=&sample};
 for(size_t cap=0;cap<=sizeof ref+1;cap++){
  memset(buf,0x7f,sizeof buf);
  struct r2_json j;
  r2_json_init(&j,cap?buf:NULL,cap);
  r2_json_fields(&j,fields,sizeof fields/sizeof *fields,bases,8);
  assert(r2_json_result(&j)==sizeof ref-1);
  size_t used=cap<sizeof ref?cap:sizeof ref;
  if(cap)assert(!memcmp(buf,ref,used-1)&&!buf[used-1]);
  assert(buf[used]==0x7f);
 }
}
'''
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        (root/'ht1_console_formats_data.h').write_text(generate(source))
        (root/'test.c').write_text(test)
        subprocess.run([os.getenv('CC','clang'), '-std=c11', '-O1', '-DR2_COMPACT_CONSOLE_FORMATS=1', '-Wall', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I'+str(root), '-I'+str(APP/'include'), root/'test.c',
                        APP/'src/bounded_json.c', '-o', root/'test'], check=True)
        subprocess.run([root/'test'], check=True, timeout=60)
    print(f'PASS {len(formats)} console formats, {len(keys)} keys, all truncation boundaries')


if __name__ == '__main__':
    main()
