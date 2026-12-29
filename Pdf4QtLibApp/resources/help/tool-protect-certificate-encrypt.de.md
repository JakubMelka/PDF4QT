---
title: Mit Zertifikat verschlüsseln
category: tools
order: 53
summary: Das Dokument verschlüsseln, damit nur der Inhaber des Zertifikats es öffnen kann.
keywords: zertifikatsverschlüsselung, mit schlüssel verschlüsseln, verschlüsselung, öffentlicher schlüssel, privater schlüssel, digitale id, verschlüsseln für, zertifikatssicherheit, selbstsigniertes zertifikat, zertifikat importieren, auf einem anderen computer öffnen, sicherung des zertifikats, certificate encryption, encrypt with a key, encryption, public key, pfx, p12, private key, digital id, encrypt for, certificate security, self-signed certificate, import certificate, open on another computer, backup of the certificate
related: /tools/protect.certificate-encrypt, /tools/protect.certificates, /tools/protect.unlock, /tools/protect.password, /help/tools
---
«Mit Zertifikat verschlüsseln» verschlüsselt das Dokument für die eigene digitale ID: ein Zertifikat mit privatem Schlüssel, aufbewahrt in einer Datei (.pfx) oder unter Windows im Zertifikatsspeicher des Systems. Nur wer dieses Zertifikat und sein Passwort hat, kann das Ergebnis öffnen. Es muss kein Passwort mit dem Dokument mitgeschickt werden.

Geeignet, um eigene Dokumente geheim zu halten oder um Dokumente mit Personen zu teilen, die die gleiche Zertifikatsdatei haben. **Das Werkzeug verschlüsselt nur für ein Zertifikat, dessen privater Schlüssel vorhanden ist.** Es kann nicht mit dem öffentlichen Zertifikat (.cer), das eine andere Person geschickt hat, für diese Person verschlüsseln. Um jemand anderem ein Dokument zu senden, ist [Mit Passwort schützen](/help/tool-protect-password) meist einfacher.

> [!WARNING] Eine Sicherung des Zertifikats aufbewahren
> Ohne die Zertifikatsdatei und ihr Passwort kann niemand mehr das Dokument öffnen, auch PDF4QT nicht. Die .pfx-Datei vor dem Verschlüsseln an einen sicheren Ort kopieren: **Ordner öffnen** unter [Zertifikate verwalten](/help/tool-protect-certificates#back-up-your-certificate) zeigt sie.

### Schritt für Schritt {#step-by-step}

1. Das Dokument öffnen, in der Symbolleiste auf **Werkzeuge** klicken und **Mit Zertifikat verschlüsseln** wählen. Oder **Ctrl+K** drücken, *mit zertifikat verschlüsseln* tippen und auf der Seite des Werkzeugs das Dokument wählen.
2. In der Karte **Zertifikat** das eigene Zertifikat anklicken. Ist keines vorhanden, in der Symbolleiste auf **Zertifikat erstellen** oder **Importieren** klicken, siehe [unten](#get-a-certificate).
3. Das **Zertifikatspasswort** eintippen, also das Passwort der .pfx-Datei. Bei einem Zertifikat mit dem Vermerk **Systemspeicher** und bei einer Datei ohne Passwort wird nicht danach gefragt.
4. Rechts den Bereich **Nach dem Verschlüsseln** ansehen. **Öffnen kann** nennt die einzige Person, die das Dokument öffnen können wird.
5. Auf **Dokument verschlüsseln** klicken (oder **Ctrl+Enter** drücken).
6. Wählen, was mit dem Ergebnis geschehen soll. Empfohlen ist **Als Kopie speichern**; der Name der Kopie endet auf *_encrypted*. **Die Originaldatei bleibt unverschlüsselt** – diese löschen oder dort aufbewahren, wo sie sonst niemand lesen kann.
7. Das Dokument schliessen und die verschlüsselte Datei öffnen, um sicher zu sein, dass sie sich öffnen lässt.

### Verschlüsseltes Dokument öffnen {#open-an-encrypted-document}

PDF4QT findet das Zertifikat selbst und fragt auf der Seite **Dieses Dokument ist geschützt** nach dem Passwort. Dort das Passwort der .pfx-Datei eintippen. Ein Zertifikat aus dem Systemspeicher braucht kein Passwort; Windows fragt vielleicht in einem eigenen Fenster nach der PIN.

Auf einem anderen Computer muss zuerst das Zertifikat vorhanden sein: [Zertifikate verwalten](/help/tool-protect-certificates) öffnen, auf **Importieren** klicken und die .pfx-Datei wählen. Ohne das Zertifikat lässt sich das Dokument nicht öffnen: PDF4QT meldet, dass kein Zertifikat auf diesem Computer es öffnen kann.

### Ein Zertifikat beschaffen {#get-a-certificate}

- **Zertifikat erstellen** macht in einer Minute ein neues. Die Felder sind unter [Zertifikat erstellen](/help/tool-protect-certificates#create-a-certificate) erklärt.
- **Importieren** kopiert eine erhaltene .pfx- oder .p12-Datei, zum Beispiel von der Firma, in den eigenen Zertifikatsordner. Siehe [Zertifikat importieren](/help/tool-protect-certificates#import-a-certificate).

Das neue Zertifikat ist sofort ausgewählt. Es eignet sich auch zum [Signieren](/help/tool-protect-sign).

### Was die Liste über ein Zertifikat sagt {#what-the-list-says-about-a-certificate}

| Text | Was er bedeutet |
| --- | --- |
| **.pfx-Datei** / **Systemspeicher** | Wo sich das Zertifikat befindet |
| *Details erscheinen nach Eingabe des Passworts* | Die Datei wurde in PDF4QT noch nie verwendet. Name und Gültigkeit werden bei der ersten Verwendung gelesen |
| *aus einer älteren PDF4QT-Anwendung* | Eine Datei von PDF4QT Editor oder Viewer. Auf **Zu «Meine Zertifikate» kopieren** klicken, damit sie beim Deinstallieren des älteren Programms nicht verloren geht |
| *Abgelaufen am … – nicht verwendbar* | Ein anderes Zertifikat wählen oder erstellen. Die abgelaufene Datei behalten: Diese wird weiterhin gebraucht, um die dafür verschlüsselten Dokumente zu öffnen |
| *Gültig ab … – noch nicht verwendbar* | Die Gültigkeit des Zertifikats hat noch nicht begonnen |
| *Nicht zum Verschlüsseln vorgesehen – nicht verwendbar* | Das Zertifikat ist nur für andere Zwecke bestimmt. Ältere Versionen von PDF4QT haben solche Zertifikate erstellt. Ein neues erstellen |

### Einstellungen {#settings}

| Verschlüsseln | Was geschützt ist |
| --- | --- |
| **Alles** | Der Standard. Das ganze Dokument |
| **Alles ausser Metadaten** | Das ganze Dokument ohne seine XMP-Metadaten (Angaben für Suchprogramme, etwa Titel und Autor). Diese kann jeder lesen |
| **Nur Dateianhänge** | Nur die angehängten Dateien. **Die Seiten können alle lesen** |

Verschlüsselt wird immer mit AES 256 Bit.

**Berechtigungen beim Öffnen des Dokuments** ist eine Karte, die sich mit dem Pfeil an ihrem Ende öffnen lässt. Alles ist erlaubt; das Häkchen bei einer Aktion entfernen, um sie zu verbieten. Die Aktionen sind unter [Rechte einschränken](/help/tool-protect-permissions#what-you-can-allow) erklärt.

> [!WARNING] Die Einschränkungen gelten auch für einen selbst
> Das Dokument wird für das eigene Zertifikat verschlüsselt. Ist etwas verboten, lässt sich dieser Schutz später nicht mehr ändern oder entfernen, auch nicht mit dem eigenen Zertifikat. Alles erlaubt lassen, ausser das Original bleibt aufbewahrt.

### Was mit der Datei geschieht {#what-happens-to-the-file}

- Die ganze Datei wird neu geschrieben. Ein früherer Schutz – ein Passwort, Einschränkungen oder ein anderes Zertifikat – wird ersetzt. Bisherige Einschränkungen des Dokuments bleiben nicht erhalten; sie in der Karte mit den Berechtigungen neu festlegen.
- Eine digitale Signatur übersteht das Verschlüsseln nicht: Ein signiertes Dokument kann nur als Kopie gespeichert werden, und die Signaturen der Kopie sind nicht gültig. Zuerst verschlüsseln, danach signieren.
- Ein Dokument, das als PDF/A (das Format für Archive) gekennzeichnet ist, verliert diese Kennzeichnung. Eine Kennzeichnung als PDF/UA (barrierefreie Dokumente) bleibt.

### Wenn etwas nicht funktioniert {#when-something-does-not-work}

| Anzeige | Was tun |
| --- | --- |
| **Dokument verschlüsseln** ist grau | Die Statusleiste lesen. Ein Zertifikat wählen und sein Passwort eintippen |
| *Ungültiges Zertifikat oder Passwort.* | Das Passwort öffnet die Datei nicht, oder die Datei ist beschädigt. Die Feststelltaste (Caps Lock) prüfen und erneut tippen |
| **Zertifikat erstellen** und **Importieren** sind grau | PDF4QT läuft im [Portabler Modus](/help/portable-mode): Ein privater Schlüssel würde auf einem vielleicht fremden Computer bleiben. Eine .pfx-Datei, die schon im Zertifikatsordner liegt, kann verwendet werden |
| **Besitzerpasswort erforderlich** | Das Dokument ist mit einem Passwort geschützt. Das Besitzerpasswort eingeben |
| **Die Sicherheit kann nicht geändert werden** | Das Dokument ist mit einem Zertifikat verschlüsselt, das dies nicht erlaubt |

Das Passwort des Zertifikats wird nur für diesen einen Vorgang verwendet. PDF4QT speichert es nicht.
