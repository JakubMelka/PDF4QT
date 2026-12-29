---
title: Speichern, drucken und senden
category: open-and-view
order: 50
summary: Speichern und Speichern unter, signierte und beschädigte Dokumente, automatisches Neuladen, Drucken und Senden eines Dokuments per E-Mail.
keywords: speichern, speichern unter, kopie speichern, automatisch speichern, umbenennen, signiert, signatur, inkrementell, schreibgeschützt, beschädigt, repariert, kopie, aktualisieren, neu laden, auf dem datenträger geändert, drucken, drucker, kopien, papier, als pdf drucken, fest einfügen, beidseitig, doppelseitig, seiten pro blatt, broschüre, ohne kommentare drucken, schwarzweiss, gerade seiten, ungerade seiten, e-mail, senden, anhang, save, save as, save a copy, autosave, automatic save, rename, signed, signature, incremental, read-only, damaged, repaired, copy, refresh, reload, changed on the disk, print, printer, copies, paper, print to pdf, flatten, two-sided, duplex, double-sided, pages per sheet, booklet, print without comments, print without annotations, black and white, even pages, odd pages, e-mail, mail, send, attachment
related: /help/read-documents, /help/signatures, /help/keyboard-shortcuts
---
Die Befehle dieses Themas stehen im Bereich **Datei** der Symbolleiste eines Dokuments: die Kacheln **Speichern**, **Speichern unter**, **Drucken** und **E-Mail** sowie die Zeilen **Eigenschaften**, **Automatisch neu laden**, **Dokument sperren**, **Einstellungen** und **Dokument schliessen**.

## Speichern und Speichern unter {#save-and-save-as}

**Speichern** (Ctrl+S) schreibt die Änderungen in die Datei des Dokuments. Ein Punkt im Tab zeigt, dass es Änderungen zu speichern gibt. PDF4QT speichert ein Dokument nie von selbst.

Die Datei wird sicher geschrieben: PDF4QT schreibt zuerst eine neue Datei daneben und ersetzt die alte erst, wenn alles geschrieben ist. So hinterlässt ein voller Datenträger oder ein Absturz nie eine beschädigte Datei. Während des Speicherns kann das Dokument weiter gelesen und geändert werden; eine Änderung in dieser Zeit bleibt ungespeichert.

**Speichern unter** (Ctrl+Shift+S) schreibt das Dokument in eine andere Datei, und der Tab arbeitet mit der neuen Datei weiter. Die alte Datei bleibt so, wie sie zuletzt gespeichert wurde. Eine mit **Kopie bearbeiten** erstellte Kopie hat noch keine Datei. Beim ersten **Speichern** wird deshalb nach einem Dateinamen gefragt.

### Wenn «Speichern» grau ist {#when-save-is-gray}

- Es gibt nichts zu speichern: Im Tab ist kein Punkt.
- Das Dokument ist gesperrt: Im Tab ist ein Schloss. Auf das Schloss klicken und **Entsperren** oder **Kopie bearbeiten** wählen.

### Wenn die Datei nicht gespeichert werden konnte {#when-the-file-could-not-be-saved}

PDF4QT nennt den Grund und lässt die Datei auf dem Datenträger unverändert. Die Änderungen bleiben im Dokument. Mit **Speichern unter** in der Meldung lassen sie sich in einer anderen Datei sichern.

| Grund | Was tun |
| --- | --- |
| Die Datei ist schreibgeschützt | In eine andere Datei speichern, oder den Schreibschutz der Datei aufheben und erneut speichern |
| Der Ordner der Datei existiert nicht | In einen anderen Ordner speichern; vielleicht wurde ein Laufwerk oder ein USB-Stick entfernt |
| Die Datei ist in einem anderen Tab geöffnet | Einen anderen Namen wählen, oder den anderen Tab schliessen und erneut speichern |
| Die Datei konnte nicht geschrieben werden | Vielleicht ist der Datenträger voll, oder ein anderes Programm verwendet die Datei. Die Datei dort schliessen und erneut speichern |

## Signierte Dokumente {#signed-documents}

Ein Dokument mit digitalen Signaturen wird als *inkrementelles Update* gespeichert: Die signierten Versionen bleiben Byte für Byte in der Datei, und die neuen Änderungen werden dahinter angefügt. So lassen sich die Signaturen weiterhin prüfen. Beim ersten **Speichern** eines signierten Dokuments erscheint die Frage *Signiertes Dokument speichern?*:

- **Inkrementell speichern** speichert auf diese Weise.
- **Als Kopie speichern** schreibt das signierte Dokument mit den Änderungen in eine andere Datei und lässt das Original unberührt.
- **Abbrechen** speichert nichts.

Der Bereich «Signaturen» führt danach die Änderungen auf, die nach dem Signieren gemacht wurden.

## Beschädigte Dateien {#damaged-files}

Ist eine Datei beschädigt, repariert PDF4QT sie zum Öffnen und meldet das in einer Leiste über der Seite: *Diese Datei ist beschädigt*. Es kann etwas fehlen oder vom Original abweichen. Sind sogar die neusten Änderungen der Datei nicht lesbar, steht in der Leiste *Diese Datei ist beschädigt, möglicherweise wird eine alte Version angezeigt*. **Details** in der Leiste zeigt, was in der Datei nicht stimmt, zum Beispiel welche Objekte nicht gelesen werden konnten. Die Leiste lässt sich schliessen; sie erscheint erst wieder, wenn sich die Datei ändert.

Eine beschädigte Datei mit Signatur, oder eine, von der nur der älteste Inhalt lesbar ist, wird nie überschrieben. Sonst gingen die signierte Version oder die Änderungen verloren, die PDF4QT nicht lesen kann. Bei **Speichern** und **Speichern unter** erscheint *Diese beschädigte Datei kann nur als Kopie gespeichert werden*: **Als Kopie speichern** schreibt eine neue, ganze Datei mit den Änderungen, die beschädigte Datei bleibt, wie sie ist. In der Kopie sind die Signaturen nicht gültig. Jede andere beschädigte Datei wird wie gewohnt gespeichert und ist danach eine gültige Datei.

## Automatisch neu laden {#automatic-refresh}

Ändert ein anderes Programm die Datei eines geöffneten Dokuments, liest PDF4QT die neue Version und zeigt sie an der gleichen Stelle. Der Verlauf von **Rückgängig** beginnt mit der neuen Version von vorne.

Gibt es ungespeicherte Änderungen, wird nichts ohne Rückfrage ersetzt: **Neu laden, Änderungen verlieren** zeigt die neue Version. **Meine Version behalten** lässt die Datei auf dem Datenträger, wie sie ist – das nächste **Speichern** ersetzt sie.

Das automatische Neuladen ist bei jedem neu geöffneten Dokument eingeschaltet. **Automatisch neu laden** im Bereich **Datei** schaltet es für das aktuelle Dokument aus und ein. Solange ein Werkzeug mit unfertiger Arbeit offen ist, wartet das Neuladen. Wird das Dokument in dieser Zeit gespeichert, kommt zuerst die Frage von oben.

## Drucken {#print}

1. **Ctrl+P** drücken oder im Bereich **Datei** auf **Drucken** klicken.
2. Den **Drucker** wählen. Die Zeile darunter zeigt, ob er bereit ist.
3. Die Seiten und die Anzahl Kopien wählen. Die Vorschau links zeigt die Seiten so auf dem Papier, wie sie gedruckt werden; mit den Pfeilen darunter blättern.
4. Die Zeile unten prüfen, zum Beispiel *4 Seiten auf 4 Blättern – 2 Kopien*, und auf **Drucken** klicken.

Das Dokument wird im Hintergrund gedruckt, das Arbeiten damit ist weiter möglich. Die Leiste über den Seiten zeigt den Fortschritt; **Stopp** beendet das Drucken nach der Seite, die gerade gedruckt wird. Reagiert der Drucker nicht mehr, öffnet **Rest drucken** den Dialog erneut mit den Seiten, die noch nicht gedruckt sind.

| Einstellung | Was sie bewirkt |
| --- | --- |
| Drucker | Die Drucker des Systems, der Standarddrucker zuerst; **Druckereigenschaften** öffnet die Einstellungen des Druckertreibers (Windows), zum Beispiel für Papierfach oder Qualität |
| Seiten | **Alle**, **Aktuelle**, **Auswahl** (die in den Miniaturen ausgewählten Seiten) oder **Bereich** wie `1-3, 8`; **Nur** schränkt weiter ein auf **Gerade Seiten**, **Ungerade Seiten** oder Seiten im **Hochformat** oder **Querformat**. Siehe [Seiten wählen](/help/tools#choose-pages) |
| Kopien | Die Anzahl Kopien, 1 bis 999; **Sortieren** (standardmässig eingeschaltet) druckt ganze Kopien nacheinander, sonst wird jede Seite mehrmals hintereinander gedruckt |
| Ausrichtung | **Auto** (Standard) druckt jede Seite auf Papier in ihrer eigenen Ausrichtung; **Hochformat** oder **Querformat** dreht alle Blätter gleich |
| Papierformat | Das Papier des Druckers |
| Skalierung | **An Seite anpassen** (Standard) füllt das Papier, **Originalgrösse** behält die Grösse der Seite, zum Beispiel für Zeichnungen mit Massstab, **Benutzerdefiniert** druckt mit 10 bis 400 % der Originalgrösse |
| Farbe | **Farbe** (Standard) oder **Graustufen** |

### Nur einige Seiten drucken {#print-only-some-pages}

Die Seiten in der Seitenleiste unter **Miniaturen** auswählen (**Ctrl** oder **Shift** halten und klicken) und **Ctrl+P** drücken: Der Dialog startet mit diesen Seiten. Oder im Dialog **Bereich** wählen und die Seiten eintippen.

### In eine PDF-Datei drucken {#print-into-a-pdf-file}

Einen Drucker wählen, der Dateien schreibt, unter Windows zum Beispiel **Microsoft Print to PDF**. Nach dem Klick auf **Drucken** fragt PDF4QT nach dem Namen der neuen Datei. Kommentare und ausgefüllte Formularfelder werden in die Seiten dieser Datei gezeichnet und lassen sich dort nicht mehr ändern (sie sind *fest eingefügt*). Um nur einige Seiten als PDF zu speichern, ist [Seiten herauslösen](/help/tool-pages-extract) besser: Text und Qualität bleiben, wie sie sind.

### Ohne Kommentare drucken {#print-without-comments}

Kommentare, Markierungen und Stempel werden mit der Seite gedruckt. So wird ohne sie gedruckt:

1. In der Seitenleiste den Bereich **Notizen** öffnen und die Notizen auswählen, die nicht gedruckt werden sollen (**Ctrl** oder **Shift** halten und klicken).
2. Mit der rechten Maustaste darauf klicken und **Auf der Seite ausblenden** wählen.
3. Das Dokument drucken und danach **Ctrl+Z** drücken, um die Notizen wieder anzuzeigen.

**Ansicht › Kommentare anzeigen** blendet sie nur auf dem Bildschirm aus, nicht im Druck.

### Beidseitig drucken und mehrere Seiten pro Blatt {#two-sided-printing-and-more-pages-on-a-sheet}

PDF4QT druckt eine Seite auf eine Blattseite. Eigene Einstellungen für beidseitigen Druck, mehrere Seiten pro Blatt oder Broschüren gibt es nicht. Kann der Drucker das, wird es in seinem Treiber eingestellt: unter Windows vor dem Drucken auf **Druckereigenschaften** klicken, auf anderen Systemen den Drucker in den Systemeinstellungen einrichten. Ohne einen solchen Drucker zuerst die ungeraden Seiten drucken (**Nur › Ungerade Seiten**), das Papier wieder in den Drucker legen und die geraden Seiten drucken.

### Was gedruckt wird {#what-is-printed}

- Ausgefüllte Formularfelder, Markierungen, Stempel und andere Kommentare werden gedruckt – ausser jene, bei denen in den Eigenschaften **Wird mitgedruckt** ausgeschaltet ist.
- Die Seitenfarben aus dem Bereich **Ansicht**, die Drehung der Ansicht und in der Seitenleiste ausgeschaltete Ebenen ändern nur den Bildschirm, nicht den Druck.
- Text wird als Zeichnung seiner Buchstaben gedruckt und sieht deshalb genau so aus wie auf dem Bildschirm. **Text als echten Text drucken** unter [Einstellungen › Anzeige](/settings/viewing#draw-text-as-real-text) druckt ihn stattdessen als Text. So bleibt er in Dateien eines PDF-Druckers auswählbar. Eine Schrift, die das Dokument nicht brauchbar einbettet, wird dabei durch eine ähnliche Schrift des Systems ersetzt; einige Buchstaben können also anders aussehen.

### Wenn das Drucken nicht geht {#when-you-cannot-print}

| Anzeige | Was tun |
| --- | --- |
| *Kein Drucker installiert* | In den Systemeinstellungen einen Drucker hinzufügen und auf **Aktualisieren** klicken |
| **Drucken** ist im Dialog grau | Es ist keine Seite gewählt. Den Bereich korrigieren oder die Häkchen bei **Nur** entfernen |
| *Besitzerpasswort für …* | Der Autor erlaubt das Drucken nicht. Beim eigenen Dokument das Besitzerpasswort eingeben und erneut drucken, siehe [Eingeschränkte Dokumente](/help/document-properties#restricted-documents-and-the-owner-password) |
| *niedrige Auflösung (mehr erlaubt das Dokument nicht)* | Der Autor erlaubt nur das Drucken in niedriger Qualität; das Dokument wird so gedruckt |

## Per E-Mail senden {#send-by-e-mail}

**E-Mail** (der Befehl *Per E-Mail senden*) öffnet im E-Mail-Programm eine neue Nachricht mit der Datei des Dokuments als Anhang. Dort Adresse und Text schreiben und die Nachricht wie gewohnt senden.

Die Nachricht nimmt die Datei vom Datenträger. Bei einem Dokument mit ungespeicherten Änderungen fragt PDF4QT deshalb *Dokument zuerst speichern?* – **Speichern und senden** speichert es und erstellt die Nachricht. Unter Windows erstellt das E-Mail-Programm des Systems die Nachricht, unter Linux `xdg-email` der Desktop-Umgebung; unter macOS ist der Befehl nicht verfügbar. Ist kein E-Mail-Programm eingerichtet (oder werden E-Mails nur im Webbrowser gelesen), meldet PDF4QT das – dann die Datei selbst an eine Nachricht anhängen.

Ist die Datei zu gross für eine E-Mail, macht [Verkleinern](/help/tool-optimize-compress) sie kleiner.
