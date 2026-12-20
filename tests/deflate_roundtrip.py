import pathlib,random,subprocess,tempfile,zlib
ROOT=pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d);exe=p/'deflate';src=p/'src';out=p/'out'
    subprocess.check_call(['g++','-std=c++11','-O2','-I',str(ROOT),str(ROOT/'tests/deflate_native.cpp'),'-o',str(exe)])
    rng=random.Random(286)
    cases=[(b'',1),(b'\xff',1),(b'ab',1),(b'abc',3),(b'\xff'*65532,14900),
           (bytes(range(256))*255,256),(bytes(rng.randrange(256) for _ in range(65532)),14001),
           (b'abc'*21844,1024),(bytes(range(256))*128*2,32768)]
    # Maximum valid band is 65535; use the last case at that boundary.
    cases[-1]=(cases[-1][0][:-1],cases[-1][1])
    for n in (257,258,259,32767,32768,32769):
        cases.append((bytes(rng.randrange(256) for _ in range(n//2))*2+b'!'*(n%2),max(1,n//2)))
    for data,stride in cases:
        src.write_bytes(data);subprocess.check_call([str(exe),str(src),str(out),str(stride)])
        assert zlib.decompress(out.read_bytes())==data,(len(data),stride)
    print(f'PASS: {len(cases)} independent zlib round-trips')
