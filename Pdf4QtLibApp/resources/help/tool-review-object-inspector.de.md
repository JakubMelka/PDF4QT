---
title: Objektinspektor
category: tools
order: 81
summary: Die inneren Objekte der PDF-Datei ansehen.
keywords: objektinspektor, objekte, streams, inhaltsstream, dictionary, wörterbuch, pdf-syntax, entwickler, fehlersuche, trailer, katalog, innere struktur, hex-dump, in ein pdf hineinschauen, rohdaten, object inspector, objects, streams, content stream, dictionary, pdf syntax, developer, debug, xref, trailer, catalog, internal structure, hex dump, look inside a pdf, raw
related: /tools/review.object-inspector, /tools/review.statistics, /tools/review.report, /help/tools
---
«Objektinspektor» zeigt, woraus eine PDF-Datei im Innern besteht: ihre Objekte, deren Einträge und die darin gespeicherten Daten. Das Werkzeug ist für Entwickler gedacht und für alle, die in einer Datei die Ursache eines Problems suchen. Am Dokument ändert sich nichts.

Für gewöhnliche Fragen braucht es das Werkzeug nicht: [Dokumenteigenschaften](/help/document-properties) zeigen den Titel, die Schriftarten und die Sicherheit, [Dokumentstatistik](/help/tool-review-statistics) zeigt, was die Datei gross macht.

### Eine PDF-Datei in einer Minute {#a-pdf-file-in-one-minute}

- Eine PDF-Datei ist eine Menge nummerierter **Objekte**. `12 0 R` ist eine *Referenz* – ein Verweis auf das Objekt mit der Nummer 12.
- Ein **Dictionary** ist eine Liste benannter Einträge, zum Beispiel `/Type /Page`. Ein **Array** ist eine Liste von Werten in Klammern.
- Ein **Stream** ist ein Dictionary mit Daten: die Zeichenbefehle einer Seite, ein Bild, eine Schriftart.
- Der **Trailer** ist der Ausgangspunkt. Sein Eintrag `/Root` führt zum *Katalog*, und von dort führt der Eintrag `/Pages` zu den Seiten.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Objektinspektor** wählen. Oder **Ctrl+K** drücken, *objekt* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Mit dem ersten Knopf der Symbolleiste wählen, was der Baum links zeigt. Der Knopf trägt den Namen der aktuellen Ansicht, zu Beginn **Dokument**.
3. Auf den Pfeil einer Zeile klicken, um das Objekt zu öffnen. Der Text sagt, was es ist, zum Beispiel *Dictionary [6 Einträge]*.
4. Auf eine Zeile klicken. Die Mitte, **Inhalt**, zeigt das Objekt; der rechte Bereich zeigt seine Referenz, seinen Typ und eine kurze Beschreibung.
5. Zum Schluss auf **Schliessen** klicken.

### Ansichten {#views}

| Ansicht | Was der Baum zeigt |
| --- | --- |
| **Dokument** | Alles, ausgehend vom Trailer |
| **Seiten**, **Inhaltsstreams**, **Grafikzustände**, **Farbräume**, **Muster**, **Verläufe**, **Bilder**, **Formulare**, **Schriftarten**, **Aktionen**, **Kommentare** | Die Objekte einer Art. Eine Art, die im Dokument nicht vorkommt, wird nicht aufgeführt. **Formulare** sind wiederverwendbare Teile von Zeichnungen, keine Formulare zum Ausfüllen |
| **Objektliste** | Jedes Objekt der Datei einmal, nach seiner Nummer. Referenzen werden dort nicht verfolgt |

Beispiele:

- *Welche Schriftart wird hier verwendet?* **Schriftarten** wählen und ein Objekt öffnen; `/BaseFont` ist ihr Name.
- *Was zeichnet diese Seite?* **Seiten** wählen, die Seite öffnen und auf ihren Eintrag `/Contents` klicken.
- *Was ist das Objekt 45?* **Objektliste** wählen und zu `45 0 R` scrollen.

In der Ansicht **Dokument** wird ein Objekt nur einmal geöffnet. An anderen Stellen steht seine Referenz ohne Pfeil – sonst würde der Baum nie enden, weil eine Seite zu ihrem übergeordneten Objekt und wieder zurück führt. Auf eine solche Referenz klicken: Das Objekt erscheint trotzdem in der Mitte.

### Inhalt {#contents}

- Ein Dictionary, ein Array oder ein Wert erscheint in PDF-Syntax, so wie es in der Datei stehen würde.
- Ein Stream wird decodiert: Text erscheint als Text, andere Daten als Hex-Dump (die Bytes als Zahlen mit den Buchstaben daneben). Nur das erste 1 MB wird angezeigt.
- Ein Bild erscheint als Bild. Der rechte Bereich nennt zusätzlich seine Grösse, die Bit pro Komponente, den Farbraum und den Filter (die Art der Komprimierung).
- Die Zeile **Gespeichert** rechts erscheint, wenn das Objekt zusammen mit anderen in einen *Objektstream* gepackt ist, der die Datei kleiner macht.

Zum Kopieren einen Teil des Inhalts auswählen und **Ctrl+C** drücken, oder mit der rechten Maustaste klicken und **Kopieren** wählen. Ohne Auswahl wird der ganze angezeigte Inhalt kopiert. **Alles auswählen** (**Ctrl+A**) wählt alles aus.

### Zwei Objekte vergleichen {#compare-two-objects}

1. Auf das erste Objekt klicken und dann in der Symbolleiste auf **Anheften**. Das Objekt bekommt einen eigenen Tab neben **Aktuelles Objekt**.
2. Auf **Aktuelles Objekt** klicken und im Baum das andere Objekt wählen.
3. Zwischen den beiden Tabs wechseln.

Ein angehefteter Tab behält, was er gezeigt hat, auch wenn sich das Dokument ändert. **Lösen** schliesst den angehefteten Tab, der gerade zu sehen ist. Höchstens 16 Objekte lassen sich anheften; angeheftete Tabs bleiben nach dem Schliessen des Werkzeugs nicht erhalten.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Objekte werden gelesen…* | Ein grosses Dokument braucht einen Moment, warten |
| *Der Stream kann nicht decodiert werden* | Die Daten sind beschädigt oder verwenden eine unbekannte Komprimierung; die Meldung nennt den Filter. Ein Stream mit mehr als 256 MB Daten wird nicht decodiert |
| *Das Bild kann nicht angezeigt werden* | Das Bild ist beschädigt oder zu gross |
| **Kopieren** fragt nach dem Besitzerpasswort | Das Dokument erlaubt das Kopieren seines Inhalts nicht. Ansehen lässt er sich trotzdem. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
| **Anheften** ist grau | Kein Objekt ist gewählt, oder ein angehefteter Tab wird angezeigt. Zuerst auf **Aktuelles Objekt** klicken |

Auch ein gesperrtes Dokument lässt sich untersuchen. Um alle Objekte in eine Datei zu schreiben, **Struktur als XML** im [Dokumentbericht](/help/tool-review-report) verwenden.

### Assistenten {#assistants}

Ein KI-Assistent kann die Objekte eines Dokuments lesen, siehe [Was Assistenten können](/help/ai-tools).
