---
title: PDF zu Bildern
category: tools
order: 62
summary: Seiten als Bilder speichern, eine Bilddatei pro Seite.
keywords: pdf zu bildern, pdf zu jpg, pdf zu jpeg, pdf zu png, pdf zu tiff, seite als bild speichern, seite als bild exportieren, rendern, seiten exportieren, png, jpeg, tiff, webp, bmp, dpi, pixel, bilddateien, bild einer seite, bildschirmfoto einer seite, miniatur, pdf to images, pdf to jpg, pdf to jpeg, pdf to png, pdf to tiff, save page as picture, export page as image, render, export pages, png, jpeg, tiff, webp, bmp, dpi, pixels, image files, picture of a page, screenshot of a page, thumbnail
related: /tools/convert.pdf-to-images, /help/tool-convert-extract-images, /help/tool-convert-images-to-pdf, /help/tools
---
«PDF zu Bildern» speichert Seiten als Bilder, zum Beispiel um eine Seite in eine Präsentation oder auf eine Webseite zu setzen: eine Bilddatei für jede gewählte Seite. Das Dokument wird nicht geändert. Um nur die Fotos auf den Seiten in ihrer eigenen Qualität zu erhalten, [Bilder herauslösen](/help/tool-convert-extract-images) verwenden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **PDF zu Bildern** wählen. Oder **Ctrl+K** drücken, *pdf zu bildern* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Links unter **Seiten** die Seiten wählen: **Alle**, **Aktuelle**, **Auswahl** oder **Bereich**, zum Beispiel `1-12, 17`. **Nur** behält die geraden oder ungeraden Seiten oder jene im Hoch- oder Querformat. Siehe [Seiten wählen](/help/tools#choose-pages).
3. In der Symbolleiste auf **Format** klicken und die Art der Dateien wählen. PNG eignet sich gut für Text, JPEG für Seiten mit Fotos.
4. Daneben auf die Auflösung klicken (am Anfang **300 DPI**) und bei Bedarf eine andere wählen: 150 für den Bildschirm, 300 für den Druck.
5. Rechts unter **Ausgabedateien** den Ordner und die Namen prüfen. Ein leeres Feld **Ordner** bedeutet den Ordner des Dokuments; **Durchsuchen…** wählt einen anderen. Das Kästchen unter dem Namen zeigt die erste und die letzte Datei, zum Beispiel *Report_1.png … Report_12.png*.
6. Auf **Bilder exportieren** klicken. Die Dateien werden sofort geschrieben, Seite um Seite.
7. Der Dialog meldet, wie viele Dateien geschrieben wurden. **Ordner öffnen** zeigt sie.

Eine Miniatur anklicken, um ihre Seite in der Mitte zu sehen. Die Zeile über der Seite nennt den Namen der Datei und die Grösse des Bilds, zum Beispiel *Seite 1 → Report_1.png · 2480 × 3508 px*, oder *nicht exportiert* bei einer Seite, die nicht gewählt ist. Die Statusleiste schätzt die Grösse aller Dateien.

### Format {#format}

| Format | Wofür |
| --- | --- |
| **PNG** (Standard) | Text und Zeichnungen; exakt, ohne Verlust |
| **JPEG** | Seiten mit Fotos; kleine Dateien mit geringem Verlust |
| **TIFF** | Druck und Archiv; exakt |
| **WebP** | Webseiten; kleine Dateien |
| **BMP** | Alte Programme; grosse Dateien |
| **Weitere Formate** | Alle anderen Formate, die das Programm schreiben kann |

### Die Grösse der Bilder {#the-size-of-the-images}

- **Auflösung** (72 bis 6000 dpi) ist die Anzahl Pixel pro Zoll der Seite. Eine A4-Seite hat 1240 × 1754 Pixel bei 150 dpi und 2480 × 3508 Pixel bei 300 dpi. Das Menü der Symbolleiste hat 72, 150, 300 und 600 dpi; **Benutzerdefiniert** führt zum Feld im rechten Bereich, wo sich jede andere Zahl eintippen lässt.
- Damit alle Bilder gleich viele Pixel haben, im rechten Bereich **Grösse nach** auf **Pixel** stellen und die **Längere Seite** eintippen (100 bis 16'384 Pixel, am Anfang 2000). Die kürzere Seite richtet sich nach der Form der Seite.

Ein Bild zeigt den sichtbaren Bereich der Seite (ihren Zuschnittrahmen), gedreht wie in der Anzeige.

### Optionen {#options}

| Einstellung | Was sie macht |
| --- | --- |
| **Untertyp** | Eine Variante des Formats, falls es solche hat |
| **Komprimierung**, **Qualität** | 0 bis 100 oder **Standard**. Bei JPEG und WebP ergibt eine tiefere **Qualität** kleinere Dateien mit mehr sichtbaren Fehlern. Bei den anderen Formaten **Standard** lassen |
| **Optionen › Optimiertes Schreiben** | Eine kleinere JPEG-Datei, ein langsamerer Export |
| **Optionen › Progressiv speichern** | Ein JPEG, das beim Laden einer Webseite Schritt für Schritt schärfer wird |

Eine Einstellung, die das Format nicht kennt, ist grau. JPEG und BMP kennen keine Transparenz, darum ist ihr Hintergrund weiss.

### Dateinamen {#file-names}

**Dateiname** ist ein Muster: `{source_base}_@` ergibt *Report_1*, *Report_2* und so weiter. Die Endung, zum Beispiel *.png*, wird automatisch angehängt. Das Muster muss `@` enthalten, damit jede Seite ihre eigene Datei erhält. **Namensplatzhalter** listet auf, was möglich ist, und fügt es per Klick ein:

| Im Namen | Wird ersetzt durch |
| --- | --- |
| `@` | Die Nummer der Seite |
| `#` | Die Nummer der Datei im Export; `##` schreibt sie mit einer Null davor (01, 02) |
| `{source_base}` | Der Name des Dokuments ohne Endung |
| `{date}` | Das heutige Datum, zum Beispiel 2027-03-15 |

### Wenn die Dateien schon vorhanden sind {#when-the-files-exist-already}

| Vorhandene Dateien | Was geschieht |
| --- | --- |
| **Fragen** (Standard) | Bei der ersten solchen Datei fragt das Werkzeug: **Überschreiben**, **Überspringen**, **Umbenennen** oder **Export stoppen**. **Für die … anderen Dateien gleich vorgehen** beantwortet die Frage auch für den Rest |
| **Überschreiben** | Die vorhandenen Dateien werden ersetzt |
| **Überspringen** | Die vorhandenen Dateien bleiben, ihre Seiten werden nicht exportiert |
| **Umbenennen** | Die neuen Dateien erhalten ` (2)`, ` (3)` und so weiter im Namen |

Eine Datei, die in PDF4QT offen ist, wird nie überschrieben.

### Was auf den Bildern zu sehen ist {#what-is-on-the-pictures}

- Die Seiten sehen aus wie auf dem Bildschirm, mit den in diesem Tab eingeschalteten Ebenen und mit der Farbverwaltung aus den [Einstellungen](/help/color-management). Die Farbmodi der Ansicht (umgekehrt, hoher Kontrast, grau) werden nicht verwendet.
- Kommentare und Formularfelder werden so gezeichnet, wie sie gedruckt werden.

### Den Export stoppen {#stop-the-export}

**Stopp** oder **Esc** beendet den Export nach der Seite, die gerade geschrieben wird. Die bereits geschriebenen Dateien bleiben; der Dialog listet sie auf, und **Geschriebene Dateien löschen** entfernt sie wieder.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| *Seite … wäre … px breit – Auflösung verringern* | Ein Bild darf höchstens 32'767 Pixel pro Seite (WebP 16'383) und 2 GB Daten haben. Eine tiefere Auflösung oder ein anderes Format wählen |
| *Der Name muss @ für die Seitenzahl enthalten* | `@` in **Dateiname** einfügen |
| *Keine Seiten ausgewählt* und **Bilder exportieren** ist grau | Links die Seiten wählen |
| *Der Ordner existiert nicht.* | Mit **Durchsuchen…** einen vorhandenen Ordner wählen |
| *Darstellungsprobleme* im Dialog | Die Bilder dieser Seiten sind vielleicht unvollständig, zum Beispiel weil das Dokument eine verwendete Schrift nicht enthält. Die Bilder ansehen |
| *PDF zu Bildern mit Fehlern beendet* | Einige Dateien konnten nicht geschrieben werden: Die Festplatte ist voll, oder ein anderes Programm verwendet die Datei. **… Dateien wiederholen** schreibt nur die fehlenden noch einmal, **Ordner wählen…** schreibt sie in einen anderen Ordner |
| Eine Frage nach dem Besitzerpasswort | Der Autor erlaubt das Kopieren des Inhalts nicht, siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |

### Befehlszeile {#command-line}

PdfTool erzeugt die Bilder mit dem gleichen Werkzeug; sein Muster verwendet `%` für die Seitenzahl:

```
pdftool render input.pdf --image-output-dir out --image-template-fn "Page_%" --image-res-dpi 300
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
