# Runs the whole tour on the real desktop of this machine and keeps pictures and numbers in results.
$root = Split-Path $PSScriptRoot; $r = "$root\results"; New-Item -ItemType Directory $r -Force | Out-Null
$log = "$r\log.txt"; function Say { $input | Tee-Object -FilePath $log -Append }
"$([Environment]::OSVersion.VersionString), build $((Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').CurrentBuild)" | Say
& "$PSScriptRoot\prepare.ps1" 2>&1 | Out-String | Say
& "$root\out\unit.exe" make C:\FakeSteam
Start-Sleep 3
$d = [Environment]::GetFolderPath("Desktop")
function Everything { Get-ChildItem $d, "$env:PUBLIC\Desktop" -Recurse -Force | ForEach-Object { "$($_.FullName) $($_.Length) " + $(if (!$_.PSIsContainer) { (Get-FileHash $_.FullName).Hash }) } | Sort-Object }
$before = Everything
$env:STOWAWAY_RELEASES = "http://127.0.0.1:18080/latest"   # never the real page
Copy-Item "$root\out\StowawayTest.exe" "$r\Stowaway.exe"
$bad = 0
# Which parts of the tour to run: the ones in steps.txt, all of them for a new version, or the one that comes after a release.
$all = "asks old first xbox real hands menu hand key update find tabs rules played dice space soak changes trouble lift wallpaper leave idle".Split()
$steps = @(switch ($env:TOUR) { "whole" { $all } "published" { "published" } default { Get-Content "$PSScriptRoot\steps.txt" } })
if ($steps -contains "asks") { & "$root\out\drive.exe" $r asks "$root\out\Stowaway.exe" 2>&1 | Say; $bad += $LASTEXITCODE }
if ($steps -contains "old" -or $steps -contains "published") { # the last two released versions before this one, built again from their own code
  Set-Location $root; $mine = "v" + [regex]::Match((Get-Content src\version.h -Raw), 'VERSION_A "([\d.]+)"').Groups[1].Value
  $n = 0; $v = @(git tag -l "v*" --sort=version:refname | Where-Object { $_ -ne $mine } | Select-Object -Last 2); if (!$v) { $v = @("42dda21") }; foreach ($c in $v) { # 42dda21 is 0.4.1, from before there were releases
    $n++; & git cat-file -e "$c^{commit}" 2>$null; if ($LASTEXITCODE) { continue }
    & git worktree add -q "$root\out\w$n" $c 2>&1 | Out-Null; $b = "$root\out\w$n\build.ps1"; (Get-Content $b -Raw) -replace '(?m)^Run cl .*(DSTOWAWAY_TEST|/Od).*$', '' | Set-Content $b
    & powershell -NoProfile -ExecutionPolicy Bypass -File $b 2>&1 | Out-Null; Copy-Item "$root\out\w$n\out\Stowaway.exe" "$root\out\old$n.exe" -ErrorAction SilentlyContinue; Copy-Item "$root\out\old$n.exe" "$root\out\before.exe" -ErrorAction SilentlyContinue }
  foreach ($s in "old", "published") { if ($steps -contains $s) { & "$root\out\drive.exe" $r $s "$root\out" 2>&1 | Say; $bad += $LASTEXITCODE } } }
foreach ($s in $steps | Where-Object { $_ -notin "asks", "old", "published", "idle" }) { & "$root\out\drive.exe" $r $s 2>&1 | Say; $bad += $LASTEXITCODE }
$after = Everything
if (Compare-Object $before $after) { "FAILED  the desktop's files are not the same as before" | Say; Compare-Object $before $after | Out-String | Say; $bad++ } else { "ok      every file on the desktop is exactly as it was before" | Say }
if ($steps -contains "idle") { & "$root\out\drive.exe" $r idle "$root\out\Stowaway.exe" 2>&1 | Say; $bad += $LASTEXITCODE }
Remove-Item "$r\Stowaway.exe"
Add-Type -AssemblyName System.Drawing
Get-ChildItem "$r\*.bmp" | ForEach-Object { $b = [Drawing.Image]::FromFile($_.FullName); $b.Save($_.FullName.Replace(".bmp", ".png"), [Drawing.Imaging.ImageFormat]::Png); $b.Dispose(); Remove-Item $_.FullName }
if (!$env:TOUR -and (Test-Path "$PSScriptRoot\look.txt")) { foreach ($p in Get-Content "$PSScriptRoot\look.txt") { if (!(Test-Path "$r\$p.png")) { continue } # pictures to look at, as text in the log
  $b = [Drawing.Image]::FromFile("$r\$p.png"); $m = New-Object IO.MemoryStream; $b.Save($m, [Drawing.Imaging.ImageFormat]::Jpeg); $b.Dispose(); $t = [Convert]::ToBase64String($m.ToArray()); for ($i = 0; $i -lt $t.Length; $i += 2000) { "PICTURE $p " + $t.Substring($i, [math]::Min(2000, $t.Length - $i)) } } }
exit $(if ($bad) { 1 } else { 0 })
