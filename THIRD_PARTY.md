# Third-party code

The port, build glue and tests use the MIT license in LICENSE. The bundled libraries retain their own licenses. The release archive includes the upstream build inputs, license notices and source for rebuilding and relinking. Keep them with redistributed binaries.

| Component | Source and license |
| --- | --- |
| FW89 | [846ec2302](https://github.com/siemens-mobile-hacks/FW89), MIT. The HTTP client, URL resolver, text reader and build adaptations derive from FW89 work. |
| Agave 1.2.0 | [d118acdc14](https://github.com/onecoolx/agave/tree/d118acdc14e219e99d3ec948596a326b38584da0), BSD-3-Clause at top level. WebCore and WTF contain LGPL-2.0-or-later and BSD-licensed code. See the individual source notices. |
| Picasso 2.9.0 | Agave packages, BSD-3-Clause. Software RGB565 rendering with a memory-backed font face. |
| FreeType 2.3.6 | Picasso third_party, FreeType Project License. This software is based in part on the work of the FreeType Team. |
| QuickJS 2024-01-13 | Agave packages and its POSIX patches, MIT. The smaller edition retains regular expression and Unicode support. |
| curl 8.8.0 | Agave package headers under the curl license. The running app uses FW89 sockets and TLS. |
| zlib 1.3.2 | FW89 third_party/zlib, zlib license. Used for inflate and checksums. |
| Noto Sans | FW89 assets/fonts/sans-regular.ttf, modified subset, SIL OFL 1.1. See the font provenance in FW89. |
| ARM toolchain | GCC 14.2.1 libgcc with the GCC Runtime Library Exception and newlib math routines under their respective permissive notices. |

The Agave port changes the build configuration, the network and image backends, the form submission path, the JS configuration, storage and fetch bindings and the font loader. Changes live in src and tools. The static build also removes VM-specific sources and calls. GNU library license permissions to modify the library and debug changes apply to the linked packages.
