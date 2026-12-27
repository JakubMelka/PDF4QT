---
title: Where PDF4QT keeps your data
category: settings
order: 30
summary: One database of your settings and history, shared by all windows, its backup, the older files and the logs.
keywords: database, data, storage, settings database, state, history, logs, log file, folder, backup, restore, export settings, import settings, new computer, transfer settings, older files, other database files, config, profile, second profile, another folder, usb, delete, damaged, read only, in memory, try again
related: /settings/storage, /about, /help/portable-mode, /help/open-documents, /help/settings
---
PDF4QT keeps your settings, the history of documents, pinned files, workspaces and the thumbnails of pages in one database file of your user account. All open windows of PDF4QT use the same file, so a change made in one window is seen in the others at once. Settings are saved as soon as you change them; there is nothing to confirm. Your documents are never stored there, only their paths.

## Settings › Storage

[Settings › Storage](/settings/storage) shows where your data are and what you can do with them:

| Card | What it shows |
| --- | --- |
| Settings database | **Location** – the file of the database, **Show in Folder** opens its folder; **State** – how PDF4QT uses the file |
| Backup | **Export settings** and **Import settings** – a backup of everything in one file, see below |
| Other database files | The files of other versions of PDF4QT, see below |

The **State** is one of these:

| State | Meaning |
| --- | --- |
| Saved on this computer | The normal state: every window uses this file and sees each change at once |
| Portable – nothing is written | The [portable mode](/help/portable-mode): settings and history live in memory until PDF4QT closes |
| Read only – newer version | A newer PDF4QT saved the settings; this version reads them, but does not change them |
| In memory – kept until PDF4QT closes | The database could not be opened; changes are kept only until PDF4QT closes |

## When the database cannot be used

A banner at the top of the pages of the Home tab tells you when something is wrong with the database:

| Banner | What happened | What you can do |
| --- | --- | --- |
| Settings could not be opened – changes are kept only until PDF4QT closes | The database is used by another program or it cannot be read. PDF4QT started with the default settings in memory | **Try Again**, or **Show in Folder** to look at the file |
| Settings are read only – they were saved by a newer PDF4QT | A newer version wrote the file. This version reads it, but does not change it, so the newer version keeps working; your changes last until PDF4QT closes | **Check for Updates** and use the newer version |
| The settings were damaged and have been reset | PDF4QT kept the damaged file under another name and created a new one with the default settings. Your documents are not affected | **Import…** a backup when you have one; **Dismiss** closes the banner, **Show in Folder** shows the damaged file |

## Backup of the settings

A backup is one file with everything PDF4QT keeps for you: the settings, the shortcuts, the Recent files and folders, the workspaces, the bookmarks, the trusted certificates, the pinned tools, the tool history and the styles of the annotations. It contains the paths of your documents, not the documents.

### Make a backup

1. Open [Settings › Storage](/settings/storage) and click **Export…**.
2. Choose the folder and the name of the file (it ends with *.pdf4qt-backup*).
3. The bar *Settings exported to “…”* says that it is done; **Show in Folder** shows the file.

You can keep working in other windows of PDF4QT meanwhile. The next Export… or Import… starts in the folder you used last.

### Use a backup, also on another computer

**Import…** replaces all current settings and history with the backup, and it cannot be undone. Export the current settings first when you may want them back.

1. Open [Settings › Storage](/settings/storage) and click **Import…**. Choose the file.
2. Read the question *Import settings from the backup?*. It shows the file, the date and the version of the backup. *The backup weakens these security settings* lists every setting that would be less safe than now, for example **Allow application launch** Off → On, also the settings of the [AI assistants](/help/ai-permissions): looser permissions, **Allow remote connections** and **Start with PDF4QT** turned on, **Require access token** turned off.
3. Certificates of the backup that PDF4QT does not trust yet are listed with their SHA-256 fingerprints. They are trusted only when you check **Also trust the … certificates of the backup** – otherwise your current trusted certificates stay.
4. Click **Import Settings**. Other open windows of PDF4QT use the imported settings at once.

A backup of an older PDF4QT is updated first. A backup of a newer PDF4QT, a damaged file, a file larger than 128 MB or a file that is not a backup of PDF4QT is refused and nothing is changed. The activity log of the AI assistants is not a part of a backup.

## Files of other versions

Each version of the database has its own file. A new version of PDF4QT starts from a copy of the file of the older version, which stays untouched, so you can go back to the older version. *Other database files* in [Settings › Storage](/settings/storage) lists these files with the version of PDF4QT that uses them, their size and date, for example *PDF4QT 2.0 · 2.4 MB · Oct 12, 2026*.

When you do not need the older version any more, you can delete its file: **Delete…** asks *Delete the older database file?* and **Delete File** removes it. That version then starts with the default settings. A file that a running PDF4QT uses cannot be deleted. The file of a newer version has the tag *Newer version* and it cannot be deleted here: the newer PDF4QT keeps it up to date.

## Another folder for the data

Start PDF4QT with the option `--config` to keep the settings, the history, the workspaces, the digital IDs and the logs in a folder of your choice, for example on a USB stick or for a second profile with its own settings:

```
PDF4QT --config D:\PDF4QT-Data
```

- The folder is created when it does not exist. A relative path is relative to the current folder of the command line. A folder whose name starts with `-` is written as `--config=-name`.
- When the folder cannot be used – it is a file, it cannot be created or written to, or its name is missing – PDF4QT says so and does not start. It never uses your normal settings instead.
- Each folder is a profile of its own. A file opened with `--config` goes to the running window of the same folder, never to a window with other settings. To open files of a profile, always start PDF4QT with its `--config`; a double-click on a file uses the normal folder.
- To start a profile by a double-click on Windows, make a shortcut to PDF4QT, open its properties and add `--config` and the folder at the end of the field **Target**. Put a folder with spaces in quotation marks.
- The environment variable `PDF4QT_APP_DATA_DIRECTORY` sets the folder too; the option wins when both are given.
- The languages of the text recognition you download are shared by all profiles and stay in your user account.

To write nothing at all, use the [portable mode](/help/portable-mode).

## Digital IDs

Your certificate files (.pfx) that [Encrypt with Certificate](/help/tool-protect-certificate-encrypt) lists, creates and imports are files of your user account, not a part of the database: the folder *certificates* of the roaming data of PDF4QT. They are not a part of a backup, so keep your own copy of them – a document encrypted with a certificate cannot be opened without it. The certificate folders of the older PDF4QT Editor and Viewer are read too, never changed; PDF4QT offers to copy such a file into its own folder. The database keeps only the public part of a certificate after its first use (the name, the organization and the date of validity), never its private key or password. A profile of PDF4QT with [its own data folder](#another-folder-for-the-data) keeps its certificates in the folder *certificates* there.

## Logs

PDF4QT writes a log file for every day; you may be asked for it when you report a problem. Logs are kept for 7 days and they take at most 10 MB. The page [About](/about) shows the folders of the settings and of the logs in **Build information**. Access tokens, passwords and the content of documents are never written to the logs.

> [!NOTE] Settings of older versions
> The settings and the history of the older applications PDF4QT Viewer and Editor are not imported.
