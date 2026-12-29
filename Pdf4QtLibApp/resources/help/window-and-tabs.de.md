---
title: Fenster und Tabs
category: getting-started
order: 20
summary: Tabs in der Titelleiste, neuer Tab, Menü und Liste der Tabs, Tabs schliessen, wieder öffnen und umordnen, beenden und weitere Fenster.
keywords: tab, fenster, titelleiste, neuer tab, schliessen, dokument schliessen, andere schliessen, alle schliessen, geschlossenen tab wieder öffnen, tab-menü, rechte maustaste, mittlere maustaste, liste der tabs, offene tabs, gehe zu tab, umordnen, reihenfolge, instanz, zweites fenster, zwei fenster, dokumente nebeneinander, neues fenster, maximieren, beenden, alle speichern, dateien ablegen, window, title bar, new tab, close, close document, close others, close all, reopen closed tab, tab menu, right button, middle button, list of tabs, open tabs, go to tab, reorder, instance, second window, two windows, documents side by side, new window, maximize, quit, exit, save all, drop files
related: /help/keyboard-shortcuts, /help/open-documents
---
Das Fenster von PDF4QT hat keine Titelleiste des Systems. In der oberen Leiste sind die Tabs, der Knopf für einen neuen Tab und die Knöpfe des Fensters, wie in einem Webbrowser.

## Tabs {#tabs}

- **Start** ist der erste Tab. Er hat die Seitenleiste mit den Seiten des Programms und lässt sich nicht schliessen.
- Jedes Dokument hat einen eigenen Tab mit dem Namen der Datei. Ein Schloss zeigt ein gegen Änderungen gesperrtes Dokument, ein Punkt zeigt nicht gespeicherte Änderungen, und ein passwortgeschütztes Dokument hat das Passwort-Symbol.
- Der Knopf **+** (oder **Ctrl+T**) öffnet einen Tab **Neuer Tab** mit der Seite «Öffnen». Wird darin eine Datei geöffnet, wird er zum Tab des Dokuments.
- Auf einen Tab klicken, um zu ihm zu wechseln. **Ctrl+Tab** und **Ctrl+Shift+Tab** wechseln zum nächsten und zum vorherigen Tab.
- Den Mauszeiger über den Tab eines Dokuments halten, um den ganzen Pfad der Datei zu lesen.
- Einen Tab ziehen, um die Reihenfolge der Tabs zu ändern.
- Der Knopf **×** des Tabs, ein Klick mit der mittleren Maustaste auf den Tab oder **Ctrl+W** schliesst ihn. **Dokument schliessen** im Bereich **Datei** macht dasselbe.
- **Ctrl+Shift+T** öffnet den zuletzt geschlossenen Tab wieder, siehe [Geschlossenen Tab wieder öffnen](#reopen-a-closed-tab).
- Einige Werkzeuge, zum Beispiel «Zusammenfügen», öffnen sich in einem eigenen Tab, siehe [Werkzeuge finden und verwenden](/help/tools#tools-with-their-own-tab).
- Ein Fenster hat höchstens 200 Tabs. Sind es mehr, wird eine Datei nicht geöffnet, und die Meldung sagt *Zu viele Tabs*: einige davon schliessen.

### Viele offene Tabs {#many-open-tabs}

Der Knopf **Offene Tabs** (der kleine Pfeil links von **Minimieren**, unter macOS am rechten Ende der oberen Leiste) listet alle offenen Tabs in ihrer Reihenfolge auf. Einen wählen, um zu ihm zu wechseln, oder den Anfang seines Namens tippen und **Enter** drücken. Die Liste kennzeichnet den aktuellen Tab und nicht gespeicherte Änderungen; haben zwei Dateien denselben Namen, zeigt sie auch ihre Ordner.

### Das Menü der Tabs {#the-menu-of-the-tabs}

Mit der rechten Maustaste auf einen Tab klicken (oder **Shift+F10** drücken, wenn die Tabs den Tastaturfokus haben). Das Menü gilt für den angeklickten Tab und wechselt nicht zu ihm:

- **Schliessen** schliesst diesen Tab, **Andere schliessen** alle anderen, **Tabs rechts schliessen** die danach.
- **Alle gespeicherten schliessen** schliesst die Tabs ohne nicht gespeicherte Änderungen. Es fragt nichts: Ein Tab mit nicht gespeicherter Arbeit oder mit einem laufenden Vorgang bleibt offen.
- **Geschlossenen Tab wieder öffnen** und **Gehe zu Tab** mit der Liste aller Tabs.
- **Im Ordner anzeigen** und **Pfad kopieren** gelten für die Datei des Dokuments.
- **Als Arbeitsbereich speichern…** speichert die offenen Dokumente als [Arbeitsbereich](/help/workspaces).

Ein Klick mit der rechten Maustaste auf die freie Fläche der oberen Leiste bietet **Neuer Tab**, **Alle schliessen** und die Befehle für alle Tabs an. **Start** bleibt immer offen.

### Geschlossenen Tab wieder öffnen {#reopen-a-closed-tab}

**Ctrl+Shift+T** öffnet den zuletzt geschlossenen Tab wieder: ein Dokument auf der zuletzt gezeigten Seite, dieses Handbuch beim letzten Thema, beides an der früheren Stelle. Nochmals drücken für den davor geschlossenen Tab. PDF4QT merkt sich die letzten 20 geschlossenen Tabs des Fensters, bis das Fenster geschlossen wird; Werkzeuge und Dokumente, die nie als Datei gespeichert wurden, merkt es sich nicht.

### Der Tab «Hilfe» {#the-help-tab}

**F1** öffnet dieses Handbuch in einem eigenen Tab, beim Thema der gerade gezeigten Seite oder des Werkzeugs. **Handbuch** auf der Seite «Start» öffnet es auch. Ein Fenster hat höchstens einen Tab «Hilfe»: Das nächste Thema öffnet sich im selben Tab, und **Alt+Links** und **Alt+Rechts** wechseln zwischen den dort gelesenen Themen. Links aus dem Handbuch zu anderen Seiten öffnen diese im Tab «Start».

## Dateien auf dem Fenster ablegen {#drop-files-on-the-window}

PDF-Dateien aus dem Dateimanager irgendwo auf dem Fenster ablegen: Jede öffnet sich in einem eigenen Tab (höchstens 100 Dateien auf einmal). Eine Zusammenstellung von [Seiten verwalten](/help/tool-pages-manage) (`.pdfasm`) öffnet sich in «Seiten verwalten»; ist sie schon offen, wechselt PDF4QT zu ihrem Tab. Ein Projekt von [Text erkennen](/help/tool-convert-ocr) (`.ocrproj`) öffnet sein PDF mit dem Werkzeug. Geöffnet werden nur PDF-Dateien, Zusammenstellungen und Projekte auf diesem Computer; Ordner, andere Dateien und Dateien anderer Computer werden ausgelassen und in einer Meldung aufgelistet.

## Tab schliessen und beenden {#closing-a-tab-and-quitting}

- Ein Dokument mit nicht gespeicherten Änderungen fragt beim Schliessen seines Tabs **Änderungen an … speichern?**: **Speichern** speichert die Datei und schliesst den Tab, **Nicht speichern** schliesst ihn ohne die Änderungen, **Abbrechen** lässt ihn offen.
- Ein Tab, in dem gerade gespeichert, gedruckt oder etwas anderes Längeres ausgeführt wird, fragt, ob der Vorgang gestoppt werden soll: **Abbrechen und schliessen** stoppt den Vorgang und schliesst den Tab, **Weiterlaufen lassen** führt ihn fort. Das Dokument und die Datei bleiben unverändert.
- Ein Tab mit unfertiger Arbeit in einem Werkzeug fragt zuerst nach dieser Arbeit, siehe [Ein Werkzeug verlassen](/help/tools#leave-a-tool).
- Werden mehrere Tabs auf einmal geschlossen, listet eine einzige Frage **Änderungen vor dem Schliessen speichern?** alle betroffenen Dokumente mit nicht gespeicherten Änderungen auf: **Alle speichern** speichert sie und schliesst die Tabs, **Ohne Speichern schliessen** schliesst sie, und die Änderungen gehen verloren, **Abbrechen** schliesst nichts. Auch ein abgebrochenes oder fehlgeschlagenes Speichern schliesst nichts.
- Zum Beenden das Fenster schliessen oder **Ctrl+Q** drücken. Wird ein Dokument gerade gedruckt oder läuft darin ein Werkzeug, kommt zuerst die Frage, ob das gestoppt werden soll: **Abbrechen und beenden** stoppt es, **Weiterlaufen lassen** kehrt zum Fenster zurück. Die Dokumente mit nicht gespeicherten Änderungen stehen in **Änderungen vor dem Beenden speichern?**: **Alle speichern** speichert eines nach dem anderen und beendet PDF4QT (ein abgebrochenes oder fehlgeschlagenes Speichern lässt das Fenster offen), **Ohne Speichern beenden** beendet sofort, und die Änderungen gehen verloren, **Abbrechen** kehrt zum Fenster zurück.
- Die im Fenster offenen Dokumente werden mit ihren Seiten gemerkt, auch wenn PDF4QT unerwartet endet: **Letzte Sitzung wiederherstellen** auf der Seite [Öffnen](/open) öffnet sie wieder, siehe [Arbeitsbereiche und Sitzungen](/help/workspaces).

> [!NOTE] Links in «Neuer Tab»
> Ein Tab «Neuer Tab» zeigt nur die Seite «Öffnen». Jeder andere Link darin (zum Beispiel *Alle anzeigen*) wechselt zum Tab «Start» und öffnet die Seite dort.

## Die Knöpfe des Fensters {#the-buttons-of-the-window}

Unter Windows und Linux sind die Knöpfe **Minimieren**, **Maximieren** und **Schliessen** am rechten Ende der oberen Leiste; unter macOS sind die Knöpfe des Systems links. Auf die freie Fläche der oberen Leiste doppelklicken, um das Fenster zu maximieren oder wiederherzustellen, und daran ziehen, um es zu verschieben. Ein Klick mit der rechten Maustaste öffnet das [Menü der Tabs](#the-menu-of-the-tabs); unter Windows öffnet **Alt+Leertaste** das Menü des Fensters. Unter Windows den Mauszeiger über **Maximieren** halten, um die Andocklayouts des Systems zu sehen.

## Weitere Fenster {#more-windows}

Jedes Fenster von PDF4QT ist ein eigenständig laufendes Programm:

- Für ein zweites Fenster, zum Beispiel um zwei Dokumente nebeneinander zu sehen, PDF4QT nochmals über sein Symbol oder das Startmenü starten.
- Dateien, die aus dem Dateimanager oder von der Kommandozeile geöffnet werden, gehen an das schon laufende Fenster; dort öffnen sie sich als neue Tabs, und das Fenster kommt nach vorne.
- Die Option `--new-window` der Kommandozeile startet ein separates Fenster, das die Dateien anderer Starts nicht erhält.
- Die Option `--config` der Kommandozeile startet ein Fenster mit [einem anderen Ordner für die Daten](/help/data-storage#another-folder-for-the-data). Es teilt nichts mit den Fenstern anderer Ordner.

Alle Fenster mit demselben Datenordner teilen die Einstellungen und den Verlauf, siehe [Wo PDF4QT die Daten aufbewahrt](/help/data-storage).
