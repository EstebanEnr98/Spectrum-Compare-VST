"""Analiza segmentos reales del WAV del video; llama SpectrumMath.h compilado.
Sin emular UI ni T-RackS. dB referidos al pico senoidal."""
import numpy as np, wave, subprocess, tempfile, pathlib, sys
p=pathlib.Path(sys.argv[1] if len(sys.argv)>1 else '/home/user/Medicion_automatica/secuencia_prueba.wav')
with wave.open(str(p),'rb') as w:
 sr=w.getframerate(); ch=w.getnchannels(); samp=w.getsampwidth(); raw=w.readframes(w.getnframes())
print('WAV',sr,ch,'bytes',samp)
assert samp==2
x=np.frombuffer(raw,dtype='<i2').reshape(-1,ch)[:,0]/32768.
n=16384; window=np.hanning(n);window*=n/window.sum()
with tempfile.TemporaryDirectory() as tmp:
 exe=str(pathlib.Path(tmp)/'band_probe'); subprocess.run(['g++','-std=c++17','-O2',str(pathlib.Path(__file__).parent/'band_probe.cpp'),'-o',exe],check=True)
 for i,f in enumerate([31.25,62.5,125,250,500,1000,2000,4000,8000,16000]):
  segment=x[int((12+i*6)*sr):int((12+i*6)*sr)+n]; mag=abs(np.fft.rfft(segment*window)).astype('float32');
  first=round(6*np.log2(f/1000)); center=1000*2**(first/6); lo=center*2**(-1/12);hi=center*2**(1/12)
  r=subprocess.run([exe,str(n),str(sr),str(lo),str(hi)],input=mag.tobytes(),capture_output=True,check=True);power=float(r.stdout.split()[0]); db=10*np.log10(power) if power>0 else float('-inf')
  print(f'{f:7.2f} Hz: {db:7.2f} dB (banda {center:.2f} Hz)')
