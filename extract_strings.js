const fs = require('fs');

try {
    const data = fs.readFileSync('C:\\Users\\locop\\OneDrive\\Escritorio\\Trabajo\\Metering v6.vst3\\Contents\\x86_64-win\\Metering v6.vst3');
    const text = data.toString('latin1');
    const strings = text.match(/[A-Za-z0-9_\-\s\.:]{3,}/g) || [];
    
    // Buscar contexto alrededor de 'tilt'
    strings.forEach((s, i) => {
        if (/tilt|Tilt|TILT/i.test(s)) {
            const start = Math.max(0, i - 5);
            const end = Math.min(strings.length, i + 6);
            fs.appendFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\tilt_strings.txt', 
                strings.slice(start, end).join(' | ') + '\n---\n');
        }
    });
    
    console.log('Done extracting tilt strings');
} catch(e) {
    console.error('Error:', e.message);
}