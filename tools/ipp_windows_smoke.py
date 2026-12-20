#!/usr/bin/env python3
"""Read-only replay of Windows Get-Printer-Attributes IPP probe."""
import argparse, http.client, struct
from smart_home_smoke import attr,parse_ipp
def query(host,path):
    body=struct.pack(">BBHI",2,0,11,1)+b"\x01"
    body+=attr(0x47,"attributes-charset","utf-8")
    body+=attr(0x48,"attributes-natural-language","en")
    body+=attr(0x45,"printer-uri",f"ipp://{host}{path}")
    for i,name in enumerate(("printer-name","printer-uri-supported","all")):
        body+=attr(0x44,"requested-attributes" if i==0 else "",name)
    c=http.client.HTTPConnection(host,631,timeout=15)
    try:
        c.request("POST",path,body+b"\x03",{"Content-Type":"application/ipp"})
        r=c.getresponse();data=r.read()
        print(f"{path}: HTTP {r.status} {r.reason}")
        if path=="/ipp/nonexistent":
            if r.status!=404:raise RuntimeError("Unknown path should remain 404")
            return
        if r.status!=200:raise RuntimeError("IPP HTTP request failed")
        d=parse_ipp(data)
        for k in ("printer-name","printer-uri-supported","printer-state","marker-levels"):
            if k in d:print(f"  {k}: {d[k]}")
        if not d.get("printer-name") or not d.get("printer-uri-supported"):
            raise RuntimeError("Missing discovery attributes")
    finally:c.close()
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("host");a=p.parse_args()
    for path in ("/ipp/print","/ipp/printer","/ipp/printer/","/ipp/nonexistent"):query(a.host,path)
    print("PASS: Windows IPP discovery aliases")
