---
title: Einen KI-Assistenten verbinden
category: ai-assistants
order: 10
summary: Über den eingebauten MCP-Server können KI-Assistenten mit den offenen Dokumenten arbeiten.
keywords: ki, künstliche intelligenz, assistent, chatbot, mcp, model context protocol, claude, chatgpt, codex, gemini, copilot, cursor, server, port, token, einrichten, verbinden, nicht verbunden, trennen, ai, artificial intelligence, assistant, chatbot, mcp, model context protocol, claude, chatgpt, codex, gemini, copilot, cursor, server, port, token, setup, connect, not connected, disconnect
related: /ai, /help/ai-permissions, /help/ai-tools
---
PDF4QT hat einen eingebauten Server für das Model Context Protocol (MCP). KI-Assistenten wie Claude, Codex, Gemini, GitHub Copilot oder Cursor verbinden sich damit. Sie können die in PDF4QT geöffneten Dokumente lesen, durchsuchen und bearbeiten – im Rahmen der erteilten Berechtigungen. Was sie können, steht unter [Was Assistenten können](/help/ai-tools).

PDF4QT hat keinen eigenen Assistenten: Auf dem Computer braucht es eines dieser Programme. Es ist nichts verbunden, bis der Server gestartet und der Assistent eingerichtet ist.

## Einen Assistenten verbinden {#connect-an-assistant}

1. In der Seitenleiste des Tabs «Start» auf **KI** klicken.
2. Auf **Server starten** klicken. Der Zustand wechselt zu **Läuft**.
3. Unter **Assistenten verbinden** den gewünschten Assistenten anklicken. Eine Karte zeigt die Schritte dafür, mit einem Befehl oder einer Konfiguration, die für diesen Server vorbereitet ist (und mit dem Zugriffstoken, wenn **Zugriffstoken verlangen** eingeschaltet ist).
4. Auf **Befehl kopieren** klicken und den Befehl in einem Terminal ausführen. Oder auf **Konfiguration kopieren** klicken und sie in die Datei des Assistenten einfügen, die auf der Karte steht.
5. Die letzten Schritte der Karte befolgen: prüfen, ob der Assistent den Server **pdf4qt** auflistet; manche Assistenten müssen neu gestartet werden.
6. Ein Dokument in PDF4QT öffnen und den Assistenten dazu etwas fragen, zum Beispiel *Fasse das Dokument zusammen, das in PDF4QT geöffnet ist.* Der Assistent erscheint unter **Verbundene Assistenten**.

Ein Assistent wird nur einmal eingerichtet. Beim nächsten Mal genügt es, dass der Server läuft: auf **Server starten** klicken oder **Mit PDF4QT starten** einschalten.

Will der Assistent ein Dokument ändern, fragt PDF4QT zuerst nach; siehe [Berechtigungen der Assistenten](/help/ai-permissions).

## Der Server {#the-server}

Die Seite [KI](/ai) zeigt den Zustand des Servers und seine Adresse:

```
http://127.0.0.1:8765/mcp
```

- **Server starten** und **Server stoppen** starten und stoppen ihn. Der Server läuft nur, solange PDF4QT offen ist.
- **Mit PDF4QT starten** startet ihn zusammen mit dem Programm (standardmässig aus).
- **Adresse kopieren** kopiert die Adresse, auch wenn der Server gestoppt ist.

## Die Einrichtung der einzelnen Assistenten {#the-setup-of-each-assistant}

Für Claude Code sieht der Befehl so aus:

```
claude mcp add --transport http pdf4qt http://127.0.0.1:8765/mcp
```

Ist **Zugriffstoken verlangen** eingeschaltet, enthält er auch das Token:

```
claude mcp add --transport http pdf4qt http://127.0.0.1:8765/mcp --header "Authorization: Bearer <token>"
```

Die Seite hat eine Anleitung für jeden dieser Clients:

| Client | So wird er eingerichtet |
| --- | --- |
| Claude Code | Ein Befehl für das Terminal; `claude mcp list` zeigt danach den Server |
| Claude Desktop | Ein Eintrag in `claude_desktop_config.json` (Settings › Developer › Edit Config). Die Verbindung läuft über die Brücke `mcp-remote`, die Node.js braucht; danach Claude Desktop neu starten |
| Codex | Ein Eintrag in `~/.codex/config.toml`. Er erhöht auch die Wartezeit von Codex für Werkzeuge auf 180 Sekunden, damit genug Zeit bleibt, die Fragen von PDF4QT zu beantworten |
| Gemini CLI | Ein Befehl für das Terminal; `gemini mcp list` zeigt danach den Server |
| GitHub Copilot | Ein Eintrag in `mcp.json` von Visual Studio Code (MCP: Open User Configuration) |
| Cursor | Ein Eintrag in `~/.cursor/mcp.json` |
| Anderer Client | Die Adresse, der Header mit dem Token (wenn es verlangt wird) und eine JSON-Konfiguration für jeden anderen MCP-Client |

> [!WARNING] Das Zugriffstoken ist ein Passwort
> Ist **Zugriffstoken verlangen** eingeschaltet, enthalten die Befehle und Konfigurationen das Zugriffstoken. Ein ausgeführter Befehl bleibt im Verlauf des Terminals, eine Konfigurationsdatei bleibt auf der Festplatte. Beides nicht weitergeben. Ist ein Token vielleicht in falsche Hände geraten, ein neues erstellen: Das alte gilt sofort nicht mehr.

## Andere MCP-Clients {#other-mcp-clients}

Jeder Client, der MCP über Streamable HTTP unterstützt, kann sich verbinden. **Anderer Client** wählen:

1. Einen Server vom Typ Streamable HTTP (in manchen Clients «http» genannt) mit der Adresse des Servers hinzufügen.
2. Ist **Zugriffstoken verlangen** eingeschaltet, den Client bei jeder Anfrage den Header `Authorization: Bearer <token>` senden lassen.
3. Oder die JSON-Konfiguration der Seite in die MCP-Konfigurationsdatei des Clients einfügen; die Namen der Schlüssel sind je nach Client verschieden.

PDF4QT versteht die Protokollversionen 2026-07-28, 2025-11-25 und 2025-06-18, darum funktionieren auch ältere Clients. Clients, die nicht nach einem Dokument fragen können, erhalten eine Liste der offenen Dokumente zur Auswahl.

## Einstellungen der Verbindung {#connection-settings}

Der Abschnitt **Verbindung** der Seite «KI» hat diese Einstellungen:

| Einstellung | Standard | Bedeutung |
| --- | --- | --- |
| Port | 8765 | Der Port des Servers (1024–65535) |
| Netzwerkzugriff | Nur dieser Computer | Mit **Fernverbindungen erlauben** können sich andere Computer im Netzwerk verbinden |
| Zugriffstoken verlangen | Aus | Jede Anfrage muss das Zugriffstoken enthalten; bei Fernverbindungen ist das immer eingeschaltet |
| Zugriffstoken | – | Die Knöpfe zeigen das Token, kopieren es und erstellen ein neues. Ein neues Token trennt alle Assistenten; sie brauchen den neuen Befehl |

Ohne Token erreichen nur Programme dieses Computers den Server, und Webseiten in einem Browser werden immer abgewiesen. Das Token einschalten, wenn andere Personen mit eigenen Konten diesen Computer benutzen – siehe [Berechtigungen der Assistenten](/help/ai-permissions).

Eine Änderung der Verbindung startet einen laufenden Server neu. Verwendet ein anderes Programm den Port, meldet es die Seite «KI»; dann einen anderen Port wählen und die Assistenten neu einrichten.

> [!WARNING] Fernverbindungen
> Mit **Fernverbindungen erlauben** können alle im Netzwerk, die Adresse und Token kennen, mit den offenen Dokumenten arbeiten. Die Verbindung ist nicht verschlüsselt – nur in einem vertrauenswürdigen Netzwerk erlauben. Windows fragt eventuell, ob PDF4QT Verbindungen aus dem Netzwerk annehmen darf.

> [!IMPORTANT] Mehrere Fenster
> Der Server läuft in dem Fenster von PDF4QT, das ihn zuerst gestartet hat. Assistenten sehen nur die Dokumente dieses Fensters; in anderen Fenstern meldet die Seite «KI», dass der Server in einem anderen Fenster läuft, und **Anderes Fenster anzeigen** holt es nach vorne.

## Wenn es nicht funktioniert {#when-it-does-not-work}

| Was zu sehen ist | Was tun |
| --- | --- |
| Der Assistent kennt PDF4QT nicht | Die Einrichtung wiederholen und den Assistenten neu starten. Prüfen, ob er den Server **pdf4qt** auflistet |
| Der Assistent kann sich nicht verbinden | Auf der Seite «KI» nachsehen: Beim Server muss **Läuft** stehen. Er stoppt, wenn PDF4QT geschlossen wird |
| Früher hat es funktioniert | Der Port wurde geändert oder ein neues Token erstellt. Den Befehl oder die Konfiguration neu kopieren und die alte Version ersetzen |
| *Port … wird von einem anderen Programm verwendet* | Auf **Port ändern** klicken, eine andere Nummer eingeben, den Server starten und die Assistenten neu einrichten |
| *Der Server läuft in einem anderen PDF4QT-Fenster* | Der Assistent sieht die Dokumente jenes Fensters. Auf **Anderes Fenster anzeigen** klicken oder den Server dort stoppen und hier starten |
| Der Assistent sieht kein Dokument | Das Dokument in dem Fenster von PDF4QT öffnen, in dem der Server läuft |
| Der Assistent sagt, dass er etwas nicht tun darf | Die Berechtigung steht auf **Ablehnen**, oder die Anfrage wurde abgelehnt. Siehe [Berechtigungen der Assistenten](/help/ai-permissions) |

## Wer verbunden ist {#who-is-connected}

**Verbundene Assistenten** listet die Assistenten auf, die den Server in den letzten 30 Minuten benutzt haben oder eine Verbindung offen halten, mit ihrem Computer und der Zeit der Verbindung. Ein Assistent, der PDF4QT 30 Minuten lang nicht benutzt hat, verschwindet aus der Liste und erscheint mit seiner nächsten Anfrage wieder.

- **Trennen** beendet die Sitzung eines Assistenten: Seine laufenden Anfragen werden abgebrochen, und die Erlaubnis zum Lesen wird vergessen. Mit der nächsten Anfrage kann sich der Assistent wieder verbinden.
- **Alle trennen** macht das für alle Assistenten.
- Um einen Assistenten dauerhaft zu sperren, **Zugriffstoken verlangen** einschalten und auf **Neues Token erstellen…** klicken (die kreisförmigen Pfeile neben dem Token): Jeder Assistent ohne das neue Token wird abgewiesen. Danach die Assistenten, die bleiben sollen, mit dem neuen Befehl einrichten.

**Letzte Aktivitäten** listet die letzten Anfragen der Assistenten auf und wie sie ausgegangen sind; **Leeren** leert die Liste. Was die Zustände bedeuten, steht unter [Berechtigungen der Assistenten](/help/ai-permissions).
