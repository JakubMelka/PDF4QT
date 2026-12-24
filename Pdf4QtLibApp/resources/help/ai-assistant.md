---
title: Connect an AI assistant
category: ai-assistants
order: 10
summary: The built-in MCP server lets AI assistants work with your open documents.
keywords: ai, artificial intelligence, assistant, chatbot, mcp, model context protocol, claude, chatgpt, codex, gemini, copilot, cursor, server, port, token, setup, connect, not connected, disconnect
related: /ai, /help/ai-permissions, /help/ai-tools
---
PDF4QT has a built-in server of the Model Context Protocol (MCP). AI assistants such as Claude, Codex, Gemini, GitHub Copilot or Cursor connect to it and can read, search and edit the documents you have open in PDF4QT, within the permissions you allow. What they can do is described in [What assistants can do](/help/ai-tools).

PDF4QT has no assistant of its own: you need one of these applications on your computer. Nothing is connected until you start the server and set up the assistant.

## Connect an assistant

1. Click **AI** in the sidebar of the Home tab.
2. Click **Start Server**. The state changes to **Running**.
3. In **Connect an assistant**, click your assistant. A card shows the steps for it, with a command or a configuration prepared for this server (and with the access token, when **Require access token** is on).
4. Click **Copy Command** and run the command in a terminal, or click **Copy Configuration** and put it into the file of your assistant that the card names.
5. Follow the last steps of the card: check that the assistant lists the server **pdf4qt**; some assistants must be started again.
6. Open a document in PDF4QT and ask the assistant about it, for example *Summarize the document that is open in PDF4QT.* The assistant appears in **Connected assistants**.

You set up an assistant only once. The next time it is enough that the server runs: click **Start Server**, or turn on **Start with PDF4QT**.

When the assistant wants to change a document, PDF4QT asks you first; see [Permissions of assistants](/help/ai-permissions).

## The server

The page [AI](/ai) shows the state of the server and its address:

```
http://127.0.0.1:8765/mcp
```

- **Start Server** and **Stop Server** start and stop it. The server runs only while PDF4QT is open.
- **Start with PDF4QT** starts it with the application (off by default).
- **Copy Address** copies the address, also when the server is stopped.

## The setup of each assistant

For Claude Code the command looks like this:

```
claude mcp add --transport http pdf4qt http://127.0.0.1:8765/mcp
```

With **Require access token** on, it also carries your token:

```
claude mcp add --transport http pdf4qt http://127.0.0.1:8765/mcp --header "Authorization: Bearer <token>"
```

The page has a setup for each of these clients:

| Client | How it is set up |
| --- | --- |
| Claude Code | A command for the terminal; `claude mcp list` then shows the server |
| Claude Desktop | An entry of `claude_desktop_config.json` (Settings › Developer › Edit Config). It connects through the bridge `mcp-remote`, which needs Node.js; restart Claude Desktop afterwards |
| Codex | An entry of `~/.codex/config.toml`. It also raises the tool timeout of Codex to 180 seconds, so that you have time to answer the questions of PDF4QT |
| Gemini CLI | A command for the terminal; `gemini mcp list` then shows the server |
| GitHub Copilot | An entry of `mcp.json` of Visual Studio Code (MCP: Open User Configuration) |
| Cursor | An entry of `~/.cursor/mcp.json` |
| Other client | The address, the header with the token (when it is required), and a JSON configuration for any other MCP client |

> [!WARNING] The access token is a password
> With **Require access token** on, the commands and configurations contain your access token. A command you run stays in the shell history of your terminal, and a configuration file stays on the disk. Do not share them. When a token may have leaked, create a new one: the old one stops working at once.

## Other MCP clients

Any client that supports MCP over Streamable HTTP can connect. Choose **Other client**:

1. Add a server of type Streamable HTTP (called “http” in some clients) with the address of the server.
2. When **Require access token** is on, let the client send the header `Authorization: Bearer <token>` with every request.
3. Or add the JSON configuration of the page to the MCP configuration file of the client; the key names differ between clients.

PDF4QT understands the protocol versions 2026-07-28, 2025-11-25 and 2025-06-18, so older clients work too. Clients that cannot ask you to choose a document get a list of the open documents to choose from.

## Connection settings

The section **Connection** of the page AI has these settings:

| Setting | Default | Meaning |
| --- | --- | --- |
| Port | 8765 | The port of the server (1024–65535) |
| Network access | This computer only | **Allow remote connections** lets other computers of your network connect |
| Require access token | Off | Every request must carry the access token; with remote connections it is always on |
| Access token | – | Its buttons show the token, copy it and create a new one. A new token disconnects all assistants; they need the new command |

Without the token, only programs of this computer reach the server, and web pages in a browser are always refused. Turn the token on when other people use this computer with their own accounts – see [Permissions of assistants](/help/ai-permissions).

A change of the connection restarts a running server. When another program uses the port, the page AI says so; choose another port and set up your assistants again.

> [!WARNING] Remote connections
> With **Allow remote connections**, everyone on your network who knows the address and the token can work with your open documents. The connection is not encrypted – allow it only on a network you trust. Windows may ask whether PDF4QT may accept connections from the network.

> [!IMPORTANT] More windows
> The server runs in the window of PDF4QT that started it first. Assistants see only the documents of that window; the page AI of other windows tells you that the server runs in another window, and **Show Other Window** brings it to the front.

## When it does not work

| What you see | What to do |
| --- | --- |
| The assistant does not know PDF4QT | Repeat the setup and start the assistant again. Check that it lists the server **pdf4qt** |
| The assistant cannot connect | Look at the page AI: the server must be **Running**. It stops when you close PDF4QT |
| It worked before | The port was changed or a new token was created. Copy the command or the configuration again and replace the old one |
| *Port … is used by another program* | Click **Change Port**, enter another number, start the server and set up your assistants again |
| *The server runs in another PDF4QT window* | The assistant sees the documents of that window. Click **Show Other Window**, or stop the server there and start it here |
| The assistant sees no document | Open the document in the window of PDF4QT that runs the server |
| The assistant says that it may not do something | The permission is **Deny**, or you denied the request. See [Permissions of assistants](/help/ai-permissions) |

## Who is connected

**Connected assistants** lists the assistants that used the server in the last 30 minutes or keep a connection open to it, with their computers and the time they connected. An assistant that has not used PDF4QT for 30 minutes disappears from the list and comes back with its next request.

- **Disconnect** ends the session of one assistant: its running requests are canceled and its read approval is forgotten. The assistant can connect again with its next request.
- **Disconnect All** does it for all assistants.
- To block an assistant for good, turn on **Require access token** and click **Create New Token…** (the circular arrows next to the token): every assistant without the new token is refused. Then set up the assistants you want to keep with the new command.

**Recent activity** lists the last requests of the assistants and how they ended; **Clear** empties the list. The meaning of the states is in [Permissions of assistants](/help/ai-permissions).
