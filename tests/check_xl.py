"""Structural and pixel-content checks of generated PCL XL, not a PCL XL printer emulator."""
import sys
from pathlib import Path
def decode_rle(data):
    out=bytearray(); p=0
    while p<len(data):
        tag=data[p];p+=1
        assert tag!=128
        if tag<128:
            n=tag+1
            assert p+n<=len(data)
            out.extend(data[p:p+n]);p+=n
        else:
            assert p<len(data)
            out.extend(bytes([data[p]])*(257-tag));p+=1
    return bytes(out)
def check(path,color,dpi):
    b=path.read_bytes()
    assert b.startswith(b') HP-PCL XL;1;1;')
    i=b.index(b'\n')+1
    attrs={}; page=-1; row=0; image=False; active=False; session=False; ended=False
    margin=dpi//4; w,h=(2330,3358) if dpi==300 else (4660,6716); rowbytes=w*3 if color else (w+7)//8; padded=(rowbytes+3)&~3
    while i<len(b):
        tag=b[i];i+=1
        if tag in (0xc0,0xc1,0xd1,0xc8):
            if tag==0xc0: val=b[i];i+=1
            elif tag==0xc1: val=int.from_bytes(b[i:i+2],'little');i+=2
            elif tag==0xd1: val=(int.from_bytes(b[i:i+2],'little'),int.from_bytes(b[i+2:i+4],'little'));i+=4
            else:
                assert b[i]==0xc0;n=b[i+1];i+=2;val=b[i:i+n];i+=n
            assert b[i]==0xf8;attrs[b[i+1]]=val;i+=2
            continue
        if tag==0x41:
            assert not session and attrs[0x89]==(dpi,dpi);session=True
        elif tag==0x48: assert session
        elif tag==0x43:
            assert not active and not image;page+=1;active=True
            assert attrs[0x25]==2 and attrs[0x35]==1 and attrs[0x36]==page%2
        elif tag==0x7b: assert attrs[0x2c]==0xcc
        elif tag==0x6a:
            assert attrs[3]==(2 if color else 1)
            if not color:assert attrs[6]==b'\x00\xff'
        elif tag==0x6b: assert attrs[0x4c]==(margin,margin)
        elif tag==0xb0:
            assert active and not image and attrs[0x6c]==w and attrs[0x6b]==h and attrs[0x67]==(w,h)
            assert attrs[0x62]==(2 if color else 0) and attrs[0x64]==(0 if color else 1)
            row=0;image=True
        elif tag==0xb1:
            assert image and attrs[0x6d]==row and attrs[0x63]==1
            assert b[i]==0xfa;n=int.from_bytes(b[i+1:i+5],'little');i+=5
            chunk=b[i:i+n];i+=n;assert len(chunk)==n
            assert attrs[0x65] in (0,1)
            decoded=decode_rle(chunk) if attrs[0x65] else chunk
            assert len(decoded)==padded
            y=(row+margin)//16*16
            # Verify every visible pixel of representative rows, and flags/length of all rows.
            if row%47==0:
                ink_y=300+page*200<=y<600+page*200
                for x in range(w):
                    ink=ink_y and 256<=((x+margin)//128*128)<1024
                    if color:
                        assert decoded[3*x:3*x+3]==(b'\xff\0\0' if ink else b'\xff\xff\xff')
                    else:
                        assert bool(decoded[x//8]&(0x80>>(x%8)))!=ink
            row+=1
        elif tag==0xb2: assert image and row==h;image=False
        elif tag==0x44: assert active and not image and attrs[0x31]==1;active=False
        elif tag==0x49: assert not active and page==1
        elif tag==0x42: assert session and not active and page==1;ended=True
        else: raise AssertionError(f'Unexpected operator {tag:02x} at {i-1}')
        attrs.clear()
    assert ended and page==1
root=Path(sys.argv[1])
for dpi in (300,600):
    check(root/f'generated-mono-{dpi}.pxl',False,dpi)
    check(root/f'generated-rgb-{dpi}.pxl',True,dpi)
print('PCL XL stream, duplex page sequence, row RLE, alignment, polarity and RGB samples passed')
