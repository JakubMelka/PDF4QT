---
title: Seiten verzahnen
category: tools
order: 15
summary: Die Vorder- und Rückseiten eines beidseitigen Scans zusammenfügen.
keywords: verzahnen, verschachteln, abwechseln, mischen, vorder- und rückseite, gerade und ungerade, duplex-scan, beidseitiger scan, doppelseitig, beide seiten, sortieren, stapel scannen, umgekehrte rückseiten, interleave, alternate, mix, front and back, odd and even, duplex scan, two-sided scan, double sided, both sides, collate, scan of a stack, reversed back sides
related: /tools/pages.interleave, /tools/pages.merge, /help/tools
---
«Seiten verzahnen» setzt ein beidseitiges Dokument zusammen, das mit einem einseitigen Scanner gescannt wurde: Eine Datei enthält alle Vorderseiten, eine andere alle Rückseiten, und das Werkzeug wechselt ihre Seiten ab – vorne 1, hinten 1, vorne 2, hinten 2 und so weiter. Um Dateien hintereinander zu hängen, [Zusammenfügen](/help/tool-pages-merge) verwenden.

### Das Papier scannen {#scan-the-paper}

1. Die Vorderseiten des ganzen Stapels in eine PDF-Datei scannen, zum Beispiel mit [Scannen zu PDF](/help/tool-convert-scan). Hat der Scanner einen Einzug für beide Seiten, dort **Einzug, beidseitig** wählen; dann braucht es dieses Werkzeug nicht.
2. Den ganzen Stapel umdrehen, ohne die Reihenfolge der Blätter zu ändern, und in eine andere PDF-Datei scannen. Der Scanner beginnt jetzt mit der Rückseite des letzten Blatts; das Werkzeug erwartet das.

### Schritt für Schritt {#step-by-step}

1. In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen und auf **Seiten verzahnen** klicken. Oder **Ctrl+K** drücken und *seiten verzahnen* tippen.
2. Unter **Dokumente auswählen** zuerst das geöffnete Dokument mit den Vorderseiten anklicken, dann das mit den Rückseiten, oder die Dateien mit **Dateien hinzufügen…** oder durch Hineinziehen hinzufügen. Das erste ist mit **Vorderseiten** bezeichnet, das zweite mit **Rückseiten**. Auf **Seiten verzahnen mit 2 Dokumenten öffnen** klicken; das Werkzeug öffnet sich in einem eigenen Tab.
3. Links die **Quellen** prüfen. Sind die beiden Dateien vertauscht, auf **Tauschen** klicken. **Ändern…** nimmt stattdessen eine andere Datei oder ein geöffnetes Dokument.
4. In der Mitte die ersten Seiten prüfen (nach einem Klick führen die Pfeiltasten zu einer anderen Seite). Ein blauer Punkt ist eine Vorderseite, ein grüner Punkt eine Rückseite, und der Text nennt die Seite des Scans, zum Beispiel *vorne 1*, *hinten 6*. Beide Seiten eines Blatts müssen nebeneinander liegen. Kommen die Rückseiten in der falschen Reihenfolge, in der Symbolleiste **Rückseiten** ändern.
5. Auf **PDF erstellen** klicken (oder **Ctrl+Enter** drücken).
6. **In neuem Tab öffnen** wählen – das neue Dokument ist noch nicht gespeichert – oder **Als Datei speichern**, siehe [Wählen, was mit dem Ergebnis geschieht](/help/tools#choose-what-to-do-with-the-result). Die beiden Dateien werden nicht geändert.

Die Scans haben keinen durchsuchbaren Text. **Danach weiter mit** im letzten Dialog bietet [Text erkennen](/help/tool-convert-ocr) an, das ihn hinzufügt.

### Die Einstellungen {#the-settings}

| Einstellung | Wirkung | Standard |
| --- | --- | --- |
| **Rückseiten** | **Umgekehrt**: Die Rückseiten wurden vom letzten Blatt zum ersten gescannt, wie nach dem Umdrehen des ganzen Stapels. **Der Reihe nach**: Die Rückseiten haben dieselbe Reihenfolge wie die Vorderseiten | Umgekehrt |
| **Überzählige Seiten** | Was mit Seiten ohne Gegenstück geschieht, wenn eine Datei mehr Seiten hat: **Am Ende** hängt sie hinter die anderen, **Auslassen** verwendet sie nicht | Am Ende |
| **Miniaturen** | Die Grösse der Seiten in der Vorschau | Klein |

Ein Beispiel mit drei Blättern:

| Rückseiten | Reihenfolge im Ergebnis |
| --- | --- |
| **Umgekehrt** | vorne 1, hinten 3, vorne 2, hinten 2, vorne 3, hinten 1 |
| **Der Reihe nach** | vorne 1, hinten 1, vorne 2, hinten 2, vorne 3, hinten 3 |

Bei **Umgekehrt** ist *hinten 3* die dritte Seite der zweiten Datei: die Rückseite des ersten Blatts.

### Was mit den Dateien geschieht {#what-happens-to-the-files}

- Die Seiten werden unverändert kopiert; die Bilder werden nicht erneut komprimiert.
- Lesezeichen der Scans bleiben nicht erhalten, und das Ergebnis sagt es.
- Das Ergebnis ist nicht mit einem Passwort geschützt.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| *2 Vorderseiten haben keine Rückseite* oder Ähnliches | Die Dateien haben verschieden viele Seiten. Meist hat der Scanner zwei Blätter auf einmal eingezogen: die Scans prüfen und die fehlende Seite nochmals scannen. Haben die letzten Blätter nur eine Seite, ist alles in Ordnung |
| *«Seiten verzahnen» braucht PDF-Dateien* | Ein Bild lässt sich hier nicht verwenden. Zuerst mit [Bilder zu PDF](/help/tool-convert-images-to-pdf) aus den Bildern ein PDF machen |
| **PDF erstellen** ist grau | Das Werkzeug braucht zwei PDF-Dateien, die es lesen kann. **Quellen** sagt, was mit einer Datei nicht stimmt |
| Eine Datei ist mit einem Passwort geschützt | In ihrer Zeile unter **Quellen** auf **Passwort eingeben…** klicken |
| Eine Datei erlaubt Drucken, Kopieren oder Ändern nicht | Das Ergebnis würde die Einschränkung nicht behalten. In ihrer Zeile auf **Besitzerpasswort eingeben…** klicken |
| Eine Frage beim Verlassen des Werkzeugs | Die Dateien wurden im Werkzeug geändert. **Weiter verschränken** führt zurück zum Werkzeug, **Liste verwerfen** schliesst es; die Dateien bleiben, wie sie sind |

Mehrere Scans oder ein Scan mit Blättern in anderer Reihenfolge lassen sich in [Seiten verwalten](/help/tool-pages-manage) zusammensetzen: Auch dort gibt es im Menü **Gruppieren** den Befehl **Zwei Dateien abwechseln**.
