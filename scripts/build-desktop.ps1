# Build the current NSFW-Zip Windows desktop sources (not the pinned baseline).
[CmdletBinding()]
param([string]$VisualStudioPath, [switch]$Portable)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$flavor = if ($Portable) { 'portable' } else { 'desktop' }
$work = Join-Path $root ("build\$flavor-" + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
$out = Join-Path $root 'dist\NSFW-Zip-x64'
if ($Portable) { $out += '-Portable' }
if (!$VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
if (!(Test-Path -LiteralPath $vars)) { throw "Missing: $vars" }

# Always use a clean source snapshot including local edits. No baseline objects.
New-Item -ItemType Directory -Path $work | Out-Null
Write-Host "Build directory: $work"
foreach ($folder in 'C','CPP','Asm') {
    Copy-Item -LiteralPath (Join-Path $root $folder) -Destination $work -Recurse
}
$targets = [ordered]@{
    'UI\FileManager' = 'NSFW-Zip.exe'
    'UI\Explorer' = 'NSFW-ZipShell.dll'
    'UI\GUI' = 'NSFW-ZipG.exe'
    'UI\Console' = '7z.exe'
    'Bundles\Format7zF' = '7z.dll'
    # Compile-check the product identity in both setup stubs, without shipping or running them.
    '..\..\C\Util\7zipInstall' = '7zipInstall.exe'
    '..\..\C\Util\7zipUninstall' = '7zipUninstall.exe'
}
$stage = New-Item -ItemType Directory -Path "$work\app"
foreach ($target in $targets.Keys) {
    $name = $targets[$target]
    Write-Host "Compiling $name"
    Push-Location "$work\CPP\7zip\$target"
    try {
        $define = if ($Portable -and $name.StartsWith('NSFW-Zip')) { 'set "CL=/DNSFWZIP_PORTABLE" && ' } else { '' }
        & $env:ComSpec /d /c ('call "' + $vars + '" && ' + $define + 'nmake /NOLOGO PLATFORM=x64') *> "$work\$name.log"
        if ($LASTEXITCODE) {
            Get-Content "$work\$name.log" -Tail 20
            throw "Compile failed: $target"
        }
        if (!$target.StartsWith('..')) {
            Copy-Item -LiteralPath "x64\$name" -Destination $stage
        }
    } finally { Pop-Location }
}
foreach ($license in 'License.txt','copying.txt','unRarLicense.txt') {
    Copy-Item -LiteralPath "$root\DOC\$license" -Destination $stage
}
# Distribute just the English and Simplified Chinese UI. Keep language ID 0
# consistent with LangOpen(). Leave the official help and attribution intact.
$asset = Join-Path $root 'build\7z2606-x64.exe'
if (!(Test-Path -LiteralPath $asset)) {
    Invoke-WebRequest 'https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe' -UseBasicParsing -OutFile $asset
}
if ((Get-FileHash -LiteralPath $asset).Hash -ne '9b697f65ecc2d9b0152f5ee96d72dde522a7827690349d9307935dacf40f42ec') {
    throw 'Unexpected SHA-256 for the official x64 resources'
}
& "$stage\7z.exe" x -y "-o$stage" $asset 'Lang\zh-cn.txt' 'Lang\en.ttt' '7-zip.chm'
if ($LASTEXITCODE) { throw 'Resource extraction failed' }
foreach ($file in 'zh-cn.txt','en.ttt') {
    $path = Join-Path $stage "Lang\$file"
    $lang = [IO.File]::ReadAllText($path).Replace('7-Zip','NSFW-Zip')
    [IO.File]::WriteAllText($path,$lang,[Text.UTF8Encoding]::new($false))
}
New-Item -ItemType Directory -Path $out -Force | Out-Null
Copy-Item -Path "$stage\*" -Destination $out -Recurse -Force
Get-ChildItem -LiteralPath $out -File -Recurse | Sort-Object FullName | Get-FileHash |
    Select-Object Hash, @{n='File';e={$_.Path.Substring($out.Length+1)}} |
    Export-Csv -Encoding UTF8 -Path "$work\SHA256.csv"
Write-Host "Application: $out\NSFW-Zip.exe"
