$files = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\' -Recurse -Filter MSBuild.exe -ErrorAction SilentlyContinue
foreach ($f in $files) { $f.FullName }