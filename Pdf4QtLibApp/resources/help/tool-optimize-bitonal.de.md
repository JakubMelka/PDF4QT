---
title: In Schwarz-Weiss umwandeln
category: tools
order: 33
summary: Einen Scan in reines Schwarz-Weiss umwandeln und seine leeren Seiten säubern.
keywords: schwarzweiss, schwarz-weiss, schwarz und weiss, bitonal, monochrom, 1-bit, sw, scan bereinigen, scan säubern, grauer hintergrund, scan verkleinern, schwellenwert, zu dunkel, zu hell, invertiert, negativ, otsu, dithering, jbig2, ccitt, fax, leere seiten, schwarzweisses dokument erstellen, black and white, black & white, bitonal, monochrome, 1-bit, b&w, scan cleanup, clean a scan, gray background, make a scan smaller, threshold, too dark, too light, inverted, negative, otsu, dithering, jbig2, ccitt, fax, blank pages, empty pages, create bitonal document
related: /tools/optimize.bitonal, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tool-optimize-grayscale, /help/tools
---
«In Schwarz-Weiss umwandeln» macht aus einem farbigen oder grauen Scan reines Schwarz-Weiss (1 Bit pro Pixel). Das Papier wird weiss, der Text schwarz und die Datei viel kleiner. Ein Faxgerät, ein Archiv oder eine Eingabe beim Gericht verlangt oft genau das. Für Fotos ist es nicht gedacht; für Graustufen gibt es [Bilder in Graustufen umwandeln](/help/tool-optimize-grayscale).

> [!WARNING] Umgewandelte Seiten werden zu Bildern
> Normalerweise wird jede Seite in ein einziges Bild umgewandelt. Der Text lässt sich danach nicht mehr auswählen oder durchsuchen. Bei einem Scan geht nichts verloren. Bei einem Dokument mit echtem Text **Quelle: Bilder** wählen, siehe [Ganze Seiten oder Bilder](#whole-pages-or-images).

### Schritt für Schritt {#step-by-step}

1. Das gescannte Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **In Schwarz-Weiss umwandeln** wählen. Oder **Ctrl+K** drücken, *in schwarz-weiss umwandeln* eintippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Die Seiten stehen im linken Bereich. Eine anklicken: In der Mitte erscheint das **Original** und daneben das Ergebnis **Bitonal**. Auf **100 %** klicken, um zu prüfen, ob kleine Buchstaben lesbar sind. **Auf der Seite zeigen** zeigt statt des Vergleichs die Seite des Dokuments; **Zurück zum Vergleich** führt wieder zurück.
3. Sind Buchstaben unterbrochen, oder ist der Hintergrund voller schwarzer Punkte? In der Symbolleiste auf **Methode** klicken und eine andere Methode wählen, siehe [Methoden](#methods). Die Vorschau folgt kurz nach jeder Änderung.
4. Weitere Seiten ansehen. Den Seiten, die es brauchen, einen anderen Modus geben, zum Beispiel **Unverändert lassen** für eine Seite mit einem Foto, siehe [Andere Modi für einzelne Seiten](#different-modes-for-some-pages).
5. Die **Zusammenfassung** rechts zählt die Seiten pro Modus und schätzt die Grösse der Datei.
6. Auf **Umwandeln** klicken. Im Dialog ist **Als Kopie speichern** empfohlen: Es entsteht eine neue Datei mit `_bw` am Ende des Namens, und der farbige Scan bleibt, wie er ist. Die anderen Möglichkeiten stehen unter [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result).

Soll das neue Dokument durchsuchbar sein, im gleichen Dialog unter **Danach weiter mit** das Werkzeug **Text erkennen (OCR)** wählen.

### Ganze Seiten oder Bilder {#whole-pages-or-images}

In der Symbolleiste auf **Quelle** klicken:

| Quelle | Was umgewandelt wird | Wofür |
| --- | --- | --- |
| **Ganze Seiten** (Standard) | Jede Seite wird in ein Bild gezeichnet und umgewandelt | Scans, auch solche aus mehreren Ebenen (ein Hintergrund und eine Textebene) |
| **Bilder** | Jedes Bild auf den Seiten wird einzeln umgewandelt. Text und Zeichnungen bleiben, wie sie sind, und lassen sich weiterhin auswählen | Dokumente mit echtem Text und farbigen Bildern |

Die **Auflösung** im gleichen Menü gilt nur für ganze Seiten. Sie wird aus den Bildern des Dokuments geschätzt und beträgt mindestens 300 dpi; einstellbar sind 24 bis 600 dpi. 300 passt für normalen Text, 600 für sehr kleine Schrift. Eine kleinere Zahl ergibt eine kleinere Datei und gröbere Buchstaben.

Beim Wechsel der Quelle gehen die Modi verloren, die für Seiten oder Bilder gewählt wurden.

### Methoden {#methods}

| Methode | Wie sie entscheidet, was schwarz ist | Wann sie passt |
| --- | --- | --- |
| **Automatisch (1D-Verfahren nach Otsu)** (Standard) | Sie berechnet für jede Seite oder jedes Bild eine Grenze aus den Grautönen. Die Zeile unter der Vorschau zeigt die Zahl | Saubere, gleichmässig beleuchtete Scans |
| **Benutzerdefinierter Schwellenwert** | Die Grenze wird unter **Schwellenwert (0-255)** eingestellt: Ein dunklerer Pixel wird schwarz. Eine höhere Zahl ergibt mehr Schwarz, eine tiefere mehr Weiss | Wenn das automatische Ergebnis zu hell oder zu dunkel ist |
| **Adaptiver Schwellenwert** | Sie berechnet für jeden Teil der Seite eine eigene Grenze | Schatten, vergilbtes Papier, abfotografierte Seiten |
| **Dithering (Floyd-Steinberg)** | Sie erhält die Abstufungen als Punktmuster. **Schwellenwert (0-255)** (am Anfang 128) wird ebenfalls verwendet | Seiten mit Fotos |

### Andere Modi für einzelne Seiten {#different-modes-for-some-pages}

1. Im linken Bereich Seiten (oder Bilder) auswählen. Mit **Ctrl** und **Shift** lassen sich mehrere auswählen, **Ctrl** und ein Klick auf eine ausgewählte Seite nimmt sie wieder heraus. Mit der Tastatur führen die Pfeiltasten zu einer anderen Seite, und die **Leertaste** wählt sie aus; **Shift+Leertaste** wählt alle Seiten bis zu ihr aus, **Ctrl+Leertaste** wählt sie zusätzlich aus oder nimmt sie heraus.
2. In der Symbolleiste auf **Modus** klicken, oder mit der rechten Maustaste auf die Auswahl klicken, und einen Modus wählen. Die Seite zeigt ihn als Beschriftung.

Ist nichts ausgewählt, gilt der Modus für das ganze Dokument.

| Modus | Ergebnis |
| --- | --- |
| **Mit der gewählten Methode umwandeln** | Die Seite wird schwarz-weiss |
| **Mit der gewählten Methode umwandeln, invertiert** | Dasselbe, danach werden Schwarz und Weiss vertauscht – für einen negativen Scan mit weissen Buchstaben |
| **Unverändert lassen** | Die Seite wird überhaupt nicht angerührt |
| **Mit Schwarz füllen** / **Mit Weiss füllen** | Die Seite wird durch eine schwarze oder weisse Fläche ersetzt |

In der Liste der Bilder wählt **Ctrl+A** alle aus, und die **Leertaste** schaltet die ausgewählten Bilder zwischen umgewandelt und unverändert um. Das grösste Bild steht zuoberst; **Sortieren** ändert die Reihenfolge.

### Leere Seiten säubern {#clean-blank-pages}

Auf **Leere Seiten** klicken. Das Werkzeug untersucht die Seiten, die umgewandelt werden, und findet die Scans von leeren Blättern: Staub, die Struktur des Papiers und der Schatten einer Kante gelten nicht als Inhalt, eine Seitenzahl oder eine einzelne gedruckte Zeile schon. Danach folgt eine Frage: **Durch weisse Füllung ersetzen** macht die gefundenen Seiten vollkommen weiss, **Nein** ändert nichts. Während der Suche heisst der Knopf **Stopp** und zeigt die Zahl der untersuchten Seiten.

Die Seiten bleiben im Dokument. Zum Entfernen gibt es [Seiten löschen](/help/tool-pages-remove). **Leere Seiten** funktioniert nur mit der Quelle **Ganze Seiten**.

### Komprimierung {#compression}

**Komprimierung** in der Symbolleiste legt fest, wie die schwarz-weissen Bilder gespeichert werden: **Flate**, **RunLength**, **CCITT Group 4** (das Format der Faxgeräte) oder **JBIG2**. Alle sind verlustfrei. **Automatisch (kleinstes Ergebnis)** probiert für jedes Bild alle aus und behält das kleinste; eine andere Einstellung ist nur nötig, wenn jemand sie verlangt.

### Die Vorschau {#the-preview}

- **Ganz** zeigt die ganze Seite, **100 %** ihre echten Pixel; ein Doppelklick wechselt zwischen beiden.
- Bei 100 % das Bild ziehen, das Mausrad drehen (mit **Shift** seitwärts) oder die Pfeiltasten drücken, um eine andere Stelle zu sehen. Mit **Zoom synchronisieren** bewegen sich beide Bilder gemeinsam.

### Was mit dem Dokument geschieht {#what-happens-to-the-document}

- **Ganze Seiten**: Der Text einer umgewandelten Seite lässt sich nicht mehr auswählen oder durchsuchen. Die Tags der Seite (die Beschreibung für Screenreader) werden entfernt, die Ebenen zusammengelegt, und eine Textebene von «Text erkennen» ist weg. Kommentare und Formularfelder bleiben. [Text erkennen](/help/tool-convert-ocr) bringt den Text zurück.
- **Bilder**: Bilder aller Ebenen werden umgewandelt. Inline-Bilder (*inline · beibehalten*), Bilder, die ein Kommentar verwendet (*in einem Kommentar · beibehalten*), und Bilder, die nur andere ausschneiden oder maskieren (*bitonal*), bleiben, wie sie sind.
- Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind ungültig.
- Eine Kennzeichnung als PDF/A oder PDF/UA (Standards für Archivierung und Barrierefreiheit) wird entfernt, weil das Ergebnis nicht nach dem Standard geprüft wird.
- Nach dem Überschreiben der Originaldatei lassen sich die Farben nicht zurückholen. Den Originalscan aufbewahren.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was erscheint | Was zu tun ist |
| --- | --- |
| *… konnten nicht konvertiert werden und bleiben unverändert. Das teilweise konvertierte Dokument verwenden?* | Die Frage nennt die Seiten und den Grund. **Teilweises Dokument verwenden** führt weiter zum Dialog mit dem Ergebnis, diese Seiten bleiben farbig; **Nein, verwerfen** wirft das Ergebnis weg |
| *Darstellungsprobleme* im Dialog | Einige Seiten sehen vielleicht nicht ganz richtig aus. Vor dem Löschen des Originals prüfen |
| *Seite … wäre … px breit – Auflösung verringern.* | Die Seite ist zu gross: Ein Bild darf höchstens 32’767 Pixel pro Seite und 2 GB haben. Eine kleinere **Auflösung** einstellen |
| *Das Dokument hat keine Bilder, die konvertiert werden können.* | Unter **Quelle** die Option **Ganze Seiten** wählen |
| *Alle Seiten bleiben unverändert – nichts wird konvertiert.* | Alle Seiten haben den Modus **Unverändert lassen**. Einigen davon einen anderen geben |
| **Umwandeln** ist grau | Die Suche nach leeren Seiten läuft, oder das Dokument hat kein Bild, das sich umwandeln lässt |

### Befehlszeile {#command-line}

Die gleiche Umwandlung gibt es in PdfTool:

```
pdftool bitonal input.pdf output.pdf
pdftool bitonal --bitonal-source images --bitonal-method manual --bitonal-threshold 140 input.pdf output.pdf
pdftool bitonal --bitonal-detect-blank --bitonal-compression jbig2 input.pdf output.pdf
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
