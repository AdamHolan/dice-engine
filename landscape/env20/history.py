"""ENV20 private checkpoint v1. Two frozen ledgers define the ordered attempts."""
from hashlib import sha256
from struct import pack, unpack_from

ENV18 = '7788fab7135b8d12f24d9c83c64b750e6f74951adaeabf49a6eda1da2ebc0c9b'
ENV19 = '1df4507d1be7f53dcf3d5c2ac43603a51a9fe9b6ae1c0c4aad370ee61387381c'
PINS = bytes.fromhex(ENV18 + ENV19)
SITES, STEPS = 182, 22
BARE, RACK, SOCKETS, UNKNOWN = range(4)


def observe(face, removed, visitor, day):
    """Only the condition at the inspected wall is visible. No ownership or date."""
    if not visitor:
        return UNKNOWN
    if day < 5 or face != visitor:
        return BARE
    return SOCKETS if removed and day >= 6 else RACK


def encode(rows, remove, wide=False):
    """Open alternative first, then each single closure. Reject non-factorable inputs."""
    if len(rows) != SITES:
        raise ValueError('wrong site count')
    out = bytearray((b'W2R' if wide else b'W2M') + b'\x01' + PINS)
    for site in rows:
        count = len(site)-1
        if not 0 <= count <= STEPS:
            raise ValueError('unsupported extent')
        for mode in (0, 1):
            face = site[0][mode]
            if not (face == 0 or 2 <= face <= 23):
                raise ValueError('invalid face')
            if wide:
                out.append(count)
                out.extend(pair[mode] for pair in site)
                out.extend(bytes(STEPS-count))
                continue
            mask = 0
            for i, pair in enumerate(site[1:]):
                if pair[mode] != face:
                    if pair[mode]:
                        raise ValueError('closure moved the rack')
                    mask |= 1 << i
            out.extend(pack('<I', count << 27 | face << 22 | mask))
    if remove:
        out.append(6)  # Day 6 order applies once to all successful alternatives.
    return bytes(out)


class History:
    """One private rooted artifact. Never give this handle or its pins to a visitor."""
    __slots__ = ('data', 'wide', 'removed')

    def __init__(self, data, digest, pins):
        wide = data[:3] == b'W2R'
        size = 68 + SITES*2*(24 if wide else 4)
        if (data[:4] not in (b'W2R\x01', b'W2M\x01') or data[4:68] != PINS or pins != PINS
                or len(data) not in (size, size+1) or data[size:] not in (b'', b'\x06')
                or sha256(data).digest() != digest):
            raise ValueError('unresolved checkpoint')
        self.data, self.wide, self.removed = data, wide, len(data) > size

    def face(self, site, mode, closure):
        """Closure 0 is open, step i uses i+1. Site is a pinned ordinal, never a seed."""
        if not 0 <= site < SITES or mode not in (0, 1) or not 0 <= closure <= STEPS:
            raise ValueError('unknown attempt')
        slot = site*2 + mode
        if self.wide:
            pos = 68 + slot*24
            count = self.data[pos]
            face = self.data[pos+1+closure]
        else:
            word, = unpack_from('<I', self.data, 68 + slot*4)
            count, face = word >> 27, (word >> 22) & 31
            if closure and word & (1 << (closure-1)):
                face = 0
        if not closure <= count <= STEPS or face == 1 or face > 23:
            raise ValueError('invalid reference')
        return face

    def revisit(self, site, mode, closure, day):
        # A fresh visitor follows the same local rule as the unguided carry.
        visitor = self.face(site, 0, closure)
        state = observe(self.face(site, mode, closure), self.removed, visitor, day)
        return bytes([state])
