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

#ifndef PDFAPPDOCUMENT_H
#define PDFAPPDOCUMENT_H

#include "pdfappglobal.h"

#include "pdfdocument.h"
#include "pdfsignaturehandler.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

namespace pdf
{

class PDFAppContext;
class PDFAppUndoStack;
class PDFDocumentReader;
class PDFDocumentTextIndex;
class PDFOptionalContentActivity;

/// State of a document of a document tab
enum class PDFAppDocumentState
{
    Loading,            ///< The file is being read (the tab shows the progress)
    PasswordRequired,   ///< The file is encrypted, the tab asks for the password (228:8709)
    Failed,             ///< The file cannot be opened (getErrorMessage)
    Ready               ///< The document is shown
};

/// Who has made a change of the document (one undo step each)
enum class PDFAppChangeSource
{
    User,   ///< The user in the window (refused while a tool is open, areUserChangesSuspended)
    Mcp,    ///< An assistant through MCP (step 7)
    Tool    ///< The accepted result of the open tool (phase 2)
};

/// Kind of a running operation of a document (the tab shows its progress, the
/// close-running dialog 955:145813 names it)
enum class PDFAppDocumentOperationKind
{
    Load,       ///< Reading and decryption of the file
    Save,       ///< Writing of the file
    Print,      ///< Printing
    Index,      ///< Text index for the search
    Signatures, ///< Verification of the signatures
    Fonts,      ///< Scan of the fonts (properties)
    Mcp,        ///< A change requested by an assistant
    Edit,       ///< A change made by a worker of the window (step 4: Mark as annotations of many results)
    Tool        ///< A run of a tool of the catalog and its result waiting for the decision of the user (phase 2)
};

/// What the reader has done with a damaged file (PDFDocumentReader::isDocumentRestored and
/// isOldestContentShown): the document is not what the cross-reference table of its bytes says
enum class PDFAppDocumentRestoration
{
    None,           ///< The document is what the file says
    Restored,       ///< The objects were restored from the bytes of the damaged file, or some of them are missing
    OldestContent   ///< The last changes of the damaged file cannot be read, its oldest objects are shown
};

/// Snapshot of a document for a worker thread: the immutable document of one
/// version, the original bytes of the file and its path. A worker may build a
/// modified copy by PDFDocumentModifier and commit it with the version of the
/// snapshot (PDFAppDocument::commit refuses it, when the document has changed).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentSnapshot
{
public:
    PDFDocumentPointer document;
    quint64 version = 0;
    QByteArray originalData;
    QString filePath;

    /// The document has changes, which are not saved: \p originalData are not its bytes
    bool isModified = false;

    /// The document is the paged layout of an XFA form (step 8,
    /// PDFAppDocument::isPagedXFA): a file is written from \p originalData
    bool isPagedXFA = false;

    /// PDFAppDocument::isWholeFileRewritten: a file is never an incremental
    /// update of \p originalData
    bool isWholeFileRewritten = false;

    /// The file of the document was written whole by this tab: its bytes hold no signed
    /// revision, an update of them keeps no signature (also of a version without
    /// isWholeFileRewritten, undo gives one back)
    bool isSignedRevisionGone = false;

    /// PDFAppDocument::getRestoration: \p originalData are a damaged file
    PDFAppDocumentRestoration restoration = PDFAppDocumentRestoration::None;

    /// The document was opened without the password of its attachments (PDFAppDocument::isAttachmentsLocked,
    /// plan of step 5 of phase 2, Q5.9 c): they are still encrypted and the document is never changed - a
    /// file is written from \p originalData (owner 2026-11-15)
    bool isAttachmentsLocked = false;

    bool isValid() const { return !document.isNull(); }

    /// A file of the document is \p originalData, byte for byte (isPagedXFA, isAttachmentsLocked):
    /// never an incremental update, never written by PDFDocumentWriter
    bool isOriginalDataWritten() const { return isPagedXFA || isAttachmentsLocked; }
};

/// Data derived from one version of a document (the attachments, the notes):
/// computed once per version by the first user (a panel, the availability of a
/// tab of the sidebar) and shared by the others (PDFAppDocument::getDerivedData)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentDerivedData
{
public:
    virtual ~PDFAppDocumentDerivedData();
};

/// Long operation of a document (save, print, index, MCP change). Created by
/// PDFAppDocument::beginOperation, finished by finish(); the document deletes it
/// later. The progress and the cancellation request are thread safe to read.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentOperation : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppDocumentOperation(PDFAppDocumentOperationKind kind, QString text, bool blocksChanges, QObject* parent);
    virtual ~PDFAppDocumentOperation() override;

    PDFAppDocumentOperationKind getKind() const { return m_kind; }
    const QString& getText() const { return m_text; }

    /// The operation blocks changes of the document (commit is refused meanwhile)
    bool isBlockingChanges() const { return m_blocksChanges; }

    /// The user is asked before a tab with this operation is closed (close-running
    /// dialog 955:145813: a save, a print, a change of an assistant, a run of a
    /// tool); the other operations (index, signatures, fonts) are stopped without
    /// a question
    bool isAskedBeforeClose() const;

    /// The work of the operation has ended, but it still blocks the changes: the
    /// result of a tool waits for the decision of the user (plan of the first
    /// batch of phase 2, F2). Nothing runs, so the tab shows no progress and the
    /// user is not asked about a running operation.
    void setWaiting();

    /// Progress 0 - 100, -1 = unknown
    int getProgress() const { return m_progress; }
    void setProgress(int progress);

    /// The user has asked to stop the operation (close-running dialog, Cancel)
    bool isCancelRequested() const { return m_isCancelRequested; }
    void requestCancel();

    bool isFinished() const { return m_isFinished; }

    /// The operation has ended (the document removes it and deletes it later)
    void finish();

Q_SIGNALS:
    void progressChanged(int progress);
    void cancelRequested();
    void finished();

private:
    PDFAppDocumentOperationKind m_kind;
    QString m_text;
    bool m_blocksChanges = false;
    int m_progress = -1;
    bool m_isCancelRequested = false;
    bool m_isFinished = false;
    bool m_isWaiting = false;
};

/// Model of one document of a document tab (step 3 plan 1.1): no widgets. It holds
/// the current immutable document, its version (+1 on every change, also undo and
/// redo), the saved version, the original bytes of the file (incremental save,
/// signatures), the optional content activity, the lock, the undo stack, the
/// running operations and the text index. The document is owned by its tab and
/// registered in PDFAppDocumentRegistry of the context (id = MCP documentId).
///
/// Lifecycle: the tab starts PDFAppDocumentLoader, which calls setLoading (the
/// canonical path is known at once, so an open file is found by the registry
/// while it is read), then setLoaded, setPasswordRequired or setFailed. A copy
/// (Edit a Copy) is created by setCopyOf: it has no file and it is modified.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocument : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAppDocument(PDFAppContext* context, QObject* parent);
    virtual ~PDFAppDocument() override;

    /// New random id: 128 bits of QRandomGenerator::system() in base32 (26
    /// characters, accepted by PDFAppRouteValues::documentId)
    static QString createId();

    PDFAppContext* getContext() const;

    /// Id of the document (route /document/{id}, MCP documentId)
    const QString& getId() const { return m_id; }

    PDFAppDocumentState getState() const { return m_state; }
    bool isReady() const { return m_state == PDFAppDocumentState::Ready; }

    /// Error of the state Failed (translated text)
    const QString& getErrorMessage() const { return m_errorMessage; }

    /// Canonical path of the file (empty for Edit a Copy, which has no file yet)
    const QString& getFilePath() const { return m_filePath; }

    /// Title of the tab: the name of the file, "Copy of <name>" of a copy without
    /// a file, "Untitled" without both
    QString getTitle() const;

    /// The document is a copy of another document (Edit a Copy), which has not
    /// been saved to a file yet
    bool isCopy() const { return m_isCopy; }

    /// Current document (nullptr until the state is Ready)
    PDFDocumentPointer getDocument() const { return m_document; }

    /// Number of pages (0 until the state is Ready)
    PDFInteger getPageCount() const;

    /// Version of the document (+1 on every change, also on undo / redo)
    quint64 getVersion() const { return m_version; }

    /// Message prefix of a refused change of a retired document in the test mode of PDFDeferredDeletion (qWarning)
    static constexpr const char* RETIRED_CHANGE_MESSAGE = "PDFAppDocument: a change of a retired document was refused";

    /// A retired document (its tab closed, deleted later) changes no more: every entry point, which would change
    /// the document or its version (commit, commitToolResult, restore, the unlock, the loads), refuses it as a
    /// closed document. The number of the refusals and the entry point of the last one (nullptr = none) let
    /// the lifetime sweeps report the caller, which should have stopped after the close.
    int getRetiredChangeRefusalCount() const { return m_retiredChangeRefusalCount; }
    const char* getLastRetiredChangeRefusal() const { return m_lastRetiredChangeRefusal; }

    /// Version of the last change, which may have changed the outline: every change
    /// except a change of annotations or of form fields (the objects of the outline
    /// are kept by them); data read from the outline are valid while it is the same
    quint64 getOutlineVersion() const { return m_outlineVersion; }

    /// Version, which is saved in the file
    quint64 getSavedVersion() const { return m_savedVersion; }

    /// The document has unsaved changes
    bool isModified() const { return m_version != m_savedVersion; }

    /// Number of changes since the saved version (steps of the undo stack): 0 for
    /// an unmodified document, -1 when it is not known (the saved version is not
    /// reachable by undo / redo, a copy, which has never been saved)
    int getUnsavedChangeCount() const;

    /// The current version is saved (after a successful save of package E)
    void setSaved();

    /// The version \p version has been saved to the file \p filePath (Save, Save as,
    /// a copy saved the first time - package E writes a snapshot in a worker, so the
    /// version may be older than the current one): the path, the title and the
    /// original bytes follow the file, the version becomes the saved version.
    /// Ignored for a version newer than the current one or an empty path.
    void setSavedAs(quint64 version, const QString& filePath, QByteArray data);

    /// Bytes of the opened (or last saved) file
    const QByteArray& getOriginalData() const { return m_originalData; }

    /// Activity of the optional content of the current document (nullptr until Ready)
    PDFOptionalContentActivity* getOptionalContentActivity() const;

    /// The document is locked (editing commands are off, recent_file.locked)
    bool isLocked() const { return m_isLocked; }

    /// The document was opened without the password of its attachments (Q5.9 c, R5-8:
    /// PDFSecurityHandler::isEmbeddedFilesLocked of the current document). Its attachments are
    /// still encrypted, so nothing may be written from it: it stays locked (setLocked(false)
    /// is refused) and no copy is made of it, until the password of the attachments opens it
    /// again (PDFAppDocumentLoader::unlockAttachments).
    bool isAttachmentsLocked() const;

    /// Text of an unlock refused by isAttachmentsLocked
    static QString getAttachmentsLockedText();

    /// The shown document is the paged layout of a dynamic XFA form (step 8, owner
    /// decision of 28. 10. 2026): the layout of the form has more pages or pages of
    /// other sizes than the PDF document, so the document shows the pages of the
    /// layout (PDFXFAPaging). It is a display version: nothing changes it (commit
    /// refuses every change, the lock does not matter), it is not modified by the
    /// paging, and a file is always written from the original bytes of the file
    /// (Save As, Save a Copy, MCP files.save / files.save_copy).
    bool isPagedXFA() const { return m_isPagedXFA; }

    /// The shown version comes from a tool, which rewrites the whole file (commitWholeFileRewrite,
    /// PDFDocumentToolSignatureImpact::LostCopyOnly) and was kept on a document without a file
    /// (F5; with a file the tool offers only a copy): the original bytes are not its base.
    /// A file of this version is written whole, never as an incremental update of them, although
    /// the document still has signature fields: these tools never save incrementally (O31).
    /// Undo and redo give the state of their version back, a save of this version ends it.
    bool isWholeFileRewritten() const { return m_isWholeFileRewritten; }

    /// The bytes of the file were written whole by this tab: they hold no signed revision any
    /// more, whichever version undo or redo shows (setSavedAs). A reload ends it.
    bool isSignedRevisionGone() const { return m_isSignedRevisionGone; }

    /// The original bytes are a damaged file the reader has restored (a reload reads it again; a
    /// file written by this tab is whole, it ends the state). No file is an update of such bytes,
    /// PDFAppDocumentFileWriter::isOnlyCopyWritable says what may be written.
    PDFAppDocumentRestoration getRestoration() const { return m_restoration; }

    /// The value of getRestoration for what the reader has read
    static PDFAppDocumentRestoration getRestoration(const PDFDocumentReader& reader);

    /// What was wrong in the damaged file (translated, the reasons of getRestoration; empty for a file,
    /// which was not restored)
    const QStringList& getRestorationReasons() const { return m_restorationReasons; }

    /// The value of getRestorationReasons for what the reader has read: its warnings, each of them once and
    /// on one line, at most MAXIMUM_RESTORATION_REASONS - the last line says, how many more there are
    static QStringList getRestorationReasons(const PDFDocumentReader& reader);
    static QStringList getRestorationReasons(const QStringList& warnings);

    static constexpr qsizetype MAXIMUM_RESTORATION_REASONS = 200;
    static constexpr qsizetype MAXIMUM_RESTORATION_REASON_LENGTH = 512;

    /// The bytes still hold the signed revision, but no file written from the shown version can
    /// keep it - a tool has rewritten the version whole (owner decision 3), or the bytes are a
    /// damaged file: the signatures will not be valid in the written file. After the file has been
    /// written the signatures are what the verification of the written bytes says, nothing is left
    /// to lose.
    bool isSignatureLostOnSave() const;

    /// The last tool, whose result was accepted on this document (the pair of the
    /// suggestions of Then continue with, PDFDocumentToolUsage::recordRun), empty = none
    const QString& getLastFinishedToolId() const { return m_lastFinishedToolId; }
    void setLastFinishedToolId(const QString& toolId) { m_lastFinishedToolId = toolId; }

    /// The document can be changed by the user now: ready, not locked, not a display
    /// version (isPagedXFA) and the changes of the user are not suspended (a tool is
    /// open in the view); a running operation is not considered
    bool isEditable() const { return isReady() && !m_isLocked && !m_isPagedXFA && !m_areUserChangesSuspended; }

    /// A tool is open in the view (PDFAppDocumentView::enterToolMode, owner decision of
    /// 2026-11-01): the user interface does not change the document - isEditable is false,
    /// commit refuses PDFAppChangeSource::User, the undo stack does nothing, and the lock is
    /// not touched. commit stays open for an assistant (Mcp) and for the result of the tool
    /// (Tool); a lock and a blocking operation still refuse them.
    bool areUserChangesSuspended() const { return m_areUserChangesSuspended; }
    void setUserChangesSuspended(bool isSuspended);

    /// Text of a change of the user refused, while a tool is open (areUserChangesSuspended)
    static QString getUserChangesSuspendedText();

    /// Text of a change refused for a display version of an XFA form (isPagedXFA)
    static QString getPagedXFARefusalText();

    /// Locks or unlocks the document; an unlock is refused while isAttachmentsLocked
    void setLocked(bool locked);

    /// The user interface has edits, which are not committed yet (step 4, package
    /// D: an open editor of a text field or of a list of choices). Save and Undo
    /// are enabled by them; the owner of the edits sets the state.
    bool hasPendingEdits() const { return m_hasPendingEdits; }
    void setPendingEdits(bool hasPendingEdits) { m_hasPendingEdits = hasPendingEdits; }

    /// Asks the user interface to commit its pending edits (pendingEditsCommitRequested):
    /// called before undo, redo, save, lock and closing, so an open editor of a form
    /// field becomes an undo step first. A slot may delete the document.
    void commitPendingEdits();

    /// The file is protected by a password (the tab shows the password icon)
    bool isPasswordProtected() const { return m_isPasswordProtected; }

    /// State PasswordRequired after a wrong password (228:8965)
    bool isPasswordWrong() const { return m_isPasswordWrong; }

    /// The restrictions of the document are lifted by its owner password for this session
    /// (unlockWithOwnerPassword): the current document has the owner-authorized handler
    bool isOwnerUnlocked() const;

    /// Unlocks a restricted document by its owner password (owner 2026-11-08; ISO 32000-2,
    /// 7.6.4.4, Algorithm 7 / 2.A): the password is verified by the security handler of the
    /// document, the file is not read again and the password is not kept. The document gets
    /// the handler authorized by the owner password - every permission, until the tab
    /// closes or another file is loaded into it; no undo step, the modified state is kept,
    /// the encryption dictionary (/P, /O, /U) of every write is unchanged. Every later
    /// version with the same encryption (undo, redo, a result of a tool, a reload of the
    /// same file) gets the handler too (setDocument). Emits documentChanged (Authorization):
    /// a slot may delete the document. \returns true for the owner password
    bool unlockWithOwnerPassword(const QString& ownerPassword);

    /// Progress of the reading of the file 0 - 100, -1 = unknown (state Loading)
    int getLoadingProgress() const { return m_loadingProgress; }
    void setLoadingProgress(int progress);

    /// Undo stack of the document
    PDFAppUndoStack* getUndoStack() const { return m_undoStack.get(); }

    /// Applies the settings editing.undoLimit and editing.redoLimit to the undo
    /// stack (read at each commit and each undo - no cache of the settings)
    void updateUndoLimits();

    /// Snapshot of the current version for a worker thread
    PDFAppDocumentSnapshot getSnapshot() const;

    /// Commits a change: \p modified carries the new document (PDFDocumentPointer)
    /// and its flags. Refused (false), when the version is not \p expectedVersion,
    /// the document is locked or not ready, a blocking operation runs, the new document
    /// is null, or a change of the user comes while a tool is open (areUserChangesSuspended
    /// - the last net of every path of the user). Every accepted change is one undo step and increments the
    /// version. The limits of the undo stack are read at each commit (the settings
    /// editing.undoLimit and editing.redoLimit, the memory limit of the stack).
    bool commit(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source);

    /// Commits a change of a merge session (step 4, owner decision O20 - a live
    /// change of the color or of the width of the selected annotations): when
    /// \p mergeKey is not empty, equals the key of the top undo step and nothing
    /// has happened since that step (no other commit, undo, redo, save), the change
    /// replaces the current document (the version is incremented) and the top step
    /// keeps the document before the first change of the session. Otherwise it is
    /// a new undo step with the key. Refused as \p commit.
    bool commit(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, const QString& mergeKey);

    /// Commits the result of a tool as \p commit; \p isWholeFileRewrite says, that the
    /// tool rewrites the whole file (isWholeFileRewritten of the new version)
    bool commitToolResult(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, bool isWholeFileRewrite);

    /// Ends the merge session of the top undo step (a selection or a tool has
    /// changed, a dialog has been closed): the next commit is a new undo step
    void closeUndoMerge();

    /// Sets the document of an undo / redo step (PDFAppUndoStack): the version is
    /// incremented, no undo step is recorded; back at the saved position of the
    /// undo stack the document is not modified
    void restore(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags);

    /// Sets the document of an undo / redo step with its isWholeFileRewritten
    void restore(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags, bool isWholeFileRewritten);

    /// Starts an operation (the document owns it until it finishes)
    PDFAppDocumentOperation* beginOperation(PDFAppDocumentOperationKind kind, const QString& text, bool blocksChanges);

    /// Running operations
    std::vector<PDFAppDocumentOperation*> getOperations() const;

    /// A running operation blocks changes
    bool isBlockedByOperation() const;

    /// Text index of the document (nullptr = not built yet or not valid for the
    /// current version); kept over changes without PageContents / Reset
    std::shared_ptr<const PDFDocumentTextIndex> getTextIndex() const { return m_textIndex; }

    /// Sets the index built from the version \p version (ignored, when the
    /// document has changed its page contents since then)
    void setTextIndex(std::shared_ptr<const PDFDocumentTextIndex> index, quint64 version);

    /// Data derived from the current version under \p key (nullptr = not computed
    /// yet); every change of the document drops all of them. The GUI thread only.
    std::shared_ptr<const PDFAppDocumentDerivedData> getDerivedData(const QString& key) const;

    /// Stores the data derived from the current version (a cache: the document
    /// itself does not change)
    void setDerivedData(const QString& key, std::shared_ptr<const PDFAppDocumentDerivedData> data) const;

    /// Results of the verification of the signatures of the current version
    const std::vector<PDFSignatureVerificationResult>& getSignatureResults() const { return m_signatureResults; }

    /// Sets the results of the version \p version (ignored for an older version)
    void setSignatureResults(std::vector<PDFSignatureVerificationResult> results, quint64 version);

    /// The loader starts reading the file: state Loading, the canonical path is set
    /// (a document, which is shown, keeps its state - a reload)
    void setLoading(const QString& filePath);

    /// The loader starts reading a document from the memory (a PDF attachment,
    /// owner decision O18): state Loading, no file, the title \p title. The document
    /// behaves as a copy (Edit a Copy): it is modified, it is saved only by Save As
    /// and it is never recorded in Recent. \p originFilePath is the file, from which
    /// the document comes (getOriginFilePath). Refused (false), when the document
    /// is not new.
    bool setLoadingFromMemory(const QString& title, const QString& originFilePath);

    /// File, from which the document comes: its own file, else the file of the
    /// document of an attachment or of a copy (the Mark of the Web of a saved
    /// attachment is taken from it); empty when not known
    QString getOriginFilePath() const;

    /// Result of a loader: the document is shown (state Ready, a new saved version,
    /// the undo stack is cleared). A document read from the memory
    /// (setLoadingFromMemory, an empty \p filePath) stays a modified copy.
    /// \p isPagedXFA says, that \p document is the paged layout of the XFA form
    /// of the file (isPagedXFA, the loader pages it in its worker thread).
    void setLoaded(PDFDocumentPointer document, QByteArray originalData, const QString& filePath, bool isPasswordProtected, bool isPagedXFA = false,
                   PDFAppDocumentRestoration restoration = PDFAppDocumentRestoration::None, const QStringList& restorationReasons = QStringList());

    /// Result of a reload of the file (automatic refresh of package E): the document
    /// is replaced (flags Reset and PreserveView, the state stays Ready), the undo
    /// stack is cleared and the new version is saved. Ignored, when the document is
    /// not shown.
    void reload(PDFDocumentPointer document, QByteArray data, bool isPasswordProtected, bool isPagedXFA = false,
                PDFAppDocumentRestoration restoration = PDFAppDocumentRestoration::None, const QStringList& restorationReasons = QStringList());

    /// Result of a loader: the file needs a password (\p isWrong after a wrong
    /// password, 228:8965)
    void setPasswordRequired(const QString& filePath, bool isWrong = false);

    /// Result of a loader: the file cannot be opened
    void setFailed(const QString& filePath, const QString& errorMessage);

    /// Makes the document a copy of \p source (Edit a Copy): the current document
    /// of the source, its original bytes, no file, unlocked, modified. Refused
    /// (false), when the source is not ready or this document is not new.
    bool setCopyOf(const PDFAppDocument* source);

Q_SIGNALS:
    /// The document is being destroyed (emitted first by its destructor, while the
    /// PDF document is still alive): a view stops using the PDF document (its page
    /// compilers read it in worker threads). A slot must not delete the document.
    void aboutToBeDestroyed();

    /// The state has changed (getState)
    void stateChanged();

    /// The document has been changed (open, commit, undo / redo, reload); the
    /// flags of \p modified say what has changed
    void documentChanged(const pdf::PDFModifiedDocument& modified);

    /// The saved state has changed (isModified, getUnsavedChangeCount)
    void modifiedChanged();

    /// The file of the document has changed (Save as): the path and the title
    void fileChanged();

    /// The bytes of the file have changed at the same version (a save): what was found
    /// in the old bytes, such as the state of a signature, is no longer valid
    void originalDataChanged();

    /// The lock has changed (isLocked)
    void lockChanged();

    /// The changes of the user have been suspended or resumed (areUserChangesSuspended)
    void userChangesSuspendedChanged();

    /// An operation has started or finished
    void operationsChanged();

    /// The progress of a running operation has changed (the progress of the tab;
    /// the commands do not change with it)
    void operationProgressChanged();

    /// The signature results have changed
    void signatureResultsChanged();

    /// The progress of the reading has changed (getLoadingProgress)
    void loadingProgressChanged();

    /// The pending edits of the user interface are to be committed now (commitPendingEdits)
    void pendingEditsCommitRequested();

private:
    bool commitChange(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, const QString& mergeKey, bool isWholeFileRewritten);
    void setDocument(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags, bool isSaved);
    void setState(PDFAppDocumentState state);
    void onOperationFinished();

    /// The document is retired: the change of \p entryPoint is refused (counted, reported in the test mode)
    bool isRetiredChangeRefused(const char* entryPoint);

    QPointer<PDFAppContext> m_context;
    QString m_id;
    PDFAppDocumentState m_state = PDFAppDocumentState::Loading;
    QString m_errorMessage;
    QString m_filePath;
    QString m_copyTitle;
    QString m_originFilePath;   ///< File of the source of a copy or of an attachment
    QString m_lastFinishedToolId;
    bool m_isCopy = false;
    PDFDocumentPointer m_document;
    quint64 m_version = 0;
    quint64 m_savedVersion = 0;
    int m_retiredChangeRefusalCount = 0;
    const char* m_lastRetiredChangeRefusal = nullptr;
    QByteArray m_originalData;
    QPointer<PDFOptionalContentActivity> m_optionalContentActivity;
    bool m_isLocked = false;
    bool m_isPagedXFA = false;
    bool m_isWholeFileRewritten = false;
    bool m_isSignedRevisionGone = false;    ///< The bytes of the file were written whole in this tab: they hold no signed revision (setSavedAs)
    PDFAppDocumentRestoration m_restoration = PDFAppDocumentRestoration::None;
    QStringList m_restorationReasons;       ///< getRestorationReasons
    bool m_areUserChangesSuspended = false;
    bool m_hasPendingEdits = false;
    bool m_isPasswordProtected = false;
    bool m_isPasswordWrong = false;
    PDFSecurityHandlerPointer m_ownerSecurityHandler;   ///< Owner-authorized handler of the session (unlockWithOwnerPassword; GUI thread, the documents share it immutable)
    PDFSecurityHandlerPointer m_userSecurityHandler;    ///< Handler, with which the document was unlocked (a copy of the tab gets it back - it is not unlocked)
    int m_loadingProgress = -1;
    std::unique_ptr<PDFAppUndoStack> m_undoStack;
    std::vector<QPointer<PDFAppDocumentOperation>> m_operations;
    std::shared_ptr<const PDFDocumentTextIndex> m_textIndex;
    quint64 m_pageContentsVersion = 0;   ///< Version of the last change of the page contents (Reset, PageContents)
    quint64 m_outlineVersion = 0;        ///< Version of the last change, which may have changed the outline
    std::vector<PDFSignatureVerificationResult> m_signatureResults;
    mutable std::map<QString, std::shared_ptr<const PDFAppDocumentDerivedData>> m_derivedData;   ///< Of the current version
};

}   // namespace pdf

#endif // PDFAPPDOCUMENT_H
