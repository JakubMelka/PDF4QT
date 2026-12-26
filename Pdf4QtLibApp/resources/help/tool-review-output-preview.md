---
title: Output Preview
category: tools
order: 86
summary: Separations, overprint and color warnings of a page.
keywords: output preview, separations, color separations, overprint, spot colors, pantone, cmyk, prepress, print check, rich black, coverage warning, total area coverage, tac, plates, heat map, shape channel, opacity channel
related: /tools/review.output-preview, /tools/review.ink-coverage, /tools/review.soft-proof, /help/color-management, /help/tools
---
Output Preview shows how a page will be printed ink by ink. Use it before you send a document to a print shop: it shows which inks are used, whether a black text is really only black, and where there is too much ink. Nothing in the document changes and nothing is saved.

For the amount of ink on all pages use [Ink Coverage](/help/tool-review-ink-coverage). To see how the colors will look on paper use [Soft Proofing](/help/tool-review-soft-proof).

### The words of the print shop

| Word | Meaning |
| --- | --- |
| Process inks | Cyan, magenta, yellow and black (CMYK). Color printing mixes other colors from these four |
| Spot color, spot ink | A ready-mixed ink with its own name, for example a Pantone color of a logo. Each one costs extra |
| Plate, separation | The part of the page printed by one ink. A page in four colors has four plates |
| Tint | How strong an ink is at one place, 0 to 100 % |
| Overprint | An ink is printed over the ink below it. Without overprint the ink below is left out |
| Rich black | Black mixed with other inks. It looks deeper on large areas, but it makes small text blurred when the plates do not fit exactly |
| Total coverage | The sum of all inks at one place, up to 400 % for four inks. Too much ink does not dry |

### Step by step

1. Open the document and go to the page you want to check. Click **Tools** in the toolbar and choose **Output Preview**. Or press **Ctrl+K**, type *output preview* and choose the document on the page of the tool.
2. Look at **Inks** at the left. **Process Inks** and **Spot Inks** list the inks of the whole document; **Page mm²** says how much of each is on this page, 0.00 means none. An unexpected spot ink in the list means an extra plate.
3. Uncheck an ink to leave its plate out of the picture, or uncheck the whole group and check a single ink to see only its plate.
4. Move the pointer over the page. **At cursor** shows how strong every ink is at this place, **Under the cursor** at the right shows the color and the sum of the inks.
5. Click **Separations** in the toolbar and choose **Coverage Warning**. Places with too much ink are painted in the alarm color.
6. Click the picture of the page and press **Page Down** to check the next page, **Page Up** for the previous one.
7. Click **Close**. You find problems here, but you correct them in the program the document was made in, or in [Edit Content](/help/tool-edit-content).

The whole page is always fitted into the window, it cannot be zoomed here.

### The modes

The first button of the toolbar has the name of the current mode and opens the list:

| Mode | What it shows |
| --- | --- |
| **Separations** | The page as the checked inks print it |
| **Coverage Warning** | The places where the inks together exceed the **Coverage limit**, in the alarm color. The limit is 300 % at first; ask your print shop for the right one, it depends on the paper |
| **Rich Black Warning** | The places where black is at least the **Rich black limit** (95 % at first) and cyan, magenta or yellow is there too |
| **Ink Coverage** | A heat map of the sum of the inks, from blue (no ink) to red (the highest coverage of this page). **Distribution** at the right explains the colors |
| **Shape Channel** | White where any object of the page is, black where the paper is untouched |
| **Opacity Channel** | White where the content is fully opaque, darker where it is more transparent, black on empty paper. Helps to find forgotten transparency |

The right panel of the two warnings has the limit, the **Alarm color** (red at first) and the areas **Within the limit** and **Over the limit** in mm².

> [!NOTE] Only checked inks count
> The warnings, the heat map and **Total coverage** count only the inks that are checked in **Inks**. Check all of them before you judge the total coverage.

### The other buttons

- **Content** – which kinds of objects are drawn: **Images**, **Text**, **Vector Graphics**, **Shading Patterns** (color gradients) and **Tiling Patterns** (repeated tiles). Uncheck the others to see, for example, only the text.
- **Simulate Separations** (on at first) – every spot ink is a plate of its own. When it is off, the spot colors are converted to the process inks, as when the document is printed in four colors only.
- **Paper Color** – shows the page on colored paper. Choose **White**, **Cream**, **Gray** or, by **+**, any color at the right.

Overprint is always simulated. The page is shown as it is printed: with the annotations that are printed and the layers that are visible in print. Colors that are not made of inks (RGB) are converted with the profiles of [Color management](/help/color-management).

The column **Page mm²** is the area of the ink on this page, weighted by its tint: 10 mm² with 50 % count as 5 mm².

### Typical checks

- **Is the black text only black?** Choose **Separations** and uncheck **Black**. Pure black text disappears; what is still there is mixed from other inks. Or point at a letter and read **At cursor**.
- **Is there a spot color I do not want to pay for?** Look at **Spot Inks**. Uncheck everything except one spot ink to see where it is used.
- **Did an object disappear?** A white object set to overprint is invisible in print. Compare the picture with the normal view of the page.
- **Is the ink within the limit of the print shop?** Choose **Coverage Warning**, enter the limit and look at **Over the limit**.

### When something does not work

| What you see | What to do |
| --- | --- |
| *Rendering page …* | The plates are being computed, wait |
| *Page … was rendered with … errors* | A part of the page is damaged; the preview may differ from the print |
| *Page … cannot be rendered* | The page is too damaged to be shown |
| *Only … spot inks can be shown* | At most 26 spot inks can be plates of their own. The others are gray in the list and converted to process inks |
| *Spot inks are not simulated* | Turn **Simulate Separations** on to see them as separate plates |

A locked document and a document with restrictions can be checked too.

### Assistants

An AI assistant can read the inks and the warnings of a page, see [What assistants can do](/help/ai-tools).
