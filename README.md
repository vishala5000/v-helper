# V Helper

Free, offline Windows toolkit: PDF conversion/compression, image tools,
Word/Excel utilities, and QR-based phone-to-PC file transfer.

![Build](https://github.com/vishala5000/v-helper/actions/workflows/build.yml/badge.svg)

## Download
Get **VHelper-Windows-Universal.zip** from [Releases](https://github.com/vishala5000/v-helper/releases/latest).
It contains the installer (per-user, no admin) and the portable app.

## Compatibility
One universal 32-bit exe: Windows 7 SP1, 8, 8.1, 10, 11 (32-bit and 64-bit).
Statically linked CRT - no redistributables needed.

## Tools
Images to PDF (merged or one-per-image, optional size target), PDF to PNG/JPG,
PDF to Word (.docx), PDF to Excel (.xlsx), PDF to text, compress PDF (lossless
optimize or target-size mode), merge/split/extract/rotate PDF, compress images
to a target KB, resize, convert JPG/PNG/BMP, Word to PDF/text, Excel to PDF/CSV,
text to PDF. Plus: scan a QR on your phone, pick files, send over Wi-Fi.

## Honest limits
- PDF/Word/Excel conversions are text-faithful, not layout-perfect.
- Arbitrary size targets with zero quality loss are physically impossible;
  the app offers a true Lossless mode and a Smart mode that maximizes quality
  under your exact cap, and reports what it did.
- Unsigned free apps trigger SmartScreen once (More info > Run anyway);
  removing that requires a paid code-signing certificate.
- Phone transfer needs the same Wi-Fi and one firewall Allow click.

## Build it yourself
Push to this repo; GitHub Actions builds everything automatically
(see .github/workflows/build.yml). Requires nothing but GitHub.

## License
AGPL-3.0 (because of the embedded MuPDF engine). See LICENSE, THIRD-PARTY.txt
and MUPDF-SOURCE.txt. This repository contains the complete corresponding
source and build scripts.
