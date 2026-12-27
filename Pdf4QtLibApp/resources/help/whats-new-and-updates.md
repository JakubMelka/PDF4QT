---
title: What's New and updates
category: getting-started
order: 50
summary: The release notes of every version, the check for a newer version and how to install it.
keywords: update, upgrade, new version, latest version, install, download, release, changelog, release notes, github, check for updates, which version, about, libraries, licenses, third-party notices
related: /whats-new, /about, /settings/general#check-for-updates
---
The page [What's New](/whats-new) shows what changed in the version you are running: its overview, the highlights, the new tools and the fixed issues. **Read full release notes** opens all notes of the release, **Explore new tools** goes to the new tools.

The number of your version is at the bottom of the pages of the Home tab. The page [About](/about) shows it with the information about the build and with the open-source libraries of PDF4QT; **Third-party notices** there shows the texts of their licenses that are a part of the installation, also without a connection to the internet.

## Update to a newer version

1. Open [What's New](/whats-new). The card **Update status** says whether a newer version exists. Click **Check for updates** to ask right now.
2. When *PDF4QT … is available*, click **Download from GitHub**. The page of the release opens in your web browser.
3. Download the file for your system there.
4. Save your documents, close all windows of PDF4QT and install the downloaded version.

PDF4QT never downloads or installs anything by itself. Your settings and history are kept, see [Files of other versions](/help/data-storage#files-of-other-versions).

## Earlier versions

The card **Version history** lists the releases. Click a version to see its changes; **View all** shows the whole list and **Show less** collapses it again. The version you are running has a dot.

## Check for updates

PDF4QT asks GitHub at most once a day whether a newer version is available. It only shows the answer: no window or notification opens. The card **Update status** on What's New shows the result:

| State | Meaning |
| --- | --- |
| Not checked yet | PDF4QT has not asked GitHub yet |
| You're up to date | The version you are running is the latest release |
| Checking for updates… | PDF4QT is asking GitHub right now |
| PDF4QT … is available | A newer version exists; **Download from GitHub** opens the page of the release |
| Could not check for updates | GitHub could not be reached; check your connection to the internet and click **Try Again** |
| Automatic check is off | PDF4QT checks only when you click **Check for updates**; **Turn on in Settings** turns the automatic check on |

When more windows of PDF4QT are open, only one of them asks GitHub and the others show its result.

> [!NOTE] What is sent
> The request asks GitHub for the latest release of PDF4QT. It identifies itself only as PDF4QT and its version, and it sends no cookies.

## Turn the automatic check off

Open [Settings › General](/settings/general#check-for-updates) and turn off **Check for updates automatically**. You can still check at any time by **Check for updates** on What's New.
