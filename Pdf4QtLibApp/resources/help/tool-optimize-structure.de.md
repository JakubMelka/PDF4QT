---
title: Struktur optimieren
category: tools
order: 30
summary: Die Datei verkleinern, ohne das Aussehen der Seiten zu verändern.
keywords: optimieren, struktur, objekte, verlustfrei, aufräumen, kleiner ohne qualitätsverlust, nicht verwendete objekte entfernen, identische objekte zusammenführen, neu komprimieren, objektstreams, bericht kopieren, optimize, structure, objects, lossless, clean up, smaller without losing quality, remove unused objects, merge identical objects, recompress, flate, object streams, copy report
related: /tools/optimize.structure, /help/tool-optimize-compress, /help/tool-optimize-images, /help/tools
---
«Struktur optimieren» macht ein PDF kleiner, indem es die inneren Objekte aufräumt – die kleinen Bausteine, aus denen eine PDF-Datei besteht. Jeder Schritt ist verlustfrei: Text, Bilder, Formulare, Kommentare und die Seiten sehen genau gleich aus. Am meisten hilft es bei Dateien, die oft bearbeitet wurden oder aus einem Programm stammen, das schlecht komprimiert. Die Bilder werden nicht neu komprimiert; dafür [Verkleinern](/help/tool-optimize-compress) oder [Bilder optimieren](/help/tool-optimize-images) verwenden.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Struktur optimieren** wählen. Oder **Ctrl+K** drücken, *struktur optimieren* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Rechts **Auszuführende Schritte** ansehen. Alle sechs Schritte sind eingeschaltet, es muss nichts geändert werden. **Dokument** darüber zeigt die Grösse der Datei und die Anzahl ihrer Objekte und Streams.
3. Auf **Struktur optimieren** klicken. Die Einsparung ist vorher nicht bekannt: Das Werkzeug misst sie während der Arbeit.
4. Der Dialog zeigt die Grösse vorher und nachher, die Anzahl ausgeführter Schritte und die Zeit. Wählen, was mit dem Ergebnis geschehen soll, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). **Bericht kopieren** im Dialog legt die Grössen und die Zahlen jedes Schritts als Text in die Zwischenablage.

### Schritte wählen {#choose-the-steps}

In der Symbolleiste auf **Schritte: 6 von 6** klicken und einen Schritt anklicken, um ihn aus- oder einzuschalten. **Alles auswählen** und **Leeren** in der Symbolleiste schalten alle ein oder aus; **Standard wiederherstellen** im Menü schaltet alle sechs wieder ein. Die Namen im Menü sind etwas länger als jene im Bereich rechts. Ausgeschaltete Schritte sind rechts grau: *Wird übersprungen*.

| Schritt | Was er bewirkt |
| --- | --- |
| Einfache Objekte einbetten | Kleine Werte (Zahlen, Namen, kurze Zeichenfolgen) werden direkt an Ort geschrieben, statt dass auf sie verwiesen wird |
| Null-Objekte entfernen | Einträge ohne Wert fallen weg |
| Nicht verwendete Objekte entfernen | Objekte, auf die kein Teil des Dokuments verweist, also Reste früherer Bearbeitungen, werden gelöscht |
| Identische Objekte zusammenführen | Objekte mit gleichem Inhalt werden nur einmal gespeichert |
| Objektspeicher verkleinern | Die Objekte werden neu nummeriert, damit keine Lücken bleiben |
| Flate-Streams neu komprimieren | Komprimierte Daten werden mit der stärksten Einstellung neu komprimiert. Der langsamste Schritt; er spart oft am meisten |

Das Werkzeug merkt sich die Auswahl für das nächste Mal.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die Datei wird als Ganzes neu geschrieben, ältere darin gespeicherte Versionen sind danach weg. **Schnelle Webansicht** (eine Datei, die sich schon während des Herunterladens anzeigen lässt) bleibt nicht erhalten. Ist **Nicht verwendete Objekte entfernen** ausgeschaltet, bleiben die Objekte in der Datei, die nur eine ältere Version verwendet hat.
- Die PDF-Version der Datei bleibt gleich.
- Eine Kennzeichnung als PDF/A oder PDF/UA (Standards für Archivierung und Barrierefreiheit) wird entfernt, weil das Ergebnis nicht gegen den Standard geprüft wird. Der Dialog weist darauf hin.
- Ein signiertes Dokument kann nur als Kopie gespeichert werden, und die Signaturen der Kopie sind nicht gültig.
- Ein mit einem Passwort geschütztes Dokument bleibt mit dem gleichen Passwort geschützt.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Was tun |
| --- | --- |
| *Datei kann mit diesen Schritten nicht verkleinert werden* unter **Ergebnis** | Die Datei ist schon gut aufgeräumt, das Ergebnis wäre nicht kleiner. Es wurde nichts geschrieben. Mehr Schritte einschalten oder [Verkleinern](/help/tool-optimize-compress) verwenden, das auch die Bilder verkleinert |
| *Mindestens einen Schritt zum Ausführen auswählen.* und **Struktur optimieren** ist grau | Alle Schritte sind ausgeschaltet. Auf **Alles auswählen** klicken |
| Das Werkzeug ist bei einem Dokument grau | Das Dokument ist gesperrt. Es entsperren oder **Kopie bearbeiten** verwenden |
| Eine Frage nach dem Besitzerpasswort | Der Autor erlaubt keine Änderungen, siehe [Wenn ein Werkzeug das Dokument ablehnt](/help/tools#when-a-tool-refuses-the-document) |

### Kommandozeile {#command-line}

Das gleiche Aufräumen gibt es in PdfTool für Skripte und Stapelverarbeitung. Der Befehl überschreibt die Eingabedatei, deshalb mit einer Kopie arbeiten; `--opt-all` führt alle Schritte aus, jeder Schritt hat auch eine eigene Option:

```
pdftool optimize --opt-all input.pdf
pdftool optimize --opt-remove-unused --opt-merge-identical --opt-recompress-flate input.pdf
```

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools).
