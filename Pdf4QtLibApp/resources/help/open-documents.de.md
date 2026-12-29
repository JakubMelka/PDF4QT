---
title: Dokumente öffnen
category: open-and-view
order: 10
summary: Die Seite «Öffnen», Ziehen und Ablegen, Dateimanager und Kommandozeile, Passwörter und Dateien, die sich nicht öffnen lassen.
keywords: öffnen, durchsuchen, ziehen, ablegen, datei, kommandozeile, befehlszeile, seite, argumente, optionen, hilfe, version, konfiguration, profil, pdf, ctrl+o, passwort, geschützt, verschlüsselt, gesperrt, entsperren, kopie bearbeiten, konnte nicht geöffnet werden, netzlaufwerk, vergleichen, standardprogramm, standard-pdf-programm, anhänge, open, browse, drag, drop, file, command line, page, arguments, options, help, config, profile, password, protected, encrypted, locked, unlock, edit a copy, could not be opened, network share, compare, default program, default pdf viewer, attachments
related: /open, /help/recent-files, /help/workspaces, /help/data-storage
---
Jedes Dokument öffnet sich in einem eigenen Tab. Ein Dokument, das im Fenster schon offen ist, wird nicht zweimal geöffnet: PDF4QT wechselt zu seinem Tab.

## Datei öffnen {#open-a-file}

1. Irgendwo in PDF4QT **Ctrl+O** drücken oder auf der Seite [Öffnen](/open) auf **Dateien durchsuchen…** klicken.
2. Im Dialog des Systems eine PDF-Datei wählen. Für mehrere Dateien **Ctrl** oder **Shift** gedrückt halten. Der Dialog bietet auch die Zusammenstellungen von [Seiten verwalten](/help/tool-pages-manage) (`.pdfasm`) und die Projekte von [Text erkennen](/help/tool-convert-ocr) (`.ocrproj`) an; sie öffnen sich mit ihrem Werkzeug.
3. Den Dialog bestätigen. Jede Datei öffnet sich in einem eigenen Tab.

Eine kürzlich geöffnete Datei ist nur einen Klick entfernt: unter **Zuletzt geöffnet** auf den Seiten «Start» und «Öffnen».

## Die Seite «Öffnen» {#the-page-open}

[Öffnen](/open) in der Seitenleiste versammelt alles, was es zum Öffnen eines Dokuments braucht:

- **PDF-Dateien hier ablegen** – eine oder mehrere Dateien auf der Fläche ablegen oder auf **Dateien durchsuchen…** klicken und sie wählen.
- **Zuletzt verwendete Ordner** – zuerst die Standardordner des Systems, dann die Ordner, aus denen kürzlich Dateien geöffnet wurden. Ein Klick auf einen Ordner öffnet darin den Dialog des Systems.
- **Angeheftete Dateien** und **Zuletzt geöffnet** – einige der mit dem Stern angehefteten und der zuletzt geöffneten Dateien. Ein Klick öffnet die Datei. **Alle anzeigen** zeigt sie alle auf der Seite [Zuletzt](/recent).
- **Zuletzt verwendete Zusammenstellungen** – die Zusammenstellungen von [Seiten verwalten](/help/tool-pages-manage), falls schon welche verwendet wurden.
- **Arbeitsbereiche** und **Angeheftete Orte** am Rand, siehe [Arbeitsbereiche und Sitzungen](/help/workspaces).

## Ziehen und Ablegen {#drag-and-drop}

PDF-Dateien aus dem Dateimanager lassen sich überall auf dem Fenster von PDF4QT ablegen; die Ablageflächen sind beim Ziehen hervorgehoben. Jede Datei öffnet sich in einem eigenen Tab, höchstens 100 Dateien auf einmal.

Eine Datei wird angenommen, wenn ihr Name mit *.pdf* endet oder ihr Inhalt ein PDF-Dokument ist. Ordner, andere Dateien und Dateien auf einem anderen Computer (eine Internetadresse oder ein Netzlaufwerk) werden so nicht geöffnet; PDF4QT listet sie in der Meldung *Einiges wurde nicht geöffnet* auf. Um ein PDF von einem Netzlaufwerk zu öffnen, **Dateien durchsuchen…** verwenden.

## Aus dem Dateimanager {#from-the-file-manager}

Wird eine PDF-Datei aus dem Dateimanager des Systems mit PDF4QT geöffnet und PDF4QT läuft schon, öffnet sich die Datei als neuer Tab im laufenden Fenster, und dieses kommt nach vorne. Ein mit `--config` gestartetes Fenster erhält nur die Dateien von Starts mit demselben Ordner.

> [!TIP] PDF-Dateien immer mit PDF4QT öffnen
> Welches Programm eine Datei beim Doppelklick öffnet, ist eine Einstellung des Systems. Unter Windows mit der rechten Maustaste auf eine PDF-Datei klicken, **Öffnen mit** und dann eine andere App wählen und dort PDF4QT auswählen.

## Von der Kommandozeile {#from-the-command-line}

```
PDF4QT [file…] [--page <n>] [--compare <original> <revised>] [--portable] [--new-window]
       [--config <folder>] [--help] [--version]
```

| Option | Bedeutung |
| --- | --- |
| `file…` | Zu öffnende Dateien (höchstens 500); relative Pfade gelten ab dem aktuellen Ordner |
| `--page <n>` oder `--page=<n>` | Die Dateien auf der physischen Seite `n` öffnen (die erste Seite ist 1); eine Seite ausserhalb des Bereichs wird ignoriert |
| `--compare <original> <revised>` | Zwei Dateien im Werkzeug [Vergleichen](/help/tool-review-compare) vergleichen; sie werden nicht als Dokumente geöffnet |
| `--portable` | Nichts auf die Festplatte schreiben, siehe [Portabler Modus](/help/portable-mode) |
| `--new-window` | Ein separates Fenster starten, das die Dateien anderer Starts nicht erhält |
| `--config <folder>`, `--config=<folder>` oder `-c <folder>` | Die Einstellungen, den Verlauf und die Protokolle in diesem Ordner aufbewahren, siehe [Anderer Ordner für die Daten](/help/data-storage#another-folder-for-the-data) |
| `--help`, `-h` oder `-?` | Die Optionen der Kommandozeile anzeigen und beenden |
| `--version` oder `-v` | Die Version von PDF4QT anzeigen und beenden |
| `--` | Alles danach ist eine Datei, auch ein Name, der mit `-` beginnt |

Eine fehlende Datei oder ein ungültiges Argument hält PDF4QT nie auf: Das Fenster, das die Dateien öffnet, listet sie in einer Meldung auf. Nur ein Ordner von `--config`, der sich nicht verwenden lässt, verhindert den Start: PDF4QT sagt, warum, und startet nicht. So werden die normalen Einstellungen nie aus Versehen verwendet.

Die Antwort auf `--help` und `--version` erscheint in der Kommandozeile und lässt sich auch in eine Datei oder an ein anderes Programm leiten (`PDF4QT --version > version.txt`). Unter Windows wartet die Kommandozeile nicht auf PDF4QT, der Text kann also erst nach der nächsten Eingabeaufforderung erscheinen; **Enter** drücken, um eine neue zu erhalten. Über eine Verknüpfung gestartet, zeigt PDF4QT den Text in einem Fenster.

## Während ein Dokument öffnet {#while-a-document-opens}

Der Tab eines Dokuments erscheint sofort, die Datei wird im Hintergrund gelesen: Der Tab zeigt *Wird geöffnet…* und bei einer grossen Datei den Fortschritt. Das Öffnen lässt sich nicht anhalten, der Tab lässt sich aber inzwischen schliessen. Solange ein Dialog von PDF4QT offen ist, warten die Dateien; sie öffnen sich, sobald er geschlossen ist.

## Auf welcher Seite ein Dokument öffnet {#the-page-where-a-document-opens}

Ein Dokument öffnet sich auf der angegebenen Seite (`--page` der Kommandozeile). Ohne Angabe öffnet es sich dort, wo es zuletzt verlassen wurde, solange es in der Liste [Zuletzt geöffnet](/help/recent-files) steht; die Liste zeigt die Seite als *Seite 12 von 24*. Ein Dokument eines [Arbeitsbereichs](/help/workspaces), das nicht in der Liste steht, öffnet sich auf der im Arbeitsbereich gespeicherten Seite.

## Dokumente mit Passwortschutz {#documents-protected-by-a-password}

Ein Dokument, das ein Passwort braucht, zeigt statt seiner Seiten die Anzeige **Dieses Dokument ist geschützt**.

1. Das Passwort eintippen. Der Knopf mit dem Auge zeigt die Eingabe an.
2. **Enter** drücken oder auf **Dokument öffnen** klicken.
3. Ein falsches Passwort wird gelöscht, und es erscheint *Falsches Passwort. Prüfen und erneut versuchen.* Dann **Caps Lock** und die Sprache der Tastatur kontrollieren. Ohne Passwort kann PDF4QT das Dokument nicht öffnen; in diesem Fall beim Autor danach fragen.

**Tab schliessen** schliesst den Tab. Das Passwort bleibt nur im Arbeitsspeicher des Tabs (das automatische Neuladen der Datei verwendet es wieder) und wird nirgends gespeichert. Um es nicht jedes Mal eintippen zu müssen, [Passwort entfernen](/help/tool-protect-unlock) verwenden.

Ein Dokument, das nur mit einem Besitzerpasswort verschlüsselt ist, öffnet sich ohne Rückfrage; sein Tab zeigt das Passwort-Symbol. Der Autor kann Drucken, Kopieren oder Änderungen einschränken, siehe [Eingeschränkte Dokumente und das Besitzerpasswort](/help/document-properties#restricted-documents-and-the-owner-password).

### Nur die Anhänge sind verschlüsselt {#only-the-attachments-are-encrypted}

Bei manchen Dokumenten gibt es zusätzlich **Ohne Anhänge öffnen**. Dort sind nur die angehängten Dateien verschlüsselt, die Seiten sind also ohne Passwort lesbar. Das Dokument öffnet sich gesperrt: Die Anhänge bleiben verschlüsselt, und nichts lässt sich ändern oder speichern. Um später an die Anhänge zu kommen, in der Seitenleiste den Bereich **Anhänge** öffnen und auf **Passwort eingeben…** klicken; das Dokument öffnet sich neu mit seinen Anhängen und ist entsperrt.

## Dateien, die sich nicht öffnen lassen {#files-that-cannot-be-opened}

Dateien, die sich nicht öffnen lassen, stehen zusammen in einer Meldung *N Dateien konnten nicht geöffnet werden*, ebenso die nicht verwendeten Optionen der Kommandozeile. Lässt sich eine andere Datei derselben Anfrage öffnen, erscheint sie wie gewohnt in ihrem Tab. **Details kopieren** kopiert die Liste als Text.

| Grund | Abhilfe |
| --- | --- |
| Datei nicht gefunden | Die Datei wurde verschoben, umbenannt oder gelöscht. Mit **Dateien durchsuchen…** danach suchen |
| Ein Ordner, keine Datei | Stattdessen die Dateien im Ordner öffnen |
| Kein PDF-Dokument | Die Datei hat ein anderes Format. Bilder wandelt [Bilder zu PDF](/help/tool-convert-images-to-pdf) in ein PDF um |
| Die Datei ist leer | Der Download oder das Kopieren wurde nicht fertig. Die Datei neu holen |
| Die Datei kann nicht gelesen werden | Ein anderes Programm blockiert die Datei, oder die Leseberechtigung fehlt |
| Zu viele Tabs | Einige Tabs schliessen und die Datei nochmals öffnen |

Jeder andere Grund bedeutet meistens, dass die Datei zu stark beschädigt ist, um sie zu reparieren; dann die Datei neu von der Quelle holen. Kann PDF4QT eine Datei reparieren, öffnet sie sich mit einer Leiste, die darauf hinweist, siehe [Beschädigte Dateien](/help/save-and-print#damaged-files).

## Gesperrte Dokumente {#locked-documents}

Ein gesperrtes Dokument lässt sich nicht versehentlich ändern: Sein Tab zeigt ein Schloss, und die Befehle, die das Dokument ändern, sind grau. Um ein Dokument zu sperren, im Bereich **Datei** **Dokument sperren** wählen. Um es wieder zu ändern, im Tab auf das Schloss klicken:

- **Entsperren** erlaubt Änderungen an dieser Datei.
- **Kopie bearbeiten** öffnet einen neuen Tab mit einer Kopie des Dokuments, die noch nicht als Datei gespeichert ist; das Original bleibt gesperrt.

Die Sperre wird zur Datei gemerkt, das Dokument ist also beim nächsten Öffnen wieder gesperrt (solange die Datei in der Liste «Zuletzt geöffnet» steht). Das schützt vor eigenen Fehlern, nicht vor anderen Personen – dafür [Mit Passwort schützen](/help/tool-protect-password) verwenden.
