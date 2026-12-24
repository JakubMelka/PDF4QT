---
title: Read aloud
category: open-and-view
order: 48
summary: Let PDF4QT read the text of a document aloud with a voice of your system, and the settings of the voice.
keywords: speech, read aloud, text to speech, tts, speak, voice, voice synthesizer, speech engine, language, locale, rate, faster, slower, speed, pitch, volume, play sample, accessibility, listen, no sound
related: /settings/speech, /help/read-documents, /help/tool-convert-audiobook, /help/keyboard-shortcuts
---
PDF4QT can read the text of a document aloud with a voice of your operating system. To save the speech as a sound file, use the tool [Create Audio Book](/help/tool-convert-audiobook).

## Read a document

1. Open the document. Click the icon with the loudspeaker (**Speech**) at the top of the sidebar; **F4** shows the sidebar when it is hidden.
2. Go to the page where the reading should start, for example type its number into the page field of the toolbar.
3. Choose the **Language** of the text and a **Voice** that speaks it.
4. Click **Play**. The first time PDF4QT reads the text of the whole document, which takes a moment in a large one. Then it reads aloud from the beginning of the page you see, block after block and page after page, to the end of the document.
5. The button next to it (**Pause**) stops the reading for a moment, **Resume** continues it; the button with the square (**Stop**) ends it.

The card *Now reading · page …* shows the text being read; the words already read are darker. With **Follow the reading** (the button at the right, on by default) the document shows the page being read. Turn it off when you want to look at another page meanwhile.

To jump to another page, click **Stop**, go to the page and click **Play** again. A change of the pages of the document ends the reading too.

The command **Read aloud** starts and stops the reading without the panel. It has no shortcut by default – give it one in [Settings › Shortcuts](/settings/shortcuts).

## The voice

The panel has **Language**, **Voice**, **Rate** (slower or faster), **Pitch** (lower or higher) and **Volume**. They are the same settings as [Settings › Speech](/settings/speech): a change in the panel applies to all documents and it is kept for the next start.

## Settings › Speech

| Setting | What it does | Default |
| --- | --- | --- |
| [Voice synthesizer](/settings/speech#voice-synthesizer) | The speech engine of your system, when it offers more of them – for example Windows (WinRT) and Windows (SAPI 5) on Windows, Speech Dispatcher on Linux | Automatic |
| [Locale](/settings/speech#locale) | The language and the region of the voice (called **Language** in the panel) | Automatic |
| [Voice](/settings/speech#voice) | One of the voices of the chosen language, with its gender and age | Automatic |
| [Rate](/settings/speech#rate) | Slower to faster, from −1 to 1; 0 is the normal speed | 0 |
| [Pitch](/settings/speech#pitch) | Lower to higher, from −1 to 1; 0 is the normal pitch | 0 |
| [Volume](/settings/speech#volume) | From silent (0) to full volume (1) | 1 |

**Automatic** uses the default engine, language and voice of your system. Each engine has its own languages and voices, so a new synthesizer or a new language may offer other voices; when you change the language, the voice goes back to Automatic. A voice that is no longer installed is shown as *(not available)*.

**Play sample** in the row *Preview* says a short sentence with the current voice and settings; click **Stop** to end it.

## When it does not read

| What happens | What to do |
| --- | --- |
| The reading ends at once and nothing is heard | The pages from here to the end have no text, they are probably a scan. [Recognize Text](/help/tool-convert-ocr) adds the text to them |
| Words are pronounced wrong | The voice speaks another language than the text. Choose another **Language** |
| The language is not in the list | Install a voice of this language in the settings of your system, then start PDF4QT again |
| *Speech is not available* | Your system has no working speech engine. On Linux install and start Speech Dispatcher; or choose another **Voice synthesizer** |
| The text is read in a strange order | The document stores its text so, for example in columns or tables |

> [!NOTE] Voices of the system
> The voices come from the speech engine of your operating system (Windows, Speech Dispatcher on Linux, macOS). PDF4QT itself has no voices.
