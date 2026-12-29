---
title: Messen
category: tools
order: 84
summary: Strecken, Umfänge, Flächen und Winkel auf den Seiten messen.
keywords: messen, masse, abmessungen, strecke, abstand, länge, fläche, quadratmeter, umfang, winkel, massstab, lineal, kalibrieren, grundriss, zeichnung, bauplan, plan, karte, ausmass, einheiten, measure, dimensions, distance, length, area, square meters, square feet, perimeter, angle, scale, ruler, calibrate, floor plan, drawing, blueprint, map, takeoff, units
related: /tools/review.measure, /help/edit-annotations, /help/tools
---
«Messen» zeigt die realen Strecken, Umfänge, Flächen und Winkel einer Zeichnung, zum Beispiel die Grösse eines Zimmers auf einem Grundriss. Massstab der Zeichnung einstellen, Punkte anklicken und Werte ablesen. Im Dokument ändert sich nichts, bis die Messungen als Kommentare gespeichert werden.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen und zur Seite mit der Zeichnung gehen. In der Symbolleiste auf **Werkzeuge** klicken und **Messen** wählen. Oder **Ctrl+K** drücken, *messen* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. **Zuerst den Massstab einstellen**, sonst sind alle Werte falsch. In der Symbolleiste auf den Knopf mit dem aktuellen Massstab klicken (am Anfang **Originalgrösse (1:1)**) und den Massstab wählen, der auf der Zeichnung steht, zum Beispiel **Metrisch 1:50**. Der Massstab ist nicht bekannt? Siehe [Massstab herausfinden](#find-out-the-scale).
3. Wählen, was gemessen wird: in der Symbolleiste auf **Länge** klicken und eine Art aus der Tabelle unten wählen.
4. Die Punkte auf der Seite anklicken. Der Mauszeiger springt auf die Ecken, Enden und Mitten der Linien der Zeichnung, und der Wert ist schon beim Zeichnen sichtbar. Nach dem letzten Punkt erscheint die Messung links in der Liste, und die nächste kann sofort beginnen.
5. Rechts unter **Einheiten** die Einheiten wählen: zum Beispiel **mm** statt **m**.
6. Das Ergebnis behalten: **Als Kommentare speichern** fügt die Messungen ins Dokument ein, **CSV exportieren** schreibt sie in eine Datei für eine Tabellenkalkulation. Danach auf **Schliessen** klicken.

> [!TIP] Massstab prüfen
> Zuerst etwas messen, dessen Grösse bekannt ist – ein Mass, das in der Zeichnung steht, oder eine Tür. Erst dann den anderen Werten vertrauen. Eine Zeichnung, die kleiner als das Original gedruckt oder gescannt wurde, stimmt nicht mehr mit dem aufgedruckten Massstab überein.

### Was sich messen lässt {#what-you-can-measure}

| Art | So wird gezeichnet |
| --- | --- |
| **Horizontal** | Zwei Punkte; nur der Abstand von links nach rechts zählt |
| **Vertikal** | Zwei Punkte; nur der Abstand von oben nach unten zählt |
| **Länge** | Zwei Punkte; der direkte Abstand |
| **Umfang** | Die Ecken einer Form nacheinander anklicken, dann nochmals den ersten Punkt anklicken oder **Enter** drücken |
| **Umfang Rechteck** | Zwei gegenüberliegende Ecken |
| **Fläche** | Die Ecken einer Form, wie beim Umfang |
| **Fläche Rechteck** | Zwei gegenüberliegende Ecken |
| **Winkel** | Drei Punkte: ein Punkt auf dem ersten Schenkel, der Scheitelpunkt, ein Punkt auf dem zweiten Schenkel |

- Eine Form braucht mindestens 3 Ecken. Dann zeigt ein Ring am ersten Punkt, dass ein Klick dort die Form schliesst. **Enter** schliesst sie, egal wo der Mauszeiger steht: Die letzte Ecke wird mit der ersten verbunden.
- Ein **Rechtsklick** verwirft die Punkte der Messung, die gerade gezeichnet wird. So kann sie neu begonnen werden.
- Der Knopf **Grosses Fadenkreuz (C)** oder die Taste **C** zeigt ein Kreuz über die ganze Ansicht. Das hilft, weit auseinanderliegende Punkte auszurichten.
- Mit dem Mausrad scrollen und mit **Ctrl** und dem Mausrad zoomen, auch zwischen zwei Punkten. Für einen genaueren Klick hineinzoomen.
- Alle Punkte einer Messung liegen auf einer Seite; verschiedene Messungen können auf verschiedenen Seiten liegen.
- Auf einer gescannten Zeichnung gibt es keine Linien, auf die der Mauszeiger springen kann, denn die Seite ist ein einziges Bild. Hineinzoomen und sorgfältig klicken.

### Massstab herausfinden {#find-out-the-scale}

Der Massstab sagt, wie viel eine Einheit auf dem Papier in Wirklichkeit ist: 1:50 bedeutet, dass 1 mm auf dem Papier in Wirklichkeit 50 mm sind. Der Knopf mit dem Massstab in der Symbolleiste öffnet das Menü:

- **Eine Vorgabe** – 1:1, metrische Massstäbe von 1:20 bis 1:10000 sowie Architektur- und Ingenieurmassstäbe in Zoll und Fuss.
- **Massstab kalibrieren…** – wenn der Massstab nicht bekannt ist, aber eine reale Strecke. Die zwei Enden dieser Strecke in der Zeichnung anklicken, die **Reale Strecke** mit der Einheit eingeben und auf **Massstab verwenden** klicken.
- **Eigener Massstab…** – die **Strecke auf dem Papier** und die dazugehörige **Reale Strecke** eingeben, zum Beispiel 1 mm und 75 mm.
- **Vorgaben verwalten…** – Vorgaben hinzufügen, bearbeiten und entfernen. **Standardwerte wiederherstellen** bringt die ursprüngliche Liste zurück. Die Änderungen gelten nach **Vorgaben speichern**.

Wird bei **Massstab kalibrieren…** oder **Eigener Massstab…** ein **Name** eingegeben, kommt der Massstab auch zu den Vorgaben.

Mit diesem Massstab beginnt ein Dokument:

1. Mit dem Massstab, der beim letzten Mal verwendet wurde, wenn **Massstab pro Dokument merken** angehakt ist (am Anfang ist es das). PDF4QT merkt ihn sich für die letzten 200 Dokumente, auch wenn die Datei umbenannt oder verschoben wird; er wird nicht ins Dokument geschrieben. Eine Kopie der Datei beginnt ohne ihn.
2. Mit dem Massstab, der im Dokument selbst gespeichert ist, wenn der Autor einen festgelegt hat. Auf dem Knopf steht dann **Aus dem Dokument** oder **Mehrere (aus dem Dokument)**. Eine Messung in einem Teil der Seite mit eigenem Massstab (einem *Ansichtsfenster*, englisch viewport) verwendet immer den Massstab dieses Teils.
3. Mit dem **Standard-Massstab**, am Anfang Originalgrösse (1:1). **Ändern…** daneben legt einen anderen fest, zum Beispiel wenn alle Pläne im Massstab 1:100 sind.

Die vorläufigen Messungen verwenden immer den gerade eingestellten Massstab: Wird er geändert, werden ihre Werte neu berechnet.

### Die Liste der Messungen {#the-list-of-measurements}

- Auf eine Zeile klicken, um zur Seite der Messung zu gehen und sie zu markieren.
- Wenn gerade nicht gezeichnet wird (zuerst **Esc** drücken), eine Messung auf der Seite anklicken, um ihre Zeile auszuwählen.
- **×** in einer Zeile (oder **Delete**) entfernt eine Messung. Der Papierkorb in der Symbolleiste, **Vorläufige Messungen löschen**, entfernt alle vorläufigen; bei mehr als einer wird zuerst nachgefragt. Eine entfernte vorläufige Messung lässt sich nicht zurückholen.
- Das Auge, **Messungen anzeigen**, blendet die vorläufigen Messungen auf der Seite aus; in der Liste bleiben sie.
- Zeilen mit der Bezeichnung **Kommentar** sind Messungen, die im Dokument gespeichert sind, auch solche aus anderen Programmen. **×** oder **Delete** entfernt sie aus dem Dokument, **Rückgängig** holt sie zurück. In einem gesperrten oder zertifizierten Dokument oder bei einem gesperrten Kommentar geht das nicht, und die Zeile nennt den Grund; hat der Autor es nicht erlaubt, fragt PDF4QT nach dem Besitzerpasswort.

### Einheiten und Beschriftungen {#units-and-labels}

| Einstellung | Werte |
| --- | --- |
| **Längen** | Am Anfang m; auch pt, in, mm, cm, ft, yd, km, mi |
| **Flächen** | Am Anfang sq. m (m²); auch sq. pt, sq. in, sq. mm, sq. cm, sq. ft, sq. yd, ha, acre, sq. km, sq. mi |
| **Winkel** | Am Anfang ° (Grad); auch rad und gon |
| **Schriftart**, **Grösse**, **Fett**, **Kursiv** | Die Beschriftungen, am Anfang 10 pt (4 bis 144 pt). Beim Messen sind sie bei jedem Zoom gleich gross. In den gespeicherten Kommentaren ist es die Grösse auf dem Papier, für eine kleine Seite also eine kleinere wählen; sie verwenden die Standardschrift für Kommentare |
| **Textfarbe**, **Hintergrundfarbe** und ihre **Deckkraft** | Die Farben der Linien, der Beschriftungen und der gefüllten Flächen, auf der Seite und in den gespeicherten Kommentaren. Am Anfang Schwarz; der Hintergrund hat eine Deckkraft von 10 % |

Das Werkzeug merkt sich die Art der Messung, die Einheiten und die Beschriftungen für das nächste Mal. Der Massstab gehört zum Dokument.

### Messungen im Dokument behalten {#keep-the-measurements-in-the-document}

Neue Messungen sind **vorläufig**: Sie werden über die Seite gezeichnet und gehen verloren, wenn das Werkzeug geschlossen wird. Es gibt zwei Wege, sie zu speichern:

- **Als Kommentare speichern** fügt alle vorläufigen Messungen ins Dokument ein. Auch andere PDF-Programme zeigen sie an.
- In der Symbolleiste auf **Vorläufig** klicken und **Kommentare im Dokument** wählen: Ab jetzt kommt jede neue Messung sofort ins Dokument.

So oder so ändert sich die Datei erst mit **Speichern** (Ctrl+S). **Rückgängig** nimmt die Kommentare zurück: alle von einmal **Als Kommentare speichern** zusammen, oder einen nach dem anderen, wenn sie einzeln eingefügt wurden.

### In eine Tabellenkalkulation exportieren {#export-to-a-spreadsheet}

**CSV exportieren** schreibt die vorläufigen und die im Dokument gespeicherten Messungen in eine Datei, nach Seiten geordnet. Die Datei hat die Spalten Page; Type; Value; Unit; Text; Scale (Seite, Typ, Wert, Einheit, Text, Massstab), getrennt durch Strichpunkte, in UTF-8 und mit einem Punkt als Dezimalzeichen.

### Werkzeug verlassen {#leave-the-tool}

**Esc** geht Schritt für Schritt zurück: Es verwirft die gesetzten Punkte, beendet die Kalibrierung, beendet das Zeichnen (um wieder zu zeichnen, eine Art in der Symbolleiste wählen), hebt die Auswahl der Zeile auf und schliesst das Werkzeug.

Gibt es vorläufige Messungen oder eine angefangene, fragt **Schliessen** zuerst nach – auch wenn der Tab oder das Fenster geschlossen oder ein anderes Werkzeug geöffnet wird:

| Antwort | Was geschieht |
| --- | --- |
| **Weiter messen** | Nichts geht verloren, es geht im Werkzeug weiter |
| **Speichern und schliessen** | Speichert die Messungen als Kommentare und schliesst das Werkzeug. Danach das Dokument speichern, damit sie in der Datei sind |
| **Messungen verwerfen** | Wirft die vorläufigen Messungen weg |

Wird der Tab oder das Fenster mit **Speichern und schliessen** geschlossen, fragt PDF4QT danach nach den ungespeicherten Änderungen des Dokuments. **Abbrechen** lässt das Dokument dort offen, die Messungen bleiben als Kommentare darin.

### Signierte, zertifizierte und eingeschränkte Dokumente {#signed-certified-and-restricted-documents}

- Messen und exportieren geht immer; nur das Speichern der Messungen im Dokument kann verweigert werden.
- In einem gesperrten Dokument, in einem zertifizierten Dokument, das keine neuen Kommentare zulässt, und in einem Dokument, das sie nicht erlaubt, bleiben die Messungen vorläufig. **Als Kommentare speichern** ist grau, und der rechte Bereich nennt den Grund.
- **Besitzerpasswort eingeben…** erlaubt Kommentare in einem eingeschränkten Dokument, wenn das Passwort bekannt ist. Die Erlaubnis gilt, bis der Tab geschlossen wird.
- In einem PDF/A-Dokument (einem Dokument für die Langzeitarchivierung) werden die Kommentare ohne Transparenz geschrieben, wie es die Norm verlangt: eine blasse Farbe statt einer durchsichtigen, eine Fläche nur als Umriss. Das Dokument bleibt PDF/A.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| Die Werte sind viel zu klein, zum Beispiel 0.05 m | Der Massstab ist 1:1, oder die Einheit ist zu gross. Den Massstab der Zeichnung einstellen und unter **Einheiten** mm oder cm wählen |
| Ein Klick auf die Seite zeichnet nichts | Das Zeichnen wurde mit Esc beendet. Die Art in der Symbolleiste nochmals wählen |
| **Enter** schliesst die Form nicht | Sie hat weniger als 3 Ecken. Die fehlenden anklicken (eine Form kann höchstens 200 haben) |
| *Der Massstab kann nicht berechnet werden* | Beide Punkte der Kalibrierung sind gleich. Auf **Nochmals wählen** klicken und zwei verschiedene Punkte wählen |
| *Der Massstab kann für dieses Dokument nicht gemerkt werden* | Das Dokument hat noch keine Datei oder keine Kennung. Der Massstab gilt, bis das Dokument geschlossen wird |
| *… Messungen konnten nicht gespeichert werden* | Die anderen sind im Dokument. Diese bleiben vorläufig; exportieren lassen sie sich trotzdem. Sollte das Werkzeug gerade geschlossen werden, schliesst **Verwerfen und schliessen** es ohne sie |
| **Als Kommentare speichern** ist grau | Es gibt keine vorläufige Messung, oder das Dokument erlaubt keine Kommentare |

### Tastatur und Maus {#keyboard-and-mouse}

| Taste | Was sie bewirkt |
| --- | --- |
| Klick | Setzt einen Punkt |
| Rechtsklick | Beginnt die Messung von vorn |
| Enter | Schliesst eine Form mit mindestens 3 Ecken |
| C | Blendet das grosse Fadenkreuz ein oder aus |
| Delete | Entfernt die ausgewählte Messung, in der Liste und auf der Seite |
| Esc | Einen Schritt zurück, siehe [Werkzeug verlassen](#leave-the-tool) |

### Assistenten {#assistants}

Ein KI-Assistent kann die Messungen eines Dokuments auflisten, sie als CSV exportieren und nach einer Bestätigung neue hinzufügen, siehe [Was Assistenten können](/help/ai-tools).
