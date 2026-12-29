---
title: Scannen zu PDF
category: tools
order: 61
summary: Papierseiten vom Scanner in ein neues Dokument oder ans Ende des offenen Dokuments scannen.
keywords: scannen, einscannen, seiten scannen, scanner, scannen zu pdf, papier, digitalisieren, einlesen, einzug, dokumenteneinzug, flachbett, glas, beidseitig, duplex, zweiseitig, leere seiten, auflösung, dpi, papiergrösse, papierformat, vorschau, weiter scannen, papierstau, kein scanner gefunden, scanner nicht gefunden, scanner beschäftigt, scan, scan pages, scan to pdf, paper, digitize, acquire, document feeder, feeder, adf, flatbed, glass, both sides, two-sided, blank pages, resolution, paper size, preview, scan more, paper jam, no scanner found, scanner not found, scanner busy, sane, twain, wia
related: /tools/convert.scan, /help/tool-convert-ocr, /help/tool-pages-prepare-scans, /help/tool-convert-images-to-pdf, /help/tools
---
«Scannen zu PDF» macht aus den Papierseiten im Scanner ein Dokument oder fügt sie am Ende des offenen Dokuments an. Alles geschieht auf der Seite des Werkzeugs: Es öffnet sich kein Fenster des Systems und kein Programm des Herstellers. Liegen die Seiten schon als Bilder auf der Festplatte, hilft [Bilder zu PDF](/help/tool-convert-images-to-pdf).

### Schritt für Schritt {#step-by-step}

1. Scanner einschalten. Eine Seite mit der bedruckten Seite nach unten auf das Glas legen. Oder einen Stapel Blätter in den Einzug legen, so wie es am Scanner angezeigt ist.
2. In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen, auf **Scannen zu PDF** und dann auf **Scannen zu PDF öffnen** klicken. Oder **Ctrl+K** drücken und *scannen zu pdf* tippen. Es muss kein Dokument offen sein. Um die Seiten an ein offenes Dokument anzufügen, stattdessen in dessen Symbolleiste auf **Werkzeuge** klicken und dort **Scannen zu PDF** wählen.
3. Das Werkzeug sucht nach Scannern. Das kann bis zu einer Minute dauern.
4. Die Symbolleiste prüfen: Scanner, Quelle (**Flachbett** ist das Glas), Modus, Auflösung und Papier. Am Anfang sind Farbe, 300 dpi und das übliche Papier der Region eingestellt.
5. Auf **Scannen** klicken oder **F5** drücken. Die Seiten erscheinen links, sobald sie vom Scanner kommen.
6. Für weitere Seiten das Papier wechseln und auf **Weiter scannen** klicken. Sie kommen nach der letzten Seite.
7. Links auf die Seiten klicken und sie in der Mitte anschauen. Was nicht stimmt, drehen, verschieben, ersetzen oder entfernen, siehe [Seiten anordnen](#arrange-the-pages).
8. Auf **PDF erstellen** klicken (oder **Ctrl+Enter** drücken) und wählen, was mit dem neuen Dokument geschehen soll, siehe [Das Ergebnis](#the-result).

Die gescannten Seiten sind Bilder. Um ihren Text zu suchen und zu kopieren, im letzten Dialog unter **Danach weiter mit** den Punkt **Text erkennen (OCR)** wählen. Oder später [Text erkennen](/help/tool-convert-ocr) ausführen.

### Die Einstellungen {#the-settings}

Die Menüs bieten nur an, was der Scanner kann. Darum fehlen vielleicht einige dieser Möglichkeiten.

| Einstellung | Was sie bewirkt |
| --- | --- |
| Scanner | Der Scanner, der verwendet wird. **Geräte neu laden** am Ende des Menüs sucht noch einmal nach Scannern, zum Beispiel nach dem Einschalten |
| Quelle | **Flachbett** scannt eine Seite vom Glas. **Einzug** nimmt einen Stapel Blätter und scannt sie einseitig. **Einzug, beidseitig** macht aus jedem Blatt zwei Seiten. **Automatisch** nimmt den Einzug, wenn Papier darin liegt |
| Modus | **Farbe** für Fotos und farbige Dokumente. **Graustufen** für kleinere Seiten mit Abstufungen. **Schwarzweiss** hat keine Abstufungen: Das gibt die kleinsten Seiten, ideal für reinen Text, nicht für Fotos |
| Auflösung | Wie fein das Bild ist, siehe [Auflösung wählen](#choose-the-resolution) |
| Papier | **A4**, **A5**, **Letter**, **Legal** oder alles, was der Scanner sieht: **Ganzes Glas**, beim Einzug **Maximale Grösse**. **Automatisch** überlässt die Grösse dem Scanner; nur einige Scanner bieten das an |
| **Blätter** (rechter Bereich) | Wie viele Blätter aus dem Einzug gescannt werden. **Alle** scannt weiter, bis der Einzug leer ist |
| **Qualität** (rechter Bereich) | Wie farbige und graue Seiten gespeichert werden. **Standard** ist gut für Dokumente, **Hohe Qualität** für Fotos und feine Einzelheiten. **Verlustfrei** behält jedes Pixel genau, die Datei wird aber sehr gross. Schwarzweisse Seiten werden immer ohne Verlust gespeichert |

Eine Änderung gilt für den nächsten Scan. Die schon vorhandenen Seiten bleiben, wie sie gescannt wurden.

### Auflösung wählen {#choose-the-resolution}

| Papier | Auflösung |
| --- | --- |
| Briefe, Rechnungen und anderer Text, auch für [Text erkennen](/help/tool-convert-ocr) | 300 dpi |
| Kleingedrucktes und Zeichnungen | 400 oder 600 dpi |
| Fotos | 300 dpi zum Drucken in gleicher Grösse, 600 dpi zum Vergrössern. Dazu **Hohe Qualität** wählen |
| Seiten, die nur am Bildschirm gelesen werden | 150 oder 200 dpi |
| Archivieren mit feinsten Einzelheiten | 1200 dpi |

Doppelte Auflösung heisst vierfache Datenmenge. Bei 1200 dpi sendet der Scanner 16-mal mehr als bei 300 dpi, etwa 400 MB für eine farbige A4-Seite: Das Scannen dauert viel länger und das PDF wird viel grösser. Der Bereich warnt davor mit *Sehr grosse Seiten*.

Bietet der Scanner viele Auflösungen, stehen im Menü die üblichen. Mit **Benutzerdefiniert** lässt sich rechts bei **Auflösung** eine andere eintippen. Eine Zahl, die der Scanner nicht anbietet, wird zur nächstliegenden, die er kann.

Ein grosses Papier mit sehr hoher Auflösung, zum Beispiel **Legal** mit 1200 dpi, ist mehr, als eine Seite fassen kann. **Scannen** ist dann grau, und der rechte Bereich sagt, welche Auflösung noch passt.

### Nur einen Teil des Glases scannen {#scan-only-a-part-of-the-glass}

1. Das Papier auf das Glas legen und als Quelle **Flachbett** wählen. Ein Einzug hat keine Vorschau, weil er dafür das Blatt einziehen müsste.
2. Auf **Vorschau** klicken. Der Scanner macht ein schnelles Bild vom ganzen Glas; es ist keine Seite des PDF.
3. Den blauen Rahmen oder seine Griffe um den gewünschten Teil ziehen. **Papier** wechselt zu **Eigener Bereich**, und der rechte Bereich zeigt die Grösse.
4. Auf **Scannen** klicken. Nur der Teil im Rahmen wird gescannt.

Eine unter **Papier** gewählte Grösse setzt den Rahmen neu. **Vorschau** oder **Esc** blendet die Vorschau aus, der Rahmen gilt weiter.

### Weiter scannen und Stopp {#scan-more-and-stop}

Ein Dokument kann Seiten aus verschiedenen Scans enthalten. Zum Beispiel einen Stapel aus dem Einzug scannen, dann **Flachbett** wählen und das Deckblatt vom Glas scannen. Oder für eine einzelne Seite den Modus auf **Farbe** stellen: Jede Seite behält ihre eigene Grösse, ihren Modus und ihre Auflösung. Ein Stapel, der nicht in den Einzug passt, wird mit **Weiter scannen** in Teilen gescannt.

Während der Scanner arbeitet, heisst der Knopf ganz rechts in der Symbolleiste **Stopp** und zeigt die Zahl der fertigen Seiten. **Stopp** oder **Esc** beendet den Scan. Die fertigen Seiten bleiben, die angefangene Seite nicht. Der Scanner zieht das Blatt vielleicht noch fertig ein, darum kann der nächste Scan ein paar Sekunden später beginnen. Manche Scanner ziehen ein Blatt mehr ein, als bei **Blätter** eingestellt ist: Das zuletzt ausgegebene Blatt anschauen, und wenn es bei den Seiten fehlt, vor **Weiter scannen** wieder einlegen.

### Seiten anordnen {#arrange-the-pages}

Links auf eine Seite klicken, um sie in der Mitte zu sehen; **Ctrl** oder **Shift** wählt mehrere aus. **Ausgewählte Seite** im rechten Bereich zeigt die Grösse und wie die Seite gescannt wurde. Ein Rechtsklick auf eine Seite bietet diese Befehle; die Knöpfe über der Seite drehen, ersetzen und entfernen sie:

| Befehl | Was er bewirkt |
| --- | --- |
| **Nach links drehen**, **Nach rechts drehen** | Dreht die ausgewählten Seiten um 90° |
| **Durch neuen Scan ersetzen** | Scannt ein Blatt mit den aktuellen Einstellungen und setzt es an die Stelle der angezeigten Seite. Zuerst das Papier einlegen |
| **Entfernen** | Nimmt die ausgewählten Seiten heraus |
| **Nach vorne verschieben**, **Nach hinten verschieben** | Verschiebt die ausgewählten Seiten um einen Platz. Ziehen mit der Maus geht auch |

**Rückgängig** und **Wiederholen** in der Symbolleiste gehen durch diese Änderungen und durch die Scans. Um die Seiten gerade zu richten oder dunkle Ränder abzuschneiden, beim fertigen Dokument [Gescannte Seiten vorbereiten](/help/tool-pages-prepare-scans) verwenden.

### Leere Seiten entfernen {#remove-blank-pages}

Beim beidseitigen Scannen eines Stapels sind manche Rückseiten leer. Das Werkzeug kennzeichnet solche Seiten mit **Leer** und bietet über der Liste **Leere Seiten entfernen** mit ihrer Anzahl an. Von selbst entfernt es nie eine Seite.

- Staub, durchscheinender Text der anderen Seite und Schatten an den Rändern zählen nicht als Inhalt. Eine gedruckte Zeile oder eine Seitenzahl auf der Seite zählt.
- Im Zweifel wird die Seite nicht gekennzeichnet: Eine Seite mit Ordnerlöchern, mit einem Streifen von einem schmutzigen Glas oder aus dunklem Papier bleibt.
- Eine Seite mit nichts als sehr blasser Bleistiftschrift oder mit einem Zeichen direkt am Papierrand kann irrtümlich gekennzeichnet werden. **Farbe** findet blasse Spuren, etwa einen Stempel oder Leuchtstift, besser als **Graustufen**.

> [!WARNING] Vor dem Entfernen anschauen
> Jede mit **Leer** gekennzeichnete Seite anklicken, bevor **Leere Seiten entfernen** geklickt wird. **Rückgängig** holt die Seiten nur zurück, solange das Werkzeug offen ist.

### Das Ergebnis {#the-result}

**Ziel** rechts erscheint, wenn das Werkzeug aus einem offenen Dokument gestartet wurde:

- **Neues Dokument**: Die Seiten werden ein neues PDF.
- **Zu … hinzufügen** mit dem Namen des Dokuments: Die Seiten kommen nach dessen letzter Seite, und auf dem blauen Knopf steht zum Beispiel **3 Seiten hinzufügen**. Diese Wahl ist grau, wenn das Dokument gesperrt ist oder wenn der Autor das Hinzufügen von Seiten nicht erlaubt; die Zeile darunter nennt den Grund.

Der Dialog am Schluss zeigt die Anzahl der Seiten und bei einem neuen Dokument die Grösse. Ein neues Dokument lässt sich öffnen (**In diesem Tab öffnen** oder **In neuem Tab öffnen**) und später mit **Ctrl+S** speichern. Oder es wird mit **Als Datei speichern** sofort geschrieben. Bei hinzugefügten Seiten gibt es die gleichen Möglichkeiten wie bei einem geänderten Dokument, zum Beispiel **In diesem Tab behalten**. Alle sind unter [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result) erklärt. **Danach weiter mit** bietet **Text erkennen (OCR)**, **Gescannte Seiten vorbereiten** und **Verkleinern** an. **Ergebnis verwerfen** führt zu den Seiten zurück.

### Beim Schliessen des Werkzeugs {#when-you-close-the-tool}

Bis das Ergebnis übernommen ist, gibt es die gescannten Seiten nur im offenen Werkzeug; ein Punkt auf dem Tab erinnert daran. Beim Schliessen des Werkzeugs, seines Tabs oder von PDF4QT fragt das Werkzeug zuerst nach, auch während es scannt oder das PDF erstellt:

- **Weiter scannen** führt zu den Seiten zurück.
- **Als PDF speichern…** fragt nach einer Datei, speichert die Seiten darin und schliesst das Werkzeug. Wird die Wahl der Datei abgebrochen oder lässt sich die Datei nicht schreiben, bleibt das Werkzeug mit den Seiten offen.
- **Seiten verwerfen** wirft die Seiten weg.

Beim Abmelden oder Herunterfahren des Computers hält PDF4QT den Vorgang an und stellt die gleiche Frage. Die Frage beantworten und dann noch einmal abmelden.

Ändert ein anderes Programm die Datei des offenen Dokuments, lädt PDF4QT die geänderte Datei nach dem Schliessen des Werkzeugs.

### Tastatur und Maus {#keyboard-and-mouse}

| Taste oder Maus | Was sie bewirkt |
| --- | --- |
| F5 | **Scannen** und **Weiter scannen** |
| Pfeiltasten, Home, End, Bild auf, Bild ab | Zu einer anderen Seite in der Liste gehen; Pfeiltasten, Home und End mit Shift wählen mehrere Seiten aus |
| Ctrl mit einer Pfeiltaste, Ctrl+Leertaste | Verschiebt nur den Fokus; wählt die Seite mit dem Fokus aus oder ab |
| Ctrl+A | Wählt alle Seiten aus |
| F4, Shift+F4 in der Liste | Dreht die ausgewählten Seiten nach rechts, nach links |
| Alt mit einer Pfeiltaste | Verschiebt die ausgewählten Seiten um einen Platz nach vorne oder hinten |
| Delete, Backspace | Entfernt die ausgewählten Seiten |
| Pfeiltasten auf dem Rahmen der Vorschau, mit Ctrl in grösseren Schritten | Verschieben den Rahmen; mit Shift ändern sie seine Grösse (zuerst auf den Rahmen klicken) |
| Esc | Schliesst eine Meldung oder die Vorschau; stoppt den Scan; schliesst dann das Werkzeug |

### Wenn etwas nicht klappt {#when-something-does-not-work}

Nach einem Fehler bleiben die bisher gescannten Seiten im Werkzeug. **Erneut versuchen** scannt weiter; die neuen Seiten kommen danach. Ist bei **Blätter** eine Anzahl gewählt, wird nur noch der Rest gescannt. Die Seite, die beim Fehler gerade gescannt wurde, ist nicht dabei. Darum auch dieses Blatt wieder einlegen.

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| *Kein Scanner gefunden* | Scanner einschalten, mit dem Kabel oder mit dem gleichen Netzwerk wie diesen Computer verbinden, den Treiber des Herstellers installieren und auf **Geräte neu laden** klicken. Ein alter Scanner funktioniert vielleicht nur mit seinem eigenen Programm, siehe unten |
| *Der Scanner ist nicht verbunden* | Scanner einschalten, Kabel oder Netzwerk prüfen und die Geräte neu laden |
| *Der Scanner ist beschäftigt* | Ein anderes Programm verwendet den Scanner, zum Beispiel das des Herstellers: Dieses schliessen oder warten, bis es fertig ist, dann auf **Erneut versuchen** klicken. Scannt ein anderer Tab von PDF4QT, warten, bis dieser Scan zu Ende ist |
| *Der Scanner wärmt auf* | Warten, bis die Lampe bereit ist, dann auf **Erneut versuchen** klicken |
| *Der Einzug ist leer* | Papier in den Einzug legen, ganz hineinschieben und auf **Erneut versuchen** klicken, oder **Flachbett** wählen |
| *Papierstau*, *Die Abdeckung des Scanners ist offen* | Papier entfernen, Abdeckung schliessen und auf **Erneut versuchen** klicken |
| *Der Scanner hat mehrere Blätter auf einmal eingezogen* | Blätter auffächern, die letzten wieder in den Einzug legen und auf **Erneut versuchen** klicken. Die letzten Seiten mit dem Papier vergleichen |
| *Der Scanner antwortet nicht* | Er hat sich seit einer halben Minute nicht gemeldet, bei einer Vorschau seit 15 Sekunden. Manche Scanner sind langsam, darum läuft der Scan weiter; beim Scanner nachschauen oder auf **Stopp** klicken und neu scannen. Hilft das nicht, den Scanner aus- und wieder einschalten |
| *Keine Berechtigung für diesen Scanner* | Die Person fragen, die den Scanner verwaltet, oder einen anderen wählen |
| *Der Scannerdienst von Windows läuft nicht* | Den in der Meldung genannten Dienst in den Diensten von Windows starten, dann die Geräte neu laden |
| *Dieser Scanner kann nicht verwendet werden* | Er funktioniert nur mit dem Programm des Herstellers. Mit diesem Programm scannen, die Seiten als Bilder speichern und [Bilder zu PDF](/help/tool-convert-images-to-pdf) verwenden |
| *Zum Scannen ist die SANE-Bibliothek nötig* (Linux) | Das Paket `libsane1` (Debian, Ubuntu, Linux Mint), `sane-backends` (Fedora, openSUSE) oder `sane` (Arch Linux) installieren, dann auf **Erneut versuchen** klicken |
| Der Scanner funktioniert in anderen Programmen, aber PDF4QT aus Flatpak findet ihn nicht (Linux) | PDF4QT aus Flatpak verwendet nur die Treiber in seinem Paket, nie die im System installierten. Die meisten Scanner funktionieren damit, auch im Netzwerk. Braucht der Scanner einen Treiber des Herstellers, das AppImage von PDF4QT verwenden |
| *Scannen ist auf diesem System nicht verfügbar* | Diese Version kann hier keinen Scanner verwenden. Mit einem anderen Programm scannen und [Bilder zu PDF](/help/tool-convert-images-to-pdf) verwenden |
| *Die gescannte Seite konnte nicht gelesen werden* | Noch einmal versuchen oder eine andere Auflösung oder einen anderen Modus wählen |
| *Die gescannte Seite ist zu gross* | Eine tiefere Auflösung oder ein kleineres Papier wählen, dann neu scannen |
| *Die gescannte Seite konnte nicht gespeichert werden* | Auf der Festplatte Platz schaffen und noch einmal versuchen |
| *Der Scan ist fehlgeschlagen* | Scanner aus- und wieder einschalten, dann auf **Erneut versuchen** klicken |
| **Vorschau** ist grau | Als Quelle ist ein Einzug gewählt. **Flachbett** wählen |
| **Scannen** ist grau | Der Scanner wird in einem anderen Tab verwendet, oder die Seite würde zu gross: die im rechten Bereich genannte Auflösung oder ein kleineres Papier wählen |
| **PDF erstellen** ist grau | Es ist noch nichts gescannt, oder der Scanner arbeitet noch |
| Die Seite ist abgeschnitten oder hat einen breiten leeren Rand | Bei **Papier** die richtige Grösse wählen und die Seite mit **Durch neuen Scan ersetzen** neu scannen |

### Assistenten {#assistants}

Das Werkzeug steht KI-Assistenten nicht zur Verfügung: Scannen kann nur der Mensch am Computer.
