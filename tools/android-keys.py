#!/usr/bin/env python3
"""sbkeys.h for the Android TV build, made exactly as tools/build.sh makes it: the app's own keys (Trakt, TMDB) from the
private keys file, scrambled. No file (or an empty path): empty keys, and each user then needs their own."""
import hashlib, os, sys
src, out = sys.argv[1], sys.argv[2]; kv = {}
if src and os.path.isfile(src):
    for ln in open(src):
        ln = ln.strip()
        if ln and not ln.startswith('#') and '=' in ln: k, v = ln.split('=', 1); kv[k.strip()] = v.strip().strip('"\'')
def arr(name):
    v = kv.get(name, '').encode(); pad = hashlib.sha256(b'sb:' + name.encode()).digest()
    return 'static const unsigned char SBK_%s[] = { %s0 }, SBK_%s_PAD[32] = { %s };\n#define SBK_%s_LEN %d\n' % (name, ''.join('%d,' % (c ^ pad[i % 32]) for i, c in enumerate(v)), name, ','.join(str(x) for x in pad), name, len(v))
body = '/* made by tools/android-keys.py from the private keys file: never commit */\n' + arr('TRAKT_CLIENT_ID') + arr('TMDB_API_KEY')
body += '#define SB_CRASH_URL ""\n#define SB_RELEASE 0\n'  # (as tools/build.sh: crash reports are the TV's builds' only)
os.makedirs(os.path.dirname(out), exist_ok=True)
if not os.path.isfile(out) or open(out).read() != body: open(out, 'w').write(body)
# the account entries' secret (core/sbx.c): none on this build, as tools/build.sh makes it without one
out2 = os.path.join(os.path.dirname(out), 'sbxk.h'); body2 = '/* made by tools/android-keys.py: no account secret */\n#define SBX_GEN 0\n'
if not os.path.isfile(out2) or open(out2).read() != body2: open(out2, 'w').write(body2)
print('== keys built in: %s' % (', '.join(n for n in ('TRAKT_CLIENT_ID', 'TMDB_API_KEY') if kv.get(n)) or 'none'))
