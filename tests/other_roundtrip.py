"""Reconstruct PCL 5 and PS band pixels independently; check PS on Ghostscript when installed."""
import pathlib, re, tempfile, subprocess, base64, zlib, shutil
from pclxl_roundtrip import fixture, unpack_rle, decode_delta, ROOT

def compare_rects(rects,expected,w,h,m,color):
    rows={}
    for x,y,iw,ih,raw in rects:
        assert 0<=x<x+iw<=w-2*m and m<=y<y+ih<=h-m
        rb=iw*3 if color else (iw+7)//8
        assert len(raw)==rb*ih
        for k in range(ih):
            assert y+k not in rows
            full=bytearray(b'\xff'*((w-2*m)*3 if color else (w-2*m+7)//8))
            off=x*3 if color else x//8
            full[off:off+rb]=raw[k*rb:(k+1)*rb]
            if any(c!=255 for c in full):rows[y+k]=bytes(full)
    assert rows==expected,(len(rows),len(expected))

def pcl_rects(p,color):
    i=0;x=y=width=height=0;mode=2;image=None;rects=[]
    while i<len(p):
        if p[i]==12:i+=1;continue
        assert p[i]==27,(i,p[i:i+10])
        if p[i:i+2]==b'\x1bE':i+=2;continue
        m=re.match(rb'\x1b([&*][a-z])([0-9]+|)([A-Z])',p[i:]);assert m,(i,p[i:i+30])
        key=m[1]+m[3];val=int(m[2] or 0);i+=m.end()
        if key==b'*pX':x=val
        elif key==b'*pY':y=val
        elif key==b'*rS':width=val
        elif key==b'*rT':height=val
        elif key==b'*vW':i+=val
        elif key==b'*rA':assert image is None;image=[];seed=None
        elif key==b'*bM':mode=val
        elif key==b'*bW':
            assert image is not None
            b=p[i:i+val];i+=val
            rb=width*3 if color else (width+7)//8
            if mode==0: row=b
            elif mode==2:row=unpack_rle(b,rb)
            elif mode==3:
                # Decode a PCL delta over the preceding full row
                assert seed is not None
                r=bytearray(seed);k=pos=0
                while k<len(b):
                    c=b[k];k+=1;count=(c>>5)+1;skip=c&31
                    if skip==31:
                        while True:
                            t=b[k];k+=1;skip+=t
                            if t!=255:break
                    pos+=skip;assert pos+count<=rb
                    r[pos:pos+count]=b[k:k+count];k+=count;pos+=count
                assert k==len(b);row=bytes(r)
            else:raise AssertionError(mode)
            assert len(row)==rb;seed=row
            image.append(row if color else bytes(c^255 for c in row))
        elif key==b'*rB':
            assert image is not None and len(image)==height
            rects.append((x,y,width,height,b''.join(image)));image=None
    assert image is None
    return rects

def ps_rects(p,h,m):
    pat=rb'gsave 18 18 translate (\d+) 72 mul (\d+) div (\d+) 72 mul \d+ div translate (\d+) 72 mul \d+ div (\d+) 72 mul \d+ div scale\n/\w+ setcolorspace\n/A85 currentfile /ASCII85Decode filter def\n/Rsrc A85 /(\w+) filter def\n[^\n]+ image\n(.*?)~>'
    rects=[]
    for match in re.finditer(pat,p,re.S):
        x,dpi,bottom,iw,ih=map(int,match.groups()[:5]);flt=match[6];body=base64.a85decode(match[7],adobe=False)
        if flt==b'FlateDecode':raw=zlib.decompress(body)
        else:
            assert flt==b'RunLengthDecode' and body[-1]==128
            # RLE decode each literal/repeated group without row alignment
            raw=bytearray();i=0
            while i<len(body)-1:
                k=body[i];i+=1
                if k<=127:raw+=body[i:i+k+1];i+=k+1
                else:assert k>128;raw+=body[i:i+1]*(257-k);i+=1
            assert i==len(body)-1
        rects.append((x,h-m-bottom-ih,iw,ih,raw))
    assert len(rects)==p.count(b'/DataSource Rsrc >> image')
    return rects

def main():
    with tempfile.TemporaryDirectory() as d:
        d=pathlib.Path(d);src=d/'src';out=d/'out';exe=d/'enc';old=d/'legacy'
        cmd=['g++','-std=c++11','-O2','-I',str(ROOT),str(ROOT/'tests/other_encoder_native.cpp')]
        subprocess.check_call(cmd+['-o',str(exe)])
        subprocess.check_call(cmd+['-DMOBILE_PRINT_PCL5_BANDS=0','-DMOBILE_PRINT_PS_BANDS=0','-o',str(old)])
        for dpi,color,blank,fmt in [(300,True,False,'pwg'),(600,True,False,'urf'),(300,False,False,'pwg'),(600,False,False,'pwg'),(300,True,True,'urf')]:
            expected,w,h,m=fixture(src,dpi,color,blank,fmt,stress=dpi==600 and color)
            for lang in ['pcl5','ps']:
                args=[str(src),str(out),fmt,str(int(color)),lang]
                subprocess.check_call([str(old)]+args,stderr=subprocess.DEVNULL);before=out.stat().st_size
                subprocess.check_call([str(exe)]+args,stderr=subprocess.DEVNULL);p=out.read_bytes()
                rects=pcl_rects(p,color) if lang=='pcl5' else ps_rects(p,h,m)
                compare_rects(rects,expected,w,h,m,color)
                if lang=='ps' and shutil.which('gs'):
                    subprocess.check_call(['gs','-q','-dBATCH','-dNOPAUSE','-sDEVICE=nullpage',str(out)],stdout=subprocess.DEVNULL)
                print(f'{dpi} dpi {"RGB" if color else "mono"} {"blank " if blank else ""}{lang}: {before:,} -> {len(p):,}, {len(rects)} bands; exact pixels')
if __name__=='__main__':main()
