const fs = require('fs');

try {
    const data = fs.readFileSync('C:\\Users\\locop\\OneDrive\\Escritorio\\Trabajo\\Metering v6.vst3\\Contents\\x86_64-win\\Metering v6.vst3');
    const text = data.toString('latin1');
    const strings = text.match(/[A-Za-z0-9_\-\s\.:]{3,}/g) || [];
    
    // Buscar contexto alrededor de 'tilt', 'Tilt', 'Noise', 'white', 'pink', 'reference'
    const searchTerms = /tilt|Tilt|TILT|noise|Noise|NOISE|white|White|WHITE|pink|Pink|PINK|reference|Reference|REFERENCE|slope|Slope|center|Center|CENTER|50|Hz/i;
    
    strings.forEach((s, i) => {
        if (searchTerms.test(s)) {
            const start = Math.max(0, i - 5);
            const end = Math.min(strings.length, i + 6);
            fs.appendFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\tilt_detailed_strings.txt', 
                strings.slice(start, end).join(' | ') + '\n---\n');
        }
    });
    
    // También buscar valores numéricos relacionados con dB y oct
    const numericStrings = strings.filter(s => /dB|oct/i.test(s));
    
    fs.writeFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\numeric_db_oct.txt', 
        numericStrings.join('\n'));
    
    // Buscar valores flotantes o números relacionados con frecuencia
    const freqStrings = strings.filter(s => /[0-9]+\.[0-9]+|Hz|hz/gi.test(s));
    fs.writeFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\frequency_strings.txt',
        freqStrings.join('\n'));
    
    console.log('Done extracting detailed tilt strings');
    console.log('Found', numericStrings.length, 'strings with dB/oct');
} catch(e) {
    console.error('Error:', e.message);
}