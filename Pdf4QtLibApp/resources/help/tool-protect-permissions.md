---
title: Restrict Permissions
category: tools
order: 52
summary: Limit printing, copying and editing of the document.
keywords: permissions, restrict, owner password, prevent printing, disable printing, prevent copying, disable copying, no editing, read only, allow only filling in forms, rights, change restrictions, remove restrictions, encryption, drm
related: /tools/protect.permissions, /tools/protect.password, /tools/protect.unlock, /help/tools
---
Restrict Permissions lets everybody read the document, but limits what readers can do with it: print it, copy from it, change it, fill in its forms. An owner password, which you choose, lifts the limits.

> [!WARNING] This does not keep a document secret
> Without an open password everybody can read the document. The restrictions are a request that PDF readers follow; PDF4QT follows them too and has no way around them. A program that ignores them can still print or copy. For confidential content use [Protect with Password](/help/tool-protect-password), or check **Also require a password to open** in this tool.

### Step by step

1. Open the document, click **Tools** in its toolbar and choose **Restrict Permissions**. Or press **Ctrl+K**, type *permissions* and choose the document on the page of the tool.
2. In the middle, check what readers may do. Everything that is not checked needs the owner password. A quick start is the button **Preset** in the toolbar, see [Presets](#presets).
3. On the left, type the **Owner password** and repeat it. It is required.
4. To ask for a password also when the document is opened, check **Also require a password to open** and type the open password twice. It must differ from the owner password, otherwise every reader could lift the restrictions.
5. Look at the panel **After applying** on the right: it sums up what readers can do and whether an open password is needed.
6. Click **Apply Restrictions** (or press **Ctrl+Enter**).
7. Choose what to do with the result. **Save as a copy** is recommended; the name of the copy ends with *_restricted*. The original file stays without restrictions, so do not send that one by mistake.

> [!WARNING] The document already has an open password?
> This tool replaces the whole protection. **Also require a password to open** is therefore checked for such a document; type the open password again. When you uncheck it, the result **opens without a password** and the tool warns you.

### What you can allow

| Permission | What it allows |
| --- | --- |
| **Print in low resolution** | Printing in draft quality |
| **Print in high resolution** | Printing in full quality. It also checks the low resolution |
| **Modify document contents** | Editing the text, the images and other content of the pages |
| **Assemble the document** | Inserting, rotating and deleting pages and editing the bookmarks, also when changing the contents is not allowed |
| **Edit comments and form fields** | Adding and changing comments and other annotations. It includes filling in forms, so **Fill in forms** is then checked and gray |
| **Fill in forms** | Filling in the existing form fields and signing in them |
| **Copy and extract content** | Copying text and images to other applications |
| **Access for screen readers** | Always allowed. Programs that read documents aloud to people who cannot see them must always work |

### Presets

A preset only checks the list, you can change it afterwards; the button then says **Preset: Custom**.

| Preset | What readers can do |
| --- | --- |
| **View only** | Only read |
| **View and print** | Read and print. This is what the tool starts with for the first time |
| **Print and fill forms** | Read, print and fill in the form fields |
| **Allow everything** | Everything. Only the protection itself needs the owner password |

### Settings

**Algorithm** and **Encrypt** in the toolbar are the same as in [Protect with Password](/help/tool-protect-password#settings). Keep **AES 256-bit** and **Everything** unless the recipient has a very old PDF reader. PDF4QT remembers the permissions and the settings you used the last time, but never a password.

### Change or remove the restrictions later

- To change them, open Restrict Permissions on the restricted document. The dialog **Owner password needed** asks for the owner password. The list starts with the permissions of this document. Change what you need and type an owner password again.
- To remove them for good, use [Remove Password](/help/tool-protect-unlock).
- When you only need one forbidden action now, for example to print, do not change the document: PDF4QT asks for the owner password and allows the action until you close the document.

### What happens to the file

- The whole file is written anew and encrypted. Its pages, comments and forms stay as they are.
- A digital signature does not survive that: a signed document can be saved only as a copy, and the signatures of the copy are not valid. Restrict the document first and [sign](/help/tool-protect-sign) it afterwards; signing by a new signature needs **Modify document contents** and **Edit comments and form fields**, or the owner password.
- A document that declares PDF/A (the format for archives) loses the declaration. A declaration of PDF/UA (accessible documents) stays.

### When something does not work

| What you see | What to do |
| --- | --- |
| **Apply Restrictions** is gray | Read the status bar at the bottom. Usually the owner password is missing or not repeated |
| *Use a password different from the open password – otherwise every reader gets owner access* | Type another owner password |
| **Nothing is restricted** | Every action is checked. Uncheck what readers must not do |
| **Owner password needed** | The document is protected already. Enter its owner password; the password for opening is not enough |
| **The security cannot be changed** | The document is encrypted with a certificate that does not allow it |

A lost owner password cannot be recovered. Keep it in a safe place, or keep the original without restrictions.
