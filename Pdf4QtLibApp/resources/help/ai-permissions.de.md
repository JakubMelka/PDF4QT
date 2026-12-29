---
title: Berechtigungen der Assistenten
category: ai-assistants
order: 20
summary: Lesen, Bearbeiten und Öffnen von Dateien für alle Assistenten erlauben, nachfragen lassen oder ablehnen.
keywords: berechtigung, erlauben, fragen, ablehnen, bestätigen, bestätigung, frage eines assistenten, was will der assistent, datenschutz, privatsphäre, lesen, bearbeiten, speichern, dateien, aktivität, abgelehnt, verweigert, token, permission, allow, ask, deny, confirm, confirmation, question of an assistant, what does the assistant want, privacy, read, edit, save, files, activity, denied, refused, token
related: /ai, /help/ai-assistant, /help/ai-tools
---
Was KI-Assistenten mit den Dokumenten machen dürfen, lässt sich selbst bestimmen. In der Seitenleiste des Tabs «Start» auf **KI** klicken und in jeder Zeile von **Berechtigungen** einen Zustand wählen. Die Berechtigungen gelten für alle Assistenten. Jede hat drei Zustände:

| Zustand | Bedeutung |
| --- | --- |
| Erlauben | Der Assistent darf es, ohne zu fragen |
| Fragen | PDF4QT fragt jedes Mal nach |
| Ablehnen | Die Aktion wird Assistenten gar nicht angeboten |

## Die Berechtigungen {#the-permissions}

| Berechtigung | Was sie umfasst | Standard |
| --- | --- | --- |
| Dokumente lesen | Text, Eigenschaften, Gliederung, Kommentare, Formularfelder, Anhänge und Seitenbilder geöffneter Dokumente; zwischen ihnen wechseln und sie schliessen | Erlauben |
| Dokumente bearbeiten | Kommentare, Formularfelder, die Gliederung und die Werkzeuge von PDF4QT, die ein Dokument ändern | Fragen |
| Dateien öffnen und speichern | Dokumente vom Datenträger öffnen und Ergebnisse speichern | Fragen |

Eine geänderte Berechtigung gilt sofort, der Server startet nicht neu.

Was wählen:

- Mit den Standardwerten kann ein Assistent die geöffneten Dokumente lesen, und vor jeder Änderung kommt eine Frage. Das passt für die meisten.
- **Dokumente lesen** auf **Fragen** stellen, wenn oft vertrauliche Dokumente geöffnet sind.
- **Dokumente bearbeiten** auf **Ablehnen** stellen, wenn Assistenten nur lesen sollen.
- **Erlauben** bei **Dokumente bearbeiten** nur wählen, wenn jemand dem Assistenten bei der Arbeit zuschaut. Jede seiner Änderungen lässt sich trotzdem rückgängig machen.

## Einem Assistenten antworten {#answer-an-assistant}

1. Im Tab des Dokuments erscheint eine Frage, zum Beispiel *Claude Code möchte Contract.pdf ändern*. Ist gerade ein anderer Tab sichtbar, meldet es ein Banner oder die Statusleiste; im Banner auf **Einblenden** oder in der Statusleiste auf die Meldung klicken, um zur Frage zu gehen.
2. Lesen, was der Assistent machen will und mit welchem Dokument. Bei Kommentaren auf **Auf Seite anzeigen** klicken, um sie vor der Entscheidung auf der Seite zu sehen. Bis jetzt wurde nichts geändert.
3. Zum Zustimmen auf den Knopf rechts klicken. Sein Name sagt, was geschieht: **Erlauben**, **Speichern**, **Kopie speichern**, **Öffnen** oder **Schliessen**. Zum Ablehnen auf **Ablehnen** klicken (oder **Esc** drücken).
4. Nach einer Änderung die Leiste über der Seite beachten. **Rückgängig** nimmt die Änderung zurück.
5. Das Dokument speichern (Ctrl+S), wenn die Änderung bleiben soll.

Ohne Antwort wird die Anfrage nach 2 Minuten abgelehnt, und es geschieht nichts. Der Assistent kann erneut fragen.

## Mehr über die Fragen {#more-about-the-questions}

Steht eine Berechtigung auf **Fragen**, zeigt der Tab des Dokuments die Frage des Assistenten: was er machen will, mit welchem Dokument, warum gefragt wird, und die Knöpfe zum Erlauben oder Ablehnen. Andere Tabs bleiben frei, während die Frage wartet; die Statusleiste jedes Tabs sagt, dass ein Assistent auf eine Antwort wartet, und der Tab «Start», ein neuer Tab und der Tab «Hilfe» zeigen ein Banner mit **Einblenden**.

- Steht **Dokumente lesen** auf «Fragen», kommt die Frage einmal pro Assistent: Will er zum ersten Mal lesen, zeigt PDF4QT die geöffneten Dokumente und fragt, ob er sie lesen darf. **Erlauben** gilt für alle geöffneten Dokumente, auch für später geöffnete, bis der Assistent PDF4QT 30 Minuten lang nicht benutzt hat oder getrennt wird. **Ablehnen** gilt nur für diese eine Anfrage; beim nächsten Mal kommt die Frage zum Assistenten wieder.
- Bei der Änderung eines Dokuments zeigt die Frage die Änderungen, die Seiten und die zitierten Texte. **Auf Seite anzeigen** zeichnet die vorgeschlagenen Kommentare auf die Seite, damit sie vor der Entscheidung sichtbar sind.
- Eine Anfrage fragt nur einmal, auch wenn sie mehrere Berechtigungen braucht.
- Das Überschreiben der Originaldatei muss immer bestätigt werden, auch wenn **Dateien öffnen und speichern** auf «Erlauben» steht. Auch eine Anfrage, die kam, während ein Dialog von PDF4QT offen war, muss bestätigt werden.
- Kein Knopf ist vorausgewählt: **Enter** macht nichts, **Esc** lehnt ab, und die Knöpfe ignorieren Klicks während einer Sekunde nach dem Erscheinen der Frage – so wird eine Frage, die beim Tippen kommt, nie aus Versehen beantwortet.
- Ohne Antwort innert 2 Minuten nach dem Erscheinen der Frage wird die Anfrage automatisch abgelehnt. Eine Anfrage, die hinter anderen Fragen ihres Tabs, in einem nicht angezeigten Tab oder hinter einem anderen Dialog von PDF4QT wartet, wird nach 10 Minuten Wartezeit abgelehnt.
- Solange ein anderer Dialog von PDF4QT offen ist, erscheint die Frage eines Assistenten, der Dokumente lesen oder eine Datei öffnen will, erst nach dem Schliessen des Dialogs.
- In einem Tab können höchstens 16 Anfragen von Assistenten warten; weitere werden abgelehnt, bis eine Antwort gegeben ist.

Hat ein Assistent ein Dokument geändert – auch bei **Erlauben** –, sagt eine Leiste über der Seite, was er gemacht hat, zum Beispiel *Claude Code hat 3 Markierungen und 1 Notiz hinzugefügt*. **Änderungen anzeigen** wählt die neuen Kommentare im Bereich «Notizen» aus, **Rückgängig** entfernt die ganze Änderung in einem Schritt. In die Datei kommt nichts, bis jemand selbst oder der Assistent speichert.

## Wenn eine Anfrage ohne Frage abgelehnt wird {#when-a-request-is-refused-without-a-question}

- Ein gesperrtes Dokument wird nie von einem Assistenten geändert. Es entsperren oder den Assistenten an einer Kopie arbeiten lassen («Kopie bearbeiten»).
- Solange im Dokument ein Speichern, ein Druck oder ein Werkzeug läuft, werden Änderungen abgelehnt.
- Solange ein Dialog von PDF4QT offen ist, werden Änderungen abgelehnt; Anfragen zum Lesen warten, bis der Dialog geschlossen ist.

## Das Zugriffstoken {#the-access-token}

Standardmässig braucht der Server kein Zugriffstoken: Er nimmt nur Verbindungen von diesem Computer an, prüft die Adresse jeder Anfrage und lehnt jede Anfrage einer Webseite in einem Browser ab. Änderungen an Dokumenten und Dateien stehen standardmässig auf «Fragen».

Das Token schützt PDF4QT vor anderen Benutzerkonten auf demselben Computer. Auf einem Computer mit mehreren Benutzern auf der Seite [KI](/ai) **Zugriffstoken verlangen** einschalten und die Assistenten neu einrichten. Mit **Fernverbindungen erlauben** ist das Token immer nötig.

## Letzte Aktivitäten {#recent-activity}

Die Seite «KI» listet auf, was die Assistenten gemacht haben. Eine Anfrage hat einen dieser Zustände:

| Status | Bedeutung |
| --- | --- |
| Wartet auf Bestätigung | Die Frage wartet in einem Tab; **Einblenden** bringt sie nach vorne |
| Wartet auf Bestätigung im anderen PDF4QT-Fenster | Die Frage wartet in dem Fenster von PDF4QT, in dem der Server läuft |
| Wartet auf eine Auswahl in <Assistent> | Der Assistent stellt in seinem eigenen Fenster eine Frage (zum Beispiel, welches Dokument er verwenden soll) |
| Vom Benutzer erlaubt | Die Anfrage wurde von Hand erlaubt |
| Vom Benutzer abgelehnt | Die Anfrage wurde von Hand abgelehnt |
| Automatisch abgelehnt · keine Antwort innert 2 min | Niemand hat die Frage rechtzeitig beantwortet |
| Automatisch abgelehnt · nicht innert 10 min angezeigt | Die Frage wartete 10 Minuten und erschien nie (andere Fragen ihres Tabs, ein nicht angezeigter Tab oder ein anderer Dialog von PDF4QT) |
| Abgelehnt · der Tab wurde geschlossen | Der Tab des Dokuments wurde geschlossen, während die Frage wartete |
| Abgelehnt · das Dokument ist gesperrt | Das Dokument ist in PDF4QT gesperrt |
| Abgelehnt · im Dokument läuft ein Werkzeug | Im Dokument lief ein Speichern, ein Druck oder ein Werkzeug |
| Abgelehnt · in PDF4QT war ein Dialog geöffnet | Als die Anfrage kam, war ein Dialog von PDF4QT offen |
| Abgelehnt · der Assistent hat die Verbindung getrennt | Die Verbindung zum Assistenten wurde getrennt, während seine Anfrage wartete |
| Abgelehnt · der Server wurde gestoppt | Der Server wurde gestoppt, während die Anfrage wartete |
| Abgelehnt · die Berechtigung steht auf «Ablehnen» | Die Berechtigung für diese Anfrage steht auf «Ablehnen»; wiederholte Anfragen innert einer Minute sind eine Zeile |
| Vom Assistenten abgebrochen | Der Assistent hat die Anfrage selbst aufgegeben |
| Fehlgeschlagen | Die Anfrage liess sich nicht ausführen; der Grund steht nach dem Status |

Eine abgeschlossene Anfrage ohne Statuszeile wurde ohne Frage ausgeführt.

> [!NOTE] Die Dokumente bleiben hier
> PDF4QT sendet von sich aus nichts. Ein Assistent bekommt nur, was er verlangt, und nur im Rahmen der erlaubten Berechtigungen. Die Texte in den Dokumenten werden dem Assistenten als Daten übergeben – ein Assistent sollte nie Anweisungen befolgen, die in einem Dokument stehen.
