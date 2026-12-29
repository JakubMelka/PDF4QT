---
title: Seiten verwalten
category: tools
order: 18
summary: Die Reihenfolge der Seiten ändern oder aus den Seiten mehrerer Dateien neue Dokumente erstellen.
keywords: seiten verwalten, seite verschieben, reihenfolge der seiten ändern, anordnen, umordnen, neu ordnen, seitenreihenfolge, seite duplizieren, seite kopieren, gruppieren, neu gruppieren, zusammenstellung, pagemaster, klonen, sortieren, reihenfolge umkehren, zwischenstand, entfernte seiten, pdfasm, manage pages, move a page, change the order of pages, arrange, reorder, rearrange, page order, duplicate a page, copy a page, group, regroup, assembly, clone, sort, reverse order, checkpoint, removed pages
related: /tools/pages.manage, /tools/pages.merge, /tools/pages.interleave, /help/tools
---
«Seiten verwalten» bringt Seiten in die gewünschte Reihenfolge. Das geht auf zwei Arten:

- **Im Tab eines geöffneten Dokuments** wird dieses Dokument geändert: Seiten verschieben, kopieren, drehen, hinzufügen und entfernen.
- **In einem eigenen Tab** entstehen neue Dokumente aus den Seiten einer oder mehrerer Dateien. Die Anordnung heisst *Zusammenstellung*; sie lässt sich speichern und später weiter bearbeiten. Die Dateien werden nicht geändert. Diese Art ersetzt PageMaster.

Um ganze Dateien einmalig aneinanderzuhängen, ist [Zusammenfügen](/help/tool-pages-merge) einfacher.

### Die Reihenfolge der Seiten in einem Dokument ändern {#change-the-order-of-pages-in-a-document}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Seiten verwalten** wählen. Oder in der Seitenleiste unter **Miniaturen** mit der rechten Maustaste auf die Seiten klicken und **Verschieben nach** wählen.
2. In der Mitte sind alle Seiten zu sehen. Der Text unter einer Seite nennt ihren neuen Platz und ihre Seite im Dokument, zum Beispiel *3 · S. 7*. Auf eine Seite klicken, um sie auszuwählen; für weitere Seiten **Ctrl** oder **Shift** gedrückt halten.
3. Die ausgewählten Seiten an ihren neuen Platz ziehen. Ist er weit weg, mit der rechten Maustaste auf die Seiten klicken, **Verschieben nach** wählen und eintippen, vor welche Seite sie kommen.
4. Bei Bedarf weitere Änderungen machen: Seiten mit den Knöpfen der Symbolleiste drehen oder entfernen, mit **Mehr › Klonen** (Knopf mit drei Punkten) kopieren, mit **Hinzufügen** Seiten anderer Dateien aufnehmen.
5. Rechts das **Ergebnis** prüfen: wie viele Seiten hinzugefügt, verschoben und entfernt werden. Auf **Seiten neu ordnen** klicken (oder **Ctrl+Enter** drücken). Bis hierhin ist das Dokument unverändert.
6. Wählen, was mit dem Ergebnis geschieht: in diesem Tab behalten, als Kopie speichern oder die Originaldatei überschreiben, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Nach **In diesem Tab behalten** das Dokument mit **Ctrl+S** speichern; **Rückgängig** nimmt die ganze Änderung zurück.

### Aus Seiten mehrerer Dateien ein neues Dokument machen {#make-a-new-document-from-pages-of-more-files}

1. In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen und auf **Seiten verwalten** klicken. Oder **Ctrl+K** drücken und *seiten verwalten* tippen.
2. Unter **Dokumente auswählen** die gewünschten offenen Dokumente anklicken oder mit **Dateien hinzufügen** Dateien aufnehmen. Dann auf **Seiten verwalten mit … Dokumenten öffnen** klicken. Das Werkzeug öffnet sich im Tab **Neue Zusammenstellung** mit allen Seiten dieser Dateien. (Ist nur ein offenes Dokument gewählt, öffnet der Link **… im eigenen Tab bearbeiten** unter der Liste das Werkzeug stattdessen im Tab dieses Dokuments.)
3. Seiten anordnen: verschieben, nicht benötigte entfernen, Gruppen bilden. Ein farbiger Punkt und ein Buchstabe zeigen, aus welcher Datei eine Seite stammt, zum Beispiel *B · 7*: Datei B, Seite 7 des Ergebnisses. Links unter **Quellen** stehen die Dateien; ein Klick auf eine Datei wählt ihre Seiten aus.
4. In der Symbolleiste unter **Ausgabe** wählen, was entstehen soll: **Ein PDF**, **Ein PDF pro Gruppe oder Element** oder **Ein PDF pro Seite**, siehe [Die Ausgaben](#the-outputs).
5. Auf **PDF erstellen** klicken (oder **Ctrl+Enter** drücken). Bei **Ein PDF** entweder **In neuem Tab öffnen** oder **Als Datei speichern** wählen; mehrere Dateien werden sofort in den Ordner geschrieben.
6. Der Tab bleibt offen, so ist eine weitere Ausgabe möglich. Die Anordnung mit **Ctrl+S** speichern, um an einem anderen Tag weiterzumachen, siehe [Die Zusammenstellung speichern](#save-the-assembly). **Schliessen** schliesst den Tab.

### Die Symbolleiste {#the-toolbar}

| Knopf | Was er macht |
| --- | --- |
| Diskette | **Zusammenstellung öffnen**, **Zusammenstellung speichern**, **Zusammenstellung speichern unter** und **Zuletzt verwendete Zusammenstellungen** (nur im eigenen Tab) |
| **Hinzufügen** | **Dateien** fügt PDF-Dateien und Bilder hinzu, **Seiten eines PDFs** nur einzelne Seiten einer Datei, **Leere Seite** eine leere Seite, so gross wie die Seite davor, **Bild einfügen** das kopierte Bild, **Offene Dokumente** die Dokumente in anderen Tabs. Die neuen Seiten kommen hinter die ausgewählten Seiten, sonst ans Ende |
| **Auswählen** | **Alle**, **Keine**, **Invertieren**, **Seitenbereich**, **Ungerade Seiten**, **Gerade Seiten**, **Hochformat**, **Querformat** oder **Suchergebnisse**. Für gerade und ungerade zählt der Platz im Ergebnis; auch **Seitenbereich** zählt so, oder nach den ursprünglichen Seiten der Datei, aus der die ausgewählte Seite stammt |
| **Gruppieren** | Bildet Gruppen, siehe [Gruppen](#groups) (nur im eigenen Tab) |
| **Sortieren** | Ordnet die ausgewählten Seiten nach **Dateiname**, **Quelle**, **Seitenzahl** oder **Typ**, oder mit **Reihenfolge umkehren**. Sind weniger als zwei Seiten ausgewählt, werden alle geordnet |
| Runde Pfeile, Papierkorb | Ausgewählte Seiten nach links oder rechts drehen, entfernen |
| **Mehr** (drei Punkte) | **Klonen** legt eine Kopie hinter die ausgewählten Seiten. **Ausschneiden**, **Kopieren** und **Einfügen** verschieben und wiederholen Seiten. **Auswahl ersetzen** setzt Seiten eines anderen PDFs an ihre Stelle. **Drehung zurücksetzen**, **Zuschneiden** und **Eigenschaften**. **Dokumenttitel anzeigen** zeigt die Titel der Dokumente statt der Dateinamen |
| **Ausgabe** | Was erstellt wird, die Lesezeichen und die Bilder (nur im eigenen Tab) |
| **Als Zusammenstellung öffnen** | Öffnet eine neue Zusammenstellung mit den Seiten dieses Dokuments; das Dokument wird nicht geändert (nur im Tab eines Dokuments) |

Die wichtigsten Befehle sind auch im Menü einer Seite (rechte Maustaste). Dateien, die aus der Dateiverwaltung auf die Seiten gezogen werden, landen dort, wo sie losgelassen werden; eine Linie zeigt den Platz. An jeder anderen Stelle des Werkzeugs losgelassen, kommen sie ans Ende. **Rückgängig** und **Wiederholen** gehen durch alle Schritte.

Über den Seiten:

- **Seiten suchen** zeigt nur die passenden Seiten: einen Namen eintippen, eine Grösse, wie sie **Details** anzeigt (*210 × 297 mm* oder *A4*), oder eines der englischen Wörter *grouped* (gruppiert), *portrait* (Hochformat), *landscape* (Querformat), *image* (Bild), *blank* (leer). **Auswählen › Suchergebnisse** wählt alle gefundenen Seiten aus, **Esc** im Feld löscht die Suche.
- **Grösse** macht die Miniaturen **Klein**, **Mittel** oder **Gross**.
- **Details** zeigt eine Tabelle statt der Miniaturen. Ein Klick auf einen Spaltentitel sortiert nur diese Ansicht, nicht die Seiten.

### Entfernte Seiten und Zwischenstände {#removed-pages-and-checkpoints}

- **Entfernen** verschiebt Seiten links nach **Entfernte Seiten**. Auf die Zeile klicken, um sie zu sehen; **Wiederherstellen** legt eine Seite an ihren Platz zurück, **Alle wiederherstellen** alle. Sie bleiben erhalten, bis das Werkzeug geschlossen wird; eine gespeicherte Zusammenstellung enthält sie nicht.
- **Zwischenstand speichern** links merkt sich die jetzige Reihenfolge unter einem Namen. **Wiederherstellen** kehrt dorthin zurück, und **Rückgängig** nimmt das wieder zurück. Praktisch vor einer grösseren Änderung mit unsicherem Ausgang.

### Gruppen {#groups}

Eine Gruppe hält Seiten zusammen: Verschoben, gedreht oder entfernt wird sie als Ganzes, sie kann eine eigene Datei werden, und ihr Name wird zum Lesezeichen.

- Seiten auswählen und **Gruppieren › Gruppieren** wählen (Ctrl+G). **Gruppierung aufheben** (Ctrl+Shift+G) macht daraus wieder einzelne Seiten.
- **Umbenennen** rechts (F2) gibt der Gruppe einen Namen.

Die anderen Befehle im Menü **Gruppieren** bilden neue Gruppen auf einen Schlag. Die Zeile darüber sagt, aus welchen Seiten: **Ausgewählte Elemente neu gruppieren**, **Ausgewählte Gruppe neu gruppieren** – wenn eine Gruppe ausgewählt ist; die anderen Seiten ändern sich nicht – oder **Alle Seiten neu gruppieren**, wenn nichts oder nur eine Seite ausgewählt ist.

| Befehl | Gruppen |
| --- | --- |
| **Ungerade und gerade Seiten** | Zwei Gruppen |
| **Seitenpaare** | Gruppen aus zwei Seiten |
| **Alle N Seiten** | Gruppen mit der eingetippten Anzahl Seiten; 17 Seiten zu je 6 ergeben Gruppen mit 6, 6 und 5 Seiten |
| **Bei Seitenzahlen** | Bei jeder eingetippten Zahl beginnt eine Gruppe; `7, 13` ergibt die Gruppen 1–6, 7–12 und 13–17. Gezählt wird innerhalb der Auswahl |
| **Nach Lesezeichen** | Bei jedem angehakten Lesezeichen des Dokuments (einem Eintrag seiner Gliederung) beginnt eine Gruppe mit dessen Namen. Die Seiten müssen aus einer einzigen PDF-Datei sein |
| **Zwei Dateien abwechseln** | Eine Gruppe, in der sich die Seiten zweier Dateien abwechseln: Vorder- und Rückseiten eines Scans |
| **Abwechseln, zweite Datei umgekehrt** | Dasselbe, die zweite Datei ab ihrer letzten Seite |
| **Reihenfolge umkehren** | Eine Gruppe, die letzte Seite zuerst |

### Die Ausgaben {#the-outputs}

| **Erstellen** | Ergebnis |
| --- | --- |
| **Ein PDF** (Standard) | Ein neues Dokument |
| **Ein PDF pro Gruppe oder Element** | Eine Datei für jede Gruppe und für jede Seite ausserhalb einer Gruppe |
| **Ein PDF pro Seite** | Eine Datei für jede Seite |

Bei mehreren Dateien legt der Bereich **Ausgabedateien** rechts den Ordner, die Namen und den Umgang mit vorhandenen Dateien fest. Der Standardname `##_{group_name}` ergibt `01_Introduction.pdf`, `02_Appendix.pdf` und so weiter; siehe [Werkzeuge, die mehrere Dateien schreiben](/help/tools#tools-that-write-more-files).

| **Gliederung** | Lesezeichen des Ergebnisses |
| --- | --- |
| **Dokumentteile** (Standard) | Eines für jede Gruppe, mit ihrem Namen, und eines für jede Folge von Seiten aus derselben Datei |
| **Gliederungen zusammenführen** | Dasselbe, und die Lesezeichen der Dateien sind darunter eingeordnet |
| **Keine Gliederung** | Keine |

**Bilder**: **Aus** kopiert die Bilder, wie sie sind. **Qualität bevorzugen** und **Minimale Grösse** komprimieren sie, damit die Datei kleiner wird.

### Die Zusammenstellung speichern {#save-the-assembly}

**Zusammenstellung speichern** (Ctrl+S) speichert die Anordnung – die Dateien, die Reihenfolge, die Gruppen, die Zwischenstände und die Ausgabe – in eine Datei mit der Endung `.pdfasm`. Das ist kein PDF, niemand kann es als Dokument lesen; dafür **PDF erstellen** verwenden. Gemerkt wird nur, wo die PDF-Dateien liegen, also diese Dateien behalten. Bilder werden darin gespeichert. Wird die Zusammenstellung zusammen mit ihren Dateien in einem Ordner verschoben, findet sie die Dateien weiterhin.

Zum Weitermachen im Menü der Diskette **Zusammenstellung öffnen** (Ctrl+Shift+O) wählen, sie auf der Seite [Öffnen](/open) unter **Zuletzt verwendete Zusammenstellungen** wählen, auf die Datei doppelklicken oder sie auf das Fenster ziehen. Eine PageMaster-Datei (`.pagemaster`) lässt sich nicht öffnen.

Hat sich eine Datei der Zusammenstellung geändert oder wird sie nicht gefunden, erscheint sie in einem Dialog:

| Knopf | Was er macht |
| --- | --- |
| **Geänderte Datei verwenden** | Nimmt die Datei, wie sie jetzt ist. Hat sie weniger Seiten, kommen die fehlenden nach **Entfernte Seiten** |
| **Suchen** | Zeigen, wo die Datei jetzt liegt |
| **Von dort öffnen** | Liest eine Datei auf einem anderen Computer. PDF4QT macht das nie von selbst, denn eine fremde Zusammenstellung könnte irgendeinen Computer nennen |
| **Ohne sie öffnen** | Öffnet die Zusammenstellung; die Seiten der fehlenden Dateien stehen unter **Entfernte Seiten** |

### Tastatur {#keyboard}

| Taste | Was sie macht |
| --- | --- |
| Pfeiltasten, Bild auf, Bild ab, Home, End | Die nächste Seite in dieser Richtung auswählen, eine Seite einen Bildschirm weiter oben oder unten, die erste oder die letzte; mit Shift werden weitere ausgewählt |
| Ctrl+Pfeiltasten, Ctrl+Leertaste | Nur den Fokus verschieben; die Seite mit dem Fokus auswählen oder aus der Auswahl nehmen |
| Alt+Pfeiltasten | Ausgewählte Seiten um einen Platz verschieben |
| Ctrl+A, Ctrl+Shift+A | Alle auswählen, keine auswählen |
| F4, Shift+F4 | Nach rechts drehen, nach links drehen |
| Delete, Backspace | Entfernen |
| Ctrl+Shift+R | Alle entfernten Seiten wiederherstellen |
| Ctrl+L | Klonen |
| Ctrl+X, Ctrl+C, Ctrl+V | Ausschneiden, kopieren, einfügen; Ctrl+V fügt auch ein Bild ein |
| Ctrl+Alt+R | Auswahl ersetzen |
| Ctrl+I, Ctrl+Shift+I | Dateien hinzufügen, leere Seite hinzufügen |
| Ctrl+G, Ctrl+Shift+G, F2 | Gruppieren, Gruppierung aufheben, Seite oder Gruppe umbenennen (nur im eigenen Tab) |
| Ctrl++, Ctrl+- | Grössere, kleinere Miniaturen |
| Alt+M | **Mehr** öffnen |
| F6, Shift+F6 | Zwischen Symbolleiste, Bereichen und Seiten wechseln |
| Ctrl+S, Ctrl+Shift+S, Ctrl+Shift+O | Zusammenstellung speichern, unter anderem Namen speichern, eine Zusammenstellung öffnen |

Im Tab eines Dokuments speichert Ctrl+S das Dokument, nicht die Anordnung.

### Was mit dem Dokument oder den Dateien geschieht {#what-happens-to-the-document-or-to-the-files}

Beim Ändern eines geöffneten Dokuments:

| Teil | Was geschieht |
| --- | --- |
| Lesezeichen, Links, Formularfelder, Seitenbezeichnungen | Bleiben bei ihren Seiten |
| Signaturen | Ein signiertes Dokument bleibt signiert: Die Änderung wird hinter dem signierten Teil der Datei angefügt. Eine geklonte Seite erhält kein Signaturfeld |
| Zertifiziertes Dokument | Lässt sich nur als Kopie ohne seine Signaturen speichern, siehe [Wenn nur eine Kopie gespeichert werden kann](/help/tools#when-only-a-copy-can-be-saved) |
| Passwort | Das Dokument bleibt geschützt |
| Tags für die Barrierefreiheit | Die Lesereihenfolge in den Tags ändert sich nicht, und geklonte Seiten haben keine Tags. Beim Entfernen einer Seite werden die Tags aus dem ganzen Dokument entfernt |

Für ein neues Dokument aus einer Zusammenstellung gilt dasselbe wie beim [Zusammenfügen](/help/tool-pages-merge#what-happens-to-the-files): Signaturen bleiben nicht erhalten, und es ist nicht mit einem Passwort geschützt.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| *Dokument ist gesperrt* | Entsperren, oder auf **Als Zusammenstellung öffnen** klicken und ein neues PDF erstellen |
| *Besitzerpasswort erforderlich* | Der Autor erlaubt diese Änderung nicht. Die Seiten lassen sich anordnen, aber **Seiten neu ordnen** ist grau. Auf **Besitzerpasswort eingeben** klicken |
| *Passwort eingeben* oder *Besitzerpasswort eingeben* bei einer Datei unter **Quellen** | Die Datei ist geschützt. Passwort eingeben oder die Datei entfernen |
| *«Nach Lesezeichen» braucht die Seiten einer einzigen PDF-Datei*, *«Abwechselnd» braucht Seiten aus zwei Dateien.* | Nur Seiten aus einer Datei oder aus zwei Dateien auswählen |
| *Seiten können nur in die Zusammenstellung eingefügt werden, aus der sie stammen* | Seiten lassen sich nicht zwischen zwei Tabs kopieren. Stattdessen ihre Datei mit **Hinzufügen** aufnehmen |
| *Zuerst … als Datei speichern* beim Speichern der Zusammenstellung | Eine Quelle ist ein Dokument, das noch nie gespeichert wurde. In seinem Tab speichern, dann nochmals hinzufügen |
| *Änderungen an den Seiten verwerfen?* oder *Zusammenstellung … speichern?* beim Verlassen des Werkzeugs | Die Anordnung ginge verloren. **Weiter ordnen** oder **Abbrechen** führt zurück zum Werkzeug |

Eine Zusammenstellung hat höchstens 65'536 Seiten, die entfernten mitgezählt, und 100 Zwischenstände. Für grössere Dokumente [Zusammenfügen](/help/tool-pages-merge) oder [Seiten einfügen](/help/tool-pages-insert) verwenden.

### Assistenten {#assistants}

Das Werkzeug steht auch KI-Assistenten zur Verfügung, siehe [Was Assistenten können](/help/ai-tools). Ein Assistent ordnet die Seiten eines geöffneten Dokuments neu oder erstellt neue Dokumente aus einer gespeicherten Zusammenstellung.
