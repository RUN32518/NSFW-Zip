# Run after build-desktop.ps1. Use the installed original or the phase 1 baseline.
[CmdletBinding()]
param([string]$Original = "$env:ProgramFiles\7-Zip", [string]$VisualStudioPath)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$app = "$root\dist\NSFW-Zip-x64"
$work = (Get-ChildItem "$root\build\desktop-*" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
if (!$work -or !(Test-Path "$work\SHA256.csv")) { throw 'Build the current desktop sources first.' }
foreach ($row in Import-Csv "$work\SHA256.csv") {
    if ((Get-FileHash -LiteralPath "$app\$($row.File)").Hash -ne $row.Hash) {throw "Mismatched file: $($row.File)"}
}
if (!(Test-Path "$Original\7zFM.exe")) { $Original = "$root\dist\7zip-26.06-x64" }
$Original = (Resolve-Path -LiteralPath $Original).Path
Write-Host "Original $Original $( (Get-Item "$Original\7zFM.exe").VersionInfo.ProductVersion )"
if (!$VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
$test = "$work\test-" + (Get-Date -Format 'HHmmss-fff')
New-Item -ItemType Directory -Path $test | Out-Null
Write-Host "Test directory $test"
Push-Location "$work\CPP\7zip\UI\FileManager\x64"
try {
    $cl = 'call "' + $vars + '" && cl /nologo /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /MT /EHsc /Gy /I"'+$root+'" '
    & $env:ComSpec /d /c ($cl + '"'+$root+'\tests\desktop-registry.cpp" RegistryAssociations.obj RegistryContextMenu.obj RegistryUtils.obj MyString.obj MyVector.obj IntToString.obj StringConvert.obj StringToInt.obj Registry.obj StdAfx.obj /link /OPT:REF oleaut32.lib advapi32.lib user32.lib')
    if ($LASTEXITCODE) {throw 'Registry probe compile failed'}
    & .\desktop-registry.exe "$app\NSFW-ZipShell.dll"
    if ($LASTEXITCODE) {throw 'Registry probe failed'}
    & $env:ComSpec /d /c ($cl + '"'+$root+'\tests\desktop-windows.cpp" /link shell32.lib ole32.lib uuid.lib user32.lib')
    if ($LASTEXITCODE) {throw 'Window probe compile failed'}
    Copy-Item .\desktop-windows.exe $test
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
    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Software\NSFW-Zip')
    $old = $key.GetValue('Lang')
    # Keep generated paths and window positions out of the user's next session.
    $fm = $key.CreateSubKey('FM')
    $saved = @{}
    $fields = 'PanelPath0','PanelPath1','FolderHistory','FolderShortcuts','Position','Panels','ListMode','FlatViewArc0','FlatViewArc1'
    foreach ($field in $fields) {
        if ($fm.GetValueNames() -contains $field) {
            $saved[$field] = @{data=$fm.GetValue($field); kind=$fm.GetValueKind($field)}
        }
    }
    try {
        foreach ($lang in 'zh-cn','-') {
            $key.SetValue('Lang',$lang)
            & .\desktop-windows.exe $Original $app $archive $lang
            if ($LASTEXITCODE) {throw "Window probe failed for $lang"}
        }
    } finally {
        if ($null -eq $old) { $key.DeleteValue('Lang',$false) } else { $key.SetValue('Lang',$old) }
        foreach ($field in $fields) {
            if ($saved.ContainsKey($field)) { $fm.SetValue($field, $saved[$field].data, $saved[$field].kind) }
            else { $fm.DeleteValue($field,$false) }
        }
        $fm.Close()
        $key.Close()
    }
} finally { Pop-Location }
