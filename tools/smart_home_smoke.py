#!/usr/bin/env python3
"""Read-only IPP and BTHome test. Windows: py -m pip install bleak (BLE only)."""
import argparse, asyncio, http.client, struct, time
UUID="0000fcd2-0000-1000-8000-00805f9b34fb"
KEYS=("Black","Cyan","Magenta","Yellow","Color")
def decode_ble(data):
    if not data or data[0]!=0x40: raise ValueError("Expected unencrypted BTHome v2")
    fields={};counts=[];last=-1
    if len(data)%2!=1: raise ValueError("Truncated payload")
    for tag,val in zip(data[1::2],data[2::2]):
        if tag<last: raise ValueError("Unsorted IDs")
        last=tag
        if tag==0x59:
            val=val if val<128 else val-256
            if not -1<=val<=100: raise ValueError("Count outside expected range")
            counts.append(val)
        elif tag in (0x0f,0x19,0x26,0x27) and val in (0,1):
            if tag in fields: raise ValueError("Duplicate binary sensor")
            fields[tag]=bool(val)
        else: raise ValueError(f"Unexpected object {tag:02x}")
    if len(counts)!=5 or 0x19 not in fields or 0x27 not in fields: raise ValueError("Not a PrintServer beacon")
    if (0x0f in fields)!=(0x26 in fields): raise ValueError("Inconsistent USB status")
    if not fields[0x19] and (0x0f in fields or any(x!=-1 for x in counts)): raise ValueError("Disconnected printer reported live values")
    return {"Connected":fields[0x19],"Paper empty":fields.get(0x0f),"Problem":fields.get(0x26),"Sending job":fields[0x27],**dict(zip(KEYS,counts))}
def attr(tag,name,value):
    name=name.encode();value=value.encode()
    return bytes([tag])+struct.pack(">H",len(name))+name+struct.pack(">H",len(value))+value
def parse_ipp(raw):
    if len(raw)<9: raise ValueError("Short IPP response")
    version,minor,status,rid=struct.unpack_from(">BBHI",raw)
    if status>=0x400 or rid!=1: raise ValueError(f"IPP status {status:04x}, request {rid}")
    out={};i=8;name="";group=0;depth=0
    while i<len(raw):
        tag=raw[i];i+=1
        if tag==3: return out
        if tag<0x10: group=tag;name="";continue
        n=struct.unpack_from(">H",raw,i)[0];i+=2
        k=raw[i:i+n].decode("utf-8");i+=n
        n=struct.unpack_from(">H",raw,i)[0];i+=2
        v=raw[i:i+n];i+=n
        if len(v)!=n: raise ValueError("Truncated attribute")
        if tag==0x34: depth+=1;continue
        if tag==0x37: depth-=1;continue
        if group!=4 or depth:continue
        if k:name=k
        if tag in (0x21,0x23): v=struct.unpack(">i",v)[0]
        elif tag>=0x40:v=v.decode("utf-8",errors="replace")
        else:continue
        out.setdefault(name,[]).append(v)
    raise ValueError("Missing end-of-attributes")
def ipp(host,require):
    names=["printer-name","printer-state","printer-state-reasons","marker-names","marker-colors","marker-types","marker-levels","marker-high-levels","marker-low-levels"]
    body=struct.pack(">BBHI",2,0,11,1)+b"\x01"+attr(0x47,"attributes-charset","utf-8")+attr(0x48,"attributes-natural-language","en")+attr(0x45,"printer-uri",f"ipp://{host}:631/ipp/print")
    for i,n in enumerate(names):body+=attr(0x44,"requested-attributes" if i==0 else "",n)
    conn=http.client.HTTPConnection(host,631,timeout=20)
    try:
        conn.request("POST","/ipp/print",body+b"\x03",{"Content-Type":"application/ipp"})
        r=conn.getresponse();raw=r.read()
        if r.status!=200:raise ValueError(f"HTTP {r.status}")
    finally:conn.close()
    d=parse_ipp(raw)
    for k in names:
        if k in d:print(f"{k}: {d[k]}")
    if not all(d.get(k) for k in names[:3]):raise ValueError("Missing printer status")
    if "marker-names" not in d:
        if require:raise ValueError("No markers; refresh Supplies in portal and try again")
        print("No marker data; refresh Supplies in portal.");return
    n=len(d["marker-names"])
    if any(len(d.get(k,[]))!=n for k in names[4:]):raise ValueError("Marker arrays have different lengths")
    if any(v not in (-2,-1,-3) and not 0<=v<=100 for v in d["marker-levels"]):raise ValueError("Invalid marker value")
    if require and not any(0<=v<=100 for v in d["marker-levels"]):raise ValueError("All marker levels unknown")
    print("PASS: IPP attributes")
async def scan(seconds,address):
    try:from bleak import BleakScanner
    except ImportError:raise SystemExit("Install BLE dependency: python -m pip install bleak")
    match=set();last={}
    def receive(device,adv):
        if address and device.address.lower()!=address.lower():return
        data=adv.service_data.get(UUID)
        if data is None:return
        try:d=decode_ble(data)
        except ValueError:return
        match.add(device.address)
        if last.get(device.address)==data:return
        last[device.address]=data
        print(time.strftime("%H:%M:%S"),device.address,adv.rssi,"dBm",data.hex(" "))
        print(", ".join(f"{k}={('unknown' if v is None or v==-1 else v)}" for k,v in d.items()))
    async with BleakScanner(receive):await asyncio.sleep(seconds)
    if not match:raise SystemExit("No PrintServer BTHome packets detected. Enable BLE and check adapter/range.")
    print("PASS:",len(match),"beacon(s)")
def selftest():
    v=bytes.fromhex("40 0f00 1901 2600 2700 591c 5929 5939 593e 59ff")
    d=decode_ble(v);assert d["Black"]==28 and d["Yellow"]==62 and d["Color"]==-1
    assert decode_ble(bytes.fromhex("40 1900 2700 59ff 59ff 59ff 59ff 59ff"))["Connected"] is False
    artificial=bytes.fromhex("020000000000000104")+attr(0x42,"marker-names","Black")+attr(0x42,"","Cyan")+bytes([0x21,0,13])+b"marker-levels"+bytes.fromhex("00040000001c2100000004fffffffe03")
    assert parse_ipp(artificial)["marker-levels"]==[28,-2]
    print("PASS: decoder self-test")
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("host",nargs="?");p.add_argument("--ble",action="store_true");p.add_argument("--seconds",type=int,default=30);p.add_argument("--address");p.add_argument("--require-markers",action="store_true");p.add_argument("--selftest",action="store_true")
    a=p.parse_args()
    if a.selftest:selftest()
    if a.host:ipp(a.host,a.require_markers)
    if a.ble:asyncio.run(scan(a.seconds,a.address))
    if not (a.host or a.ble or a.selftest):p.error("Provide IP, --ble or --selftest")
