---
title: Zeitstempel hinzufügen
category: tools
order: 42
summary: Mit einer Zeitstempelstelle beweisen, wann ein Dokument existiert hat.
keywords: zeitstempel, datum eines dokuments, zeitnachweis, existenznachweis, vertrauenswürdige zeit, rfc 3161, zeitstempelstelle, tsa, dokument-zeitstempel, timestamp, time stamp, date of a document, proof of time, proof of existence, trusted time, rfc 3161, timestamp authority, tsa, document timestamp
related: /tools/protect.timestamp, /tools/protect.sign, /help/signatures, /help/tools
---
«Zeitstempel hinzufügen» beweist, dass das Dokument zu einer bestimmten Zeit in genau dieser Form existiert hat. Eine Zeitstempelstelle – ein unabhängiger Dienst im Internet – bestätigt die Zeit. Dafür braucht es eine Internetverbindung, aber kein eigenes Zertifikat.

Ein Zeitstempel sagt nicht, wer das Dokument erstellt hat. Um es mit dem eigenen Namen zu signieren, [Mit Zertifikat signieren](/help/tool-protect-sign) verwenden; das kann im selben Schritt eine bestätigte Zeit hinzufügen.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in seiner Symbolleiste auf **Werkzeuge** klicken und **Zeitstempel hinzufügen** wählen. Oder **Ctrl+K** drücken, *zeitstempel* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. Rechts unter **Zeitstempelstelle** die Adresse lassen, eine andere aus der Liste wählen oder eine eigene tippen (sie beginnt mit `http://` oder `https://`). Eine eigene verwenden, wenn die Firma oder ein Gesetz eine bestimmte Stelle verlangt. PDF4QT merkt sich die letzte Adresse.
3. Auf **Kopie mit Zeitstempel speichern** klicken (oder **Ctrl+Enter** drücken). PDF4QT fragt jetzt die Stelle an; das dauert ein paar Sekunden. Es wird noch keine Datei geschrieben.
4. Im Dialog **Der Zeitstempel ist hinzugefügt** den Dateinamen eingeben – PDF4QT schlägt den Namen des Dokuments mit *_TIMESTAMPED* vor –, mit **Durchsuchen…** den Ordner wählen und auf **Kopie mit Zeitstempel speichern** klicken.
5. Die Kopie öffnet sich in einem neuen Tab. Auf den Seiten wird nichts gezeichnet: in der Statusleiste auf den Text über Signaturen klicken, und der Bereich **Signaturen** zeigt den Zeitstempel mit seiner Zeit und seiner Stelle.

Die Kopie mit Zeitstempel aufbewahren. Das Dokument im Tab und seine Datei bleiben, wie sie waren, ohne Zeitstempel.

### Was gesendet wird {#what-is-sent}

PDF4QT sendet der Stelle nur einen Hash des Dokuments: eine kurze, daraus berechnete Zahl, aus der niemand den Inhalt lesen kann. Die Stelle sieht die IP-Adresse des Computers und die Zeit der Anfrage. Vor dem Klick auf **Kopie mit Zeitstempel speichern** wird nichts gesendet.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Der Zeitstempel wird an die Bytes der Originaldatei angehängt und deckt das ganze Dokument mit allen seinen Signaturen ab. Signaturen, die das Dokument schon hat, bleiben gültig.
- Auch nicht gespeicherte Änderungen sind in der Kopie; der rechte Bereich sagt es. Die früheren Signaturen melden dann, dass das Dokument nach dem Signieren geändert wurde. Das Dokument zuerst speichern, um zu sehen, was bestätigt wird.
- Eine Änderung nach dem Zeitstempel wird von ihm gemeldet. Werkzeuge, welche die ganze Datei neu schreiben, etwa «Verkleinern» oder «Mit Passwort schützen», machen ihn ungültig.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Abhilfe |
| --- | --- |
| *Adresse der Zeitstempelstelle ist ungültig* | Die ganze Adresse tippen, zum Beispiel `https://tsa.example.com/tsr`. Sie darf weder Benutzernamen noch Passwort enthalten |
| **Die Zeitstempelstelle ist nicht erreichbar** | Die Stelle hat nicht innert 15 Sekunden geantwortet, oder es gibt keine Verbindung. Auf **Erneut versuchen** klicken oder mit **Stelle ändern** eine andere wählen. Es wurde nichts geschrieben |
| **Der Zeitstempel wurde nicht hinzugefügt** | Die Stelle hat geantwortet, aber keinen Zeitstempel geliefert. Eine andere wählen |
| **Stelle** meldet im Ergebnis *Stelle nicht vertrauenswürdig* | Der Zeitstempel ist da, aber das Zertifikat der Stelle gehört nicht zu den [vertrauenswürdigen Zertifikaten](/help/signatures#trusted-certificates). Das Ergebnis verwerfen und eine andere Stelle verwenden, oder ihr Zertifikat hinzufügen |
| **Der Zeitstempel kann nicht hinzugefügt werden** | Das Dokument ist zertifiziert und erlaubt keine Änderungen. Die ungespeicherten Änderungen rückgängig machen; ein Zeitstempel allein ist erlaubt |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
