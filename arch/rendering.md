# Rendering

`PDFPageContentProcessor` ([pdfpagecontentprocessor.h](../Pdf4QtLibCore/sources/pdfpagecontentprocessor.h)) is the single interpreter of page content streams: it decodes the operators, keeps the PDF graphic state and calls virtual `performXxx` hooks. Everything that consumes page content derives from it:

- `PDFPainter` - draws directly onto a `QPainter` (basic transparency only).
- `PDFPrecompiledPageGenerator` → `PDFPrecompiledPage` - a replayable instruction list; the viewer caches it and plays it for fast repaints.
- `PDFTransparencyRenderer` - full transparency groups, blend modes and spot colors, rasterized in software.
- `PDFBLPainter` - a Blend2D `QPaintEngine`, an alternative backend.
- Non-drawing consumers: text layout, the content tree of Edit Content, the JavaScript scanner, image extraction.

A new operator or graphic feature goes into the processor first, then into each painter that needs it.

### What the processor tells to its descendants

Beside the hooks of single objects there are pairs of calls around compound ones; they are paired also when the painting fails. The exact order is in the comments of the header.

- `performBeginFillAndStroke` / `performEndFillAndStroke`: the fill and the stroke of one operator (`B`, text modes 2 and 6), also with patterns, are one object.
- `performBeginTilingPattern` / `performEndTilingPattern`: all cells of a tiling pattern are one group. Alpha, blend mode and soft mask of the painted object belong to this group (`PDFTilingPatternPainting`); a cell starts with the graphic state of the beginning of its parent content and with the initial parameters of the transparency. The space of a pattern and the starting state of its cells belong to the content, which has set the pattern as the current color (`PDFPatternSource` in the graphic state), not to a form, which inherits the color. Only the cells in the visible area are processed: the page within the bounding box of the clip (`getVisibleArea`, `PDFPageContentProcessorState::getClippingArea`), because the size of the painted area is given by the document. A processor whose content is not the page sets its area by `setPageBoundingRectDeviceSpace`.
- `performClipping` gets a path in the user space. `W` clips after the painting operator that ends the path. A clip without an area is `performClipEverything` (its default gives an empty path to `performClipping`), the glyphs of a text object come once at its end by `performTextClipping`.
- The soft mask of the graphic state has its own matrix, that of the moment of `gs` (`PDFPageContentProcessorState::getSoftMaskMatrix`). Both are saved and restored together.

### Lines and areas in pixels

A pixel is painted by the part of its area that a shape covers, so a thin line is pale. A shape that would be too pale to be seen is widened. The rule is in `PDFDeviceGeometry` ([pdfpainterutils.h](../Pdf4QtLibCore/sources/pdfpainterutils.h)), its class comment defines the terms:

| Shape | Smallest width |
| --- | --- |
| Stroke of the line width 0 | 1 pixel (`HAIRLINE_WIDTH`) |
| Other stroke: each axis of the ellipse of its pen | 0.1 pixel (`MINIMUM_WIDTH`) |
| Stroke of an object that is also filled (`B`, text modes 2 and 6), in any color, not of the width 0 | none |
| Filled subpath with an area | 0.1 pixel (`MINIMUM_WIDTH`) |
| Filled subpath without an area (a rectangle of zero height, a line) | 0.25 pixel (`ZERO_AREA_WIDTH`) |
| Glyph, clip, image, stencil mask, `sh` | none |

An area painted by a pattern has the rule of its fill or stroke. The compiled page does not know its zoom, so for patterns it takes a half of a point instead of a pixel (`getPixelSize`). The width 0.1 is measured: a whole pixel, or a quarter of it, makes a dense table on a small page a dark area.

The class also creates the dashes and the points of zero length. Everything that draws the content of a page into pixels has to use it, so that the engines agree; `PDFPainterHelper::drawPath` does it for `QPainter`. A device that keeps the vector graphics (a PDF writer, a printer) gets the paths as they are. `QPainter` rounds a rectangular clip to whole pixels. It stays so: it is fast, and parts of a page with a common edge of their clips have no pale line between them. Only a clip thinner than a pixel would be lost, and it is the work of `PDFPainterClip`: it knows the exact intersection of the nested rectangular clips, cuts the areas of a color by it (so a common edge of an object and of its clip is smoothed only once), and a picture gets the rounded pixels, or the touched ones with the coverage of the clip, if none is left. Everything drawn by `QPainter` under the clips of a page has to go through this class. The hint `Antialiasing` must not change under a clip: `QPainter` creates all clips again without their smoothed edges. The sides of an image are rounded to whole pixels too (`PDFPainterClip::drawImage`), a scan can be divided into strips.

`QPen` refuses a width of 32768 or more. A document with a small matrix can have such a line, so its pen is in another unit (`PDFPainterHelper::getPenUnit`, a power of two), and the path, the dashes and the matrix are scaled to it; the unit of an ordinary line is 1.

### Numbers too large for the paint engines

The coordinates of a hostile document can overflow in its matrices, and the paint engines, `QPainterPath` and the sizes of pictures do not survive it (endless loops, a stack overflow, a division by zero). `PDFDeviceGeometry::Range` is the only rule, everything that draws or clips asks `getRange` / `getDrawablePath` for it:

| Coordinates in the device | Drawing |
| --- | --- |
| Up to 10^9 (`Drawable`) | as they are; but a line larger than 2^21 (`isStrokeDrawable`) and an area with curves larger than 2^20 as in the next row |
| Larger, but finite (`Large`) | the area or the line is cut to a square of ±2^20 pixels, an image to its visible samples (`PDFPainterHelper::prepareImage`) |
| Not finite (`Invalid`) | nothing is painted, a clip hides everything |

A cut curve is divided to lines by the class itself and only near of the square, because the paint engines divide a curve to a limited number of lines, whatever is its size. A line with more than 100000 dashes gets them only up to 2^16 pixels from the origin of the device, with the phase of its length before; it is solid, if there are still too many.

### Stencil masks painted by a pattern

The shape of the mask is a path clipping the pattern, up to `MAXIMUM_STENCIL_MASK_RUNS` runs of samples. `QPainter` needs seconds for a clip of tens of thousands of rectangles, so the pattern under a more complex mask (noise) is drawn to an image, which is multiplied by the mask (`performPatternStencilMaskPainting`); the image has only the visible part of the mask. Such an image is not bitonal any more, but its samples are averaged as those of the mask, also when the images are not smoothed (`isDownscaledAlways` of `PDFPrecompiledPage::addImage`). A constant alpha of a compiled image is kept beside it for the same reason. A processor that does not compose images gets the path of a reduced mask.

### Only one object under a clip

`PDFPrecompiledPage::mergeClips` replaces a clip and the only area filled under it by the filled shape of the clip, when the area covers the clip or has the same shape. It is the most common use of a clip that is not a rectangle; no engine has to clip there, and the smoothed edge is not applied twice.

### Shadings

- The compiled page keeps a shading as a `PDFMesh` ([pdfpattern.h](../Pdf4QtLibCore/sources/pdfpattern.h)). Types 1 and 4 to 7 are triangles of one color. Types 2 and 3 are a `PDFShadingGradient` ([pdfshadinggradient.h](../Pdf4QtLibCore/sources/pdfshadinggradient.h)): the geometry (`PDFShadingGeometry`), the colors (`PDFShadingColors`) and a matrix, no triangles.
- `PDFShadingColors` has any number of components and no knowledge of the shading, so it can hold the colors of any color space. Where the function can jump comes from `PDFFunction::addBreakPoints`; a jump is two stops with the same parameter. A tint transformation of one colorant adds its own break points (`PDFShadingSmoothnessHelper` in `pdfpattern.cpp`); if they are not known, 256 parts are tested, and 64 for ICC profiles and DeviceCMYK, which can go through tables.
- Triangles of types 4 to 7 with a color function or with one component are divided by the variation of these colors (`PDFShadingColors::getVariation`), so no stripe between two equal colors is lost.
- `PDFMesh::paint` draws everything into one opaque picture in the pixels of the device by bands, both paint engines then only draw the picture. The slices of a band are painted by `PDFExecutionPolicy` in the scope `Content`, so a mesh must never be painted by a task of this scope. The paths are painted only by the calling thread.
- The smoothing has 16 samples per pixel at the same places in `PDFMeshRasterizer` and in `PDFShadingGradientPainter`.
- An opaque mesh is written to a vector file (PDF, SVG) as shapes, a translucent one as a picture. The redaction works with triangles (`PDFMesh::paintTriangles`).
- `PDFMesh::setBoundingPath` clips everything (the painted path), `setShadingPath` clips the shading, but not its background (`/BBox` of a pattern with `/Background`).
- Only the part of a shading under the painted path is divided into triangles, and at most into `PDFShadingPattern::MAXIMUM_TRIANGLE_COUNT` ones.

### Blend2D

Blend2D can clip only by a rectangle. Under a clip of another shape the paint engine draws the objects as if there was no clip, and then mixes the result with the saved previous pixels by the mask of the clip (`PDFBLClip` in [pdfblpainter.cpp](../Pdf4QtLibCore/sources/pdfblpainter.cpp)). The mixing is done when something is drawn under another clip or at the end, and only in the tiles touched by the objects. The context draws asynchronously and a flush costs 0.1 ms or more, therefore the objects under a mask are drawn by a second, synchronous context to the same buffer. The first one is flushed before that, only one of the two works at a time, and the mask and the saved pixels are never given to them. An image given to the context is held until the context releases it.

## The tile renderer (in development)

It will replace `PDFTransparencyRenderer`; the plan and the formulas are in [transparency-renderer-speed.md](../roadmap/transparency-renderer-speed.md). No tool uses it yet. An object whose image, shading, pattern or soft mask cannot be prepared is left out with an error.

A page goes through three immutable descriptions, so more threads can draw it at once:

1. **Record:** `PDFRasterSceneRecorder` runs the content processor once and makes a `PDFRasterScene` ([pdfrasterscene.h](../Pdf4QtLibCore/sources/pdfrasterscene.h)): items, groups, clips and soft masks in the space of the page. It does not depend on the resolution, nothing is drawn. Equal soft masks, cells and glyphs are recorded once.
2. **Prepare:** `PDFRasterDrawList` ([pdfrasterdrawlist.h](../Pdf4QtLibCore/sources/pdfrasterdrawlist.h)) is the scene for one matrix and one size: shapes in pixels, clips, colors converted to the blending space of their group, groups without those that have no effect, and the elements of each tile. It runs in one thread and always for the whole page, so its limits give the same picture for every division into tiles.
3. **Draw:** one `PDFTileRenderer` for each thread draws the tiles from the beginning to the end and gives them to a `PDFRasterSink`. Its buffers have the size of a tile and nothing is allocated for an object. The loops over pixels are in `Pdf4QtGraphicsKernel` ([build](build.md#kernels-of-the-renderer)).

The result has the same bits for every size and order of the tiles and for every drawn part. A new part of the renderer has to keep it: a value may depend only on the pixel, never on the tile.

**Coverage** (`PDFRasterShape`, [pdfrastercoverage.h](../Pdf4QtLibCore/sources/pdfrastercoverage.h)) is the exact area of the shape in the pixel, not a number of samples. The outline is normalized before it by `PDFRasterResolver` ([pdfrasterresolver.h](../Pdf4QtLibCore/sources/pdfrasterresolver.h)), so overlapping parts and common edges are not counted twice. Outlines with many edges or crossings are normalized by cells of the page, when they are drawn. A stroke is flattened to lines whose sides are in the tolerance, but the ends of these lines are not perpendicular to the curve. So the caps, the joins between curves and the ends of dashes inside of a curve have the direction of the tangent (`PDFRasterFlattenedCurves`), and a dash knows its place in the curve (`PDFDeviceGeometry::Stroke::positions`). Where a curve is bent tighter than its pen, all its points have it, and the area is the union of all places of the pen (8.5.3.2), also behind the center of the curvature and in a cusp, where the pen turns.

**Clips** (`PDFRasterClips`): nested clips are intersected as shapes by the same resolver, what is too complicated is a mask whose coverage is multiplied. The renderer has its own intersection, because the integer grid of Clipper2 moves the edges and its version 2.0.1 could loop forever on thin shapes (the patch in [vcpkg/overlays/general/clipper2](../vcpkg/overlays/general/clipper2)); the redaction and Blend2D use Clipper2. The proofs of the end and of the error are in the header of the resolver. The budgets (`PDFRasterClipLimits`) are counted in work and bytes, never in time.

**Colors** ([pdfrastercolors.h](../Pdf4QtLibCore/sources/pdfrastercolors.h)): a plane holds tints times alpha, for gray and RGB the complements, so 0 means "nothing is painted" in every plane.

- **Inks:** the caller gives the names of the spot inks of the output (`PDFRasterDrawListSettings::inks`, at most 32); a color with another colorant goes through its alternate space. An ink has the same plane in every group, also in one with another blending space. A soft mask has no inks.
- **Conversion:** `PDFRasterObjectColorConversion` is the only way from a color of an object to the planes of its group, for constant colors, images and shadings. It uses the rendering intent and the black point compensation of the graphic state at the moment of painting (for a group those of its `Do`). The initial intent, and that of an unknown name, is RelativeColorimetric (ISO 32000-2, 8.6.5.8). Equal colors of a tile are converted once. Two objects are one space only by `PDFAbstractColorSpace::equals`, which compares everything a color depends on, also the functions of the tints (`PDFFunction::equals`); it takes at most a few percent of the time in which such a space is read. A component out of the range of its space is limited first (8.6.5.6), LittleCMS would extrapolate it. The ranges of an ICCBased space without a valid `/Range` are those of the space of its profile (`PDFICCBasedColorSpace::getProfileRanges`, L\*a\*b\* is not 0 to 1); a profile that the color management refuses is an error also in the new renderer. A name of the resources that only stands for a device color space (`/CS0` = `/DeviceCMYK` or `[/DeviceCMYK]`, also under an uncolored pattern) is resolved by `PDFPageContentProcessor::findColorSpaceObject`, so it has the default color space, the initial color and the overprint mode of the direct name. For profiles of the version 4, LittleCMS always compensates the black point for the intents Perceptual and Saturation, whatever `/UseBlackPtComp` says.
- **Overprint:** each paint has a mask of the components that it keeps (`PDFRasterDrawPaint::kept`): the source color of such a component is the color of the backdrop. That is the implicit group of 11.7.4.3 for every blend mode. A source of colors tells what its color space specifies by `getPaintedComponents`; a tiling pattern paints everything (Table 146, the last row). The nonzero overprint mode applies to a color given in DeviceCMYK, also when `/DefaultCMYK` has replaced it (`PDFRasterPaint::isDefaultCmyk`), as long as this is the space of the group and nothing is converted; a color given directly in the ICCBased space paints all process components (8.6.5.7, our choice). An overprinted object depends on the backdrop, so the shortcuts for groups with Normal only do not apply to it.
- **Sinks** ([pdfrastersink.h](../Pdf4QtLibCore/sources/pdfrastersink.h)): `PDFRasterImageSink` is the picture of a device without spot inks. `PDFRasterInkSink` keeps the amounts of the inks in 16 bits, `PDFRasterInkPicture` makes the picture on the paper from them, again after a change of the visible inks without drawing the page. `PDFRasterCoverageSink` only adds the amounts, as whole numbers, so the result does not depend on the threads.
- **Content filter** (`PDFRasterContentFilter`): kinds of objects and of source color spaces that are not drawn. It never applies inside of a soft mask.

**Images.** `PDFDecodedImage` ([pdfdecodedimage.h](../Pdf4QtLibCore/sources/pdfdecodedimage.h)) has the samples as they are in the document, with the mask in its own resolution, and creates reduced levels at the first need. All who draw the image share one object: the page, its cells and soft masks, every zoom. It knows no renderer. The levels created in the preparation are a part of the budget of the page (`PDFRasterPreparation`); without it an image is drawn from its samples, slower and never left out. `PDFRasterImageFactory` ([pdfrasterimage.h](../Pdf4QtLibCore/sources/pdfrasterimage.h)) makes the source for one matrix:

- The order is reduce, `/Decode`, remove `/Matte`, convert. Only the drawn pixels go through the color management.
- The reduced samples are numbers of 16 bits, so an image with one component has at most 65,536 colors. The color management needs a hundred nanoseconds for a color, so `PDFRasterImageColors` keeps the tints of each value that some tile has needed, for all the images with the same conversion on the page. The numbers are the same as without it. The table is made only for 65,536 pixels and more, from the optional part of the budget. The pixels are those really painted (`PDFRasterDrawList::addDrawing`): the list of the page tells its sources the pixels of their objects, a pattern passes to the lists of its cells the visible part of the cell with the mean number of its repetitions, and a soft mask the area of its objects. So nested patterns multiply, and a cell that is mostly cut away does not get a table. Only the speed may depend on these numbers, never a bit of a color.
- Parallel to the axes (also mirrored or turned by 90 degrees) a pixel is the exact mean over its area, an enlarged image has the sample under the middle of the pixel. Other matrices divide the image into cells of about a pixel and interpolate them.
- Colors are weighted by their alpha, so what a mask hides does not leak into a reduced picture.
- The sides parallel to the axes are rounded to whole pixels, so strips of a scan have neither a gap nor an overlap. An image that would disappear keeps its exact area.
- Images beside each other with an area thinner than a pixel among them (strips of a scan) are one object with one source (`PDFRasterImageStrips`), if they fill a rectangle: bands one above another, each of them divided into images side by side, or the other way. Sides that differ by less than 0.05 px (or a quarter of the thinner one) are the same, a gap between them has no effect. Inside of it their areas are exact, the shape of a pixel is the sum of their parts in it, the opacity and the color are the means by these parts, so each image can have its own mask and opacity.
- The outer sides of such an object are rounded as those of one image, and an image that stays alone never depends on its neighbors. So opaque images that cover an area without gaps paint each pixel with its middle in the area completely, whatever their order, sizes and the objects between them are: the middle is inside of one of the objects. Two exact areas in one pixel would give only `1 - (1 - a)(1 - b)`.
- Known limit: transparent images thinner than a pixel that cannot be one object (a gap, another width, an unfinished band, another blend mode, `AIS`, soft mask, pattern, color of a stencil, clip that is not a rectangle, or another kept component of the overprint) can paint a row of pixels twice, once by a rounded image and once by an exact area.
- Known limit: the strips of a picture that is not parallel to the axes have smoothed sides, each alone, so a lighter line is at the common sides (alpha 0.75 at least for opaque strips), as between any two shapes with a common edge.
- `/Mask`, a color key and a stencil are the shape, `/SMask` is the opacity (the shape with `AIS`).

**Shadings.** `PDFRasterShadingFactory` ([pdfrastershading.h](../Pdf4QtLibCore/sources/pdfrastershading.h)) computes the color for the center of each pixel. Equal colors of a tile are converted once.

- `/BBox` and the painted area of the types 1 to 3 are clips (exact area), so the common edge of two of them is not counted twice.
- **Types 2 and 3 are interpolated** (`PDFRasterShadingInterpolation`; ISO 32000-2, 10.7.3), the others are exact. Between exact nodes (two to four in a pixel, at most 4096 parts) the final planes, that is the result of the functions, of the tint transformation and of the conversion, are linear with an error of at most 1/1024. The error is tested between the nodes; where it is larger, at the known jumps of the function and where the function fails, the pixels are computed exactly. The nodes depend only on the shading, never on the tile or on the drawn part, and they are computed when the first pixel needs them. Exact colors have the shadings shorter than 16 pixels or parallel to the pixels, those whose objects in the list have fewer than four pixels for a node (`PDFRasterSource::addObject`, `finishObjects`), and those over an eighth of the memory of the preparation (`PDFRasterPreparation::takeOptionalMemory`). `PDFRasterShadingLimits::isInterpolated` switches it off for the tests.
- Not guaranteed: a peak of a PostScript function or of a tint transformation that is narrower than the distance of the nodes: a half of a pixel at most, about one pixel when the axis has more than 3000 pixels.
- Types 4 to 7 (`PDFRasterShadingMesh`, [pdfrastershadingmesh.h](../Pdf4QtLibCore/sources/pdfrastershadingmesh.h)): the list keeps only the triangles and patches of the document. A patch is divided in the tile by numbers that depend only on the patch, an outer curve by numbers that depend only on the curve, so neighbors have the same points. The side of an edge is computed from its ends in a fixed order: no gap and no overlap, also with an opacity.
- A pixel has the color of the topmost item in its center (in a fold the largest v, then the largest u). Only pixels touched by an edge without the same number of triangles on both sides are smoothed, by 64 samples.
- A mesh over the budget of the preparation or over a limit is refused as a whole with an error, a part of it is never missing silently. The read data are shared by all matrices of one mesh (`PDFRasterPreparation::meshes`).

**Soft masks and tiling patterns** ([pdfrastersoftmask.h](../Pdf4QtLibCore/sources/pdfrastersoftmask.h), [pdfrasterpattern.h](../Pdf4QtLibCore/sources/pdfrasterpattern.h)): the group of a mask and the cell of a pattern are nested draw lists (`PDFRasterDrawListRoot`), drawn by the same renderer in its working memory. Clips, errors and the budget are common with the list of the page.

- A mask is computed once for a tile, only in the area of the objects that use it. Its group does not see the blend mode, the alphas and the mask of the state in which it was set. Outside of the group the value is that of `/BC` (with `/TR`).
- A cell is prepared once and drawn moved by the step (`Rows::offset`), which is not a whole number of pixels. A source or a mask that cannot be moved says it by `isMovable`; the cell is prepared for each place then. Cells at whole pixels are drawn once and copied.
- **Touching cells have no line between them:** in a cell every coverage (shapes, glyphs, clips, masks) is that of the part of the pixel inside of `/BBox`, and the coverage of the box is applied once, to the result (`PDFRasterDrawList::isBoxApplied`). New code that computes a coverage in a cell has to do the same (`divideByBox`). Each cell is a group, so the result does not depend on its elements or on the shortcuts.
- Cells without a common area are added, the others are painted over each other. Cells that overlap only in one direction are first added in the other one (`PDFRasterLattice::Overlap`).
- A box larger than the step by the rounding of a producer is not an overlap: a strip up to 1/8 of a pixel (of the step, if the cells are smaller than a pixel) is added too, and where the shape of the sum is over 1, the pixel is the mean of its cells by the areas (`PDFTileRenderer::limitPlanes`). Nothing in the strip is lost: a color that the next cell would hide has the weight s / (1 + s) in the pixel, where s is the width of the strip. It is decided once, by the matrix without the translation (`PDFRasterLattice::isDisjoint`).
- Known limit: the contents of a narrow strip whose shape is under 1 (`/AIS true` with `/ca` or a soft mask, a figure that covers a part of the pixel) are counted twice, because the sum is not over 1: they are larger by the part s, and (1 + s)^2 times where the strips of both directions meet (the alpha 0.551 instead of 0.5 for s = 0.05).
- Known limit: cells with a wider strip under one pixel have a line at their sides, because the coverages of two sides in one pixel are united as of any two objects: up to 0.19 lighter, 0.21 at the corners and 0.27 for cells of 0.2 pixels.
- An image in a cell has its sides at the box or behind it cut by the box, only the inner ones are rounded; in a pixel at the side of the box the middle of the part inside of the box decides. The sides are rounded when the cell is drawn (`PDFRasterImageArea`, `PDFRasterImageFactory::getPaintedArea`), so a cell with images is prepared once and moved, and the picture is that of a cell prepared for the place. Images beside each other are one object in a cell, if one of them is thinner than a pixel at any place, not only at the drawn one.
- Prepared for each place, so refused with a hundred thousand of them, is a cell with a clip by a text or by a path that is multiplied as a mask, an outline that is normalized by the cells of the page (thousands of edges) and a shading under such a clip. It also holds for the patterns around it.
- Known limit: a pattern in the cell of another pattern is a source of colors for whole pixels, so where the sides of both cells lie in one pixel, their areas are multiplied.
- Known property: a filled subpath thinner than 0.1 pixel is widened to it (the table in [Lines and areas in pixels](#lines-and-areas-in-pixels)) also in a cell, so a small dense hatch is a little darker than its exact area.

**Budget:** what is computed and kept in the preparation (levels of images, read meshes, masks, cells) takes its part from `PDFRasterPreparation::takeBudget`, common for the whole page. The repetitions of cells, meshes and masks in the drawing are limited by `getLimitedWork`. An object over the limit is left out as a whole with an error. The ordinary elements of the page are limited only by their number so far.

What a caller and a new source of colors have to do:

- Errors are at two places, `PDFRasterDrawList::getErrors` (the preparation) and `PDFTileRenderer::getErrors` (the drawing). Read both, and the errors of the recorder.
- A clip is prepared by the first question for it. A source (`PDFRasterSource`) or a soft mask (`PDFRasterMask`), which draws under clips, asks `PDFRasterClips::getBounds` for each of them while it is created by the `PDFRasterSourceFactory`; after `endPreparation` it is too late, and no thread gets the clips before it.
- Working memory of a tile comes from `PDFTileRenderer::getMemory` and its size is told before by `getMemorySize(tileSize)`.

## Caches

Data derived from a document are neither held by `PDFDocument` nor global: they are separate objects created where the pages are processed and passed to the processors - `PDFFontCache` and `PDFICCProfileCache` (decoded ICC profiles; also passed to the creation of color spaces and patterns, may be `nullptr`). Each belongs to one version of the document: call `setDocument` for each new version.

A content processor does not own the realized fonts it used (a font removed from the font cache must be released): a font is held only while a text is drawn. The painter paths of glyphs are stored under the identifier of the outline (`PDFGlyphOutline::getId`, never reused), not under its address. Glyphs shared by threads are plain immutable `PDFGlyphOutline`; each processor creates its own `QPainterPath` from them, because the const functions of `QPainterPath` write into its data (and before Qt 6.10 copies share them).

## Print production (step 7b of phase 2)

`PDFTransparencyRenderer` is the renderer of Output Preview and Ink Coverage (`PDFOutputPreviewAnalyzer`, [pdfoutputpreviewanalyzer.h](../Pdf4QtLibCore/sources/pdfoutputpreviewanalyzer.h)); it measures the page as it is printed:

- **Overprint** (ISO 32000-2, 8.6.7, 11.7.4.3, 11.7.4.4, Table 146): `OP` / `op` apply to the elementary objects (fills, strokes, text, images, shadings), never to the compositing of a transparency group. The nonzero overprint mode (`OPM 1`) applies only when the source color space is DeviceCMYK and the blending space of the group is DeviceCMYK too, and never to images or shadings (`isNonZeroOverprintAllowed`). A page group in RGB is measured in the process inks of the output, not as RGB "inks". The colorant `/None` paints nothing, `/All` marks every ink, spot inks too. The spot inks are found by `PDFResourceWalk` (pages, forms, appearance streams, patterns, Type 3 fonts, soft masks), not only in the resources of the page.
- **Printed annotations** (Q7.8 a): after `processContents`, `processPrintedAnnotations` paints the normal appearance of every annotation with the flag *Print*, not *Hidden*, and not a reply (12.5.3, Table 167), its optional content by the activity of the renderer, placed by 12.5.5 with the initial graphics state of the page. An annotation without an appearance stream is not painted (a warning; `NOTES.txt`), NoZoom is ignored as for printing, NoRotate keeps it upright. The errors of the appearance streams are problems of the page: those of `reportRenderError` and those, which the parser adds itself (`getRenderErrors`).
- **Ratios** (Q7.6, R7-8): the ink inside of the TrimBox (else the CropBox, clipped by the MediaBox, 14.11.2) over the area of that box; the areas in mm² are of the whole page.

## Soft proof per tab

The soft proof is a state of one document tab (`PDFAppDocumentSoftProof`, Q7.10): it is applied to the color management of the view of that tab only, after its settings are read. Every other consumer takes the color management without it (`PDFCMSSettings::withoutProofing`, `PDFAppDocumentSoftProof::createCMSWithoutProofing`): printing, exports, thumbnails, the runs of tools (`PDFAppToolRunEnvironment::cms`), the page pictures of the tools (page stage, before / after overlay) and the pictures of Object Inspector. The canvas of the tab shows the proof also while another tool is open over it. Each `PDFLittleCMS` has its own LittleCMS context and creates its profiles and transforms by the `…THR` functions, so the alarm color of the gamut check of one tab never reaches another one (B200, R7-16).

A DeviceCMYK color outside of the page content (annotations, default appearances, swatches, pictures of files) goes through `PDFDeviceColorConversion` ([pdfcolorspaces.h](../Pdf4QtLibCore/sources/pdfcolorspaces.h)): `getColorFromCMYK` with the color management where there is one, else ISO 32000-2, 10.4.2.5, so it equals the same color of the page. Never `QColor::toRgb` or `QColor::toCmyk` of a CMYK color, nor a conversion of a `Format_CMYK8888` image by Qt: Qt has another formula, (1 - c)(1 - k).

The installed ICC profiles (`PDFCMSManager::listExternalProfiles`): Windows by its color system; Linux and macOS by `getSystemProfileDirectories` (a pure function of the platform, the home folder and `XDG_DATA_HOME` / `XDG_DATA_DIRS`) walked by `findProfileFiles` (subfolders to depth 8, one visited set of canonical paths, at most 1024 folders and files); the folder of the settings keeps only its own `*.icc` files.

## Widget layer

`PDFDrawSpaceController` lays the pages out in millimeters (zoom independent, block based), `PDFDrawWidgetProxy` maps that space to widget pixels, and `PDFAsynchronousPageCompiler` / `PDFAsynchronousTextLayoutCompiler` ([pdfcompiler.h](../Pdf4QtLibWidgets/sources/pdfcompiler.h)) compile pages on worker threads into a size-limited cache. Long operations honor `PDFOperationControl` for cancellation and report through `PDFProgressSink`. Thread fan-out is centralized in `PDFExecutionPolicy` ([pdfexecutionpolicy.h](../Pdf4QtLibCore/sources/pdfexecutionpolicy.h)), which leaves a thread to the canvas.
