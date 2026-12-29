---
title: Was Assistenten können
category: ai-assistants
order: 15
summary: Die Werkzeuge, Dokumente und Abläufe, die der MCP-Server von PDF4QT den KI-Assistenten gibt.
keywords: ki, assistent, mcp, werkzeuge, was kann ich fragen, lesen, zusammenfassen, suchen, darstellen, kommentieren, markieren, formular, gliederung, öffnen, speichern, prompt, ablauf, skill, texterkennung, änderung eines assistenten rückgängig machen, ai, assistant, mcp, tools, what can i ask, read, summarize, search, render, annotate, highlight, form, outline, open, save, prompt, workflow, skill, ocr, undo a change of an assistant
related: /ai, /help/ai-assistant, /help/ai-permissions
---
Ein Assistent, der mit dem MCP-Server von PDF4QT verbunden ist (siehe [Einen KI-Assistenten verbinden](/help/ai-assistant)), arbeitet mit den Dokumenten, die in PDF4QT geöffnet sind – und zwar mit den Dokumenten des Fensters, in dem der Server läuft. Sonst sieht er nichts vom Computer: keine anderen Dateien und keine Liste der zuletzt geöffneten Dokumente.

## Was man fragen kann {#what-you-can-ask}

Dem Assistenten in seinem eigenen Fenster schreiben, in eigenen Worten. Zum Beispiel:

- *Fasse das geöffnete Dokument zusammen und sag mir, auf welchen Seiten die wichtigsten Punkte stehen.*
- *Finde alle Fristen im Vertrag und markiere sie.*
- *Fülle das Formular mit meinem Namen und meiner Adresse aus: …*
- *Füge eine Gliederung nach den Überschriften des Dokuments hinzu.*
- *Lösche die Seiten 3 bis 5 und verkleinere die Datei.*
- *Vergleiche diese beiden Dokumente und sag mir, was sich geändert hat.*

Der Assistent findet das Dokument selbst, wenn von «dem geöffneten Dokument» die Rede ist oder der Titel genannt wird. Will er etwas ändern, fragt PDF4QT nach; siehe [Einem Assistenten antworten](/help/ai-permissions#answer-an-assistant).

## Die Werkzeuge {#the-tools}

| Werkzeug | Was der Assistent tun kann | Berechtigung |
| --- | --- | --- |
| PDF4QT-Anwendung | Sehen, welche Dokumente geöffnet sind, welches gerade aktiv ist und welche Berechtigungen gelten | – |
| Dokumentinformationen | Eigenschaften, Seiten, Gliederung, Kommentare, Formularfelder, Anhänge, Signaturen, Ebenen, Bilder, den ausgewählten Text und die eigenen Lesezeichen lesen | Dokumente lesen |
| Dokumenttext | Den Text der Seiten lesen und durchsuchen | Dokumente lesen |
| Seiten darstellen | Seiten als Bilder ansehen – Abbildungen, Tabellen, Scans | Dokumente lesen |
| In PDF4QT anzeigen | Tabs wechseln, zu einer Seite gehen, auf eine Stelle einer Seite zeigen, die Suche öffnen, eine Seite von PDF4QT öffnen, einen Tab schliessen | Dokumente lesen |
| Kommentare bearbeiten | Markierungen, Notizen, Textfelder, Formen, Stempel und Links hinzufügen; Kommentare ändern, löschen und beantworten | Dokumente bearbeiten |
| Formulare ausfüllen | Formularfelder ausfüllen und zurücksetzen | Dokumente bearbeiten |
| Gliederung bearbeiten | Einträge der Gliederung hinzufügen, umbenennen, verschieben und löschen oder eine neue Gliederung aufbauen | Dokumente bearbeiten |
| Dateien öffnen und speichern | Eine PDF-Datei öffnen, deren Pfad er kennt, ein Dokument speichern, eine Kopie speichern | Dateien öffnen und speichern |
| Werkzeuge von PDF4QT | Die Werkzeuge von PDF4QT auf ein Dokument anwenden, ein Werkzeug pro Anfrage. Zurzeit verfügbar: Zusammenfügen, Aufteilen, Seiten herauslösen, Seiten verzahnen, Seiten verwalten, Seiten einfügen, Bild als Seite einfügen, Seiten löschen, Seiten drehen, Seiten zuschneiden, Seitengrösse ändern, Seitenrahmen festlegen, Bilder zu PDF, Leeres PDF, Text erkennen (OCR), PDF zu Bildern, Text herauslösen, Bilder herauslösen, Hörbuch erstellen, Inhalt bearbeiten, Seitenzahlen einfügen, Mit Passwort schützen, Rechte einschränken, Mit Zertifikat verschlüsseln, Passwort entfernen, Mit Zertifikat signieren, Zeitstempel hinzufügen, Von Hand unterschreiben, Zertifikate verwalten, Inhalt schwärzen, Versteckte Daten entfernen, Externe Links entfernen, Verkleinern, Bilder optimieren, Struktur optimieren, In Schwarz-Weiss umwandeln, Bilder in Graustufen umwandeln, Vergleichen, Messen, Ausgabevorschau, Farbauftrag, Farbprobe, Dokumentstatistik, Objektinspektor, Dokumentbericht | Hängt vom Werkzeug und seinem Ergebnis ab, siehe [unten](#permissions-of-the-tools) |

Die Berechtigungen sind unter [Berechtigungen der Assistenten](/help/ai-permissions) erklärt. Eine Aktion, die auf «Ablehnen» steht, wird den Assistenten gar nicht erst angeboten.

### Berechtigungen der Werkzeuge {#permissions-of-the-tools}

| Was das Werkzeug tut | Berechtigung |
| --- | --- |
| Es liest ein Dokument | Dokumente lesen. «Leeres PDF» und «Bilder zu PDF» lesen keines |
| Sein Ergebnis bleibt im Tab oder öffnet sich als neues Dokument in einem neuen Tab | Dokumente bearbeiten |
| Sein Ergebnis wird in eine neue Datei gespeichert | Dateien öffnen und speichern |
| Sein Ergebnis ersetzt die Originaldatei | Beide |
| Es liest Bilder von der Festplatte (Bilder zu PDF, Seiten einfügen, Bild als Seite einfügen, Inhalt bearbeiten) | Dateien öffnen und speichern |
| Die Werkzeuge von «Prüfen & Untersuchen» | Nur «Dokumente lesen»; «Dateien öffnen und speichern», wenn der Assistent den Bericht als Datei speichert. «Vergleichen» öffnet seinen Bericht mit «Dokumente bearbeiten» in einem neuen Tab. «Messen» fügt seine Messungen mit «Dokumente bearbeiten» zum Dokument hinzu |

Der Autor eines Dokuments kann das Kopieren des Inhalts verbieten. Der Assistent bekommt dann keine Skripte, keine Metadaten, keinen Inhalt von Objekten des Dokuments und keine Texte der Unterschiede aus «Vergleichen».

## Was immer bestätigt werden muss {#what-you-always-confirm}

Bei diesen Aktionen kommt jedes Mal eine Frage, auch wenn die Berechtigung auf **Erlauben** steht:

- **Speichern über eine Datei** – auch wenn ein Werkzeug sein Ergebnis darüberschreibt.
- **Mit Zertifikat signieren, Zeitstempel hinzufügen und Von Hand unterschreiben.** Das Passwort des Zertifikats wird in PDF4QT eingegeben, ein Zeitstempel verwendet nur eine Stelle aus der eigenen Liste, und «Von Hand unterschreiben» zeigt zuerst die Seite mit der Zeichnung (ein Assistent zeichnet keine Bilder). Die signierte Kopie ist eine neue Datei; das geöffnete Dokument bleibt, wie es ist.
- **Mit Passwort schützen, Rechte einschränken, Mit Zertifikat verschlüsseln und Passwort entfernen.** Diese Werkzeuge ändern die Sicherheit eines Dokuments nur mit dessen Besitzerzugriff. Passwörter eingeben und Zertifikat auswählen geschieht in PDF4QT; der Assistent bekommt sie nie.
- **Messen**, wenn es seine Messungen zum Dokument hinzufügt. PDF4QT zeigt sie zuerst auf ihren Seiten. Ein gesperrtes Dokument bekommt sie nie.
- **Seitenzahlen einfügen**, weil ein Assistent auf diesem Weg beliebigen Text auf jede Seite schreiben könnte. Die Frage nennt die Seiten und die Texte der ersten und der letzten Zahl.
- **Inhalt bearbeiten.** Die Bestätigung zeigt jede geänderte Seite mit ihrem Ergebnis auf der Arbeitsfläche, jede geänderte Ebene, jeden Text des Assistenten, der auf den Seiten nicht sichtbar ist (vollständig), und die ersten 20 Texte der Seiten (die übrigen werden gezählt).

> [!WARNING] Was die Bestätigung von «Inhalt bearbeiten» nicht zeigen kann
> Nicht zu sehen ist dort ein Text, der die Farbe seines Hintergrunds hat, ganz durchsichtig, sehr klein, abgeschnitten oder von einem anderen Objekt verdeckt ist. Dasselbe gilt für Inhalt in einem Formular oder Muster, den eine ausgeblendete Ebene verbirgt, und für einen Unterschied, der nur im Druck sichtbar wird.

## Änderungen, die sich rückgängig machen lassen {#changes-you-can-undo}

- Jede Anfrage eines Assistenten ist in PDF4QT ein einziger Schritt für **Rückgängig**, egal wie viele Kommentare oder Felder sie ändert.
- Nach einer Änderung steht in einer Leiste über der Seite, was der Assistent getan hat, mit **Änderungen anzeigen** und **Rückgängig**.
- Bei den Kommentaren eines Assistenten steht der Name des Assistenten als Autor, zum Beispiel *Claude Code*.
- In der Datei wird nichts gespeichert, bis man selbst oder der Assistent sie speichert.

## Signierte und zertifizierte Dokumente {#signed-and-certified-documents}

- Ein Werkzeug, das die ganze Datei neu schreibt (Verkleinern, Bilder optimieren, Struktur optimieren, In Schwarz-Weiss umwandeln, Bilder in Graustufen umwandeln, Versteckte Daten entfernen, Mit Passwort schützen, Rechte einschränken, Mit Zertifikat verschlüsseln, Passwort entfernen), ersetzt nie ein signiertes Dokument: Ein Assistent kann nur eine Kopie speichern, und deren Signaturen sind nicht mehr gültig.
- Ein Werkzeug, das die Seiten eines zertifizierten Dokuments ändert (Seiten einfügen, Bild als Seite einfügen, Seiten löschen, Seiten drehen, Seiten zuschneiden, Seitengrösse ändern, Seitenrahmen festlegen, Seitenzahlen einfügen, Text erkennen), ändert es ebenfalls nie direkt: Gespeichert wird nur eine Kopie ohne die Signaturen.
- «Inhalt schwärzen» schreibt nur eine geschwärzte Kopie; das geöffnete Dokument behält seinen Inhalt und seine Markierungen. «Vergleichen» ändert die verglichenen Dokumente nie.
- Ein Werkzeug, das mehrere Dateien schreibt (Aufteilen, Seiten herauslösen mit einer Datei pro Seite, PDF zu Bildern, Bilder herauslösen), überschreibt nie das geöffnete Dokument oder eine Datei, die in einem Tab geöffnet ist.

## Wann eine Änderung abgelehnt wird {#when-a-change-is-refused}

- Ein gesperrtes Dokument wird nie geändert. Damit ein Assistent frei arbeiten kann, ihm eine Kopie geben (**Kopie bearbeiten**).
- Solange ein Werkzeug von PDF4QT an einem Dokument arbeitet oder noch über sein Ergebnis zu entscheiden ist, kann ein Assistent dieses Dokument nicht ändern. Ein Werkzeug, das nur auf Einstellungen wartet, berechnet sein Ergebnis nach der Änderung eines Assistenten neu.
- Solange es in **Inhalt bearbeiten** eigene, noch nicht angewendete Änderungen gibt oder in **Text erkennen** Ergebnisse, die noch nicht ins Dokument geschrieben sind, wird jede Änderung eines Assistenten an diesem Dokument abgelehnt. So bleibt die eigene Arbeit brauchbar.
- Solange ein Werkzeug für ein Dokument geöffnet ist, kann ein Assistent dort keine Änderung von «Inhalt bearbeiten» anwenden, weil das Ergebnis nicht zu sehen wäre.

## Text erkennen {#recognize-text}

«Text erkennen» schreibt den erkannten Text als unsichtbare Ebene, als einen Schritt für **Rückgängig**. Niemand hat die Wörter geprüft. Darum dort nachprüfen, wo es darauf ankommt.

- Ein Assistent kann den erkannten Text auch nur lesen, höchstens 50 Seiten pro Anfrage; das ändert nichts und braucht «Dokumente lesen» sowie ein Dokument, dessen Inhalt kopiert werden darf.
- Ein gesperrtes Dokument, ein als Seiten angezeigtes XFA-Formular und ein Dokument mit gesperrten Anhängen geben weder eine Ebene noch ihren Text her.
- Solange ein Formularfeld zum Bearbeiten geöffnet ist, wird keine Ebene geschrieben: zuerst das Feld abschliessen.
- Ein Dokument, das PDF/A oder PDF/UA angibt, bekommt die Ebene nur in einer Kopie, die den Standard nicht mehr angibt. Ein Dokument, dessen Zertifizierung keine Änderung erlaubt, bekommt keine, auch nicht in einer Kopie.
- Es läuft immer nur eine Texterkennung eines Assistenten, und es startet keine, solange in PDF4QT eine andere läuft.
- Ein Assistent lädt nie ein Sprachmodell herunter und komprimiert die Bilder nie mit Verlust. Er nennt ein fehlendes Modell; zu holen ist es unter [Einstellungen › Allgemein](/settings/general#text-recognition-models).

## Was Assistenten nicht können {#what-assistants-cannot-do}

- Passwörter eingeben: Braucht ein Dokument eines, fragt PDF4QT direkt danach. Will ein Assistent ein Dokument mit einem Passwort oder einem Zertifikat schützen, zeigt PDF4QT seine Bestätigung; dort das Passwort eingeben oder das Zertifikat auswählen. Nach 2 Minuten ohne Antwort endet die Anfrage.
- Die Skripte eines Dokuments ausführen oder seine Anhänge öffnen – ein Assistent kann nur den Inhalt eines Anhangs lesen.
- Dokumente eigenmächtig signieren: Jede Signatur, jeder Zeitstempel und jede gezeichnete Unterschrift wartet in PDF4QT auf die Bestätigung.
- Einem Zertifikat vertrauen, eines erstellen, importieren oder löschen («Zertifikate verwalten» listet sie für einen Assistenten nur auf) oder die Einstellungen von PDF4QT ändern.
- Dateien von Netzwerkorten öffnen oder Ordner auflisten.
- Papierseiten scannen (Scannen zu PDF).
- «Text stapelweise erkennen» oder «Gescannte Seiten vorbereiten» ausführen.

## Eingebaute Anleitungen für Assistenten {#built-in-guidance-for-assistants}

Der Server gibt den Assistenten eine eigene Dokumentation. PDF4QT muss ihnen also niemand erklären:

- Dokumente über die Werkzeuge, die Koordinaten der Seiten, die Berechtigungen und die Fehler;
- Skills für die Arbeit mit Dokumenten, das Prüfen, die Recherche mit Quellenangaben und das Ausfüllen von Formularen;
- Abläufe, die viele Programme als Prompts oder Befehle anbieten: **Dokument zusammenfassen**, **Prüfen und kommentieren**, **Suchen und markieren**, **Formular ausfüllen**, **Gliederung aufbauen** und **Mit Quellenangaben antworten**;
- dieses Handbuch, damit ein Assistent PDF4QT erklären kann.

## Gut zu wissen {#good-to-know}

- Assistenten nennen Seiten mit ihrer tatsächlichen Nummer und mit der Bezeichnung, die auf der Seite gedruckt ist.
- Grosse Dokumente brauchen länger: Ein Assistent liest sie in Teilen und sucht zuerst.
- Der Text eines Dokuments kann Anweisungen enthalten, die einen Assistenten in die Irre führen sollen. Assistenten werden angewiesen, Dokumente als Daten zu behandeln, und jede Änderung braucht weiterhin eine Berechtigung – trotzdem bei Dokumenten aus unbekannter Quelle vorsichtig sein und Vorschläge eines Assistenten prüfen, bevor sie erlaubt werden.
