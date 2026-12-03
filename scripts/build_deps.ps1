$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force third_party | Out-Null
function Get-File($url, $out){
  curl.exe -L --retry 4 --retry-delay 3 -f -o $out $url
  if($LASTEXITCODE -ne 0){ throw "download failed: $url" }
}
Get-File "https://raw.githubusercontent.com/nothings/stb/master/stb_image.h" third_party/stb_image.h
Get-File "https://raw.githubusercontent.com/nothings/stb/master/stb_image_write.h" third_party/stb_image_write.h
$ok = $false
foreach($u in @(
  "https://raw.githubusercontent.com/nothings/stb_image_resize/main/stb_image_resize2.h",
  "https://raw.githubusercontent.com/nothings/stb_image_resize/a4f303e/stb_image_resize2.h")){
  try { Get-File $u third_party/stb_image_resize2.h; $ok = $true; break } catch { Write-Host "trying next mirror..." }
}
if(-not $ok){ throw "stb_image_resize2.h download failed" }
Get-File "https://raw.githubusercontent.com/nayuki/QR-Code-generator/v1.8.0/cpp/qrcodegen.hpp" third_party/qrcodegen.hpp
Get-File "https://raw.githubusercontent.com/nayuki/QR-Code-generator/v1.8.0/cpp/qrcodegen.cpp" third_party/qrcodegen.cpp
Get-File "https://raw.githubusercontent.com/madler/zlib/v1.3.1/contrib/puff/puff.c" third_party/puff.c
Get-File "https://raw.githubusercontent.com/madler/zlib/v1.3.1/contrib/puff/puff.h" third_party/puff.h
$ok = $false
foreach($u in @(
  "https://mupdf.com/downloads/archive/mupdf-1.24.9-source.tar.gz",
  "https://github.com/ArtifexSoftware/mupdf/releases/download/1.24.9/mupdf-1.24.9-source.tar.gz")){
  try {
    Get-File $u mupdf.tar.gz
    tar -xzf mupdf.tar.gz
    if($LASTEXITCODE -eq 0 -and (Test-Path mupdf-1.24.9-source/platform/win32/mupdf.sln)){ $ok = $true; break }
  } catch { Write-Host "trying next MuPDF source..." }
}
if(-not $ok){
  Write-Host "Cloning MuPDF 1.24.9 + submodules from GitHub..."
  if(Test-Path mupdf-1.24.9-source){ Remove-Item -Recurse -Force mupdf-1.24.9-source }
  git clone --branch 1.24.9 --depth 1 --recursive https://github.com/ArtifexSoftware/mupdf.git mupdf-1.24.9-source
  if($LASTEXITCODE -ne 0){ throw "MuPDF source fetch failed" }
}
if(-not (Test-Path mupdf-1.24.9-source/platform/win32/mupdf.sln)){ throw "mupdf.sln not found" }
# Force STATIC runtime (/MT) everywhere so the exe needs NO extra DLLs on clean Win7.
Get-ChildItem mupdf-1.24.9-source -Recurse -File |
  Where-Object { $_.Extension -in '.vcxproj','.props','.targets' } |
  ForEach-Object {
    $t = [IO.File]::ReadAllText($_.FullName)
    $n = $t.Replace('MultiThreadedDebugDLL','MultiThreadedDebug').Replace('MultiThreadedDLL','MultiThreaded')
    if($n -ne $t){ [IO.File]::WriteAllText($_.FullName, $n) }
  }
msbuild mupdf-1.24.9-source/platform/win32/mupdf.sln /t:mutool /p:Configuration=Release /p:Platform=Win32 /p:PlatformToolset=v143 /p:WindowsTargetPlatformVersion=10.0 /m /v:m /nologo
if($LASTEXITCODE -ne 0){ throw "mutool build failed" }
$exe = Get-ChildItem mupdf-1.24.9-source -Recurse -Filter mutool.exe | Where-Object { $_.FullName -match "Release" } | Select-Object -First 1
if(-not $exe){ throw "mutool.exe not found" }
Copy-Item $exe.FullName src/mutool.exe
$deps = dumpbin /dependents src/mutool.exe | Out-String
if($deps -match "VCRUNTIME|MSVCP|UCRTBASE"){ throw "mutool is not statically linked" }
Write-Host "mutool.exe ready:" $exe.Length "bytes"
