---
title: Search everything
category: getting-started
order: 30
summary: One search field for tools, commands, settings, pages, documents and the user manual, and the search for a word in a document.
keywords: search, find, ctrl+k, ctrl+enter, ctrl+f, f3, command, results, quick search, search in document, find in document, find a word, find text, regular expression, regex, wildcards, whole words, match case, no results
related: /help/keyboard-shortcuts, /help/settings, /help/annotations, /help/tool-convert-ocr
---
PDF4QT has two searches. **Ctrl+K** looks through the application: tools, commands, settings, pages, your documents and this manual. **Ctrl+F** looks for a text in the open document, see [Search in a document](#search-in-a-document).

The field of the first one, *Search tools, documents, or help…*, is at the top right of the pages of the Home tab and of the Help tab.

## What is searched

| Group | Results |
| --- | --- |
| Tools | The tools of the catalog by their names, descriptions and keywords |
| Commands | Commands of the window with their shortcuts, for example *New tab*. A click runs the command. Commands of a document, for example *Print…*, are not listed here: use the toolbar in the tab of the document. All shortcuts are in [Settings › Shortcuts](/settings/shortcuts) |
| Settings | Single settings and the other rows of Settings, for example *Tool history*; a result opens its section and scrolls to the row |
| Pages | The pages of PDF4QT, for example *Recent*, *What's New*, *About* or *Support*, the sections of Settings and your [collections of tools](/help/tool-collections). A page is found also by words that say what it is for: *version* finds *About*, *bug* finds *Support* |
| Documents | Your recent and pinned documents, by their names and folders – not by the text inside them |
| Help | Topics and sections of this manual |

The results keep this order of the groups. Only when you type the whole name of a page, for example *about*, the pages come first, so **Enter** opens the page. A tool, a command or a setting of the same name stays above the page: *open* offers the command *Open…* first.

## Use the search

1. Press **Ctrl+K**, or click the search field. In the tab of a document, **Ctrl+K** switches to the Home tab.
2. Type a few words. The results appear while you type.
3. Choose a result with the mouse, or move to it with **Up** and **Down** and press **Enter**. **Esc** closes the list.

**Ctrl+Enter** or the link *Show all … results* at the bottom of the list opens all results on their own page, where the chips show only one group and **Show all (n)** of a group lists all its results.

When nothing matches, the page of the results offers **Search the User Manual** and **Search everywhere**. The search finds a word also by its beginning and with one typo, and it ignores upper and lower case and accents.

> [!TIP] Settings by their names
> You do not need to know the section of a setting. Type its name, for example *color scheme*, and the result opens the right section of Settings.

## Search in a document

An open document has its own search field *Search in document…* at the right of its toolbar.

1. Press **Ctrl+F**, or click the search field.
2. Type a text and press **Enter**. The panel *Search results* opens in the sidebar with every occurrence, its page and the line around it; the occurrences are highlighted on the pages.
3. Press **F3** or **Enter** for the next result, **Shift+F3** for the previous one, or click a result in the list. The status bar shows *Result 3 of 12*.
4. Press **Esc** in the search field to end the search.

The button **×** of the panel only hides the results: the occurrences stay highlighted, and the icon **Search results** (the last one of the sidebar), **Enter** in the search field or **Ctrl+F** show them again.

> [!TIP] Search again
> **F3** with a text in the search field and no results searches the text, so you can type a text and press F3 instead of Enter.

### Options

The buttons above the results change how the text is matched. The search runs again at once.

| Option | What it does |
| --- | --- |
| Match case | Upper and lower case letters are different |
| Whole words | The text is found only as a whole word, not inside a longer word |
| Wildcards | `*` matches any characters of a word and `?` one character, for example `rev*` finds *revenue* and *review* |
| Regex | The text is a regular expression (a pattern for experts), for example `20\d\d` finds the years 2000 to 2099 |

**Regex** and **Wildcards** cannot be on together.

### Mark what you found

**Mark as annotations…** at the bottom of the results marks the found texts as highlights or other marks, see [Annotate a document](/help/annotations#mark-search-results). To black out every occurrence of a name, use [Redact Content](/help/tool-protect-redact).

### When nothing is found

- *No results for “…”*: check the spelling, or turn off **Match case** and **Whole words**.
- *The search text is not valid*: the text is not a valid expression. Turn off **Regex** to search for it as it is.
- The page may be a scan. A scanned page is a picture and has no text to find. [Recognize Text](/help/tool-convert-ocr) adds an invisible text layer to such pages; after that the search finds their words too.

The first search of a document reads the text of all its pages; a large document shows the progress of the indexing in the panel. The next searches are fast. When a search finds more than 100,000 occurrences, only the first 100,000 are shown – search for a longer text to find the others.
