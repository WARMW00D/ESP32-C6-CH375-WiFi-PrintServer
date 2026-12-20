"""Generate PWG/URF, run native firmware encoder, independently reconstruct PCL XL pixels."""
import pathlib,random,struct,subprocess,tempfile,sys
ROOT=pathlib.Path(__file__).resolve().parents[1]
def runs(row,pix):
    out=bytearray();n=len(row)//pix;i=0
    while i<n:
        a=i*pix;v=row[a:a+pix];k=1
        while i+k<n and k<128 and row[(i+k)*pix:(i+k+1)*pix]==v:k+=1
        if k>=2 or i==n-1:
            out.append(k-1);out+=v;i+=k;continue
        k=1
        while i+k<n and k<128:
            j=(i+k)*pix
            if i+k+1<n and row[j:j+pix]==row[j+pix:j+2*pix]:break
            k+=1
        out.append(257-k if k>1 else 0);out+=row[a:a+k*pix];i+=k
    return bytes(out)
def fixture(path,dpi,color,blank=False,fmt="pwg",stress=False):
    w,h=(2481,3508) if dpi==300 else (4961,7016)
    m=dpi//4;ow=w-2*m;rb=w*3 if color else (w+7)//8;white=b'\xff'*rb
    rows={};expected={};rng=random.Random(938)
    if not blank:
        # White lines, gradient identical rows, RLE flat stripes, random raw,
        # and a changing extent to exercise image boundaries and horizontal crop.
        for y in range(m+3,m+3+270):
            if y in (m+205,m+220):continue
            full=bytearray(white)
            if color:
                a=(m+37)*3;b=(m+637)*3
                if y<m+205: pat=bytes((j//3)%256 for j in range(b-a))
                elif y<m+220:pat=b'\x11'*(b-a)
                else:pat=bytes(rng.randrange(256) for _ in range(b-a))
                full[a:b]=pat
            else:
                for x in range(m+17,m+470):
                    if (y<m+205 and x%13<3) or (m+205<=y<m+220) or (y>=m+220 and rng.randrange(2)):
                        full[x//8]&=~(128>>(x%8))
            rows[y]=bytes(full)
        full=bytearray(white)
        if color:full[(w-m-1)*3:(w-m)*3]=b'\x12\x34\x56'
        else:full[(w-m-1)//8]&=~(128>>((w-m-1)%8))
        rows[h-m-1]=bytes(full)
    if stress and color:
        # Force full-width, changing, random/identical rows across a band
        # capacity boundary, then a different span and a long white gap.
        data=bytes(rng.randrange(256) for _ in range(ow*3))
        for y in range(m+300,m+314):
            r=bytearray(white)
            r[m*3:(w-m)*3]=data if y%3 else bytes(rng.randrange(256) for _ in range(ow*3))
            rows[y]=bytes(r)
    for y,row in rows.items():
        if color:expected[y]=row[m*3:(w-m)*3]
        else:
            crop=bytearray(b'\xff'*((ow+7)//8))
            for x in range(ow):
                if not(row[(x+m)//8] & (128>>((x+m)%8))):crop[x//8]&=~(128>>(x%8))
            expected[y]=bytes(crop)
    # PWG RGB or 1-bit sGray with white=1.
    head=bytearray(1796)
    for off,val in {276:dpi,280:dpi,372:w,376:h,384:8 if color else 1,388:24 if color else 1,392:rb,400:19 if color else 18,420:3 if color else 1}.items():
        struct.pack_into('>I',head,off,val)
    with path.open('wb') as f:
        if fmt=='urf':
            assert color
            hdr=bytearray(32);hdr[0]=24;hdr[1]=1
            struct.pack_into('>III',hdr,12,w,h,dpi)
            f.write(b'UNIRAST\0'+struct.pack('>I',1)+hdr)
        else:f.write(b'RaS2'+head)
        y=0
        while y<h:
            row=rows.get(y,white);repeat=1
            while repeat<256 and y+repeat<h and rows.get(y+repeat,white)==row:repeat+=1
            f.write(bytes([repeat-1])+runs(row,3 if color else 1));y+=repeat
    return expected,w,h,m
def unpack_rle(b,n):
    out=bytearray();i=0
    while i<len(b):
        k=b[i];i+=1
        if k<=127:out+=b[i:i+k+1];i+=k+1
        elif k>=129:out+=b[i:i+1]*(257-k);i+=1
        else:raise AssertionError('unexpected RLE marker')
    assert len(out)==n
    return out
def decode_delta(b,n,h):
    seed=bytearray(n);i=0
    for _ in range(h):
        length=int.from_bytes(b[i:i+2],'little');i+=2;end=i+length;x=0
        while i<end:
            c=b[i];i+=1;k=(c>>5)+1;skip=c&31
            if skip==31:
                while True:
                    ext=b[i];i+=1;skip+=ext
                    if ext!=255:break
            x+=skip;assert x+k<=n
            seed[x:x+k]=b[i:i+k];i+=k;x+=k
        assert i==end
        yield bytes(seed)
    assert i==len(b)
def verify(prn,expected,w,h,m,color,adaptive=True):
    i=prn.index(b'\n',prn.index(b') HP-PCL XL;'))+1
    end=prn.index(b'\x1b%-12345X',i);attrs={};value=None;cursor=None;image=None;last=None
    rows={};modes=set();images=0;pages=0
    while i<end:
        tag=prn[i];i+=1
        if tag==0xc0:value=prn[i];i+=1
        elif tag==0xc1:value=int.from_bytes(prn[i:i+2],'little');i+=2
        elif tag==0xd1:value=struct.unpack_from('<HH',prn,i);i+=4
        elif tag==0xc8:
            assert prn[i]==0xc0;i+=1;k=prn[i];i+=1;value=prn[i:i+k];i+=k
        elif tag==0xf8:attrs[prn[i]]=value;i+=1
        elif tag==0xfa:
            n=int.from_bytes(prn[i:i+4],'little');i+=4;body=prn[i:i+n];i+=n
            assert last[0]==0xb1 and image
            mode=last[1][101];modes.add(mode)
            sx,sy,iw,ih,done=image
            line,bh=last[1][109],last[1][99];assert line==done and done+bh<=ih
            rb=iw*3 if color else (iw+7)//8;pad=(rb+3)//4*4
            if mode==3:parts=decode_delta(body,rb,bh)
            else:
                raw=body if mode==0 else unpack_rle(body,pad*bh)
                assert len(raw)==pad*bh
                parts=(raw[k*pad:k*pad+rb] for k in range(bh))
            for y,part in enumerate(parts,sy+done):
                if adaptive:assert y not in rows
                if color:
                    full=bytearray(b'\xff'*((w-2*m)*3));x=(sx-m)*3;full[x:x+rb]=part
                else:
                    assert (sx-m)%8==0
                    full=bytearray(b'\xff'*((w-2*m+7)//8));x=(sx-m)//8;full[x:x+rb]=part
                # Ignore blank reconstructed rows; compare exact non-white pixels.
                if any(c!=255 for c in full):rows[y]=bytes(full)
            image=(sx,sy,iw,ih,done+bh)
        elif 0x40<=tag<=0xbf:
            if tag==0x6b:cursor=attrs[76]
            elif tag==0xb0:
                assert image is None and attrs[103]==(attrs[108],attrs[107])
                image=(*cursor,attrs[108],attrs[107],0);images+=1
            elif tag==0xb2:assert image and image[3]==image[4];image=None
            elif tag==0x44:pages+=1
            last=(tag,attrs);attrs={}
        else:raise AssertionError(hex(tag))
    assert pages==1 and image is None and rows==expected,(len(rows),len(expected))
    if adaptive and not expected:assert images==0
    return modes,images
def main():
    with tempfile.TemporaryDirectory() as d:
        d=pathlib.Path(d);source=d/'in.pwg';out=d/'out.prn';exe=d/'encoder';old=d/'legacy'
        cmd=['g++','-std=c++11','-O2','-I',str(ROOT),str(ROOT/'tests/pclxl_encoder_native.cpp')]
        subprocess.run(cmd+['-o',str(exe)],check=True)
        subprocess.run(cmd+['-DMOBILE_PRINT_XL_ADAPTIVE=0','-o',str(old)],check=True)
        all_modes=set()
        for dpi,color,blank,fmt in [(300,True,False,"pwg"),(600,True,False,"urf"),(300,False,False,"pwg"),(600,False,False,"pwg"),(300,True,True,"urf")]:
            expected,w,h,m=fixture(source,dpi,color,blank,fmt)
            args=[str(source),str(out),fmt,str(int(color))]
            subprocess.run([str(exe)]+args,check=True)
            data=out.read_bytes();modes,images=verify(data,expected,w,h,m,color)
            all_modes|=modes
            subprocess.run([str(old)]+args,check=True)
            olddata=out.read_bytes();verify(olddata,expected,w,h,m,color,False)
            print(f'{dpi} dpi {"RGB" if color else "mono"}{" blank" if blank else ""}: {len(olddata):,} -> {len(data):,} bytes; modes={sorted(modes)} bands={images}; pixels identical')
        assert all_modes=={0,1,3},all_modes
if __name__=='__main__':main()
