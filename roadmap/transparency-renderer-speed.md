# New transparency renderer

**Priority:** P1. **State:** in progress on the branch `branches/transparency_renderer` (since 2026-12-27). Steps 0 to 8 are finished (waves 1 to 3, 2026-12-31). Next is the fourth wave, step 9, which begins with [the transform in blocks for Little CMS](#step-9-a-transform-in-blocks-for-little-cms). `master` is merged only at the end of the fifth wave, when the commits are joined to one for each wave (owner 2026-12-30).

**Goal:** a new renderer that replaces `PDFTransparencyRenderer`. It implements the whole transparent imaging model of PDF, it is fast, needs little memory, works in more threads and can draw only a part of a page.

- *Output Preview*, *Ink Coverage* and the preview of *Edit Content* are drawn by it completely.
- The normal page view, thumbnails, export and printing are drawn in [two passes](#510-drawing-in-two-passes): the fast engine (Blend2D or `QPainter`) draws everything it can, and the new renderer only the tiles that need it.
- The loops over pixels are in a library of their own, `Pdf4QtGraphicsKernel`, compiled for [several instruction sets](#54-the-library-pdf4qtgraphicskernel) from one source.

**Why a rewrite and not a repair:** the slowness and many of the defects have one cause. The present code composites each object at once into bitmaps of the whole page, and it does not know what will follow. It therefore has to allocate, copy and convert everything for every group. Tiles, partial drawing, threads and most of the exact shortcuts below need the content of the page to be known before the first pixel is drawn.

**Own implementation:** no code is copied or translated from another renderer (PDFium, MuPDF, Poppler, Ghostscript, Skia, pdf.js and others), and their sources are not used as a model. The sources are the specification and the derivations in this document.

**Specification:** ISO 32000-2, chapter 11. The section numbers here are those of the *PDF Reference 1.7* (chapter 7, pages 514 to 576), from which this document was written; they are marked "PR". Where ISO 32000-2 differs, ISO 32000-2 wins. The deliberate deviations are in [NOTES.txt](../NOTES.txt).

## Contents

1. [What is wrong today](#1-what-is-wrong-today)
2. [What the model requires](#2-what-the-model-requires)
3. [The compositing formulas to implement](#3-the-compositing-formulas-to-implement)
4. [Exact shortcuts](#4-exact-shortcuts)
5. [Architecture](#5-architecture)
6. [Steps](#6-steps)
7. [Tests](#7-tests)
8. [Done when](#8-done-when)
9. [To decide](#9-to-decide)

## 1. What is wrong today

Checked on 2026-12-27 by reading the code and by a small program that rendered generated pages with the Release library and compared the pixels with values computed from the specification. The program is not in the repository; the tables below are meant to become [synthetic tests](#synthetic-pages).

### Speed and memory

| Page (DeviceCMYK page group, 1000 px) | Time |
| --- | --- |
| Empty page | 0.17 s |
| 200 words in **one** text object | 0.34 s |
| 200 words, each in its **own** text object | **11.0 s** |
| 1000 rectangles of 3 x 3 points | 0.24 s |
| 20 rectangles over the whole page | 1.8 s |
| 8 nested groups with one rectangle of 10 x 10 points | 0.65 s |

Measured once, while the machine was also compiling, so only the ratios matter. The causes:

- **Every text object is a group of the whole page** (text knockout is on by default). Each group fills about three bitmaps of the page. An A4 page 4096 px high in CMYK has about 330 MB per bitmap, so about 1 GB per group and per level of nesting (item 59 of [SECURITY_TODO.md](SECURITY_TODO.md)).
- **The bitmaps are stored by rows and walked by columns** in `PDFFloatBitmap::blend`, `PDFDrawBuffer::clear`, `removeInitialBackdrop`, `convertToColorSpace` and others.
- **Every pixel decides again** which blend mode, overprint and channels apply, although these are the same for the whole object.
- **The clipping path is rasterized again** for each tile of each object, and clips are intersected by `QPainterPath::intersected`.
- **A soft mask is a renderer of the whole page**, created again by a `gs` and also by a `Q`.
- **Images** are decoded pixel by pixel and converted as a whole; **mesh shadings** search all triangles or patches for each pixel.
- **One page uses one thread.** The flag `MultithreadedPathSampler` divides only the copying of the color, and only the old plugin sets it.

**After the second wave** (2026-12-29, quiet machine, `UnitTestsRasterBenchmark`, one thread, 1000 px, drawing without the preparation; the old renderer measured once, it also keeps the separations):

| Page | Old | New | Blend2D |
| --- | --- | --- | --- |
| 200 words in one text object | 407 ms | 3.4 ms | 0.8 ms |
| 200 words, each in its own text object | 5.3 s | 3.0 ms | 0.8 ms |
| 5000 small rectangles | 391 ms | 8.7 ms (and 12.7 ms of preparation) | 3.1 ms |
| 20 rectangles over the whole page | 918 ms | 12.0 ms | 2.3 ms |
| 8 nested groups | 577 ms | 1.3 ms | 0.4 ms |
| 20 spot inks | 930 ms | 2.3 ms | 0.5 ms |

The peak of the memory at 4096 px is about 50 MB in place of 2.2 to 7.6 GB. On the 76 of 177 pages of the Ghent suite that the new renderer draws completely, it needs (median) 3.7 times the time of Blend2D for the test pages and 2.1 times for the text pages at 1000 px, 2.1 and 1.9 times at 4096 px, and about as much as `QPainter`. The worst page is GWG 16.4 (blend modes in ICC based CMYK), 9.7 times at 1000 px.

**After the third wave** (2026-12-31, one thread, 185 pages, the longer side has 1000 or 4096 px). The time in milliseconds is the geometric mean of the recording or compiling with the first drawing; the peak of the memory in MiB contains the finished picture. The old renderer had 10 seconds for a page and did not finish 14 of them, they are not in its means. Later changes of the third wave are in [the last measurement](#the-last-measurement-of-the-third-wave).

| Pages | Old | New | New with inks | QPainter | Blend2D | Peak old | Peak new | Peak Blend2D |
|---|---|---|---|---|---|---|---|---|
| 35 synthetic, 1000 px | 1000 | 19 | 68 | 41 | 38 | 261 | 6 | 16 |
| 61 of the Ghent suite, 1000 px | 888 | 18 | 27 | 21 | 13 | 148 | 10 | 7 |
| 48 real, 1000 px | 961 | 6.1 | 19 | 9.9 | 7.6 | 156 | 8 | 8 |
| 41 with photographs, 1000 px | 1900 | 65 | 76 | 48 | 36 | 420 | 18 | 14 |
| 35 synthetic, 4096 px | - | 123 | 500 | 122 | 123 | - | 50 | 71 |
| 61 of the Ghent suite, 4096 px | - | 74 | 139 | 54 | 32 | - | 47 | 44 |
| 48 real, 4096 px | - | 32 | 129 | 36 | 25 | - | 54 | 54 |
| 41 with photographs, 4096 px | - | 233 | 317 | 110 | 72 | - | 70 | 67 |

- The old renderer does the work of "new with inks": it is 16 to 53 times slower. Only three RGB pages are slower with the inks than in the old one (two shadings over the page, 2000 small images), because their pixels go to CMYK and back.
- A page drawn again is 2.3 to 13 times slower than in Blend2D, which has the colors converted in advance. Nearly all of the difference is the color management.
- **Correctness**, 66 own pages with 372 areas, expected colors computed from the clauses of ISO 32000-2: new 372 right, Ghostscript 352, the old renderer 343, MuPDF 322 and 30 imprecise, Poppler 318, PDFium 303, the normal view 162. PDFium does not simulate the overprint, MuPDF has no ICC profiles. Of the 20 others of Ghostscript 9 come from its own weights of the luminosity, which 11.5.3 leaves to the implementation, 7 are knockout groups (AIS is ignored; a non-isolated group painted with an alpha), 4 are a page where it crashes.
- **Ghent suite**, 61 pages, pages with a cross: new with inks 0, Ghostscript 1 (layers of 15.2, not the transparency), Poppler 3, MuPDF 7 (six because of the missing ICC profiles), the old renderer 8, PDFium 26, the normal view 28. Ghostscript has to run with a separation device and the output intent of the document; with an RGB device it had 11, which was a fault of the settings. The fields come from our own picture, which was judged by eye before, and 12 pages have no field to judge, so our zero says that nothing got worse.

#### The last measurement of the third wave

2026-12-31, commit 44d07934, one thread, one program at a time. The settings of each foreign program were checked by pictures first. **Median / sum** in milliseconds for a page: ours is the recording and the first drawing with warm caches, the others a repeated drawing. The ratio is the geometric mean of the time of the program divided by ours, over 1 ours is faster.

**Screen** (RGB, embedded profiles, ours without the inks). 1000 px are 183 pages (Ghostscript crashes on two), 4096 px a sample of 21 pages.

| Pages | Ours | Blend2D | Ghostscript | Poppler | PDFium |
|---|---|---|---|---|---|
| 33 synthetic, 1000 px | 17.0 / 1227 | 19.8 / 25812 | 22.5 / 2047 | 31.4 / 14237 | 11.0 / 4684 |
| 61 of the Ghent suite, 1000 px | 15.3 / 1772 | 10.7 / 3832 | 14.0 / 1734 | 44.9 / 3819 | 3.7 / 685 |
| 48 real, 1000 px | 6.8 / 693 | 7.3 / 1748 | 15.2 / 1080 | 18.1 / 1293 | 2.1 / 408 |
| 41 with photographs, 1000 px | 96.9 / 5169 | 39.5 / 7856 | 87.0 / 4030 | 85.8 / 4390 | 14.9 / 1101 |
| Ratio, 1000 px | 1 | 0.97 | 1.27 | 2.40 | 0.35 |
| 21 of all sets, 4096 px | 69.5 / 3850 | 16.8 / 4328 | 68.5 / 11316 | 125.4 / 7355 | 24.4 / 1228 |
| Ratio, 4096 px | 1 | 0.49 | 1.79 | 2.43 | 0.44 |

**Print** (CMYK, output intent, overprint, spot inks, ours with the inks), samples of 47 and 21 pages.

| Pages | Ours | Ghostscript | Poppler |
|---|---|---|---|
| 5 synthetic, 1000 px | 152.1 / 729 | 47.5 / 1473 | 34.3 / 7284 |
| 21 of the Ghent suite, 1000 px | 21.7 / 711 | 29.5 / 840 | 53.3 / 1388 |
| 10 real, 1000 px | 19.5 / 281 | 29.8 / 336 | 29.7 / 358 |
| 11 with photographs, 1000 px | 121.2 / 1297 | 98.5 / 1209 | 231.3 / 3495 |
| Ratio, 1000 px | 1 | 1.43 | 2.22 |
| 21 of all sets, 4096 px | 142.8 / 6465 | 362.0 / 14964 | 413.0 / 16424 |
| Ratio, 4096 px | 1 | 2.73 | 2.97 |

- **Only Ghostscript does the same work.** It is slower on the average, but faster at 1000 px on the photographs in both tables, and its median is lower for the Ghent pages on the screen and for the synthetic pages in print. Its time in print contains the writing of the separations to the memory, about a tenth of the sum at 4096 px.
- **PDFium** does not know the output intent and converts DeviceCMYK always in the same built-in way. **Poppler** turns spot inks to CMYK and blends without the space of the output intent; its time is that of the process without its start. No conclusion rests on these two alone.
- **MuPDF is only a guide**, this build has no ICC profiles: 7.5 ms on the screen and 6.5 ms in print at 1000 px (medians; ours 15.0 and 24.2), 115 and 78 ms at 4096 px (ours 69.5 and 142.8).
- Ghostscript, Poppler and MuPDF ran in WSL, ours and PDFium on Windows. PDFium and MuPDF are from the morning of the same day.
- **Old renderer**, 1000 px, the pages it finished in 10 seconds: ours is 62 times faster without the inks (171 pages) and 31 times with them (44 pages of the sample). The second number is the fair one. Its peak of the memory was 152 MiB, now 8.3 MiB (medians, 171 pages).
- **Later changes of the wave**, 1000 px: a scan in gray 63 -> 17 ms, a black and white scan 29 -> 18 ms, a drawing with 9,245 stroked curves 111 -> 84 ms. One page is slower by 0.4 ms (2.7 -> 3.1), the reason was not examined. All pages together are as fast as in the morning.
- **Noise:** 90 % of the pages differ by less than 10 % between two runs, the whole set by 1 %.

### Wrong results, reproduced

| # | Defect | Expected | Drawn today | Where |
| --- | --- | --- | --- | --- |
| 1 | A form with `/Group << /CS /Pattern >>` **ends the process** (integer division by zero) | The space is refused, the one of the parent is used | Crash | `processForm` does not check the space, `parseTransparencyGroup` does |
| 2 | Two clips that do not overlap | Nothing is painted | Everything is painted | An empty intersection is taken as *no clip* |
| 3 | `re W S`: the clip applies already to the path that defines it (PR 4.4.3) | Whole stroke | The outer half is missing | `operatorClipWinding`, `operatorClipEvenOdd` |
| 4 | `B` with alpha: the stroke is composited with the fill (PR 7.6.3) | Only the color of the stroke | A mixture of both | `performPathPainting` |
| 5 | A soft mask after `cm q ... Q`, where the inner part changes the mask | It stays where `gs` put it | It moves with the current matrix | `updateGraphicState` calls `processSoftMask` again |
| 6 | The same soft mask set again under another matrix | At the new place | At the old place | `setSoftMask` compares only the dictionary |
| 7 | Tiling pattern painted with alpha 0.5, objects in the cell overlap (PR 7.5.6) | The top color with alpha 0.5 | Both colors mixed | `processTillingPatternPainting` keeps `ca`, `BM` and `SMask` for the cell |
| 8 | `ca 1` inside of a cell | The alpha 0.5 of the painted object stays | Opaque | The same |
| 9 | `/SMask` of an image and a soft mask in the graphics state (PR 7.5.3) | The mask of the image replaces the current one | Both are multiplied | `performOriginalImagePainting` |
| 10 | An image with `/SMask` and `/Mask` (PR 7.5.3) | `/SMask` is used | `/Mask` is used | `PDFImage::createImage` |
| 11 | Stencil, explicit and color key masks in a knockout group (PR 7.5.3) | Masked pixels have shape 0, nothing changes | They erase what is under them | `getImage`, `getColoredImage` and `getAlphaMaskFromSoftMask` give them shape 1 and opacity 0 |
| 12 | `/Decode [1 0]` of an Indexed image | Applied | Ignored | `getColoredImage` |
| 13 | Color key mask of an Indexed image | Applied | The image is not painted | The same |
| 14 | An image is sampled in the corner of a pixel (PR 6.5.3) | In the center | Shifted by half a pixel | `performFillFragmentFromTexture`; the shadings by reading of the code too |
| 15 | A spot ink in a page group of DeviceRGB | The spot color on white | Black | Unspecified components are 0, additive ones have to be 1 (PR 7.6.2) |
| 16 | `/Separation /All` in a group of DeviceRGB | Black | White | `createMapping` ignores additive components |
| 17 | Blend modes Hue and Saturation (PR 7.2.4) | For one Hue example (0.20, 0.80, 0.60) | (0.34, 0.74, 0.54) | `nonseparable_SetSat` does not set the minimum to 0 |
| 18 | Nonseparable blend modes in CMYK (PR 7.2.4) | C, M, Y are complemented without K | K is multiplied into the colors | `nonseparable_cmyk2rgb`, `nonseparable_rgb2cmyk` |
| 19 | Overprint with another blend mode than Normal (PR 7.6.3) | The unpainted inks take part by the color of the backdrop | The overprint is ignored | `PDFFloatBitmap::blend` |
| 20 | `/CS` of a non-isolated group (PR 7.6.1) | Ignored, the space is inherited | Used | `processForm` |
| 21 | Result of `/TR` of a soft mask above 1 (PR 7.5.4) | Clamped to 1 | Used as it is, wrong colors | `processSoftMask` |
| 22 | Text knockout after a Type 3 glyph with its own `BT ... ET` | Glyphs knock out | The group of the outer text ends too early | `m_textTransparencyGroupGuard` holds only one group |
| 23 | In a non-isolated knockout group, a transparent object knocks out a color and a partial shape follows | The first color is gone | It comes back | `blend` tests `alpha_g_i` instead of `alpha_i` |
| 24 | Dash phase with a line width other than 1 | In user units | Multiplied by the line width | `setDashOffset` needs the phase divided by the width |
| 25 | Line of width 0 (PR 4.3.2) | One device pixel | One user unit | `QPainterPathStroker::setWidth(0)` uses 1 |
| 26 | A bright color after the conversion to RGB: values up to 1.03 were measured | Clamped to 255 | **Overflows to 0**: yellow becomes green, light places get dark spots | `toImageImpl` converts to 8 bits without clamping and rounding |
| 27 | A `gs` sets a luminosity soft mask together with `BM` or `ca` (PR 7.5.5) | The mask does not depend on them | With `Multiply` the mask is 0 and **the object disappears**; `ca` is applied twice | `processSoftMask` passes the whole graphics state to the renderer of the mask, so its group is painted with `BM` and `ca` |
| 28 | A path filled or stroked by a shading pattern whose shading has a `/BBox`, and `sh` with a `/BBox` after `cm`, in the **normal page view** | The path with the shading | Nothing at the place of the path | `processPathPainting` intersects the `/BBox` in device coordinates with the path in user coordinates |

Defects 1, 3, 5, 6, 7, 8, 10, 17, 18 and 20 are completely or partly in code shared with other renderers (the content processor, the image loader, the blend functions). Defects 3, 7, 8, 10 and 24 concern the normal page view too: it uses the same code, or has the same error in `PDFPainterHelper::createPenFromState`. This was read in the code, not tried in the view. Defect 28 is only in the normal page view, the old renderer paints these paths by itself and ignores the `/BBox` and the `/Background` completely. It was reproduced by `PDFRenderer` for shadings of type 1 and 2.

### The normal page drawing

The first pass of the new design stays on the present code: `PDFPageContentProcessor`, `PDFPrecompiledPage`, and `QPainter` or Blend2D. It was therefore reviewed too (2026-12-27): 183 small generated pages, each drawn directly by `QPainter`, from the compiled page by `QPainter`, from the compiled page by Blend2D, and by the old transparency renderer. The expected colors were computed from the specification. **All these defects are fixed as a part of this task, not before it** (owner 2026-12-27).

**Blend2D is the default engine** of the new application and of the export to images, so its defects are seen by everybody. *Old* says whether the old transparency renderer has the defect too.

#### Only Blend2D (`pdfblpainter.cpp`)

| # | Defect | Expected | Drawn today | Where |
| --- | --- | --- | --- | --- |
| 29 | Stroke with `CA 0.5`, also dashed | Alpha 0.5 | **Alpha 0.25** | `setBLPen` and `strokeDashedPath` set the alpha both in the color and in `set_stroke_alpha` / `set_fill_alpha` |
| 30 | Horizontal or vertical line under a clip that is not a rectangle | The line | **Nothing** | `resolveClipping`: `QRectF::intersects` is false for a rectangle of zero height. The bounding box also has no line width, so a wide line whose axis is outside of the clip is lost too |
| 31 | `W` with two overlapping rectangles (nonzero rule) | Both areas together | **A hole in the common part** | `updateClipping` adds the path to a new one and loses its fill rule |
| 32 | Image under a clip that is not a rectangle | A smooth edge of the clip | The clip is rasterized in the pixels of the *image*, without smoothing: an image of 1 x 1 pixel is not clipped at all, a small one is blurred and leaks out | `drawImage`, the branch `NeedsResolve` |

#### Alpha in both engines (`pdfpainter.cpp`)

| # | Defect | Expected | Drawn today | Where |
| --- | --- | --- | --- | --- |
| 33 | Image or stencil mask with `ca 0.5` | Alpha 0.5 | **Not a defect:** the test of step 0 passes with the code before it. The test stays | `performImagePainting` of both classes |
| 34 | Stroke in a group painted with `ca 0.5` (PR 7.5.5) | `ca` belongs to the whole group | `CA` is used for strokes: opaque; and a group with `CA 0.5` alone is wrongly translucent | `getEffectiveStrokingAlpha` |
| 35 | Isolated group in a group with `ca 0.5` | Alpha 0.5 | Opaque | `getEffectiveStrokingAlpha` and `getEffectiveFillingAlpha` stop at an isolated group |
| 36 | Shading made of triangles (all types) with an alpha | One color | A net of darker lines, 0.14 to 0.44 in place of 0.5 | `PDFMesh::paint` draws an outline around each triangle over its neighbors |
| 37 | Edge of a shading without `/Extend` at a larger zoom | Sharp, in its place | Moved outwards by half a point, so by more pixels at a larger zoom | The outline of `PDFMesh::paint` is 1 unit of the page, not 1 pixel |

#### Colors

| # | Defect | Expected | Drawn today | Old | Where |
| --- | --- | --- | --- | --- | --- |
| 38 | **Lab color** set by `sc`, in a shading or in `/Background` (PR 4.5.4): `50 0 0` | Gray | **Cyan.** Lab in images, Indexed and Separation is right | Yes | The callers give `isRange01 = true`, so L, a, b are taken as fractions of their range |
| 39 | Fill, stroke or image in `/Separation /None` (PR 4.5.5) | Nothing | **Black** | No | `getColor` returns a transparent color, `createBrushFromState` and `createPenFromState` then replace its alpha |
| 40 | `/Matte` of a soft mask (PR 7.5.4) | The colors are divided by the alpha | Ignored, dark edges around the image | No | `PDFAbstractColorSpace::getImage`, the premultiplied format does not help |
| 41 | Stencil mask painted by a pattern (PR 4.8.5) | The pattern | White | **It ends the process** (integer division by zero) | `paintXObjectImage` uses the plain fill color; `performOriginalImagePainting` converts from the space Pattern with 0 components |
| 42 | Color operators in a Type 3 glyph with `d1` (PR Table 5.10) | Ignored | They change the color | Yes | `operatorType3FontSetOffsetAndBB` |

#### Lines and clips

| # | Defect | Expected | Drawn today | Old | Where |
| --- | --- | --- | --- | --- | --- |
| 43 | Miter over the limit (PR 4.3.2) | Bevel | A long clipped spike, 40 units for a line of width 10 | Yes | `Qt::MiterJoin` clips; `Qt::SvgMiterJoin` and `BL_STROKE_JOIN_MITER_BEVEL` are the right ones |
| 44 | Odd dash array, `[10 20 30]` | 10 20 30 10 20 30 | 10 20 30 30 | Yes | `PDFLineDashPattern` repeats only the last item |
| 45 | Dashed line of width 0 | Dashed | Solid | Yes | `createForQPen` divides by the width |
| 46 | Round caps: a line of zero length, `m h S`, a dash of zero length (PR 4.4.2) | A dot | Nothing | Yes | Qt drops such segments. Dotted lines `[0 n]` with round caps are common |
| 47 | Filled rectangle of zero height; lines and rectangles thinner than a pixel (PR 6.5.3: no shape ever disappears) | Visible: a stroke of the width 0 has 1 pixel, other thin shapes at least 0.1 pixel, a filled shape of zero area 0.25 pixel ([exact rule](../arch/rendering.md#lines-and-areas-in-pixels)) | Nothing; almost white | Yes | A coverage of the area without a minimal width. Tables are often drawn this way |
| 48 | Clip by one point (`m W n`, `re` of zero size), form with a `/BBox` of zero size | Everything is clipped | Not clipped | Yes | `operatorClipWinding`, `operatorClipEvenOdd`, `processForm` skip such a path |
| 49 | Path after a painting that failed, for example by a wrong pattern | The path is gone | It is added to the next path | Yes | `operatorPath...` clear the path only after a success |

#### Patterns

| # | Defect | Expected | Drawn today | Old | Where |
| --- | --- | --- | --- | --- | --- |
| 50 | **Radial shading with a common center** of both circles, without `/Extend` | The gradient | **Nothing**; with `/Extend` only one color | No | `PDFRadialShading::createMesh` computes the parameter from the distance of the centers |
| 51 | Radial shading with different radii: `60 100 0 100 100 80` | Middle of the gradient 0.50 | 0.81 | No | The same: the radius is taken by the length of the line in the plane (distance, radius), not by the parameter |
| 52 | Radial shading, the end circle smaller than the start one, `/Extend [false true]` | Nothing outside of the start circle | Everything is painted | No | The same |
| 53 | Axial or radial shading under a matrix that skews or has different scales | An ellipse, slanted lines of equal color | A circle, always perpendicular lines | Yes | The geometry is computed in the device space. It belongs to the space of the pattern |
| 54 | Axial shading with both points equal and `/Extend` | Nothing (ISO 32000-2, Table 79; the same for two zero radii, Table 80) | Everything is painted | Yes | `PDFAxialShading` |
| 55 | Tiling pattern after `40 w [5 5] 0 d` (PR 4.6.2) | The cell starts with the graphics state of the beginning of its parent content | It inherits the line width, the dash and all other parameters of the painted object | Yes | `processTillingPatternPainting` resets only the colors |

#### Less important or not certain

- **Text rendering mode 3 with a Type 3 font:** by PR 5.2.5 the mode has no effect on Type 3 fonts, today the text is not drawn. Look at other viewers first: a scan with a hidden Type 3 text would get a visible one.
- **`cm` with a matrix that has no inverse** is refused and the content is drawn by the previous matrix. PR 4.2.3 calls it unpredictable; nothing or a line would be better.
- **Seams between the cells of a tiling pattern:** when the edge of a cell is not on a pixel, the background is visible through it (up to 0.5). The new renderer has to draw a cell without the smoothed clip where the cells touch.
- **Small images are smoothed** when enlarged, also without `/Interpolate`. The old renderer does not smooth them. One rule for both engines is needed, else the tiles of the second pass differ.
- **Neutral colors of CalGray and Lab have a tint** of up to 5 % (white D65 gives 1.00, 0.98, 0.96 by LittleCMS): the white point is not adapted. Not examined further.
- **The system *Generic* of colors** has no transfer function of sRGB, so all CIE-based colors are too dark (Lab 50: 0.18 in place of 0.47). It is not the default.
- **Read only, not run:** `PDFBLPaintEngine::drawLines` returns after the first clipped line and strokes the outline of the line once more; `drawTiledPixmap` ignores the clip. The content of pages does not use them, tools and annotations may.
- `PDFMesh::paint` returns before painting `/Background`, when the shading has no triangles.

Missing by design, solved by the second pass: soft masks, the four nonseparable blend modes, a blend mode of a group (it is applied to each object), blend modes inside of an isolated group, `B` and patterns with an alpha.

**Correct in both engines:** fills with an alpha, both fill rules, nested and restored clips by rectangles, all 11 separable blend modes, all functions, `/Decode`, Indexed, color key, explicit and soft masks of images with a different resolution, 1 to 16 bits, inline images, mirrored and rotated images, forms with a matrix, rotated pages, a media box with an offset, rotated and nested tiling patterns, meshes of type 4 to 7, spacing, scaling, rise and clip of text, layers.

### Wrong or missing, only read in the code

To be confirmed by a test first:

- The colors of a group are converted into its parent by the rendering intent of the **parent**. PR 7.6.4 requires the intent in effect at the `Do` of the group.
- The luminosity of a soft mask always uses the weights 0.30, 0.59 and 0.11. For a CIE-based group it has to be the Y of CIE XYZ (PR 7.4.2).
- A DeviceN color with a colorant that has no channel (over the limit of 26 spot inks) loses this colorant. The whole color has to go through the alternate space.
- A soft mask of an image is resized to the size of the image, so a detailed mask over a coarse image loses its detail. When an image is scaled down, its colors are averaged without their alpha.
- Images are smoothed when scaled down only with `/Interpolate true` and an exact aspect ratio; other scans are drawn with missing pixels.
- `/Matte` of an Indexed image is ignored.
- DeviceGray is converted to CMYK through the color profiles. PR 6.2.2 gives `K = 1 - gray` only, and the patches 3.0 and 23.0 of the Ghent suite expect it.
- `/BM` of a printed annotation is not used by `processPrintedAnnotation`.
- `PDFFlatArray::get<index>()` returns the item at `size()`, and `resize` to a smaller and then a larger size leaves old values ([pdfflatarray.h](../Pdf4QtLibCore/sources/pdfflatarray.h)).
- JPEG 2000 images with fewer than 8 bits: the samples are only shifted to 8 bits, so white of a 1-bit image is 128 in place of 255 (found 2026-12-28). *Fixed 2026-12-30: the largest sample of any depth is the largest one in 8 or 16 bits; more than 8 bits are kept.*
- JPEG 2000 image masks are always refused, because the samples are converted to 8 bits first. ISO 32000-2, Table 87 expects them. *Fixed 2026-12-30.*

### Ghent Output Suite 5.0

A set of 51 patches of the Ghent Workgroup for PDF/X. Each patch shows its own error: a cross appears, or the picture differs from a reference beside it. It is on the development machine in `E:/Programming/PDF/testing/REndering`. It is not made of common documents, it is hard on purpose. It served to find the defects; the tests do not use it.

All patches were drawn by the present *Output Preview* on 2026-12-27 and judged by eye at 420 to 760 px. Thin lines around a cross are allowed by the suite.

| Patches | Result today | Cause |
| --- | --- | --- |
| 18.0, 18.4 (16-bit images) | Wrong colors, large spots | Defect 26. Correct with clamping, checked |
| 16.8 to 16.11 (soft masks of shapes and text) | Inner shadow and satin are missing, glows, bevel and feather are weaker | Defect 27; in part of the patches also defect 26 |
| 16.1 ICC (Hue, Saturation), 16.2 (Saturation) | Cross | Defects 17 and 18 |
| 16.4 (Luminosity) | Cross | Defect 18 probably |
| 3.0 (gray over a spot ink), 23.0 (DeviceGray) | Cross | Conversion of DeviceGray, probably |
| 17.3 (JBIG2, black) | Cross of another black | Not known; the conversion of DeviceGray is possible |
| 17.2 (JPEG 2000 with a profile), 22.1 (output intent) | Cross | Not known |
| 1.0 (overprint of a shading) | A trace of a cross | Not known |
| The others | No error seen at this size | |

## 2. What the model requires

The checklist of the implementation. Each row needs at least one test with values computed from the specification.

| Topic | Rule | PR |
| --- | --- | --- |
| Element | One painted object is one element of its group. Its own parts are never composited with each other: a path crossing itself, an overlap of a shading, `B` | 7.5.1, 7.6.3 |
| Shape and opacity | The alpha alone is not enough: a knockout group needs the shape too. The coverage of smoothed edges and the clip are shape | 7.2.6, 4.4.3 |
| `AIS` | The constant alpha and the soft mask are shape if true, opacity if false | 7.5.3 |
| Isolated group | Starts with a transparent backdrop | 7.3.4 |
| Non-isolated group | Its elements blend with the backdrop of the group, but the backdrop is not a part of the result | 7.3.3 |
| Knockout group | Each element is composited with the initial backdrop of the group. A non-isolated group inside of it gets the initial backdrop of the outer one | 7.3.5 |
| Page group | Always isolated when the page is drawn on paper; the paper is added at the end | 7.3.6 |
| Group as an element | Uses `ca`, `BM`, `SMask`, `AIS` and the clip of the moment of `Do`; inside, `BM` is Normal, `CA` and `ca` are 1 and `SMask` is None | 7.5.5 |
| Blending space | Only an isolated group may have its own `/CS`; else it is inherited. Pattern, Indexed, Separation, DeviceN and Lab are refused | 7.2.3, 7.6.1 |
| Graphics state in a group | `Do` of a group resets only the blend mode, both alphas and the soft mask. Everything else is inherited, also the overprint and `AIS` | ISO 11.6.6 |
| Subtractive colors | Complemented before and after the blend function | 7.2.3 |
| Soft mask | Alpha or luminosity of a group computed with `BM` Normal, alpha 1 and no mask, `/BC`, `/TR` clamped to 0 - 1, a constant value outside of the group, **the matrix of the moment of `gs`**, no spot inks | 7.4, 7.5.4 |
| Image masks | `/SMask` replaces `/Mask`, and both replace the soft mask of the graphics state. `/Matte` is removed before the conversion of the color | 7.5.3, 7.5.4 |
| Text knockout | `TK` true: the text object is a non-isolated knockout group; the glyphs carry the parameters, the group is painted with Normal and 1 | 5.2.7 |
| `B` and text modes 2, 6 | Overprint and equal alphas: a non-knockout group painted with alpha 1, then composited with the alpha and the blend mode. Else a knockout group | 7.6.3 |
| Tiling pattern | An implicit non-isolated, non-knockout group with initial parameters. All cells together are one group | 7.5.6 |
| Shading pattern | An implicit non-isolated knockout group; `/Background` first, not for `sh` | 7.5.3, 7.5.6 |
| Spot inks | Every object paints all inks, those not specified with tint 0. A blend mode that is not separable and white-preserving is replaced by Normal for them | 7.6.2, 7.6.3 |
| Overprint | Only elementary objects, never a group. `OPM 1` only for a color given directly in DeviceCMYK in a group of CMYK, not for images and shadings. With another blend mode an implicit group | 7.6.3 |
| Conversions | By the rendering intent of the object, or of the group at its `Do`; the page group by the default intent of the page | 7.6.4 |

### Where ISO 32000-2 differs from PR

Found by the author of the reference compositor (2026-12-27). ISO wins:

| Topic | ISO 32000-2 | Clause |
| --- | --- | --- |
| Limits of two blend modes | ColorDodge of the backdrop 0 and the source 1 is 0, ColorBurn of the backdrop 1 and the source 0 is 1 | Table 134 |
| Luminosity of DeviceCMYK | `1 - min(1, 0.30 C + 0.59 M + 0.11 Y + K)`, not a product with `1 - K` | 11.5.3, 10.4.2.3 |
| Overprint group of `B` | Only when both `OP` and `op` are on | 11.7.4.4 |
| Group with an ICC profile of CMYK | DeviceCMYK and the inks Cyan to Black mean this space, the rules of overprint stay. A device space takes the nearest CIE-based space of an outer group with the same number of components | 11.7.2 |
| `OPM 1` | Not for images and shadings. It applies in every blending space of CMYK, not only in DeviceCMYK. The table of the overprint is Table 146 | 8.6.7 |
| Nonseparable modes in a gray space | Through RGB | 11.3.5.3 |
| Shading pattern | Takes the state of the content stream where it is set | 11.6.7 |

Open questions of the text and how they are read (R1 to R8) are in [rastertestreference.h](../UnitTests/rastertestreference.h).

Halftones, transfer functions, black generation and undercolor removal stay out, as now ([NOTES.txt](../NOTES.txt)).

## 3. The compositing formulas to implement

The general formulas (PR 7.3.7) keep the color of the group **mixed with the backdrop**, divide by the alpha after each object and remove the backdrop at the end of the group. This costs a copy of the backdrop, a division for each channel and a loss of precision for a small alpha.

It is enough to keep the color of the group **without the backdrop, multiplied by the alpha of the group**. The formulas below were derived from PR 7.3.7:

```
G    color of the group times its alpha, without the backdrop, starts at 0
a    alpha of the group, starts at 0
f    shape of the group, starts at 0, needed only inside of a knockout group
P0   color times alpha of the initial backdrop, a0 its alpha (both 0 in an isolated group)

fs   source shape of the element  = object shape * mask shape * constant shape
as   source alpha of the element  = object alpha * masks * constants
Cs   its color, B its blend function

backdrop:   non-knockout   Pb = G + (1 - a) * P0     ab = a0 + a - a0 * a
            knockout       Pb = P0                   ab = a0

S  = (1 - ab) * Cs + ab * B(Pb / ab, Cs)             for Normal simply S = Cs

non-knockout:   G = (1 - as) * G + as * S            a = (1 - as) * a + as
knockout:       G = (1 - fs) * G + as * S            a = (1 - fs) * a + as
both:           f = f + fs - f * fs

result of the group as an element:   object alpha = a, object shape = f, object alpha * color = G
```

Consequences:

- **The backdrop is needed only by a blend function other than Normal** (and by overprint). It is then read from the parent, which does not change while its child is drawn. Nothing is copied at the beginning of a group and nothing is removed at its end.
- **A group is painted into its parent without a division** if its blend mode is Normal and both have the same color space.
- `ab * B(...)` can be written without the division for Normal, Multiply and Screen.
- The planes are stored so that *not painted* is zero: tints as they are, additive components as the complement. A plane of an ink that nobody has painted needs no memory.

Checked numerically against PR 7.3.7: 200,000 random trees of nested isolated, non-isolated, knockout and non-knockout groups with fractional shapes and alphas and six blend functions; the largest difference was 1.3e-13 in double precision.

## 4. Exact shortcuts

Each of them gives the same result as the full computation, except for rounding. The rows marked * were also checked numerically.

| Situation | What can be done |
| --- | --- |
| Text object, all glyphs painted by the same paint, any alpha, blend mode and mask * | One object whose shape is the union of the glyphs. No group. **Not** with `AIS` true and an alpha or a mask under 1: there two overlapping glyphs with `ca 0.5` have the alpha 0.75, the union 0.5 |
| Text object with more colors, but only Normal, opacity 1 (also of the sources of the colors), no opacity mask and no overprint * | The glyphs are painted directly, no group. Knockout makes no difference here. **Not** where glyphs overlap under a partial coverage of the clip: two glyphs at a clip edge with the coverage 0.5 would have 0.75 in place of 0.5 |
| Other text objects | A knockout group, only in the area of the text |
| `B` as a knockout group * | One formula with the coverage of the fill `f1` and of the stroke `f2`, `S` from the backdrop before the object: `a = (1 - f2) * f1 * q1 + f2 * q2`, `G = (1 - f2) * f1 * q1 * S1 + f2 * q2 * S2`. No group. It also stands for `B` with overprint and equal alphas (the group of ISO 11.7.4.4), but only with Normal, without `AIS`, and if the color of the stroke has no opacity of its own (`/SMask` of an image, a tiling pattern): the fill is visible through such a stroke in the non-knockout group, `1 - (1 - q1) * (1 - q2)` in place of `q2`. Else that group is needed |
| Overprint with another blend mode than Normal * | The unpainted ink uses the additive source `(1 - ab) + ab * Cb` and the normal formula. No group |
| Non-isolated group, same knockout as its parent, painted with Normal, 1 and no mask | It is dissolved, its elements belong to the parent (PR 7.3.3) |
| Non-isolated group whose elements use only Normal without overprint * | It is computed as an isolated one, no backdrop is read |
| Isolated or non-isolated group whose elements use only Normal, same color space and knockout as the parent, painted with Normal, 1 and no mask * | It is dissolved. Common in files of office and drawing programs |
| Knockout group whose elements use only Normal and opacity 1, painted in the same way * | It is dissolved. The opacity of `/SMask` of an image counts, unless `AIS` makes it a part of the shape. The alpha of a tiling pattern counts always: it is the object alpha of a group (11.6.7), never a shape |
| Group with a single element of the mode Normal, no knockout, same color space, painted with any alpha and blend mode * | The element is painted directly with the product of the alphas and the blend mode of the group. Both alphas need the same `AIS`, and an isolated group no overprint. It does not hold for `B` painted by a mode other than Normal, nor for `B` or a run of glyphs with `AIS` and an alpha or a mask on the group |
| Tiling pattern whose cell uses only Normal | The cell is computed once and repeated (PR 7.5.6) |
| Shape plane | Only when some group above is a knockout group |
| *Uses only Normal* in the rows above | Holds for the elements of nested non-isolated groups too |
| Overprint and active inks | Decided once for each ink of an object. The mask of active colors of each pixel is not needed any more |
| Tile fully covered by an opaque object, Normal, no overprint | Everything under it in the same group is skipped |

## 5. Architecture

Three phases. Only the first one reads the content of the document.

```
content stream -> [1 record] -> scene -> [2 prepare] -> draw list -> [3 draw tiles] -> sink
                   one thread   immutable  one thread    immutable    all threads
```

The names of the classes are proposals.

### 5.1 Recording: `PDFRasterSceneRecorder`

A descendant of `PDFPageContentProcessor` that draws nothing and creates `PDFRasterScene`, an immutable description of the page independent of the resolution:

- **Items:** fill, stroke, fill and stroke, run of glyphs, image, stencil mask, shading, pattern, group. Each has its geometry, matrix, paint in the original color space, alphas, blend mode, `AIS`, overprint, rendering intent and the numbers of its clip and soft mask.
- **Groups** form a tree. Forms without `/Group` leave no trace in it.
- **Clips** form a tree too: a node is a path, a fill rule and a parent. A new clip never changes an old one, and *everything is clipped* is a value of its own.
- **Soft masks** are scenes of their own with the matrix of the moment of `gs`. The same mask under the same matrix is one object.
- **Geometry** is plain data, as `PDFGlyphOutline`. `QPainterPath` does not leave the recording ([arch/conventions.md](../arch/conventions.md)).

The scene can be kept and drawn again at another zoom without reading the content stream. The content processor needs new hooks: the whole tiling pattern as one call, the beginning and the end of a combined fill and stroke with patterns, and a soft mask together with its matrix.

### 5.2 Preparation: `PDFRasterDrawList`

For one scene, matrix, output size and set of inks:

- Applies the shortcuts of [chapter 4](#4-exact-shortcuts) and removes invisible items.
- Creates the strokes and flattens the paths to edges in device coordinates with their bounding boxes.
- Converts each constant color into the space of its group once, and decides for each ink: paint, keep, or erase.
- Marks what each group really needs: backdrop, shape, own color space.
- Sorts the items into tiles.
- Decides the class of the page and of each tile ([5.8](#58-classes-of-pages-and-tiles)).

### 5.3 Drawing: `PDFTileRenderer`

The page is divided into tiles (128 or 256 px, to be measured). One tile is drawn by one thread from the beginning to the end, with its own small stack of buffers:

- The buffers have the size of a tile, never of a page, and are reused from tile to tile.
- A buffer is a set of separate planes, one per component, by rows, aligned as described in [5.4](#54-the-library-pdf4qtgraphicskernel). The kernels then work with whole rows of floats.
- A plane exists only when somebody paints into it. A page with 20 spot inks pays only for those used in the tile.
- The blend mode, the overprint and the kind of the group are chosen before the loop over the pixels, by the choice of the kernel.
- 32-bit floats; PR 7.6.1 advises as much precision as possible.

**A part of a page** is a set of tiles. The result must not depend on the size of the tiles, on their order, on the number of threads or on the drawn part: all coordinates are absolute, no rounding relative to a tile. This is tested for identical bits.

### 5.4 The library `Pdf4QtGraphicsKernel`

All loops over pixels where the speed matters are in one new shared library. It is a part of the program, not a tool for tests: `Pdf4QtLibCore` links it and it is installed in every package. It contains **one implementation in plain C++, without intrinsics and assembler**. The compiler vectorizes it, and it is compiled several times, once for each instruction set. The best set for the processor is chosen when the program runs.

#### Structure

| File | Content |
| --- | --- |
| `pdfgraphicskernel.h` | The interface, only declarations: a table of function pointers (`PDFGraphicsKernelTable`), `PDFGraphicsKernel::get()` with the chosen table, the list of the supported sets |
| `pdfgraphicskernel.cpp` | Detection of the processor and the choice. Compiled for the basic processor |
| `pdfgraphicskernel_impl.cpp` | The kernels with all their helpers. The only file that is compiled several times, each time as an object library with other flags and another name of the class |
| `CMakeLists.txt` | One function that adds a variant |

- The library depends on nothing, not even on Qt. It is below `Pdf4QtLibCore` in [arch/layering.md](../arch/layering.md) and is also built with `PDF4QT_BUILD_ONLY_CORE_LIBRARY`.
- The interface has only pointers, numbers and plain structures. A kernel works on a part of a row, so one call through a pointer costs nothing compared to its work.
- **Inside:** compositing for all blend modes and kinds of groups; union and multiplication of masks; filling of planes; dividing and multiplying by the alpha; conversions between floats, 8 and 16 bits; reducing and sampling of images; tables and matrices of colors; sums of inks.
- **Outside:** walking along the edges of paths, the management of tiles, LittleCMS. They cannot be vectorized in this way.
- Other parts of the program can use the library later. That is not a part of this task.

#### Instruction sets

| Set | MSVC | GCC, Clang | Condition at run time |
| --- | --- | --- | --- |
| SSE2 | default | `-march=x86-64` | None, every x64 processor has it |
| AVX2 | `/arch:AVX2` | `-march=x86-64-v3` | AVX2, FMA, BMI1, BMI2, LZCNT, F16C and MOVBE, and the system saves the YMM registers |
| AVX-512 | `/arch:AVX512` | `-march=x86-64-v4 -mprefer-vector-width=512` | F, CD, BW, DQ and VL, and the system saves the ZMM registers |
| NEON | default for ARM64 | default for ARM64 | None, every ARM64 processor has it |
| Scalar | vectorization off | `-fno-tree-vectorize` (Clang `-fno-vectorize -fno-slp-vectorize`) | Only for tests |

- The choice is made once, at the first use, safely for threads. The detection uses `CPUID` and `XGETBV`; this is the only place with compiler built-ins.
- The default is the widest supported set, AVX-512 included (owner 2026-12-27): it is the same source with other flags. It is not always faster: on the Ryzen 9 7950X it is about as fast as AVX2 for the simple kernels. The [benchmark](#benchmark) shows whether some processors should get AVX2.
- The variable `PDF4QT_GRAPHICS_KERNEL` (`sse2`, `avx2`, `avx512`) forces a supported set, for tests and for the search of problems. The chosen set is written to the log.
- **All sets give the same bits.** Only basic operations are used and joining of a multiplication and an addition is off, so the picture does not depend on the processor.

#### Build

- `-O3` for GCC and Clang, `/O2` for MSVC, and always `-ffp-contract=off -fno-math-errno`. Without the first flag GCC gave other bits, without the second one it does not vectorize `sqrt`. No `-ffast-math` and no `/fp:fast`.
- The precompiled header is off for the kernels, it was made with other flags.

#### No mixing of the instruction sets

**This is the main risk of the library.** If code for AVX2 or AVX-512 gets into a function that runs on every processor, the program crashes on older computers only, and the development machine never shows it. There are two ways how it happens, and both have to be closed and checked.

**Link-time optimization must be off** (owner 2026-12-27). The compiler would otherwise generate the code only when linking and could inline and merge functions of different sets.

- For the whole target and all variants: `INTERPROCEDURAL_OPTIMIZATION OFF`, also for each configuration (`..._RELEASE`, `..._RELWITHDEBINFO`), so that a global setting does not turn it on.
- Explicitly in the flags too: `/GL-` for the compiler and `/LTCG:OFF` for the linker of MSVC, `-fno-lto` for both of GCC and Clang. The project does not use link-time optimization today, but Linux distributions add `-flto` to the flags from outside. Our flag has to stand after theirs; the last one wins, checked with GCC and MSVC.
- The library stays a shared library, so the optimization of other libraries never sees the kernels.

**No function may be shared between the variants.** An inline function or a template from a header (also of the standard library) is compiled in each variant and the linker keeps one copy for all. This happens without link-time optimization too. Reproduced with GCC: the basic code called a template that the linker had taken from the AVX2 file.

- **No code in the headers of the library** (owner 2026-12-27): only declarations of functions, enumerations and structures of plain data. No inline function, no template, no function defined inside of a class, no default value of a member that needs a constructor. All code is in the `.cpp` files.
- `pdfgraphicskernel_impl.cpp` includes only `pdfgraphicskernel.h`, no header of the standard library.
- Every helper is a private static function of the class of the variant, defined in this file, and the name of the class contains the set.
- MSVC: `/OPT:NOICF` for this library, so that the linker does not merge equal functions and the check can tell them apart.

**Checks, part of the gate below; a failure stops the build of a package:**

1. No object contains code for link-time optimization: `dumpbin /headers` must not say `ANONYMOUS OBJECT`, `readelf -S` must not list `.gnu.lto_` sections, an object of Clang must not be LLVM bitcode.
2. No object of a variant defines a shared (COMDAT, weak) function, and every defined name contains the name of the set.
3. The **finished library** is disassembled, not only the objects: AVX instructions (`v...`, registers `ymm`, `zmm`) are only in functions of the AVX2 and AVX-512 classes. The detection and the SSE2 class contain none.
4. The tests run once on an emulated old processor (`qemu-x86_64 -cpu Nehalem` in the Linux workflow). A forbidden instruction ends the program there. The same is done for a processor with AVX2 and without AVX-512.
5. The header is compiled alone for each set, and the object must not contain any function. This finds code that was added to the header later.
6. The script is tested on bad examples: an object compiled with `/GL` or `-flto`, and two variants with a shared template. It has to refuse them.

#### How to write a kernel

1. **One simple loop** over one row with an `int` index. Everything that is the same for the row is decided before it.
2. **Pointers with `PDF4QT_RESTRICT`** (`__restrict` in all three compilers; C++ has no `restrict`). It promises that the memory of the parameters does not overlap. A plane that is read and written is therefore passed once. A broken promise gives wrong pixels, so debug builds check it by assertions.
3. **No conditions in the loop:** no `if`, `continue`, `break`, no `? :` between computed expressions, no calls of functions that are not inline. The only allowed selection is the minimum and the maximum by two own helpers, `a < b ? a : b` and `a > b ? a : b`. `std::min` was not vectorized by MSVC for SSE2.
4. **A function in parts is written as a sum of clamped parts.** All blend modes can be written so:

```
min, max      the helpers;  e = 0.000001
HardLight     ab * B = Pb * min(2 * Cs, 1) + max(2 * Cs - 1, 0) * (ab - Pb)
ColorDodge    ab * B = min(Pb / max(1 - Cs, e), ab)
ColorBurn     ab * B = max(ab - (ab - Pb) / max(Cs, e), 0)
SoftLight     B = Cb + min(2 * Cs - 1, 0) * Cb * (1 - Cb) + max(2 * Cs - 1, 0) * (D - Cb)
              D = ((16 * x - 12) * x + 4) * x + sqrt(max(Cb, 0.25)) - 0.5,   x = min(Cb, 0.25)
SetSat(C, s)  each component: (C - min(C)) * s / max(max(C) - min(C), e),   no sorting
```

   ColorDodge, ColorBurn and SetSat divide a difference by a small number, so one unit of rounding became 6 to 12 % of the range. The kernels therefore have a dead zone: a difference under one step of 16 bits is zero, from two steps on it is exact.

5. **Division only by a guarded value** (`max(x, e)`), so no pixel is infinite or not a number.
6. **Separate planes**, never pixels with interleaved components. Interleaved input and output is converted by its own kernel.
7. **Constants and indices in the type of the data:** `1.0f`, never `1.0`; no conversion to `double` in the loop.
8. **A sum** (*Ink Coverage*) is vectorized only when it is written as 16 partial sums that are added at the end.

#### Alignment in memory

An AVX-512 register is as long as a cache line (64 bytes). When the data are not aligned, every access touches two lines. In the prototype this alone made AVX-512 up to 3.6 times slower, slower than AVX2.

- **Every plane starts at a multiple of 64 bytes, and the length of a row in memory is a multiple of 64 bytes** (16 floats). This holds for all planes: colors, alpha, shape, coverage, masks, and also for those of 8 and 16 bits.
- **Every kernel starts at an aligned pixel.** A span from the rasterizer is extended on both sides to a multiple of 16 pixels, with the coverage 0 in the added pixels. By the formulas they do not change.
- **Every kernel gets a length that is a multiple of 16.** The rows of the tiles at the edge of the page have the full length too; the pixels outside of the page are valid memory, are initialized and never leave the tile. The remainder loop, which the compiler adds, is then never executed.
- **Allocation:** one aligned block for each thread, `operator new(size, std::align_val_t(64))`, divided into planes. `std::vector<float>` and `QImage` do not guarantee 64 bytes, so they must not hold planes. One small class owns the block; no other code allocates planes.
- **Results:** a finished tile is written to a row that is aligned to 64 bytes too. Two threads then never write to one cache line.
- **Size of the tile:** the planes used at once should fit the L2 cache of one core. For CMYK with alpha it is 320 KB at 128 x 128 px, but 1.3 MB at 256 x 256 px. Measure also whether shifting the planes against each other by a few cache lines helps, because planes at distances of 4 KB share the same place in the L1 cache.
- Debug builds check the alignment and the length at the beginning of each kernel. `std::assume_aligned` only where it is measurably faster, because a wrong promise crashes.

#### How to verify that the instructions are really there

The compiler may stop vectorizing after a small change and says nothing. Therefore there are three checks. The first two are a gate in `UnitTests/` (a script as [nested_event_loops.py](../UnitTests/nested_event_loops.py)) that runs in the tests on Windows and Linux.

1. **Report of the compiler:** the file with the kernels is compiled with `/Qvec-report:2` (MSVC), `-fopt-info-vec-missed` (GCC) or `-Rpass-missed=loop-vectorize` (Clang). The loop of each kernel has to be reported as vectorized; the report also tells the line and the reason.
2. **Machine code:** `dumpbin /disasm` or `objdump -d` of the object of each variant. For each kernel in the list of the script:
   - it contains packed arithmetic with the right registers: `mulps xmm` for SSE2, `vmulps ymm` for AVX2, `vmulps zmm` for AVX-512, `fmul v.4s` for NEON; scalar instructions (`mulss`) are allowed only in the remainder loop;
   - no joined multiplication and addition (`vfmadd`), no call of another function;
   - the checks of [mixing of the sets](#no-mixing-of-the-instruction-sets).

   Two bad kernels, one with `continue` and one with a call, are compiled for the test only. The script has to refuse them, else it checks nothing.
3. **Run:** every set that the processor supports gives the same bits as the scalar one, for random rows and for the limit values 0 and 1. The benchmark reports the speed of each kernel and set against the scalar one.

#### Measured on a prototype

Time per pixel in nanoseconds, rows of 256 pixels, MSVC, Ryzen 9 7950X, 2026-12-27, one component (Hue all three). All variants of MSVC, Clang and GCC gave identical bits, and the packed instructions were confirmed in the machine code of SSE2, AVX2, AVX-512 and NEON (NEON was only compiled, not run).

| Kernel | With conditions, SSE2 | By these rules, SSE2 | AVX2 | AVX-512, aligned | AVX-512, not aligned |
| --- | --- | --- | --- | --- | --- |
| Normal | - | 0.14 | 0.11 | 0.11 | 0.40 |
| Multiply | - | 0.17 | 0.15 | 0.15 | 0.24 |
| HardLight | 1.48 | 0.26 | 0.16 | 0.15 | 0.27 |
| ColorBurn | 1.02 | 0.25 | 0.16 | 0.15 | 0.30 |
| SoftLight | 6.38 | 0.74 | 0.37 | 0.28 | 0.50 |
| Hue | 2.39 | 0.69 | 0.37 | 0.33 | 0.97 |

- `__restrict` alone made the simple kernels 1.4 to 2.9 times faster in short rows, but it did not help the loops with conditions. MSVC did not vectorize them at all.
- The simple kernels are limited by the memory here, not by the computing. This is why the size of the tile matters.

### 5.5 Memory

| | Today | New |
| --- | --- | --- |
| One plane | The whole page, about 47 MB at 4096 x 2896 | One tile, 256 KB at 256 x 256 |
| One level of groups in CMYK | About 1 GB | About 1.3 MB per thread, 1.5 MB with shape |
| Example: 3 levels of groups | About 3 GB, one thread | About 150 MB, 32 threads, with 4 working planes each |
| Spot ink | A channel in every bitmap | A plane only in the tiles where it is used |

One budget covers the scene, the buffers of the tiles, the decoded images and the pattern cells. When it does not suffice, first the number of threads is reduced, then the page ends with a rendering error. Nothing is allocated over it. This fixes item 59 of [SECURITY_TODO.md](SECURITY_TODO.md).

### 5.6 Threads

- Tiles are started by `PDFExecutionPolicy` in the scope `Content`. *Ink Coverage* with many pages keeps the scope `Page`, and the policy decides whether the tiles are parallel too.
- **A task that draws a tile never starts another parallel section** in the same pool, because waiting inside of the pool can block it. Soft masks and patterns of a tile are drawn by the same thread.
- The draw list is read only. Shared caches of images and pattern cells are the only data with locks. The transformations of `PDFLittleCMS` can be shared, they are created without the cache of LittleCMS.
- The cancellation is checked before each tile and in long items. The progress goes through `PDFProgressSink`.
- Visible tiles go first, so the canvas can show a page before it is complete.

### 5.7 The parts

- **Coverage:** an own scanline rasterizer that computes the coverage of the area of the pixel from the edges, for the nonzero and the even-odd rule. It has to give the same value for every division into tiles. Thin shapes have the minimal widths of `PDFDeviceGeometry` ([arch/rendering.md](../arch/rendering.md#lines-and-areas-in-pixels)): one device pixel only for the line width 0, for the others 0.1 pixel, so they do not disappear and a dense table on a small page does not become black.
- **Clip:** each node is first a rectangle test: the tile is outside, fully inside, or partly inside. Only the last case creates a mask, which stays valid for the following items with the same clip. How clips are combined is in [Intersection of shapes](#intersection-of-shapes). The clip in effect at the `Do` of a group is applied once to the whole group, not to each of its objects, so its smoothed edge is not doubled.
- **Soft masks:** the scene of the mask is drawn only for the current tile and is kept for the following items of the tile. Outside of the group the value is constant. `/TR` is computed exactly, an equal value once.
- **Images:** reduced first, then converted: only the drawn pixels go through the color management. See [Images](#images).
- **Shadings:** the function is computed exactly for each pixel, without a table of colors (owner 2026-12-29, 2026-12-30); an equal parameter is computed once. Meshes and patches are divided in the tile, see [Meshes and patches](#meshes-and-patches).
- **Tiling patterns:** a repeated cell, if it uses only Normal; else all cells are drawn into one group.
- **Color:** a change of the space of a tile converts only covered pixels, by rows, and a run of equal pixels only once. The constant colors do not use `PDFColor`, which allocates memory for more than 4 components, but one continuous array.

#### Intersection of shapes

Shapes are intersected by the **own sweep** of [pdfrasterresolver.h](../Pdf4QtLibCore/sources/pdfrasterresolver.h) (owner 2026-12-29), the same one that normalizes the outlines. Clipper2, chosen on 2026-12-27, does not end for some pairs of shapes with nearly coincident edges and gives a wrong area for others ([SECURITY_TODO.md](SECURITY_TODO.md), item 129). It stays in `PDFPathBoolean` for the other parts of the project and as a second oracle in the tests. `QPainterPath::intersected` is slower than both and not reliable for edges that almost coincide.

- **One pass for two outlines:** each outline has its own winding number and its own fill rule, inside is what is inside of both. The operands need not be normalized. The result has the winding numbers 0 and 1, so it is an operand of the next clip.
- **Precision:** there is no grid. Every part of an edge keeps its original line, so its new end has the same error after any number of operations: at most 11 units in the last place of the largest coordinate, 10^-11 px on a page 4096 px high. The area of ten nested clips is exact up to 1e-9 square pixels in the tests.
- **Nearly coincident edges**, whose order differs only by this rounding, are not exchanged. Without this rule each of the nested clips would cut them again, and the number of the edges would double by each pair of clips. The comment of the class has the proof of the bound.
- **It always ends:** every band is lower than the last one, every exchange of two edges removes one inversion of their order. The steps and the crossings have limits, never the time. The comment of the class has the whole reason.
- **Nested clips** are intersected once for each node of the tree, during the [preparation](#52-preparation-pdfrasterdrawlist), not for each object or tile. A tile then needs one mask in place of one for each level. A clip is prepared by its first visible object, the same path in the same clip only once. The product of masks that cannot be intersected is remembered in the tile, so clips nested in each other compute each mask once.
- **An edge shared by two shapes** is the second reason. Multiplied masks give 0.5 x 0.5 = 0.25 on a pixel covered by one half, the intersection gives the correct 0.5. A picture or a fill clipped by its own outline is common, so an object is intersected with its clip too.
- **A rectangle** parallel to the axes cuts the edges of the other shape directly.
- **Limits of an intersection:** the coverages of two shapes are multiplied, when they have over 32,768 edges together, over 147,456 + 4 n crossings, over 2^22 + 128 n steps (an edge crossed by the line in one band), a result with over two edges for each allowed crossing, or when all the intersections of the page together needed more than 2^26 units of work (about 0.7 s; a unit is about 10 ns and is computed from the numbers of the edges, steps and crossings).
- **Limits of the clips of a page:** over 2^26 units of the normalization, or 128 MB of normalized outlines, the outlines are normalized only by cells when they are drawn, with the same result. Over 2^28 units or 512 MB of all outlines, nodes and masks nothing is kept: a path of at most 4096 points is prepared again in each tile, a larger one is replaced by its box. Over 1 GB a clip has only the area of its parent. The 33rd multiplied mask of one clip is replaced by its box too. An error says that a clip was simplified.
- All the limits depend only on the scene, never on the time, on the tile or on the drawn part. The preparation can be canceled at each clip and each 256 glyphs, the drawing at each mask and each glyph of a text clip.
- **Text as a clip** needs no operation with shapes: each glyph is rasterized alone and the coverages are united by `1 - (1 - a)(1 - b)`. A run of text painted in a clip is multiplied by the mask of the clip: a glyph seldom has a common edge with it, and the glyphs of a run are one object.
- **A shape much larger than the page** is cut by the rectangle of the whole page first, never by the drawn part.

Measured on 2026-12-29 in Release (Ryzen 9 7950X, one thread, the best of five runs):

| Two shapes, edges together | 1,024 | 4,096 | 32,768 |
| --- | --- | --- | --- |
| Ellipses | 0.09 ms | 0.30 ms | 3.1 ms |
| Closed waves with many crossings | 0.6 ms | 5.9 ms | 66 ms, over the limit |
| Many small circles | 0.1 ms | 0.4 ms | 8.5 ms |
| Two crossed combs (each tooth crosses all the others) | 1.9 ms | 18 ms, over the limit | 23 ms, over the limit |
| High narrow triangles, each with its own top | 2.3 ms | 37 ms | 60 ms, over the limit |

A glyph inside of a clip with 1,000 edges needs 1.4 us, one crossed by it 7 us.

#### Images

Decided with the owner on 2026-12-30. Today the whole image is converted to RGB and then reduced: the scan of the benchmark needs 588 ms of preparation with one thread and 4 to 50 ms of drawing.

- **One shared object of a decoded image,** immutable, with the samples as they are in the document (1 to 16 bits, its own color space) and with its reduced levels. The scene, later also the compiled page, only refers to it. It is released with the last page that uses it. It is a class of its own, independent of the renderer, because the normal page drawing will use it too.
- **Order:** the values of an Indexed image are replaced by the colors of the base space and a color key is evaluated before the reduction. Then the image is reduced or sampled in its own color space, and only the result is converted to the blending space of the group. `/Decode` is linear, so it can be applied after the reduction.
- **An image parallel to the axes** (also turned by 90 degrees or mirrored) is reduced by the exact mean over the area of the pixel. Each tile reads only its part of the source.
- **Levels** (a mipmap) for a large reduction, so its cost does not depend on the size of the image: the first level is a quarter in each direction, each next one again a quarter, together about 6 % more samples. They have 16 bits. An image of 1 bit has a level of an eighth with the number of the black samples, which is exact in one byte. A level is used from a reduction of about eight times (measure the limit) and it is never the result: the mean over the area of the pixel is computed from it. The level is chosen for the whole image, never for a tile. It is created at the first need, in the preparation, and it lives as long as the image.
- **Other matrices:** bilinear sampling, for a reduction from a reduced version.
- **Images of 1 bit** keep one bit for a sample, the black ones are counted by 64 at once.
- **A mask** has its own resolution and levels, it is not resized to the image. `/Matte` needs both at the same place and is removed before the conversion of the color. Colors are averaged by the weight of their alpha.
- **Shortcuts:** 8 bits without `/Decode`, the same color space as the group, an opaque image.
- **Settings of the draw list, off by default:** the darkening of thin strokes of black and white scans (`PDFImageScaling::DEFAULT_INK_GAMMA`), as the check of the print needs exact amounts of ink, and the smoothing of an enlarged image without `/Interpolate`. The two passes of the normal view turn both on, so that the tiles agree with the first pass.
- **An image in a hidden layer** is decoded and converted today and then thrown away: `paintXObjectImage` has to ask `isContentSuppressed` first. Other invisible images (outside of the clip or of the view) are decoded as the others, a special way for them is not worth it.
- **Not done:** decoding of JPEG and JPEG 2000 in a smaller size. The levels do this work for all formats in the same way.
- **Failed allocations are not handled,** as in the whole program. There are only limits against hostile documents.

Later waves: a small cache of decoded images for one version of the document beside the font cache, which holds the last used ones, so an image on more pages is decoded once (there is no list of shared images made in advance, a shared `/Resources` would say that each page uses everything), and parallel decoding in the preparation of a page (step 9); the normal page drawing (step 11).

#### Meshes and patches

Types 4 to 7 (owner 2026-12-28). A patch is mapped **forward**, from its parameters u, v to the page. The old renderer goes the other way: for each pixel it searches u, v by the method of Newton from up to 9 starting points in every patch. That is slow, and on a folded patch it can find a wrong solution or none.

1. The scene keeps only the triangles and patches of the document. Nothing is divided in advance.
2. A tile skips a patch whose control points have a hull outside of the tile. The rest is divided until the distance from the true surface is under a fraction of a pixel, not by an estimate of the curvature.
3. The common edge of two parts and of two patches is divided by a rule that depends only on the edge itself, so both sides get the same points. There is no gap and no overlap, and the result does not depend on the tiles.
4. Inside of a triangle the parameters of the color are interpolated for each pixel. For patches these are u and v, because the color is bilinear in them. Then `/Function` is applied, and then the color is converted. The number of the triangles therefore follows from the shape, not from the color. An Indexed space is converted to its base space before the interpolation (8.7.4.4).
5. The order is that of the specification: the patches as they are in the document, inside of a patch by v and then by u, the later part covers the earlier one (8.7.4.5.7, 8.7.4.5.8).
6. Triangles are thrown away as soon as they are drawn. The memory depends on the tile, not on the shading. The depth of the division and the work of one shading have limits, because `/Decode` can stretch a patch without a bound.

Tests besides those of `UnitTestsRasterShading`: a flat patch against its exact bilinear colors; a curved edge against the exact curve; a folded patch, where the part with the larger v is visible; two patches with a common edge and an alpha, without a line between them; a patch much larger than the page; the same bits for every division into tiles.

The normal page drawing can use the same code later, in place of the list of triangles in the compiled page.

### 5.8 Classes of pages and tiles

Inside of the new renderer, the full computation is used only where it is needed. The scene knows exactly what the page uses.

| Class | Condition | How it is drawn |
| --- | --- | --- |
| Opaque | Only Normal, opacity 1, no masks, no effective overprint, all groups dissolved | Directly over the paper, no alpha and shape planes, objects under an opaque one are skipped |
| Simple alpha | Only Normal, constant alphas or masks, no remaining groups | One set of planes, the short formula of Normal |
| Full | Anything else | The formulas of [chapter 3](#3-the-compositing-formulas-to-implement) |

- The class is decided for the page and **again for each tile**. One transparent logo makes only its own tiles slower.
- These classes matter in *Output Preview* and *Ink Coverage*, which always use the new renderer because of the inks. Elsewhere most of the page does not get here at all, see the next two chapters.

### 5.9 Which page needs this renderer

Two tests, so that a page without transparency pays almost nothing.

**1. Quick test by the resources,** without reading the content (PR 7.6.5 says that the resources are enough). `PDFResourceWalk` goes through the page, its forms, patterns, Type 3 fonts and the appearance streams of the annotations that are drawn. The page is *simple* if there is none of these:

- a blend mode other than Normal and Compatible, `ca` or `CA` under 1, an `/SMask` in a graphics state;
- an image with `/SMask` or `/SMaskInData`;
- `OP` or `op`, when the overprint is simulated (see [Overprint](#overprint)).

A simple page is drawn by the fast engine alone, no scene is recorded. `/Group` alone does not matter. The test may say *perhaps* for a page that uses nothing of it, but never *simple* for a page that needs the new renderer. An incomplete walk (a limit, a cancellation) means *perhaps*.

**2. Exact test by the scene,** only for the pages with *perhaps*. After the shortcuts of [chapter 4](#4-exact-shortcuts) each item is either *fast* or *exact*. The fast engine draws correctly onto white opaque paper:

| Item | Fast engine |
| --- | --- |
| Normal, opacity 1 | Yes |
| Fill or stroke with a constant alpha; an image with its own soft mask or a constant alpha | Yes, when the blending space is the RGB of the output |
| Text with an alpha | Yes, when the areas of its glyphs do not overlap |
| **Multiply** outside of a remaining group, on white paper * | Yes. It covers most highlights and shadows |
| Every other blend mode | No. The paper is not a part of the page group, so an object over an empty place has to keep its color. A painter over white paper differed by 0.2 (Darken) to 1.0 of the range * |
| `B` with an alpha, overlapping glyphs with an alpha, patterns with an alpha | No |
| Overprint, when some other ink lies under the object | No |
| Overprint over an empty place, for example black text on white | Yes, it changes nothing there |
| Soft mask of the graphics state, a remaining group, knockout, a blending space other than the output | No |

The rows marked * were checked numerically.

#### Overprint

In printing, a new object normally removes the inks under it: a blue letter on a yellow area leaves no yellow under the letter. With overprint, the inks that the object does not use stay, so the letter is printed over the yellow and looks green. It is a parameter of the content (`OP`, `op`, `OPM`), most often used for black text and for spot inks, and it is meant for printing presses.

It is not in every PDF: of the test documents, 42 of 60 in the Ghent suite set it, but only 8 of 47 readable ones in the common folder `Testing`. Many of those have only black text on white, where it changes nothing. *Output Preview* and *Ink Coverage* always simulate it; the normal view ignores it today.

**The simulation is on by default also in the normal view** and in the other consumers with two passes (owner 2026-12-30); a setting turns it off. Measure in the fifth wave what it costs: how many pages of the common documents get an exact tile only because of the overprint, and the time until such a page is complete. Black text over white must stay in the first pass.

**A faint outline of an object may remain** where two shapes with the same edge are painted one after the other, for example a square with a hole and a cross exactly in the hole (Ghent 1.0). In a pixel of the edge the first one covers the part 1 - a and the second one a, so a(1 - a), at most one quarter, of the backdrop stays visible. It follows from the antialiasing of each object alone, not from the overprint, and the suite allows it. Checked on 2026-12-30: other renderers draw the same outline, and without antialiasing it disappears. It is not corrected in general, that would need several samples in each pixel. Joined strips of images, triangles of meshes and touching cells of patterns are solved separately.

The result (*simple*, or the rectangles of the exact items) is stored with the compiled page, because it does not depend on the zoom. It changes with the document, the layers and the drawn annotations.

| Consumer | Mode |
| --- | --- |
| *Output Preview*, *Ink Coverage*, PdfTool `ink-coverage` | Exact: the whole page by the new renderer |
| Preview of *Edit Content* with the simulated overprint | Exact |
| *Soft Proofing*: the view of a tab with the proof or the gamut check, and its measurement for the assistants | Exact, with the overprint simulated. The proof is applied to the finished colors, see [5.11](#511-output-pdfrastersink) |
| Page view, thumbnails, export to images, printing, OCR | Two passes |

### 5.10 Drawing in two passes

1. **Mark:** an exact item marks the tiles touched by its area cut by its clip.
2. **First pass:** the fast engine draws the page as today. On the screen it draws the whole page, so the user sees it at once. For export and printing the marked tiles are cut out, so nothing is drawn twice.
3. **Second pass:** the new renderer draws the marked tiles in parallel, and they replace the pixels of the first pass.

**A marked tile is drawn completely,** from the paper up, with the simple objects that lie in it. The pixels of the first pass cannot be its backdrop: they do not tell an empty place from a white object, they have 8 bits only and may be in another color space. Objects under a fully covering opaque one are skipped.

**The boundary between the tiles must not be visible.** Both engines have to use the same widths of thin lines (`PDFDeviceGeometry`), conversion of colors, sampling of images and rounding. The step starts with the measurement of their difference on simple pages, along the edges of tiles above all. If it is visible, the first pass is drawn by the class *Opaque* of the new renderer in place of Blend2D and `QPainter`, and there is nothing to match.

**When most of the page is marked,** the whole page is drawn by the new renderer. The limit is measured; the first guess is one half of the visible tiles.

**On the screen:**

- The finished tiles are kept in a cache with a limit. The key is the version of the page, the zoom, the rotation, the color settings and the tile. The cache belongs to the view, as the other caches ([arch/rendering.md](../arch/rendering.md)).
- Only visible tiles are computed, in worker threads, and the work is canceled when they leave the screen or the zoom changes. Until they are ready, the first pass is visible.
- The tiles of one page are replaced at once, so that the colors do not change piece by piece.
- Color changes of the view (`PDFColorConvertor`, for example inverted colors) are applied to the finished tile.
- Annotations and form fields drawn by the view over the page come after the second pass. The Multiply of a highlight stays correct over it.

One class does this for all consumers (`PDFHybridPageRenderer`), above `PDFPrecompiledPage` and the new renderer.

### 5.11 Output: `PDFRasterSink`

A finished tile is given to a sink, so nobody has to hold a float bitmap of the whole page:

- **Image:** converts to RGB with 8 or 16 bits, rounds and clamps, adds the paper color.
- **Soft proof** (owner 2026-12-29: *Soft Proofing* has to use the new renderer too): the image sink converts the composited colors of the page group through the profile of the press to the screen, and marks the colors out of the gamut there. `PDFCMS::transformColorSpace` creates its transforms without the proof, so without this step a page drawn by the new renderer would silently lose the proof. Today the proof is applied to each color before the compositing, so transparent places are only approximate and the overprint is missing. A tab with the proof never mixes both engines: the first pass would proof each color, the second one the result.
- **Inks for *Output Preview*:** tiles of 16-bit planes only for inks that are present, taken before the conversion to RGB. The switched off inks only change the picture, not the values.
- ***Ink Coverage*:** adds up the inks in the tile and keeps no pixels. The sums are added in the order of the tiles, so they do not depend on the threads.

### 5.12 Hostile documents

Limits, each with a rendering error in place of a crash:

- the depth of groups, masks, patterns and forms, and a visited set against a mask or a pattern that uses itself;
- the number of items, edges, dashes and pattern cells;
- coordinates that are infinite, not a number, or do not fit an integer;
- color spaces with 0 or more than 32 components; no integer division by a count from the document without a check.

## 6. Steps

Each step ends with passing tests. The old renderer stays in use until step 10.

| Step | Task | Result |
| --- | --- | --- |
| 0 | [Defects in the shared code](#step-0-defects-in-the-shared-code) | Correct input for both renderers, a correct first pass of simple pages |
| 1 | Reference compositor, helpers and generator of the synthetic pages, benchmark ([chapter 7](#7-tests)) | It is possible to say what is right and what is faster |
| 2 | Library `Pdf4QtGraphicsKernel`: variants, detection, alignment, gate, the first kernels; its place in all packages | The compositing of Normal in all sets, checked in the machine code |
| 3 | Scene and its recording, the new hooks of the content processor | A page can be recorded; tests of the content of the scene |
| 4 | Rasterizer of coverage, clips | Fills, strokes and glyphs in one color, independent of the tiles |
| 5 | Kernels of all blend modes, buffers of tiles, all kinds of groups | Chapters 3 and 4 for constant colors |
| 6 | Implicit groups: text, `B`, tiling patterns; soft masks | Pages without images and shadings are complete |
| 7 | Images with all their masks, shadings | All content is drawn |
| 8 | Color spaces of groups, spot inks, overprint, sinks | *Output Preview* and *Ink Coverage* can be compared |
| 9 | Threads, parts of a page, budget, cancellation, classes of pages and tiles, [color conversions](#step-9-color-conversions), [a transform in blocks for Little CMS](#step-9-a-transform-in-blocks-for-little-cms) | The final speed and memory |
| 10 | Switch *Output Preview*, *Ink Coverage*, *Edit Content* and PdfTool `ink-coverage`, with the [corrections of the two print tools](#step-10-corrections-of-output-preview-and-ink-coverage), and [*Soft Proofing*](#step-10-switch-and-corrections-of-soft-proofing); remove `PDFTransparencyRenderer`; update [arch/](../arch/README.md), the list of modules in [CLAUDE.md](../CLAUDE.md) and [NOTES.txt](../NOTES.txt) | One renderer for the tools |
| 11 | Test of pages and two passes: first export and thumbnails, then the page view and printing | Correct transparency everywhere, simple pages as fast as today |

### Step 0: Defects in the shared code

Independent small fixes, each with its own test that fails before it. The numbers are those of [chapter 1](#wrong-results-reproduced). They are the beginning of this task, not a separate one before it (owner 2026-12-27).

- **1 first:** a document can end the application. `processForm` has to use `parseTransparencyGroup`, ignore `/CS` of a non-isolated group (defect 20) and accept only `/S /Transparency`.
- **3, 10, 24:** order of the clip, `/SMask` before `/Mask`, dash phase. They change the normal page view, so compare it on real documents.
- **28:** map the path by the current matrix before the intersection, and use `PDFPathBoolean` there. Fills and strokes have the same error.
- **17, 18:** nonseparable blend modes.
- **29 to 37:** Blend2D and the alpha of the painters. The first pass depends on them, and the table in [5.9](#59-which-page-needs-this-renderer) is not true without them. For 30 to 32 there is one better solution: draw the clip as a mask of the tile or of the page, not by cutting each path.
- **38, 39, 40, 42:** colors. For 38 the caller has to say what the numbers are: colors from the content are real values, only an image without `/Decode` has fractions.
- **43 to 49:** lines and clips. The minimal widths (47) have to be the same as in the new renderer, both take them from `PDFDeviceGeometry`.
- **50 to 54:** compute axial and radial shadings from the parameter in the space of the pattern, by one class for the mesh of the first pass and for the new renderer.
- **41, 55:** a stencil mask with a pattern becomes a clip for the pattern; the cell starts with the graphics state of its parent content.
- **5, 6:** the graphics state keeps the soft mask together with its matrix, and `Q` only returns to it.
- **7, 8:** a hook for the whole tiling pattern. The recorder needs it anyway; decide then what `QPainter` can do with it.
- `PDFFlatArray`: `get` and `resize`.
- **Text as a clip** in `PDFPageContentProcessor`: the glyphs are united one after another by `QPainterPath::united`, so the time grows with the square of their number. Collect them and unite them once at `ET`. Replacing Qt by Clipper2 alone does not help here ([measured](#intersection-of-shapes)).
- The other uses of `intersected` and `subtracted` on paths. The two editor classes named here before were removed with the old applications, the background of the function-based shading in `pdfpattern.cpp` is done. `pdfcontentpathoperations.cpp` and `pdfcontenttype3outline.cpp` stay: they are operations of the user, not drawing.

The other defects belong to the old renderer and are not fixed there. The new one must not have them. The crash of 41 is only in the old renderer and disappears with it; until then it is item 123 of [SECURITY_TODO.md](SECURITY_TODO.md).

### Step 9: Work of the clips

The work of drawing the clips and shapes is counted (`PDFRasterShape::Workspace::takeWork`, `getDrawnEdgeCount`), but nothing limits it yet. A text clip is one mask with any number of glyphs, each of them is drawn in each tile it touches: 20,000 glyphs of 528 points over each other need 39 s for one tile. It can be canceled at each glyph. The budget of the page has to include this work, decided for the whole page before the drawing, never by a tile. The preparation has to ask for `maximumSize` also inside of the loop over the glyphs: 6 million different glyphs in one text clip take 1.75 GB with a limit of 1 GB.

### Step 9: Small and overlapping cells of tiling patterns

Proposed for the fourth wave on 2026-12-31.

- **Cells much smaller than a pixel** (idea of the owner): the place of such a cell in the pixel cannot be seen, so the cell is drawn once, enlarged, and its mean color and alpha are painted as one color. The mean is of the premultiplied colors and of the alpha, gaps between the cells count as transparent. Today each cell is drawn or repeated at its place: a box of 10 with `/XStep 0.001` needs 16 s for 200 x 200 pixels, and over the limit of the elements the pattern is not painted at all. The enlarged cell also has no lines widened to the minimal width, which would make a dense pattern darker.
- **Each direction alone:** a hatching can have a step of 0.2 pixel in one direction and of 50 pixels in the other one; then the mean is taken only in the small direction.
- **The limit is measured**, not guessed: a pixel holds a different part of the cells at each place, so cells between about a quarter of a pixel and a pixel are not a constant color exactly. The difference between the mean and the exact area has to stay under a limit, else the cells are drawn as today.
- **Not possible** for a cell that depends on its backdrop (a blend mode in the cell, a non-isolated content), its mean would be computed before the blending. Such patterns stay as they are and belong to the budget of the work. Cells that overlap are first painted over each other in one step of the pattern, see the next point.
- **One step of the pattern as the unit:** the plane is divided by the steps, and each part gets all the cells that reach into it, as one group clipped once. The parts only touch, so their areas are added and no light line is left between the cells at any width of their common strip (today up to an eighth of a pixel, [rendering.md](../arch/rendering.md)). The mean of the first point is then the mean of one such part.

### Step 9: Color conversions

Decided by the owner on 2026-12-29. On the finished pages of the Ghent suite the new renderer needs two to three times the time of Blend2D with one thread, on the page of the blend modes in ICC based CMYK (GWG 16.4) nine times at 1000 px. The conversion of the tiles from CMYK to RGB was the most expensive part in the first measurements.

- **The colors are computed exactly.** No table of precomputed colors with an interpolation between its points, also not one whose error would be small. What a profile itself prescribes stays the work of Little CMS.
- **Exception: axial and radial shadings** (owner 2026-12-30, done still with the third wave). Their color depends on one number, so the colors are computed exactly in fixed points of the parameter and interpolated between them, where the measured error is under a quarter of a level of 255; an interval with a jump or a larger error is computed exactly for each pixel. The specification allows it (10.7.3). Shadings of the types 1 and 4 to 7 stay exact.
- **Profile first, then change:** where the time of a conversion by the color management goes, on real pages and on the Ghent suite. Look at the creation and the search of the transforms (cache, lock), the preparation of the buffers (`PDFLittleCMS::transformColorSpace` copies the CMYK input to multiply it by 100), the size of the blocks, the formats and the flags given to Little CMS, the conversions of single colors in `getColor`, and the evaluation inside of the library. Measure also how many different colors a tile really has.
- **Images, measured on 2026-12-30** (60 images of the CalPoly corpus and of real documents, one thread, a busy computer, so only a guide), milliseconds for a megapixel: decoding of JPEG 1 to 5, of Flate 4 to 14, of JPEG 2000 about 90; the conversion of the whole image for the normal view 155 to 230, for gray and DeviceRGB too. So the colors cost 40 to 150 times the decoding of a JPEG. The tile renderer converts only the drawn pixels, but RGB with an ICC profile still needs 13 to 176 for a drawn megapixel.
- **Exact and still faster**: an image of 8 bits with one component has 256 colors at most, all of them can be computed once by Little CMS, without any interpolation. For an RGB profile with curves and a matrix each curve has 256 inputs, the rest is a matrix and the output curve, which a kernel can compute. It has to give the results of Little CMS, see the last point.
- **DeviceCMYK without a profile:** the formula of 10.4.2.5 in a kernel, without a call of the color management. The result is the same as today.
- **Inks of an RGB page**: with the picture of the inks its pixels go from RGB to CMYK and back, which makes two pages with shadings 2.5 times slower than in the old renderer. The way there and back is left out where no ink needs it.
- **Pages with text** spend half of their time in the sink with the search of equal colors, not with their conversion: a fast way for tiles with few colors.
- **PostScript functions of tints** (DeviceN, GWG 8.1) are a large part of the conversion there, 14 times slower than Blend2D.
- **Runs of equal pixels** and equal colors of a tile are converted once (partly done), several tiles in several threads.
- A faster way is accepted only with the same result as the present one. A difference by the rounding of a float is allowed only if no 8-bit and 16-bit output changes.

**`PDFColor` without an allocation** (owner 2026-12-29), as a task of its own before the other parts of step 6, because the parts after it work with colors of many inks: one class with the number of the components and a `std::array` of 32 values in place of `PDFFlatArray<float, 4>`, which allocates memory for more than four. One class and not two for few and many components: the current color of the graphic state can be both, so every function would need both. It keeps the methods of today, so its users do not change. Values over the number are zero. A color space with more than 32 components is refused before a color of it is created, also in the content editor. Measure before and after: the recording and the compiling of a page, spaces with 1, 3, 4 and 8 components, and the memory of a scene with 100,000 objects (`PDFRasterPaint` grows, so equal paints may have to be shared).

### Step 9: A transform in blocks for Little CMS

Approved by the owner on 2026-12-31 as **the first task of the fourth wave**. By VTune, the color management takes 40 to 93 % of the drawing of pages with ICC profiles, because Little CMS computes each color alone. One thread, one color: CMYK to sRGB 215 ns (151 without the output curve), RGB with gamma 2.2 to sRGB 148 ns (82), gray to sRGB 122 ns. Without the power function alone it would be only 1.4 to 1.8 times faster, so the whole way of a color has to be computed in blocks.

- **Place:** an extension of Little CMS by its public plugin interface (a factory of transforms, `lcms2_plugin.h`), registered in an own context, never globally. It gets the finished pipeline of the profiles and decides, whether it knows all its parts. What it does not know is computed by Little CMS as today. So all users of the color management gain, also the normal view and the export.
- **Own implementation**: the interface is used, no code is taken from Little CMS or from its extensions.
- **Parts of the pipeline:** curves, matrices with offsets, the conversions of XYZ and L*a*b*, tables of 3 and 4 dimensions, limits of the ranges. Neighboring matrices are joined, curves that do nothing are left out, and equal curves are computed together.
- **Kernels:** the loops belong to `Pdf4QtGraphicsKernel` and follow its rules: planes of floats, no intrinsics, one source for all instruction sets, the proof that they are vectorized.
- **Power function:** the number is divided to its exponent and mantissa; the power of the exponent comes from a small table, the power of the mantissa from a polynomial (minimax, designed from Chebyshev points). No rational function, because a division costs much more than a multiplication. The coefficients of the frequent curves are prepared in the source with the script that makes them: sRGB in both directions, gamma 1.8 and 2.2, L* in both directions. For another exponent they are computed when the profile is loaded. A curve given by a table stays a table with the linear interpolation, which the profile prescribes.
- **Accuracy:** this is no exception from the rule of exact colors: `pow` is an approximation too, only the size of the error matters. A curve has one input, so its error is checked for **all** floats of its range (about a thousand millions), at most a few units of the last place. Colors of a whole transform must not differ from Little CMS in 8 bits, in 16 bits at most by the rounding of values on a border; each such difference is explained.
- **Proof:** the same transform with the extension and without it: many profiles (matrix, tables, versions 2 and 4, gray, RGB, CMYK, L*a*b*, made in the tests), all intents, the black point compensation, limits, values out of range and not finite, all colors of a coarse grid and random ones, all instruction sets, more threads.
- **Estimate, not measured:** RGB with a matrix profile 5 to 10 ns for a color (15 to 30 times faster), CMYK by a table 25 to 45 ns (5 to 8 times), where the reading of the large table from the memory limits it. **First a prototype** of both ways shows the real gain. **A gain of 1.5 times is worth the work** (owner 2026-12-31): the rest is left out only when the prototype is below it. The two ways are judged separately, so a small gain of CMYK does not stop RGB. When the whole blocks bring less than expected, the power function alone (1.4 to 1.8 times) is the smaller variant. For a page where the color management takes 90 % of the time, 1.5 times faster colors mean a page 1.4 times faster, for 40 % it is 1.15 times.
- **After it** measure again: images and pages with profiles, the finished tiles from CMYK to RGB, and whether keeping the converted colors between the tiles is still worth it.

### Step 10: Corrections of Output Preview and Ink Coverage

Found by reading the code on 2026-12-29, approved by the owner on the same day. They belong to the switch of the two tools, because each of them concerns the places that the switch rewrites anyway (`PDFOutputPreviewAnalyzer`, `PDFDocumentToolInkCoverage` and their user interfaces).

1. **The peak and the area over the limit only inside of the trim box.** Today `renderPage` takes them from the whole media box. The registration marks beside the page are painted by `/All`, so every file with them has a peak of 400 % or more, however correct its content is. Use the same box as the ratios: the trim box, else the crop box. The areas of the single inks in mm² stay of the whole page. Test: a page with a mark of `/All` outside of the trim box.
2. **The peak of an area, not of one pixel.** One point of a picture decides today. Take the highest mean over a small area, given in mm², so that it does not depend on the resolution. Decide its size before the work and state it in the help. The values under the pointer stay those of the pixel. Test: one pixel of 400 % on a page of 200 % does not change the peak, an area larger than the limit does.
3. **Zoom of the preview.** The picture has 1920 pixels on its longer side, about 164 dpi for A4, and always fits the window. A stem or a line thinner than a pixel never reaches the limit of the rich black (95 %), so the warning fails for small text, where it matters most. Draw the visible tiles at the resolution of the zoom. The values of the page (areas, peak) are measured at a fixed resolution and do not change with the zoom. Test: a line of black and cyan thinner than a pixel of the fitted page is marked after zooming in.
4. **The profile of the inks is shown.** All ink values of RGB content depend on the CMYK profile, but neither tool names it. Show the name in the right panel of both and in the exports: the output intent of the document or the profile of *Color management*. Without a CMYK profile show a warning that the values come from the simplified formula of ISO 32000-2, 10.4.2.5.
5. **Two more columns of *Ink Coverage*:** the sum of the inks and the peak of each page, in the table, in all exports and in PdfTool `ink-coverage`. The data have them already (`coverage`, `maximumCoverage`), only `createTables` and the table of the user interface leave them out.

**Second part: new functions** (owner 2026-12-29: in the same step, not as a task of the roadmap). It starts only after both tools run on the new renderer with the corrections above and all their tests pass, so that a fault of the switch is not mixed with a new function.

6. **Choice of the printing profile** in both tools: the output intent of the document, the profile of *Color management*, or another installed CMYK profile. It is valid only for the tool and does not change the settings of the application.
7. **Limit in *Ink Coverage*:** the total coverage allowed by the print shop. The pages over it are marked in the table and in the exports; a click opens the page in *Output Preview* in the mode *Coverage Warning* with the same limit.
8. **Lines of the trim box and of the bleed box** in *Output Preview*, to be switched on and off. They are drawn over the picture and never change a value.
9. **Display by the color space of the source:** only the objects in DeviceRGB, DeviceCMYK, DeviceGray, ICC based and other calibrated spaces, or spot colors. The scene has to keep the kind of the source space of every paint and image, so prepare it in the recorder; an object hidden by the choice is not drawn, as with the menu *Content*.
10. **Highlight of overprint:** the places where an ink stays under an object only because of the overprint, and separately the white objects that disappear in print by it.
11. **Order of the modes:** *Shape Channel* and *Opacity Channel* at the end of the list, in a group for advanced users.
12. **Two tabs in the left panel of *Output Preview*** (owner 2026-12-29): *Inks* with the present content, the default one, and *Pages* with the thumbnails as in *Soft Proofing*. A click shows the page in the same mode, with the same zoom and the same checked inks. The thumbnails are those of the document, without the proof and the separations.

**Decided with the design** (owner 2026-12-29):

- **The way from *Ink Coverage* to *Output Preview* and back.** The table survives it: the tool is closed as usual, only its result stays as plain data (the table, the pages, the limit, the profile and the version of the document) with the tab of the document, not on the disk. *Output Preview* is opened with the page, the limit, the profile and the mode *Coverage Warning*; its *Close* returns to *Ink Coverage*, which shows the kept result. After a change of the document the result is out of date by the same rule as today. Never two tools alive at once.
- The profile is chosen by one control in all three tools, in *Soft Proofing* in the right panel in place of the toolbar button. The order of the first choice: the output intent of the document, the profile of *Color management*, in *Soft Proofing* then the first of the list.
- *Alt* + click in the menu *Content* draws only that kind.
- A new limit marks the pages of the table at once, only a new profile makes the table out of date.
- The colors of the overprint highlight cannot be changed for now.
- Buttons and controls, the zoom too, belong to the toolbar or to a panel, never into the space of the page.

**Design first:** 3 to 11 change the user interface, so the drawings of both tools in Figma are updated and approved by the owner before the work on their user interface starts. Done: the drawings of all three print tools were approved on 2026-12-29 and replace the older ones in the file, so until this step Figma is ahead of the application. The expected values of the tests of the user interface come from them.

Update the help pages of both tools and the texts for the assistants with them.

### Step 10: Switch and corrections of Soft Proofing

Found by reading the code and the sources of Little CMS on 2026-12-29, approved by the owner on the same day. The proof of a finished color is described in [5.11](#511-output-pdfrastersink). A tab with the proof or the gamut check is drawn completely by the new renderer, so the tool does not wait for the two passes of step 11.

1. **The chosen rendering intent decides how the colors reach the press.** Today it is given to `cmsCreateProofingTransformTHR` as `ProofingIntent`, which is the way from the press to the screen; the way to the press uses the intent of the content or of the settings, so *Perceptual* and *Saturation* do not change what replaces a color that cannot be printed. Use the chosen intent for the way to the press; *Auto* keeps the intent of the content. The way to the screen is relative colorimetric, for *Absolute colorimetric* absolute. Test: a profile made by the test whose tables of the intents differ clearly.
2. **Keep the CMYK values.** DeviceCMYK is read today by the profile of *Color management* and converted to the profile of the proof, so pure black becomes a mixture of inks when the two differ. A new option takes the values of DeviceCMYK as the inks of the press, on by default, because that is what print shops usually do. It concerns only DeviceCMYK, never ICC based colors. Its label is *Keep CMYK values*, its tooltip *Print CMYK colors unchanged*. The gamut check does not mark such colors, the press can print them. Test: black 100 % stays only black for two different profiles.
3. **The empty paper is simulated too.** With *Absolute colorimetric* only the painted white has the color of the paper, the empty page stays white. The paper of the proof has the white of the profile also when the setting *isWhitePaperColorTransformed* is off, so the two places look the same. Test: a white rectangle on an empty page is not visible.
4. **Tests of the colors of the proof.** Only the marking of colors out of the gamut is tested today. Every intent, both ways of DeviceCMYK, a transparent object and an overprint over another ink have expected values computed from the test profile.
5. **Zoom in the tool**, by the same control and the same tiles as in *Output Preview*.
6. **The rendering intent moves from the toolbar to the right panel**, below the printing profile and above the option of 2 (owner 2026-12-29). The toolbar keeps the two toggles *Soft Proof* and *Gamut Check* and the zoom. The card *Proofing*, which only repeats the state of the controls, is removed; a line below the intent tells when the empty paper has the color of the paper of the press.

Update the help page of the tool and the texts for the assistants. The changes of the user interface (the option of 2, the zoom, the place of the intent) are drawn in Figma and approved by the owner first, together with the two tools above.

### Step 10: What the application has to set

Found when the whole Ghent suite was drawn (2026-12-30). The renderer draws the suite right only when the tools give it these settings; each of them needs a test of the tool.

- **Spot inks**: the inks of the page are passed to the list, the picture is made by `PDFRasterInkSink` and `PDFRasterInkPicture`. A simple picture on the paper without the inks has crosses in GWG 2.0, 3.0, 4.0.1 and 4.1 (the overprint through the alternate space, 8.6.6.4).
- **Space of a page without a group**: DeviceCMYK, when the output intent is CMYK. At least 36 of 52 files have no page group; with DeviceRGB 13 of them are wrong.
- **Overprint** on. Without it 17 of 52 files change.
- **CMYK profile** from the output intent, as the default settings do already.
- **Default CMYK profile** of a document without an output intent: it is the first one installed in the system today (`pdfcms.cpp`), so the colors depend on the computer, and an old profile can draw RGB images with the intent Saturation nearly black. It is replaced by the [built-in profile](#step-11-the-built-in-cmyk-profile).
- **Layers**: the default view is right; a choice of the configurations (`/Configs`) belongs to the application.

Left by the colors of the third wave:

- **Paper under a white object**: the picture of the inks multiplies the paper through the inks, so a white object shows the paper; the image sink composes with the paper by 11.4.7. Both ways are needed or one of them is chosen together with the simulation of the paper.
- **Two weights of the same text on a CMYK page, not a defect**: without the simulation of the inks, the edges of black text on the bare paper are mixed in RGB, and over a painted white box in CMYK, so the first one looks darker (measured 34.9 against 21.7 of the mean darkness). 11.4.7 requires it: the result of the page is converted to the color space of the output first and then composited with the paper. The picture of the inks has another output, there both are equally light. As the simulation of the overprint is on by default (fifth wave), black text on CMYK pages will look a bit lighter than today: show it to the owner before the switch.
- **Highlight of the overprint**: the difference of two lists that differ only in `isOverprintUsed`.
- **An unusable default space** (for example with a wrong number of components) used by an image, a shading or the `/CS` of a group does not fall back to the device space; the color operators and the uncolored patterns do.

### Step 11: Memory of the images in the normal view

Decided by the owner on 2026-12-30. A compiled page holds each image converted to RGB in its full size, 4 bytes for a pixel. It is the largest part of the cache of compiled pages, and for some documents its limit of 512 MB is not enough.

- The compiled page refers to the shared [decoded image](#images) in place of its own copy in RGB. A gray scan then needs about a quarter of the memory, a black and white one about a thirtieth. An image painted more times or on more pages is there once, and also its memory is counted once.
- What is drawn is reduced first and converted then, only in the size of the output. The result for the current zoom is kept in `PDFScaledImageCache`, so scrolling converts nothing. A new zoom begins from the levels, not from the whole image.
- The default limit of the cache of compiled pages (`cacheCompiledPages`) grows from 512 MB to 1 GB. Each open document has its own cache.
- A page larger than the limit is not drawn at all today, only an error is shown (`PDFAsynchronousPageCompiler::onPageCompiled`). The page being shown has to be drawn always, also over the limit; then the other pages leave the cache.
- **Measure before and after** on real documents, above all scans and photographs: the memory of a page, the number of pages in the cache, the time of the first drawing, of scrolling and of a change of the zoom, with 512 MB and with 1 GB. The repaint in the GUI thread must not become slower; if the conversion is too slow there, it belongs to a worker thread.

### Step 11: The initial rendering intent

**Done on 2026-12-30**, already with the third wave (owner). The graphic state begins with RelativeColorimetric (8.6.5.8, Table 51), before it was Perceptual. An unknown name of an intent, also that of an image, is RelativeColorimetric too. The places without a graphic state (pictures of the inks, previews and export of images, the table of grays) use the same intent, so they still agree with the page.

- The change concerns also the normal view: pages in CMYK, and images with a profile that has a table for each intent. With the usual CMYK profile the pure inks are more saturated, for example 100 % cyan is (0, 158, 227) in place of (0, 163, 211), and 100 % magenta with yellow is (227, 0, 10) in place of (220, 42, 27). The black point compensation is on by default, so the black does not become gray.
- Twelve pages of photographs (CalPoly) differ at most by 6 of 255 levels, most of them not at all. The Ghent page in CMYK differs in 14 % of its pixels.
- The Ghent suite: the only wrong field of its 64 test pages, Luminosity in GWG 16.4, is right with RelativeColorimetric, and no other field becomes worse.
- **Left for this step:** the item 8.6.5.9 of `NOTES.txt` (black point compensation), because the new renderer respects the parameter of the document, and the pages of the owner once more with the built-in CMYK profile.

### Step 11: The built-in CMYK profile

Decided by the owner on 2026-12-30. A document without an output intent takes the first CMYK profile installed in the system today, so its colors depend on the computer.

- **Order**: the output intent of the document, the profile chosen by the user in the settings, the built-in profile. A profile of the system is used only when the user chooses it.
- **Own data only.** The profile is computed by a script from a physical model of the offset print on coated paper: the colors of the paper, of the four inks and of their overprints, and the gain of the dot. The parameters are own rounded values of a typical print, written with the reason in the script. No measured data set and no foreign profile is an input: a profile can have a free license and the data it was made from not. Foreign profiles (FOGRA39L, the profiles of the ECI) serve only for a comparison on the computer of the developer. The parameters are **never fitted to them**, and neither they nor numbers from them come to the repository.
- **Name**: `PDF4QT Coated CMYK`, the file `PDF4QT_Coated_CMYK.icc`, with the version in the description and the MIT license in the copyright tag. No name of a standard or of a foreign profile, the profile does not claim to conform to one.
- **Script and file are both in the repository**, nothing is generated during the build. A test makes the profile again and compares it with the file. The time of the creation in the header is fixed: LittleCMS writes the current one, so the same profile would be another file each time, and two such profiles are two color spaces for the program.
- **Format**: ICC version 2, a printer profile, PCS Lab, 16 bits. For version 4 LittleCMS compensates the black point always for Perceptual and Saturation. The gain of the dot belongs to the curves before the table, so that the table is smooth also in the darkest tones.
- **Size**: about 750 KB, at most 1 MB. CMYK to Lab 13^4 points (one table for all intents), Lab to CMYK 33^3 points for RelativeColorimetric and for Perceptual (Saturation shares the second one), a small table of the gamut. The final numbers of the points follow from a measurement: the smallest ones with an error of the interpolation under 0.5 delta E in the mean and 2 at most.
- **Tests**: neutral grays stay neutral and get darker evenly, no jumps in smooth gradients, the limit of the total ink (330 %), RGB to CMYK and back for the colors in the gamut, a dark gray is never black by any intent (the defect of the old profile), all 16 combinations of the inks at 100 % by the parameters.
- **Before it is merged** the owner sees pictures: photographs, gradients, gray wedges and pages of the Ghent suite with the built-in profile and with the foreign ones.

### If the release cannot wait

One small change of the old renderer removes most of the waiting on text pages: do not create the group in `performTextBegin` when the blend mode is Normal, the alphas are 1, there is no soft mask and no overprint, and the text object contains no `gs`, no Type 3 font and no pattern. By [chapter 4](#4-exact-shortcuts) the result is the same. Together with the loops by rows, defects 1 and 2 and a limit of the nesting it is a reasonable minimum.

Defects 26 and 27, which are behind most of the visible errors in the Ghent suite, are **not** fixed in the old renderer. They are solved by the new one (owner 2026-12-27): `PDFRasterSink` clamps and rounds, and a soft mask is recorded as a scene of its own with the initial `BM`, alphas, overprint and `AIS`.

## 7. Tests

The new code is written together with its unit tests; a step without them is not finished. **The old renderer is not a reference:** it draws a large part of the complex documents wrong. A difference from it means nothing, and neither does a match.

**All tests are synthetic** (owner 2026-12-27): each page is created by the test itself, by `PDFDocumentBuilder` as in `UnitTestsTransparencyRenderer`. No test needs a PDF file, a font of the system, an approved picture or a person who judges the result.

**Rules:** the expected values are computed from the specification and the computation is written in the test. No value is copied from a run. Every test is checked by a deliberate error in the code that it has to find ([CLAUDE.md](../CLAUDE.md)). All comparisons are of float values with a stated tolerance, never only of the final 8-bit picture.

### Unit tests

| Test | What it checks |
| --- | --- |
| `UnitTestsGraphicsKernel` | Every kernel in every set that the processor supports: the same bits as the scalar set; values against a direct formula in `double`; the limits 0, 1, 0.25, 0.5 and values close to them; no result infinite or not a number; coverage 0 changes nothing; memory before and behind the row stays untouched; the choice of the set, its forcing, a refused unsupported set |
| `UnitTestsGraphicsKernelCode` | The gate of [5.4](#54-the-library-pdf4qtgraphicskernel): packed instructions, no mixing of the sets, no link-time optimization; the script refuses its bad examples |
| `UnitTestsRasterCoverage` | Rectangles and triangles at fractional positions against the exact area; nonzero and even-odd; paths that cross themselves; thin and zero width lines; dashes with a phase; empty paths; huge coordinates; the same bits for every division into tiles |
| `UnitTestsRasterClip` | Nested and disjoint clips, an empty clip, two clips and a clip with an object that share an edge in the middle of a pixel (coverage 0.5, not 0.25), the same result just below and above the limit of edges for shapes without a shared edge, `W` together with painting, text as a clip, clip of a group at its `Do` |
| `UnitTestsRasterScene` | The recorded items, groups, clips and masks of small pages; the matrix of a mask; `q` / `Q`; nested text objects; cycles; every shortcut is used exactly when its condition holds |
| `UnitTestsCompositor` | Random trees of groups against the reference compositor: isolated, knockout, both, neither, depth to 6, all 16 blend modes, fractional shapes and alphas, `AIS`; one and more process components, spot inks |
| `UnitTestsRasterSoftMask` | Alpha and luminosity, `/BC`, `/TR`, isolated and knockout groups, masks in masks, a mask set together with `BM`, `ca`, overprint and `AIS`, outside of the group, a mask under another matrix |
| `UnitTestsRasterImage` | 1, 2, 4, 8 and 16 bits, `/Decode`, Indexed, all four kinds of masks and their precedence, `/Matte`, `SMaskInData`; rotation, skew, mirroring, scaling down; the position of each texel |
| `UnitTestsRasterShading` | All 7 types, extension, background, overlapping patches, shading as a pattern and by `sh`; values at chosen points |
| `UnitTestsRasterPattern` | Colored and uncolored cells, overlaps, gaps, negative steps, blend modes in the cell, alpha of the object |
| `UnitTestsRasterColor` | Each cell of Table 7.15 of PR (overprint), `/All`, `/None`, DeviceN with missing inks, conversions between the spaces of groups and their rendering intent, DeviceGray to CMYK |
| `UnitTestsRasterPages` | The [synthetic pages](#synthetic-pages): every row of [chapter 1](#1-what-is-wrong-today) and [chapter 2](#2-what-the-model-requires), equal pages, random pages. Pages that the first pass can draw are drawn by `QPainter`, by Blend2D and by the new renderer, and all three must agree with the computed color |
| `UnitTestsTileRenderer` | The same bits for tiles of 64, 128 and 256 px, for 1 and more threads, for a part and the whole page; shortcuts on and off; cancellation; the budget and all limits of [5.12](#512-hostile-documents) |
| `UnitTestsRasterSink` | Rounding and clamping of values under 0 and over 1, 8 and 16 bits, paper color, sums of inks |
| `UnitTestsHybridPage` | The quick and the exact test of pages, a page for each condition of [5.9](#59-which-page-needs-this-renderer); a random page is never *simple* when the results differ; marked tiles are identical to the exact mode; the difference along their edges is under the limit; a simple page records no scene; the cache of tiles |

- **Reference compositor:** a slow, simple implementation of the general formulas of PR 7.3.7 in the tests. It must not share code with the renderer.
- The existing tests stay: `UnitTestsTransparencyRenderer`, `UnitTestsOutputPreview`, `UnitTestsInkCoverage` and those of Edit Content.
- ASan, UBSan, valgrind and the race detectors by [arch/checks.md](../arch/checks.md).

### Synthetic pages

Four kinds of pages, so that the result is always known without a look at the picture:

1. **Computed pages.** Areas of one color, for example two rectangles that overlap. The test computes the color of each area by the formulas of the specification and compares the pixels inside of the areas.
2. **Pages that check themselves,** by the idea of the Ghent suite. A square is painted directly by the expected color, and a cross in it by the tested feature. Any difference between the cross and the square is an error. One helper creates the page and compares it, so a new case is a few lines.
3. **Equal pages.** The same picture is described in two ways and the results have to match:

| First way | Second way |
| --- | --- |
| Objects in a group that has no effect | The same objects without the group |
| Clip by `W n` | Painting of the common area |
| Soft mask by a group | `/SMask` of an image with the same values |
| Tiling pattern | The cells painted one by one in one group |
| Axial shading | Narrow stripes of the computed colors |
| Indexed image, image with `/Decode` | Image with the final colors |
| 16-bit image | 8-bit image of the same values |
| `gs` with all parameters at once | More `gs` with one parameter each, in any order |
| Content under `cm` | Content with the computed coordinates |
| Page with `/Rotate` | The rotated picture of the page |

4. **Random pages.** A generator with a fixed seed creates pages of rectangles with random groups, blend modes, alphas, masks, clips and inks. The reference compositor computes the expected color in the middle of each area. A failed test writes the seed and the content of the page, reduced to the smallest one that still fails. A longer run with new seeds is started by an environment variable.

- **Each topic of the Ghent suite has its own synthetic page,** written anew, without parts of the suite: blend modes in groups of all four kinds, in DeviceCMYK and in spaces with a profile; overprint in both modes for text, shapes, images, masks and shadings; gray, black and spot inks over each other; white with overprint; DeviceN with 4 to 6 inks; soft masks of shapes, text and images; 16-bit images; layers.
- Text is painted by a Type 3 font made of rectangles, so the shape of the glyphs is known. A profile is created by the test through LittleCMS.
- The decoders of JPEG 2000 and JBIG2 have their own tests; the renderer is tested from the decoded image on.

**The Ghent suite is not a part of the tests.** It is only for an optional look by a person and for measuring the speed. It is not added to the repository: its license requires the legal notice in every copy and a permission for commercial use.

### Benchmark

Run only with an environment variable, as `documentBenchmark` of `UnitTestsTextLayout`, in Release:

- synthetic pages: many text objects, small vector objects, nested groups, soft masks, a scan, shadings in DeviceN, many spot inks;
- optionally the PDF files of a folder given by the variable `PDF4QT_RENDERING_CORPUS`, for example the Ghent suite and common documents without transparency; only the time is measured, no result is judged;
- each instruction set, AVX-512 against AVX2 above all; 1 and all threads; 1000 and 4096 px;
- the two passes against Blend2D alone, with and without the simulated overprint; the share of the marked tiles;
- time and peak of memory.

**Comparison before and after** (owner 2026-12-30), at the end of the third and of the fifth wave: the state before this task (4565d1bf) against the new one, the time and the memory side by side. For each page: the peak while it is prepared and drawn, and what stays in the memory afterwards (scene, compiled page, decoded images, caches). Pages: the synthetic ones, the Ghent suite and common real documents, with scans and photographs; also a walk through a long document and changes of the zoom. The numbers of the old renderer have to be measured before it is removed, a build of 4565d1bf is kept for the normal view.

## 8. Done when

- All rows of chapters 1 and 2 have a passing test, and all unit tests of [chapter 7](#7-tests) exist.
- Every topic of the Ghent suite has a synthetic page that passes, also those whose cause is not known today ([chapter 1](#ghent-output-suite-50)).
- The old renderer is removed and its consumers use the new one.
- The time of a page does not grow with *number of groups or text objects x size of the page*.
- The memory does not grow with the nesting of groups times the size of the page, and the budget holds for hostile documents.
- A part of a page is identical to the same part of the whole page.
- The gate confirms the packed instructions of every kernel in every instruction set and that the sets are not mixed; the tests pass on an emulated processor without AVX.
- A page without transparency is drawn as fast as before; a page with one transparent object pays only for its tiles, without a visible boundary.
- The times and the memory before and after are recorded.

## 9. To decide

- **Priority:** step 0 and the minimum above before the first release and the rewrite in the next version, or the whole rewrite before the release. Recommended: the former, because the rewrite is large and the release does not depend on it.
- **Target time** of a common page at 1000 and 4096 px. After step 1.
- **Pages with `/CS` of the page group but without transparency:** by the specification their colors go through this space, today the view converts them directly. Recommended: directly, else every CMYK page would need the new renderer.
- ~~Overprint in the page view~~ Decided on 2026-12-30: it is simulated by default, a setting turns it off, see [Overprint](#overprint). Only tiles with another ink under the object are computed.
- **Smoothing of edges:** PR 6.5.3 paints every touched pixel, the smoothed coverage does not. Decided: smoothing everywhere, with the minimal widths of [arch/rendering.md](../arch/rendering.md#lines-and-areas-in-pixels). One pixel for every line was tried and makes tables black at a small zoom.
- **Luminosity of ICC-based soft masks** by the specification (Y of XYZ), or by the simple weights as today. Recommended: by the specification.
- **Type 3 glyph with more objects** in a text knockout group: is the glyph one element, or is each of its objects? PR 5.2.7 speaks of glyphs. Recommended: the glyph is one element.
- **The scene for the normal view:** whether `PDFRasterScene` should later replace `PDFPrecompiledPage`, so that a page with transparency is not read twice. After step 11.

**Not a part of this task:** a GPU backend, halftones and transfer functions, printing of separations. Blend2D and `QPainter` draw the first pass, but they are not the base of the new renderer, because they have neither CMYK with spot inks nor the separate shape.
