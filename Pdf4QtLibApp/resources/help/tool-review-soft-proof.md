---
title: Soft Proofing
category: tools
order: 87
summary: Simulate the colors of a print and check the gamut.
keywords: soft proof, soft proofing, proof, print colors, colors look different in print, gamut, gamut check, out of gamut, icc profile, color profile, cmyk simulation, fogra, swop, gracol, rendering intent, paper white, prepress
related: /tools/review.soft-proof, /tools/review.output-preview, /help/color-management, /help/tools
---
Soft Proofing shows on the screen how the colors of a document will look when they are printed. A printing press cannot print every color a screen shows – bright blues, greens and oranges are often duller on paper. Here you see it before you pay for the print. **Gamut Check** marks the colors that cannot be printed. The document and its file do not change.

To see the single inks and too much ink, use [Output Preview](/help/tool-review-output-preview).

### What you need

A **CMYK profile** of the press and paper: a small file (`*.icc`) that describes which colors they can print. Ask the print shop which one it uses, for example a FOGRA, GRACoL or SWOP profile. PDF4QT brings none, but your system may have some, and a document made for printing can have its own (its *output intent*). To add a profile, put its file into a folder and choose the folder as **Additional profile directory** in [Settings › Color management](/settings/color-management#additional-profile-directory).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Soft Proofing**. Or press **Ctrl+K**, type *soft proof* and choose the document on the page of the tool. The proof is on at once: the middle shows the page in the colors of the print.
2. Click the button with the name of the profile in the toolbar and choose the profile of your press.
3. Click a page in **Pages** at the left to see it.
4. Click **Soft Proof** off and on to compare the screen colors with the print.
5. Click **Gamut Check**. The colors the profile cannot print are painted in the **Alarm color** (red at first). Choose another one at the right when the page itself is red.
6. **Close** ends the proof and shows the document as before. **Keep Proofing On** closes the tool too, but the document in the tab stays in the colors of the print.

> [!TIP] Zoom in
> The tool always shows the whole page. To look closer, click **Keep Proofing On** and zoom in the document.

### The buttons

| Button | What it does |
| --- | --- |
| **Soft Proof** | Shows the page as the profile would print it |
| **Gamut Check** | Paints the colors out of the *gamut* – the range of colors the press can print. It also works without **Soft Proof** |
| The profile | **From this document** lists the profiles stored in the document, **CMYK profiles** those of your system and of your folder. A profile that cannot be used is gray and says why. At first it is the profile of the document, else the first one of the list |
| The rendering intent | How colors that cannot be printed are replaced, see below. **Relative colorimetric** at first |

| Rendering intent | When to choose it |
| --- | --- |
| **Relative colorimetric** | The usual choice: the colors that can be printed stay exact, the others change to the nearest one |
| **Absolute colorimetric** | The same, and the white of the paper is simulated too – the page looks slightly yellow or gray |
| **Perceptual** | Photos: all colors shift a little, so the differences between them stay visible |
| **Saturation** | Charts: the colors stay vivid, but less exact |
| **Auto** | Uses the **Rendering intent** set in [Settings › Color management](/settings/color-management#rendering-intent) |

Ask the print shop which intent it uses. More about it is in [Color management](/help/color-management#rendering-intents).

### Turn a kept proof off

With **Keep Proofing On** the status bar of the document shows *Soft proof: …* with the name of the profile.

1. Click it. Soft Proofing opens again with the settings of the proof.
2. Click **Soft Proof** to turn it off.
3. Click **Close**.

To proof with another profile, choose the profile there and click **Keep Proofing On** again. The gamut check always ends with the tool.

### Only on the screen

The proof belongs to the tab of the document. Printing, exports, the thumbnails and the other tools never use it, and it is not saved. The colors on your screen are only as exact as the screen itself; for a binding result ask the print shop for a printed proof.

### When something does not work

| What you see | What to do |
| --- | --- |
| *No CMYK profile found* | Get the profile of the print shop and add its folder in [Settings › Color management](/settings/color-management#additional-profile-directory), then open the tool again |
| *Soft proofing needs the Little CMS 2 color engine* | Choose **Little CMS** as **Color management system** in [Settings › Color management](/settings/color-management#color-management-system). The engine **Generic** cannot simulate another device |
| The output intent of the document is gray | Its profile is for RGB or gray colors, or it is missing or damaged. Choose another profile |
| **Keep Proofing On** is gray | **Soft Proof** is off. Turn it on |
| Nothing looks different | The page has only colors that can be printed, for example black text. Turn on **Gamut Check** to be sure |

A locked document and a document with restrictions can be proofed too.

### Assistants

An AI assistant can check which pages have colors out of the gamut, see [What assistants can do](/help/ai-tools).
