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

#include "pdfocrbatchcommit.h"
#include "pdffilerename.h"
#include "pdfocrbatchjob.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

namespace pdf
{

PDFOCRBatchCommit::~PDFOCRBatchCommit()
{
    // A commit the owner did not end keeps its complete outputs; everything not committed goes
    if (m_isCommitted)
    {
        QString notice;
        finalize(&notice);
    }
    removeTemporaries();
}

QString PDFOCRBatchCommit::createTemporaryName(const QString& target)
{
    // Bounded by MAXIMUM_TEMPORARY_NAMES; a random part of 48 bits makes a second try rare
    for (int i = 0; i < MAXIMUM_TEMPORARY_NAMES; ++i)
    {
        const QString token = QUuid::createUuid().toString(QUuid::Id128).left(12);
        const QString candidate = QStringLiteral("%1.tmp%2.part").arg(target, token);
        if (!QFileInfo::exists(candidate) && !PDFFileRename::isLink(candidate))
        {
            return candidate;
        }
    }
    return QString();
}

QString PDFOCRBatchCommit::getTargetRefusal(const QString& fileName)
{
    const QFileInfo fileInfo(fileName);
    if (fileName.isEmpty() || !fileInfo.isAbsolute())
    {
        return tr("The output %1 has no folder.").arg(QDir::toNativeSeparators(fileName));
    }
    if (PDFFileRename::isLink(fileName))
    {
        // R13a-2: asked before anything follows the link (a dangling one too) - nothing is written through it
        return getLinkText(fileName);
    }
    if (fileInfo.isDir())
    {
        return tr("The output cannot be written: %1 is a folder.").arg(QDir::toNativeSeparators(fileName));
    }
    if (fileInfo.exists() && !fileInfo.isWritable())
    {
        return tr("The output cannot be written: %1 is read-only.").arg(QDir::toNativeSeparators(fileName));
    }

    const QFileInfo folder(fileInfo.absolutePath());
    if (!folder.isDir())
    {
        return tr("The output cannot be written: the folder %1 does not exist.").arg(QDir::toNativeSeparators(fileInfo.absolutePath()));
    }
    return QString();
}

bool PDFOCRBatchCommit::add(const QString& temporaryFileName, const QString& targetFileName, bool replaceExisting)
{
    if (m_entries.size() >= size_t(MAXIMUM_FILES) || temporaryFileName.isEmpty() || targetFileName.isEmpty())
    {
        return false;
    }

    Entry entry;
    entry.temporary = temporaryFileName;
    entry.target = targetFileName;
    entry.replaceExisting = replaceExisting;
    m_entries.push_back(std::move(entry));
    return true;
}

QString PDFOCRBatchCommit::getBackupName(const QString& fileName)
{
    // Bounded by MAXIMUM_BACKUP_NAMES
    for (int i = 1; i <= MAXIMUM_BACKUP_NAMES; ++i)
    {
        const QString candidate = QStringLiteral("%1.%2.old").arg(fileName).arg(i);
        if (!QFileInfo::exists(candidate) && !PDFFileRename::isLink(candidate))
        {
            return candidate;
        }
    }
    return QString();
}

QString PDFOCRBatchCommit::getLinkText(const QString& fileName)
{
    return tr("The output cannot be written: %1 is a link (a symbolic link or a junction), which is never written through.").arg(QDir::toNativeSeparators(fileName));
}

QStringList PDFOCRBatchCommit::undoCommitted()
{
    QStringList notRestored;
    for (Entry& entry : m_entries)
    {
        if (!entry.isCommitted)
        {
            continue;
        }

        QFile::remove(entry.target);
        if (!entry.backup.isEmpty())
        {
            if (PDFFileRename::rename(entry.backup, entry.target) == PDFFileRename::Result::Renamed)
            {
                entry.backup.clear();
            }
            else
            {
                notRestored << QDir::toNativeSeparators(entry.backup);
            }
        }
        entry.isCommitted = false;
    }
    return notRestored;
}

bool PDFOCRBatchCommit::commit(QString* errorText)
{
    errorText->clear();

    // A target that is a folder or a read-only file is never replaced: refused before anything is renamed; a temporary
    // file that is missing means its writer did not finish
    for (const Entry& entry : m_entries)
    {
        // A read-only target that is kept anyway is no refusal; a link is refused always (R13a-2)
        const QFileInfo target(entry.target);
        const bool isKeptFile = !entry.replaceExisting && target.isFile() && !PDFFileRename::isLink(entry.target);
        QString refusal = isKeptFile ? QString() : getTargetRefusal(entry.target);
        if (refusal.isEmpty() && !QFileInfo(entry.temporary).isFile())
        {
            refusal = tr("The output %1 was not written completely.").arg(QDir::toNativeSeparators(entry.target));
        }
        if (!refusal.isEmpty())
        {
            *errorText = refusal;
            removeTemporaries();
            return false;
        }
    }

    // R13a-2: every rename is PDFFileRename::rename - one call of the system that never replaces and never copies
    // (QFile::rename falls back to a copy that writes through a link at the target)
    for (Entry& entry : m_entries)
    {
        QString reason;
        if (PDFFileRename::isLink(entry.target))
        {
            // Again right before the rename: a link that appeared after the check above is refused, not followed
            reason = tr("it is a link (a symbolic link or a junction), which is never written through");
        }
        else if (!m_protectedKey.isEmpty() && PDFOCRBatchJob::getPathKey(entry.target) == m_protectedKey)
        {
            // R13a-3 (item 96): the target is the input itself now - a folder became a link to the folder of the input
            reason = PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::OutputIsInput);
        }
        else if (QFileInfo::exists(entry.target))
        {
            if (!entry.replaceExisting)
            {
                // Kept: nothing of the user is replaced without the answer Overwrite
                entry.isKept = true;
                QFile::remove(entry.temporary);
                entry.temporary.clear();
                continue;
            }

            entry.backup = getBackupName(entry.target);
            if (entry.backup.isEmpty() || PDFFileRename::rename(entry.target, entry.backup) != PDFFileRename::Result::Renamed)
            {
                entry.backup.clear();
                reason = tr("the existing file cannot be replaced");
            }
        }

        if (reason.isEmpty())
        {
            const PDFFileRename::Result renamed = PDFFileRename::rename(entry.temporary, entry.target);
            if (renamed == PDFFileRename::Result::TargetExists && !entry.replaceExisting && !PDFFileRename::isLink(entry.target))
            {
                // The target appeared after the check above: the rename refused it, so it is kept as it is
                entry.isKept = true;
                QFile::remove(entry.temporary);
                entry.temporary.clear();
                continue;
            }

            if (renamed != PDFFileRename::Result::Renamed)
            {
                reason = renamed == PDFFileRename::Result::TargetExists ? tr("another file took its name meanwhile") : tr("the file cannot be renamed");
                if (!entry.backup.isEmpty() && PDFFileRename::rename(entry.backup, entry.target) == PDFFileRename::Result::Renamed)
                {
                    entry.backup.clear();
                }
            }
        }

        if (!reason.isEmpty())
        {
            // Back to what was there: the files renamed so far are removed and their old files restored
            QStringList notRestored = undoCommitted();
            if (!entry.backup.isEmpty())
            {
                notRestored << QDir::toNativeSeparators(entry.backup);
            }
            removeTemporaries();

            *errorText = tr("The output cannot be written: %1 (%2).").arg(QDir::toNativeSeparators(entry.target), reason);
            if (!notRestored.isEmpty())
            {
                *errorText += QLatin1Char(' ') + tr("The replaced files are kept as: %1").arg(notRestored.join(QStringLiteral(", ")));
            }
            return false;
        }

        entry.isCommitted = true;
        entry.temporary.clear();
    }

    m_isCommitted = true;
    return true;
}

void PDFOCRBatchCommit::finalize(QString* notice)
{
    notice->clear();
    if (!m_isCommitted)
    {
        return;
    }
    m_isCommitted = false;

    QStringList kept;
    for (Entry& entry : m_entries)
    {
        if (!entry.backup.isEmpty())
        {
            if (!QFile::remove(entry.backup))
            {
                kept << QDir::toNativeSeparators(entry.backup);
            }
            entry.backup.clear();
        }
    }
    if (!kept.isEmpty())
    {
        *notice = tr("The replaced files are kept as: %1").arg(kept.join(QStringLiteral(", ")));
    }
}

void PDFOCRBatchCommit::rollback()
{
    if (!m_isCommitted)
    {
        return;
    }
    m_isCommitted = false;
    undoCommitted();
}

QStringList PDFOCRBatchCommit::getWrittenFiles() const
{
    QStringList files;
    for (const Entry& entry : m_entries)
    {
        if (entry.isCommitted)
        {
            files << entry.target;
        }
    }
    return files;
}

QStringList PDFOCRBatchCommit::getKeptFiles() const
{
    QStringList files;
    for (const Entry& entry : m_entries)
    {
        if (entry.isKept)
        {
            files << entry.target;
        }
    }
    return files;
}

void PDFOCRBatchCommit::removeTemporaries()
{
    for (Entry& entry : m_entries)
    {
        if (!entry.isCommitted && !entry.temporary.isEmpty())
        {
            QFile::remove(entry.temporary);
            entry.temporary.clear();
        }
    }
}

}   // namespace pdf
