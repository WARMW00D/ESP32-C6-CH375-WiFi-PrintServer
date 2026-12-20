# Adaptive lossless PCL XL — test 0.2.20

Select **PCL XL** manually in the AirPrint / IPP settings for this test. Historical priority for V0.2.20: PCL XL (PCL6) → PCL5 → PostScript. From V0.2.22, Auto prefers PCL5 → PCL XL → PostScript; select PCL XL manually for this test. Manual
selection is still available. Native RAW/LPR PCL6 output bypasses this
encoder; it cannot measure the new compression.

    python tools/airprint_pdf.py BOARD_IP test.pdf --color --dpi 600

Repeat at 300 dpi and without --color if desired. Compare physical appearance,
page layout, job duration and serial logs:

    [IPP] Raster input=...; PCL XL output=...; ... job time=...
    [IPP] PCL XL adaptive=1; bands=...; rows Raw=... RLE=... DeltaRow=... blank skipped=...

The input PDF renderer still rasterizes before sending URF/PWG. This is not a
PDF or JPEG interpreter. The Windows driver has original vectors/JPEG and its
~200 KiB result is not a guaranteed target for the raster-only encoder.

- PCL XL class 2.1, lossless band-based Raw/RLE/DeltaRow selection
  with one-row lookahead; no modes mixed within one BeginImage.
- Full white rows omitted, horizontal white margins cropped to pixel groups
  (whole bytes for 1-bit mono). Exact source/destination size, absolute
  cursor location per band, reset seed at every new image.
- Bounded encoded-band memory allocated only for XL: 32 KiB, 16 KiB
  fallback, then legacy class 1.1 if neither allocation succeeds.
  Up to 256 rows per band. No full-page framebuffer.
- Delta rows carry a 16-bit little-endian delta byte count, no row padding.
  Raw/RLE retain the original 4-byte alignment.
- Compile with MOBILE_PRINT_XL_ADAPTIVE=0 to force class 1.1 for older
  printers or A/B comparison. Adaptive=0 is logged in fallback mode.
- PCL5 and PostScript algorithms, RAW/LPR, manual selection unchanged.

Native checks:
    python tests/pclxl_roundtrip.py
    g++ -std=c++11 -I. tests/pclxl_delta_native.cpp -o xl_test

Synthetic cases (not test.pdf): independent PCL XL reconstruction compared
all output pixels against inputs, including blank pages and cropping.
Old class 1.1 vs new class 2.1 byte counts:

| Case | Legacy | Adaptive |
|---|---:|---:|
| 300 dpi RGB PWG | 779949 | 97016 |
| 600 dpi RGB URF | 1955249 | 97016 |
| 300 dpi mono PWG | 102216 | 4101 |
| 600 dpi mono PWG | 230356 | 4101 |
| 300 dpi blank RGB URF | 450249 | 242 |

Synthetic sparse-page results are not real PDF print speed predictions.
Arduino target compilation and physical printer tests remain pending.
Source overlay; extract over the existing project. No production publication.
