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

#include "pdfappdocument.h"
#include "pdfappdocumentpermissions.h"
#include "pdfdocumentreader.h"
#include "pdfappcontext.h"
#include "pdfappundostack.h"
#include "pdfsettingdefinitions.h"
#include "pdfdeferreddeletion.h"

#include "pdfdocumenttextindex.h"
#include "pdfform.h"
#include "pdfoptionalcontent.h"

#include <QFileInfo>
#include <QRandomGenerator>

namespace pdf
{

/// Helpers of the document model
class PDFAppDocumentHelper
{
public:
    PDFAppDocumentHelper() = delete;

    /// Copies the states of the optional content groups, which the user has switched
    /// in \p source (their state differs from the default state of \p sourceDocument),
    /// to the groups of \p target with the same reference. The other groups keep the
    /// default states of the new document (a reload of a file, whose defaults have
    /// changed). The radio button groups are not applied again: the source states
    /// are consistent already.
    static void copyLayerStates(const PDFOptionalContentActivity* source, const PDFDocument* sourceDocument, PDFOptionalContentActivity* target)
    {
        const PDFOptionalContentProperties* properties = target ? target->getProperties() : nullptr;
        if (!source || !sourceDocument || !properties || !properties->isValid())
        {
            return;
        }

        const PDFOptionalContentActivity defaults(sourceDocument, OCUsage::View, nullptr);
        for (const PDFObjectReference& reference : properties->getAllOptionalContentGroups())
        {
            const OCState state = source->getState(reference);
            if (state != OCState::Unknown && state != defaults.getState(reference))
            {
                target->setState(reference, state, false);
            }
        }
    }
};

PDFAppDocumentDerivedData::~PDFAppDocumentDerivedData() = default;

PDFAppDocumentOperation::PDFAppDocumentOperation(PDFAppDocumentOperationKind kind, QString text, bool blocksChanges, QObject* parent) :
    BaseClass(parent),
    m_kind(kind),
    m_text(std::move(text)),
    m_blocksChanges(blocksChanges)
{

}

PDFAppDocumentOperation::~PDFAppDocumentOperation() = default;

bool PDFAppDocumentOperation::isAskedBeforeClose() const
{
    if (m_isWaiting)
    {
        return false;
    }

    switch (m_kind)
    {
        case PDFAppDocumentOperationKind::Save:
        case PDFAppDocumentOperationKind::Print:
        case PDFAppDocumentOperationKind::Mcp:
        case PDFAppDocumentOperationKind::Tool:
            return true;

        case PDFAppDocumentOperationKind::Load:
        case PDFAppDocumentOperationKind::Index:
        case PDFAppDocumentOperationKind::Signatures:
        case PDFAppDocumentOperationKind::Fonts:
        case PDFAppDocumentOperationKind::Edit:
            break;
    }
    return false;
}

void PDFAppDocumentOperation::setWaiting()
{
    m_isWaiting = true;
    setProgress(-1);
}

void PDFAppDocumentOperation::setProgress(int progress)
{
    progress = qBound(-1, progress, 100);
    if (m_progress != progress)
    {
        m_progress = progress;
        Q_EMIT progressChanged(progress);
    }
}

void PDFAppDocumentOperation::requestCancel()
{
    if (!m_isCancelRequested && !m_isFinished)
    {
        m_isCancelRequested = true;
        Q_EMIT cancelRequested();
    }
}

void PDFAppDocumentOperation::finish()
{
    if (!m_isFinished)
    {
        m_isFinished = true;
        Q_EMIT finished();
    }
}

PDFAppDocument::PDFAppDocument(PDFAppContext* context, QObject* parent) :
    BaseClass(parent),
    m_context(context),
    m_id(createId()),
    m_undoStack(std::make_unique<PDFAppUndoStack>(this))
{
    setObjectName(QStringLiteral("document"));
}

PDFAppDocument::~PDFAppDocument()
{
    // The watchers stop using the PDF document while it is still alive (QObject's
    // destroyed comes after the members are gone)
    Q_EMIT aboutToBeDestroyed();

    // The operations are children of the document: nothing is announced from here
    for (const QPointer<PDFAppDocumentOperation>& operation : m_operations)
    {
        if (operation)
        {
            operation->disconnect(this);
        }
    }
}

QString PDFAppDocument::createId()
{
    // RFC 4648 base32 in lowercase: 26 characters of 5 bits = 130 bits, the last
    // two bits are zero (128 bits of randomness)
    static constexpr char ALPHABET[] = "abcdefghijklmnopqrstuvwxyz234567";

    quint32 words[4] = { };
    QRandomGenerator::system()->fillRange(words, 4);

    QByteArray bits;
    bits.reserve(16);
    for (quint32 word : words)
    {
        for (int i = 0; i < 4; ++i)
        {
            bits.append(char((word >> (8 * i)) & 0xFF));
        }
    }

    QString id;
    id.reserve(26);
    for (int index = 0; index < 26; ++index)
    {
        // Bits [5 * index, 5 * index + 5) of the 128 bits (beyond 128 = 0)
        int value = 0;
        for (int bit = 0; bit < 5; ++bit)
        {
            const int position = 5 * index + bit;
            int bitValue = 0;
            if (position < 128)
            {
                bitValue = (uchar(bits[position / 8]) >> (7 - position % 8)) & 1;
            }
            value = (value << 1) | bitValue;
        }
        id.append(QLatin1Char(ALPHABET[value]));
    }
    return id;
}

QString PDFAppDocument::getTitle() const
{
    if (!m_filePath.isEmpty())
    {
        return QFileInfo(m_filePath).fileName();
    }
    if (!m_copyTitle.isEmpty())
    {
        return m_copyTitle;
    }
    return tr("Untitled");
}

PDFInteger PDFAppDocument::getPageCount() const
{
    return m_document ? PDFInteger(m_document->getCatalog()->getPageCount()) : 0;
}

int PDFAppDocument::getUnsavedChangeCount() const
{
    if (!isModified())
    {
        return 0;
    }
    if (m_isCopy)
    {
        return -1;
    }
    return m_undoStack->getUnsavedChangeCount();
}

void PDFAppDocument::setSaved()
{
    m_undoStack->setSavedPosition();
    if (m_savedVersion != m_version)
    {
        m_savedVersion = m_version;
        Q_EMIT modifiedChanged();
    }
}

void PDFAppDocument::setSavedAs(quint64 version, const QString& filePath, QByteArray data)
{
    QPointer<PDFAppDocument> self(this);
    // A version newer than the current one cannot have been saved
    if (version > m_version || filePath.isEmpty())
    {
        return;
    }

    const QString canonicalPath = QFileInfo(filePath).canonicalFilePath();
    const QString newPath = canonicalPath.isEmpty() ? filePath : canonicalPath;
    const bool isFileChanged = newPath != m_filePath || m_isCopy;
    const bool wasModified = isModified();

    // An incremental update appends to the bytes, every other write leaves no signed revision
    // in the file (a tool, which rewrote the file, or a document without bytes): undo or a next
    // change cannot bring it back, and the Save never promises it again
    m_isSignedRevisionGone = m_isSignedRevisionGone || m_originalData.isEmpty() || !data.startsWith(m_originalData);

    // A file written by this tab is whole, also when the document came from a damaged one
    m_restoration = PDFAppDocumentRestoration::None;
    m_restorationReasons.clear();

    m_filePath = newPath;
    m_originalData = std::move(data);
    m_isCopy = false;
    m_copyTitle.clear();
    m_savedVersion = version;

    // The saved position of the undo stack: the current version, or a version,
    // which the stack cannot tell (changed while the file was being written)
    if (version == m_version)
    {
        // The written bytes are the base of this version from now on
        m_isWholeFileRewritten = false;
        m_undoStack->setSavedPosition();
    }
    else
    {
        m_undoStack->setSavedPositionUnknown();
    }

    // A slot may close the tab: a retired document reports nothing more
    if (isFileChanged)
    {
        Q_EMIT fileChanged();
    }
    if (self && !PDFDeferredDeletion::isRetired(this) && (isFileChanged || wasModified != isModified() || isModified()))
    {
        Q_EMIT modifiedChanged();
    }
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT originalDataChanged();
    }
}

bool PDFAppDocument::isSignatureLostOnSave() const
{
    return isReady() && (m_isWholeFileRewritten || m_restoration != PDFAppDocumentRestoration::None) && !m_isSignedRevisionGone && PDFForm::getSignatureCount(m_document.data()) > 0;
}

PDFAppDocumentRestoration PDFAppDocument::getRestoration(const PDFDocumentReader& reader)
{
    if (reader.isOldestContentShown())
    {
        return PDFAppDocumentRestoration::OldestContent;
    }
    return reader.isDocumentRestored() ? PDFAppDocumentRestoration::Restored : PDFAppDocumentRestoration::None;
}

QStringList PDFAppDocument::getRestorationReasons(const PDFDocumentReader& reader)
{
    return getRestoration(reader) != PDFAppDocumentRestoration::None ? getRestorationReasons(reader.getWarnings()) : QStringList();
}

QStringList PDFAppDocument::getRestorationReasons(const QStringList& warnings)
{
    // A badly damaged file has a warning for each of its objects
    QStringList reasons;
    QSet<QString> known;
    qsizetype omittedCount = 0;
    for (const QString& warning : warnings)
    {
        QString reason = warning.simplified();
        if (reason.size() > MAXIMUM_RESTORATION_REASON_LENGTH)
        {
            reason = reason.left(MAXIMUM_RESTORATION_REASON_LENGTH - 1) + QChar(0x2026);
        }
        if (reason.isEmpty() || known.contains(reason))
        {
            continue;
        }
        known.insert(reason);
        if (reasons.size() < MAXIMUM_RESTORATION_REASONS)
        {
            reasons << reason;
        }
        else
        {
            ++omittedCount;
        }
    }
    if (omittedCount > 0)
    {
        reasons << tr("… and %Ln more", nullptr, int(omittedCount));
    }
    return reasons;
}

void PDFAppDocument::setLocked(bool locked)
{
    QPointer<PDFAppDocument> self(this);
    // Opened without the password of its attachments: they are still encrypted and a written
    // file would be broken, so the document is unlocked only by that password (Q5.9 c)
    if (!locked && isAttachmentsLocked())
    {
        return;
    }

    // An open editor of a form field is committed before the document is locked
    if (locked && !m_isLocked && m_hasPendingEdits)
    {
        commitPendingEdits();
        if (!self || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    if (m_isLocked != locked)
    {
        m_isLocked = locked;
        Q_EMIT lockChanged();
    }
}

void PDFAppDocument::setUserChangesSuspended(bool isSuspended)
{
    if (m_areUserChangesSuspended != isSuspended)
    {
        m_areUserChangesSuspended = isSuspended;
        Q_EMIT userChangesSuspendedChanged();
    }
}

QString PDFAppDocument::getUserChangesSuspendedText()
{
    return tr("The document cannot be changed while a tool is open.");
}

void PDFAppDocument::commitPendingEdits()
{
    if (m_hasPendingEdits && isReady())
    {
        Q_EMIT pendingEditsCommitRequested();
    }
}

void PDFAppDocument::setLoadingProgress(int progress)
{
    progress = qBound(-1, progress, 100);
    if (m_loadingProgress != progress)
    {
        m_loadingProgress = progress;
        Q_EMIT loadingProgressChanged();
    }
}

PDFAppDocumentSnapshot PDFAppDocument::getSnapshot() const
{
    PDFAppDocumentSnapshot snapshot;
    snapshot.document = m_document;
    snapshot.version = m_version;
    snapshot.originalData = m_originalData;
    snapshot.filePath = m_filePath;
    snapshot.isModified = isModified();
    snapshot.isPagedXFA = m_isPagedXFA;
    snapshot.isWholeFileRewritten = m_isWholeFileRewritten;
    snapshot.isSignedRevisionGone = m_isSignedRevisionGone;
    snapshot.restoration = m_restoration;
    snapshot.isAttachmentsLocked = isAttachmentsLocked();
    return snapshot;
}

QString PDFAppDocument::getPagedXFARefusalText()
{
    return tr("The pages of this XFA form are shown as laid out. The document cannot be changed.");
}

bool PDFAppDocument::isAttachmentsLocked() const
{
    const PDFSecurityHandler* securityHandler = isReady() && m_document ? m_document->getStorage().getSecurityHandler() : nullptr;
    return securityHandler && securityHandler->isEmbeddedFilesLocked();
}

QString PDFAppDocument::getAttachmentsLockedText()
{
    return tr("The attachments of this document are still encrypted, so it cannot be unlocked or copied. Enter their password by Enter Password… in the Attachments panel: the document opens again with its attachments and is unlocked.");
}

bool PDFAppDocument::commit(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source)
{
    return commit(modified, description, expectedVersion, source, QString());
}

bool PDFAppDocument::commit(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, const QString& mergeKey)
{
    return commitChange(modified, description, expectedVersion, source, mergeKey, m_isWholeFileRewritten);
}

bool PDFAppDocument::commitToolResult(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, bool isWholeFileRewrite)
{
    return commitChange(modified, description, expectedVersion, source, QString(), m_isWholeFileRewritten || isWholeFileRewrite);
}

bool PDFAppDocument::isRetiredChangeRefused(const char* entryPoint)
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }

    // Defense in depth: the caller should have stopped after the close (a slot of its foreign call closed the
    // tab); the refusal keeps the closing document as it was, the lifetime sweeps report the caller
    ++m_retiredChangeRefusalCount;
    m_lastRetiredChangeRefusal = entryPoint;
    if (PDFDeferredDeletion::isTestMode())
    {
        qWarning("%s: %s", RETIRED_CHANGE_MESSAGE, entryPoint);
    }
    return true;
}

bool PDFAppDocument::commitChange(const PDFModifiedDocument& modified, const QString& description, quint64 expectedVersion, PDFAppChangeSource source, const QString& mergeKey, bool isWholeFileRewritten)
{
    // A retired document is refused as a closed one (the callers handle false as a refused change)
    if (isRetiredChangeRefused("commit"))
    {
        return false;
    }

    const PDFDocumentPointer newDocument = modified;
    // A display version of an XFA form (step 8) is never changed: every change of
    // the user, of a panel or of an assistant ends here at the latest
    if (!isReady() || newDocument.isNull() || expectedVersion != m_version || m_isLocked || m_isPagedXFA || isBlockedByOperation())
    {
        return false;
    }

    // While a tool is open nothing of the user changes the document (owner decision of
    // 2026-11-01), also a worker started before the tool (Mark as annotations)
    if (m_areUserChangesSuspended && source == PDFAppChangeSource::User)
    {
        return false;
    }

    // A change of an open merge session replaces the current document; the top
    // undo step keeps the document before the session
    const QString boundedMergeKey = mergeKey.left(1024);
    if (m_undoStack->canMerge(boundedMergeKey))
    {
        m_undoStack->merge(modified.getFlags(), newDocument.data());
        setDocument(newDocument, modified.getFlags(), false);
        return true;
    }

    PDFAppUndoStep step;
    step.document = m_document;
    step.flags = modified.getFlags();
    step.description = description.left(1024);
    step.source = source;
    step.isWholeFileRewritten = m_isWholeFileRewritten;
    step.mergeKey = boundedMergeKey;
    step.memory = PDFAppUndoStack::estimateMemory(m_document.data(), newDocument.data());

    // The limits are read at each change (no cache of the settings)
    updateUndoLimits();
    m_undoStack->push(std::move(step));

    m_isWholeFileRewritten = isWholeFileRewritten;
    setDocument(newDocument, modified.getFlags(), false);
    return true;
}

void PDFAppDocument::updateUndoLimits()
{
    if (m_context && m_context->getDatabase())
    {
        const PDFSettingsRepository settings = m_context->getSettings();
        m_undoStack->setLimit(int(settings.getInteger(PDFSettingKeys::editingUndoLimit())));
        m_undoStack->setRedoLimit(int(settings.getInteger(PDFSettingKeys::editingRedoLimit())));
    }
}

void PDFAppDocument::closeUndoMerge()
{
    m_undoStack->closeMerge();
}

void PDFAppDocument::restore(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags)
{
    restore(std::move(document), flags, m_isWholeFileRewritten);
}

void PDFAppDocument::restore(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags, bool isWholeFileRewritten)
{
    if (!isReady() || document.isNull() || isRetiredChangeRefused("restore"))
    {
        return;
    }

    m_isWholeFileRewritten = isWholeFileRewritten;

    // Back at the saved version the document is not modified (a copy without a
    // file has no saved version)
    const bool isSaved = !m_isCopy && m_undoStack->isAtSavedPosition();
    setDocument(std::move(document), flags, isSaved);
}

void PDFAppDocument::setDocument(PDFDocumentPointer document, PDFModifiedDocument::ModificationFlags flags, bool isSaved)
{
    QPointer<PDFAppDocument> self(this);
    // The unlock of the session follows every version with the same encryption (undo and
    // redo to a version before the unlock, a result of a job started before it, a reload
    // of the same file): the owner password of one is the owner password of the other
    const PDFSecurityHandler* securityHandler = document ? document->getStorage().getSecurityHandler() : nullptr;
    if (m_ownerSecurityHandler && securityHandler && securityHandler->getAuthorizationResult() != PDFSecurityHandler::AuthorizationResult::OwnerAuthorized &&
        PDFAppDocumentPermissions::hasSameEncryption(securityHandler, m_ownerSecurityHandler.data()))
    {
        PDFDocumentPointer unlocked = PDFAppDocumentPermissions::createWithSecurityHandler(document.data(), m_ownerSecurityHandler);
        if (unlocked)
        {
            document = std::move(unlocked);
        }
    }

    const bool wasModified = isModified();
    const bool isReset = flags.testFlag(PDFModifiedDocument::Reset);

    // The old document and its optional content activity stay alive, until the
    // listeners of documentChanged have the new ones: the compilers of the view
    // read them in their worker threads by raw pointers (a reload and a cleared or
    // trimmed undo stack hold no other reference to the old document)
    const PDFDocumentPointer oldDocument = m_document;
    QPointer<PDFOptionalContentActivity> oldActivity;

    m_document = std::move(document);
    ++m_version;
    m_derivedData.clear();
    if (isSaved)
    {
        m_savedVersion = m_version;
    }

    if (isReset || flags.testFlag(PDFModifiedDocument::PageContents))
    {
        m_pageContentsVersion = m_version;
        m_textIndex.reset();
    }

    // Changes of annotations and of form fields keep the objects of the outline
    const PDFModifiedDocument::ModificationFlags keepingOutline(PDFModifiedDocument::Annotation | PDFModifiedDocument::FormField |
                                                               PDFModifiedDocument::PreserveView | PDFModifiedDocument::PreserveUndoRedo);
    if (flags.toInt() == 0 || (flags & ~keepingOutline))
    {
        m_outlineVersion = m_version;
    }

    // A new optional content activity for a reset to another document (the old one refers
    // to the old document); otherwise the activity is kept and points to the new document.
    // A reset to the same document keeps its activity: the managers of a view compare the
    // documents only, they would keep an activity deleted below (use after free of the
    // thumbnails and of the canvas, P2GRID 2026-11-07)
    if ((isReset && m_document != oldDocument) || !m_optionalContentActivity)
    {
        oldActivity = m_optionalContentActivity;
        m_optionalContentActivity = new PDFOptionalContentActivity(m_document.data(), OCUsage::View, this);

        // The layers, which the user has switched, keep their states (a Rotate, an
        // undo / redo of a Reset change): the states of the layers, which still
        // exist, are copied before the view gets the new activity
        if (oldActivity)
        {
            PDFAppDocumentHelper::copyLayerStates(oldActivity.data(), oldDocument.data(), m_optionalContentActivity.data());
        }
    }
    else
    {
        m_optionalContentActivity->setDocument(m_document.data());
    }

    // The old activity is deleted from the event loop, after the signals (a child of
    // the document: it goes with the document, if a slot deletes the document)
    if (oldActivity)
    {
        oldActivity->deleteLater();
    }

    // The signatures belong to one version
    if (!m_signatureResults.empty())
    {
        m_signatureResults.clear();
        Q_EMIT signatureResultsChanged();
        if (!self || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }

    Q_EMIT documentChanged(PDFModifiedDocument(m_document, m_optionalContentActivity.data(), flags));

    // The count of the unsaved changes changes with every change
    if (self && !PDFDeferredDeletion::isRetired(this) && (wasModified != isModified() || isModified()))
    {
        Q_EMIT modifiedChanged();
    }
}

bool PDFAppDocument::isOwnerUnlocked() const
{
    return m_ownerSecurityHandler && m_document && m_document->getStorage().getSecurityHandler() == m_ownerSecurityHandler.data();
}

bool PDFAppDocument::unlockWithOwnerPassword(const QString& ownerPassword)
{
    if (!isReady() || !m_document || !PDFAppDocumentPermissions::canUnlock(m_document.data()) || isRetiredChangeRefused("unlockWithOwnerPassword"))
    {
        return false;
    }

    // The password is verified by a copy of the handler of the document (the encryption
    // dictionary of the file, which it holds); it is not kept anywhere
    const PDFSecurityHandler* securityHandler = m_document->getStorage().getSecurityHandler();
    PDFSecurityHandlerPointer ownerSecurityHandler = PDFAppDocumentPermissions::authenticateOwner(securityHandler, ownerPassword);
    if (!ownerSecurityHandler)
    {
        return false;
    }

    PDFDocumentPointer unlocked = PDFAppDocumentPermissions::createWithSecurityHandler(m_document.data(), ownerSecurityHandler);
    if (!unlocked)
    {
        return false;
    }

    // State first, the signal last (setDocument emits): no undo step, the modified state
    // stays as it is (an unmodified document stays saved - its file has the same bytes)
    m_userSecurityHandler = PDFSecurityHandlerPointer(securityHandler->clone());
    m_ownerSecurityHandler = std::move(ownerSecurityHandler);
    setDocument(std::move(unlocked), PDFModifiedDocument::Authorization, !isModified());
    return true;
}

void PDFAppDocument::setState(PDFAppDocumentState state)
{
    if (m_state != state)
    {
        m_state = state;
        Q_EMIT stateChanged();
    }
}

PDFAppDocumentOperation* PDFAppDocument::beginOperation(PDFAppDocumentOperationKind kind, const QString& text, bool blocksChanges)
{
    PDFAppDocumentOperation* operation = new PDFAppDocumentOperation(kind, text, blocksChanges, this);
    m_operations.emplace_back(operation);
    connect(operation, &PDFAppDocumentOperation::finished, this, &PDFAppDocument::onOperationFinished);
    connect(operation, &PDFAppDocumentOperation::progressChanged, this, &PDFAppDocument::operationProgressChanged);

    // A slot may close the tab (the document and its operation): nullptr then - the caller
    // starts no work with a retired operation (UnitTestsAppMcpLifetime). The guard stays for the
    // synchronous deletions of the tests (deleteFromOwnSignals)
    QPointer<PDFAppDocumentOperation> guard(operation);
    Q_EMIT operationsChanged();
    return (guard && !PDFDeferredDeletion::isRetired(guard.data())) ? guard.data() : nullptr;
}

std::vector<PDFAppDocumentOperation*> PDFAppDocument::getOperations() const
{
    std::vector<PDFAppDocumentOperation*> operations;
    for (const QPointer<PDFAppDocumentOperation>& operation : m_operations)
    {
        if (operation && !operation->isFinished())
        {
            operations.push_back(operation.data());
        }
    }
    return operations;
}

bool PDFAppDocument::isBlockedByOperation() const
{
    for (const QPointer<PDFAppDocumentOperation>& operation : m_operations)
    {
        if (operation && !operation->isFinished() && operation->isBlockingChanges())
        {
            return true;
        }
    }
    return false;
}

void PDFAppDocument::onOperationFinished()
{
    // The operation is the sender: it is deleted later
    PDFAppDocumentOperation* operation = qobject_cast<PDFAppDocumentOperation*>(sender());
    for (auto it = m_operations.begin(); it != m_operations.end();)
    {
        if (it->isNull() || it->data() == operation)
        {
            it = m_operations.erase(it);
        }
        else
        {
            ++it;
        }
    }

    if (operation)
    {
        operation->disconnect(this);
        operation->deleteLater();
    }
    Q_EMIT operationsChanged();
}

std::shared_ptr<const PDFAppDocumentDerivedData> PDFAppDocument::getDerivedData(const QString& key) const
{
    auto it = m_derivedData.find(key);
    return it != m_derivedData.end() ? it->second : nullptr;
}

void PDFAppDocument::setDerivedData(const QString& key, std::shared_ptr<const PDFAppDocumentDerivedData> data) const
{
    // Data of a document, which is not shown, are not kept (they would be of no version)
    if (m_document)
    {
        m_derivedData[key] = std::move(data);
    }
}

void PDFAppDocument::setTextIndex(std::shared_ptr<const PDFDocumentTextIndex> index, quint64 version)
{
    // An index of a version older than the last change of the page contents is not valid
    if (version < m_pageContentsVersion || version > m_version)
    {
        return;
    }
    m_textIndex = std::move(index);
}

void PDFAppDocument::setSignatureResults(std::vector<PDFSignatureVerificationResult> results, quint64 version)
{
    if (version != m_version)
    {
        return;
    }
    m_signatureResults = std::move(results);
    Q_EMIT signatureResultsChanged();
}

void PDFAppDocument::setLoading(const QString& filePath)
{
    m_errorMessage.clear();
    m_loadingProgress = -1;
    if (m_state != PDFAppDocumentState::Ready)
    {
        // A shown document keeps its file while it is read again (a reload)
        m_filePath = filePath;
        setState(PDFAppDocumentState::Loading);
    }
}

QString PDFAppDocument::getOriginFilePath() const
{
    return !m_filePath.isEmpty() ? m_filePath : m_originFilePath;
}

bool PDFAppDocument::setLoadingFromMemory(const QString& title, const QString& originFilePath)
{
    if (m_state != PDFAppDocumentState::Loading || !m_filePath.isEmpty() || m_isCopy || m_document)
    {
        return false;
    }

    m_errorMessage.clear();
    m_loadingProgress = -1;
    m_originFilePath = originFilePath;
    m_isCopy = true;
    m_copyTitle = title.trimmed().isEmpty() ? tr("Attachment") : title.left(1024);
    Q_EMIT fileChanged();
    return true;
}

void PDFAppDocument::setLoaded(PDFDocumentPointer document, QByteArray originalData, const QString& filePath, bool isPasswordProtected, bool isPagedXFA, PDFAppDocumentRestoration restoration, const QStringList& restorationReasons)
{
    QPointer<PDFAppDocument> self(this);
    if (isRetiredChangeRefused("setLoaded"))
    {
        return;
    }
    if (document.isNull())
    {
        setFailed(filePath, tr("The file is not a valid PDF document."));
        return;
    }

    // A document read from the memory (an attachment) has no file: it stays a copy,
    // which is modified until it is saved by Save As (O18)
    const bool isFromMemory = m_isCopy && filePath.isEmpty() && m_state != PDFAppDocumentState::Ready;

    m_filePath = filePath;
    m_originalData = std::move(originalData);
    m_isPasswordProtected = isPasswordProtected;
    m_isPasswordWrong = false;
    m_isPagedXFA = isPagedXFA;
    m_isWholeFileRewritten = false;
    m_isSignedRevisionGone = false;
    m_restoration = restoration;
    m_restorationReasons = restorationReasons;
    m_isCopy = isFromMemory;
    m_ownerSecurityHandler.reset();     // another file: locked until its owner password
    m_userSecurityHandler.reset();
    if (!isFromMemory)
    {
        m_copyTitle.clear();
    }
    m_errorMessage.clear();
    m_loadingProgress = -1;
    m_undoStack->clear();
    m_state = PDFAppDocumentState::Ready;

    setDocument(std::move(document), PDFModifiedDocument::Reset, !isFromMemory);
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT stateChanged();
    }
}

void PDFAppDocument::reload(PDFDocumentPointer document, QByteArray data, bool isPasswordProtected, bool isPagedXFA, PDFAppDocumentRestoration restoration,
                            const QStringList& restorationReasons)
{
    if (!isReady() || document.isNull() || isRetiredChangeRefused("reload"))
    {
        return;
    }

    // The reload replaces the document and its history (decision D3), the view
    // keeps its page and zoom; the file of an XFA form is paged again
    m_originalData = std::move(data);
    m_isPasswordProtected = isPasswordProtected;
    m_isPagedXFA = isPagedXFA;
    m_isWholeFileRewritten = false;
    m_isSignedRevisionGone = false;
    m_restoration = restoration;
    m_restorationReasons = restorationReasons;
    m_undoStack->clear();
    setDocument(std::move(document), PDFModifiedDocument::ModificationFlags(PDFModifiedDocument::Reset | PDFModifiedDocument::PreserveView), true);
}

void PDFAppDocument::setPasswordRequired(const QString& filePath, bool isWrong)
{
    m_filePath = filePath;
    m_isPasswordProtected = true;
    m_loadingProgress = -1;
    m_isPasswordWrong = isWrong;

    // The state screen shows a repeated wrong password too (the state is the same)
    if (m_state != PDFAppDocumentState::PasswordRequired)
    {
        setState(PDFAppDocumentState::PasswordRequired);
    }
    else
    {
        Q_EMIT stateChanged();
    }
}

void PDFAppDocument::setFailed(const QString& filePath, const QString& errorMessage)
{
    m_filePath = filePath;
    m_errorMessage = errorMessage;
    m_loadingProgress = -1;
    setState(PDFAppDocumentState::Failed);
}

bool PDFAppDocument::setCopyOf(const PDFAppDocument* source)
{
    QPointer<PDFAppDocument> self(this);
    // A document with encrypted attachments (isAttachmentsLocked) has no copy: the copy
    // would not be locked and its file would be broken
    if (!source || source == this || !source->isReady() || source->getDocument().isNull() || m_state == PDFAppDocumentState::Ready || source->isAttachmentsLocked() ||
        isRetiredChangeRefused("setCopyOf"))
    {
        return false;
    }

    // The unlock belongs to the tab of the source (until it closes): the copy has the
    // handler, with which the source was opened, its restrictions are back
    PDFDocumentPointer document = source->getDocument();
    if (source->isOwnerUnlocked() && source->m_userSecurityHandler)
    {
        PDFDocumentPointer locked = PDFAppDocumentPermissions::createWithSecurityHandler(document.data(), source->m_userSecurityHandler);
        if (!locked)
        {
            return false;
        }
        document = std::move(locked);
    }

    // The copy has no file: it is modified until it is saved (Save As of package E)
    m_filePath.clear();
    m_copyTitle = tr("Copy of %1").arg(source->getTitle());
    m_originFilePath = source->getOriginFilePath();
    m_isCopy = true;
    m_originalData = source->getOriginalData();
    // A copy of a display version of an XFA form is a display version too: its
    // file is written from the original bytes (the command Edit a Copy is off for
    // it, a copy may still be made by the lock popover of a locked document)
    m_isPagedXFA = source->isPagedXFA();
    m_isWholeFileRewritten = source->isWholeFileRewritten();
    m_isSignedRevisionGone = source->m_isSignedRevisionGone;
    m_restoration = source->m_restoration;
    m_restorationReasons = source->m_restorationReasons;
    m_isPasswordProtected = false;
    m_isPasswordWrong = false;
    m_isLocked = false;
    m_errorMessage.clear();
    m_undoStack->clear();
    m_state = PDFAppDocumentState::Ready;
    m_ownerSecurityHandler.reset();
    m_userSecurityHandler.reset();

    setDocument(std::move(document), PDFModifiedDocument::Reset, false);
    if (self && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT stateChanged();
    }
    return true;
}

PDFAppContext* PDFAppDocument::getContext() const
{
    return m_context.data();
}

PDFOptionalContentActivity* PDFAppDocument::getOptionalContentActivity() const
{
    return m_optionalContentActivity.data();
}

}   // namespace pdf

#include "moc_pdfappdocument.cpp"
