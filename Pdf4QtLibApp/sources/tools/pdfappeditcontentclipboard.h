// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#ifndef PDFAPPEDITCONTENTCLIPBOARD_H
#define PDFAPPEDITCONTENTCLIPBOARD_H

#include "pdfappglobal.h"
#include "pdfcontentcommands.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QString>

#include <optional>
#include <vector>

class QMimeData;

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;

// Edit Content, stage E2, package P23 (Find and Replace, clipboard). Plan: zadani_gui.md 4.22
// (the own format application/x-pdf4qt-content with the whole data filled at the copy, plain
// text, Paste and Paste in Place, the drop of a plain text; reading the clipboard is hostile
// input: zadani_overeni.md 6.2); pe2_packages.md, the note P23 and "The clipboard inside of a
// text". The actions CUT, COPY, PASTE, PASTE_IN_PLACE of PDFAppEditContentActionIds answer the
// application commands edit.cut, edit.copy, edit.paste, edit.pasteInPlace; an entry is asked
// its state about 150 times per change of the state of the shell, so it never reads the
// clipboard there: the state of the clipboard is cached by the object of a service entry
// (PDFAppEditContentClipboardState, PDFAppEditContentServiceIds::CLIPBOARD) on
// QClipboard::dataChanged.

/// The content of the own clipboard format application/x-pdf4qt-content: a plain value, which the
/// copy fills completely at once (no delayed rendering), so a paste does not depend on the source.
///
/// What a paste does with it (PDFAppEditContentClipboard, the actions Paste and Paste in Place):
/// the copied content itself (content, the bytes of PDFContentFragment::write, which Copy and Cut
/// always write) is placed by PDFContentCommandFactory::createPaste - one path for a paste into the
/// same session, after Cut, into another document, after the tool was closed and from another
/// instance of the application (FX5). Data without that content (written by the first version of
/// this format, or by the typing of P22 for characters): the nodes are copied by
/// PDFContentCommandFactory::createCopy, when the clipboard was filled by this instance of the
/// application from the session of the tool, which pastes (the same instanceId and sessionId), and
/// the nodes still exist there; otherwise the plain text, when there is one, becomes a new text
/// (PDFContentTextCommands::createAddText).
///
/// Threads and ownership: a value, copied freely; it points to nothing (identifiers and bytes
/// only).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentClipboardData
{
public:
    QByteArray instanceId;                          ///< PDFAppEditContentClipboard::INSTANCE_ID_SIZE bytes: the instance of the application, which copied (PDFAppEditContentClipboard::getInstanceId); empty = unknown
    QByteArray sessionId;                           ///< PDFAppEditContentClipboard::INSTANCE_ID_SIZE bytes: the session of the tool (one edited document), which copied; empty = unknown
    PDFInteger pageIndex = -1;                      ///< The page of the copy, -1 = unknown
    QRectF selectionBox;                            ///< The box of the copied objects in the default space of that page (Paste in Place); null = none
    std::vector<PDFContentNodeReference> nodes;     ///< The copied nodes as the source session names them: one container, the order of the content; at most MAXIMUM_NODES
    QString plainText;                              ///< The text of the copied texts or characters (normalizePlainText); may be empty
    QByteArray content;                             ///< The record CONT: the bytes of PDFContentFragment::write of the copied nodes (read by PDFContentFragment::read at the paste, hostile input); empty = none

    bool operator==(const PDFAppEditContentClipboardData&) const = default;
};

/// The entries of this file for the registry and the functions of the own clipboard format.
///
/// The functions of the format take and give plain values only (no widget, no context, no
/// clipboard): the typing of P22 calls them for the characters it copies (pe2_packages.md, "The
/// clipboard inside of a text").
///
/// The binary form (big-endian): the magic "PDF4QTCB", the version (quint32, FORMAT_VERSION), the
/// number of the records (quint32, at most MAXIMUM_RECORDS), then each record as its tag
/// (quint32), its length (quint64) and its bytes. Records: 'IDNT' (instanceId, sessionId: each a
/// quint32 length and the bytes), 'PAGE' (the page qint64, the box as four doubles left, top,
/// width, height), 'NODE' (the count quint32, then each node: the kind of its container quint8,
/// the page qint64, the object number and the generation of the container qint64 each, the node
/// identifier quint64), 'TEXT' (UTF-8), 'CONT' (the self-contained content, FX5: the bytes of
/// PDFContentFragment::write as they are; written only when there is a content, read without
/// parsing them - PDFContentFragment::read checks them at the paste). A record of an unknown tag
/// is skipped (a reader of the version 1 skips CONT so, which is why the version stays 1: a record
/// added is no new version); a record given twice, a length beyond the data, a value out of its
/// range, an invalid UTF-8 text and nodes of more containers refuse the whole content.
///
/// Hostile input (zadani_overeni.md 6.2, "schránka"): the clipboard can hold anything another
/// application puts under the MIME type. Every length and count is checked against the rest of
/// the data and against its limit before anything is allocated for it; a wrong content gives no
/// value (nothing is pasted) and a translated reason.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentClipboard
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentClipboard)

public:
    PDFAppEditContentClipboard() = delete;

    /// The MIME type of the own format
    static constexpr const char* MIME_TYPE = "application/x-pdf4qt-content";

    /// The version written; a reader refuses a newer major version
    static constexpr quint32 FORMAT_VERSION = 1;

    /// Limits of the own format (zadani_overeni.md 6.2: 64 MiB, 100 000 nodes, depth 256, 10 000
    /// resource objects - the depth and the objects are the limits of the self-contained content of
    /// the record CONT, PDFContentFragment::MAXIMUM_DEPTH and MAXIMUM_OBJECTS)
    static constexpr qsizetype MAXIMUM_DATA_SIZE = qsizetype(64) * 1024 * 1024;
    static constexpr size_t MAXIMUM_NODES = 100000;
    static constexpr quint32 MAXIMUM_RECORDS = 64;
    static constexpr qsizetype INSTANCE_ID_SIZE = 16;

    /// Adds the entries of this file (PDFAppEditContentBuiltins::registerAll calls it): the
    /// actions Cut, Copy, Paste, Paste in Place, the drop of a plain text and the service
    /// CLIPBOARD
    static void registerParts(PDFAppEditContentRegistry* registry);

    // ---- the own format (plain values; any thread, reentrant) ----

    /// The bytes of the own format of the data
    static QByteArray writeData(const PDFAppEditContentClipboardData& data);

    /// Reads the bytes of the own format (hostile input, see the class). \returns no value with
    /// \p errorText (translated, may be nullptr) for a wrong content
    static std::optional<PDFAppEditContentClipboardData> readData(const QByteArray& bytes, QString* errorText);

    /// The plain text as the tool pastes and types it (zadani_overeni.md 6.2: control and
    /// bidirectional characters are not inserted): CR LF, CR, U+2028, U+2029 become one U+000A, a
    /// tab one space, every other character PDFContentTextModel::isRefusedCharacter refuses (an
    /// unpaired surrogate too) is left out. \p isTooLong (may be nullptr) is set, when the result
    /// would be longer than PDFContentTextModel::MAXIMUM_TEXT_LENGTH: the result is empty then.
    /// The work is bounded by the length of \p text.
    static QString normalizePlainText(const QString& text, bool* isTooLong);

    /// Fills the MIME data of a copy: the own format and, when the data have a text, text/plain.
    /// Everything is written now (no delayed rendering).
    static void fillMimeData(QMimeData* mimeData, const PDFAppEditContentClipboardData& data);

    /// The own format of the MIME data: no value without it (\p errorText empty) and for a wrong
    /// content (\p errorText set); the data are refused before they are parsed, when they are larger
    /// than MAXIMUM_DATA_SIZE
    static std::optional<PDFAppEditContentClipboardData> readMimeData(const QMimeData* mimeData, QString* errorText);

    /// The plain text of the MIME data (text/plain) normalized by normalizePlainText: no value
    /// without a text (\p errorText empty) and for a text, which is too long or has nothing left
    /// after the normalization (\p errorText set)
    static std::optional<QString> readPlainText(const QMimeData* mimeData, QString* errorText);

    /// The random identifier of this instance of the application (created once, GUI thread or not)
    static QByteArray getInstanceId();

    /// A new random identifier of INSTANCE_ID_SIZE bytes
    static QByteArray createIdentifier();

    /// The copy of the content of the edited document is allowed - the one check of Copy and Cut,
    /// of objects and of the characters of typing. The copy is the extraction of bit 5 of ISO
    /// 32000-2, Table 22 (a document may allow Modify, bit 4, and forbid it): the shared check of
    /// the application, a forbidden copy offers the owner password dialog (opened by open(), no
    /// bypass, no silent refusal; false then), as PDFAppDocumentView::copySelectedText. Without the
    /// document of the application (a context alone) the permissions of the edited document decide,
    /// without a dialog. false for a null context. GUI thread; the dialog is foreign code: the
    /// caller guards itself.
    static bool isCopyAllowed(PDFAppEditContentContext* context);
};

/// The state of the clipboard for the actions of the tool (the service CLIPBOARD): what the system
/// clipboard offers, read once per QClipboard::dataChanged (never in a state query), and the
/// identifier of the session of the tool, which the own format names.
///
/// Threads and ownership: the object of a service entry, a child of the context (GUI thread); it
/// lives as long as the tool. The clipboard of the application is a foreign sender: connected by
/// PDFDeferredDeletion::connect. changed is emitted last.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentClipboardState : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppEditContentClipboardState(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentClipboardState() override;

    /// The clipboard offers the own format / a plain text (as told by its last dataChanged)
    bool hasOwnFormat() const { return m_hasOwnFormat; }
    bool hasText() const { return m_hasText; }

    /// Something the tool can paste
    bool canPaste() const { return m_hasOwnFormat || m_hasText; }

    /// The identifier of the session of the tool (a new one after PDFAppEditContentContext::reloadDocument)
    const QByteArray& getSessionId() const { return m_sessionId; }

    /// Reads the formats of the clipboard again (dataChanged, the constructor); emits changed last, when they changed
    void refresh();

Q_SIGNALS:
    /// What the clipboard offers changed
    void changed();

private:
    void onClipboardChanged();
    void onSessionReplaced();

    QPointer<PDFAppEditContentContext> m_context;
    QByteArray m_sessionId;
    bool m_hasOwnFormat = false;
    bool m_hasText = false;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTCLIPBOARD_H
