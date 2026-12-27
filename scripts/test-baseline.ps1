# Smoke test only the local 26.06 x64 build. No shell extension registration.
[CmdletBinding()]
param([string]$VisualStudioPath)

$ErrorActionPreference = 'Stop'

. "$PSScriptRoot\test-support.ps1"
$testGuard=Enter-TestIsolation
try {
$root = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $root 'dist\7zip-26.06-x64'
$exe = Join-Path $bin '7z.exe'
$work = Join-Path $root ("build\smoke-" + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $work | Out-Null
if (!$VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'

function Invoke-BaselineCli {
    & $exe @args >> "$work\commands.log"
    if ($LASTEXITCODE -ne 0) { throw "CLI failed ($LASTEXITCODE). See $work\commands.log" }
}

function Get-TreeManifest([string]$Folder) {
    $base = (Resolve-Path -LiteralPath $Folder).Path
    Get-ChildItem -LiteralPath $base -Force -Recurse | ForEach-Object {
        $name = $_.FullName.Substring($base.Length+1)
        if ($_.PSIsContainer) { "DIR $name" }
        else { "$( (Get-FileHash -LiteralPath $_.FullName).Hash ) $name" }
    } | Sort-Object
}

function Assert-Output([string]$Folder) {
    $actual = Get-TreeManifest $Folder
    if (Compare-Object $expected $actual -CaseSensitive) { throw "Path or SHA-256 mismatch: $Folder" }
    Write-Output "PASS $Folder : $($actual.Count) entries, paths and SHA-256 match"
}

Push-Location $work
try {
    Write-Output "Test artifacts: $work"
    foreach ($file in '7z.dll','7z.exe','7zFM.exe','7zG.exe','7-zip.dll') {
        $path = Join-Path $bin $file
        $bytes = [IO.File]::ReadAllBytes($path)
        $pe = [BitConverter]::ToInt32($bytes, 60)
        if ([BitConverter]::ToUInt16($bytes, $pe+4) -ne 0x8664 -or
            (Get-Item -LiteralPath $path).VersionInfo.FileVersion -ne '26.06') {
            throw "Unexpected version or architecture: $file"
        }
    }
    $info = & $exe i
    if ($LASTEXITCODE -or !($info -like "*$bin\7z.dll*")) { throw 'Wrong engine path' }
    Write-Output 'PASS 5 x64 binaries, 26.06; CLI loaded local 7z.dll'

    # Three files, including an empty one; one empty directory and mixed CJK paths.
    $source = New-Item -ItemType Directory -Name 'sample'
    $sub = New-Item -ItemType Directory -Path (Join-Path $source.FullName "folder $([char]0x4f5c)$([char]0x54c1)")
    New-Item -ItemType Directory -Path 'sample\empty' | Out-Null
    [IO.File]::WriteAllBytes("$source\zero.bin", [byte[]]@())
    [IO.File]::WriteAllText("$sub\$([char]0x3042)$([char]0x3044).txt", "baseline test $([char]0x4e2d)")
    [IO.File]::WriteAllBytes("$source\data.bin", [byte[]](0..255))
    $expected = @(Get-TreeManifest 'sample')
    if ($expected.Count -ne 5) { throw 'Missing fixtures' }
    foreach ($ext in 'zip', '7z') {
        Invoke-BaselineCli a "plain.$ext" sample
        Invoke-BaselineCli t "plain.$ext"
        Invoke-BaselineCli x "plain.$ext" "-oout-$ext" -y
        Assert-Output "out-$ext\sample"
    }
    New-TestCopy upstream "$work\isolated"
    $bin="$work\isolated"
    $gui = Start-Process -FilePath "$bin\7zG.exe" -ArgumentList 'x plain.zip -ogui -y' -WorkingDirectory $work -WindowStyle Hidden -PassThru
    if (!$gui.WaitForExit(30000)) { $gui.Kill(); throw '7zG timed out' }
    if ($gui.ExitCode -ne 0) { throw "7zG failed: $($gui.ExitCode)" }
    Assert-Output 'gui\sample'

    Copy-Item -LiteralPath "$root\tests\baseline-windows.cpp","$root\tests\fixture-path.h" -Destination $work
    & $env:ComSpec /d /c ('call "' + $vars + '" && cl /nologo /EHsc /W3 baseline-windows.cpp /link ole32.lib shell32.lib user32.lib uuid.lib')
    if ($LASTEXITCODE) { throw 'Windows smoke probe build failed' }
    & "$work\baseline-windows.exe" $bin "$work\plain.zip"
    if ($LASTEXITCODE) { throw 'Windows smoke probe failed' }
    Write-Output 'PASS baseline smoke tests'
} finally { Pop-Location }
} finally {
    Exit-TestIsolation $testGuard
}
