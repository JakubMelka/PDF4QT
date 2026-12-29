---
title: Vergleichen
category: tools
order: 83
summary: Die Unterschiede zwischen zwei PDF-Dokumenten finden.
keywords: vergleichen, pdfs vergleichen, zwei dateien vergleichen, unterschiede, änderungen, versionen, überarbeitung, nebeneinander, überlagerung, was hat sich geändert, alte und neue version, vertragsänderungen, vergleichsbericht, änderungen finden, compare, compare pdfs, compare two files, diff, differences, changes, versions, revision, side by side, overlay, what changed, old and new version, contract changes, comparison report, find changes
related: /tools/review.compare, /tools/review.report, /help/tools
---
«Vergleichen» findet die Unterschiede zwischen zwei Versionen eines Dokuments: geänderten Text, Vektorgrafik (Linien und Formen), Bilder und Verläufe (Farbverläufe) sowie hinzugefügte, entfernte oder verschobene Seiten. Die Unterschiede sind auf den Seiten sichtbar, lassen sich einzeln durchgehen und als Bericht speichern. Die verglichenen Dokumente werden nie verändert.

### Schritt für Schritt {#step-by-step}

1. In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen und auf **Vergleichen** klicken. Oder **Ctrl+K** drücken und *vergleichen* tippen. Unter **Dokumente auswählen** zwei offene Dokumente anklicken oder mit **Dateien hinzufügen…** Dateien ergänzen, dann auf **Vergleichen mit 2 Dokumenten öffnen** klicken. Das erste Dokument ist das **Original** (die ältere Version), das zweite die **Überarbeitung** (die neuere Version). «Vergleichen» öffnet sich in einem eigenen Tab.
2. Fehlt noch ein Dokument, dieses im Tab wählen: ein PDF auf die Karte **Original** oder **Überarbeitung** ziehen, auf **Datei auswählen…** klicken oder unter **OFFENE TABS** einen Tab anklicken. Mit welchem der beiden begonnen wird, spielt keine Rolle.
3. Rechts **Dokumente** ansehen. Sind die zwei Dokumente vertauscht? Auf **Tauschen** klicken. Sollen nur einige Seiten verglichen werden? Diese unter **Seiten** eintippen, zum Beispiel `1-10, 15`.
4. Auf **Vergleichen** klicken (F5). **Stopp** beendet einen langen Vergleich ohne Ergebnis.
5. Die Unterschiede stehen links in der Liste, nach Seiten gruppiert, zum Beispiel *Text «Q3» durch «Q4» ersetzt*. Einen anklicken, um ihn auf der Seite zu sehen, oder **F6** für den nächsten und **Shift+F6** für den vorherigen drücken.
6. Um das Ergebnis zu behalten, auf **Exportieren** klicken und **Bericht als PDF…** wählen. Dateinamen eingeben, mit **Durchsuchen…** den Ordner wählen und auf **Bericht speichern** klicken. Der Bericht öffnet sich in einem neuen Tab.

> [!TIP] Aus einem offenen Dokument
> In der Symbolleiste eines Dokuments auf **Werkzeuge** klicken und **Vergleichen** wählen: Das Dokument ist schon in der Liste, es fehlt nur noch das andere.

### Was zu sehen ist {#what-you-see}

- **Links:** die Liste der Unterschiede. Zeichen und Farbe sagen, was geschehen ist: − entfernt, + hinzugefügt, ≠ ersetzt, ↔ eine verschobene Seite.
- **Mitte:** die Seiten, links das Original und rechts die Überarbeitung. Die Unterschiede sind mit einem farbigen Rechteck bedeckt, der ausgewählte hat einen blauen Rahmen. Pfeile am Rand der Ansicht zeigen auf die Höhe jedes Unterschieds. Eine hinzugefügte Seite trägt die Blase +, eine entfernte Seite − und eine verschobene Seite ihre alte und neue Nummer (5 → 6).
- **Rechts:** die zwei Dokumente, die Farben und in der Ansicht «Überlagerung» deren Einstellungen.

Mit dem Mausrad scrollen, mit **Ctrl** und dem Mausrad zoomen.

### Die Symbolleiste {#the-toolbar}

| Knopf | Was er bewirkt |
| --- | --- |
| **Nebeneinander** (die Ansicht) | **Nebeneinander**, **Nur Original**, **Nur Überarbeitung** oder **Überlagerung** – beide Seiten übereinander, ineinander gemischt |
| **Filter** | Welche Arten von Unterschieden sichtbar sind, jede mit ihrer Anzahl: **Text**, **Vektorgrafik**, **Bilder**, **Verlauf**, **Seitenverschiebung**. Eine Art ohne Unterschiede ist grau. Ein aktiver Filter steht im Titel, zum Beispiel *Filter · 4 von 5* |
| **Einblenden** | **Unterschiede hervorheben** (die Rechtecke), **Markierungen am Rand** (die Pfeile), **Nur Seiten mit Unterschieden** (blendet die gleichen Seiten aus; am Anfang ausgeschaltet) und **Ausgewähltem Unterschied folgen** (die Ansicht geht zur Seite des ausgewählten Unterschieds) |
| **Optionen** | Wie der Text verglichen wird, siehe unten |
| Die zwei Pfeile | Der vorherige und der nächste Unterschied |
| **Exportieren** | Speichert das Ergebnis, siehe unten |

Die **Optionen** wirken nach einem Klick auf **Erneut vergleichen**:

- **Zeichen statt Wörter vergleichen** – zeigt die geänderten Buchstaben statt ganzer Wörter. Gut für Zahlen, Codes und Tippfehler.
- **Text als Vektorgrafik vergleichen** – vergleicht, wie der Text aussieht, nicht welche Zeichen er hat. Gut, wenn sich der Text eines Dokuments nicht richtig auswählen oder kopieren lässt.

### Überlagerung {#overlay}

**Überlagerung** wählen, um kleine Verschiebungen in einer Zeichnung oder einem Layout zu sehen. Der rechte Bereich hat dann den Abschnitt **Überlagerung**:

| Einstellung | Was sie bewirkt |
| --- | --- |
| Der Schieberegler **Original** – **Überarbeitung** | Wie viel von jeder Seite zu sehen ist, am Anfang 50 % / 50 %. Hin und her schieben, um zu sehen, was springt |
| **Seitengrössen** | **Originalgrössen** (oben ausgerichtet), **Kleinere Seite an grössere anpassen** (für dieselbe Zeichnung auf zwei Papiergrössen) oder **Manuelle Skalierung** (10 bis 1000 % für jedes Dokument) |
| **Horizontaler Versatz**, **Vertikaler Versatz** | Verschiebt die Seite der Überarbeitung um bis zu 1000 mm, wenn der Inhalt an einer anderen Stelle der Seite steht |

**Zurücksetzen** stellt die Standardwerte wieder her. Die Überlagerung ändert nur die Ansicht, nicht die gefundenen Unterschiede.

### Farben {#colors}

Eine Farbe anklicken, um sie für **Entfernt** (am Anfang Rot), **Hinzugefügt** (Grün), **Ersetzt** (Orange) oder **Verschoben** (Violett) zu verwenden; **+** bietet jede beliebige Farbe an. Bekommt eine Art die Farbe einer anderen, tauschen die beiden ihre Farben. Die Farben bleiben gespeichert, und auch der Bericht verwendet sie.

### Ergebnis speichern {#save-the-result}

**Exportieren** speichert die Unterschiede, die gerade sichtbar sind. Eine mit **Filter** ausgeblendete Art ist also nicht in der Datei:

- **Bericht als PDF…** – ein neues PDF mit den Seiten der aktuellen Ansicht. Jeder Unterschied ist mit einem farbigen Kommentar samt Beschreibung markiert, so kann jede Person den Bericht in jedem PDF-Programm lesen.
- **Unterschiede als XML…** – eine Liste für andere Programme, mit dem Typ, den Seiten und dem geänderten Text.

**Exportieren** ist nicht verfügbar, wenn es keinen Unterschied zu speichern gibt. **Verwerfen** im Dialog schreibt nichts, der Vergleich bleibt.

### Erneut vergleichen oder ein anderes Paar {#compare-again-or-another-pair}

- **Erneut vergleichen** ist grau, bis sich etwas ändert. Nach einer Änderung an den **Optionen**, den Seiten oder einem Dokument meldet das Werkzeug, dass die gezeigten Unterschiede von den vorherigen Einstellungen stammen; auf **Erneut vergleichen** klicken, um sie zu aktualisieren.
- **Ändern…** neben einem Dokument wählt ein anderes, aus einer Datei oder aus einem offenen Tab.
- Es können mehrere Vergleiche gleichzeitig offen sein, jeder in seinem eigenen Tab.
- «Rückgängig» und «Wiederholen» in der Symbolleiste gehen durch die Einstellungen; ein gewähltes Dokument und **Tauschen** gehören nicht dazu.

Ein offenes Dokument wird so verglichen, wie es beim Auswählen war, auch mit seinen ungespeicherten Änderungen; spätere Änderungen sind nicht dabei. Wird sein Tab geschlossen, verliert «Vergleichen» das Dokument und das Ergebnis: das Dokument nochmals wählen.

Wird «Vergleichen» geschlossen, nachdem andere Dokumente gewählt wurden, erscheint die Frage *Ausgewählte Dokumente verwerfen?* **Weiter vergleichen** führt zurück, **Liste verwerfen** schliesst das Werkzeug. Die Dateien bleiben, wie sie sind.

### Was nicht verglichen wird {#what-is-not-compared}

- Notizen und andere Kommentare, die in Formularfelder eingetippten Werte, Lesezeichen und die Dokumenteigenschaften.
- Gescannte Seiten haben nur Bilder, keinen Text: Zwei Scans desselben Papiers sind verschiedene Bilder, auch wenn die Wörter gleich sind.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Vergleichen** ist grau | Beide Dokumente wählen und die rot markierten Seiten korrigieren. Die Statusleiste sagt, was fehlt |
| *… ist verschlüsselt.* | Auf **Passwort eingeben…** klicken und das Passwort des Dokuments eintippen |
| *… nicht lesbar* | Die Datei ist beschädigt oder kein PDF. Eine andere wählen |
| *… ist bereits in der Liste* | Dieselbe Datei kann nicht Original und Überarbeitung zugleich sein. Um ungespeicherte Änderungen mit der gespeicherten Datei zu vergleichen, zuerst eine der beiden unter einem anderen Namen speichern |
| *Keine Unterschiede gefunden* | Die verglichenen Seiten haben denselben Text, dieselbe Vektorgrafik, dieselben Bilder und Verläufe. Prüfen, ob die richtigen zwei Dateien und Seiten gewählt sind |
| *Alle Unterschiede sind durch den Filter ausgeblendet.* | Die Arten unter **Filter** anhaken |
| *Text ist unterschiedlich (zu gross für einen wortweisen Vergleich)* | Der Text dieser Seiten ist zu lang für einen genauen Vergleich. Weniger Seiten auf einmal vergleichen |
| **Exportieren** fragt nach dem Besitzerpasswort | Ein eingeschränktes Dokument lässt sich am Bildschirm vergleichen, aber der Export entnimmt ihm Inhalt. Das XML braucht die Erlaubnis zum Kopieren von Inhalt, der PDF-Bericht ein Dokument ohne Einschränkungen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Tastatur {#keyboard}

| Taste | Was sie bewirkt |
| --- | --- |
| F5 | Vergleichen, Erneut vergleichen |
| F6 | Nächster Unterschied |
| Shift+F6 | Vorheriger Unterschied |

### Kommandozeile {#command-line}

`PDF4QT --compare original.pdf revised.pdf` öffnet «Vergleichen» und startet den Vergleich. Ein Programm, das auf das Ende des Vergleichs wartet, zum Beispiel `git difftool`, braucht `PDF4QT --new-window --compare original.pdf revised.pdf`: Ohne `--new-window` übernimmt ein laufendes PDF4QT die Dateien, und der Befehl endet sofort. `pdftool diff original.pdf revised.pdf` schreibt die Liste der Unterschiede ohne Fenster.

### Assistenten {#assistants}

Ein KI-Assistent kann zwei offene Dokumente vergleichen und den Bericht speichern, siehe [Was Assistenten können](/help/ai-tools).
