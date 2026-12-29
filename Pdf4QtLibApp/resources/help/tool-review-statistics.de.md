---
title: Dokumentstatistik
category: tools
order: 80
summary: Sehen, was in der Datei den Platz braucht.
keywords: statistik, statistiken, objektstatistik, speicherplatz, platzverbrauch, dateigrösse, datei zu gross, objektanzahl, aufschlüsselung der grösse, warum so gross, grosses pdf, was macht das pdf gross, statistics, object statistics, space usage, audit space, file size, file too big, object count, size breakdown, why so big, large pdf, what makes the pdf big
related: /tools/review.statistics, /tools/review.object-inspector, /tools/optimize.compress, /help/tools
---
Die Dokumentstatistik zeigt, was in einer PDF-Datei den Platz braucht: Bilder, Schriften, die Zeichnung der Seiten und so weiter. Das hilft, wenn eine Datei grösser ist als erwartet, und zeigt, wie sie sich verkleinern lässt. Am Dokument ändert sich nichts.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Dokumentstatistik** wählen. Oder **Ctrl+K** drücken, *dokumentstatistik* tippen und auf der Seite des Werkzeugs das Dokument wählen. Die Statistik wird sofort berechnet.
2. Den farbigen Balken und die Tabelle in der Mitte anschauen. Die erste Zeile braucht am meisten Platz.
3. Auf eine Zeile klicken oder mit den Pfeiltasten wechseln (**Home** und **End** gehen zur ersten und zur letzten Zeile), um rechts die Details zu sehen: den Anteil, die Anzahl, die Grösse und die durchschnittliche Grösse.
4. Entscheiden, was zu tun ist, siehe die nächste Tabelle.
5. Auf **Schliessen** klicken.

### Was bei einer grossen Datei hilft {#what-to-do-with-a-big-file}

| Am meisten Platz braucht | Was das ist | Was hilft |
| --- | --- | --- |
| **Bild** | Fotos und Scans. Der übliche Grund für eine grosse Datei | [Verkleinern](/help/tool-optimize-compress) oder [Bilder optimieren](/help/tool-optimize-images) mit eigenen Einstellungen |
| **Schriftart** | Die in der Datei eingebetteten Schriften, damit der Text überall gleich aussieht | Hier lässt sich wenig sparen. [Struktur optimieren](/help/tool-optimize-structure) behält gleiche Schriften nur einmal |
| **Content-Stream** | Die Zeichnung der Seiten: Texte, Linien, Formen. Gross bei Karten und technischen Zeichnungen | [Struktur optimieren](/help/tool-optimize-structure) kann sie besser packen |
| **Andere** | Alles ohne eigene Zeile, auch Reste früherer Bearbeitungen | [Struktur optimieren](/help/tool-optimize-structure) |
| **Dateistruktur** | Die inneren Tabellen der Datei | [Struktur optimieren](/help/tool-optimize-structure) |

Die anderen Zeilen sind meistens klein: **Seite**, **Kommentar** (Kommentare, Links, Formularfelder), **Formular** (wiederverwendbare Teile der Zeichnung, keine Formulare zum Ausfüllen), **Muster**, **Verlauf** (Farbverläufe), **Farbraum**, **Grafikzustand** und **Aktion** (was ein Link oder ein Knopf auslöst). Aufgelistet sind nur die Arten, die im Dokument vorkommen.

### Die zwei Tabellen {#the-two-tables}

Der erste Knopf der Symbolleiste wählt die Tabelle:

- **Nach Funktion** – jedes Objekt gehört zu dem, wofür es verwendet wird. **Anteil (%)** ist sein Teil an der Grösse aller Objekte in Bytes.
- **Nach Objekttyp** – jeder Wert wird nach seinem PDF-Typ gezählt (Dictionary, Stream, Ganzzahl, …). **Anteil (%)** ist sein Teil an der Anzahl aller Werte. Diese Tabelle ist für Entwickler; Grössen enthält sie nicht.

**Datei** links zeigt die **Dateigrösse**, die **Seiten**, die **PDF-Version** und die Anzahl der **Objekte**. *Beim Öffnen repariert* bedeutet, dass die Datei beschädigt ist und PDF4QT sie reparieren musste.

Die Zahlen beschreiben das Dokument, wie es jetzt offen ist, mit den nicht gespeicherten Änderungen. Nach einer Änderung werden sie kurz darauf neu berechnet.

> [!NOTE] Warum die Summe nicht die Dateigrösse ist
> Die Tabelle zählt die Objekte selbst zusammen. Die Datei hat dazu innere Tabellen, und Objekte können darin gemeinsam gepackt sein. Die Summe liegt deshalb nahe bei der Grösse der Datei, ist aber nicht gleich.

### Exportieren {#export}

**Exportieren** in der Symbolleiste schreibt die Zahlen in eine Datei:

| Format | Inhalt |
| --- | --- |
| **CSV-Tabelle…** | Die gerade angezeigte Tabelle für eine Tabellenkalkulation (mit Strichpunkten getrennt, UTF-8) |
| **Text…** | Beide Tabellen als reiner Text |
| **HTML…** | Beide Tabellen für einen Webbrowser |
| **XML…** | Beide Tabellen für andere Programme |

Den Dateinamen eingeben, mit **Durchsuchen…** den Ordner wählen und auf **Datei speichern** klicken.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| *Dokument wird analysiert…* | Ein grosses Dokument braucht einen Moment, warten |
| *Zuerst das Dokument speichern* statt der Dateigrösse | Das Dokument hat nicht gespeicherte Änderungen, die Grösse der neuen Datei ist also noch nicht bekannt. Das Dokument speichern (Ctrl+S) |
| *Die Statistik konnte nicht berechnet werden* | Die Meldung sagt, warum; wahrscheinlich ist das Dokument beschädigt |

Auch ein gesperrtes Dokument und ein Dokument mit Einschränkungen haben eine Statistik. Um ein einzelnes Objekt anzuschauen, den [Objektinspektor](/help/tool-review-object-inspector) verwenden.

### Kommandozeile {#command-line}

`pdftool statistics input.pdf` schreibt dieselbe Statistik.

### Assistenten {#assistants}

Ein KI-Assistent kann die Statistik lesen und speichern, siehe [Was Assistenten können](/help/ai-tools).
