Third-party code used by `src/core/qrcode.cpp`:

* `quirc/`: finds and decodes QR codes in pictures. quirc 1.2, https://github.com/dlbeer/quirc, ISC licence (`quirc/LICENSE`).
  `identify.c` is changed for this app (marked "Super GUI App Builder"): it also finds codes with rounded corner squares,
  dense codes and codes seen at an angle. `quirc_internal.h` lost a field that is no longer used. The other files are unchanged.
* `quirc_all.c`: compiles quirc as one file, the only one of them that the projects build.
* `qrcodegen.cpp`, `qrcodegen.hpp`: makes QR codes, unchanged. QR Code generator library 1.8.0 by Project Nayuki,
  https://www.nayuki.io/page/qr-code-generator-library, MIT licence (at the top of both files).
