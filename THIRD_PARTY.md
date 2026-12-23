# Third-party notices

## Licensing of this repository

- The plugin core (`src/`, `test/`, `tools/`, `benchmark/`, `contrib/`, docs)
  is **Apache-2.0**; see `LICENSE`.
- The example components in `sample/js/` are **GPL-3.0-only**; see
  `sample/js/LICENSE`. Several of them are derived from GPL-3.0 schemes, and
  keeping them under that license leaves the core free for every frontend. A
  frontend that does not ship the examples is unaffected by it.

## Bundled

- [quickjs-ng](https://github.com/quickjs-ng/quickjs) — MIT, in
  `deps/quickjs-ng`.

The MIT License (MIT)

Copyright (c) 2017-2026 Fabrice Bellard
Copyright (c) 2017-2024 Charlie Gordon
Copyright (c) 2023-2026 Ben Noordhuis
Copyright (c) 2023-2026 Saúl Ibarra Corretgé

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.

## Host

- [librime](https://github.com/rime/librime) — BSD-3-Clause. The plugin is
  built inside a librime tree and is not a copy of it.

## Reference schemes

`sample/js/` contains JavaScript components written for this plugin. Most were
ported from, or written against, the Lua components of these schemes; each file
names its source in its header.

| Scheme | License | Author |
| --- | --- | --- |
| [rime-ice](https://github.com/iDvel/rime-ice) | GPL-3.0 | iDvel and contributors |
| [rime-frost](https://github.com/gaboolic/rime-frost) | GPL-3.0 | gaboolic and contributors |
| [sbsrf](https://github.com/sbsrf/sbsrf) | BSD-3-Clause | sbsrf contributors |
| [rime-wanxiang](https://github.com/amzxyz/rime-wanxiang) | CC-BY-4.0 | amzxyz and contributors |

The qjs branch of rime-frost (`HuangJian/rime-frost`, branch `hj/js`) is
GPL-3.0 as well; `sample/js/pairs.js` and `sample/js/sort_by_pinyin.js` follow
that branch.

Text files the samples read at runtime (`lua/aux_code/moqi_aux_code.txt`,
`lua/sbxlm/*`, `opencc/es.txt`) ship with their schemes and are not part of
this repository.
