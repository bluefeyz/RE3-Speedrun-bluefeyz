"""Builds files/ddraw.patch: only the bytes we changed in Classic REbirth's ddraw.dll (REbirth itself is not redistributed).
Usage: python make_patch.py <original ddraw.dll> <patched ddraw.dll> <out.patch>
Format: b'RE3SPDP1', u32 orig_size, u32 new_size, sha256(orig), sha256(new), then records (u32 offset, u32 length, bytes)."""
import hashlib, struct, sys

def diff(a, b, gap=16):
    recs, i, n = [], 0, len(b)
    while i < n:
        if i < len(a) and a[i] == b[i]:
            i += 1; continue
        j = i
        while j < n:   # extend the run; merge differences closer than `gap`
            k = j
            while k < n and not (k < len(a) and a[k] == b[k]): k += 1
            m = k
            while m < n and m - k < gap and (m < len(a) and a[m] == b[m]): m += 1
            if m < n and m - k < gap: j = m; continue
            j = k; break
        recs.append((i, b[i:j])); i = j
    return recs

def build(a, b):
    out = b'RE3SPDP1' + struct.pack('<II', len(a), len(b)) + hashlib.sha256(a).digest() + hashlib.sha256(b).digest()
    for off, data in diff(a, b): out += struct.pack('<II', off, len(data)) + data
    return out

def apply(a, p):   # same algorithm as the installer, used as a self-check
    assert p[:8] == b'RE3SPDP1'
    osz, nsz = struct.unpack_from('<II', p, 8)
    out = bytearray(a[:nsz].ljust(nsz, b'\0')); i = 8 + 8 + 64
    while i < len(p):
        off, ln = struct.unpack_from('<II', p, i); out[off:off + ln] = p[i + 8:i + 8 + ln]; i += 8 + ln
    return bytes(out)

if __name__ == '__main__':
    a, b = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
    p = build(a, b)
    assert apply(a, p) == b, 'patch does not rebuild the patched file'
    open(sys.argv[3], 'wb').write(p)
    print(f'{len(p)} bytes, {sum(1 for _ in diff(a, b))} records')
