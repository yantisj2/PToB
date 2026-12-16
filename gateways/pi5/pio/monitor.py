"""Local read-only GNSS bench Shadow view. No SSH or hardware access.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import re
import threading
import time
from urllib.parse import urlsplit, parse_qs
from .observer import tail_lines, MAX_OBSERVER_S
from .trace import Trace

STATIC=Path(__file__).resolve().parents[1]/'gnss/dashboard/static'


def encode(value):
    # Browser JSON numbers cannot preserve absolute nanosecond integers.
    data=json.dumps(value,separators=(',',':'),allow_nan=False)
    return re.sub(r'(?<=[\[:,])(-?\d{16,})(?=[,\]}])',r'"\1"',data).replace('<',r'\u003c')


class Run:
    def __init__(self, folder, name, target):
        if not re.fullmatch('[a-z0-9][a-z0-9-]{0,40}',name):
            raise ValueError('invalid run name')
        self.name=name
        self.folder=folder
        self.trace=Trace(target)
        self.offsets={target:0,('gps' if target=='ble' else 'ble'):0}
        self.viewer=[]
        self.voffset=0
        self.usb=[]
        self.uoffset=0

    def refresh(self):
        for side,offset in self.offsets.items():
            path=self.folder/(self.name+'.'+side+'.jsonl')
            for cursor,line in tail_lines(path,offset):
                self.trace.consume(side,json.loads(line))
                self.offsets[side]=cursor
        if not self.trace.bins:
            raise ValueError('observer stream has not started')
        for cursor,line in tail_lines(self.folder/(self.name+'.viewer.jsonl'),self.voffset):
            data=json.loads(line)
            self.trace.bucket(data['start']).setdefault('viewer',[]).append(data)
            self.voffset=cursor
        for cursor,line in tail_lines(self.folder/(self.name+'.usb.jsonl'),self.uoffset):
            data=json.loads(line)
            rec=data['r']
            self.usb.append(dict(arrival=data['utc_ms'],boot=rec['boot'],emitted=rec['pps_emitted'],
                                 up=rec['uptime_ms'],rejected=rec['pps_rejected'],armed=rec['pps_armed'],
                                 loss=rec.get('pps_loss'),planner=rec.get('pps_trace'),age_policy=rec.get('age_policy')))
            self.uoffset=cursor
        view=self.trace.view()
        view.update(name=self.name,usb=self.usb)
        return view


def page(data=None):
    text=(STATIC/'shadow.html').read_text()
    return text.replace('/*STYLE*/',(STATIC/'style.css').read_text()).replace(
        '/*CAPTURE*/null',encode(data) if data else 'null').encode()


class Cache:
    """One ingestion thread. Browsers read immutable encoded snapshots."""
    def __init__(self, run):
        self.run=run
        self.current=None
        self.stop=threading.Event()

    def publish(self):
        result=self.run.refresh()
        bins=result.pop('bins')
        # Late peer frames can change an old second. Re-encode those rows
        # alongside new ones without serializing an entire hour every poll.
        rows=list(self.current[1]) if self.current else []
        revision=time.monotonic_ns()
        changed=self.run.trace.changed
        for i in changed:
            if 0<=i<len(rows):
                rows[i]=(revision,encode(bins[i]))
        rows.extend((revision,encode(b)) for b in bins[len(rows):])
        changed.clear()
        result['revision']=str(revision)
        self.current=(encode(result),tuple(rows))
        return result['complete']

    def pump(self):
        while not self.stop.is_set():
            if self.publish():
                return
            self.stop.wait(0.75)

    def response(self,start,since=None):
        info,rows=self.current
        start=max(0,min(len(rows),start))
        if since is not None:
            start=next((i for i in range(start) if rows[i][0]>since),start)
        payload=','.join(row for _,row in rows[start:])
        return (info[:-1]+',"from":'+str(start)+',"bins":['+payload+']}').encode()


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        req=urlsplit(self.path)
        if self.headers.get('Host') not in ('127.0.0.1:'+str(self.server.server_port),
                                            'localhost:'+str(self.server.server_port)):
            self.send_error(403)
            return
        if req.path in ('/','/shadow'):
            data=page()
            mime='text/html'
        elif req.path=='/api/shadow' and self.server.cache.current:
            try:
                query=parse_qs(req.query)
                start=int(query.get('from',['0'])[0])
                since=int(query['since'][0]) if 'since' in query else None
            except ValueError:
                self.send_error(400)
                return
            data=self.server.cache.response(start,since)
            mime='application/json'
        else:
            self.send_error(404)
            return
        self.send_response(200)
        for k,v in {'Content-Type':mime+'; charset=utf-8','Cache-Control':'no-store',
                    'Content-Length':str(len(data)),'X-Content-Type-Options':'nosniff',
                    'Content-Security-Policy':"default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'"}.items():
            self.send_header(k,v)
        self.end_headers()
        try:
            self.wfile.write(data)
        except (BrokenPipeError,ConnectionResetError):
            pass

    def log_message(self,*args):
        pass


def main():
    os.umask(0o077)
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    cli.add_argument('name')
    cli.add_argument('--target',choices=('gps','ble'),required=True)
    cli.add_argument('--port',type=int,default=8791)
    cli.add_argument('--export',type=Path)
    cli.add_argument('--compare',help='another run name in the same directory')
    cli.add_argument('--lifetime',type=int,default=1200)
    args=cli.parse_args()
    run=Run(args.folder,args.name,args.target)
    if args.export:
        result=run.refresh()
        if args.compare:
            result['comparison']=Run(args.folder,args.compare,args.target).refresh()
        with args.export.open('xb') as out:
            out.write(page(result))
        return
    if not 1<=args.lifetime<=MAX_OBSERVER_S+60:
        cli.error(f'use 1 to {MAX_OBSERVER_S+60} seconds')
    cache=Cache(run)
    with ThreadingHTTPServer(('127.0.0.1',args.port),Handler) as server:
        server.cache=cache
        threading.Thread(target=cache.pump,daemon=True).start()
        server.timeout=0.5
        until=time.monotonic()+args.lifetime
        print('http://127.0.0.1:%d/shadow'%server.server_port,flush=True)
        try:
            while time.monotonic()<until:
                server.handle_request()
        finally:
            cache.stop.set()


if __name__=='__main__':
    main()
