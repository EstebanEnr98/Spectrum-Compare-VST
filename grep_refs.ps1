$files = Get-ChildItem 'C:\Users\locop\Downloads\SpectrumCompare\Source' -Include *.h,*.cpp -Recurse
$pattern = 'diag9|fastSize|fastFft|fastWindow|fastData|spectrum12|spectrum11|SpectrumAnalyzerTestAccess'
foreach ($f in $files) {
  $matches2 = Select-String -Path $f.FullName -Pattern $pattern
  foreach ($m in $matches2) {
    $line = $m.Line
    if ($line.Length -gt 130) { $line = $line.Substring(0,130) }
    Write-Host ($f.Name + ':' + $m.LineNumber + ': ' + $line)
  }
}
Write-Host '--- search done ---'
