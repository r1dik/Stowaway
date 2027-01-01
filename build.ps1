# Builds the program and its tests with Visual Studio's own compiler. Nothing else is needed.
$ErrorActionPreference = "Stop"; Set-Location $PSScriptRoot
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object { if ($_ -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
New-Item -ItemType Directory out, out\r, out\t, out\u, out\d -Force | Out-Null
$libs = "ole32.lib", "oleaut32.lib", "uuid.lib", "shell32.lib", "shlwapi.lib", "comctl32.lib", "shcore.lib", "gdi32.lib", "user32.lib", "advapi32.lib", "winhttp.lib", "bcrypt.lib", "windowscodecs.lib"
$late = "ole32", "oleaut32", "shell32", "shlwapi", "comctl32", "shcore", "gdi32", "winhttp", "bcrypt" | ForEach-Object { "/DELAYLOAD:$_.dll" }   # so the waiting guard loads next to nothing
$common = "/nologo", "/std:c++17", "/W4", "/wd4100", "/wd4458", "/wd4244", "/wd4267", "/wd4456", "/wd4457", "/wd4127", "/wd4702", "/wd4324", "/MT", "/GR-", "/D_HAS_EXCEPTIONS=0", "/D_CRT_SECURE_NO_WARNINGS", "/D_CRT_NONSTDC_NO_WARNINGS", "/utf-8", "/guard:cf"
$src = "main", "model", "text", "games", "steamtags", "helper", "setup", "draw", "update", "space" | ForEach-Object { "src\$_.cpp" }
function Run { $all = @($args | ForEach-Object { $_ }); $exe = $all[0]; $rest = $all[1..($all.Count - 1)]; & $exe @rest; if ($LASTEXITCODE) { throw "$exe failed" } }
Run rc /nologo /fo out\app.res src\app.rc
Run cl @common /O1 /GL /MP $src out\app.res /Foout\r\ /Feout\Stowaway.exe /link /IGNORE:4199 /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /CETCOMPAT /guard:cf $libs delayimp.lib $late
Run cl @common /O1 /MP /DSTOWAWAY_TEST $src out\app.res /Foout\t\ /Feout\StowawayTest.exe /link /IGNORE:4199 /SUBSYSTEM:WINDOWS $libs delayimp.lib $late
Run cl @common /Od test\unit.cpp src\model.cpp src\text.cpp src\games.cpp src\steamtags.cpp src\update.cpp src\setup.cpp /Foout\u\ /Feout\unit.exe /link $libs delayimp.lib /DELAYLOAD:comctl32.dll
Run cl @common /Od /DSTOWAWAY_TEST test\drive.cpp src\model.cpp src\text.cpp src\setup.cpp src\update.cpp /Foout\d\ /Feout\drive.exe /link $libs psapi.lib ws2_32.lib delayimp.lib /DELAYLOAD:comctl32.dll   # the old comctl32 these get has no such dialogs
Get-Item out\*.exe | ForEach-Object { "$($_.Name)  $([math]::Round($_.Length / 1KB)) KB" }
