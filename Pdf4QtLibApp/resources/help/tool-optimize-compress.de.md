---
title: Verkleinern
category: tools
order: 29
summary: Ein PDF in einem Schritt kleiner machen.
keywords: verkleinern, komprimieren, schrumpfen, kleiner, grösse reduzieren, pdf kleiner machen, datei kleiner machen, datei zu gross, zu gross für e-mail, anhang, upload-limit, optimieren, dateigrösse, jpeg, dpi, herunterrechnen, vorgabe, vorher und nachher, compress, shrink, smaller, reduce size, make a pdf smaller, make the file smaller, file too large, too big for e-mail, attachment, upload limit, optimize, file size, jpeg, dpi, downsample, preset, before and after
related: /tools/optimize.compress, /help/tool-optimize-images, /help/tool-optimize-structure, /help/tool-optimize-bitonal, /help/tools
---
«Verkleinern» macht ein PDF in einem Schritt kleiner, zum Beispiel für den Versand per E-Mail. Wissen über Bildkomprimierung oder den inneren Aufbau eines PDF ist nicht nötig: eine Vorgabe wählen, das gemessene Ergebnis ansehen und auf **Verkleinern** klicken.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Verkleinern** wählen. Oder **Ctrl+K** drücken, *verkleinern* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Das Werkzeug öffnet sich mit der Vorgabe **Ausgewogen** oder mit der zuletzt verwendeten und misst sofort das Ergebnis. **Ergebnis** rechts zeigt die Grösse vorher und nachher, zum Beispiel *18.2 MB → 4.1 MB*, und die Ersparnis in Prozent.
3. Immer noch zu gross? In der Symbolleiste **Kleinere Datei** wählen. Sehen die Bilder schlecht aus? **Beste Qualität** wählen. Jede Änderung wird neu gemessen.
4. Die Seiten prüfen. Die blaue Linie in der Mitte teilt die Seite: Links davon ist die Seite **VORHER**, rechts davon die Seite **NACHHER**. Den runden Griff der Linie über ein Bild ziehen, um es zu vergleichen. Zoomen und Blättern gehen wie gewohnt.
5. Auf **Verkleinern** klicken. Der Dialog zeigt die neue Grösse. **Als Kopie speichern** ist empfohlen: Es schreibt eine neue Datei mit `_compressed` am Ende des Namens, und das Original bleibt, wie es ist. **In diesem Tab behalten** und **Originaldatei überschreiben** sind die anderen Möglichkeiten, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result).

Vor dem letzten Schritt wird nichts geschrieben. **Abbrechen** oder **Esc** verlässt das Werkzeug, und das Dokument bleibt, wie es war.

### Vorgaben {#presets}

| Vorgabe | Bilder | Struktur | Typische Verwendung |
| --- | --- | --- | --- |
| Kleinere Datei | Auf 110 dpi reduziert (genug für den Bildschirm), JPEG-Qualität 60 | Vollständige Bereinigung | E-Mail-Anhänge, Upload-Limits |
| Ausgewogen | Auf 200 dpi reduziert, JPEG-Qualität 80; meist kein sichtbarer Unterschied | Vollständige Bereinigung | Standard für die meisten Dokumente |
| Beste Qualität | Bleiben, wie sie sind | Vollständige Bereinigung (verlustfrei) | Druck, Archivierung |
| Benutzerdefiniert… | Eigene Einstellungen im Bereich «Benutzerdefiniert» | Eigene Einstellungen im Bereich «Benutzerdefiniert» | Wenn eine Vorgabe nicht genügt |

*dpi* ist die Anzahl Bildpunkte pro Zoll der Seite: Mehr Punkte bedeuten schärfere Bilder und eine grössere Datei. Ein Bild, das schon weniger Punkte hat, als die Vorgabe verlangt, wird nicht vergrössert.

### Der Bereich «Benutzerdefiniert» {#the-custom-panel}

In der Symbolleiste auf **Benutzerdefiniert…** klicken, um den Bereich zu öffnen. Ausserhalb klicken, um ihn zu schliessen; nochmals auf **Benutzerdefiniert…** klicken, um die Werte zu ändern.

| Einstellung | Was sie bewirkt | Standard |
| --- | --- | --- |
| **Herunterrechnen auf** | Die Auflösung der Bilder: 72, 96, 110, 150, 200 oder 300 dpi. 110 genügt für den Bildschirm, 300 ist Druckqualität | 150 dpi |
| **JPEG-Qualität** | 1 bis 100. Eine kleinere Zahl ergibt eine kleinere Datei und Fotos mit mehr sichtbaren Schäden | 75 |
| **Qualität bevorzugen** / **Minimale Grösse** | **Qualität bevorzugen** lässt ein Bild in Ruhe, wenn seine Auflösung nur wenig über der gewählten liegt, **Minimale Grösse** reduziert es auch dann | Minimale Grösse |
| **Originalbild behalten, wenn das neue grösser ist** | Ein Bild wird nur ersetzt, wenn es kleiner wird | Ein |
| **Transparenz beibehalten** | Durchsichtige Teile von Bildern bleiben durchsichtig. Ausgeschaltet werden sie weiss | Ein |
| **Dateistruktur bereinigen und neu komprimieren** | Die Schritte von [Struktur optimieren](/help/tool-optimize-structure). Sie ändern das Aussehen der Seiten nicht | Ein |

### Was der rechte Bereich zeigt {#what-the-right-panel-shows}

**Was sich ändert** listet die Teile der Datei mit ihrer Grösse vorher und nachher auf: **Bilder**, **Schriftarten**, **Seiteninhalt** und **Struktur**. So ist zu sehen, was den Platz braucht. Steckt fast alles in den Bildern, hilft eine stärkere Vorgabe; steckt es in den Schriftarten oder im Seiteninhalt, kann keine Vorgabe viel einsparen.

### Wann ein anderes Werkzeug besser ist {#when-another-tool-is-better}

- [In Schwarz-Weiss umwandeln](/help/tool-optimize-bitonal) – gescannter Text auf weissem Papier. Eine Seite in reinem Schwarz-Weiss braucht viel weniger Platz als eine in Farbe oder Grau.
- [Bilder optimieren](/help/tool-optimize-images) – um die Einstellungen Bild für Bild zu wählen oder einzelne Bilder auszulassen.
- [Struktur optimieren](/help/tool-optimize-structure) – um die Schritte der Bereinigung zu wählen.
- [Aufteilen](/help/tool-pages-split) – wenn die Datei unter eine Grenze passen muss und die Bilder scharf bleiben sollen.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Text, Zeichnungen, Formulare, Kommentare, Gliederung und Metadaten bleiben, wie sie sind. Der Text bleibt durchsuchbar und scharf.
- Die Bilder aller Ebenen werden neu komprimiert, auch die einer gerade ausgeblendeten Ebene. Kleine Bilder, die direkt im Inhalt einer Seite stehen (Inline-Bilder), und die Bilder von Kommentaren, zum Beispiel Stempel, bleiben, wie sie sind.
- CMYK- und Lab-Bilder werden beim neuen Komprimieren in RGB umgewandelt. Für eine Datei, die in die Druckerei geht, **Beste Qualität** verwenden.
- Die Datei wird als Ganzes neu geschrieben, darin gespeicherte ältere Versionen sind also weg. **Fast Web View** (eine Datei, die sich schon während des Herunterladens anzeigen lässt) bleibt nicht erhalten.
- Eine Angabe von PDF/A oder PDF/UA (Standards für Archivierung und Barrierefreiheit) wird entfernt, weil das Ergebnis nicht gegen den Standard geprüft wird. Der Dialog weist darauf hin.
- Ein signiertes Dokument lässt sich nur als Kopie speichern, und die Signaturen der Kopie sind nicht gültig. Zuerst verkleinern, dann signieren.
- Ein mit einem Passwort geschütztes Dokument bleibt mit demselben Passwort geschützt.

### Tastatur und Maus {#keyboard-and-mouse}

| Taste oder Maus | Was sie bewirkt |
| --- | --- |
| Griff der blauen Linie ziehen | Verschiebt die Linie zwischen **VORHER** und **NACHHER** |
| Pfeil links, Pfeil rechts | Verschieben die Linie, wenn ihr Griff den Tastaturfokus hat; mit Shift um einen Pixel |
| Home, End | Zeigen die ganze Seite nach oder die ganze Seite vor dem Verkleinern |

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Datei kann mit diesen Einstellungen nicht verkleinert werden* und ein graues **Verkleinern** | Das Ergebnis wäre nicht kleiner, zum Beispiel weil die Datei schon einmal komprimiert wurde. Auf **«Kleinere Datei» versuchen** klicken oder unter **Was sich ändert** nachsehen, was den Platz braucht. Es wird nichts geschrieben |
| *wird gemessen…* dauert lange | Ein Dokument mit vielen Bildern braucht Zeit. Ein Klick auf **Verkleinern** geht auch ohne Warten |
| *Nicht gemessen* | Der Vorgang wurde gestoppt. Auf **Verkleinern** klicken oder eine Vorgabe wählen, um neu zu messen |
| *Kann nicht gemessen werden* | Der Grund steht unter dem Text, zum Beispiel dass der Autor des Dokuments keine Änderungen erlaubt. Siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |
| Das Werkzeug ist für ein Dokument grau | Das Dokument ist gesperrt. Entsperren oder **Kopie bearbeiten** verwenden |

> [!NOTE] Wenig Arbeitsspeicher
> Das Werkzeug bearbeitet mehrere Bilder gleichzeitig. Geht dem Computer bei einem sehr grossen Dokument der Arbeitsspeicher aus, die [Multithreading-Strategie](/settings/advanced#multithreading-strategy) auf «Ein Thread» stellen: Das Werkzeug ist langsamer, hält aber nur ein Bild aufs Mal im Speicher. Die Einstellung bremst auch das Zeichnen der Seiten, bis sie wieder zurückgestellt wird.

### Befehlszeile {#command-line}

Dieselbe Optimierung gibt es in PdfTool für Skripte und Stapelverarbeitung. Der Befehl überschreibt seine Eingabedatei, darum mit einer Kopie arbeiten:

```
pdftool optimize --opt-images input.pdf
pdftool optimize --opt-images --opt-images-color-dpi 150 --opt-images-gray-dpi 150 input.pdf
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
