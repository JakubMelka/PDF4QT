---
title: Create Audio Book
category: tools
order: 75
summary: Read the text of a document aloud into an audio file.
keywords: audio book, audiobook, pdf to audio, pdf to mp3, speech, text to speech, voice, read aloud, narrate, wav, sound file, listen, tts, skip headers, pronunciation
related: /tools/convert.audiobook, /help/read-aloud, /help/tool-convert-extract-text, /help/tools
---
Create Audio Book reads the text of a document with a voice of your system and saves the speech as an audio file (WAV) you can play anywhere. You choose what is read, in which order and how. The document is not changed. It works on Windows; to listen to a document without a file, use [Read aloud](/help/read-aloud).

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Create Audio Book**. Or press **Ctrl+K**, type *audio book* and choose the document on the page of the tool.
2. The left panel shows the **Text stream**: every paragraph, heading and other item of the text, in the order it will be read. Click an item to see it framed on its page in the middle.
3. Skip what you do not want to hear, for example running heads, notes or tables: select the items and press **Delete**. See [Select many items at once](#select-many-items-at-once).
4. Click **Voice** in the toolbar and choose a voice; the voices are grouped by their language. Click **Play Sample** at the right to hear it – it reads the selected item.
5. Set **Speed** and **Volume** at the right, if you want.
6. Look at **Estimated length** and **Estimated size** in **Summary**, then click **Create Audio Book**.
7. When the audio is ready, check the name and the folder of the file in the dialog and click **Save Audio Book**.

For a short test, skip all items but the first few and create the file; then **Undo** brings the skipped items back.

### The text stream

The color of the bar beside an item, and of its frame on the page, says what happens with it: green is read, red is skipped (its text is crossed out), orange was changed by you, blue is selected. The chips **All**, **Skipped** and **Modified** show only some of the items.

*Special* marks items that are not a part of the running text, for example *Page 1* at the start of each page. They are skipped until you decide to read them.

| What you want | How to do it |
| --- | --- |
| Skip items | Select them and press **Delete**, or click the crossed-out loudspeaker in the toolbar |
| Read skipped items again | Select them and press **Shift+Delete**, or click the loudspeaker |
| Fix how something is read – an abbreviation, a number, a name | Select one item and edit its text under **Selected item** at the right. Only the speech changes, not the document |
| Get the original text back | Click **Restore** above the text |
| Change the order | Select items and press **Alt+Up** or **Alt+Down**, or click the arrows in the toolbar |
| Start again from the document | Click **Rebuild**. Your changes are lost, so the tool asks first |

A right click on the list offers the same commands.

### Select many items at once

Click an item in the list or on the page; hold **Ctrl** to add more, or **Shift** in the list to select a whole row of them; **Ctrl+A** in the list selects all. The menu **Select** in the toolbar finds items for you:

| Choice | What it selects | Example |
| --- | --- | --- |
| **By rectangle** | Items completely inside of a rectangle you draw on the page | A side note |
| **By contained text** | Items with the text you type; upper and lower case matter | *Confidential* in the footer of every page |
| **By regular expression** | Items that match a pattern | `^\s*\d+\s*$` finds items that are only a number |
| **By page list** | Items on the pages you type | `1-4, 120-` for the contents and the index |

Then press **Delete** to skip them all. This is also the way to read only some chapters: select the pages you do not want and skip them.

**Sync** sets whether a click in the list shows the page of the item (**List to page**) and whether a click on the page shows the item in the list (**Page to list**). Both are on at first.

### Reading order

**Order** in the toolbar decides in which order the text is put together:

| Order | What it does |
| --- | --- |
| **Auto** (default) | **Structure**, when the document is tagged; otherwise **Layout** |
| **Layout** | Blocks of text as they are placed on the page |
| **Content stream** | The order in which the text is written in the file |
| **Structure** | Follows the tags of a tagged document – the hidden description of its headings and paragraphs |

A new order reads the document again. Your skipped, edited and moved items are lost, so the tool asks first. **Undo** brings them back.

### Voice, speed and volume

- **Speed** goes from 50 % to 200 % of the normal speed, **Volume** from 0 to 100 %. They belong to this tool and do not change Read aloud.
- The voices come from Windows. To add one, open **Settings › Time & language › Speech** of Windows, then open the tool again.
- A part of a tagged document in another language is read by a voice of that language, when Windows has one.

### Tagged documents

The tags of a tagged document tell more than the text, and the tool uses it: a word drawn as a picture is read by its **actual text**, an abbreviation by its **expanded form**, a picture without text by its **alternative description**. Running heads and page numbers that are marked as decoration are skipped; mark them as read if you want to hear them.

### The file

The audio book is a WAV file that every player can play. It is large: an hour of speech takes about 115 MB. To put it into a phone, convert it to MP3 with an audio program. There is a short pause between two items and a longer one between two pages.

A WAV file holds at most 4 GB. Create a longer book in parts, each time with other pages skipped.

The estimated length and size come from the number of characters and the speed; the real length depends on the voice.

### Stop or leave

**Stop** or **Esc** ends the reading and keeps nothing. When you leave the tool with items you skipped, edited or moved, it asks first: **Keep Editing** goes back, **Discard Changes** leaves.

### When something does not work

| What you see | What to do |
| --- | --- |
| *No voice is available* | Windows has no voice. Click **Open Speech Settings**, add one and open the tool again. On Linux and macOS the tool cannot create audio books yet; use [Read aloud](/help/read-aloud) |
| *This document has no text to read.* | The document is a scan. Run [Recognize Text](/help/tool-convert-ocr) first. If you chose the order **Structure**, choose **Auto**: the document may have no tags |
| **Create Audio Book** is gray | The text is still being read, every item is skipped, or there is no voice |
| The text is read in a wrong language | Choose a voice of the language of the document |
| A question for the owner password | The author does not allow copying the content, see [When a tool refuses the document](/help/tools#when-a-tool-refuses-the-document) |

### Command line

PdfTool creates the same audio book:

```
pdftool audio-book-voices
pdftool audio-book --voice-lang-code en --voice-rate 0.2 --output book.wav input.pdf
pdftool audio-book --text-analysis-alg structure --say-struct-act-text --overwrite input.pdf
```

`--overwrite` replaces an existing file; without it an existing file is never replaced.

### Assistants

The tool is also available to AI assistants, see [What assistants can do](/help/ai-tools).
