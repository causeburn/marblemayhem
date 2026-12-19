# Third-party notices

## Q2 Pod Buddy (q2-fidget)

The device layer in `src/marbles.c` (the raw MIPS syscall stub, the framebuffer setup and
present loop, and the input socket) is adapted from DiamondBond's [Buddy](https://github.com/DiamondBond/q2-fidget),
used under the MIT License:

```
MIT License

Copyright (c) 2026 Diamond Bond

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Fonts

`tools/fonts/` holds Bungee and Press Start 2P, both under the SIL Open Font License 1.1
(`tools/fonts/OFL-*.txt`). They're used to draw the game's art at build time.
