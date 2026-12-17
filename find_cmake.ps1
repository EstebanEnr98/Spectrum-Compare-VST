$files = Get-ChildItem 'C:\Program Files' -Recurse -Filter cmake.exe -ErrorAction SilentlyContinue
foreach ($f in $files) { $f.FullName }