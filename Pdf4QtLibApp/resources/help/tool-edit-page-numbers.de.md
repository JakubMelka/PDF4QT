---
title: Seitenzahlen einfügen
category: tools
order: 77
summary: Seiten nummerieren oder den gleichen Text auf jede Seite schreiben.
keywords: gleicher text auf jeder seite, firmenname, wasserzeichen, seitenzahlen, seitenzahlen einfügen, nummerierung, seiten nummerieren, paginierung, seite x von y, römische zahlen, zahl in der fusszeile, seitennummer, kopfzeile, fusszeile, titelblatt auslassen, ab seite beginnen, erste nummer, same text on every page, company name, watermark, page numbers, insert page numbers, numbering, number pages, pagination, page x of y, roman numerals, footer number, folio, add page numbers, header, footer, skip cover, start at page, first number
related: /tools/edit.page-numbers, /tools/edit.content, /help/tools
---
«Seitenzahlen einfügen» schreibt auf jede ausgewählte Seite eine Nummer: eine einfache Zahl, einen Text wie «Seite 3 von 120» oder ein eigenes Format. Möglich sind arabische Zahlen, römische Zahlen oder Buchstaben. Die Nummer steht im oberen oder unteren Rand oder in einem selbst gezeichneten Rahmen. Die Nummern werden ein Teil des Seiteninhalts.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf «Werkzeuge» klicken und **Seitenzahlen einfügen** wählen. Oder Ctrl+K drücken, *seitenzahlen* tippen und auf der Seite des Werkzeugs das Dokument wählen. Links stehen die Seiten, die nummeriert werden, in der Mitte die Seite mit der Nummer, rechts das Aussehen der Nummer.
2. Links unter **Zu nummerierende Seiten** die Seiten wählen: alle, die aktuelle Seite, die in den Miniaturen ausgewählten Seiten oder einen Bereich wie `5-20`. Die Auswahl lässt sich auf gerade oder ungerade Seiten, Hochformat oder Querformat einschränken (siehe [Seiten wählen](/help/tools#choose-pages)). Die ausgewählten Seiten werden in ihrer Reihenfolge nummeriert.
3. Darunter die **Erste Nummer** eintippen: Die erste ausgewählte Seite erhält diese Nummer, die nächste ausgewählte Seite die folgende.
4. Den Stil wählen (erstes Menü der Symbolleiste, zum Beispiel *Arabisch 1, 2, 3*) und das Format (zweites Menü, zum Beispiel *Seite 1 von N*). Das Menü für das Format bietet **Nur Nummer**, **Nummer / Gesamtzahl**, **Seitenzahl**, **Seitenzahl von Gesamtzahl** und **Benutzerdefiniert…**.
5. In der Symbolleiste auf **Position…** klicken und ein Feld der kleinen Seite anklicken: linker Rand, Mitte oder rechter Rand im oberen oder unteren Seitenrand. Oder dort **Auf der Seite zeichnen** wählen und zwei Ecken eines Rahmens anklicken. Die Position muss bei jedem Öffnen des Werkzeugs neu gewählt werden; vorher ist **Seitenzahlen einfügen** grau.
6. Die Arbeitsfläche zeigt jetzt den Rahmen mit der Nummer der ersten ausgewählten Seite. Zum Verschieben den Rahmen ziehen, zum Ändern der Grösse an einer Ecke ziehen.
7. Rechts unter **Aussehen** Schrift, Grösse und Farbe wählen. **Vorschau** zeigt den Text der ersten nummerierten Seite, **Zusammenfassung** die Seiten, die Nummern, die Position und die Grösse des Rahmens.
8. Auf **Seitenzahlen einfügen** klicken (oder Ctrl+Enter drücken). Das Ergebnis meldet, wie viele Seiten eine Nummer erhalten haben. Dann wählen, was damit geschehen soll: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Bleibt es in diesem Tab, das Dokument mit Ctrl+S speichern; «Rückgängig» im Dokument entfernt die Nummern in einem Schritt.

Bis zum Klick auf **Seitenzahlen einfügen** ändert sich das Dokument nicht: **Rückgängig** und **Wiederholen** in der Symbolleiste des Werkzeugs nehmen nur Einstellungen zurück, **Abbrechen** verlässt das Werkzeug. Beim nächsten Mal startet das Werkzeug mit dem zuletzt verwendeten Stil, Format, der Schrift und den anderen Einstellungen; nur die Seiten und die Position werden neu gewählt.

### Häufige Aufgaben {#frequent-tasks}

| Ziel | Was wählen |
| --- | --- |
| Titelblatt auslassen, Seite 2 erhält die Nummer 1 | Bereich `2-`, **Erste Nummer** 1 |
| Titelblatt auslassen, Seite 2 erhält die Nummer 2 | Bereich `2-`, **Erste Nummer** 2 |
| Römische Zahlen für die ersten 8 Seiten, danach arabische ab 1 | Das Werkzeug zweimal ausführen: Bereich `1-8` mit einem römischen Stil, dann Bereich `9-` mit dem arabischen Stil und **Erste Nummer** 1. Das Format **Nur Nummer** verwenden, weil die Gesamtzahl immer alle Seiten zählt |
| Nummern am äusseren Rand eines Buchs | Das rechte Feld des unteren Rands und **Auf geraden Seiten spiegeln** |
| Die Nummerierung einer anderen Datei weiterführen | **Erste Nummer** = die letzte Nummer jener Datei plus 1 |
| Nur eine Zahl, kein Text | Das Format **Nur Nummer** |
| Der gleiche Text auf jeder Seite, zum Beispiel ein Firmenname oder *Entwurf* | Das Format **Benutzerdefiniert…**, dann den Text ohne `@` in **Eigenes Format** eintippen |
| Gerade eingefügte Nummern ändern | «Rückgängig» im Dokument, dann das Werkzeug erneut ausführen |

### Stil und Format {#style-and-format}

- Der Stil bestimmt, wie die Nummer einer Seite geschrieben wird: arabische Zahlen (1, 2, 3), grosse oder kleine römische Zahlen (I, II, III oder i, ii, iii), Gross- oder Kleinbuchstaben (A bis Z, dann AA bis ZZ, dann AAA und so weiter, oder das Gleiche in Kleinbuchstaben).
- **Benutzerdefiniert…** zeigt unter **Aussehen** das Feld **Eigenes Format**. Im Format steht `@` für die Nummer der Seite im gewählten Stil und `#` für die Anzahl aller Seiten des Dokuments in arabischen Zahlen. `@@` schreibt das Zeichen @ und `##` das Zeichen #; jedes andere Zeichen wird so geschrieben, wie es eingetippt ist. `Page @ of #` ergibt «Page 3 of 120», `- @ -` ergibt «- 3 -». Ein Format ohne `@` schreibt auf jede Seite den gleichen Text. Ein Format hat nur eine Zeile; es darf nicht leer sein und höchstens 256 Zeichen haben.
- Die Gesamtzahl `#` ändert sich nicht, wenn nur ein Teil der Seiten nummeriert wird.
- Die Zahlen haben kein Tausendertrennzeichen und hängen nicht von der Sprache von PDF4QT ab: Die letzte Seite eines Dokuments mit 1592 Seiten heisst «Seite 1592 von 1592».
- Die erste Nummer kann 1 bis 3999 sein. Römische Zahlen gehen bis 3999 (MMMCMXCIX), Buchstaben bis zur Nummer 2600 (100-mal Z).

### Position {#position}

- Das Menü **Position…** zeigt die gewählte Position als Titel. Ein Feld setzt den Rahmen an den linken Rand, in die Mitte oder an den rechten Rand des oberen oder unteren Seitenrands und richtet die Nummer auf die gleiche Seite aus. Der Rahmen einer Vorgabe ist 200 × 24 pt gross.
- **Abstand vom Rand** im gleichen Menü ist der Abstand des Rahmens von den Seitenkanten, an denen er liegt (standardmässig 12 mm).
- **Auf geraden Seiten spiegeln** im gleichen Menü: Auf Seiten mit gerader Seitenzahl im Dokument wird der Rahmen an der senkrechten Mitte der Seite gespiegelt, und die Ausrichtung wechselt zwischen links und rechts – so bleiben die Nummern eines Buchs immer am äusseren Rand.
- Die drei Knöpfe für die Ausrichtung in der Symbolleiste setzen die Nummer an den linken Rand, in die Mitte oder an den rechten Rand ihres Rahmens; in der Höhe steht sie immer in der Mitte. Eine Nummer hat immer nur eine Zeile: Ein Text, der länger als der Rahmen ist, ragt darüber hinaus.
- **Auf der Seite zeichnen**: Zwei Ecken des Rahmens auf der Seite anklicken. Oder die Maustaste bei einer Ecke drücken, zur gegenüberliegenden ziehen und dort loslassen. Hilfslinien folgen dem Mauszeiger, C zeigt das grosse Fadenkreuz. Liegt die zweite Ecke zu nahe bei der ersten, wird sie ignoriert – die Statusleiste meldet es, und das Zeichnen wartet auf eine andere Ecke. Ein Rechtsklick beginnt neu; Esc vergisst die erste Ecke, ohne erste Ecke beendet Esc das Zeichnen.
- Wird der Rahmen gezeichnet, verschoben oder in der Grösse geändert, gilt die Position als benutzerdefiniert: Der Rahmen wird auf der Seite der Vorschau gemessen, und jede andere ausgewählte Seite behält den Abstand von der gleichen Seitenecke – der Ecke des Seitenviertels, in dem die Mitte des Rahmens liegt. **Abstand vom Rand** ist dann nicht verfügbar.
- Ist der Rahmen aktiv (anklicken), verschieben ihn die Pfeiltasten um 1 pt, mit Shift ändern sie seine Grösse; mit Ctrl beträgt der Schritt 10 pt.
- Seiten mit anderer Grösse: Eine Vorgabe richtet sich auf jeder Seite nach deren eigener Grösse, ein eigener Rahmen behält den Abstand von seiner Ecke. Ein Rahmen, der über eine Seite hinausragen würde, wird in die Seite hineingeschoben; ist er breiter oder höher als die Seite, wird er zuerst auf deren Breite oder Höhe verkleinert. So bleibt die Nummer auf der Seite. Das Ergebnis zählt solche Seiten.

Die Arbeitsfläche zeigt nur die erste ausgewählte Seite. Um die Nummer auf einer anderen Seite zu sehen, kurz diese Seite als Bereich eintippen und danach die gewünschten Seiten wieder wählen.

### Gedrehte und zugeschnittene Seiten {#rotated-and-cropped-pages}

- Die Position wird auf der Seite gemessen, wie sie angezeigt wird: innerhalb des Zuschnittrahmens (des sichtbaren Bereichs der Seite) und nach der Drehung. Die Nummer steht beim Lesen immer aufrecht, auch auf einer um 90° gedrehten Seite.
- Die Grösse von Schrift und Rahmen ist in Punkten des Papiers angegeben: Eine Seite mit eigener Längeneinheit erhält gleich grosse Nummern wie die anderen Seiten.

### Schrift und Farbe {#font-and-color}

- Zur Wahl stehen die Schriften des Computers; die Schriften des Dokuments können nicht gewählt werden. Am Anfang ist es die Schrift der Oberfläche von PDF4QT.
- Die Schrift wird in das Dokument eingebettet, so sehen die Nummern auf jedem Computer gleich aus. Eine TrueType-Schrift wird als Teilmenge ihrer Umrisse eingebettet, eine Schrift anderer Art als Zeichnungen ihrer Zeichen – gleich wie ein neuer Text in [Inhalt bearbeiten](/help/tool-edit-content).
- Eine Schrift, die auf diesem Computer nicht installiert ist (von einem anderen Computer gemerkt), steht zuoberst in der Liste, mit einem Hinweis unter dem Feld. Sie wird durch eine ähnliche Schrift ersetzt, und das Ergebnis meldet es.
- Die Grösse beträgt 1 bis 512 pt, am Anfang 12 pt. Die Farbe ist eines der Farbfelder oder eine eigene Farbe (Knopf + neben den Farbfeldern).

### Bildschirmleseprogramme und Suche {#screen-readers-and-search}

- Jede Nummer ist als Teil des Seitenlayouts markiert, nicht als Teil des Textes – in der oberen Hälfte der Seite als Kopfzeile, in der unteren als Fusszeile. Ein Bildschirmleseprogramm, das ein Dokument mit Tags liest (ein Dokument mit einer Beschreibung seiner Struktur), überspringt sie wie andere Kopf- und Fusszeilen. Die Nummern sind auch in einem Dokument ohne Tags so markiert; Tags werden keine hinzugefügt.
- Eine Nummer ist Text: Die Suche findet sie, und sie lässt sich auswählen und kopieren.

### Signierte und geschützte Dokumente {#signed-and-protected-documents}

- Ein signiertes Dokument bleibt signiert: Die Nummern werden hinter dem signierten Teil der Datei gespeichert. Die Signatur zeigt danach, dass das Dokument nach dem Signieren geändert wurde.
- Ein zertifiziertes Dokument erlaubt keine Änderung seiner Seiten: Es kann nur eine Kopie ohne die Zertifizierung und die Signaturen gespeichert werden. Das Werkzeug meldet das schon vor dem Start.
- Ein Dokument, das keine Änderungen erlaubt, fragt zuerst nach dem [Besitzerpasswort](/help/tools#the-document-does-not-allow-it).

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Seitenzahlen einfügen** ist grau | Die Statusleiste unten sagt, was fehlt. Meistens ist es die Position: in der Symbolleiste wählen. Während **Auf der Seite zeichnen** den Rahmen fertig zeichnen oder Esc drücken |
| *Zum Fortfahren den Seitenbereich korrigieren* | Der Bereich enthält eine Seite, die es im Dokument nicht gibt, oder nach der Einschränkung auf gerade oder ungerade Seiten, Hochformat oder Querformat bleibt keine Seite übrig. Den Bereich korrigieren |
| Ein roter Text unter **Erste Nummer** | Die letzte Seite bekäme bei römischen Zahlen eine Nummer über 3999 oder bei Buchstaben über 2600. Arabische Zahlen, eine tiefere erste Nummer oder weniger Seiten wählen |
| Ein roter Text unter **Eigenes Format** | Das Format ist leer, enthält einen Zeilenumbruch oder ein Steuerzeichen oder hat mehr als 256 Zeichen. Das Format korrigieren |
| *Keine Schrift des Systems kann das Zeichen … schreiben* | Das Zeichen aus dem Format entfernen oder einen anderen Stil wählen |
| *Der Nummernrahmen ragt über die Seite hinaus* | Die erste ausgewählte Seite ist kleiner als die Seite, auf der der Rahmen platziert wurde. Den Rahmen hineinziehen oder ein Feld der Position wählen |
| Seiten unter *Übersprungen* im Ergebnis | Ihr Inhalt kann nicht geändert werden oder sie haben keinen sichtbaren Bereich, deshalb haben sie keine Nummer erhalten. Die Seiten danach behalten ihre Nummern, als hätte jede Seite ihre eigene |
| *Die Tags des Dokuments können nicht gelesen werden …* | Die Struktur des Dokuments ist beschädigt, und keine Seite wurde nummeriert |

### Was das Werkzeug nicht macht {#what-the-tool-does-not-do}

- Die Seitenbezeichnungen des Dokuments – die Seitenzahlen, die ein Leseprogramm in seiner Navigation zeigt – ändern sich nicht.
- Nummern, die schon auf den Seiten stehen, werden weder entfernt noch ersetzt: Läuft das Werkzeug zweimal über die gleichen Seiten, stehen auf jeder zwei Nummern. Gerade eingefügte Nummern entfernt «Rückgängig» im Tab; Nummern eines gespeicherten Dokuments lassen sich in [Inhalt bearbeiten](/help/tool-edit-content) löschen.

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, über die Aktion `edit.page-numbers` (siehe [Was Assistenten können](/help/ai-tools)). Ein Assistent könnte so einen beliebigen Text auf jede Seite schreiben. Darum muss der Aufruf immer in PDF4QT bestätigt werden, auch wenn alle Berechtigungen des Assistenten auf «Erlauben» stehen: Die Frage nennt die Seiten und die Texte der ersten und der letzten Nummer.
