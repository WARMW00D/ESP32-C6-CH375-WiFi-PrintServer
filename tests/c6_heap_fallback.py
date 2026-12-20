"""Simulate bounded encoder allocation on C6 without hardware."""
import tempfile, pathlib, subprocess
from pclxl_roundtrip import ROOT,fixture,verify
from other_roundtrip import ps_rects,pcl_rects,compare_rects

def main():
    with tempfile.TemporaryDirectory() as d:
        d=pathlib.Path(d);src=d/'src';out=d/'out'
        def build(name,driver,*flags):
            exe=d/name
            subprocess.check_call(['g++','-std=c++11','-O2','-I',str(ROOT),str(ROOT/'tests'/driver),*flags,'-o',str(exe)])
            return exe
        other='other_encoder_native.cpp';xl='pclxl_encoder_native.cpp'
        low=build('low',other,'-DMOBILE_PRINT_TEST_HEAP_LIMIT=21000')
        zero=build('zero',other,'-DMOBILE_PRINT_TEST_HEAP_LIMIT=0')
        legacy=build('legacy',other,'-DMOBILE_PRINT_PS_BANDS=0','-DMOBILE_PRINT_PCL5_BANDS=0')
        xlow=build('xlow',xl,'-DMOBILE_PRINT_TEST_HEAP_LIMIT=21000')
        xzero=build('xzero',xl,'-DMOBILE_PRINT_TEST_HEAP_LIMIT=0')
        xold=build('xold',xl,'-DMOBILE_PRINT_XL_ADAPTIVE=0')
        def run(exe,*args):
            subprocess.check_call([str(exe),str(src),str(out),*args],stderr=subprocess.DEVNULL)
            return out.read_bytes()
        expected,w,h,m=fixture(src,600,True,fmt='urf',stress=True)
        args=('urf','1')
        p=run(low,*args,'ps');compare_rects(ps_rects(p,h,m),expected,w,h,m,True)
        assert run(zero,*args,'ps')==run(legacy,*args,'ps')
        run(xlow,*args);verify(out.read_bytes(),expected,w,h,m,True,adaptive=True)
        assert run(xzero,*args)==run(xold,*args)
        verify(out.read_bytes(),expected,w,h,m,True,adaptive=False)
        expected,w,h,m=fixture(src,300,False)
        args=('pwg','0','pcl5')
        compare_rects(pcl_rects(run(low,*args),False),expected,w,h,m,False)
        assert run(zero,*args)==run(legacy,*args)
        print('PASS: low-memory bands and zero-allocation legacy fallback (PS, PCL5, PCL XL)')
if __name__=='__main__':main()
