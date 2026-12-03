$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force package, package/VHelper-Portable, package/licenses, dist | Out-Null
Copy-Item build/Release/VHelper.exe package/VHelper-Portable/
Copy-Item docs/PORTABLE.txt package/VHelper-Portable/README.txt
Copy-Item docs/INSTALL.txt package/README.txt
Copy-Item LICENSE, THIRD-PARTY.txt, MUPDF-SOURCE.txt package/licenses/
Write-Host "Package staged."
