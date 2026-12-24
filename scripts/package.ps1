param([string]$Compiler='ISCC.exe')
$ErrorActionPreference='Stop'
Set-Location (Split-Path -Parent $PSScriptRoot)
# Build a separate distribution without modifying the developer's configuration.
$stage=Join-Path ([IO.Path]::GetTempPath()) ('ZXZ-'+[guid]::NewGuid())
New-Item -ItemType Directory -Path $stage | Out-Null
$out=New-Item -ItemType Directory -Path dist -Force
$files='src','res','installer','tests','extension','Makefile','build.bat','README.md','LICENSE','scripts','docs'
Copy-Item -LiteralPath $files -Destination $stage -Recurse
$doc=Join-Path $stage 'README.md'
$lines=Get-Content -LiteralPath $doc -Encoding utf8 | Where-Object { !($_.Contains('img.shields.io') -or $_.Contains('⬇ Baixar para Windows')) }
[IO.File]::WriteAllLines($doc,[string[]]$lines,[Text.UTF8Encoding]::new($false))
Push-Location $stage
try {
    $id=[guid]::NewGuid().ToString('N')+[guid]::NewGuid().ToString('N')
    $h=Join-Path $stage 'src\music_token.h'
    $js=Join-Path $stage 'extension\background.js'
    $old=[regex]::Match([IO.File]::ReadAllText($h),'"([a-f0-9]{64})"').Groups[1].Value
    if(!$old -or ![IO.File]::ReadAllText($js).Contains($old)){throw 'Check music bridge configuration'}
    foreach($file in $h,$js){[IO.File]::WriteAllText($file,[IO.File]::ReadAllText($file).Replace($old,$id))}
    Write-Host "Stage $stage"
    & .\build.bat
    if($LASTEXITCODE){throw 'Compilation failed'}
    & g++ -std=c++17 -DUNICODE tests\updates_test.cpp -o build\updates_test.exe -static -lwinhttp
    if($LASTEXITCODE){throw 'Test compilation failed'}
    & .\build\updates_test.exe
    if($LASTEXITCODE){throw 'Version check failed'}
    Compress-Archive -LiteralPath $files -DestinationPath codigo-fonte.zip
    & $Compiler /Q installer\ZXZCharge.iss
    if($LASTEXITCODE){throw 'Installer failed'}
    $setup=Get-Item 'dist\*.exe'
    Copy-Item -LiteralPath $setup.FullName -Destination $out.FullName
    $sum=(Get-FileHash -LiteralPath $setup.FullName).Hash.ToLower()
    "$sum  $($setup.Name)" | Set-Content -LiteralPath (Join-Path $out.FullName 'SHA256SUMS.txt') -Encoding ascii
} finally {Pop-Location}

