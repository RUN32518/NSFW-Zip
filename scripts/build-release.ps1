# Windows 10 x64. Uses clean application snapshots, never the user's run directory.
[CmdletBinding()]
param([switch]$Lab, [switch]$ReuseBuild, [ValidatePattern('^[a-f0-9]{32}$')][string]$LabId, [switch]$BinaryOnly, [string]$PreviousSetup)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$versionHeader=Get-Content "$root\C\NsfwZip.h" -Raw
$ver=[regex]::Match($versionHeader,'NSFWZIP_VERSION "([0-9.]+)"').Groups[1].Value
$clsid=[regex]::Match($versionHeader,'#else\s+#define NSFWZIP_HANDLER NSFWZIP_NAME\s+#define NSFWZIP_CLSID "([^"]+)"').Groups[1].Value
if (!$ver -or !$clsid) { throw 'Missing product identity' }
$base="NSFW-Zip-v$ver"
if (!$Lab) {
    $output = "$root\dist\$base-local"
    if (!$BinaryOnly) {
        $releaseRoot = git -C $root config --local --default "$root\dist" --get nsfwzip.releaseRoot
        if ($LASTEXITCODE -or ![IO.Path]::IsPathFullyQualified($releaseRoot)) { throw 'Invalid nsfwzip.releaseRoot' }
        $output = Join-Path $releaseRoot $base
        # Preserve earlier releases whose checksum file also covers a separate source archive.
        if (Test-Path -LiteralPath "$output\$base-Source.zip") {
            throw "Existing release includes a source archive. Leaving $output unchanged."
        }
    }
}
$token=if ($Lab -and $LabId) { $LabId } else { [guid]::NewGuid().ToString('N') }
$work="$root\build\release-$token"
New-Item -ItemType Directory -Path $work | Out-Null
Write-Host "Release workspace $work"
if (!$ReuseBuild) {
    & "$root\scripts\build-desktop.ps1"
    & "$root\scripts\build-desktop.ps1" -Portable
}
$archive="$root\build\nsis-3.13.zip"
if (!(Test-Path -LiteralPath $archive)) {
    Invoke-WebRequest 'https://downloads.sourceforge.net/project/nsis/NSIS%203/3.13/nsis-3.13.zip' -UseBasicParsing -OutFile $archive
}
if ((Get-FileHash -LiteralPath $archive).Hash -ne 'BA63DFFC4410EE89193E1CB5A41989991BD77C61068DA17E3156D136B7B0B3D8') { throw 'NSIS archive mismatch' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($archive,$work)
$nsis="$work\nsis-3.13"
$utf8=[Text.UTF8Encoding]::new($true)
$files=@('NSFW-Zip.exe','NSFW-ZipG.exe','NSFW-ZipShell.dll','7z.dll','7z.exe','7-zip.chm','Lang\zh-cn.txt','Lang\en.ttt','License.txt','copying.txt','unRarLicense.txt')
foreach ($flavor in 'desktop','portable') {
    $build=(Get-ChildItem "$root\build\$flavor-*" -Directory |
        Where-Object { $_.Name -match "^$flavor-\d{8}-\d{6}-\d{3}$" } |
        Sort-Object Name -Descending | Select-Object -First 1).FullName
    if (!$build) { throw "No $flavor build snapshot" }
    $hashes=Import-Csv "$build\SHA256.csv"
    $dest="$work\$flavor"
    New-Item -ItemType Directory -Path "$dest\Lang" | Out-Null
    foreach ($file in $files) {
        $src="$build\app\$file"
        if ((Get-FileHash -LiteralPath $src).Hash -ne ($hashes | Where-Object File -eq $file).Hash) { throw "Unverified $src" }
        Copy-Item -LiteralPath $src -Destination "$dest\$file"
    }
    if ((Get-Item "$dest\NSFW-Zip.exe").VersionInfo.ProductVersion -ne $ver) { throw "Rebuild $flavor" }
    Copy-Item -LiteralPath "$root\docs\Guide.txt" -Destination "$dest\Guide.txt"
    $notice=(Get-Content "$root\packaging\NOTICE.txt" -Raw -Encoding UTF8).Replace('@VERSION@',$ver)
    [IO.File]::WriteAllText("$dest\NOTICE.txt",$notice,$utf8)
}
Copy-Item "$nsis\COPYING" "$work\desktop\NSIS-COPYING.txt"
# Same extension/index table read by CArchiveFolderManager in the System page.
$table=Get-Content "$root\CPP\7zip\Bundles\Format7zF\resource.rc" -Raw
$line=[regex]::Match($table,'(?m)^\s*100\s+"([^"]+)"').Groups[1].Value
$exts=[regex]::Matches($line,'([a-zA-Z0-9]+):(\d+)')
if ($exts.Count -lt 3 -or $exts.Count -gt 42) { throw 'Review the association page layout' }
$lines=@('!macro Formats callback')
for ($i=0; $i -lt $exts.Count; $i++) {
    $match=$exts[$i]
    $lines+='!insertmacro ${{callback}} {0} {1} {2} {3}' -f $match.Groups[1].Value,$match.Groups[2].Value,(49*($i%6)),[int](21+13*[Math]::Floor($i/6))
}
$lines+='!macroend'
[IO.File]::WriteAllLines("$work\formats.nsh",[string[]]$lines,$utf8)
$delete=foreach ($file in ($files+@('NOTICE.txt','NSIS-COPYING.txt','Guide.txt'))) {
    'IfFileExists "$INSTDIR\'+$file+'" 0 +2'
    'Delete "$INSTDIR\'+$file+'"'
}
[IO.File]::WriteAllLines("$work\remove.nsh",[string[]]$delete,$utf8)
$artifacts="$work\out"
New-Item -ItemType Directory -Path $artifacts | Out-Null
$setup="$artifacts\$base-x64.exe"
$opts=@('/V2','/INPUTCHARSET','UTF8',"/DROOT=$root","/DWORK=$work","/DVER=$ver","/DCLASSID=$clsid","/DOUTPUT=$setup","/DPAYLOAD=$work\desktop")
if ($Lab) { $opts+="/DLAB=$token" }
# Check the preprocessed code, including MUI macros, before creating any package.
$expanded = & "$nsis\Bin\makensis.exe" @opts /PPO "$root\packaging\NSFW-Zip.nsi"
if ($LASTEXITCODE) { throw 'Could not inspect the installer script' }
function Assert-LabSetup([string[]]$Lines) {
    if (!($Lines -match "NSFWZip-Test-$token") -or
        ($Lines -match '^\s*(Reboot|ExecShell)\b') -or
        ($Lines -match '^\s*(WriteReg\S+|DeleteReg\S+)\s+(HKLM|HKCR)\b') -or
        (($Lines -match '^\s*(WriteReg\S+|DeleteReg\S+)\s+HKCU\b') -notmatch "NSFWZip-Test-$token")) {
        throw 'Lab setup has an unisolated registry, restart or launch action'
    }
}
if ($Lab) { Assert-LabSetup $expanded }
$expectedReboots = if ($Lab) { 0 } else { 1 }
if (@($expanded -match '^\s*Reboot\s*(?:;.*)?$').Count -ne $expectedReboots) {
    throw 'Unexpected reboot command in setup'
}
& "$nsis\Bin\makensis.exe" @opts "$root\packaging\NSFW-Zip.nsi"
if ($LASTEXITCODE -or !(Test-Path -LiteralPath $setup)) { throw 'Installer build failed' }
# Inspect the actual installer before publishing. A lab-only dry run cannot
# catch an Explorer restart helper included only in the shipping package.
$listing = & "$work\desktop\7z.exe" l -slt $setup
if ($LASTEXITCODE -or !($listing -match '^Path = NSFW-Zip\.exe$') -or
    ($listing -match '^Path = .*RestartExplorer\.exe$')) {
    throw 'Cannot verify setup contents or Explorer restart helper detected'
}
$portable="$artifacts\$base-x64-Portable.zip"
[IO.Compression.ZipFile]::CreateFromDirectory("$work\portable",$portable)
Write-Host "Formats $($exts.Count)"
if ($PreviousSetup) {
    # Only unpack a pinned release. Never run the release EXE.
    if (!$Lab) { throw 'PreviousSetup is restricted to the upgrade lab' }
    switch ($ver) {
        '1.3.0' {
            $priorVersion='1.2.0'
            $priorHash='066F18A18A76D57198D25C4E303240C98D2B68CBCF03C9AA13C8FD2728D84175'
        }
        '1.4.1' {
            $priorVersion='1.4.0'
            $priorHash='1FB94F9F93B7B9E8C1E5D0447D2851723C52F85DDDB394941F6D4B7B60BB3724'
        }
        default { throw "No verified upgrade fixture for $ver" }
    }
    if ((Get-FileHash -LiteralPath $PreviousSetup).Hash -ne $priorHash) {
        throw "Expected the original $priorVersion setup for the $ver upgrade lab"
    }
    $old="$work\previous"
    & "$work\desktop\7z.exe" x -y "-o$old" $PreviousSetup '-x!$PLUGINSDIR' '-x!Uninstall.exe' | Out-Null
    if ($LASTEXITCODE) { throw 'Could not unpack previous setup' }
    # NSIS stores the replacement DLL under a temporary variable name.
    $dll=@(Get-ChildItem -LiteralPath $old -File | Where-Object Name -Match '^\$_\d+_$')
    if ($dll.Count -ne 1) { throw 'Unexpected prior shell payload' }
    Rename-Item -LiteralPath $dll[0].FullName -NewName 'NSFW-ZipShell.dll'
    foreach ($name in 'NSFW-Zip.exe','NSFW-ZipG.exe','NSFW-ZipShell.dll') {
        if ((Get-Item -LiteralPath "$old\$name").VersionInfo.ProductVersion -ne $priorVersion) { throw "Unexpected previous $name" }
    }
    $oldOpts=@($opts | Where-Object { $_ -notmatch '^/D(VER|OUTPUT|PAYLOAD)=' })
    $oldOpts+=@("/DVER=$priorVersion","/DOUTPUT=$work\previous-setup.exe","/DPAYLOAD=$old")
    $oldScript=& "$nsis\Bin\makensis.exe" @oldOpts /PPO "$root\packaging\NSFW-Zip.nsi"
    if ($LASTEXITCODE -or ($oldScript -match '^\s*Reboot\b') -or !($oldScript -match "NSFWZip-Test-$token")) {
        throw 'Previous wizard is not isolated'
    }
    Assert-LabSetup $oldScript
    & "$nsis\Bin\makensis.exe" @oldOpts "$root\packaging\NSFW-Zip.nsi"
    if ($LASTEXITCODE) { throw 'Previous lab build failed' }
}
if ($Lab) { [IO.File]::WriteAllText("$work\LAB",$token) }
if (!$Lab) {
    if (!$BinaryOnly) {
        $status=git -C $root status --porcelain -- C CPP Asm DOC scripts tests packaging docs README.md .gitattributes .gitignore
        if ($LASTEXITCODE -or $status) { throw 'Commit release sources before publishing the packages' }
    }
    $manifest=Get-Item -LiteralPath $setup,$portable | Sort-Object Name | ForEach-Object {
        (Get-FileHash $_.FullName).Hash.ToLowerInvariant()+'  '+$_.Name
    }
    $checksums="$artifacts\SHA256SUMS.txt"
    [IO.File]::WriteAllLines($checksums,[string[]]$manifest,[Text.Encoding]::ASCII)
    New-Item -ItemType Directory -Force -Path $output | Out-Null
    Copy-Item -LiteralPath $setup,$portable,$checksums -Destination $output -Force
    Write-Host "Local artifacts $output"
}
