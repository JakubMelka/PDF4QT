---
title: Inhalt schwärzen
category: tools
order: 45
summary: Text, Bilder und Bereiche endgültig aus einer Kopie des Dokuments entfernen.
keywords: schwärzen, schwärzung, unkenntlich machen, schwarzer balken, text entfernen, text löschen, radieren, zensieren, anonymisieren, personendaten, namen verbergen, angaben verbergen, abdecken, endgültig entfernen, suchen und schwärzen, redact, redaction, black out, blacken, black bar, remove text, delete text, erase, censor, anonymize, personal data, hide a name, hide information, cover, permanently remove, search and redact
related: /tools/protect.redact, /tools/protect.sanitize, /tools/protect.password, /help/tools
---
«Inhalt schwärzen» entfernt Namen, Zahlen, Bilder oder ganze Seiten endgültig, zum Beispiel vor dem Veröffentlichen eines Dokuments. Markieren, was verschwinden soll, und PDF4QT erstellt eine **neue Kopie** ohne diesen Inhalt. Der Inhalt ist in der Kopie wirklich weg, er ist nicht nur mit einem schwarzen Balken abgedeckt.

> [!WARNING] Das geöffnete Dokument enthält weiterhin alles
> Das Werkzeug ändert nur die Kopie. Die Datei weitergeben, deren Name mit *_REDACTED* endet, nie das Original.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Inhalt schwärzen** wählen. Oder **Ctrl+K** drücken, *inhalt schwärzen* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Markieren, was verschwinden soll, siehe [Inhalt markieren](#mark-the-content). Jede Markierung ist auf der Seite rot und steht links unter **Markierte Bereiche**.
3. In der Symbolleiste auf **Beibehalten** klicken und abwählen, was die Kopie nicht übernehmen soll, siehe [Titel, Metadaten und Gliederung](#title-metadata-and-outline). **Der Titel und die Metadaten, zum Beispiel der Name des Autors, bleiben ohne eigene Auswahl erhalten.**
4. Auf Wunsch auf **Füllung** klicken und die Farbe der entfernten Bereiche wählen: **Schwarz** (Standard), **Weiss**, **Eigene Farbe…** oder **Keine Füllung**.
5. Oben im rechten Bereich auf **Ergebnisvorschau** klicken und die Seiten durchsehen: Die markierten Bereiche sind so gefüllt, wie sie in der Kopie sein werden. **Markierungen** führt zurück.
6. Auf **Geschwärzte Kopie erstellen** klicken (oder **Ctrl+Enter** drücken). PDF4QT erstellt die Kopie und prüft sie. Es wird noch keine Datei geschrieben.
7. Im Dialog **Die geschwärzte Kopie ist bereit** den Dateinamen eingeben, mit **Durchsuchen…** den Ordner wählen und auf **Geschwärzte Kopie speichern** klicken.
8. Die Kopie öffnet sich in einem neuen Tab. **Vor dem Weitergeben ganz durchlesen.** Auch den Namen und den Titel ansehen: Beide können enthalten, was auf den Seiten entfernt wurde.

### Inhalt markieren {#mark-the-content}

| Knopf | So wird markiert |
| --- | --- |
| **Fläche** | Ein Rechteck über den Text, das Bild oder die Unterschrift ziehen. Passt auch für gescannte Seiten und Bilder |
| **Text** | Über den Text ziehen wie beim Auswählen. Bei einer Seite ohne Text steht: *Diese Seite hat keinen Text. Stattdessen den Bereich markieren.* |
| **Seiten…** | [Die Seiten](/help/tools#choose-pages) wählen und auf **… Seiten markieren** klicken. Eine markierte Seite wird zu einer leeren Seite in gleicher Grösse |
| **Suchen…** | Findet einen Text im ganzen Dokument, siehe [Jedes Vorkommen eines Worts schwärzen](#redact-every-occurrence-of-a-word) |

**Fläche** und **Text** bleiben eingeschaltet, damit sich mehrere Markierungen nacheinander setzen lassen. Zum Beenden nochmals auf den Knopf klicken oder **Esc** drücken.

Eine Fläche etwas grösser ziehen als den Inhalt, damit kein Teil eines Buchstabens übrig bleibt.

Um die Markierungen zu ändern, zuerst **Fläche** oder **Text** beenden:

- Auf der Seite oder in der Liste auf eine Markierung klicken, um sie auszuwählen.
- Eine Fläche ziehen, um sie zu verschieben, ihre Griffe ziehen, um die Grösse zu ändern. Die Pfeiltasten verschieben sie um 1 Punkt, mit **Shift** um 10 Punkt. **Ctrl+Ziehen** erstellt auf der Seite eine Kopie davon.
- Die Markierung eines Textes oder einer Seite lässt sich nicht ändern, nur entfernen.
- Das **×** in der Liste oder **Delete** entfernt eine Markierung. **Alles löschen** entfernt nach einer Rückfrage alle, auch jene, die schon vorher im Dokument waren.
- **Rückgängig** (Ctrl+Z) nimmt die letzte Markierung zurück.

### Jedes Vorkommen eines Worts schwärzen {#redact-every-occurrence-of-a-word}

1. Auf **Suchen…** klicken. Der linke Bereich wechselt zu **Suchen und markieren**.
2. Den Text eintippen und **Enter** drücken.
3. Alle Treffer sind ausgewählt. Auf einen Treffer klicken, um ihn auf seiner Seite zu sehen; ein Klick nimmt ihn auch aus der Auswahl heraus oder wieder hinein. **Alles auswählen** wählt wieder alle aus.
4. Auf **… ausgewählte Treffer markieren** klicken.
5. Für andere Formen des Worts wiederholen, dann auf **Zurück zu den markierten Bereichen** klicken.

| Option | Was sie bewirkt |
| --- | --- |
| **Gross-/Kleinschreibung** | *Novak* findet *NOVAK* nicht |
| **Ganze Wörter** | *ort* findet *wort* nicht |
| **Über Zeilenumbrüche hinweg** | Findet eine Wortfolge auch, wenn darin eine Zeile endet. Einschalten für Namen und andere Wortfolgen aus mehreren Wörtern |
| **Regulärer Ausdruck** | Der Text ist ein Muster, zum Beispiel findet `\d{3}-\d{4}` Nummern wie 555-0123 |

Ein Wort, das das Programm am Zeilenende mit einem Trennstrich getrennt hat, wird immer gefunden (**Weiche Trennzeichen ignorieren** ist immer eingeschaltet).

> [!IMPORTANT] Die Suche findet nur Text
> Nicht gefunden wird ein Name in einem Bild, in einem Scan ohne erkannten Text oder mit Schreibfehlern. Die Seiten selbst durchsehen. Höchstens 10'000 Treffer werden aufgelistet; gibt es mehr, steht ein Hinweis da – dann nach einem längeren Text suchen.

PDF4QT merkt sich nicht, wonach gesucht wurde.

### Titel, Metadaten und Gliederung {#title-metadata-and-outline}

| Beibehalten | Was es ist | Standard |
| --- | --- | --- |
| **Dokumenttitel** | Der Titel in den Eigenschaften des Dokuments | Bleibt erhalten |
| **Metadaten** | Autor, Betreff, Stichwörter, Datumsangaben und die Programme, mit denen das Dokument erstellt wurde | Bleibt erhalten |
| **Gliederung** | Die Lesezeichen. Sie wiederholen oft die Überschriften der Seiten | Nicht kopiert |

Alle drei abwählen, ausser es ist sicher, dass sie nichts Geheimes enthalten. Enthält ein beibehaltener Titel, enthalten die Metadaten oder die Gliederung noch ein entferntes Wort, warnt der Dialog mit dem Ergebnis. Die Warnung vergleicht nur ganze Wörter, darum auch selbst nachsehen. PDF4QT merkt sich die Auswahl fürs nächste Mal, darum jedes Mal im rechten Bereich unter **Ergebnis** nachsehen.

### Was die Kopie nicht enthält {#what-the-copy-does-not-contain}

- Alles unter den Markierungen: Text, der betroffene Teil eines Bildes, Zeichnungen.
- Was ausserhalb des sichtbaren Teils einer Seite liegt.
- **Kommentare, Markierungen und Stempel sowie Formularfelder samt ihrem Inhalt**, auch dort, wo nichts markiert wurde. **Ergebnisvorschau** zeigt sie ebenfalls nicht. Braucht der Empfänger einen ausgefüllten Wert, ihn auf anderem Weg mitteilen.
- Links, angehängte Dateien, digitale Signaturen, gerade ausgeblendete Ebenen und die Struktur für Hilfstechnologien. PDF/A und PDF/UA werden nicht angegeben.
- **Das Passwort und die Einschränkungen.** Die Kopie ist nicht verschlüsselt, auch wenn es das Original war. Um sie wieder zu schützen, im Dialog mit dem Ergebnis unter **Danach weiter mit** den Eintrag **Mit Passwort schützen** wählen.

> [!NOTE] Text wird zu Formen
> Der Text der Kopie sieht gleich aus, ist aber als Formen gezeichnet: Er lässt sich nicht durchsuchen, auswählen, kopieren oder vorlesen. Um ihn durchsuchbar zu machen, [Text erkennen](/help/tool-convert-ocr) auf die Kopie anwenden.

### Später fertig machen {#finish-later}

Die Markierungen werden als Schwärzungskommentare mit dem Dokument gespeichert. So lässt sich an einem anderen Tag weiterarbeiten, und andere Programme zeigen sie auch an. Beim Verlassen des Werkzeugs mit neuen Markierungen kommt eine Frage:

- **Markierungen behalten und schliessen** lässt sie im Dokument. Das Dokument speichern, um sie zu behalten.
- **Neue Markierungen entfernen** entfernt nur die gerade gesetzten Markierungen; jene, die schon vorher im Dokument waren, bleiben.
- **Zurück zum Schwärzen** kehrt zum Werkzeug zurück.

Auch Markierungen aus einem anderen Programm funktionieren hier. Ein Text, den eine solche Markierung über der Fläche zeigen will, wird nicht in die Kopie gezeichnet.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Geschwärzte Kopie erstellen** ist grau | Es ist noch nichts markiert |
| *Die geschwärzte Kopie wurde nicht erstellt* | Die Prüfung hat unter einer Markierung noch etwas gefunden oder konnte die Kopie nicht prüfen. Es wurde keine Datei erstellt, also ist nichts nach aussen gelangt. Die Meldung nennt die Seite: dort eine grössere Fläche oder die ganze Seite markieren |
| *Die Kopie enthält noch ein geschwärztes Wort* | Auf **Ergebnis verwerfen** klicken, in der Symbolleiste unter **Beibehalten** den genannten Teil abwählen und die Kopie neu erstellen |
| **Darstellungsprobleme** im Ergebnis | Ein Teil des Inhalts einer Seite konnte nicht gezeichnet werden und fehlt darum in der Kopie. Diese Seite mit dem Original vergleichen |
| *Gesperrte Markierung ausgewählt* | Die Markierung ist gegen Änderungen gesperrt. Sie wird wie die anderen geschwärzt, lässt sich aber nicht verschieben oder entfernen |
| *Ein Dokument kann höchstens 10'000 Markierungen haben* | Ganze Seiten markieren oder das Dokument in Teilen schwärzen |
| **Besitzerpasswort für …** | Der Autor erlaubt kein Ändern oder Kopieren. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |

### Befehlszeile {#command-line}

PdfTool erstellt die Kopie aus den Markierungen, die in einem Dokument gespeichert sind. Titel, Metadaten und Gliederung werden weggelassen, ausser mit `--redact-copy-title`, `--redact-copy-metadata` oder `--redact-copy-outline`:

```
pdftool redact input.pdf output.pdf
```
