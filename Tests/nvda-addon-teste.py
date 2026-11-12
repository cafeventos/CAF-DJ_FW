# Testa o complemento do NVDA (nvda-addon) fora do Windows, com um NVDA de mentira e um FIFO no lugar do canal.
# Uso: python3 Tests/nvda-addon-teste.py nvda-addon/globalPlugins/cafdjFone.py (roda numa pasta temporaria)
import sys, types, os, threading, time, struct, ctypes, importlib.util
calls=[]
class GP:
    def __init__(self): pass
    def terminate(self): pass
class WP:
    def __init__(self, ch, rate, bits):
        self.channels, self.samplesPerSec, self.bitsPerSample = ch, rate, bits
        self.trim=True
    def feed(self, data, size=None, onDone=None):
        calls.append(('feed', bytes(data) if isinstance(data,(bytes,bytearray)) else ctypes.string_at(data, size), onDone))
    def stop(self): calls.append(('stop',))
    def idle(self): calls.append(('idle',))
    def startTrimmingLeadingSilence(self, start=True): self.trim=start
class Log:
    def __getattr__(self, n): return lambda *a, **k: None
sys.modules['globalPluginHandler']=types.SimpleNamespace(GlobalPlugin=GP)
sys.modules['nvwave']=types.SimpleNamespace(WavePlayer=WP)
sys.modules['logHandler']=types.SimpleNamespace(log=Log())
spec=importlib.util.spec_from_file_location('cafdjFone', sys.argv[1]); m=importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
fifo=os.path.abspath('pipe'); 
if os.path.exists(fifo): os.remove(fifo)
m.PIPE=fifo; m.RETRY_SECONDS=0.1
plugin=m.GlobalPlugin()
p=WP(1,22050,16)
ok=lambda c,msg: print(('OK  ' if c else 'FAIL'), msg)
# 1: sem CAF-DJ
p.feed(b'\x10\x20'*100)
ok(calls[-1][1]==b'\x10\x20'*100, 'sem CAF-DJ: som normal')
# 2: com CAF-DJ
os.mkfifo(fifo); got=bytearray(); stopRead=threading.Event()
def reader():
    with open(fifo,'rb',buffering=0) as f:
        while not stopRead.is_set():
            b=f.read(65536)
            if not b: break
            got.extend(b)
t=threading.Thread(target=reader,daemon=True); t.start()
time.sleep(0.2)
done=[]
buf=ctypes.create_string_buffer(b'\x01\x02'*50)
p.feed(ctypes.c_void_p(ctypes.addressof(buf)), 100, onDone=lambda: done.append(1))
ok(calls[-1][1]==b'\x00'*100 and calls[-1][2] is not None, 'com CAF-DJ: silencio no computador, onDone mantido')
ok(p.trim is False, 'corte de silencio do NVDA desligado')
p.idle(); p.stop(); time.sleep(0.3)
hdr=struct.unpack('<4sIIHHI', bytes(got[:20]))
ok(hdr==(b'CDJA', id(p)&0xffffffff, 22050, 1, 16, 100) and bytes(got[20:120])==b'\x01\x02'*50, 'mensagem de som certa')
ok(bytes(got[120:124])==b'CDJI' and bytes(got[140:144])==b'CDJS', 'fim da fala e parada')
p8=WP(1,22050,8); p8.feed(b'\xff'*10); ok(calls[-1][1]==b'\x80'*10,'8 bits: silencio 0x80')
# 3: CAF-DJ fechou
stopRead.set(); 
p.feed(b'\x05'*10)  # acorda leitor
time.sleep(0.3); os.remove(fifo)
for i in range(5):
    p.feed(b'\x07'*10); time.sleep(0.2)
ok(calls[-1][1]==b'\x07'*10, 'CAF-DJ fechou: volta ao computador')
# 4: CAF-DJ travado (nao le)
os.mkfifo(fifo)
hold=[]
def stuck():
    hold.append(open(fifo,'rb',buffering=0))  # abre e nunca le
threading.Thread(target=stuck,daemon=True).start(); time.sleep(0.3)
t0=time.time(); back=None
for i in range(80):
    p.feed(b'\x09'*8192); time.sleep(0.05)
    if calls[-1][1][:1]==b'\x09': back=time.time()-t0; break
ok(back is not None and back<2.2, 'CAF-DJ travado: voltou ao computador em %ss'%back)
for i in range(10):
    p.feed(b'\x0a'*100); time.sleep(0.1)
ok(all(c[1]==b'\x0a'*100 for c in calls[-10:]), 'continua no computador (sem vai e volta)')
plugin.terminate()
ok(WP.feed.__name__=='feed' and WP.feed is not m._feed, 'complemento desligado: NVDA original')
os.remove(fifo)
# Outro complemento (MallMuzik Headphone Cue) se instalou por cima e guardou a nossa funcao.
# Ao sair do NVDA, este desliga primeiro: nao pode desfazer o do outro nem dar erro quando chamado.
plugin2=m.GlobalPlugin(); ours=WP.feed
def otherFeed(self,data,size=None,onDone=None): return ours(self,data,size,onDone)
WP.feed=otherFeed
plugin2.terminate()
ok(WP.feed is otherFeed, 'por baixo de outro complemento: nao desfaz o dele')
n=len(calls); p.feed(b'\x0b'*100)
ok(len(calls)==n+1 and calls[-1][1]==b'\x0b'*100, 'desligado, chamado pelo outro: repassa a fala sem erro')
