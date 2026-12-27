---
title: Portable mode
category: settings
order: 20
summary: Run PDF4QT without writing settings or history to the computer.
keywords: portable, usb, stick, no installation, nothing saved, no traces, memory, private, privacy, borrowed computer
related: /help/data-storage, /help/open-documents, /help/settings
---
In the portable mode PDF4QT writes nothing to the disk of the computer: no settings, no history and no thumbnails. Everything is kept in memory and it is gone when PDF4QT is closed. Use it on a computer that is not yours, or when you want to leave no history of your documents.

## Start the portable mode

Start PDF4QT with the option `--portable` from the command line of your system:

```
PDF4QT --portable
```

To start it by a double-click on Windows, make a shortcut to PDF4QT, open its properties and add a space and `--portable` at the end of the field **Target**.

You know that the mode is on by the tag **Portable** next to the version at the bottom of the pages of the Home tab, and by the banner *Portable mode – settings and history are kept only until PDF4QT closes*. The mode is chosen at the start; it cannot be turned on in a running window.

## What is different

- PDF4QT starts with the default settings. [Settings](/settings/general) says *Changes apply at once and are kept until PDF4QT closes.*, and [Settings › Storage](/settings/storage) shows the state *Portable – nothing is written*.
- The Recent history, saved workspaces and bookmarks last only until PDF4QT is closed.
- The window does not receive files of other starts of PDF4QT, and it does not pass its own files to another window.
- The access token of the AI server is new at every start.
- No log files are written; the messages go only to the standard error output.
- Your digital IDs (certificate files .pfx) stay in the certificate folder of your user account: Encrypt with Certificate lists them and uses them as usual. **Create Certificate…** and **Import…** are not available: a new private key would stay on a computer that you may only borrow and that may not be safe. Create or import your certificate in PDF4QT started without `--portable`. The details of a certificate that PDF4QT remembers after its first use last only until PDF4QT is closed.

Together with `--config <folder>` the portable mode still writes nothing: the folder is not created and its settings are not read. Only the digital IDs in it are used instead of those of your user account.

## Take your settings with you

1. On your own computer, open [Settings › Storage](/settings/storage) and click **Export…**. Save the backup, for example on your USB stick.
2. On the other computer, start PDF4QT with `--portable`, open Settings › Storage, click **Import…** and choose the backup. It is loaded into the running PDF4QT only; nothing is written to the computer.
3. If you changed something that you want to keep, click **Export…** again before you close PDF4QT.

When PDF4QT may write to your USB stick, use the option `--config` with a folder of the stick instead: the settings and the history are kept there. See [Another folder for the data](/help/data-storage#another-folder-for-the-data).

See [Where PDF4QT keeps your data](/help/data-storage).

> [!TIP] Your documents are not affected
> The portable mode concerns only the data of PDF4QT. Documents you save are saved as usual, to the place you choose.
