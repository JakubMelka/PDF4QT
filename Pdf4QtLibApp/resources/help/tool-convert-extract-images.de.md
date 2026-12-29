---
title: Bilder herauslösen
category: tools
order: 63
summary: Die Bilder eines Dokuments als Bilddateien speichern.
keywords: bilder herauslösen, bilder extrahieren, bilder aus einem pdf holen, bilder exportieren, bilder speichern, fotos speichern, bild aus einem pdf speichern, fotos, png, jpeg, bilder holen, bild kopieren, foto kopieren, eingebettete bilder, logo, extract images, get pictures out of a pdf, export images, save pictures, save photos, save an image from a pdf, photos, fetch images, copy image, copy picture, embedded images
related: /tools/convert.extract-images, /help/tool-convert-pdf-to-images, /help/tools
---
«Bilder herauslösen» holt die Bilder aus einem Dokument und speichert sie als Bilddateien, jedes mit seinen eigenen Pixeln – Fotos, Scans, Logos. Das Dokument wird nicht geändert. Um eine ganze Seite mit Text und Zeichnungen als Bild zu speichern, [PDF zu Bildern](/help/tool-convert-pdf-to-images) verwenden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Bilder herauslösen** wählen. Oder **Ctrl+K** drücken, *bilder herauslösen* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Der linke Bereich listet die Bilder des Dokuments auf. Eines anklicken: Die Mitte zeigt seine Seite mit eingerahmtem Bild, **Ausgewähltes Bild** rechts nennt seine Grösse, seine Seiten und den Namen seiner Datei. Ein Bild lässt sich auch auf der Seite anklicken.
3. Jedes Bild mit Häkchen wird gespeichert. Bei nicht gewünschten Bildern auf das Häkchen klicken.
4. In der Symbolleiste auf **Format** klicken und die Art der Dateien wählen; PNG behält die Bilder exakt.
5. Rechts unter **Ausgabedateien** den Ordner und die Namen prüfen. Ist das Feld **Ordner** leer, gilt der Ordner des Dokuments; **Durchsuchen** wählt einen anderen.
6. Auf **Bilder exportieren** klicken. Die Dateien werden sofort geschrieben, in der Reihenfolge der Liste.
7. Der Dialog sagt, wie viele Dateien geschrieben wurden und warum einige Bilder fehlen. **Ordner öffnen** zeigt die Dateien.

### Nur ein Bild speichern oder kopieren {#save-or-copy-only-one-image}

- Um ein Bild in einem anderen Programm zu verwenden, das Bild auswählen und auf **Bild kopieren** klicken. Dann dort mit **Ctrl+V** einfügen.
- Um nur ein Bild oder einige zu speichern, auf **Alle weglassen** klicken und dann bei den gewünschten Bildern auf die Stelle des Häkchens klicken. **Bilder exportieren** speichert nur diese.

### Die Bilder wählen {#choose-the-images}

- **Seiten** in der Symbolleiste beschränkt die Liste auf **Alle Seiten**, die **Aktuelle Seite** oder einen **Seitenbereich** wie `1-12, 17, 24-`. Den Bereich eintippen und auf **Anwenden** klicken.
- **Alle aufnehmen** und **Alle weglassen** setzen oder entfernen das Häkchen bei allen Bildern dieser Seiten.
- **Ctrl** und **Shift** wählen in der Liste mehrere Bilder aus, **Ctrl+A** alle; die **Leertaste** lässt die ausgewählten weg oder nimmt sie wieder auf.
- **Alle** und **Zu exportieren** über der Liste zeigen alle Bilder oder nur jene, die gespeichert werden.

### Welche Bilder in der Liste sind {#which-images-are-in-the-list}

- Alle Bilder auf den Seiten, auch sehr kleine und jene auf ausgeblendeten Ebenen. Ein Bild, das nur auf einer jetzt ausgeblendeten Ebene liegt, trägt den Vermerk **ausgeblendete Ebene**; es wird auch gespeichert, wenn es nicht weggelassen wird.
- Ein Bild, das auf mehreren Seiten vorkommt, steht einmal in der Liste.
- *identisch mit Bild …* kennzeichnet ein Bild, das zweimal in der Datei gespeichert ist. Es wird einmal gespeichert.
- *eine Bildmaske wird nicht exportiert* kennzeichnet eine Schablone ohne eigenes Bild: Die Farbe der Seite scheint durch sie hindurch.

Nicht in der Liste: Buchstaben von Schriften, die als Bilder gezeichnet sind, Stempel und andere Kommentare sowie die Masken anderer Bilder. Zeichnungen aus Linien und Formen sind auch keine Bilder – die ganze Seite mit [PDF zu Bildern](/help/tool-convert-pdf-to-images) speichern.

### Format und Optionen {#format-and-options}

| Einstellung | Was sie macht |
| --- | --- |
| **Format** (Symbolleiste) | **PNG** (Standard) und **TIFF** sind exakt, **JPEG** und **WebP** ergeben kleine Dateien mit einem kleinen Verlust, **BMP** ist für alte Programme. **Weitere Formate** listet alle anderen Formate auf |
| **Optionen** (Symbolleiste) | **Optimiertes Schreiben** macht ein JPEG kleiner, **Progressiv speichern** lässt es beim Laden Schritt für Schritt schärfer werden. Nur für JPEG |
| **Komprimierung**, **Qualität** (Abschnitt **Bild** rechts) | 0 bis 100 oder **Standard**. Bei JPEG und WebP ergibt eine tiefere **Qualität** kleinere Dateien mit mehr sichtbaren Schäden. Bei den anderen Formaten **Standard** belassen |

Ein Bild behält seine Grösse in Pixeln und hat die Farben, die auf der Seite zu sehen sind. Durchsichtige Teile bleiben durchsichtig; JPEG und BMP kennen keine Transparenz und erhalten einen weissen Hintergrund.

### Dateinamen {#file-names}

**Dateiname** ist ein Muster: `{source_base}_img_#` ergibt *Report_img_1*, *Report_img_2* und so weiter. Die Endung, zum Beispiel *.png*, kommt von selbst dazu. Die Nummer ist die Nummer des Bilds in der Liste, darum fehlen die Nummern der weggelassenen Bilder. **Namensplatzhalter** listet auf, was möglich ist, und fügt es mit einem Klick ein:

| Im Namen | Wird ersetzt durch |
| --- | --- |
| `#` | Die Nummer des Bilds in der Liste; `##` schreibt sie mit einer Null davor (01, 02) |
| `@` | Die Nummer der ersten Seite mit dem Bild |
| `{source_base}` | Den Namen des Dokuments ohne Endung |
| `{date}` | Das heutige Datum, zum Beispiel 2027-03-15 |

**Vorhandene Dateien** sagt, was geschieht, wenn eine Datei mit demselben Namen im Ordner ist: **Fragen**, **Überschreiben**, **Überspringen** oder **Umbenennen**, siehe [Werkzeuge, die mehrere Dateien schreiben](/help/tools#tools-that-write-more-files).

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| *Keine Bilder auf den gewählten Seiten* | Die Seiten enthalten nur Text und Zeichnungen. **Alle Seiten durchsuchen** sucht im ganzen Dokument |
| *Alle Dateien würden … heissen* oder *… Dateien hätten denselben Namen wie eine andere Datei* | Unter **Dateiname** ein `#` einfügen |
| **Bilder exportieren** ist grau | Kein Bild hat ein Häkchen, oder die Namen stimmen nicht – der Grund steht über **Ausgabedateien** |
| *Bilder herauslösen mit Fehlern beendet* | Der Dialog listet die nicht gespeicherten Bilder und den Grund auf: Das Bild ist nicht lesbar, es ist zu gross für das Format (WebP fasst höchstens 16'383 Pixel pro Seite), der Datenträger ist voll, oder ein anderes Programm verwendet die Datei. **… Dateien wiederholen** versucht nur diese nochmals, **Ordner wählen** schreibt sie in einen anderen Ordner |
| Ein Bild kommt in vielen Streifen oder Stücken heraus | Das Programm, mit dem das PDF erstellt wurde, hat es so gespeichert. Die ganze Seite mit [PDF zu Bildern](/help/tool-convert-pdf-to-images) speichern |
| Eine Frage nach dem Besitzerpasswort | Der Autor erlaubt das Kopieren des Inhalts nicht, siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |

**Stopp** beendet den Export; die vorher geschriebenen Dateien bleiben ganz, und **Geschriebene Dateien löschen** im Dialog entfernt sie wieder.

### Befehlszeile {#command-line}

PdfTool exportiert die Bilder mit demselben Werkzeug; sein Muster verwendet `%` für die Nummer des Bilds:

```
pdftool fetch-images input.pdf --image-output-dir out --image-template-fn "Image_%"
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
