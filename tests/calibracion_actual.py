"""Reproduce matematicamente el promedio de potencia FFT usado por el prototipo.
Requiere numpy. Ensayo independiente: no ejecuta JUCE ni T-RackS.
"""
import numpy as np
FS=44100; N=16384
# JUCE Hann normalizada al valor medio 1: la version de proyecto usa size*0.5
window=np.hanning(N);window *= N/window.sum()
def band_peak(signal,center):
 d=np.abs(np.fft.rfft(signal*window))/(N*0.5)
 f=np.fft.rfftfreq(N,1/FS);lo=center*2**(-1/12);hi=center*2**(1/12)
 sel=(f>=lo)&(f<=hi)
 return 20*np.log10(np.sqrt(np.mean(d[sel]**2))+1e-30),int(sel.sum())
t=np.arange(N)/FS
for center in (125,250,500,1000,2000,4000,8000):
 signal=0.1*np.sin(2*np.pi*center*t)
 measured,bins=band_peak(signal,center)
 print(f'{center:5d} Hz | senoidal: -20.00 dBFS peak | algoritmo: {measured:7.2f} dB | bins: {bins:3d}')
