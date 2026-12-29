#!/usr/bin/env python3
"""tests/convfile/check.py <ffmpeg> <film.mkv> <serve command...>
The converted film served as one plain file (/h/<id>/file.ts), asked for the ways a TV's player asks for a file."""
import http.client, subprocess, sys, threading, time, hashlib, os, re, tempfile
from urllib.parse import urlparse
ff, film, cmd = sys.argv[1], sys.argv[2], sys.argv[3:]
tmp = tempfile.mkdtemp(); bad = 0
def ok(name, cond, note=''):
    global bad; bad += not cond; print(('ok    ' if cond else 'FAIL  ') + name + (' : ' + str(note) if note != '' else ''), flush=True)
srv = subprocess.Popen(cmd + [film, '0'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
line = srv.stdout.readline().split(None, 5); print(line)
assert line[0] == 'ready', line
u, f, dur = urlparse(line[1]), urlparse(line[2]), float(line[3])
def snap(t): srv.stdin.write('snap %f\n' % t); srv.stdin.flush(); return float(srv.stdout.readline())
def req(path, rng=None, method='GET'):
    c = http.client.HTTPConnection(u.hostname, u.port, timeout=60); c.request(method, path, headers={'Range': 'bytes=' + rng} if rng else {}); return c, c.getresponse()
def body(r, n=None):
    out = b''
    while n is None or len(out) < n:
        try: b = r.read1(1 << 16 if n is None else min(1 << 16, n - len(out)))
        except http.client.IncompleteRead as e: b = e.partial
        if not b: break
        out += b
    return out
def packets(path, stream, fmt=None):  # [(pts seconds, md5)] of a stream's packets, copied
    o = subprocess.run([ff, '-v', 'error', '-copyts', '-i', path, '-map', '0:' + stream, '-c', 'copy', '-f', 'framemd5', '-'], capture_output=True, text=True).stdout
    tb = re.search(r'#tb 0: (\d+)/(\d+)', o); k = int(tb[1]) / int(tb[2])
    return [(int(p[2]) * k, p[5].strip()) for p in (l.split(',') for l in o.splitlines() if l and l[0] != '#')]
def save(name, b): p = os.path.join(tmp, name); open(p, 'wb').write(b); return p
P = f.path + '?t=0.000'
size = os.path.getsize(film)

c, r = req(P, method='HEAD'); L = int(r.getheader('Content-Length')); ok('HEAD gives a length and ranges', r.status == 200 and r.getheader('Accept-Ranges') == 'bytes', L)
c, r = req(P); full = body(r)
ok('whole film: 200, never longer than the length said', r.status == 200 and len(full) <= L, '%d of %d (source %d)' % (len(full), L, size))
ok('whole TS packets', len(full) % 188 == 0 and all(full[i] == 0x47 for i in range(0, len(full), 188)))
full_p = save('full.ts', full)
def crc(b):
    c = 0xffffffff
    for x in b:
        c ^= x << 24
        for _ in range(8): c = ((c << 1) ^ 0x04c11db7 if c & 0x80000000 else c << 1) & 0xffffffff
    return c
pm = [full[i:i + 188] for i in range(0, len(full), 188) if (full[i + 1] & 0x5f) << 8 | full[i + 2] == 0x5000]
def pmt(t):
    q = t[5 + t[4]:]; n = 3 + ((q[1] & 15) << 8 | q[2]); at = 12 + ((q[10] & 15) << 8 | q[11]); es = {}
    while at < n - 4: l = (q[at + 3] & 15) << 8 | q[at + 4]; es[q[at]] = q[at + 5:at + 5 + l]; at += 5 + l
    return crc(q[:n]) == 0, es
ok('each PMT announces E-AC3 the DVB way, multichannel, its CRC right', pm and all(k and 0x87 not in e and bytes([0x7a, 2, 0x80, 0xc4]) in e[6] for k, e in map(pmt, pm)), '%d PMTs' % len(pm))
sa, ta = packets(film, 'a:0'), packets(full_p, 'a:0')
ok('sound: every E-AC3 packet the same as the file\'s', [x[1] for x in sa] == [x[1] for x in ta], '%d / %d' % (len(sa), len(ta)))
sv, tv = packets(film, 'v:0'), packets(full_p, 'v:0')
ok('picture: every frame there', len(sv) == len(tv), len(tv))
ok('sound and picture keep their places', abs((ta[0][0] - min(p[0] for p in tv[:8])) - (sa[0][0] - sv[0][0])) < 0.002 and abs((ta[-1][0] - tv[-1][0]) - (sa[-1][0] - sv[-1][0])) < 0.002)
o = subprocess.run([ff, '-v', 'error', '-i', full_p, '-f', 'null', '-'], capture_output=True, text=True).stderr
ok('decodes with no error', not o.strip(), o[:200])

c, r = req(P, '0-'); a = body(r, 1 << 20); c.close()
ok('range from 0: 206', r.status == 206 and r.getheader('Content-Range') == 'bytes 0-%d/%d' % (L - 1, L) and a == full[:1 << 20])
c, r = req(P, '1000003-'); a = body(r, 1 << 20); c.close(); ok('a range near the start: the very same bytes', a == full[1000003:1000003 + (1 << 20)])
c, r = req(P, '100-1099'); a = body(r); ok('a bounded range', len(a) == 1000 and a == full[100:1100] and r.getheader('Content-Length') == '1000')
at = len(full) // 188 * 7 // 10 * 188 + 57; assert at > 8 << 20, 'a bigger film is needed'
c, r = req(P, '%d-' % at); a = body(r, 3 << 20); c.close()
want = packets(save('head.ts', full[:at]), 'v:0')[-1][0]; got = packets(save('mid.ts', a), 'v:0')[0][0]
ok('a connection dropped far in: goes on from there, a little earlier', r.status == 206 and 0 <= want - got < 6, 'had %.2f s, again from %.2f s' % (want, got))
c, r = req(P, '%d-' % len(full)); ok('past the real end: 416', r.status == 416)
c, r = req(P, '%d-' % (L + 5)); ok('past the length: 416', r.status == 416)

# a look at the end while the film plays must not disturb it
t = dur * 0.4; s = snap(t); Q = f.path + '?t=%.3f' % s
c, r = req(Q); a = body(r, 4 << 20); c2, r2 = req(Q, '%d-' % (L - 65536)); tail = body(r2)
ok('a look at the end: answered, nothing given', r2.status == 206 and tail == b'')
a += body(r); c3, r3 = req(Q); whole = body(r3); ok('... and the stream playing went on to its end', a == whole and len(a) > 4 << 20, len(a))
v = packets(save('from.ts', whole), 'v:0'); keys = v[0][0] - 10 # (the keyframe: an open GOP's leading pictures carry earlier times)
ok('a seek starts exactly where the app says', 0 <= t - s < 6 and abs(keys - s) < 0.002, 'asked %.3f, said %.3f, first picture %.3f' % (t, s, keys))
v2 = packets(save('from.ts', whole), 'a:0'); ok('... and its sound is the file\'s to the last packet', [x[1] for x in v2] == [x[1] for x in sa][-len(v2):], len(v2))

# a seek while playing: the new stream takes over at once
c, r = req(P); body(r, 1 << 20); t0 = time.time(); c2, r2 = req(Q); c.close(); b = body(r2, 1 << 20); ok('a seek takes over from the stream playing', b == whole[:1 << 20], '%.2f s' % (time.time() - t0)); c2.close()
# HLS as before
c, r = req(u.path); pl = body(r).decode(); c, r = req(u.path.replace('index.m3u8', '3.ts')); seg = body(r)
ok('HLS still served', pl.startswith('#EXTM3U') and 'ENDLIST' in pl and len(seg) > 1000 and seg[0] == 0x47)
srv.stdin.close(); ok('ends cleanly', srv.wait(20) == 0)
print('all good' if not bad else '%d FAILED' % bad); sys.exit(bad > 0)
