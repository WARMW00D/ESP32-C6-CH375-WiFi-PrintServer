"""Simulate the actual sketch connection check, including transient disconnects."""
from pathlib import Path
import tempfile
import subprocess

root = Path(__file__).resolve().parents[1]
src = next(root.glob('*.ino')).read_text()
fn = src[src.index('void checkPrinterConnection() {'):src.index('bool sendToPrinter(', src.index('void checkPrinterConnection() {'))]
pre = r'''
#include <cassert>
#include <cstdint>
unsigned long now=0;
unsigned long millis(){return now;}
bool printerReady=true,alive=true;
unsigned pjlModelProbesLeft=0, disconnects=0;
constexpr uint8_t CH375_USB_INT_DISCONNECT=0x16;
uint8_t status=0x15;
struct { void println(const char*){} } Serial;
bool ch375CheckExist(uint8_t){return alive;}
bool initPrinter(bool){return true;}
uint8_t ch375TestConnect(){return status;}
void recomputeIdleLedState(){}
void markPrinterDisconnected(){printerReady=false;++disconnects;}
'''
post = r'''
void tick(uint8_t s){status=s;now+=2000;checkPrinterConnection();}
int main(){
 tick(0x16); assert(printerReady && disconnects==0);
 tick(0x15); assert(printerReady && disconnects==0);
 tick(0x16); assert(printerReady && disconnects==0);
 tick(0x16); assert(!printerReady && disconnects==1);
 tick(0x15); assert(printerReady);
 tick(0x16); assert(printerReady && disconnects==1);
 alive=false;tick(0x16);assert(!printerReady&&disconnects==2);
 alive=true;tick(0x15);assert(printerReady);
 tick(0x16);assert(printerReady&&disconnects==2);
 tick(0);assert(printerReady&&disconnects==2);
 tick(0x16);assert(printerReady&&disconnects==2);
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'test.cpp'
    p.write_text(pre+fn+post)
    exe=Path(d)/'test'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',str(p),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('USB disconnect confirmation tests passed')
