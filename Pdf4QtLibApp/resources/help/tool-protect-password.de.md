---
title: Mit Passwort schützen
category: tools
order: 51
summary: Zum Öffnen des Dokuments ein Passwort verlangen.
keywords: passwort, kennwort, schützen, pdf sperren, passwort setzen, passwort ändern, neues passwort, passwort vergessen, passwort verloren, verschlüsseln, verschlüsselung, aes, rc4, passwort zum öffnen, besitzerpasswort, benutzerpasswort, passwortstärke, anhänge, anhänge verschlüsseln, password, protect, lock a pdf, set a password, change the password, new password, forgotten password, lost password, encrypt, encryption, open password, owner password, user password, password strength, attachments, encrypt attachments
related: /tools/protect.password, /tools/protect.permissions, /tools/protect.unlock, /help/tool-protect-certificate-encrypt, /help/tools
---
«Mit Passwort schützen» verschlüsselt das Dokument. Nur wer das Passwort kennt, kann es öffnen und lesen. Gedacht für vertrauliche Dokumente, zum Beispiel vor dem Versand per E-Mail.

Sollen alle das Dokument lesen, aber nicht drucken, kopieren oder ändern können, [Rechte einschränken](/help/tool-protect-permissions) verwenden. Um ein Passwort wegzunehmen, [Passwort entfernen](/help/tool-protect-unlock) verwenden.

> [!WARNING] Ein verlorenes Passwort lässt sich nicht wiederherstellen
> PDF4QT speichert das Passwort nirgends und kann das Dokument ohne Passwort nicht öffnen. Das Passwort an einem sicheren Ort aufschreiben, bevor das Dokument geschlossen wird.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Mit Passwort schützen** wählen. Oder **Ctrl+K** drücken, *passwort* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. In der Karte **Passwort zum Öffnen** das Passwort eintippen, dann nochmals unter **Passwort wiederholen**. Das Auge am Ende des Felds zeigt die Eingabe.
3. **Passwort zum Öffnen auch für den Besitzerzugriff verwenden** angehakt lassen. Das Häkchen nur entfernen, wenn jemand das Dokument öffnen, aber seinen Schutz nicht ändern können soll, siehe [Zwei Passwörter](#two-passwords).
4. Rechts den Bereich **Nach dem Schützen** ansehen: Er sagt, wie das Ergebnis geschützt sein wird. Die Standardwerte passen für die meisten Dokumente.
5. Auf **Dokument schützen** klicken (oder **Ctrl+Enter** drücken).
6. Wählen, was mit dem Ergebnis geschieht, siehe [unten](#save-the-protected-document), und bestätigen.
7. Dokument schliessen, die geschützte Datei öffnen und das Passwort eingeben. So ist sicher, dass das Passwort richtig getippt wurde.

Das Passwort auf einem anderen Weg als die Datei übermitteln, zum Beispiel per Telefon. Wer beides in einer E-Mail erhält, kann das Dokument öffnen.

### Das geschützte Dokument speichern {#save-the-protected-document}

| Auswahl | Was danach vorhanden ist |
| --- | --- |
| **Als Kopie speichern** (empfohlen) | Eine neue geschützte Datei; ihr Name endet mit *_protected*. **Die Originaldatei bleibt ohne Passwort** – löschen oder dort aufbewahren, wo sie sonst niemand lesen kann |
| **Originaldatei überschreiben** | Nur die geschützte Datei. Sicherstellen, dass das Passwort bekannt ist |
| **In diesem Tab behalten** | Das Dokument im Tab ist geschützt, seine Datei aber erst nach dem **Speichern**. **Rückgängig** nimmt den Schutz zurück |

### Zwei Passwörter {#two-passwords}

- Das **Passwort zum Öffnen** wird bei jedem Öffnen des Dokuments verlangt.
- Das **Besitzerpasswort** braucht es, um den Schutz später zu ändern oder zu entfernen.

Standardmässig ist das Passwort zum Öffnen auch das Besitzerpasswort. Wer das Dokument öffnen kann, kann also auch seinen Schutz entfernen. Um das für sich zu behalten, das Häkchen bei **Passwort zum Öffnen auch für den Besitzerzugriff verwenden** entfernen, ein **Besitzerpasswort** eintippen und wiederholen. Es soll sich vom Passwort zum Öffnen unterscheiden.

Schränkt das Dokument bereits das Drucken, Kopieren oder Ändern ein, bleiben diese Einschränkungen erhalten. Dann braucht es ein eigenes Besitzerpasswort: Das Kästchen ist nicht angehakt und grau, und der Text darunter sagt, warum.

### Ein gutes Passwort wählen {#choose-a-good-password}

Die Zeile **Passwortstärke** schätzt, wie schwer das Passwort zu erraten ist, von *Sehr schwach* bis *Sehr stark*. Die Zeichen darunter werden grün bei 12 oder mehr Zeichen, bei Klein- und Grossbuchstaben, bei Ziffern und bei Sonderzeichen. Ein längeres Passwort ist besser als ein kompliziertes kurzes. Ein schwaches Passwort ist erlaubt, das Werkzeug warnt nur.

### Einstellungen {#settings}

Beide Einstellungen sind in der Symbolleiste. PDF4QT merkt sich die zuletzt verwendeten Werte, aber nie ein Passwort.

| Algorithmus | Wann verwenden |
| --- | --- |
| **AES 256 Bit** | Der Standard. Sehr stark, lässt sich in allen aktuellen PDF-Programmen öffnen |
| **AES 128 Bit** | Nur, wenn der Empfänger ein PDF-Programm von vor 2010 hat |
| **RC4 128 Bit** | Schwach, lässt sich knacken. Nur für sehr alte Programme |

Bei AES 128 Bit und RC4 128 Bit zählen nur die ersten 32 Zeichen des Passworts, und nur einfache lateinische und wenige Buchstaben mit Akzent sind erlaubt. Das Werkzeug sagt, welche Zeichen es nicht verwenden kann.

| Verschlüsseln | Was geschützt ist |
| --- | --- |
| **Alles** | Der Standard. Das ganze Dokument |
| **Alles ausser Metadaten** | Das ganze Dokument ohne seine XMP-Metadaten (Angaben für Suchprogramme, etwa Titel und Autor). Diese kann jeder ohne Passwort lesen |
| **Nur Dateianhänge** | Nur die angehängten Dateien. **Die Seiten kann jeder lesen.** Ohne Anhänge ist nichts geschützt, und das Ergebnis meldet das |

### Das Passwort ändern {#change-the-password}

1. Dokument mit dem jetzigen Passwort öffnen und «Mit Passwort schützen» öffnen.
2. Erscheint der Dialog **Besitzerpasswort erforderlich**, das Besitzerpasswort eingeben. Das Passwort zum Öffnen genügt nicht, wenn sich die beiden unterscheiden.
3. Das neue Passwort eintippen und wie oben weitermachen. Es ersetzt das alte, auch wenn das Dokument mit einem Zertifikat verschlüsselt war.

### Ein Dokument mit verschlüsselten Anhängen öffnen {#open-a-document-whose-attachments-are-encrypted}

Ein mit **Nur Dateianhänge** geschütztes Dokument fragt in PDF4QT beim Öffnen nach dem Passwort. Ist es nicht bekannt, auf **Ohne Anhänge öffnen** klicken: Die Seiten sind lesbar, aber das Dokument ist gesperrt und lässt sich weder ändern noch speichern. Um es später zu entsperren, den Bereich **Anhänge** öffnen und auf **Passwort eingeben** klicken.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die ganze Datei wird neu geschrieben. Seiten, Kommentare und Formulare bleiben, wie sie sind.
- Eine digitale Signatur übersteht die Verschlüsselung nicht. Ein signiertes Dokument lässt sich darum nur als Kopie speichern, und die Signaturen der Kopie sind ungültig. Braucht es beides, zuerst das Dokument schützen und danach [signieren](/help/tool-protect-sign).
- Ein als PDF/A (das Format für Archive) deklariertes Dokument verliert diese Deklaration, weil PDF/A keine Verschlüsselung erlaubt. Eine Deklaration als PDF/UA (barrierefreie Dokumente) bleibt.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| **Dokument schützen** ist grau | Die Statusleiste unten lesen. Meist fehlt ein Passwort, es ist nicht wiederholt, oder *Die Passwörter stimmen nicht überein.* |
| *Das Passwort enthält Zeichen, die … nicht verwenden kann* | **AES 256 Bit** wählen oder ein Passwort mit einfachen lateinischen Buchstaben |
| *Die Einschränkungen des Dokuments bleiben erhalten, daher braucht es ein Besitzerpasswort, das sich vom Passwort zum Öffnen unterscheidet* | Ein anderes Besitzerpasswort eintippen |
| **Besitzerpasswort erforderlich** | Das Dokument ist bereits geschützt. Sein Besitzerpasswort eingeben. Ohne dieses kann niemand den Schutz ändern |
| **Die Sicherheit kann nicht geändert werden** | Das Dokument ist mit einem Zertifikat verschlüsselt, das dies nicht erlaubt. Den Autor um eine andere Kopie bitten |
| Das Werkzeug ist im Bereich grau | Das Dokument ist gesperrt, siehe [Das Dokument ist gesperrt](/help/tools#the-document-is-locked) |

Die Passwörter werden gelöscht, sobald das Werkzeug zu arbeiten beginnt. Wird das Ergebnis verworfen und ein neuer Versuch gestartet, die Passwörter nochmals eintippen.
