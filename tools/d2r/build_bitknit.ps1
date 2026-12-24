$env:PATH="$env:SystemRoot\System32;$env:SystemRoot"
$vc=(Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2019\*\VC\Auxiliary\Build\vcvars64.bat' | Select-Object -First 1).FullName
Set-Location $PSScriptRoot
cmd /c "`"$vc`" >nul && cl /nologo /O2 /LD /EHsc bitknit.cpp /Fe:bitknit.dll"
