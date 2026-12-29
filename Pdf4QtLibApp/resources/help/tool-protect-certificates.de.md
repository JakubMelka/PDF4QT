---
title: Zertifikate verwalten
category: tools
order: 44
summary: Eigene Zertifikate erstellen, importieren und entfernen und festlegen, wem vertraut wird.
keywords: zertifikate, zertifikatsverwaltung, mein zertifikat, digitale id, vertrauenswürdige zertifikate, zertifikat erstellen, zertifikat importieren, zertifikat sichern, zertifikat auf anderen computer übertragen, zertifikatsordner, zertifikat löschen, abgelaufenes zertifikat, selbstsigniert, systemspeicher, vertrauen, certificates, certificate manager, my certificate, digital id, pfx, p12, cer, trusted certificates, create certificate, import certificate, back up a certificate, move a certificate to another computer, certificate folder, delete certificate, expired certificate, self-signed, system store, trust
related: /tools/protect.certificates, /tools/protect.sign, /tools/protect.certificate-encrypt, /help/signatures, /help/settings-security, /help/portable-mode, /help/tools
---
Ein Zertifikat ist ein digitaler Ausweis. Mit seinem privaten Schlüssel lassen sich [Dokumente signieren](/help/tool-protect-sign) und Dokumente öffnen, die [für dieses Zertifikat verschlüsselt](/help/tool-protect-certificate-encrypt) sind. Unter «Zertifikate verwalten» werden eigene Zertifikate erstellt, importiert, gesichert und gelöscht. Hier wird auch festgelegt, wessen Signaturen vertraut wird.

### Öffnen {#open-it}

In der Seitenleiste des Tabs «Start» die [Werkzeuge](/tools) öffnen, auf **Zertifikate verwalten** und dann auf **Zertifikate verwalten öffnen** klicken. Oder **Ctrl+K** drücken und *zertifikate* tippen. Ein Dokument ist nicht nötig. Es öffnet sich ein eigener Tab **Zertifikate**.

Der linke Bereich hat zwei Listen: **Meine Zertifikate** und **Vertrauenswürdige Zertifikate**. In der Mitte auf ein Zertifikat klicken, und der rechte Bereich zeigt die Einzelheiten: den Inhaber, wer es ausgestellt hat, wie lange es gültig ist und wofür es sich verwenden lässt. Änderungen werden sofort gespeichert; **Schliessen** schliesst den Tab.

### Meine Zertifikate {#my-certificates}

- **Zertifikatsdateien** sind .pfx-Dateien im Zertifikatsordner auf diesem Computer. Eine .pfx-Datei enthält das Zertifikat und seinen privaten Schlüssel.
- **Aus dem Systemspeicher** (Windows) kommen die persönlichen Zertifikate des Systems, zum Beispiel von einer Smartcard oder von der Firma. Sie sind hier **Schreibgeschützt**.
- Eine Datei des älteren PDF4QT Editor oder Viewer ist ebenfalls schreibgeschützt. **Zu «Meine Zertifikate» kopieren** kopiert sie in den eigenen Ordner. So bleibt sie auch nach dem Deinstallieren des älteren Programms erhalten.

*Details erscheinen nach Eingabe des Passworts* bedeutet, dass die Datei in PDF4QT noch nicht verwendet wurde. Die Einzelheiten erscheinen, sobald zum ersten Mal damit signiert oder verschlüsselt wird.

### Zertifikat erstellen {#create-a-certificate}

1. Unter **Meine Zertifikate** auf **Erstellen…** klicken.
2. Das Formular ausfüllen:

| Feld | Was einzugeben ist |
| --- | --- |
| **Name**, **E-Mail**, **Organisation** | Angaben zur Person. Wer die Signatur bekommt, sieht sie. Alle drei sind nötig; ohne Firma bei der Organisation noch einmal den Namen eintippen |
| **Organisationseinheit (optional)** | Die Abteilung |
| **Land** | Wird aus der Region des Computers übernommen |
| **Schlüssellänge** | **2048 Bit** ist empfohlen. 3072 und 4096 Bit sind stärker, aber das Erstellen des Schlüssels und das Signieren dauern länger |
| **Gültig bis** | Der letzte Tag, an dem sich damit signieren lässt. Eingestellt sind fünf Jahre, höchstens 50 sind möglich |
| **Gespeichert als** | Der Name der Datei; PDF4QT wählt ihn |
| **Passwort**, **Passwort wiederholen** | Schützt den privaten Schlüssel. Es darf leer bleiben, aber dann kann jeder, der die Datei bekommt, im fremden Namen signieren |

3. Auf **Zertifikat erstellen** klicken. Das neue Zertifikat steht in der Liste mit dem Vermerk **Neu**.
4. Das Zertifikat [sichern](#back-up-your-certificate) und das Passwort aufschreiben. Niemand kann es wiederherstellen.

Ein solches Zertifikat ist *selbstsigniert*: Der Inhaber bestätigt selbst, wer er ist. Eine Signatur damit erscheint als nicht vertrauenswürdig, bis der Empfänger ihr vertraut, siehe [Wenn andere der Signatur nicht vertrauen](/help/tool-protect-sign#when-others-do-not-trust-your-signature). Für Empfänger, die den Unterzeichner nicht kennen, ein Zertifikat bei einer Zertifizierungsstelle holen, der sie vertrauen, und es importieren.

### Zertifikat importieren {#import-a-certificate}

1. Unter **Meine Zertifikate** auf **Importieren…** klicken und die .pfx- oder .p12-Datei wählen.
2. Die Datei wird in den Zertifikatsordner kopiert. Das Original bleibt, wo es war; liegt es an einem unsicheren Ort, dort löschen.

PDF4QT lehnt eine Datei ab, die grösser als 1 MB ist, die keinen privaten Schlüssel hat (eine .cer- oder .crt-Datei hat keinen) oder die auf einem anderen Computer im Netzwerk liegt – sie zuerst auf diesen Computer kopieren. Hat der Ordner schon eine andere Datei mit gleichem Namen, die zu importierende Datei umbenennen; eine vorhandene Datei wird nie ersetzt.

### Zertifikat sichern {#back-up-your-certificate}

1. Auf **Ordner öffnen** klicken. Der Dateimanager zeigt den Zertifikatsordner.
2. Die .pfx-Datei an einen sicheren Ort kopieren, zum Beispiel auf einen USB-Stick, der zu Hause bleibt.

Um das Zertifikat auf einem anderen Computer zu verwenden, dort die kopierte Datei importieren. **Nie eine .pfx-Datei an die Empfänger der signierten Dokumente schicken**: Wer die Datei und ihr Passwort hat, kann im Namen des Inhabers signieren und dessen verschlüsselte Dokumente öffnen.

### Zertifikat löschen {#delete-a-certificate}

Das Zertifikat wählen, auf **Löschen** klicken und mit **Zertifikat löschen** bestätigen.

> [!WARNING] Das lässt sich nicht rückgängig machen
> Ohne die Datei lassen sich Dokumente, die für dieses Zertifikat verschlüsselt sind, nicht mehr öffnen. Auch signieren geht damit nicht mehr. Eine Sicherung behalten, auch von einem abgelaufenen Zertifikat. Bereits signierte Dokumente bleiben signiert.

Ein Zertifikat aus dem Systemspeicher und eine Datei eines älteren Programms lassen sich hier nicht löschen.

### Vertrauenswürdige Zertifikate {#trusted-certificates}

Eine Signatur erscheint nur dann als gültig, wenn dem Zertifikat des Unterzeichners oder der ausstellenden Stelle vertraut wird. Die Tabelle zeigt die selbst hinzugefügten Zertifikate (Typ **Benutzer**) und die des Systems (**System**, wenn *Systemzertifikatspeicher verwenden* eingeschaltet ist). Es ist die gleiche Liste wie unter [Einstellungen › Sicherheit](/help/settings-security#trusted-certificates).

- Um jemandem zu vertrauen, die Zertifikatsdatei (.cer, .crt, .der oder .pem) verlangen, auf **Vertrauenswürdiges hinzufügen…** klicken und sie wählen. Das geht auch im Bereich **Signaturen** eines signierten Dokuments, siehe [Digitale Signaturen](/help/signatures#trusted-certificates).
- Um einem hinzugefügten Zertifikat nicht mehr zu vertrauen, es wählen und auf **Entfernen** klicken. Seine Signaturen erscheinen dann nicht mehr als gültig. Zertifikate des Systems lassen sich hier nicht entfernen.

Einem Zertifikat nur vertrauen, wenn sicher ist, wem es gehört. Jede Signatur damit sieht in allen Dokumenten gültig aus.

Die vertrauenswürdigen Zertifikate der älteren PDF4QT-Programme werden nicht übernommen; die weiterhin nötigen neu hinzufügen.

### Wenn etwas nicht klappt {#when-something-does-not-work}

| Was zu sehen ist | Was zu tun ist |
| --- | --- |
| **Zertifikat erstellen** im Formular ist grau | Den Namen, eine gültige E-Mail-Adresse und die Organisation ausfüllen und zweimal das gleiche Passwort eintippen |
| **Erstellen…**, **Importieren…** und **Löschen** sind grau | PDF4QT läuft im [Portabler Modus](/help/portable-mode), in dem kein privater Schlüssel auf den Computer geschrieben wird. PDF4QT normal starten und es dort erledigen. **Ordner öffnen** und die vertrauenswürdigen Zertifikate funktionieren wie gewohnt |
| Nur **Löschen** ist grau | Das Zertifikat ist schreibgeschützt. Den Mauszeiger über den Knopf halten, um den Grund zu lesen |
| **Dieses Zertifikat ist abgelaufen** | Es kann nicht mehr signieren oder verschlüsseln. Ein neues erstellen, aber das alte behalten, um ältere Dokumente zu öffnen |
| *Dieses Zertifikat ist bereits vertrauenswürdig* | Es gibt nichts hinzuzufügen |
| *Die Datei … ist kein Zertifikat (DER oder PEM) auf diesem Computer* | Eine .cer-, .crt-, .der- oder .pem-Datei wählen; eine .pfx-Datei gehört zu **Importieren…** |
