import numpy as np, subprocess, tempfile, pathlib, math
here=pathlib.Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
 exe=str(pathlib.Path(tmp)/'band_probe')
 subprocess.run(['g++','-std=c++17','-O2',str(here/'band_probe.cpp'),'-o',exe],check=True)
 def measure(x,sr,low,high):
  n=len(x);w=np.hanning(n);w*=n/w.sum(); spec=np.abs(np.fft.rfft(x*w)).astype(np.float32)
  r=subprocess.run([exe,str(n),str(sr),str(low),str(high)],input=spec.tobytes(),capture_output=True,check=True)
  p,rms=map(float,r.stdout.split());assert abs(rms-.5)<1e-12;return p
 checks=0
 for sr in (44100,48000,96000):
  n=16384;t=np.arange(n)/sr
  for freq in (250,500,1000,2000,4000,8000):
   for level in (-30,-20,-6):
    for phase in (0,1.1,2.5):
     for ratio in (0.99,1.0,1.01):
      x=10**(level/20)*np.sin(2*np.pi*freq*ratio*t+phase)
      p=measure(x,sr,freq*2**(-1/12),freq*2**(1/12));db=10*np.log10(p)
      assert abs(db-level)<0.85,(sr,freq,level,phase,ratio,db);checks+=1
  assert measure(np.zeros(n),sr,900,1100)==0;checks+=1
  # At fixed FFT size, tiny bands may contain no independent bin: must output no measurement.
  assert measure(np.zeros(n),sr,1.0,1.1)==0;checks+=1
 rng=np.random.default_rng(3024);sr=44100;n=16384
 white=rng.standard_normal(n);X=np.fft.rfft(white);freqs=np.fft.rfftfreq(n,1/sr);X[0]=0;X[1:]/=np.sqrt(freqs[1:]);pink=np.fft.irfft(X,n)
 for sig,name,target in ((white,'white',3.01),(pink,'pink',0.0)):
  for f in (500,1000,2000,4000):
   a=measure(sig,sr,f*2**(-1/12),f*2**(1/12));b=measure(sig,sr,f*2*2**(-1/12),f*2*2**(1/12));slope=10*np.log10(b/a)
   assert abs(slope-target)<2.6,(name,f,slope);checks+=1
 print(f'OK: {checks} comprobaciones de la implementacion SpectrumMath.h')
