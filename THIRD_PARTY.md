# Third-party code

| Component | Licence | Where |
| --- | --- | --- |
| libdatachannel | MPL-2.0 | fetched by `build.sh` |
| libjuice | MPL-2.0 | libdatachannel submodule |
| usrsctp | BSD-3-Clause | libdatachannel submodule |
| libSRTP | BSD-3-Clause | libdatachannel submodule |
| plog | MIT | libdatachannel submodule |
| nlohmann/json | MIT | `third_party/nlohmann` |
| QR Code generator (Project Nayuki) | MIT | `third_party/qrcodegen` |
| curl | curl licence (MIT-style) | fetched by `build.sh` |
| Mbed TLS 3.6 | Apache-2.0 | fetched by `build.sh` |
| Opus | BSD-3-Clause | VitaSDK package |
| vita2d | MIT | VitaSDK package |
| zlib 1.4 | zlib | fetched by `build.sh` |
| libpng 1.6.59 | libpng (PNG Reference Library License v2) | fetched by `build.sh` |
| libjpeg-turbo 3.2.1 | IJG and BSD-3-Clause | fetched by `build.sh` |
| CA certificates (`data/cacert.pem`) | MPL-2.0 | Mozilla, via certifi |

The changes made to mbedTLS, libdatachannel, libjuice and usrsctp are in `patches/` and are under the same licences as those projects.

## UI atlas
TeX Gyre Adventor 2.501 (Regular/Bold), GUST Font License / LPPL 1.3c or later. Derived raster assets only; see data/licenses/adventor.txt, data/licenses/lppl.tex and data/ui-atlas-provenance.txt.

## Artwork

The VitaLuna logo, banner and icon (`assets/`, `sce_sys/`, `data/splash.png`) are my own work and are covered by this repository's MIT licence, so reuse needs credit.
