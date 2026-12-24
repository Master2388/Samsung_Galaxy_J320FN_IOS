#!/usr/bin/env python3
"""Makes tests/wcn_key_vec.h: a WPA2 login with invented values, computed by Python and openssl, not by our own code."""
import hashlib, hmac, struct, subprocess

pmk = hashlib.pbkdf2_hmac('sha1', b'example password', b'example', 4096, 32)
ap, own = bytes.fromhex('020000000002'), bytes.fromhex('020000000001')
an, sn = hashlib.sha256(b'a').digest(), hashlib.sha256(b's').digest()
rsn = bytes.fromhex('30140100000fac040100000fac040100000fac020000')
ap_rsn = bytes.fromhex('30180100000fac040100000fac040200000fac02000fac088000')
gtk, gtk2 = hashlib.md5(b'g').digest(), hashlib.sha256(b'h').digest()
mac = lambda k, d: hmac.new(k, d, 'sha1').digest()
data = b'Pairwise key expansion\0' + min(ap, own) + max(ap, own) + min(an, sn) + max(an, sn)
ptk = b''.join(mac(pmk, data + bytes([i])) for i in range(3))[:48]


def aes(b):
    return subprocess.run(['openssl', 'enc', '-aes-128-ecb', '-nopad', '-K', ptk[16:32].hex()], input=b, capture_output=True, check=True).stdout


def wrap(p):
    p += b'\xdd' + bytes(-(len(p) + 1) % 8)
    n, a, r = len(p) // 8, b'\xa6' * 8, [p[i:i + 8] for i in range(0, len(p), 8)]
    for j in range(6):
        for i in range(n):
            b = aes(a + r[i])
            a, r[i] = (int.from_bytes(b[:8], 'big') ^ (n * j + i + 1)).to_bytes(8, 'big'), b[8:]
    return a + b''.join(r)


def msg(to, frm, info, count, nonce, content, seq=bytes(8), sign=True, klen=0, ver=1):
    q = bytes([ver, 3]) + struct.pack('>HBHHQ', 95 + len(content), 2, info, klen, count) + nonce + bytes(16) + seq + bytes(8 + 16) + \
        struct.pack('>H', len(content)) + content
    if sign:
        q = q[:81] + mac(ptk[:16], q)[:16] + q[97:]
    return to + frm + b'\x88\x8e' + q


kde = lambda i, k: b'\xdd' + bytes([6 + len(k)]) + b'\0\x0f\xac\x01' + bytes([i, 0]) + k
out = {
    'pmk': pmk, 'ap': ap, 'own': own, 'snonce': sn, 'rsn': rsn, 'ap_rsn': ap_rsn, 'ptk': ptk, 'gtk': gtk, 'gtk2': gtk2,
    'm1': msg(own, ap, 0x8a, 1, an, b'', sign=False, klen=16, ver=2), 'm2': msg(ap, own, 0x10a, 1, sn, rsn),
    'm3': msg(own, ap, 0x13ca, 2, an, wrap(ap_rsn + kde(1, gtk)), seq=b'\5' + bytes(7), klen=16, ver=2),
    'm4': msg(ap, own, 0x30a, 2, bytes(32), b''),
    'm3_other': msg(own, ap, 0x13ca, 2, an, wrap(rsn + kde(1, gtk)), klen=16, ver=2),
    'g1': msg(own, ap, 0x1382, 3, bytes(32), wrap(kde(2, gtk2)), ver=2), 'g2': msg(ap, own, 0x302, 3, bytes(32), b''),
}
print('/* Made by tests/make_key_vec.py: all values are invented. */')
for k, v in out.items():
    print('static const uint8_t v_%s[%d] = {' % (k, len(v)))
    for i in range(0, len(v), 20):
        print('    ' + ' '.join('%d,' % b for b in v[i:i + 20]))
    print('};')
