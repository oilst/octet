import numpy as np, subprocess, sys, os, json, re
from scipy.io import wavfile
from scipy.signal import resample_poly
from fractions import Fraction
from concurrent.futures import ThreadPoolExecutor
S=os.path.dirname(os.path.abspath(__file__)); BIN=sys.argv[1] if len(sys.argv)>1 else 'cand_o'
R=48000; TAIL=4; BEAT=60/122
def load(n):
    r,x=wavfile.read(f'{S}/dry/{n}.wav'); assert r==R; return x.astype('f8')
def pad(x): return np.vstack([x,np.zeros((TAIL*R,2))])
def rs(x,a,b):
    f=Fraction(b,a); return x if f==1 else resample_poly(x,f.numerator,f.denominator,axis=0)
D={k:load(k) for k in ['chord','drums','pad','now-dub','now-grains','now-tanh']}
D['mix']=D['chord']*0.9+D['drums']*0.8
os.makedirs(f'{S}/tmp',exist_ok=True); os.makedirs(f'{S}/out',exist_ok=True)
def run(id,mod,src,rate=R,src2=None,**kw):
    a,b,o=[f'{S}/tmp/{id}.{e}' for e in ('a','b','o')]
    W=3*R if mod=='beads' else 0
    rs(np.vstack([np.zeros((W,2)),pad(D[src])]),R,rate).astype('f4').tofile(a)
    (np.zeros(0) if src2 is None else (np.asarray(src2) if not isinstance(src2,str) else rs(pad(D[src2]),R,rate))).astype('f4').tofile(b)
    p=subprocess.run([f'{S}/{BIN}',mod,a,b,o]+[f'{k}={v}' for k,v in kw.items()],capture_output=True,text=True)
    if p.returncode or p.stderr: print(id,'FAULT',p.returncode,p.stderr[:1500])
    y=np.fromfile(o,'f4').reshape(-1,2).astype('f8'); r,cpu,mem=p.stdout.split()
    return rs(y,rate,R)[W:],float(cpu),int(mem)
G=dict(density=.72,size=.72,time=.12,timernd=.35,shape=.6,mix=.75,reverb=.45)
clk=dict(size=1.0,density=.47,time=0,shape=0,clock=BEAT*.75,mix=.5)
def notes(ps):
    return [v for t0,t1,root in [(0,7.7,57),(7.9,11.7,62),(11.8,15.6,57)] for iv in (-12,0,3,10,14) for v in (t0,t1,root+iv-ps,.22)]
C=[
('02-beads-grains-clean','beads','chord',48000,None,dict(G,media=3)),
('03-beads-grains-dirty-tape','beads','chord',24000,None,dict(G,media=0)),
('04-beads-grains-octave-up','beads','chord',48000,None,dict(G,media=3,pitch=12,feedback=.45,reverb=.6,density=.78,size=.8)),
('05-beads-tape-echo','beads','chord',24000,None,dict(clk,media=0,feedback=.6,reverb=.45)),
('06-beads-wavetable-pad','beadsynth','pad',48000,'NOTES',dict(density=.75,size=.8,time=.15,scan=.5,timernd=.25,shape=.65,mix=.85,reverb=.55,feedback=.3)),
('11-beads-grains-drums','beads','drums',32000,None,dict(media=2,density=.3,size=.55,time=.08,timernd=.5,shape=.2,mix=.5,pitch=-12,reverb=.25)),
('07-warps-fold','warps','chord',96000,'chord',dict(carrier=0,algo=.125,timbre=.2,sweep=.6,drive0=.6,drive1=.6)),
('08-warps-frequency-shift','warps','chord',96000,None,dict(shift=1,carrier=1,shiftL=.66,shiftR=.34,timbre=1,drive0=.45,drive1=.6)),
('12-warps-vocoder','warps','drums',96000,'pad',dict(carrier=0,algo=.86,timbre=.5,drive0=.8,drive1=.8)),
('13-warps-ring-drums','warps','drums',96000,None,dict(carrier=2,note=52,algo=.27,timbre=.55,drive0=.6,drive1=.75)),
('14-airwindows-mackity-drums','mackity','drums',R,None,dict(A=.2,B=.8)),
('15-airwindows-totape-mix','totape','mix',R,None,dict(A=.7,B=.5,C=.5,D=.6,E=.4,F=.5,G=.6,H=.5,I=.5)),
('16-airwindows-dubly-mix','dubly','mix',R,None,dict(A=.75,B=.5,C=.6,D=.5)),
('09-airwindows-galactic','galactic','chord',R,None,dict(A=.35,B=.45,C=.4,D=1.,E=.24)),
('10-airwindows-verbity','verbity','chord',R,None,dict(A=.6,B=.65,C=.45,D=.2)),
('17-cloudseed-dark-plate','cloudseed','chord',R,None,dict()),
('18-cloudseed-long','cloudseed','chord',R,None,dict(p1=0,p6=.8,p8=.8,p24=.75,p28=.8)),
]
if __name__=='__main__':
    # pitch of the wavetable voice at 0 semitones
    y,_,_=run('pitch','beadsynth','pad',src2=[0,5,0,1],mix=0,time=0,size=.5,shape=.5,density=.5,feedback=0)
    seg=y[R:3*R,0]*np.hanning(2*R); f=np.fft.rfftfreq(2*R,1/R); sp=abs(np.fft.rfft(seg)); 
    pk=[f[i] for i in np.argsort(sp)[::-1][:6]]; print('pitch at 0:',pk)
    base=69+12*np.log2(min(pk)/440); print('note',base)
    def job(c):
        id,mod,src,rate,s2,kw=c
        if s2=='NOTES': s2=notes(round(base))
        return id,run(id,mod,src,rate,s2,**kw)
    with ThreadPoolExecutor(8) as ex: res=list(ex.map(job,C))
    for id,(y,cpu,mem) in res: np.save(f'{S}/out/{id}.npy',y)
    json.dump({i:[c,m] for i,(y,c,m) in res},open(f'{S}/out/load.json','w'))
