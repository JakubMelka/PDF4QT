---
title: Wo PDF4QT die Daten aufbewahrt
category: settings
order: 30
summary: Eine Datenbank für Einstellungen und Verlauf, gemeinsam für alle Fenster, dazu Sicherung, ältere Dateien und Protokolle.
keywords: datenbank, daten, speicher, einstellungsdatenbank, status, verlauf, protokolle, protokolldatei, ordner, sicherung, wiederherstellen, einstellungen exportieren, einstellungen importieren, neuer computer, einstellungen übertragen, ältere dateien, andere datenbankdateien, konfiguration, profil, zweites profil, anderer ordner, usb, löschen, beschädigt, schreibgeschützt, im arbeitsspeicher, erneut versuchen, database, data, storage, settings database, state, history, logs, log file, folder, backup, restore, export settings, import settings, new computer, transfer settings, older files, other database files, config, profile, second profile, another folder, usb, delete, damaged, read only, in memory, try again
related: /settings/storage, /about, /help/portable-mode, /help/open-documents, /help/settings
---
PDF4QT bewahrt die Einstellungen, den Verlauf der Dokumente, angeheftete Dateien, Arbeitsbereiche und die Miniaturen der Seiten in einer einzigen Datenbankdatei des Benutzerkontos auf. Alle offenen Fenster von PDF4QT verwenden die gleiche Datei. Eine Änderung in einem Fenster ist deshalb sofort auch in den anderen zu sehen. Einstellungen werden sofort beim Ändern gespeichert, es gibt nichts zu bestätigen. Dokumente werden dort nie gespeichert, nur ihre Pfade.

## Einstellungen › Speicher {#settings-storage}

[Einstellungen › Speicher](/settings/storage) zeigt, wo die Daten liegen und was sich damit machen lässt:

| Karte | Was sie zeigt |
| --- | --- |
| Einstellungsdatenbank | **Speicherort** – die Datei der Datenbank, **Im Ordner anzeigen** öffnet ihren Ordner; **Status** – wie PDF4QT die Datei verwendet |
| Sicherung | **Einstellungen exportieren** und **Einstellungen importieren** – eine Sicherung von allem in einer Datei, siehe unten |
| Andere Datenbankdateien | Die Dateien anderer Versionen von PDF4QT, siehe unten |

Als **Status** steht dort eine dieser Angaben:

| Status | Bedeutung |
| --- | --- |
| Auf diesem Computer gespeichert | Der Normalfall: Jedes Fenster verwendet diese Datei und sieht jede Änderung sofort |
| Portabel – nichts wird gespeichert | Der [Portabler Modus](/help/portable-mode): Einstellungen und Verlauf bleiben im Arbeitsspeicher, bis PDF4QT geschlossen wird |
| Schreibgeschützt – neuere Version | Ein neueres PDF4QT hat die Einstellungen gespeichert; diese Version liest sie, ändert sie aber nicht |
| Im Arbeitsspeicher – bis zum Schliessen von PDF4QT | Die Datenbank konnte nicht geöffnet werden; Änderungen bleiben nur bis zum Schliessen von PDF4QT erhalten |

## Wenn die Datenbank nicht verwendet werden kann {#when-the-database-cannot-be-used}

Stimmt etwas mit der Datenbank nicht, erscheint im Tab «Start» oben auf den Seiten ein Hinweis:

| Hinweis | Was passiert ist | Was tun |
| --- | --- | --- |
| Einstellungen konnten nicht geöffnet werden – Änderungen bleiben nur bis zum Schliessen von PDF4QT erhalten | Ein anderes Programm verwendet die Datenbank, oder sie ist nicht lesbar. PDF4QT ist mit den Standardeinstellungen im Arbeitsspeicher gestartet | **Erneut versuchen**, oder mit **Im Ordner anzeigen** die Datei ansehen |
| Einstellungen sind schreibgeschützt – sie wurden mit einem neueren PDF4QT gespeichert | Eine neuere Version hat die Datei geschrieben. Diese Version liest sie, ändert sie aber nicht, damit die neuere Version weiter funktioniert; Änderungen gelten bis zum Schliessen von PDF4QT | **Nach Updates suchen** und die neuere Version verwenden |
| Die Einstellungen waren beschädigt und wurden zurückgesetzt | PDF4QT hat die beschädigte Datei unter einem anderen Namen behalten und eine neue mit den Standardeinstellungen erstellt. Die Dokumente sind nicht betroffen | Falls vorhanden, eine Sicherung **Importieren**; **Schliessen** blendet den Hinweis aus, **Im Ordner anzeigen** zeigt die beschädigte Datei |

## Sicherung der Einstellungen {#backup-of-the-settings}

Eine Sicherung ist eine einzige Datei mit allem, was PDF4QT aufbewahrt: Einstellungen, Tastenkürzel, zuletzt verwendete Dateien und Ordner, Arbeitsbereiche, Lesezeichen, vertrauenswürdige Zertifikate, angeheftete Werkzeuge, Werkzeugverlauf und die Stile der Kommentare. Sie enthält die Pfade der Dokumente, nicht die Dokumente selbst.

### Sicherung erstellen {#make-a-backup}

1. [Einstellungen › Speicher](/settings/storage) öffnen und auf **Exportieren** klicken.
2. Den Ordner und den Namen der Datei wählen (sie endet auf *.pdf4qt-backup*).
3. Die Leiste *Einstellungen nach «…» exportiert* meldet, dass es geklappt hat; **Im Ordner anzeigen** zeigt die Datei.

In anderen Fenstern von PDF4QT kann währenddessen weitergearbeitet werden. Das nächste Exportieren oder Importieren startet im zuletzt verwendeten Ordner.

### Sicherung verwenden, auch auf einem anderen Computer {#use-a-backup-also-on-another-computer}

**Importieren** ersetzt alle aktuellen Einstellungen und den Verlauf durch die Sicherung. Das lässt sich nicht rückgängig machen. Werden die aktuellen Einstellungen vielleicht noch gebraucht, diese zuerst exportieren.

1. [Einstellungen › Speicher](/settings/storage) öffnen und auf **Importieren** klicken. Die Datei wählen.
2. Die Frage *Einstellungen aus der Sicherung importieren?* lesen. Sie zeigt Datei, Datum und Version der Sicherung. *Die Sicherung schwächt diese Sicherheitseinstellungen* führt jede Einstellung auf, die danach weniger sicher wäre als jetzt, zum Beispiel **Starten von Programmen erlauben** Aus → Ein. Dazu gehören auch die Einstellungen der [KI-Assistenten](/help/ai-permissions): lockerere Berechtigungen, **Fernverbindungen erlauben** und **Mit PDF4QT starten** eingeschaltet, **Zugriffstoken verlangen** ausgeschaltet.
3. Zertifikate der Sicherung, denen PDF4QT noch nicht vertraut, sind mit ihren SHA-256-Fingerabdrücken aufgeführt. Diesen wird nur vertraut, wenn **Auch den … Zertifikaten der Sicherung vertrauen** angehakt ist – sonst bleiben die aktuellen vertrauenswürdigen Zertifikate.
4. Auf **Einstellungen importieren** klicken. Andere offene Fenster von PDF4QT verwenden die importierten Einstellungen sofort.

Eine Sicherung aus einem älteren PDF4QT wird zuerst aktualisiert. Eine Sicherung aus einem neueren PDF4QT, eine beschädigte Datei, eine Datei über 128 MB oder eine Datei, die keine Sicherung von PDF4QT ist, wird abgelehnt, und nichts ändert sich. Das Aktivitätsprotokoll der KI-Assistenten gehört nicht zur Sicherung.

## Dateien anderer Versionen {#files-of-other-versions}

Jede Version der Datenbank hat ihre eigene Datei. Eine neue Version von PDF4QT beginnt mit einer Kopie der Datei der älteren Version. Die alte Datei bleibt unberührt, eine Rückkehr zur älteren Version ist also möglich. *Andere Datenbankdateien* unter [Einstellungen › Speicher](/settings/storage) führt diese Dateien auf, mit der Version von PDF4QT, die sie verwendet, mit Grösse und Datum, zum Beispiel *PDF4QT 2.0 · 2.4 MB · 12. Okt. 2026*.

Wird die ältere Version nicht mehr gebraucht, kann ihre Datei gelöscht werden: Bei **Löschen** erscheint die Frage *Ältere Datenbankdatei löschen?*, und **Datei löschen** entfernt sie. Jene Version startet danach mit den Standardeinstellungen. Eine Datei, die ein laufendes PDF4QT verwendet, kann nicht gelöscht werden. Die Datei einer neueren Version trägt den Vermerk *Neuere Version* und kann hier nicht gelöscht werden: Das neuere PDF4QT hält sie aktuell.

## Anderer Ordner für die Daten {#another-folder-for-the-data}

PDF4QT mit der Option `--config` starten, um Einstellungen, Verlauf, Arbeitsbereiche, digitale IDs und Protokolle in einem frei gewählten Ordner aufzubewahren, zum Beispiel auf einem USB-Stick oder für ein zweites Profil mit eigenen Einstellungen:

```
PDF4QT --config D:\PDF4QT-Data
```

- Der Ordner wird erstellt, wenn es ihn nicht gibt. Ein relativer Pfad gilt ab dem aktuellen Ordner der Kommandozeile. Ein Ordner, dessen Name mit `-` beginnt, wird als `--config=-name` geschrieben.
- Kann der Ordner nicht verwendet werden – er ist eine Datei, lässt sich nicht erstellen oder beschreiben, oder der Name fehlt –, meldet PDF4QT das und startet nicht. Es verwendet nie stattdessen die normalen Einstellungen.
- Jeder Ordner ist ein eigenes Profil. Eine mit `--config` geöffnete Datei geht an das laufende Fenster des gleichen Ordners, nie an ein Fenster mit anderen Einstellungen. Um Dateien eines Profils zu öffnen, PDF4QT immer mit dessen `--config` starten; ein Doppelklick auf eine Datei verwendet den normalen Ordner.
- Um ein Profil unter Windows per Doppelklick zu starten, eine Verknüpfung zu PDF4QT erstellen, ihre Eigenschaften öffnen und im Feld **Ziel** am Ende `--config` und den Ordner anfügen. Einen Ordner mit Leerzeichen in Anführungszeichen setzen.
- Auch die Umgebungsvariable `PDF4QT_APP_DATA_DIRECTORY` legt den Ordner fest; ist beides angegeben, gilt die Option.
- Heruntergeladene Sprachen der Texterkennung gelten für alle Profile gemeinsam und bleiben im Benutzerkonto.

Soll gar nichts geschrieben werden, den [Portabler Modus](/help/portable-mode) verwenden.

## Digitale IDs {#digital-ids}

Die Zertifikatsdateien (.pfx), die [Mit Zertifikat verschlüsseln](/help/tool-protect-certificate-encrypt) auflistet, erstellt und importiert, sind Dateien des Benutzerkontos und nicht Teil der Datenbank. Sie liegen im Ordner *certificates* der Roaming-Daten von PDF4QT. In einer Sicherung sind sie nicht enthalten. Deshalb eine eigene Kopie davon aufbewahren – ein mit einem Zertifikat verschlüsseltes Dokument lässt sich ohne dieses nicht öffnen. Die Zertifikatsordner der älteren Programme PDF4QT Editor und Viewer werden ebenfalls gelesen, aber nie geändert; PDF4QT bietet an, eine solche Datei in den eigenen Ordner zu kopieren. Die Datenbank behält nach der ersten Verwendung nur den öffentlichen Teil eines Zertifikats (Name, Organisation und Gültigkeitsdatum), nie den privaten Schlüssel oder das Passwort. Ein Profil von PDF4QT mit [eigenem Datenordner](#another-folder-for-the-data) bewahrt seine Zertifikate dort im Ordner *certificates* auf.

## Protokolle {#logs}

PDF4QT schreibt für jeden Tag eine Protokolldatei. Beim Melden eines Problems wird vielleicht danach gefragt. Protokolle werden 7 Tage aufbewahrt und belegen höchstens 10 MB. Die Seite [Über](/about) zeigt unter **Build-Informationen** die Ordner der Einstellungen und der Protokolle. Zugriffstoken, Passwörter und der Inhalt von Dokumenten werden nie in die Protokolle geschrieben.

> [!NOTE] Einstellungen älterer Versionen
> Die Einstellungen und der Verlauf der älteren Programme PDF4QT Viewer und Editor werden nicht importiert.
