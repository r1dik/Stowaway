# Makes a believable PC: a desktop with things on it, and shops with made-up games installed.
$ErrorActionPreference = "Stop"
$d = [Environment]::GetFolderPath("Desktop"); $sh = New-Object -ComObject WScript.Shell
function Link($path, $target, $arguments = "") { $l = $sh.CreateShortcut($path); $l.TargetPath = $target; $l.Arguments = $arguments; $l.Save() }
function Url($name, $url) { Set-Content "$d\$name.url" "[InternetShortcut]`r`nURL=$url`r`n" -Encoding ascii }
Get-ChildItem $d, "$env:PUBLIC\Desktop" -ErrorAction SilentlyContinue | ForEach-Object { "was on the desktop: $($_.FullName)" }
New-Item -ItemType Directory "$d\Recipes", "$d\Old projects with a long name" -Force | Out-Null
Set-Content "$d\notes.txt" "keep me"; Set-Content "$d\budget 2027.csv" "a,b"
Link "$d\Paint tool.lnk" "$env:windir\regedit.exe"; Link "$d\Text pad.lnk" "$env:windir\System32\charmap.exe"; Link "$d\Browser.lnk" "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe"
Url "Dungeon Crew" "steam://rungameid/500"; Url "Gone Game" "steam://rungameid/501"; Url "Wallpaper Engine" "steam://rungameid/431960"

$steam = "C:\FakeSteam"; $exes = "charmap.exe", "mspaint.exe", "calc.exe", "write.exe", "magnify.exe", "osk.exe" | ForEach-Object { "$env:windir\System32\$_" } | Where-Object { Test-Path $_ }
New-Item -ItemType Directory "$steam\steamapps\common" -Force | Out-Null; New-Item -Path HKCU:\Software\Valve\Steam -Force | Out-Null; Set-ItemProperty HKCU:\Software\Valve\Steam SteamPath "c:/fakesteam"
Set-Content "$steam\steamapps\libraryfolders.vdf" "`"libraryfolders`"`n{`n`"0`"`n{`n`"path`" `"C:\\FakeSteam`"`n}`n`"1`"`n{`n`"path`" `"C:\\FakeSteam2`"`n`"apps`"`n{`n`"520`" `"12345`"`n}`n}`n}" -Encoding ascii
$i = 0; foreach ($g in @(500, "Dungeon Crew"), @(510, "Star Harbor"), @(520, "Pixel Farm"), @(530, "Neon Drift: Deluxe Edition"), @(540, "Castle & Crown"), @(431960, "Wallpaper Engine"), @(228980, "Steamworks Common Redistributables")) {
  $steam = if ($g[0] -eq 520) { "C:\FakeSteam2" } else { "C:\FakeSteam" }; $dir = $g[1] -replace '[:&]', ''; New-Item -ItemType Directory "$steam\steamapps\common\$dir" -Force | Out-Null; Copy-Item $exes[$i++ % $exes.Count] "$steam\steamapps\common\$dir\$($dir -replace ' ', '').exe"
  Set-Content "$steam\steamapps\appmanifest_$($g[0]).acf" "`"AppState`"`n{`n`"appid`" `"$($g[0])`"`n`"name`" `"$($g[1])`"`n`"installdir`" `"$dir`"`n`"SizeOnDisk`" `"$($g[0])0000000`"`n}" -Encoding ascii }
# When they were last played: Steam's own notes for an account, and Windows' list of games it has seen running.
$now = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds(); New-Item -ItemType Directory "C:\FakeSteam\userdata\1234\config" -Force | Out-Null
Set-Content "C:\FakeSteam\userdata\1234\config\localconfig.vdf" "`"UserLocalConfigStore`"`n{`n`"Software`"`n{`n`"Valve`"`n{`n`"Steam`"`n{`n`"apps`"`n{`n`"500`"`n{`n`"LastPlayed`" `"$($now - 86400)`"`n}`n`"510`"`n{`n`"LastPlayed`" `"$($now - 172800)`"`n}`n`"520`"`n{`n`"LastPlayed`" `"$($now - 864000)`"`n}`n}`n}`n}`n}`n}" -Encoding ascii
$seen = "HKCU:\System\GameConfigStore\Children\{11111111-2222-3333-4444-555555555555}"; New-Item $seen -Force | Out-Null; Set-ItemProperty $seen MatchedExeFullPath "C:\FakeGOG\Old Kingdom\kingdom.exe"; New-ItemProperty $seen LastAccessed -PropertyType QWord -Value ([DateTime]::UtcNow.AddDays(-3).ToFileTimeUtc()) -Force | Out-Null
$epic = "$env:ProgramData\Epic\EpicGamesLauncher\Data\Manifests"; New-Item -ItemType Directory $epic, "C:\FakeEpic\MoonRacer" -Force | Out-Null; Copy-Item $exes[1] "C:\FakeEpic\MoonRacer\MoonRacer.exe"
@{ FormatVersion = 0; DisplayName = "Moon Racer"; InstallLocation = "C:\FakeEpic\MoonRacer"; LaunchExecutable = "MoonRacer.exe"; AppName = "Moonfish"; CatalogNamespace = "abc123"; CatalogItemId = "def456"; AppCategories = @("public", "games", "applications") } | ConvertTo-Json | Set-Content "$epic\ABC.item" -Encoding utf8
$gog = "HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games\777"; New-Item $gog -Force | Out-Null; New-Item -ItemType Directory "C:\FakeGOG\Old Kingdom" -Force | Out-Null; Copy-Item $exes[2] "C:\FakeGOG\Old Kingdom\kingdom.exe"
Set-ItemProperty $gog gameName "Old Kingdom"; Set-ItemProperty $gog path "C:\FakeGOG\Old Kingdom"; Set-ItemProperty $gog exe "C:\FakeGOG\Old Kingdom\kingdom.exe"
$un = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\RiftGuard"; New-Item $un -Force | Out-Null; New-Item -ItemType Directory "C:\FakeOther\Rift Guard" -Force | Out-Null; Copy-Item $exes[0] "C:\FakeOther\Rift Guard\RiftGuard.exe"
# The other shops, the way they write themselves down.
function Listed($key, $name, $who, $dir, $exe) { New-Item $key -Force | Out-Null; Set-ItemProperty $key DisplayName $name; Set-ItemProperty $key Publisher $who; Set-ItemProperty $key InstallLocation $dir; $real = $dir -replace '/', '\'; New-Item -ItemType Directory $real -Force | Out-Null; if ($exe) { Copy-Item $exes[1] "$real\$exe" } }
$u32 = "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall"; $me = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall"
Listed "$u32\Uplay Install 99" "Far Shore" "Ubisoft" "C:/FakeUbi/games/Far Shore/" "FarShore.exe"; Listed "$u32\Uplay" "Ubisoft Connect" "Ubisoft" "C:/FakeUbi/" "UbisoftConnect.exe"
Listed "$me\Riot Game quest.live" "QUEST" "Riot Games, Inc" "C:/FakeRiot/QUEST/live" "QUEST-Win64-Shipping.exe"
Listed "$u32\{EA-1}" "Goal 27" "Electronic Arts" "C:\FakeEA\Goal 27\" "Goal27.exe"; Listed "$u32\EA app" "EA app" "Electronic Arts" "C:\FakeEA2\EA Desktop" "EADesktop.exe"
Listed "$u32\{RS-1}" "Red Prairie" "Rockstar Games" "C:\FakeRS\Red Prairie" "Prairie.exe"; Listed "$u32\Rockstar Games Launcher" "Rockstar Games Launcher" "Rockstar Games" "C:\FakeRS2\Launcher" "Launcher.exe"
$x = "C:\XboxGames\Test Quest\Content"; New-Item -ItemType Directory $x -Force | Out-Null; Copy-Item $exes[2] "$x\TestQuest.exe"; Copy-Item $exes[2] "$x\gamelaunchhelper.exe"
Set-Content "$x\MicrosoftGame.config" "<?xml version=`"1.0`" encoding=`"utf-8`"?>`n<Game configVersion=`"1`">`n  <Identity Name=`"Studio.TestQuest`"`n    Publisher=`"CN=1234`" Version=`"1.0.0.0`" />`n  <StoreId>9NZTKMP36L8J</StoreId>`n  <ShellVisuals DefaultDisplayName=`"Test Quest`" Square480x480Logo=`"Large.png`" />`n  <ExecutableList>`n    <Executable Name=`"TestQuest.exe`" Id=`"Game`" />`n  </ExecutableList>`n</Game>"
New-Item "HKCU:\Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages\Studio.TestQuest_1.0.0.0_x64__abcdefgh12345" -Force | Out-Null
if ($a2 = Get-AppxPackage | Where-Object { $_.Name -like "Microsoft.*Calculator" -or $_.Name -eq "Microsoft.WindowsTerminal" } | Select-Object -First 1) { Link "$d\Store thing.lnk" "shell:AppsFolder\$($a2.PackageFamilyName)!App" }
Url "Test Quest" "msgamelaunch://shortcutLaunch/?ProductId=9NZTKMP36L8J"   # its own shortcut, so it must not show twice
Add-Type -AssemblyName System.Drawing; $b = New-Object Drawing.Bitmap 480, 480; $g = [Drawing.Graphics]::FromImage($b); $g.Clear([Drawing.Color]::DarkOrange); $g.Dispose()
$x = "C:\XboxGames\Quiet Quest\Content"; New-Item -ItemType Directory $x -Force | Out-Null; $b.Save("$x\Large.png", [Drawing.Imaging.ImageFormat]::Png)
Set-Content "$x\MicrosoftGame.config" "<Game configVersion=`"1`">`n  <Identity Name=`"Studio.QuietQuest`" Publisher=`"CN=1234`" Version=`"1.0.0.0`" />`n  <ShellVisuals DefaultDisplayName=`"Quiet Quest`" Square480x480Logo=`"Large.png`" />`n</Game>"
New-Item "HKCU:\Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages\Studio.QuietQuest_1.0.0.0_x64__abcdefgh12345" -Force | Out-Null
$x = "C:\XboxGames\Left Quest\Content"; New-Item -ItemType Directory $x -Force | Out-Null; Set-Content "$x\MicrosoftGame.config" "<Game>`n<Identity Name=`"Studio.LeftQuest`" />`n<ShellVisuals DefaultDisplayName=`"Left Quest`" />`n</Game>"   # uninstalled, only the folder is left
New-Item "HKCU:\Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages\Studio.LeftQuest_1.0.0.0_x64__zzzzzzzz12345" -Force | Out-Null
# One that only has the small picture of a real app, to see that it's drawn as large as the others.
$app = Get-AppxPackage | Where-Object { $_.Name -in "Microsoft.WindowsTerminal", "Microsoft.WindowsCalculator", "Microsoft.Paint", "Microsoft.WindowsNotepad" } | Select-Object -First 1
if ($app) { $id = ([xml](Get-Content "$($app.InstallLocation)\AppxManifest.xml")).Package.Applications.Application | Select-Object -First 1 -ExpandProperty Id; "small picture from: $($app.Name)!$id"
  $x = "C:\XboxGames\Small Quest\Content"; New-Item -ItemType Directory $x -Force | Out-Null; Set-Content "$x\MicrosoftGame.config" "<Game>`n<Identity Name=`"$($app.Name)`" />`n<ShellVisuals DefaultDisplayName=`"Small Quest`" />`n<Executable Name=`"SmallQuest.exe`" Id=`"$id`" />`n</Game>" }
Set-ItemProperty $un DisplayName "Rift Guard"; Set-ItemProperty $un Publisher "Blizzard Entertainment"; Set-ItemProperty $un InstallLocation "C:\FakeOther\Rift Guard"

# A larger screen than the machine starts with, and a wallpaper to see through to.
Add-Type -ReferencedAssemblies System.Drawing @"
using System; using System.Drawing; using System.Drawing.Drawing2D; using System.Runtime.InteropServices;
public class Pc {
  [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)] public struct DM { [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string n; public short a, b, size, d; public int f, x, y, o, fo; public short c1, c2, c3, c4, c5; [MarshalAs(UnmanagedType.ByValTStr, SizeConst=32)] public string fn; public short lp; public int bpp, w, h, df, fr, i1, i2, i3, i4, r1, r2, pw, ph; }
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int ChangeDisplaySettingsW(ref DM d, int f);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool SystemParametersInfoW(int a, int b, string c, int d);
  public static int Size(int w, int h) { DM d = new DM(); d.size = (short)Marshal.SizeOf(typeof(DM)); d.w = w; d.h = h; d.f = 0x180000; return ChangeDisplaySettingsW(ref d, 0); }
  public static void Paper(string p) { using (var b = new Bitmap(1920, 1080)) { using (var g = Graphics.FromImage(b)) { g.SmoothingMode = SmoothingMode.AntiAlias; g.FillRectangle(new LinearGradientBrush(new Rectangle(0, 0, 1920, 1080), Color.FromArgb(20, 32, 74), Color.FromArgb(214, 110, 88), 60f), 0, 0, 1920, 1080); var r = new Random(4); for (int i = 0; i < 26; i++) { int s = r.Next(80, 420); g.FillEllipse(new SolidBrush(Color.FromArgb(26, 255, r.Next(140, 230), r.Next(140, 230))), r.Next(-100, 1900), r.Next(-100, 1000), s, s); } } b.Save(p); } SystemParametersInfoW(20, 0, p, 3); }
}
"@
"screen size: $([Pc]::Size(1920, 1080))"; [Pc]::Paper("C:\paper.bmp")
