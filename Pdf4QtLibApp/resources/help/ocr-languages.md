---
title: Languages of text recognition
category: tools
order: 59
summary: Download, import and remove the language models of the text recognition.
keywords: ocr languages, language models, tesseract, traineddata, tessdata, download language, import language, fast, standard, quality, best, manage ocr languages, czech, german, chinese, french, polish, add language, language missing, not installed
related: /settings/general#text-recognition-models, /tools/convert.ocr, /tools/convert.ocr-batch, /help/settings-general
---
The text recognition needs a model of every language it reads. Czech, English, Slovak, German, Spanish, Russian and Chinese (simplified and traditional) are built in and work without the internet. All other languages are downloaded when you ask for them; you need the internet only for the download.

The window **Manage OCR languages** shows a table of all languages: their name and code, the set of models, the size and the state. It opens from the languages of [Recognize Text](/tools/convert.ocr) and [Batch Recognize Text](/tools/convert.ocr-batch), and from [Settings › General](/settings/general#text-recognition-models).

To read a document in a language that is not built in: open the window, download the language, close the window, and then check the language in the list of the languages of the tool.

### Fast, Standard and Quality

| Models | What they are |
| --- | --- |
| Fast | The smallest and fastest; built in for the languages above |
| Standard | Larger and slower; have to be downloaded |
| Quality | The largest and slowest; have to be downloaded, not always better |

Start with Fast. The set used by a tool is chosen there in the list *Models*. Try Quality when a clean scan is still read with many errors. Each set has its own models: a language downloaded for Quality is not there for Fast. A run never takes the models of another set by itself.

### Download

1. Find the language by its name or its code, for example `ces`. The lists above the table narrow it to one set of models or to one state. Click a column to sort by it. With the keyboard, Alt+Left and Alt+Right choose the column, Alt+Up and Alt+Down the order.
2. Select one or more models and click **Download**; with Ctrl or Shift you select more of them. The window shows the total size and the folder and asks before it starts.
3. Wait until the state is Installed. Then close the window by **Close** and check the language in the tool. **Cancel Download** stops it, **Retry** tries a failed download again. **Update** gets a newer version of an installed model.

A failed download never damages an older version that works. When you close the window during a download, it asks: **Cancel Downloads and Close** or **Continue Downloading**.

### What is sent

The models come from the official Tesseract repositories `tessdata_fast`, `tessdata` and `tessdata_best` on GitHub over https. Each file is checked by its size and its SHA-256 before it is used. PDF4QT downloads no model by itself, neither during a recognition nor for an assistant.

- As with every download, the server (GitHub) sees your IP address, the time and the model you asked for.
- The request identifies itself as the model downloader of PDF4QT.
- The language and the region of your system are not sent.
- Your documents and the recognized text are never sent.

### Import

**Import from File…** adds a Tesseract model file `.traineddata` of at most 256 MB, for example one trained for an old typeface. You choose the set in which it is offered. PDF4QT cannot verify the origin of such a file: import only files from a source you trust. An imported model is a language of its own and never replaces a built-in one.

### Remove, Hide / Show

- **Remove User Model** deletes downloaded or imported models. If the language has a built-in model, that one is used again.
- Built-in models cannot be removed. **Hide / Show** takes a language out of the lists of the tools, or brings it back.
- Models are not removed or imported while a recognition runs.

### When something does not work

| What you see | What to do |
| --- | --- |
| The language is in the table twice or more | Each row is one set of models: Fast, Standard and Quality. Download the one your tool uses |
| The tool still says that the models are not installed | The language is downloaded for another set. Choose this set in the list *Models* of the tool, or download the missing one |
| The language is not in the list of the tool | It is hidden. Select it here and click **Hide / Show** |
| State *Error* | Select the row: the line below the table says why. Check the internet connection and the free space on the disk and click **Retry** |
| State *Incompatible* | The model was made for another version of the engine. Download it again |
| A button is gray | Hold the pointer over it: it says what to select first. Models cannot be changed while a recognition runs |

### Where the files are

The bottom of the window shows the folder of your models, **Open Folder** opens it. The command line tool PdfTool uses the same models.
