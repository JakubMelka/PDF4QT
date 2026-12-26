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

#ifndef OCRBATCHSCRIPTEDJOB_H
#define OCRBATCHSCRIPTEDJOB_H

#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfocrbatchjob.h"
#include "pdfsecurityhandler.h"

#include <QDir>
#include <QMetaObject>
#include <QSet>
#include <QSizeF>
#include <QStringList>

#include <vector>

namespace pdftest
{

/// The PDF files of the rows with the REAL batch job (package WIRE): pages of a small scanned image, as the rows of
/// UnitTestsOCRBatch - the test engine recognizes them (a page with digital text would be left out by "Skip them")
class OcrBatchTestFiles
{
public:
    OcrBatchTestFiles() = delete;

    static pdf::PDFDocumentPointer createDocument(int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        for (int pageIndex = 0; pageIndex < pageCount; ++pageIndex)
        {
            const QSizeF pageSize(200, 100);
            const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(QPointF(0, 0), pageSize));

            const int imageSide = 8;
            QByteArray samples(qsizetype(imageSide) * imageSide * 3, Qt::Uninitialized);
            quint32 state = quint32(pageIndex + 1) * 2654435761u + 12345u;
            for (qsizetype i = 0; i < samples.size(); ++i)
            {
                state = state * 1664525u + 1013904223u;
                samples[i] = char(state >> 24);
            }

            pdf::PDFDictionaryBuilder imageDictionary;
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("XObject"));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Subtype"), pdf::PDFObject::createName("Image"));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Width"), pdf::PDFObject::createInteger(imageSide));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("Height"), pdf::PDFObject::createInteger(imageSide));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("ColorSpace"), pdf::PDFObject::createName("DeviceRGB"));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString("BitsPerComponent"), pdf::PDFObject::createInteger(8));
            imageDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(samples.size()));
            const pdf::PDFObjectReference imageReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(imageDictionary), std::move(samples))));

            QByteArray content = QStringLiteral("q %1 0 0 %2 0 0 cm /Im1 Do Q").arg(pageSize.width()).arg(pageSize.height()).toLatin1();
            pdf::PDFDictionaryBuilder contentDictionary;
            contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
            const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), std::move(content))));

            pdf::PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Contents");
            factory << contentReference;
            factory.endDictionaryItem();
            factory.beginDictionaryItem("Resources");
            factory.beginDictionary();
            factory.beginDictionaryItem("XObject");
            factory.beginDictionary();
            factory.beginDictionaryItem("Im1");
            factory << imageReference;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(pageReference, factory.takeObject());
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    static bool write(const pdf::PDFDocument& document, const QString& fileName)
    {
        return bool(pdf::PDFDocumentWriter(nullptr).write(fileName, &document, false));
    }

    /// AES-256 with the owner password "owner", the user password and the permissions of ISO 32000-2, Table 22
    static bool writeEncrypted(const pdf::PDFDocument& document, const QString& fileName, const QString& userPassword, uint32_t permissions)
    {
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.userPassword = userPassword;
        settings.ownerPassword = QStringLiteral("owner");
        settings.permissions = permissions;
        pdf::PDFDocumentBuilder builder(&document);
        builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        const pdf::PDFDocument encrypted = builder.build();
        return write(encrypted, fileName);
    }
};

/// A job of Batch Recognize Text the rows script (package BATCHTAB): the list as the contract of
/// PDFOCRBatchJob says it (names only, ".pdf" without case, duplicates by the path, the bound), the
/// requests remembered, the answers (planReady, folderScanned, fileChanged, finished) emitted by the row.
/// It adds no signal and no slot (no meta object of its own). Paths are compared as written (the real
/// key is BATCHCORE's).
class OcrBatchScriptedJob : public pdf::PDFOCRBatchJob
{
public:
    explicit OcrBatchScriptedJob(pdf::PDFOCRRuntime* runtime, QObject* parent) : pdf::PDFOCRBatchJob(runtime, parent) { }

    // ------------------------------------------------------------------ the list

    virtual pdf::PDFOCRBatchAddResult addFiles(const QStringList& fileNames) override
    {
        ++addCalls;
        pdf::PDFOCRBatchAddResult result;
        if (isJobRunning)
        {
            result.outcome = pdf::PDFOCRPartOutcome::refused(QStringLiteral("running"));
            return result;
        }
        result.outcome = pdf::PDFOCRPartOutcome::done();
        for (const QString& fileName : fileNames)
        {
            const QString path = QDir::cleanPath(fileName);
            if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
            {
                ++result.notPdf;
                continue;
            }
            if (paths.contains(path))
            {
                ++result.duplicates;
                continue;
            }
            if (int(files.size()) >= MAXIMUM_FILES)
            {
                ++result.overLimit;
                continue;
            }
            pdf::PDFOCRBatchFileRecord record;
            record.fileName = path;
            files.push_back(record);
            paths.insert(path);
            ++result.added;
        }
        if (result.added > 0)
        {
            ++generation;
            Q_EMIT filesChanged();
        }
        return result;
    }

    virtual pdf::PDFOCRPartOutcome requestFolder(const QString& folder, int depth) override
    {
        folderRequests << folder;
        folderDepths.push_back(depth);
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFOCRPartOutcome removeFile(int index) override
    {
        ++removeCalls;
        if (index < 0 || index >= int(files.size()) || isJobRunning)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("refused"));
        }
        paths.remove(files[size_t(index)].fileName);
        files.erase(files.begin() + index);
        ++generation;
        Q_EMIT filesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFOCRPartOutcome clearFiles() override
    {
        ++clearCalls;
        files.clear();
        paths.clear();
        ++generation;
        Q_EMIT filesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual int getFileCount() const override { return int(files.size()); }

    virtual pdf::PDFOCRBatchFileRecord getFile(int index) const override
    {
        ++getFileCalls;
        return index >= 0 && index < int(files.size()) ? files[size_t(index)] : pdf::PDFOCRBatchFileRecord();
    }

    virtual quint64 getListGeneration() const override { return generation; }
    virtual qint64 getKnownPageCount() const override { return knownPages; }

    // ------------------------------------------------------------------ the plan and the run

    virtual pdf::PDFOCRPartOutcome requestPlan(const pdf::PDFOCRBatchSettings& settings, const pdf::PDFOCRConfiguration& source) override
    {
        ++planRequests;
        lastSettings = settings;
        lastSource = source;
        return planOutcome;
    }

    virtual pdf::PDFOCRPartOutcome start(const pdf::PDFOCRBatchPlan& plan, pdf::PDFOCRBatchExisting existing) override
    {
        ++starts;
        startedPlan = plan;
        startedExisting = existing;
        if (startOutcome.isDone())
        {
            isJobRunning = true;
            progress.isRunning = true;
            progress.fileCount = int(files.size());
        }
        return startOutcome;
    }

    virtual void stop() override
    {
        ++stops;
        if (isJobRunning)
        {
            progress.isStopping = true;
        }
        if (isStopFinishingAtOnce && isJobRunning)
        {
            // The job emits finished inside of stop (the end of the tab during a close)
            finishCanceled();
            return;
        }
        if (isStopFinishing && isJobRunning)
        {
            // The run of the file ends later (from the event loop), as the real job's does
            QMetaObject::invokeMethod(this, [this]() { finishCanceled(); }, Qt::QueuedConnection);
        }
    }

    /// The end of the tab (retire): the job is given up at once and tells nothing any more, as the real one
    virtual void abandon() override
    {
        ++abandons;
        isJobRunning = false;
    }

    virtual bool isRunning() const override { return isJobRunning; }
    virtual pdf::PDFOCRBatchProgress getProgress() const override { return progress; }

    // ------------------------------------------------------------------ the script

    /// A plan of the list and of the settings of the last request: Done, nothing blocked
    pdf::PDFOCRBatchPlan createPlan() const
    {
        pdf::PDFOCRBatchPlan plan;
        plan.outcome = pdf::PDFOCRPartOutcome::done();
        plan.settings = lastSettings;
        plan.listGeneration = generation;
        for (int i = 0; i < int(files.size()); ++i)
        {
            pdf::PDFOCRBatchPlanFile file;
            file.fileIndex = i;
            plan.files.push_back(file);
        }
        return plan;
    }

    void deliverPlan(const pdf::PDFOCRBatchPlan& plan) { Q_EMIT planReady(plan); }

    void setRecord(int index, const pdf::PDFOCRBatchFileRecord& record)
    {
        files[size_t(index)] = record;
        Q_EMIT fileChanged(index);
    }

    void scanFolder(const pdf::PDFOCRBatchFolderScan& scan) { Q_EMIT folderScanned(scan); }

    void finish(const pdf::PDFOCRBatchSummary& summary)
    {
        isJobRunning = false;
        progress.isRunning = false;
        progress.isStopping = false;
        Q_EMIT finished(summary);
    }

    void finishCanceled()
    {
        if (!isJobRunning)
        {
            return;
        }
        pdf::PDFOCRBatchSummary summary;
        summary.outcome = pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() };
        summary.stoppedFiles = int(files.size());
        finish(summary);
    }

    std::vector<pdf::PDFOCRBatchFileRecord> files;
    QSet<QString> paths;
    quint64 generation = 0;
    qint64 knownPages = 0;
    bool isJobRunning = false;
    bool isStopFinishing = false;
    bool isStopFinishingAtOnce = false;
    pdf::PDFOCRBatchProgress progress;
    pdf::PDFOCRPartOutcome planOutcome = pdf::PDFOCRPartOutcome::done();
    pdf::PDFOCRPartOutcome startOutcome = pdf::PDFOCRPartOutcome::done();

    int addCalls = 0;
    int removeCalls = 0;
    int clearCalls = 0;
    int planRequests = 0;
    int starts = 0;
    int stops = 0;
    int abandons = 0;
    mutable int getFileCalls = 0;
    QStringList folderRequests;
    std::vector<int> folderDepths;
    pdf::PDFOCRBatchSettings lastSettings;
    pdf::PDFOCRConfiguration lastSource;
    pdf::PDFOCRBatchPlan startedPlan;
    pdf::PDFOCRBatchExisting startedExisting = pdf::PDFOCRBatchExisting::Keep;
};

}   // namespace pdftest

#endif // OCRBATCHSCRIPTEDJOB_H
