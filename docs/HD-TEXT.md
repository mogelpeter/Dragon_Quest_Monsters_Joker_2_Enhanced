# HD text

*Graphics > HD text* (`hd_text` in `settings.ini`) draws the game's letters again at full resolution from a system font (Segoe UI Bold, Arial
Bold, DejaVu Sans Bold, Liberation Sans Bold). The game runs exactly the same; only the picture changes. Without such a font, or with the
setting off, everything stays as the DS draws it.

## How the game draws text (the same addresses in the European and the American release)

- Characters are drawn by one routine (`0x020857DC`: picture, font, x, y, colour, character code as ASCII / Latin-1) into a 4 bit tile picture
  in main RAM; its glyph blit is `0x02085644`. A picture is described by {pixels, width and height in tiles, bits a pixel, row length in tiles}.
- A glyph has two pixel values: the outline and, one above it, the fill.
- The finished picture is copied to video memory with the game's general copy routine (`0x02008E0C`) or by DMA, and shown on a tiled
  background (dialogue: BG1 of the upper screen's engine).

## How it works

1. The lifter adds a call to the runtime at those four places (it checks the instruction found there). `src/core/text.c` compares the glyph's
   cell before and after: **every pixel the routine changed is tagged with the letter**. Signs that are not letters stay as drawn.
2. Copies from a tagged picture to video memory are noted per tile (`rt_text_note_copy`).
3. The 2D renderer asks for every background pixel whether it is a letter's (`rt_text_pixel`); the value on screen must still be the one the
   letter routine wrote. It keeps what is visible after composing, so covered letters are not drawn on top of what covers them.
4. When letters are visible, the screen is composed a second time without them (their background stays) and enlarged, the 3D layer from the
   hi-res pass as before, and `rt_text_draw` puts each letter there with `stb_truetype`: baseline and capital height as the game's capitals
   have them, width fitted to the DS letter, colours taken from the composed picture (fades included), the outline 0.8 DS pixels wide.

## Limits

- Text that is part of a picture (labels on buttons drawn by the artists, the "Turn" counter's digits) stays as it is.
- After loading a snapshot, or after turning the setting on, text already on screen stays as the DS drew it until the game draws it again.
- A font from the system is used, so the look differs a little between PCs.

Debugging: `DQM_GLYPHLOG=1` prints every character drawn (with `DQM_HDTEXT=1` in the test harness).
