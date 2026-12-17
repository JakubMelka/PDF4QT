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

#include "pdfdocumenttool_ocr.h"

#include "pdfdbgheap.h"

#include <utility>

namespace pdf
{

// -------------------------------------------------------------------------
// PDFOCRApplyOutcome
// -------------------------------------------------------------------------

void PDFOCRApplyOutcome::setWrittenFingerprints(std::map<PDFInteger, QByteArray> fingerprints)
{
    QMutexLocker lock(&m_mutex);
    m_fingerprints = std::move(fingerprints);
    m_isWritten = true;
}

bool PDFOCRApplyOutcome::getWrittenFingerprints(std::map<PDFInteger, QByteArray>* fingerprints) const
{
    QMutexLocker lock(&m_mutex);
    if (fingerprints)
    {
        *fingerprints = m_fingerprints;
    }
    return m_isWritten;
}

// -------------------------------------------------------------------------
// PDFDocumentToolOcr
// -------------------------------------------------------------------------

PDFDocumentToolOcr::PDFDocumentToolOcr(PDFOCRToolPlan plan) :
    m_plan(std::move(plan))
{

}

QString PDFDocumentToolOcr::getModeOf(PDFOCRToolPlan::Kind kind)
{
    return QString::fromLatin1(kind == PDFOCRToolPlan::Kind::RemoveLayer ? MODE_REMOVE_LAYER : MODE_APPLY);
}

QString PDFDocumentToolOcr::getModeMismatchText()
{
    return tr("The action of the run does not match its plan. Nothing was written; repeat the action.");
}

bool PDFDocumentToolOcr::isModeMismatch(const QVariantMap& parameters) const
{
    // The plan is the action; a missing parameter takes the default of the definition (apply)
    if (m_plan.kind == PDFOCRToolPlan::Kind::None)
    {
        return false;
    }

    const QString mode = parameters.value(QString::fromLatin1(PARAMETER_MODE), QString::fromLatin1(MODE_APPLY)).toString();
    return mode != getModeOf(m_plan.kind);
}

std::vector<PDFDocumentToolParameterError> PDFDocumentToolOcr::validate(const PDFDocumentToolContext& context, const QVariantMap& parameters) const
{
    std::vector<PDFDocumentToolParameterError> errors = PDFDocumentTool::validate(context, parameters);
    if (isModeMismatch(parameters))
    {
        errors.push_back({ QString::fromLatin1(PARAMETER_MODE), getModeMismatchText() });
    }
    return errors;
}

QString PDFDocumentToolOcr::getId() const
{
    return QString::fromLatin1(TOOL_ID);
}

PDFDocumentToolParameterDefinitions PDFDocumentToolOcr::getParameters() const
{
    using Definition = PDFDocumentToolParameterDefinition;

    // The run through the shell has one parameter; the settings of the recognition are no
    // parameters of the tool (they live in PDFOCRSettings - one home per value)
    PDFDocumentToolParameterDefinitions definitions;
    definitions.push_back(Definition::createEnum(tr, QString::fromLatin1(PARAMETER_MODE), QT_TR_NOOP("Action"),
                                                 QT_TR_NOOP("What the run does with the text layer"),
                                                 {
                                                     { QString::fromLatin1(MODE_APPLY), QT_TR_NOOP("Apply to PDF"), QT_TR_NOOP("Writes the invisible text layer of the recognized pages"), QString() },
                                                     { QString::fromLatin1(MODE_REMOVE_LAYER), QT_TR_NOOP("Remove the text layer"), QT_TR_NOOP("Removes the text layer written by PDF4QT"), QString() }
                                                 },
                                                 QString::fromLatin1(MODE_APPLY)).setStored(false));
    return definitions;
}

bool PDFDocumentToolOcr::isPageChange(const QVariantMap& parameters) const
{
    // Both actions of the run through the shell rewrite the content of the pages
    Q_UNUSED(parameters);
    return true;
}

std::vector<PDFSecurityHandler::Permission> PDFDocumentToolOcr::getRequiredPermissions(const QVariantMap& parameters) const
{
    // Both actions write into the document
    Q_UNUSED(parameters);
    return { PDFSecurityHandler::Permission::Modify };
}

QString PDFDocumentToolOcr::getNoPlanText()
{
    return tr("There is nothing to write: recognize the pages first.");
}

QString PDFDocumentToolOcr::getNotBuiltText()
{
    return tr("Writing the text layer is not available yet.");
}

PDFDocumentToolResult PDFDocumentToolOcr::execute(const PDFDocumentToolContext& context, const QVariantMap& parameters, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    if (m_plan.kind == PDFOCRToolPlan::Kind::None)
    {
        return PDFDocumentToolResult::createNothingToDo(getNoPlanText());
    }

    // The plan belongs to one revision: the snapshot of this run must be that very document
    if (!m_plan.ticket.isOfDocument(context.getDocument()))
    {
        return PDFDocumentToolResult::createFailed(PDFOCRDocumentState::getStalePlanText());
    }

    // One home of the action: the plan. A parameter that says another action is refused.
    if (isModeMismatch(parameters))
    {
        return PDFDocumentToolResult::createFailed(getModeMismatchText());
    }

    return executePlan(context, control, progress);
}

PDFDocumentToolResult PDFDocumentToolOcr::executePlan(const PDFDocumentToolContext& context, const PDFOperationControl* control, PDFProgressSink* progress) const
{
    // Stage O2: PDFOCRApplyProcessor::execute / removeLayers with the work of the plan
    Q_UNUSED(context);
    Q_UNUSED(control);
    Q_UNUSED(progress);
    return PDFDocumentToolResult::createNothingToDo(getNotBuiltText());
}

}   // namespace pdf
