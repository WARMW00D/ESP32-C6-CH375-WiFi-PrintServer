"""Standard SNMPv1 GET smoke test, no third-party dependencies."""
import argparse
import socket
import time

def tlv(tag, value):
    n = len(value)
    length = bytes([n]) if n < 128 else bytes([0x81, n])
    return bytes([tag]) + length + value

def oid(s):
    arcs = list(map(int, s.split('.')))
    out = bytearray()
    for a in [arcs[0]*40+arcs[1], *arcs[2:]]:
        b = [a & 127]
        while a >> 7:
            a >>= 7
            b.append((a & 127)|128)
        out.extend(reversed(b))
    return tlv(6, bytes(out))

def read(data, at=0):
    tag, size = data[at:at+2]
    off = at+2
    if size & 128:
        k = size & 127
        size = int.from_bytes(data[off:off+k], 'big')
        off += k
    if off+size > len(data):
        raise ValueError('truncated BER')
    return tag, data[off:off+size], off+size

def parts(data):
    at = 0
    while at < len(data):
        tag, value, at = read(data, at)
        yield tag, value

def query(sock, host, req, key):
    r = tlv(2, req.to_bytes(2,'big'))
    vb = tlv(0x30, oid(key)+b'\x05\x00')
    pdu = tlv(0xa0,r+b'\x02\x01\0'*2+tlv(0x30,vb))
    sock.sendto(tlv(0x30,b'\x02\x01\0'+tlv(4,b'public')+pdu),(host,161))
    _, packet, _ = read(sock.recv(4096))
    _, _, (tag,pdu) = list(parts(packet))
    if tag != 0xa2:
        raise ValueError('not a response')
    rid, err, _, (_,vs) = list(parts(pdu))
    if int.from_bytes(rid[1],'big') != req:
        raise ValueError('request id mismatch')
    if int.from_bytes(err[1],'big'):
        return 'noSuchName'
    _, bind, _ = read(vs)
    _, (tag,val) = list(parts(bind))
    if tag==4:
        return val.decode(errors='replace')
    if tag in (2,0x41,0x42,0x43):
        return str(int.from_bytes(val,'big',signed=tag==2))
    return val.hex()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('host')
    p.add_argument('--repeat',type=int,default=1)
    args=p.parse_args()
    base='1.3.6.1.2.1.'
    fields=[('Model','25.3.2.1.3.1'),('RAM KiB','25.2.2.0'),('Page count','43.10.2.1.4.1.1')]
    fields += [(f'Input tray {i}',f'43.8.2.1.13.1.{i}') for i in range(1,5)]
    fields += [(f'Input capacity {i}',f'43.8.2.1.9.1.{i}') for i in range(1,3)]
    fields += [(f'Output tray {i}',f'43.9.2.1.7.1.{i}') for i in range(1,3)]
    fields += [(f'PDL {i}',f'43.15.1.1.5.1.{i}') for i in range(1,4)]
    fields += [(f'{c} %',f'43.11.1.1.9.1.{i}') for i,c in enumerate(('Black','Cyan','Magenta','Yellow','Color'),1)]
    with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
        sock.settimeout(8)
        req=0
        for run in range(max(1,args.repeat)):
            print(f'--- pass {run+1} ---')
            for name, key in fields:
                req=(req+1)%30000
                start=time.monotonic()
                try: result=query(sock,args.host,req,base+key)
                except (OSError,ValueError) as e: result=str(e)
                print(f'{name:20} {result} ({(time.monotonic()-start)*1000:.0f} ms)')
            if run+1<args.repeat:
                time.sleep(8)
if __name__=='__main__': main()
