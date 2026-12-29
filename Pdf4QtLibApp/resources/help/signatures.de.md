---
title: Digitale Signaturen
category: open-and-view
order: 55
summary: Wie PDF4QT die digitalen Signaturen und Zeitstempel eines Dokuments prüft und welchen Zertifikaten es vertraut.
keywords: signatur, digitale signatur, signiert, unterschrift, unterschrieben, wer hat unterschrieben, signatur prüfen, zeitstempel, zertifikat, vertrauenswürdige zertifikate, zertifikat vertrauen, überprüfen, überprüfung, gültig, ungültig, zu prüfen, nicht geprüft, zertifikatskette, signature, digital signature, signed, sign, who signed, check a signature, timestamp, certificate, trusted certificates, trust a certificate, verify, verification, valid, invalid, needs attention, not verified, AATL, certificate chain
related: /help/tool-protect-sign, /help/tool-protect-certificates, /help/save-and-print, /help/settings-security
---
Eine digitale Signatur sagt, wer ein Dokument signiert hat und ob es seither geändert wurde. Dieses Thema erklärt, wie sich die Signaturen eines erhaltenen Dokuments prüfen lassen. Um selbst ein Dokument zu signieren, gibt es:

- [Mit Zertifikat signieren](/help/tool-protect-sign) für eine digitale Signatur, die andere prüfen können,
- [Von Hand unterschreiben](/help/tool-protect-sign-by-hand) für das Bild der eigenen Unterschrift,
- [Zeitstempel hinzufügen](/help/tool-protect-timestamp) als Beweis, dass das Dokument zu einer bestimmten Zeit schon bestand.

## Die Signaturen eines Dokuments prüfen {#check-the-signatures-of-a-document}

1. Dokument öffnen. PDF4QT prüft die Signaturen und Zeitstempel im Hintergrund. Die Prüfung läuft offline: Nichts wird über das Netzwerk gesendet.
2. Unten auf die Statusleiste schauen. Sie zeigt eine Zusammenfassung, zum Beispiel *2 Signaturen · 1 erfordert Aufmerksamkeit*. Steht dort nichts, hat das Dokument keine Signatur.
3. Auf die Zusammenfassung klicken. In der Seitenleiste öffnet sich der Bereich **Signaturen** mit einer Karte für jede Signatur.
4. Das Ergebnis auf der Karte lesen, siehe [Was das Ergebnis bedeutet](#what-the-result-means).
5. Auf der Karte auf **Details anzeigen** klicken. Dort steht, wann das Dokument signiert wurde, der Hash-Algorithmus, welchen Teil des Dokuments die Signatur abdeckt, der Zeitstempel und die Kette der Zertifikate vom Unterzeichner bis zum Stammzertifikat.

*Signiert am … · laut Unterzeichner* bedeutet, dass die Zeit vom Computer des Unterzeichners stammt. Nur ein Zeitstempel beweist die Zeit.

> [!NOTE] Ein Bild ist keine digitale Signatur
> Eine handschriftliche Unterschrift auf der Seite ist nur eine Zeichnung. Geprüft wird nur, was im Bereich **Signaturen** aufgeführt ist.

## Was das Ergebnis bedeutet {#what-the-result-means}

| Ergebnis | Bedeutung |
| --- | --- |
| Gültig | Das Dokument wurde seit dem Signieren nicht geändert, und das Zertifikat des Unterzeichners ist vertrauenswürdig |
| Zu prüfen | Die Signatur ist unversehrt, aber etwas ist nicht sicher – meist ist das Zertifikat des Unterzeichners nicht vertrauenswürdig oder abgelaufen, das Dokument wurde nach dem Signieren geändert, oder die Datei ist beschädigt und die Anzeige entspricht vielleicht nicht dem, was signiert wurde |
| Ungültig | Das Dokument wurde nach dem Signieren geändert, die Signatur ist beschädigt, oder das Zertifikat wurde widerrufen (vom Aussteller für ungültig erklärt) |

Was zu tun ist:

| Was auf der Karte steht | Was zu tun ist |
| --- | --- |
| *…das Zertifikat des Unterzeichners ist nicht vertrauenswürdig.* | Den Unterzeichner nach dem SHA-256-Fingerabdruck des Zertifikats fragen, und zwar auf einem anderen Weg als über das Dokument selbst. Stimmt er überein, dem Zertifikat vertrauen, siehe [Einem Zertifikat vertrauen](#trust-a-certificate) |
| *…das Zertifikat des Unterzeichners ist abgelaufen.* | Das Zertifikat ist alt. Vielleicht wurde signiert, als das Zertifikat noch gültig war; ein Zeitstempel auf der Karte beweist es. Fehlt er, den Unterzeichner fragen |
| *…deckt aber einen Teil des Dokuments nicht ab.* | Nach dem Signieren kam etwas dazu, zum Beispiel ein Kommentar. Die signierte Version selbst ist unversehrt. Nachfragen, von wem die Änderung stammt |
| *Das Dokument wurde seit dem Signieren geändert, oder die Signatur ist beschädigt.* | Sich nicht auf das Dokument verlassen. Den Unterzeichner um die Originaldatei bitten |
| *Das Zertifikat des Unterzeichners wurde widerrufen.* | Sich nicht auf die Signatur verlassen, der Aussteller hat das Zertifikat für ungültig erklärt |

## Vertrauenswürdige Zertifikate {#trusted-certificates}

Eine Signatur ist nur gültig, wenn ihre Kette bei einem vertrauenswürdigen Zertifikat endet. PDF4QT vertraut:

- den Zertifikaten der Adobe Approved Trust List (AATL), die PDF4QT mitbringt,
- den Zertifikaten des Betriebssystems, wenn [Systemzertifikatspeicher verwenden](/settings/security#use-system-certificate-store) eingeschaltet ist (das ist der Standard),
- den selbst hinzugefügten Zertifikaten.

### Einem Zertifikat vertrauen {#trust-a-certificate}

1. Den Bereich **Signaturen** öffnen und auf der Karte auf **Details anzeigen** klicken.
2. In der Kette am Ende der Karte steht bei einem Zertifikat *Nicht unter den vertrauenswürdigen Zertifikaten*. Daneben auf **Zu vertrauenswürdigen Zertifikaten hinzufügen** klicken.
3. Das Fenster zeigt, für wen und von wem das Zertifikat ausgestellt wurde, und seinen SHA-256-Fingerabdruck. Den Fingerabdruck mit dem vergleichen, den der Unterzeichner angegeben hat.
4. Auf **Vertrauen** klicken. Die Signaturen werden neu geprüft.

Einem Zertifikat nur vertrauen, wenn klar ist, woher es kommt: Jede Signatur, die damit oder mit einem davon ausgestellten Zertifikat gemacht wurde, erscheint danach in allen Dokumenten als gültig.

### Einem Zertifikat nicht mehr vertrauen {#stop-trusting-a-certificate}

Die Tabelle *Vertrauenswürdige Zertifikate* unter [Einstellungen › Sicherheit](/settings/security) listet die selbst hinzugefügten Zertifikate auf (Typ *Benutzer*) und, mit *Systemzertifikatspeicher verwenden*, die Zertifikate des Systems (Typ *System*); die Zeile darunter zählt die Zertifikate der AATL. Die eigenen Zertifikate auswählen und auf **Entfernen** klicken (oder Delete drücken), um ihnen nicht mehr zu vertrauen; die Rückfrage zeigt den Namen und den SHA-256-Fingerabdruck jedes Zertifikats. Die Zertifikate des Systems verwaltet das Betriebssystem, sie lassen sich hier nicht entfernen. *Standard wiederherstellen* in diesem Abschnitt behält die eigenen Zertifikate.

## Einstellungen {#settings}

Unter «Einstellungen › Sicherheit» sind die Optionen der Prüfung:

- [Signaturüberprüfung](/settings/security#signature-verification) schaltet die Prüfung aus und ein (standardmässig ein). Ohne sie steht in der Statusleiste *nicht geprüft*.
- [Strikter Modus](/settings/security#strict-mode) behandelt jede Warnung als Fehler. Eine Signatur, die zu prüfen ist, erscheint dann als ungültig.
- [Abgelaufene Zertifikate ignorieren](/settings/security#ignore-expired-certificates) prüft die Gültigkeitsdauer der Zertifikate nicht. Mit Vorsicht verwenden: Für ein abgelaufenes Zertifikat garantiert der Aussteller nicht mehr.
- [Systemzertifikatspeicher verwenden](/settings/security#use-system-certificate-store) vertraut den Zertifikaten des Betriebssystems.

Eine Änderung gilt sofort: Die Signaturen der offenen Dokumente werden neu geprüft. Siehe [Sicherheitseinstellungen](/help/settings-security).

## Eigene Änderungen und die Signaturen {#your-changes-and-the-signatures}

Ein signiertes Dokument lässt sich lesen, drucken, kommentieren und ausfüllen. Die Änderungen werden hinter dem signierten Teil der Datei gespeichert. So bleibt die signierte Version darin erhalten und lässt sich prüfen; siehe [Signierte Dokumente](/help/save-and-print#signed-documents). Beim Speichern des Dokuments werden seine Signaturen neu geprüft, weil sich die Datei geändert hat.

Manche Werkzeuge schreiben die ganze Datei neu, zum Beispiel «Verkleinern», und das übersteht eine Signatur nicht. Der Bereich **Signaturen** warnt vor dem Speichern: *Die Signatur ist nach dem Speichern nicht mehr gültig*. **Rückgängig** bringt die signierte Version zurück.
