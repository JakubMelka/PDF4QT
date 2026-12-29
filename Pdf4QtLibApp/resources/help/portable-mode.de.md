---
title: Portabler Modus
category: settings
order: 20
summary: PDF4QT verwenden, ohne Einstellungen oder Verlauf auf den Computer zu schreiben.
keywords: portabel, portabler modus, usb, stick, ohne installation, nichts gespeichert, keine spuren, arbeitsspeicher, privat, privatsphäre, fremder computer, ausgeliehener computer, portable, no installation, nothing saved, no traces, memory, private, privacy, borrowed computer
related: /help/data-storage, /help/open-documents, /help/settings
---
Im portablen Modus schreibt PDF4QT nichts auf die Festplatte des Computers: keine Einstellungen, keinen Verlauf und keine Miniaturen. Alles bleibt im Arbeitsspeicher und ist weg, sobald PDF4QT geschlossen wird. Geeignet für einen fremden Computer oder wenn kein Verlauf der Dokumente zurückbleiben soll.

## Portablen Modus starten {#start-the-portable-mode}

PDF4QT auf der Kommandozeile des Systems mit der Option `--portable` starten:

```
PDF4QT --portable
```

Um ihn unter Windows mit einem Doppelklick zu starten, eine Verknüpfung zu PDF4QT erstellen, ihre Eigenschaften öffnen und am Ende des Felds **Ziel** einen Leerschlag und `--portable` anfügen.

Dass der Modus eingeschaltet ist, zeigen die Bezeichnung **Portabel** neben der Version unten auf den Seiten des Tabs «Start» und das Banner *Portabler Modus – Einstellungen und Verlauf bleiben nur bis zum Schliessen von PDF4QT erhalten*. Der Modus wird beim Start gewählt; in einem laufenden Fenster lässt er sich nicht einschalten.

## Was anders ist {#what-is-different}

- PDF4QT startet mit den Standardeinstellungen. In den [Einstellungen](/settings/general) steht *Änderungen gelten sofort und bleiben erhalten, bis PDF4QT geschlossen wird.*, und [Einstellungen › Speicher](/settings/storage) zeigt den Zustand *Portabel – nichts wird gespeichert*.
- Der Verlauf «Zuletzt verwendet», gespeicherte Arbeitsbereiche und Lesezeichen bleiben nur, bis PDF4QT geschlossen wird.
- Das Fenster übernimmt keine Dateien von anderen Starts von PDF4QT und gibt seine eigenen Dateien nicht an ein anderes Fenster weiter.
- Das Zugriffstoken des KI-Servers ist bei jedem Start neu.
- Es werden keine Protokolldateien geschrieben; die Meldungen gehen nur an die Standardfehlerausgabe.
- Die eigenen digitalen IDs (Zertifikatsdateien .pfx) bleiben im Zertifikatsordner des Benutzerkontos: «Mit Zertifikat verschlüsseln» listet sie auf und verwendet sie wie üblich. **Zertifikat erstellen…** und **Importieren…** sind nicht verfügbar: Ein neuer privater Schlüssel bliebe auf einem Computer zurück, der vielleicht nur ausgeliehen und vielleicht nicht sicher ist. Das Zertifikat in einem ohne `--portable` gestarteten PDF4QT erstellen oder importieren. Die Angaben zu einem Zertifikat, die sich PDF4QT nach der ersten Verwendung merkt, bleiben nur, bis PDF4QT geschlossen wird.

Auch zusammen mit `--config <folder>` schreibt der portable Modus nichts: Der Ordner wird nicht erstellt, und seine Einstellungen werden nicht gelesen. Nur die digitalen IDs darin werden anstelle jener des Benutzerkontos verwendet.

## Einstellungen mitnehmen {#take-your-settings-with-you}

1. Auf dem eigenen Computer [Einstellungen › Speicher](/settings/storage) öffnen und auf **Exportieren…** klicken. Die Sicherung speichern, zum Beispiel auf dem USB-Stick.
2. Auf dem anderen Computer PDF4QT mit `--portable` starten, «Einstellungen › Speicher» öffnen, auf **Importieren…** klicken und die Sicherung wählen. Sie wird nur ins laufende PDF4QT geladen; auf den Computer wird nichts geschrieben.
3. Wurde etwas geändert, das erhalten bleiben soll, vor dem Schliessen von PDF4QT nochmals auf **Exportieren…** klicken.

Darf PDF4QT auf den USB-Stick schreiben, stattdessen die Option `--config` mit einem Ordner auf dem Stick verwenden: Einstellungen und Verlauf bleiben dann dort. Siehe [Anderer Ordner für die Daten](/help/data-storage#another-folder-for-the-data).

Siehe [Wo PDF4QT die Daten aufbewahrt](/help/data-storage).

> [!TIP] Dokumente sind nicht betroffen
> Der portable Modus betrifft nur die Daten von PDF4QT. Dokumente werden wie üblich gespeichert, am gewählten Ort.
