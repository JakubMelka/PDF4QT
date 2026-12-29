---
title: Text herauslösen
category: tools
order: 60
summary: Den Text eines Dokuments als Datei speichern oder in die Zwischenablage kopieren.
keywords: herauslösen, extrahieren, text, exportieren, reiner text, pdf zu text, pdf zu txt, pdf zu html, pdf zu word, in word umwandeln, anzahl wörter, wörter zählen, html, xml, txt, kodierung, utf-8, latin-1, lesereihenfolge, ganzen text kopieren, text kopieren, alles auswählen, zwischenablage, extract, text, export, plain text, pdf to text, pdf to txt, pdf to html, pdf to word, convert to word, number of words, word count, html, xml, txt, encoding, utf-8, latin-1, reading order, copy all text, copy text, select all, clipboard
related: /tools/convert.extract-text, /help/tool-convert-ocr, /help/tool-convert-audiobook, /help/tools
---
«Text herauslösen» nimmt den Text aus einem Dokument und speichert ihn als eine Datei – als reinen Text, HTML oder XML – oder legt ihn in die Zwischenablage. Praktisch, um den Text eines ganzen Dokuments auf einmal zu kopieren. Das Dokument wird nicht geändert. Das Werkzeug behält den Text, nicht das Aussehen der Seiten: Bilder, Schriften und Spalten sind nicht in der Datei. Word-Dateien erstellt es nicht; für eine Textverarbeitung das Format HTML wählen, es behält die Überschriften und Absätze.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Text herauslösen** wählen. Oder **Ctrl+K** drücken, *text herauslösen* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Links unter **Seiten** die Seiten wählen: **Alle**, **Aktuelle**, **Auswahl** oder **Bereich**. **Nur** behält die geraden oder ungeraden Seiten oder jene im Hoch- oder Querformat. Siehe [Seiten wählen](/help/tools#choose-pages).
3. Die zwei Hälften in der Mitte vergleichen: die **SEITE** und daneben **EXTRAHIERTER TEXT**, also das, was daraus entsteht. Auf eine andere Miniatur klicken, um eine andere Seite zu prüfen.
4. Sind die Absätze oder Spalten in falscher Reihenfolge? In der Symbolleiste auf **Reihenfolge** klicken und eine andere wählen, siehe [Lesereihenfolge](#reading-order).
5. Reiner Text ist der Standard. Für eine andere Dateiart auf **Format** klicken.
6. Auf **Text herauslösen** klicken.
7. Im Dialog **Als Datei speichern** wählen, Name und Ordner prüfen und auf **Text speichern** klicken. Oder **In die Zwischenablage kopieren** wählen, auf **In die Zwischenablage kopieren** klicken und den Text mit **Ctrl+V** in ein anderes Programm einfügen.

> [!TIP] Nur ein paar Wörter
> Um einen Satz oder Absatz zu kopieren, braucht es dieses Werkzeug nicht: den Text auf der Seite auswählen und **Ctrl+C** drücken.

### Lesereihenfolge {#reading-order}

Ein PDF speichert, wo jeder Buchstabe steht, aber nicht immer, in welcher Reihenfolge man ihn liest. **Reihenfolge** bestimmt, wie der Text zusammengesetzt wird:

| Reihenfolge | Was sie bewirkt |
| --- | --- |
| **Auto** (Standard) | **Struktur**, wenn das Dokument Tags hat; sonst **Layout** |
| **Layout** | Textblöcke, wie sie auf der Seite stehen, eine Spalte nach der anderen |
| **Inhaltsstream** | Die Reihenfolge, in der der Text in der Datei steht; schnell, aber oft nicht die Lesereihenfolge |
| **Struktur** | Folgt den Tags eines Dokuments mit Tags – der versteckten Beschreibung seiner Überschriften, Absätze und Tabellen. Ein Dokument ohne Tags kann sie nicht verwenden |

**Einstellungen** rechts sagt, was verwendet wird, zum Beispiel *Auto → Layout*; **Dokument** sagt, ob das Dokument Tags hat.

### Was enthalten ist {#what-is-included}

In der Symbolleiste auf **Einschliessen** klicken, um mehr als den Text der Seiten aufzunehmen:

| Eintrag | Was er hinzufügt |
| --- | --- |
| **Seitenzahlen** | Eine Zeile «Seite N» vor dem Text jeder Seite. Nicht bei der Reihenfolge **Struktur**, weil die Tags nicht mit einer Seite enden |
| **Alternativbeschreibungen** (ein) | Den Text, der ein Bild für Menschen beschreibt, die es nicht sehen können |
| **Strukturtitel** | Titel der Teile mit Tags |
| **Sprachen** | Die Sprache der Teile mit Tags |
| **Ausgeschriebene Formen** | Ausgeschriebene Abkürzungen |
| **Tatsächlicher Text** | Den Text, der einen Inhalt ersetzt, zum Beispiel ein als Bild gezeichnetes Wort |
| **Phoneme** | Hinweise zur Aussprache |

Alles ausser den Seitenzahlen kommt aus den Tags und fügt einem Dokument ohne Tags darum nichts hinzu. Sind nur einzelne Seiten gewählt, werden die Tags der anderen Seiten weggelassen.

### Format und Kodierung {#format-and-encoding}

| Format | Datei |
| --- | --- |
| **Reiner Text** (Standard) | Eine .txt-Datei für jeden Editor, mit einer leeren Zeile nach jedem Absatz |
| **HTML** | Eine .html-Datei mit Überschriften und Absätzen, für einen Browser oder eine Textverarbeitung |
| **XML** | Eine .xml-Datei, strukturiert für andere Programme |

Das Menü **Format** enthält auch die Kodierung – wie die Buchstaben gespeichert werden. **UTF-8** (Standard) kann jede Sprache und ist fast immer die richtige Wahl. **Latin-1** ist für alte westeuropäische Programme, **System** ist die Kodierung dieses Computers. Ein Zeichen, das die Kodierung nicht kennt, wird als Fragezeichen geschrieben, und der Dialog sagt, wie viele es sind.

### Was der rechte Bereich zeigt {#what-the-right-panel-shows}

**Ergebnis** schätzt die Wörter, die Zeichen und die Grösse der Datei anhand einiger Seiten; der Dialog am Schluss zeigt die genauen Zahlen. *… Seiten haben keinen Text* warnt, dass einige der gewählten Seiten höchstwahrscheinlich Scans sind.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Diese Seite enthält keinen Text.* oder *… Seiten haben keinen Text* | Die Seite ist ein Scan, also ein Bild des Textes. Zuerst [Text erkennen](/help/tool-convert-ocr) ausführen; danach lässt sich ihr Text wie jeder andere herauslösen |
| *Die ausgewählten Seiten enthalten keinen Text.* | Keine der gewählten Seiten hat Text, und es wird keine Datei geschrieben. Die Abhilfe ist dieselbe |
| Einige Wörter fehlen | Sie sind als Bild oder als Formen gezeichnet. [Text erkennen](/help/tool-convert-ocr) kann sie lesen |
| *Das Dokument hat keine Tags und damit keine Struktur, der gefolgt werden kann.* | Die Reihenfolge **Auto** oder **Layout** wählen |
| **Text herauslösen** ist grau | Es ist keine Seite gewählt. Links die Seiten wählen; ein leerer **Bereich** wählt keine aus |
| *Der Text ist zu gross für eine einzige Datei.* | Weniger Seiten wählen und den Text in Teilen herauslösen |
| Eine Frage nach dem Besitzerpasswort, *Inhalt wird kopiert: Nicht erlaubt* | Der Autor erlaubt das Kopieren des Inhalts nicht. Lesen lässt sich das Dokument weiterhin, siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |

### Befehlszeile {#command-line}

PdfTool schreibt denselben Text in die Standardausgabe:

```
pdftool fetch-text --console-format text input.pdf
pdftool fetch-text --console-format html --text-analysis-alg layout --text-show-page-numbers input.pdf
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
