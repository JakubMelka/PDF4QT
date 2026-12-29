---
title: Bilder zu PDF
category: tools
order: 56
summary: Aus Fotos, Scans oder Bildschirmfotos ein neues Dokument erstellen.
keywords: bilder zu pdf, jpg zu pdf, jpeg zu pdf, png zu pdf, tiff zu pdf, fotos, bilder, scans, bilder zusammenfügen, foto eines dokuments, seitengrösse, ränder, anker, zuschneiden, drehen, einfügen, bildschirmfoto, images to pdf, jpg to pdf, jpeg to pdf, png to pdf, tiff to pdf, photos, pictures, scans, combine images, photo of a document, page size, margins, anchor, crop, rotate, paste, screenshot
related: /tools/convert.images-to-pdf, /tools/pages.add-image, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tools
---
«Bilder zu PDF» macht aus Fotos, Scans oder Bildschirmfotos ein neues PDF: eine Seite pro Bild, in der gewünschten Reihenfolge. Die Bilddateien werden nicht geändert. Zum Scannen von Papierseiten gibt es [Scannen zu PDF](/help/tool-convert-scan). Um Bilder in ein bestehendes Dokument einzufügen, [Bild als Seite einfügen](/help/tool-pages-add-image) verwenden.

### Schritt für Schritt {#step-by-step}

1. In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen, auf **Bilder zu PDF** und dann auf **Bilder zu PDF öffnen** klicken. Oder **Ctrl+K** drücken und *bilder zu pdf* tippen. Es muss kein Dokument geöffnet sein. Das Werkzeug öffnet sich in einem eigenen Tab «Neues Dokument».
2. Die Bilder hinzufügen: die Dateien irgendwo ins Fenster ziehen, oder auf **Bilder hinzufügen › Bilddateien…** (**Ctrl+Alt+I**) klicken und sie auswählen. Weitere lassen sich jederzeit hinzufügen.
3. Die Bilder im linken Bereich ordnen: Das erste Bild ist Seite 1. Ein Bild an seinen Platz ziehen oder das Ordnen **Sortieren** in der Symbolleiste überlassen.
4. Ein Bild anklicken, um seine Seite in der Mitte genau so zu sehen, wie sie im PDF sein wird. Liegt ein Foto auf der Seite? In der Symbolleiste auf **Nach links drehen** oder **Nach rechts drehen** klicken.
5. Die Seiten sind A4 mit einem Rand von 10 mm und dem ganzen Bild in der Mitte. Um das zu ändern, **Grösse** in der Symbolleiste und **Seitenlayout** rechts verwenden, siehe [Die Seite](#the-page).
6. Auf **PDF erstellen** klicken.
7. Im Dialog **In diesem Tab öffnen** wählen und auf **Dokument öffnen** klicken: Das neue Dokument öffnet sich ungespeichert, zum Speichern **Ctrl+S** drücken. Oder **Als Datei speichern** wählen, um es sofort in eine Datei zu schreiben. **Ergebnis verwerfen** führt zurück zu den Bildern.

Das neue Dokument besteht aus Bildern. Um seinen Text zu durchsuchen und zu kopieren, darin [Text erkennen](/help/tool-convert-ocr) ausführen.

### Die Bilder {#the-images}

PNG, JPEG, TIFF, BMP, WebP, GIF und andere Pixelformate lassen sich hinzufügen, höchstens 1000 Bilder. Jede Seite eines mehrseitigen TIFF wird eine Seite.

Ein Bild anklicken, um es auszuwählen; **Ctrl** oder **Shift** wählt weitere aus. Diese Knöpfe der Symbolleiste wirken auf die ausgewählten Bilder:

| Knopf | Wirkung |
| --- | --- |
| **Nach links drehen**, **Nach rechts drehen** | Dreht das Bild um 90°. Mit **Ausrichtung: Auto** dreht sich seine Seite mit |
| **Zuschneiden** | Schneidet die Ränder ab, siehe [Ein Bild zuschneiden](#crop-an-image) |
| **Duplizieren** | Fügt das Bild nochmals hinzu, als eigene Seite |
| **Entfernen** | Nimmt das Bild aus der Liste; die Datei bleibt auf dem Datenträger |

**Sortieren** ordnet die Liste nach **Dateiname** (*scan 2* kommt vor *scan 10*), nach **Ordner, dann Dateiname**, nach **Dateityp** oder dreht sie um (**Reihenfolge umkehren**).

Um ein in einem anderen Programm kopiertes Bild einzufügen, zum Beispiel ein Bildschirmfoto, **Ctrl+V** drücken oder auf **Bilder hinzufügen › Aus Zwischenablage einfügen** klicken.

**Umbenennen** rechts neben **Ausgewähltes Bild** gibt dem Bild im Werkzeug einen anderen Namen. Das erste Bild gibt dem PDF seinen Namen; die Bilddatei behält ihren eigenen.

### Ein Bild zuschneiden {#crop-an-image}

1. Das Bild auswählen und in der Symbolleiste auf **Zuschneiden** klicken.
2. In der Mitte an den Griffen des Rahmens ziehen; die abgedunkelten Teile werden abgeschnitten. Oder rechts die Zahlen tippen: **Gleiche Ränder** schneidet auf allen vier Seiten denselben **Rand** ab, **Zuschnittrahmen** hat **Links**, **Oben**, **Breite** und **Höhe** in Pixeln.
3. Um alle Bilder gleich zuzuschneiden, zum Beispiel den schwarzen Rand eines Scanners, unter **Anwenden auf** die Option **Alle Bilder** wählen.
4. Auf **Zuschnitt anwenden** klicken. **Esc** oder **Zuschneiden** verlässt den Zuschnitt ohne Änderung; bis dahin ist **PDF erstellen** grau.

**Zuschnitt zurücksetzen** zeigt wieder das ganze Bild; danach auf **Zuschnitt anwenden** klicken, um einen früheren Zuschnitt zu entfernen. Die Bilddatei wird nie zugeschnitten.

### Die Seite {#the-page}

| Einstellung | Wirkung | Standard |
| --- | --- | --- |
| **Grösse** (Symbolleiste) | **A4**, **A3**, **A5**, **Letter**, **Legal** oder **Benutzerdefiniert** (die Felder **Breite** und **Höhe** erscheinen im **Seitenlayout**). **An Bild anpassen** macht jede Seite so gross wie ihr Bild samt Rändern; für eine Seite ohne weisse Ränder die Ränder auf 0 stellen | A4 |
| **Ausrichtung** | **Auto** dreht jede Seite passend zu ihrem Bild; **Hochformat** und **Querformat** halten alle Seiten gleich | Auto |
| **Ränder** | Der weisse Raum auf jeder Seite in Millimetern; weniger als die Hälfte der kürzeren Seitenlänge. 0 ist ohne Ränder | 10 mm |
| **Bild** | **Einpassen, proportional** zeigt das ganze Bild innerhalb der Ränder. **Füllen, proportional** bedeckt die ganze Fläche, die Kanten können abgeschnitten werden. **Strecken** füllt die Fläche genau, das Bild kann verzerrt werden. **Originalgrösse** behält die im Bild gespeicherte Grösse auf Papier | Einpassen, proportional |
| **Anker** | Wo das Bild innerhalb der Ränder liegt, einer von neun Plätzen | Mitte mittig |

Die Einstellungen sind für alle Seiten gleich. **Originalgrösse** und **An Bild anpassen** verwenden die im Bild gespeicherte Auflösung (ein Scan eines A4-Blatts bekommt die Grösse A4); ein Bild ohne Auflösung gilt als 300 dpi.

### Die Grösse der Datei {#the-size-of-the-file}

**Zusammenfassung** rechts zeigt die geschätzte Grösse. Handyfotos ergeben ein grosses PDF; in der Symbolleiste unter **Optimieren** einen anderen Wert wählen:

| Optimieren | Wirkung |
| --- | --- |
| **Aus** (Standard) | Die Bilder werden ohne Qualitätsverlust gespeichert |
| **Qualität bevorzugen** | Grosse Fotos werden auf 200 dpi reduziert, JPEG-Qualität 80 |
| **Minimale Grösse** | 110 dpi, JPEG-Qualität 60 – für E-Mail |

Die versteckten Daten eines Fotos – Ort und Zeit der Aufnahme, das Handy – kommen nicht ins PDF.

### Tastatur und Maus {#keyboard-and-mouse}

| Taste oder Maus | Wirkung |
| --- | --- |
| Ctrl+Alt+I | Fügt Bilddateien hinzu |
| Ctrl+V | Fügt das Bild aus der Zwischenablage ein |
| Alt+Up, Alt+Down | Verschiebt das Bild in der Liste |
| Delete, Backspace | Entfernt die ausgewählten Bilder aus der Liste |
| Pfeiltasten, mit Ctrl um zehn Pixel | Verschieben den Zuschnittrahmen; mit Shift ändern sie seine Grösse (zuerst den Rahmen anklicken) |
| Esc beim Zuschneiden | Verlässt den Zuschnitt ohne Änderung |

**Rückgängig** und **Wiederholen** in der Symbolleiste gehen durch alle Änderungen an den Bildern und an den Einstellungen.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| Ein rot geschriebener Grund in der Liste, zum Beispiel *Das Bild kann nicht gelesen werden.*, und **PDF erstellen** ist grau | Die Datei ist beschädigt oder kein Bild. In ihrer Zeile auf **Datei entfernen** klicken |
| *… ist bereits in der Liste* | Eine Datei lässt sich nur einmal hinzufügen. Für eine zweite Seite damit **Duplizieren** verwenden |
| *Kein Bild in der Zwischenablage* | Zuerst das Bild kopieren, nicht seinen Dateinamen |
| *Liste mit … Dateien verwerfen?* | Das Werkzeug wird mit hinzugefügten oder geänderten Bildern verlassen. **Weiter umwandeln** führt zurück, **Liste verwerfen** vergisst sie; die Bilddateien bleiben, wie sie sind |

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
