$path = 'C:\Users\locop\Downloads\SpectrumCompare\Source\PluginEditor.cpp'
$lines = [System.IO.File]::ReadAllLines($path)
# Current file is broken (starts with constructor body)
# Need to prepend the includes
$includes = @(
'#include "PluginEditor.h"',
'#include "SongPresets.h"',
'#include "SpectrumMath.h"',
'#include <vector>',
'#include <utility>',
''
)
$new = $includes + $lines
[System.IO.File]::WriteAllLines($path, $new)
Write-Host "Restored includes. New line count: $($new.Count)"