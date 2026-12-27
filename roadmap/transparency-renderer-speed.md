# Speed up PDFTransparencyRenderer

**Priority:** P1. **State:** planned, nothing is done yet.

**Goal:** `PDFTransparencyRenderer` draws common pages several times faster, with the same result. It is the renderer of *Output Preview*, *Ink Coverage* and the preview of *Edit Content*, so its speed is what the user waits for there. It is also a candidate for the renderer of all pages ([High-quality rendering](roadmap.md#2-high-quality-rendering)).

**Where the list comes from:** reading of the code (2026-12-26). Nothing was profiled. The order below is an estimate of the gain against the work, and the measurement (step 1) may change it.

The code is in [pdftransparencyrenderer.cpp](../Pdf4QtLibCore/sources/pdftransparencyrenderer.cpp) and [pdftransparencyrenderer.h](../Pdf4QtLibCore/sources/pdftransparencyrenderer.h), if not said otherwise.

## Overview

| Step | Task | Expected gain | Size of the change |
| --- | --- | --- | --- |
| 1 | [Measurement](#1-measurement) | None, but nothing else can be judged without it | Small |
| 2 | [Loops over the bitmaps by rows](#2-loops-over-the-bitmaps-by-rows) | High on every page | Small |
| 3 | [Groups only in the area of their content](#3-groups-only-in-the-area-of-their-content) | The highest on pages with text and with nested groups | Medium |
| 4 | [Clipping and path masks](#4-clipping-and-path-masks) | High on pages with text and many small objects | Medium |
| 5 | [Blending of a pixel](#5-blending-of-a-pixel) | Medium to high | Medium |
| 6 | [Threads](#6-threads) | Depends on the number of cores | Medium |
| 7 | [Soft masks](#7-soft-masks) | High, but only on pages that use them | Medium |
| 8 | [Images](#8-images) | High on scans and repeated images | Medium |
| 9 | [PDFColor](#9-pdfcolor) | Small here, higher in shadings with many inks | Medium, the whole library |

Each step is a separate commit with the times before and after it.

## 1. Measurement

- A benchmark that renders given pages and reports the time of each phase (groups, masks, blending, soft masks, images). It runs only when an environment variable is set, as `documentBenchmark` of `UnitTestsTextLayout` does, and only its Release times count: the access to a pixel is checked by assertions in Debug.
- Pages to measure: plain text with many text objects, vector graphics with many small objects, nested groups, soft masks, a scan, shadings in DeviceN, a page with several spot inks. Sizes: 1000 px and 4096 px, the limit of *Output Preview*.
- A dump of the resulting float bitmap and of its active color mask, so that the results before and after a change can be compared pixel by pixel.
- A profile of the slowest pages. Correct the order of the steps by it.

## 2. Loops over the bitmaps by rows

The bitmaps are stored by rows, but many loops go over `x` outside and over `y` inside. Each step then jumps over a whole row, so almost every access misses the processor cache.

**To do:** exchange the loops in `PDFFloatBitmap::blend` (the most important one), `PDFDrawBuffer::clear`, `removeInitialBackdrop`, `performBeginTransparencyGroup`, `PDFFloatBitmapWithColorSpace::convertToColorSpace`, `copyChannel` and the `extract...` functions. The pixels do not depend on each other, so the result must be identical to the last bit.

## 3. Groups only in the area of their content

`performBeginTransparencyGroup` copies the backdrop of the whole page twice and creates a new draw buffer of the whole page. `performEndTransparencyGroup` removes the backdrop, blends the group and creates another draw buffer, again over the whole page. The size of the content does not matter.

Text knockout is on by default (`TK`, ISO 32000-2, 9.3.8), so `performTextBegin` does this **for every text object** (`BT` ... `ET`), even for one word. An A4 page 4096 px high in CMYK takes about 330 MB per bitmap, which is about 1 GB of memory to fill at the beginning of each text object.

**To do**

- Keep the rectangle changed by each group. Copy, convert, unblend and blend only inside it, and do nothing for a group that has drawn nothing.
- Allocate the bitmaps of a group only for the bounding box of its content, and reuse the buffers instead of creating new ones. This is also the fix proposed in item 59 of [SECURITY_TODO.md](SECURITY_TODO.md), so do both together, with the budget of memory and the limit of nesting described there.
- Consider leaving out the group of a text object where it has no visible effect: the Normal blend mode, alpha 1, no soft mask, no overprint. The result is **not** always identical: the smoothed edges of overlapping glyphs, and of the fill and the stroke of one glyph, are composited differently. Decide by a comparison of pixels whether the difference is acceptable.

**Watch out:** the page group is converted and measured as a whole (`saveOriginalImage`, `filterColorsUsingMask`), and the luminosity soft mask has a defined value outside of its group too (`/BC`).

## 4. Clipping and path masks

`rasterizePathToMask` creates an ARGB image and a `QPainter`, draws the path and copies the alpha into another array. It is called for the clipping path and for the painted path, for each tile of each object, and text is painted glyph by glyph. The clipping path is drawn again each time, although it usually does not change between the objects and is often only a rectangle.

**To do**

- A fast way for a rectangular clip aligned with the pixels: intersect the rectangles, no mask.
- No mask for a tile that lies completely inside the clip, and no work for a tile completely outside of it.
- Keep the mask of the clip for the state of the clipping, and create it again only when the clip changes.
- Draw directly into an image with 8 bits per pixel (`QImage::Format_Alpha8`) without the second copy.
- `performClipping` intersects the paths by `QPainterPath::intersected`, which is slow for complex paths and creates even more complex ones. Consider multiplying the masks in place of it. The smoothed edges then differ slightly.

**Possible defect to verify first:** when two clipping paths do not overlap, their intersection is an empty path. `performClipping` and `rasterizePathToMask` take an empty path as *no clipping*, so content that should be hidden would be painted. Write a test with two disjoint clips. The state "everything is clipped" needs its own flag, which the fast way needs as well.

## 5. Blending of a pixel

`PDFFloatBitmap::blend` handles all cases in one loop. For each channel of each pixel it selects the blend mode, which depends on the overprint, and calls `PDFBlendFunction::blend` from another source file, so the compiler cannot insert it into the loop.

**To do**

- Skip a pixel whose source shape and opacity are both zero. It is most of the area around a glyph. The target does not change in it, in a knockout group neither; check that its active color mask stays the same too.
- A separate loop for the most common case: the Normal blend mode without overprint. The general loop stays for the others.
- Decide what is the same for the whole region (the blend mode, the overprint, knockout, additive or subtractive colors) before the loop, not in it.

## 6. Threads

A single page is drawn practically in one thread. The flag `MultithreadedPathSampler` is set only by the plugin of the old applications; *Output Preview*, *Ink Coverage* and the preview of *Edit Content* do not set it. Turning it on is not the solution: it divides only the cheap copying of the color into tasks of one row, already from 128 pixels, while the masks and the blending stay in one thread.

**To do**

- Divide the blending and the operations over whole bitmaps into bands of rows, by `PDFExecutionPolicy`, only from a size where it pays off (to be measured).
- Then remove the flag and its threshold, or give them a new meaning.

**Watch out:** *Ink Coverage* already draws the pages in parallel. A `QPainterPath` must not be used by more threads at once, so the masks cannot simply be drawn in parallel from one path ([arch/conventions.md](../arch/conventions.md)). Do this step after steps 2 to 5, or the threads only hide the unnecessary work.

## 7. Soft masks

Each `gs` with a soft mask creates a new renderer of the size of the whole page in `processSoftMask`, also when the same mask is set again.

**To do**

- Keep the last created masks. The key is the mask object together with everything that changes its result: the transformation matrix, the graphic state taken over by the mask and the size of the bitmap.
- Draw the mask only in the area where it can be used. Outside of its group it has one constant value.
- Compute the transfer function in advance into a table. The table has to be fine enough, or exact values have to be kept for functions with steps.

## 8. Images

- `getColoredImage` reads each component of each pixel by `PDFBitReader`. Add a fast way for 8 bits per component without `/Decode`.
- `convertImageToBlendSpace` creates another full copy. Convert only the part of the image that is visible.
- An image used repeatedly on a page is decoded and converted again each time. Keep the converted images within a limit of memory, as a separate object passed to the renderer ([arch/rendering.md](../arch/rendering.md), Caches).
- `performFillFragmentFromTexture` transforms each pixel by the whole matrix. For an affine matrix it is enough to compute the start of the row and add a step; the error must not accumulate over a long row.

The related slow `PDFAbstractColorSpace::getImage` belongs to [High-quality rendering](roadmap.md#2-high-quality-rendering).

## 9. PDFColor

`PDFColor` is `PDFFlatArray<PDFColorComponent, 4>`: four components inside and the others in a `std::vector`. The components are not in one block of memory, so each access has a branch and a color cannot be passed as a `PDFColorBuffer` without a copy. With more than four components (DeviceN, or process colors together with spot inks) each copy allocates memory.

This is not the reason why the renderer is slow. It matters more in the shadings ([pdfpattern.cpp](../Pdf4QtLibCore/sources/pdfpattern.cpp)), where colors are created for each sampled pixel and mixed for each triangle.

**To do**

- First only `PDFMappedColor` of the renderer: a continuous array read by a pointer in `performPixelSampling`.
- Then, if the measurement of the shadings confirms it, `PDFColor` as a continuous array without allocations. Two variants: a fixed capacity of `PDF_MAX_COLOR_COMPONENTS` (32), or a small internal buffer that moves as a whole to the heap when it is exceeded. The fixed capacity needs a check in the parser of the color spaces, so that a document with more colorants is refused and never writes outside of the array.

**Defects of `PDFFlatArray` found on the way** ([pdfflatarray.h](../Pdf4QtLibCore/sources/pdfflatarray.h)), to be fixed also without this step:

- `get<index>()` returns the item at `size()` instead of `index`. Nobody calls it now: fix it or remove it.
- `resize` to a smaller and then to a larger size leaves the old values in the internal part, while the external part is filled with zeros.

## Done when

- The benchmark exists and the times before and after are recorded for each step.
- The results are identical pixel by pixel; every deliberate difference (steps 3 and 4) is described and approved by the owner.
- `UnitTestsTransparencyRenderer`, `UnitTestsOutputPreview`, `UnitTestsInkCoverage` and the tests of the content editing that use the renderer pass. New tests cover the disjoint clips, a group without content, nested groups with small content and a repeated soft mask.
- The time of a common text page no longer grows with the number of its text objects times the size of the page.

**To decide:** the target time of a common page. It comes from the first measurement.
