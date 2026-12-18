# Exercise the original DLL interface with a uniquely named test codec and format.
# Only copies under build/ receive test plugins. No downloaded binaries are loaded.
[CmdletBinding()]
param([string]$SourceArchive)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
if (!$SourceArchive) { $SourceArchive="$root\build\7z2606-src.7z" }
if ((Get-FileHash $SourceArchive).Hash -ne 'e0364d39e8208557d939472c9a12d02ed1c12f45ca402e3b408bcaa63b36dd93') {
    throw 'Use the pinned 7-Zip 26.06 upstream source archive.'
}
$work="$root\build\plugins-$([guid]::NewGuid().ToString('N'))"
Write-Host "Plugin lab $work"
& "$root\dist\NSFW-Zip-x64\7z.exe" x $SourceArchive "-o$work" -y | Out-Null
if ($LASTEXITCODE) {throw "Cannot stage source"}
$vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs=& $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vars="$vs\VC\Auxiliary\Build\vcvars64.bat"
$arc="$work\CPP\7zip\Archive\7z\7zRegister.cpp"
$codec="$work\CPP\7zip\Compress\CopyRegister.cpp"
foreach ($file in $arc,$codec) { (Get-Item -LiteralPath $file).IsReadOnly=$false }
[IO.File]::WriteAllText($arc,[IO.File]::ReadAllText($arc).Replace('"7z", "7z", NULL, 7,','"Lab7z", "lab7z", NULL, 240,'))
[IO.File]::WriteAllText($codec,[IO.File]::ReadAllText($codec).Replace('0, "Copy"','0x04F7D1, "LabCopy"'))
$bundle="$work\CPP\7zip\Bundles\Format7z"
Push-Location $bundle
try {
    & $env:ComSpec /d /c ('call "'+$vars+'" && nmake /NOLOGO PLATFORM=x64') *> "$work\compile.log"
    if ($LASTEXITCODE) {throw "See $work\compile.log"}
} finally {Pop-Location}
foreach ($flavor in "NSFW-Zip-x64","NSFW-Zip-x64-Portable") {
    $homeDir="$work\$flavor"
    New-Item -ItemType Directory -Path $homeDir | Out-Null
    foreach ($file in "NSFW-Zip.exe","NSFW-ZipG.exe","7z.exe","7z.dll") {
        Copy-Item -LiteralPath "$root\dist\$flavor\$file" -Destination $homeDir
    }
    foreach ($type in "Codecs","Formats") {
        $plugin=New-Item -ItemType Directory -Path "$homeDir\$type"
        Copy-Item "$bundle\x64\7za.dll" -Destination "$plugin\Lab.dll"
        Push-Location $homeDir
        try {
            $cli="$homeDir\7z.exe"
            $list=& $cli i
            if ($LASTEXITCODE -or !($list -match 'Lab7z') -or !($list -match 'LabCopy')) { throw 'Plugin discovery failed' }
            $infile="$type.txt"
            $zip="$type.lab7z"
            Set-Content -LiteralPath $infile -Value 'External handler test'
            & $cli a -tLab7z -m0=LabCopy $zip $infile | Out-Null
            if ($LASTEXITCODE) {throw 'External archive creation failed'}
            $detail=& $cli l -slt -tLab7z $zip
            if ($LASTEXITCODE -or !($detail -match 'LabCopy')) {throw 'Test archive method not verified'}
            & $cli t -tLab7z $zip | Out-Null
            if ($LASTEXITCODE) {throw 'External decoder test failed'}
            $p=Start-Process -FilePath "$homeDir\NSFW-ZipG.exe" -ArgumentList "--smart $zip --output $type-out" -WindowStyle Hidden -WorkingDirectory $homeDir -PassThru
            if (!$p.WaitForExit(10000)) {$p.Kill(); throw 'GUI plugin test timed out'}
            if ($p.ExitCode -or (Get-FileHash $infile).Hash -ne (Get-FileHash "$type-out\$infile").Hash) {throw 'GUI plugin output mismatch'}
            Write-Host "PASS $flavor $type external method, format, smart extraction and SHA-256"
        } finally {Pop-Location}
        Remove-Item -LiteralPath "$plugin\Lab.dll"
    }
}
