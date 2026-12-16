# Build unmodified upstream sources using the Windows makefiles in DOC/readme.txt.
[CmdletBinding()]
param([string]$VisualStudioPath, [switch]$WithResources)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$revision = 'd3296e39e1f1f92c7b41c0c3848e65640428d42d'
$version = '26.06'
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$work = Join-Path $root "build\baseline-$stamp"
$out = Join-Path $root "dist\7zip-$version-x64"
if (-not $VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$VisualStudioPath) { throw 'Install VS 2022 C++ Build Tools or specify -VisualStudioPath.' }
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
if (!(Test-Path -LiteralPath $vars)) { throw "Missing: $vars" }
$tag = git -C $root rev-parse --verify "$version^{commit}"
if ($LASTEXITCODE -ne 0 -or $tag -ne $revision) { throw "Unexpected Git tag $version" }
New-Item -ItemType Directory -Path $work | Out-Null
Write-Host "Building $revision in $work"
Push-Location $work
try {
    git -C $root archive --format=tar "--output=$work\upstream.tar" $revision
    if ($LASTEXITCODE) { throw 'git archive failed' }
    tar.exe -xf upstream.tar
    if ($LASTEXITCODE) { throw 'tar extraction failed' }
    $makeDir = Join-Path $work 'CPP\7zip'
    Push-Location $makeDir
    try {
        $cmd = 'call "' + $vars + '" && where cl && where rc && where ml64 && nmake /NOLOGO PLATFORM=x64'
        & $env:ComSpec /d /c $cmd *> "$work\build.log"
        if ($LASTEXITCODE) {
            Get-Content "$work\build.log" -Tail 30
            throw "NMAKE failed. See $work\build.log"
        }
    } finally { Pop-Location }
    $files = @('Bundles\Format7zF\x64\7z.dll', 'UI\Console\x64\7z.exe',
        'UI\GUI\x64\7zG.exe', 'UI\FileManager\x64\7zFM.exe', 'UI\Explorer\x64\7-zip.dll')
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    foreach ($file in $files) {
        Copy-Item -LiteralPath (Join-Path $makeDir $file) -Destination $out -Force
    }
    Copy-Item -LiteralPath 'DOC\License.txt','DOC\copying.txt','DOC\unRarLicense.txt' -Destination $out -Force
    if ($WithResources) {
        # Git sources do not ship the translated strings or compiled help.
        # Extract data only. Never run the installer or copy its binaries.
        $asset = Join-Path $root 'build\7z2606-x64.exe'
        if (!(Test-Path -LiteralPath $asset)) {
            Invoke-WebRequest 'https://github.com/ip7z/7zip/releases/download/26.06/7z2606-x64.exe' -UseBasicParsing -OutFile $asset
        }
        if ((Get-FileHash -LiteralPath $asset).Hash -ne '9b697f65ecc2d9b0152f5ee96d72dde522a7827690349d9307935dacf40f42ec') {
            throw 'Unexpected SHA-256 for the official x64 release'
        }
        & "$out\7z.exe" x -y "-o$out" $asset 'Lang\zh-cn.txt' 'Lang\en.ttt' '7-zip.chm'
        if ($LASTEXITCODE) { throw 'Resource extraction failed' }
    }
    Get-ChildItem -LiteralPath $out -File -Recurse | Sort-Object FullName | Get-FileHash -Algorithm SHA256 |
        Select-Object Hash, @{n='File';e={$_.Path.Substring($out.Length+1)}} |
        Export-Csv -Encoding UTF8 -Path "$work\SHA256.csv"
    Write-Host "Binaries: $out"
    Write-Host "Build log and hashes: $work"
} finally { Pop-Location }
