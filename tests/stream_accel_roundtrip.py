"""A/B exact printer stream and rejection equivalence."""
import pathlib, subprocess, tempfile, struct, random
from pclxl_roundtrip import fixture, runs
ROOT=pathlib.Path(__file__).resolve().parents[1]
def gray_fixture(path,dpi,fmt,devicek=False):
    w,h=(4961,7016) if dpi==600 else (9921,14032)
    white=b'\xff'*w
    rng=random.Random(44)
    rows={dpi//4+1:bytes(rng.randrange(256) for _ in range(w)),
          dpi//4+2:bytes(x%256 for x in range(w)),
          dpi//4+3:bytes((x//9)%256 for x in range(w))}
    if devicek:
        white=b'\0'*((w+7)//8)
        rows={y:bytes(rng.randrange(256) for _ in range((w+7)//8)) for y in rows}
    with path.open('wb') as f:
        if fmt=='urf':
            head=bytearray(32);head[0]=8;head[1]=0
            struct.pack_into('>III',head,12,w,h,dpi)
            f.write(b'UNIRAST\0'+struct.pack('>I',1)+head)
        else:
            head=bytearray(1796)
            for off,val in {276:dpi,280:dpi,372:w,376:h,384:1 if devicek else 8,388:1 if devicek else 8,392:len(white),400:3 if devicek else 18,420:1}.items():
                struct.pack_into('>I',head,off,val)
            f.write(b'RaS2'+head)
        y=0
        while y<h:
            row=rows.get(y,white);rep=1
            while rep<256 and y+rep<h and rows.get(y+rep,white)==row:rep+=1
            f.write(bytes([rep-1])+ (b'\x80' if fmt=='urf' and row==white else runs(row,1)))
            y+=rep
def run():
    with tempfile.TemporaryDirectory() as td:
        d=pathlib.Path(td)
        base,fast,src,a,b,kernel=[d/i for i in ('base','fast','src','a','b','kernel')]
        cmd=['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-I',str(ROOT),str(ROOT/'tests/stream_accel_native.cpp')]
        subprocess.run(cmd+['-DMOBILE_PRINT_STREAM_ACCEL=0','-o',str(base)],check=True)
        subprocess.run(cmd+['-o',str(fast)],check=True)
        subprocess.run(cmd+['-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-o',str(kernel)],check=True)
        subprocess.run([str(kernel)],check=True)
        cases=[(600,True,'urf','fixture'),(600,True,'pwg','fixture'),(600,False,'pwg','fixture'),(600,False,'pwg','devicek'),(600,False,'urf','gray'),(600,False,'pwg','gray')]
        for dpi,color,fmt,kind in cases:
            if kind=='fixture':fixture(src,dpi,color,False,fmt,stress=color)
            else:gray_fixture(src,dpi,fmt,kind=='devicek')
            for lang in ('xl','ps','pcl5') if dpi==600 else ('xl','ps'):
                args=[fmt,str(int(color)),lang]
                baseline=subprocess.check_output([str(base),str(src),str(a),*args,'4096'],text=True).strip()
                for block in (1,2,5,4096,8191):
                    result=subprocess.check_output([str(fast),str(src),str(b),*args,str(block)],text=True).strip()
                    assert a.read_bytes()==b.read_bytes(),(dpi,kind,lang,block)
                print(f'PASS {dpi} {kind} {fmt} {lang}: {a.stat().st_size} bytes, five chunk sizes; native A/B: {baseline}; {result}',flush=True)
        # Truncation and invalid header/control, exact rejection from both paths.
        fixture(src,600,True,False,'urf',stress=True)
        payload=src.read_bytes()
        for bad in (payload[:1],payload[:41],payload[:-1],payload[:12000],b'BAD!'+payload[4:]):
            src.write_bytes(bad)
            args=['urf','1','xl','5']
            aa=subprocess.run([str(base),str(src),str(a),*args],capture_output=True)
            bb=subprocess.run([str(fast),str(src),str(b),*args],capture_output=True)
            assert aa.returncode==bb.returncode==1 and aa.stderr==bb.stderr
        print('PASS malformed/truncated input rejection')
if __name__=='__main__':run()
