---
title: Gescannte Seiten vorbereiten
category: tools
order: 27
summary: Gescannte Seiten gerade richten, aufteilen und zuschneiden.
keywords: scans vorbereiten, gescannte seiten vorbereiten, gerade richten, begradigen, schräglage, schräg, schiefer scan, doppelseite teilen, doppelseite, buchscan, bundsteg, buchrücken, scan zuschneiden, scan bereinigen, schwarzer rand, dunkler rand, schiefe seite, zwei seiten auf einem blatt, buchseiten trennen, prepare scans, prepare scanned pages, deskew, straighten, skew, skewed scan, split spread, two-page spread, book scan, gutter, spine, crop scan, clean up scan, black border, dark edge, crooked page, double page, two pages on one sheet, separate pages of a book
related: /tools/pages.prepare-scans, /help/tool-convert-ocr, /help/tools
---
«Gescannte Seiten vorbereiten» richtet schiefe Seiten gerade, teilt die Doppelseiten eines gescannten Buchs auf und schneidet dunkle oder leere Ränder weg. Die Bilder werden nicht neu codiert und verlieren darum keine Qualität. Am besten vor der [Texterkennung](/help/tool-convert-ocr) ausführen: Gerade Seiten werden besser gelesen. Um aus Papierseiten ein Dokument zu machen, [Scannen zu PDF](/help/tool-convert-scan) verwenden, um Seiten um 90° zu drehen [Seiten drehen](/help/tool-pages-rotate), und um die Ränder eines nicht gescannten Dokuments wegzuschneiden [Seiten zuschneiden](/help/tool-pages-crop).

### Schritt für Schritt {#step-by-step}

1. Das gescannte Dokument öffnen, in der Symbolleiste auf «Werkzeuge» klicken und «Gescannte Seiten vorbereiten» wählen. Oder Ctrl+K drücken, *scans vorbereiten* tippen und das Dokument auf der Seite des Werkzeugs wählen. Links stehen die Seiten, in der Mitte ist die Seite, rechts sind ihre Einstellungen.
2. Im linken Bereich die Seiten anhaken. Zu Beginn sind alle Seiten angehakt.
3. Auf **Auf ausgewählten erkennen** klicken und **Angehakte Seiten** wählen. Das Werkzeug misst die Schräglage, den Inhalt und den Buchrücken der Seiten. Schiefe gescannte Seiten sind jetzt gerade gerichtet; aufgeteilt oder zugeschnitten ist noch nichts.
4. Sind die Seiten Doppelseiten eines Buchs, unter **Aufteilen**, **Modus** den Eintrag **Zwei Seiten nebeneinander** wählen. Um dunkle Ränder wegzuschneiden, unter **Zuschneiden**, **Modus** den Eintrag **Automatisch auf Inhalt** wählen.
5. Auf **Auf ausgewählte übertragen** klicken und wählen, was die anderen angehakten Seiten von dieser Seite übernehmen: **Gerade richten**, **Aufteilen**, **Zuschneiden** oder **Alle Einstellungen**. Jede Seite behält ihren eigenen erkannten Winkel und ihre eigene Teilungslinie, ausser diese wurden auf der Ausgangsseite von Hand geändert.
6. Links durch die Seiten klicken und ändern, was nicht passt: den Winkel, die Teilungslinie, den Zuschnitt. Die Zeichen neben einer Seite sagen, was mit ihr geschieht.
7. In der Symbolleiste auf den Knopf **Ergebnisansicht** klicken: Er zeigt die Seiten so, wie sie geschrieben werden. Nochmals klicken, um zurückzukehren.
8. Auf **Seiten vorbereiten** klicken (oder Ctrl+Enter drücken) und wählen, was mit dem Ergebnis geschieht, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Bleibt es in diesem Tab, das Dokument mit Ctrl+S speichern; «Rückgängig» im Dokument bringt die ursprünglichen Seiten in einem Schritt zurück.

Die Zeile unten im rechten Bereich zählt die Seiten, die gerade gerichtet, aufgeteilt und zugeschnitten werden, und sagt, wie viele Seiten das Dokument haben wird. Die Einstellungen der Seiten gehören zum geöffneten Werkzeug. Beim Schliessen mit noch nicht geschriebenen Änderungen fragt es zuerst nach: **Weiter vorbereiten** oder **Einstellungen verwerfen**.

### Häufige Aufgaben {#frequent-tasks}

| Was gewünscht ist | Was tun |
| --- | --- |
| Alle Seiten gerade richten | Schritte 1 bis 3, dann **Seiten vorbereiten** |
| Eine Seite von Auge gerade richten | Seite anzeigen, **Seite gerade richten** einschalten und `[` oder `]` drücken, bis die Zeilen waagrecht sind. *Raster 10 mm* in der Symbolleiste zeigt Linien zum Vergleichen |
| Ein gescanntes Buch aufteilen | Erkennen, auf einer Seite **Zwei Seiten nebeneinander** wählen, dann **Auf ausgewählte übertragen**, **Aufteilen** |
| Den Umschlag ganz lassen | Umschlag anzeigen, unter **Aufteilen**, **Modus** den Eintrag **Keine** wählen |
| Ein Buch aufteilen, das von rechts nach links gelesen wird | Unter **Reihenfolge** den Eintrag **Rechte Seite zuerst** wählen |
| Den Schatten in der Buchmitte wegschneiden | **Bundsteg** auf die Breite des Schattens einstellen |
| Allen Seiten dieselbe Grösse geben | Unter **Zuschneiden**, **Modus** den Eintrag **Gleiche Grösse auf allen Seiten** wählen, dann **Auf ausgewählte übertragen**, **Zuschneiden** |
| Bei einer Seite neu anfangen | **Seite zurücksetzen**, **Diese Seite** |

### Erkennung {#detection}

- **Auf ausgewählten erkennen** bietet **Angehakte Seiten** und **Diese Seite** (nur die angezeigte Seite) an.
- Eine erkannte Schräglage wird nur auf einer gescannten Seite von selbst angewendet, und nur, wenn die Erkennung sicher genug ist und der Winkel nicht kleiner ist als **Winkel ignorieren unter**, zu Beginn 0.10°.
- Aufgeteilt wird nie von selbst. Ist das Aufteilen gewählt, beginnt die Teilungslinie beim erkannten Buchrücken, oder in der Mitte der Seite, wenn kein Buchrücken gefunden wurde.
- Ein von Hand geänderter Wert wird von einer neuen Erkennung nie überschrieben. **Seite zurücksetzen** setzt diese Seite oder die angehakten Seiten auf die Standardwerte und die erkannten Werte zurück.
- Eine Seite, die grösser ist als etwa 116 × 116 Zoll, wird nicht erkannt; ihre Werte lassen sich trotzdem von Hand einstellen.
- **Stopp** beendet die Erkennung und behält die bis dahin erkannten Werte.

### Gerade richten, aufteilen und zuschneiden {#deskew-split-and-crop}

- **Seite gerade richten** dreht die Seite um höchstens 10° in beide Richtungen. **Erkannten Wert verwenden** übernimmt den gemessenen Winkel. Die Tasten `[` und `]` drehen die Seite um 0.05°, mit Shift um 0.5°; das Raster über der Seite, einschaltbar mit *Raster 10 mm* in der Symbolleiste, hilft beim Beurteilen der Zeilen. Das Raster ist nur am Bildschirm zu sehen.
- **Aufteilen** macht aus einer Seite zwei: nebeneinander oder übereinander. **Position** ist die Teilungslinie, die sich auch auf der Seite ziehen lässt (die orange Linie). **Bundsteg** ist die Breite des Streifens an der Linie, der auf beiden Seiten weggelassen wird, 0 bis 200 mm. **Reihenfolge** sagt, welche Hälfte zuerst kommt.
- **Zuschneiden** ist zu Beginn ausgeschaltet. **Automatisch auf Inhalt** schneidet auf den erkannten Inhalt zu, **Manuell** auf das grüne Rechteck, das sich auf der Seite an seinen Griffen ziehen lässt, **Gleiche Grösse auf allen Seiten** gibt allen Seiten eine Grösse, auf Wunsch getrennt für ungerade und gerade Seiten. **Rand** ist der freie Platz um den Inhalt, zu Beginn 5 mm.
- Eine aufgeteilte Seite lässt sich nicht von Hand zuschneiden.
- Die Pfeiltasten verschieben einen manuellen Zuschnitt um 1 pt, mit Shift ändern sie seine Grösse. «Rückgängig» nimmt höchstens 100 Schritte zurück.
- Auf der Seite vergrössern und verkleinern `+` und `-` die Ansicht, `0` oder `P` passt die Seite ein. In der Liste links hakt die Leertaste die Seite an oder ab.

### Die Tabelle {#the-table}

**Tabellenansicht** in der Symbolleiste zeigt eine Tabelle anstelle der Seite; nochmals auf den Knopf klicken, um zurückzukehren. Die Tabelle listet alle Seiten auf, mit der erkannten und der angewendeten Schräglage, der Aufteilung, dem Zuschnitt und den Warnungen. Ein Klick auf eine Spalte sortiert danach; F2 ändert die angewendete Schräglage einer Seite. Mit der Tastatur wählen Ctrl+Links und Ctrl+Rechts die Spalte zum Sortieren, Ctrl+Auf und Ctrl+Ab die Richtung. Der Filter im linken Bereich zeigt nur die Seiten mit Änderungen, mit einer Schräglage über einem Grenzwert oder mit Warnungen.

### Seiten mit einer Textebene {#pages-with-a-text-layer}

Eine von PDF4QT geschriebene Textebene würde nicht mehr auf eine geänderte Seite passen. Haben zu ändernde Seiten eine solche Ebene, fragt das Werkzeug vor dem Schreiben:

- **Textebene entfernen und fortfahren** ändert die Seiten ohne ihre Ebene. Danach den Text nochmals erkennen lassen.
- **Diese Seiten überspringen** lässt sie, wie sie sind.

### Signierte und geschützte Dokumente {#signed-and-protected-documents}

- Ein signiertes Dokument bleibt signiert: Die Änderung wird hinter dem signierten Teil der Datei angefügt. Die Signaturen gelten nicht für die geänderten Seiten und zeigen dann, dass das Dokument nach dem Signieren geändert wurde.
- Ein zertifiziertes Dokument lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved).
- Das Dokument muss Änderungen erlauben; das Aufteilen braucht zusätzlich die Berechtigung, Seiten zusammenzustellen. Fehlt sie, fragt das Werkzeug nach dem [Besitzerpasswort](/help/tools#the-document-does-not-allow-it).

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Seiten vorbereiten** ist grau, *Keine Seite würde sich ändern* | Seiten erkennen lassen oder die Einstellungen einer Seite ändern |
| *Keine Seite ist angehakt.* | Links die Seiten anhaken; **Alle** hakt jede Seite an |
| *Es wurde kein Buchrücken erkannt.* | Die Teilungslinie ist in der Mitte der Seite. Linie ziehen oder ihre **Position** eintippen |
| *… erkannt, unter dem ignorierten Winkel* | Die Seite ist fast gerade. Auf **Erkannten Wert verwenden** klicken oder **Winkel ignorieren unter** verkleinern |
| **Erkannten Wert verwenden** ist grau | Die Schräglage dieser Seite ist nicht bekannt: erkennen lassen oder den **Winkel** eintippen |
| Der Zuschnitt **Manuell** lässt sich nicht wählen | Die Seite ist aufgeteilt. Einen anderen Zuschnitt wählen oder die Seite nicht aufteilen |
| Eine Seite wird auf die falsche Seite gedreht | **Winkel** korrigieren; ein positiver Wert ist für Zeilen, die nach rechts abfallen |
| Die anderen Seiten haben sich nach **Auf ausgewählte übertragen** nicht geändert | Nur die angehakten Seiten übernehmen die Einstellungen. Die Statusleiste sagt, wie viele Seiten geändert wurden und wie viele ihre eigenen Werte behalten haben |
| Das Werkzeug fragt wegen einer Textebene | Siehe [Seiten mit einer Textebene](#pages-with-a-text-layer) |

### Was das Werkzeug nicht macht {#what-the-tool-does-not-do}

- Zuschneiden löscht nichts: Der Text ausserhalb des zugeschnittenen Bereichs bleibt in der Datei, und die Suche findet ihn weiterhin. Um Inhalt zu entfernen, [Inhalt schwärzen](/help/tool-protect-redact) verwenden.
- Kommentare werden beim Geraderichten einer Seite nicht mitgedreht.
- Eine Seite eines Dokuments mit Tags wird nicht aufgeteilt, und eine Seite mit beschädigtem Inhalt wird nicht gerade gerichtet. Die Warnungen weisen darauf hin.
- Lesezeichen und Links auf eine aufgeteilte Seite führen zu ihrer ersten Hälfte. Die Seitenbezeichnungen werden neu nummeriert.
- Es entfernt kein Bildrauschen und korrigiert nicht die Perspektive einer Fotografie. [Text erkennen](/help/tool-convert-ocr) kann beides auf seinem Arbeitsbild.
- Es steht KI-Assistenten nicht zur Verfügung.
