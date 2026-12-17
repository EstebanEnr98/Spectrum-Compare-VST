// This script uses REA tools to analyze the Metering v6.vst3 binary
// for tilt convention behavior

// We need to search for patterns in the binary that relate to:
// 1. Tilt behavior and white noise reference
// 2. The formula used for tilt offset calculation
// 3. The reference frequency (50 Hz mentioned in the code)

const fs = require('fs');

// First, let's extract all strings from the binary including contextual information
try {
    const data = fs.readFileSync('C:\\Users\\locop\\OneDrive\\Escritorio\\Trabajo\\Metering v6.vst3\\Contents\\x86_64-win\\Metering v6.vst3');
    const text = data.toString('latin1');
    
    // Search for strings containing tilt-related information
    const tiltRelatedPattern = /tilt|Tilt|TILT|noise|Noise|NOISE|white|White|WHITE|pink|Pink|PINK|slope|Slope|reference|Reference|50|Hz|dB|oct/gi;
    const strings = text.match(/[^\x00-\x1F\x7F-\xFF]{4,}/g) || [];
    
    // Build context for tilt-related strings
    const results = [];
    strings.forEach((s, i) => {
        if (tiltRelatedPattern.test(s)) {
            const start = Math.max(0, i - 3);
            const end = Math.min(strings.length, i + 4);
            results.push({
                context: strings.slice(start, end).join(' | '),
                matchedString: s
            });
        }
    });
    
    // Write results to file
    const output = results.map(r => `Matched: "${r.matchedString}"\nContext: ${r.context}\n---`).join('\n');
    fs.writeFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\rea_tilt_analysis.txt', output);
    
    console.log('REA tilt analysis complete. Found', results.length, 'relevant strings.');
    
    // Also search for floating point numbers that might be tilt values
    const floatPattern = /[0-9]+\.[0-9]+/;
    const floats = text.match(floatPattern) || [];
    const uniqueFloats = [...new Set(floats)];
    fs.writeFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\rea_float_values.txt', uniqueFloats.join('\n'));
    console.log('Found', uniqueFloats.length, 'unique float values');
    
} catch(e) {
    console.error('Error:', e.message);
    fs.writeFileSync('C:\\Users\\locop\\Downloads\\SpectrumCompare\\ref\\rea_error.txt', e.message);
}