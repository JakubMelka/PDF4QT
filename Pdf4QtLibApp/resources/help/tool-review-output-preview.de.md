---
title: Ausgabevorschau
category: tools
order: 86
summary: Farbauszüge, Überdrucken und Farbwarnungen einer Seite.
keywords: ausgabevorschau, farbauszüge, separationen, überdrucken, sonderfarben, pantone, cmyk, druckvorstufe, druckkontrolle, tiefschwarz, farbauftragswarnung, gesamtfarbauftrag, tac, druckplatten, heatmap, formkanal, deckkraftkanal, output preview, separations, color separations, overprint, spot colors, pantone, cmyk, prepress, print check, rich black, coverage warning, total area coverage, tac, plates, heat map, shape channel, opacity channel
related: /tools/review.output-preview, /tools/review.ink-coverage, /tools/review.soft-proof, /help/color-management, /help/tools
---
Die Ausgabevorschau zeigt Druckfarbe für Druckfarbe, wie eine Seite gedruckt wird. Nützlich ist sie, bevor ein Dokument in die Druckerei geht. Zu sehen ist, welche Druckfarben verwendet werden, ob ein schwarzer Text wirklich nur schwarz ist und wo zu viel Farbe liegt. Im Dokument ändert sich nichts, und nichts wird gespeichert.

Für die Farbmenge auf allen Seiten gibt es [Farbauftrag](/help/tool-review-ink-coverage). Wie die Farben auf Papier aussehen, zeigt die [Farbprobe](/help/tool-review-soft-proof).

### Die Wörter der Druckerei {#the-words-of-the-print-shop}

| Wort | Bedeutung |
| --- | --- |
| Prozessfarben | Cyan, Magenta, Gelb und Schwarz (CMYK). Der Farbdruck mischt andere Farben aus diesen vier |
| Sonderfarbe | Eine fertig gemischte Druckfarbe mit eigenem Namen, zum Beispiel die Pantone-Farbe eines Logos. Jede kostet extra |
| Druckplatte, Farbauszug | Der Teil der Seite, den eine Druckfarbe druckt. Eine Seite in vier Farben hat vier Druckplatten |
| Farbton | Wie stark eine Druckfarbe an einer Stelle ist, 0 bis 100 % |
| Überdrucken | Eine Druckfarbe wird über die Farbe darunter gedruckt. Ohne Überdrucken wird die Farbe darunter ausgespart |
| Tiefschwarz | Schwarz, gemischt mit anderen Druckfarben. Auf grossen Flächen wirkt es tiefer, kleiner Text wird aber unscharf, wenn die Druckplatten nicht genau passen |
| Gesamtauftrag | Die Summe aller Druckfarben an einer Stelle, bis 400 % bei vier Farben. Zu viel Farbe trocknet nicht |

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen und zur Seite gehen, die geprüft werden soll. In der Symbolleiste auf **Werkzeuge** klicken und **Ausgabevorschau** wählen. Oder **Ctrl+K** drücken, *ausgabevorschau* eintippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Links die **Druckfarben** ansehen. **Prozessfarben** und **Sonderfarben** listen die Druckfarben des ganzen Dokuments auf; **Seite mm²** sagt, wie viel davon auf dieser Seite liegt, 0.00 heisst nichts. Eine unerwartete Sonderfarbe in der Liste bedeutet eine zusätzliche Druckplatte.
3. Das Häkchen einer Druckfarbe entfernen, um ihre Druckplatte im Bild wegzulassen. Oder das Häkchen der ganzen Gruppe entfernen und eine einzige Farbe anhaken, um nur ihre Druckplatte zu sehen.
4. Den Mauszeiger über die Seite bewegen. **Am Zeiger** zeigt, wie stark jede Druckfarbe an dieser Stelle ist, **Unter dem Mauszeiger** rechts zeigt die Farbe und die Summe der Druckfarben.
5. In der Symbolleiste auf **Farbauszüge** klicken und **Farbauftragswarnung** wählen. Stellen mit zu viel Farbe werden in der Alarmfarbe eingefärbt.
6. Auf das Bild der Seite klicken und **Bild ab** drücken, um die nächste Seite zu prüfen, **Bild auf** für die vorherige.
7. Auf **Schliessen** klicken. Probleme lassen sich hier finden, aber nicht beheben: Das geschieht im Programm, mit dem das Dokument erstellt wurde, oder mit [Inhalt bearbeiten](/help/tool-edit-content).

Die ganze Seite ist immer ins Fenster eingepasst, Zoomen geht hier nicht.

### Die Modi {#the-modes}

Der erste Knopf der Symbolleiste trägt den Namen des aktuellen Modus und öffnet die Liste:

| Modus | Was er zeigt |
| --- | --- |
| **Farbauszüge** | Die Seite, wie die angehakten Druckfarben sie drucken |
| **Farbauftragswarnung** | Die Stellen, an denen die Druckfarben zusammen die **Farbauftragsgrenze** überschreiten, in der Alarmfarbe. Am Anfang liegt die Grenze bei 300 %; die Druckerei nach dem richtigen Wert fragen, er hängt vom Papier ab |
| **Warnung Tiefschwarz** | Die Stellen, an denen Schwarz mindestens die **Grenze für Tiefschwarz** (am Anfang 95 %) erreicht und auch Cyan, Magenta oder Gelb vorhanden ist |
| **Farbauftrag** | Eine Heatmap der Summe der Druckfarben, von Blau (keine Farbe) bis Rot (der höchste Auftrag dieser Seite). **Verteilung** rechts erklärt die Farben |
| **Formkanal** | Weiss, wo irgendein Objekt der Seite liegt, schwarz, wo das Papier unberührt ist |
| **Deckkraftkanal** | Weiss, wo der Inhalt voll deckt, dunkler, wo er durchsichtiger ist, schwarz auf leerem Papier. Hilft, vergessene Transparenz zu finden |

Der rechte Bereich der beiden Warnungen enthält die Grenze, die **Alarmfarbe** (am Anfang Rot) und die Flächen **Innerhalb der Grenze** und **Über der Grenze** in mm².

> [!NOTE] Nur angehakte Druckfarben zählen
> Die Warnungen, die Heatmap und der **Gesamtauftrag** zählen nur die Druckfarben, die unter **Druckfarben** angehakt sind. Alle anhaken, bevor der Gesamtauftrag beurteilt wird.

### Die anderen Knöpfe {#the-other-buttons}

- **Inhalt** – welche Arten von Objekten gezeichnet werden: **Bilder**, **Text**, **Vektorgrafik**, **Verlaufsmuster** (Farbverläufe) und **Kachelmuster** (sich wiederholende Kacheln). Die Häkchen der anderen entfernen, um zum Beispiel nur den Text zu sehen.
- **Farbauszüge simulieren** (am Anfang eingeschaltet) – jede Sonderfarbe ist eine eigene Druckplatte. Ausgeschaltet werden die Sonderfarben in Prozessfarben umgewandelt, wie wenn das Dokument nur in vier Farben gedruckt wird.
- **Papierfarbe** – zeigt die Seite auf farbigem Papier. **Weiss**, **Creme**, **Grau** oder mit **+** rechts eine beliebige Farbe wählen.

Das Überdrucken wird immer simuliert. Die Seite erscheint so, wie sie gedruckt wird: mit den Kommentaren, die gedruckt werden, und den Ebenen, die im Druck sichtbar sind. Farben, die nicht aus Druckfarben bestehen (RGB), werden mit den Profilen der [Farbverwaltung](/help/color-management) umgewandelt.

Die Spalte **Seite mm²** ist die Fläche der Druckfarbe auf dieser Seite, gewichtet nach ihrem Farbton: 10 mm² mit 50 % zählen als 5 mm².

### Typische Kontrollen {#typical-checks}

- **Ist der schwarze Text nur schwarz?** **Farbauszüge** wählen und das Häkchen bei **Schwarz** entfernen. Rein schwarzer Text verschwindet; was noch da ist, ist aus anderen Druckfarben gemischt. Oder auf einen Buchstaben zeigen und **Am Zeiger** ablesen.
- **Gibt es eine Sonderfarbe, die unnötig kostet?** Unter **Sonderfarben** nachsehen. Alle Häkchen ausser dem einer Sonderfarbe entfernen, um zu sehen, wo sie verwendet wird.
- **Ist ein Objekt verschwunden?** Ein weisses Objekt, das auf Überdrucken gestellt ist, ist im Druck unsichtbar. Das Bild mit der normalen Ansicht der Seite vergleichen.
- **Liegt der Farbauftrag innerhalb der Grenze der Druckerei?** **Farbauftragswarnung** wählen, die Grenze eingeben und **Über der Grenze** ansehen.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was erscheint | Was zu tun ist |
| --- | --- |
| *Seite … wird gerendert…* | Die Druckplatten werden berechnet, warten |
| *Seite … wurde mit … Fehlern gerendert* | Ein Teil der Seite ist beschädigt; die Vorschau kann vom Druck abweichen |
| *Seite … kann nicht dargestellt werden* | Die Seite ist zu stark beschädigt, um sie anzuzeigen |
| *Nur … Sonderfarben können angezeigt werden* | Höchstens 26 Sonderfarben können eigene Druckplatten sein. Die anderen sind in der Liste grau und werden in Prozessfarben umgewandelt |
| *Sonderfarben werden nicht simuliert* | **Farbauszüge simulieren** einschalten, um sie als eigene Druckplatten zu sehen |

Auch ein gesperrtes Dokument und ein Dokument mit Einschränkungen lassen sich prüfen.

### Assistenten {#assistants}

Ein KI-Assistent kann die Druckfarben und die Warnungen einer Seite lesen, siehe [Was Assistenten können](/help/ai-tools).
