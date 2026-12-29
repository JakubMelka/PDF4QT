---
title: Aufteilen
category: tools
order: 13
summary: Ein Dokument in mehrere Dateien aufteilen, zum Beispiel nach Seiten, Kapiteln oder Grösse.
keywords: aufteilen, pdf aufteilen, trennen, teilen, zerschneiden, jede seite, einzelne seiten, alle n seiten, kapitel, lesezeichen, dateigrösse, zu gross für e-mail, ungerade, gerade, dateinamen, split, split pdf, separate, divide, cut into parts, every page, single pages, every n pages, chapters, bookmarks, file size, too large for e-mail, odd, even, file names
related: /tools/pages.split, /tools/pages.extract, /help/tools
---
«Aufteilen» macht aus einem Dokument mehrere PDF-Dateien: eine Datei pro Seite oder für jeweils einige Seiten, eine Datei pro Kapitel oder Dateien, die klein genug für eine E-Mail sind. Das geöffnete Dokument wird nicht verändert, das Werkzeug funktioniert deshalb auch mit einem gesperrten Dokument. Um nur einige Seiten herauszunehmen, [Seiten herauslösen](/help/tool-pages-extract) verwenden.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Aufteilen** wählen. Oder **Ctrl+K** drücken, *aufteilen* tippen und auf der Seite des Werkzeugs das Dokument wählen. In der Mitte steht für jede Datei, die erstellt wird, eine Karte mit ihren Seiten; **Zu erstellende Dateien** links führt die gleichen Dateien auf.
2. In der Symbolleiste im Menü **Aufteilen** die Regel wählen, siehe [Die Regeln](#the-rules). Das Werkzeug startet mit **Alle N Seiten** und 10 Seiten pro Datei; die gewünschte Zahl in das Feld **Seiten pro Datei** neben dem Menü tippen.
3. **Zu erstellende Dateien** prüfen. Ein Klick auf eine Datei in der Liste zeigt ihre Karte.
4. Rechts unter **Ausgabedateien** den **Ordner** und unter **Dateiname** den Namen wählen, siehe [Dateinamen](#file-names). Das Feld unter dem Namen zeigt den ersten und den letzten Namen, der entsteht.
5. Auf **In … Dateien aufteilen** klicken (oder **Ctrl+Enter** drücken). Die Dateien werden sofort in den Ordner geschrieben. Fertige Dateien tragen den Vermerk **Geschrieben**; **Stopp** beendet den Vorgang und behält sie.
6. Der Dialog am Schluss führt die Dateien auf. **Ordner öffnen** zeigt sie.

### Die Regeln {#the-rules}

| Aufteilen | Eine neue Datei beginnt | Was einstellen |
| --- | --- | --- |
| **Jede Seite** | Bei jeder Seite | Nichts |
| **Alle N Seiten** | Nach der eingetippten Anzahl Seiten; die letzte Datei kann kürzer sein | Das Feld **Seiten pro Datei** in der Symbolleiste, Standard 10 |
| **Bei ausgewählten Seiten** | Wo ein Schnitt gesetzt ist | Zwischen zwei Seiten klicken, siehe unten |
| **Bei Lesezeichen** | Bei den Seiten der Lesezeichen, zum Beispiel bei jedem Kapitel | Links unter **Neue Datei beginnen bei** die Lesezeichen anhaken |
| **Nach Dateigrösse** | Wenn die Datei sonst grösser würde als die eingetippte Grösse. Die Grössen sind geschätzt, eine Datei kann also etwas grösser oder kleiner sein. Eine Seite, die allein schon grösser ist, wird eine eigene Datei | Das Feld **MB** in der Symbolleiste, Standard 10 (0.1 bis 2047) |
| **Ungerade und gerade Seiten** | Zwei Dateien: die ungeraden und die geraden Seiten | Nichts |

**Aufzuteilende Seiten** links lässt Seiten weg: zum Beispiel **Bereich** mit `5-40` wählen, dann kommen nur diese Seiten in die Dateien (siehe [Seiten wählen](/help/tools#choose-pages)). Bei **Bei Lesezeichen** wird es nicht angezeigt.

In der Mitte stehen die Dateien mit ihren Seiten. Eine Seite anklicken und mit den Pfeiltasten, **Bild auf**, **Bild ab**, **Home** und **End** weitergehen.

#### Bei ausgewählten Seiten aufteilen {#split-at-selected-pages}

1. Im Menü **Aufteilen** den Eintrag **Bei ausgewählten Seiten** wählen.
2. Auf die Lücke zwischen zwei Seiten klicken. Eine Linie zeigt den Schnitt: Mit der Seite danach beginnt eine neue Datei. Die Farbe des Punkts unter jeder Seite zeigt, zu welcher Datei sie gehört.
3. Auf die Linie klicken, um den Schnitt zu entfernen. **Schnitte löschen** in der Symbolleiste entfernt alle.

Ohne Maus: Die Pfeiltasten gehen zu einer anderen Seite, die **Leertaste** setzt oder entfernt den Schnitt davor (zuerst eine Seite anklicken). Die Nummern der Seiten, mit denen eine neue Datei beginnt, lassen sich auch rechts bei **Neue Datei beginnt bei Seiten** eintippen, zum Beispiel `10, 20, 35`.

#### In Kapitel aufteilen {#split-into-chapters}

1. Im Menü **Aufteilen** den Eintrag **Bei Lesezeichen** wählen.
2. Die Lesezeichen der obersten Ebene sind angehakt. Das Werkzeug verwendet die Gliederung des Dokuments (sein Inhaltsverzeichnis), nicht die in der Seitenleiste selbst hinzugefügten Lesezeichen. Weitere mit einem Klick oder mit der **Leertaste** anhaken oder abwählen; **Oberste Ebene** kehrt zur ersten Auswahl zurück. Die Seiten vor dem ersten Lesezeichen kommen in die erste Datei.
3. Bei **Dateiname** `##_{group_name}` eintippen, um die Dateien nach den Lesezeichen zu benennen, zum Beispiel `01_Introduction.pdf`.

### Dateinamen {#file-names}

Der Name ist ein Muster, die Endung `.pdf` wird angefügt. **Namensplatzhalter** über dem Feld führt die Platzhalter auf; ein Klick setzt einen in den Namen ein.

| Im Namen | Wird ersetzt durch |
| --- | --- |
| `#` | Die Nummer der Datei; `##` ergänzt Nullen (`01`, `02`, …) |
| `@` | Die Nummer der ersten Seite der Datei |
| `{source_base}` | Den Namen des Dokuments ohne `.pdf` |
| `{group_name}` | Den Titel des Lesezeichens (**Bei Lesezeichen**) |
| `{date}` | Das heutige Datum, zum Beispiel `2026-12-24` |

Der Standard `{source_base}_#` macht aus *Report.pdf* die Dateien `Report_1.pdf`, `Report_2.pdf` und so weiter. Ein Zeichen, das in Dateinamen nicht erlaubt ist, wird durch `_` ersetzt. Bleibt **Ordner** leer, gilt der Ordner des Dokuments.

### Vorhandene Dateien {#existing-files}

**Vorhandene Dateien** legt fest, was geschieht, wenn im Ordner schon eine Datei mit dem gleichen Namen liegt:

| Auswahl | Was geschieht |
| --- | --- |
| **Fragen** (Standard) | Das Werkzeug fragt bei der ersten solchen Datei: **Überschreiben**, **Überspringen**, **Umbenennen** oder **Export stoppen**. **Für die … anderen Dateien gleich vorgehen** verwendet die Antwort auch für den Rest |
| **Überschreiben** | Die alten Dateien werden ersetzt |
| **Überspringen** | Die alten Dateien bleiben, diese Dateien werden nicht geschrieben |
| **Umbenennen** | Die neuen Dateien erhalten ` (2)`, ` (3)`, … im Namen |

Ein in PDF4QT geöffnetes Dokument wird nie überschrieben.

### Kleinere Bilder in den neuen Dateien {#smaller-pictures-in-the-new-files}

**Optimieren** in der Symbolleiste steht standardmässig auf **Aus**: Die Bilder werden unverändert kopiert. **Qualität bevorzugen** verkleinert grosse Bilder auf 200 dpi, **Minimale Grösse** auf 110 dpi mit stärkerer Komprimierung. **Miniaturen** ändert nur die Grösse der Seiten in der Vorschau.

### Was in den neuen Dateien erhalten bleibt {#what-the-new-files-keep}

- Text, Bilder, Kommentare, Formularfelder, Links zwischen den Seiten der Datei, Seitenbezeichnungen und die Lesezeichen ihrer Seiten bleiben erhalten. Ein Link auf eine Seite in einer anderen Datei wird entfernt.
- An das Dokument angehängte Dateien sind nur in der ersten Datei.
- Digitale Signaturen werden entfernt, denn ein Teil eines signierten Dokuments ist nicht das signierte Dokument. Die Signaturfelder bleiben leer.
- Tags für die Barrierefreiheit werden entfernt, und das Ergebnis weist darauf hin.
- Die neuen Dateien sind nicht mit einem Passwort geschützt.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Was tun |
| --- | --- |
| *Die Namen müssen sich unterscheiden* und der Vermerk **Doppelter Name** | Mehrere Dateien bekämen den gleichen Namen. Bei **Dateiname** ein `#` hinzufügen |
| *Das Dokument hat keine Lesezeichen* | Eine andere Regel wählen |
| *Mindestens ein Lesezeichen anhaken.* | Unter **Neue Datei beginnen bei** ist kein Lesezeichen angehakt. Eines anhaken oder auf **Oberste Ebene** klicken |
| *Es wird keine Datei erstellt* | Bei **Aufzuteilende Seiten** ist keine Seite gewählt, oder ein Feld hat einen falschen Wert; bei **Bei Lesezeichen** führt kein angehaktes Lesezeichen zu einer Seite |
| *Die Seiten würden in mehr als 10'000 Dateien aufgeteilt.* | Mehr Seiten pro Datei wählen |
| *Die … Schnitte verwerfen?* beim Verlassen des Werkzeugs | Die Schnitte gingen verloren. **Weiter aufteilen** kehrt zum Werkzeug zurück |
| **Besitzerpasswort für …** | Der Autor schränkt das Drucken, Kopieren oder Ändern des Dokuments ein, und die neuen Dateien würden diese Einschränkung nicht behalten. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
