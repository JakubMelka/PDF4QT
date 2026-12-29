---
title: Sicherheitseinstellungen
category: settings
order: 16
summary: Was Dokumente auf dem Computer öffnen oder starten dürfen, wie Signaturen geprüft werden und welche Zertifikate als vertrauenswürdig gelten.
keywords: sicherheit, links, weblinks, url, uri, öffnen, starten, programm, anwendung, ausführen, datei, signaturen, überprüfung, strikter modus, abgelaufene zertifikate, systemzertifikatspeicher, vertrauenswürdige zertifikate, zertifikat entfernen, fingerabdruck, sha-256, aatl, schadsoftware, phishing, security, links, web links, url, uri, launch, program, application, run, file, signatures, verification, strict mode, expired certificates, system certificate store, trusted certificates, remove certificate, fingerprint, sha-256, aatl, malware, phishing
related: /settings/security, /help/settings, /help/signatures, /help/document-properties
---
[Einstellungen › Sicherheit](/settings/security) schützt den Computer vor unbekannten Dokumenten und legt fest, welche digitalen Signaturen PDF4QT als gültig behandelt.

## Links und Aktionen {#links-and-actions}

Ein Dokument kann Links auf Webseiten enthalten und Aktionen, die ein Programm starten oder eine Datei öffnen wollen. PDF4QT öffnet nichts davon, ohne zu fragen.

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| [Öffnen von Weblinks erlauben](/settings/security#allow-uri-link-launch) | Dokumente dürfen Weblinks (http und https) und E-Mail-Links im Browser oder im E-Mail-Programm öffnen | Ein |
| [Starten von Programmen erlauben](/settings/security#allow-application-launch) | Dokumente dürfen Programme starten und Dateien in den Programmen des Systems öffnen | Aus |

Ist **Öffnen von Weblinks erlauben** eingeschaltet, fragt ein Klick auf einen Weblink jedes Mal *Weblink öffnen?* (bei einem E-Mail-Link *E-Mail-Link öffnen?*) und zeigt die Adresse: **Link öffnen** öffnet sie, **Link kopieren** kopiert die Adresse, **Abbrechen** macht nichts. Die Adresse prüfen – ein Link in einem Dokument kann auf eine gefälschte Webseite führen. Adressen anderer Art (zum Beispiel `file:` oder `javascript:`) werden nie geöffnet. Ist die Einstellung aus, wird der Link nicht geöffnet, und eine Leiste über der Seite meldet es.

Ist **Starten von Programmen erlauben** eingeschaltet, kann ein Dokument fragen: *Programm aus … starten?* (**Programm starten**, **Nicht starten**) oder *Datei aus … öffnen?* (**Datei öffnen**, **Nicht öffnen**). Die Frage zeigt das Programm, seine Parameter und seinen Ordner oder die Datei und das Programm, das sie öffnet. Ein Programm nur starten, wenn der Autor des Dokuments vertrauenswürdig ist: Ein Programm oder eine Datei aus einem unbekannten Dokument kann Schadsoftware enthalten. Ist die Einstellung aus (Standard), wird nichts gestartet, und eine Leiste über der Seite meldet es; ihr Knopf **Sicherheitseinstellungen** öffnet diese Einstellung.

Ein Link auf ein anderes PDF-Dokument ist von diesen Einstellungen nicht betroffen: Das Dokument öffnet sich in einem neuen Tab von PDF4QT. Einem Link auf eine Datei auf einem anderen Computer im Netzwerk wird nie automatisch gefolgt – die Leiste über der Seite bietet **Trotzdem öffnen** an.

## Signaturüberprüfung {#signature-verification}

| Einstellung | Was sie macht | Standard |
| --- | --- | --- |
| [Signaturüberprüfung](/settings/security#signature-verification) | Prüft die digitalen Signaturen eines Dokuments beim Öffnen | Ein |
| [Strikter Modus](/settings/security#strict-mode) | Behandelt jede Warnung als Fehler: Eine Signatur, die Aufmerksamkeit bräuchte, wird als ungültig angezeigt | Aus |
| [Abgelaufene Zertifikate ignorieren](/settings/security#ignore-expired-certificates) | Prüft die Gültigkeitsdauer der Zertifikate nicht | Aus |
| [Systemzertifikatspeicher verwenden](/settings/security#use-system-certificate-store) | Vertraut den Zertifikaten, denen das Betriebssystem vertraut | Ein |

Eine Änderung gilt sofort: Die Signaturen der offenen Dokumente werden neu geprüft. Ist **Signaturüberprüfung** aus, steht in der Statusleiste eines signierten Dokuments *nicht geprüft*.

**Abgelaufene Zertifikate ignorieren** nur einschalten, wenn das Risiko klar ist: Eine Signatur, deren Zertifikat beim Signieren nicht mehr gültig war, sähe dann gültig aus. **Strikter Modus** eignet sich für Prüfungen, bei denen nichts Unsicheres durchgehen darf.

## Vertrauenswürdige Zertifikate {#trusted-certificates}

Die Tabelle **Vertrauenswürdige Zertifikate** listet die Zertifikate auf, die eine Signatur gültig machen, mit **Typ**, **Zertifikat**, **Organisation**, **Gültig ab** und **Gültig bis**:

- **Benutzer** – Zertifikate, denen selbst vertraut wurde, mit **Zu vertrauenswürdigen Zertifikaten hinzufügen** im Bereich «Signaturen» eines signierten Dokuments, siehe [Einem Zertifikat vertrauen](/help/signatures#trust-a-certificate);
- **System** – die Zertifikate des Betriebssystems, wenn **Systemzertifikatspeicher verwenden** eingeschaltet ist. Sie werden im Hintergrund gelesen (*Systemzertifikate werden gelesen…*).

Die Zeile unter der Tabelle zählt auch die Zertifikate der Adobe Approved Trust List (AATL), die mit PDF4QT mitkommen und immer als vertrauenswürdig gelten.

*Kein Ablaufdatum* in der Spalte **Gültig bis** bedeutet, dass das Zertifikat keinen letzten Gültigkeitstag hat.

Den Mauszeiger über eine Zeile halten, um den Aussteller und den SHA-256-Fingerabdruck zu sehen. Um eigenen Zertifikaten nicht mehr zu vertrauen, sie auswählen und auf **Entfernen** klicken (oder **Delete** drücken). Die Bestätigung nennt den Namen und den Fingerabdruck jedes Zertifikats; **Entfernen** lässt sich nicht rückgängig machen. Signaturen mit diesen Zertifikaten sind danach nicht mehr gültig, ausser das System oder die AATL vertraut ihnen. Die Zertifikate des Systems verwaltet das Betriebssystem, sie lassen sich hier nicht entfernen.

**Standard wiederherstellen** in diesem Abschnitt behält die vertrauenswürdigen Zertifikate. Eine [Sicherung](/help/data-storage) enthält sie; beim Importieren einer Sicherung wird ihren Zertifikaten nur vertraut, wenn das in der Bestätigung angehakt ist.

Was die Ergebnisse einer Prüfung bedeuten, steht unter [Digitale Signaturen](/help/signatures).
