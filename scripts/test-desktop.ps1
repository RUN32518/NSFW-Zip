# UI tests use disposable binaries, including the upstream comparison.
[CmdletBinding()]
param([string]$VisualStudioPath)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\test-support.ps1"
$testGuard=Enter-TestIsolation
try {
$root = Split-Path -Parent $PSScriptRoot
$test = "$root\build\window-test-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $test | Out-Null
$app="$test\app"
$Original="$test\upstream"
New-TestCopy portable $app
New-TestCopy upstream $Original
if (!$VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
Invoke-RegistryProbe $vars desktop
Assert-TestHostUnchanged $testGuard.Stamp
Push-Location $test
try {
    $cl = 'call "' + $vars + '" && cl /nologo /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNSFWZIP_PORTABLE /MT /EHsc /Gy /I"'+$root+'" '
    & $env:ComSpec /d /c ($cl + '"'+$root+'\tests\desktop-windows.cpp" /link shell32.lib ole32.lib uuid.lib user32.lib')
    if ($LASTEXITCODE) {throw 'Window probe compile failed'}
} finally { Pop-Location }

Push-Location $test
try {
    $archive = "$test\sample.zip"
    [IO.File]::WriteAllText("$test\sample.txt", 'NSFW-Zip round trip')
    & "$app\7z.exe" a -bd $archive sample.txt | Out-Null
    if ($LASTEXITCODE) {throw 'Archive creation failed'}
    # Only the copied console executable is present. An installed 7-Zip must not rescue it.
    Copy-Item "$app\7z.exe" "$test\7z.exe"
    & .\7z.exe t sample.zip *> "$test\missing-engine.log"
    if (!$LASTEXITCODE -or !(Select-String -Path "$test\missing-engine.log" -SimpleMatch '7z.dll')) {
        throw 'Missing engine was not reported'
    }
    Write-Host 'PASS missing engine reported without using the installed 7-Zip'
    $gui = Start-Process "$app\NSFW-ZipG.exe" -WindowStyle Hidden -PassThru -ArgumentList "x -y -oresult sample.zip" -WorkingDirectory $test
    if (!$gui.WaitForExit(15000)) { $gui.Kill(); throw 'GUI extraction timeout' }
    if ($gui.ExitCode -or (Get-FileHash sample.txt).Hash -ne (Get-FileHash result\sample.txt).Hash) {throw 'Extraction failed'}
    Write-Host 'PASS ZIP from bundled CLI, GUI extraction and SHA-256 comparison'
    foreach ($lang in 'zh-cn','-') {
        python -B -X utf8 "$root\tests\isolation.py" language $app $lang
        if ($LASTEXITCODE) {throw 'Cannot set private test language'}
        & .\desktop-windows.exe $Original $app $archive $lang
        if ($LASTEXITCODE) {throw "Window probe failed for $lang"}
    }
} finally { Pop-Location }
} finally {Exit-TestIsolation $testGuard}
