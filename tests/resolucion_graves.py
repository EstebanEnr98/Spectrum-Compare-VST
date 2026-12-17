"""Error de ancho de banda discreto para ruido blanco ideal, no simulación de T-RackS.
No estima el sesgo de envolvente Peak ni la respuesta a tonos."""
import math
for sr in (44100,48000):
 print('Frecuencia de muestreo',sr)
 for center in (31.25, 35.077, 62.5, 100,125,200):
  low=center*2**(-1/12); high=center*2**(1/12)
  row=[]
  for n in (16384,65536):
   df=sr/n; a=math.ceil(low/df);b=math.floor(high/df);bins=max(0,b-a+1)
   err=10*math.log10(bins*df/(high-low)) if bins else float('-inf')
   row.append(f'{err:+.2f} dB ({bins} bins)')
  print(f'{center:7.2f} Hz  16k {row[0]:>18}   64k {row[1]}')
