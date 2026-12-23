"""E8c diagnostic codec for <=255-day pilot records only. No save format changes."""
from statistics import mean
from review import trial

# Current fixed households are implicit in the row index. Bit order is little endian.
# Keep each section independently byte addressable, including each contact.
RESIDENT = (16,8,16,16,16,32,8,24,24,24,24,32,32)
ACCOUNT = (32,8,8,1,3,3,3)
WORKER = (4,4,4,4,3,2,2,4,4,4)


def pack(fields,widths):
    x = 0
    offset = 0
    for v,b in zip(fields,widths,strict=True):
        if not 0<=v<(1<<b):
            raise ValueError((v,b))
        x |= v<<offset
        offset += b
    return x.to_bytes((offset+7)//8,'little')


def unpack(blob,widths):
    x = int.from_bytes(blob,'little')
    values = []
    for b in widths:
        values.append(x&((1<<b)-1))
        x >>= b
    return values


def check(t):
    p = t.p
    if p.size!=64 or t.model!='pack4' or p.day>255:
        raise ValueError('unsupported layout')
    sparse = 0
    for i in range(p.n):
        r = p.data[16*i:16*i+16]
        if r[0]!=i//4:
            raise ValueError('household assignment changed')
        reports = r[12:14]+p.news[10*i:10*i+10]
        known = 0
        body = bytearray()
        for k in range(6):
            day,source = reports[2*k:2*k+2]
            if day:
                known |= 1<<k
                body += pack((day,source),(8,24))
        a = t.accounts[4*i:4*i+4]
        fields = a[:3]+list(a[3].to_bytes(4,'little'))
        worker = t.t.state[10*i:10*i+10]
        groups = bytes(p.groups[2*i:2*i+2])
        familiarity = bytes(t.data[64*i:64*i+64])
        record = (pack(r[1:12]+r[14:],RESIDENT)+pack(fields,ACCOUNT)+pack(worker,WORKER)
                  +groups+familiarity+bytes([known])+body)
        sparse += len(record)
        restored = unpack(record[:34],RESIDENT)
        recovered = []
        offset = 114
        for k in range(6):
            if record[113] & (1<<k):
                recovered.extend(unpack(record[offset:offset+4],(8,24)))
                offset += 4
            else:
                recovered.extend((0,0))
        if (len(record)!=offset or recovered!=reports or
                [i//4]+restored[:11]+recovered[:2]+restored[11:]!=r or
                unpack(record[34:42],ACCOUNT)!=fields or unpack(record[42:47],WORKER)!=worker
                or record[47:49]!=groups or record[49:113]!=familiarity):
            raise ValueError('record mismatch')
    return sparse/p.n


if __name__=='__main__':
    sizes = []
    for seed in (0,1,2,3,4,42):
        t = trial(5000,seed,180,'baseline')
        for _ in range(180):
            t.step()
        t.validate()
        sizes.append(check(t))
    print('mean sparse bytes per resident',mean(sizes))
