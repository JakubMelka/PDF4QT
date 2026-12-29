---
title: Mit Zertifikat signieren
category: tools
order: 41
summary: Ein Dokument mit dem eigenen Zertifikat digital signieren.
keywords: signieren, unterschreiben, vertrag unterschreiben, pdf signieren, digitale signatur, elektronische signatur, elektronische unterschrift, zertifikat, digitale id, signatur mit zeitstempel, sichtbare signatur, unsichtbare signatur, signaturfeld, formular unterschreiben, nicht vertrauenswürdig, sign, sign a contract, sign a pdf, digital signature, electronic signature, certificate, digital id, pades, pkcs7, signature with timestamp, visible signature, invisible signature, signature field, sign a form, pfx, not trusted
related: /tools/protect.sign, /tools/protect.timestamp, /tools/protect.sign-by-hand, /tools/protect.certificates, /help/signatures, /help/tools
---
«Mit Zertifikat signieren» fügt eine digitale Signatur hinzu. Sie beweist, wer das Dokument signiert hat und dass es seither niemand geändert hat. Das offene Dokument bleibt, wie es ist: Das signierte Dokument wird in eine neue Datei geschrieben.

### Welche Signatur ist die richtige {#which-signature-do-i-need}

| Werkzeug | Was es beweist |
| --- | --- |
| **Mit Zertifikat signieren** | Wer signiert hat und dass das Dokument seither nicht geändert wurde |
| [Zeitstempel hinzufügen](/help/tool-protect-timestamp) | Dass das Dokument zu einer bestimmten Zeit in dieser Form vorlag, bestätigt von einer Zeitstempelstelle. Nicht, wer signiert hat |
| [Von Hand unterschreiben](/help/tool-protect-sign-by-hand) | Nichts. Es zeichnet die Unterschrift auf die Seite, wie Tinte auf Papier. Das genügt, wenn jemand nur eine unterschriebene Seite verlangt |

Nötig ist ein Zertifikat mit privatem Schlüssel: eine .pfx-Datei von einer Zertifizierungsstelle oder von der Firma, oder ein Zertifikat, das in einer Minute selbst erstellt ist. Ob eine Signatur mit einem selbst erstellten Zertifikat akzeptiert wird oder ob das Gesetz eine andere verlangt, entscheidet der Empfänger.

> [!IMPORTANT] Zuletzt signieren
> Zuerst das Dokument fertigstellen: Formular ausfüllen, Kommentare hinzufügen, mit Passwort schützen, verkleinern. Änderungen nach dem Signieren werden bei der Signatur gemeldet. Werkzeuge, die die ganze Datei neu schreiben, etwa «Verkleinern» oder «Mit Passwort schützen», machen die Signatur ungültig.

### Schritt für Schritt {#step-by-step}

1. Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Mit Zertifikat signieren** wählen. Oder **Ctrl+K** drücken, *signieren* tippen und das Dokument auf der Seite des Werkzeugs wählen.
2. Links im Bereich **Unterzeichner** auf das eigene Zertifikat klicken. Ist keines da, dort auf **Zertifikat erstellen…** (siehe [Zertifikat erstellen](/help/tool-protect-certificates#create-a-certificate)) oder **.pfx importieren…** klicken.
3. Unter der Liste das Passwort der .pfx-Datei eintippen. Ist es falsch, meldet das Feld dies kurz nach dem Tippen. Ein Zertifikat aus dem Systemspeicher hat hier kein Passwort; das System fragt beim Signieren nach der PIN.
4. Auf Wunsch **Grund** (zum Beispiel *Ich bin mit diesem Vertrag einverstanden*) und **Kontaktangaben** ausfüllen. Im signierten Dokument kann das jeder lesen.
5. Wählen, wie die Signatur aussieht:
   - Soll auf der Seite nichts erscheinen, in der Symbolleiste auf **Sichtbar** klicken und **Unsichtbar** wählen.
   - Soll sie sichtbar sein, zur Seite gehen, auf **Zeichnen** klicken und die Unterschrift oder den Namen an die gewünschte Stelle zeichnen. Siehe [Sichtbare Signatur zeichnen](#draw-the-visible-signature).
6. Rechts die Karte **Signatur** prüfen: Typ, Seite, Unterzeichner.
7. Auf **Signierte Kopie speichern** klicken (oder **Ctrl+Enter** drücken). Das Dokument wird signiert, aber noch keine Datei geschrieben.
8. Im Dialog **Das Dokument ist signiert** den Dateinamen eingeben – PDF4QT schlägt den Namen des Dokuments mit *_SIGNED* vor –, mit **Durchsuchen…** den Ordner wählen und auf **Signierte Kopie speichern** klicken.
9. Die signierte Kopie öffnet sich in einem neuen Tab. Die Statusleiste zeigt ihre Signaturen; ein Klick darauf zeigt die Einzelheiten, siehe [Digitale Signaturen](/help/signatures). Diese Datei verschicken, nicht das Original.

### Sichtbare Signatur zeichnen {#draw-the-visible-signature}

1. Zur Seite gehen, auf der die Signatur stehen soll.
2. Auf **Zeichnen** klicken und wählen, was gezeichnet wird: **Freihandkurve** zum Unterschreiben mit Maus oder Stift, **Textbeschriftung** zum Eintippen des Namens, **Bild…** zum Einfügen eines Bilds der Unterschrift, etwa eines Scans oder Fotos, oder ein Zeichen oder eine Form.
3. Auf die Seite zeichnen. Das geht gleich wie bei «Von Hand unterschreiben»: Wie sich die Elemente platzieren, verschieben, in der Grösse ändern und gestalten lassen, steht unter [Auf die Seite zeichnen](/help/tool-protect-sign-by-hand#draw-on-the-page).

Eine Signatur hat ein einziges Erscheinungsbild. Alle Elemente auf einer Seite bilden es zusammen. Ist auf mehreren Seiten gezeichnet, zählt nur die erste davon, und PDF4QT fragt nach, bevor es die anderen weglässt. Ist nichts gezeichnet, fragt es *Ohne sichtbares Erscheinungsbild signieren?*: **Zurück** führt zum Zeichnen, **Unsichtbar signieren** signiert ohne Bild.

Eine unsichtbare Signatur beweist dasselbe wie eine sichtbare.

### Im Feld eines Formulars signieren {#sign-in-the-field-of-a-form}

Viele Formulare haben ein leeres Feld für eine Signatur. Das Menü **Sichtbar** hat dann die Gruppe **Leere Signaturfelder**.

1. Auf **Sichtbar** klicken und **Im Feld …** mit dem Namen des Felds wählen.
2. Auf **Zeichnen** klicken und die Unterschrift irgendwo im Dokument zeichnen. PDF4QT passt sie in das Feld ein.
3. Auf **Signierte Kopie speichern** klicken.

Zeichnen geht vor oder nach der Wahl des Felds. Ohne Zeichnung fragt PDF4QT, ob unsichtbar signiert werden soll. Ein Feld ohne Platz auf der Seite wird immer unsichtbar signiert, und **Zeichnen** ist dann grau.

Ein graues Feld kann hier nicht signiert werden; der Text unter dem Namen nennt den Grund, zum Beispiel weil das Formular eine andere Art von Signatur verlangt.

### Einstellungen {#settings}

Der erste Knopf in der Symbolleiste zeigt den Typ und öffnet ein Menü mit Typ und Format:

| Einstellung | Was sie bewirkt |
| --- | --- |
| **Signatur** | Der Standard. Die Zeit des Signierens kommt von diesem Computer |
| **Signatur mit Zeitstempel** | Zusätzlich bestätigt eine Zeitstempelstelle die Zeit. Dazu braucht es Internet. Sinnvoll, wenn der Zeitpunkt wichtig ist, zum Beispiel bei einem Vertrag |
| **PAdES** | Das Standardformat, die aktuelle Norm für Signaturen in PDF |
| **Kompatibel (PKCS#7)** | Nur, wenn die Software des Empfängers alt ist und PAdES nicht lesen kann |

Bei **Signatur mit Zeitstempel** hat der linke Bereich das Feld **Zeitstempelstelle**. Die Adresse lassen, eine andere aus der Liste wählen oder eine eigene eintippen. PDF4QT sendet der Stelle nur einen Hash der Signatur – eine daraus berechnete kurze Zahl –, nie das Dokument; die Stelle sieht die IP-Adresse des Computers. Vor dem Klick auf **Signierte Kopie speichern** wird nichts gesendet.

PDF4QT merkt sich die zuletzt verwendeten Einstellungen, auch den Grund und die Kontaktangaben. Das Passwort speichert es nie.

### Wenn andere der Signatur nicht vertrauen {#when-others-do-not-trust-your-signature}

Eine Signatur mit einem selbst erstellten Zertifikat ist unversehrt, erscheint aber als *nicht vertrauenswürdig* oder *Zu prüfen*, weil niemand sonst bestätigt, wer dahintersteht. Der Empfänger entscheidet, ob er vertraut:

- In PDF4QT: das signierte Dokument öffnen, den Bereich **Signaturen** öffnen, die Karte der Signatur aufklappen und auf **Zu vertrauenswürdigen Zertifikaten hinzufügen** klicken.
- In einem anderen Programm: in dessen Einstellungen für Signaturen, mit einem ähnlich benannten Befehl.

Dem Empfänger auf einem anderen Weg als mit derselben E-Mail mitteilen, dass das Zertifikat echt ist. Ein Zertifikat von einer Stelle, der der Empfänger schon vertraut, braucht diesen Schritt nicht.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die Signatur wird an die Bytes der Originaldatei angehängt. So bleiben Signaturen gültig, die das Dokument schon hat.
- Nicht gespeicherte Änderungen sind ebenfalls in der signierten Kopie; der rechte Bereich weist darauf hin. Die früheren Signaturen melden dann, dass das Dokument nach ihnen geändert wurde.
- Ein Passwort und die Einschränkungen des Dokuments bleiben.
- Das Dokument im Tab und seine Datei ändern sich nicht. In der signierten Kopie weiterarbeiten.

Beim Schliessen des Werkzeugs mit einer Zeichnung kommt zuerst die Frage **Zeichnung des Erscheinungsbilds verwerfen?**.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Signierte Kopie speichern** ist grau | Die Statusleiste lesen: ein Zertifikat wählen, sein Passwort eintippen oder die Adresse der Zeitstempelstelle korrigieren |
| *Passwort zum Öffnen des Zertifikats ist ungültig* | Die Feststelltaste (Caps Lock) prüfen und das Passwort der .pfx-Datei neu eintippen. Es ist nicht das Passwort des Dokuments |
| *Die Zertifikatsdatei verwendet eine alte oder unbekannte Verschlüsselung, die hier nicht gelesen werden kann.* | Am Passwort liegt es nicht: PDF4QT kann diese .pfx-Datei nicht lesen. Das Zertifikat dort, wo es herkommt, mit einer neueren Verschlüsselung (AES) neu exportieren. Oder PDF4QT neu installieren, falls Teile davon fehlen |
| *Abgelaufen am … – nicht verwendbar*, *Nicht zum Signieren vorgesehen – nicht verwendbar* | Ein anderes Zertifikat wählen. Kann kein Zertifikat in der Liste signieren, stehen **Zertifikat erstellen…** und **.pfx importieren…** unter der Liste; sonst [Zertifikate verwalten](/help/tool-protect-certificates#create-a-certificate) verwenden |
| **Das Dokument kann nicht signiert werden** | Der Autor hat das Dokument zertifiziert und erlaubt keine Änderung. Eine Signatur würde die Zertifizierung brechen |
| **Die Zeitstempelstelle ist nicht erreichbar** | Verbindung prüfen und auf **Erneut versuchen** klicken, **Stelle ändern** verwenden oder **Ohne Zeitstempel signieren** |
| *Das Dokument enthält bereits digitale Signaturen, die nicht beibehalten werden können* | Die signierte Datei ist beschädigt oder wurde als Ganzes geändert. Eine unbeschädigte Kopie verlangen und diese signieren |
| **Besitzerpasswort für …** | Der Autor erlaubt keine Änderungen. Siehe [Das Dokument erlaubt es nicht](/help/tools#the-document-does-not-allow-it) |
