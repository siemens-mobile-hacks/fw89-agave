# Third-party code

The port, build glue and tests use the MIT license in LICENSE. The bundled libraries retain their own licenses. The release archive includes the upstream build inputs, license notices and source for rebuilding and relinking. Keep them with redistributed binaries.

| Component | Source and license |
| --- | --- |
| FW89 | [933e89761](https://github.com/siemens-mobile-hacks/FW89), MIT. The HTTP client, URL resolver, text reader and build adaptations derive from FW89 work. |
| Agave 1.2.0 | [d118acdc14](https://github.com/onecoolx/agave/tree/d118acdc14e219e99d3ec948596a326b38584da0), BSD-3-Clause at top level. WebCore and WTF contain LGPL-2.0-or-later and BSD-licensed code. See the individual source notices. |
| Picasso 2.9.0 | Agave packages, BSD-3-Clause. Software RGB565 rendering with built-in FW89 bitmap text. |
| QuickJS 2024-01-13 | Agave packages and its POSIX patches, MIT. |
| curl 8.8.0 | Agave package headers under the curl license. The running app uses FW89 sockets and TLS. |
| zlib 1.3.2 | FW89 third_party/zlib, zlib license. Used for inflate and checksums. |
| ARM toolchain | GCC 14.2.1 libgcc with the GCC Runtime Library Exception and newlib math routines under their respective permissive notices. |

The Agave port changes the build configuration, the network and image backends, the form submission path, the JS configuration, storage and fetch bindings and text rendering. Changes live in src and tools. GNU library license permissions to modify the library and debug changes apply to the linked packages.

The original Picasso source archive includes unused FreeType sources. Agave 1.11 links neither FreeType nor a font file. Firmware supplies its own licensed font assets.

The source subset in `vendor/agave.tar.gz` comes from the upstream revision above
(original archive SHA-256 `a577b05c034d6556a2e451dd2754a52fc9d04bc1421532e17234ebb47f059fae`).
It retains LICENSE, READMEs, CMakeLists.txt, src, include, build, 3rdparty, Picasso,
curl, QuickJS and its patches. The unused packages and examples are omitted. To
modify or relink the engine, unpack this archive and set AGAVE_SOURCE as in README.md.
