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

#ifndef PDFAPPTOOLPARAMETERMODEL_H
#define PDFAPPTOOLPARAMETERMODEL_H

#include "pdfapptoolundotarget.h"
#include "pdfappvaluestore.h"
#include "pdfdatabase.h"
#include "pdfsettingdefinition.h"

#include "pdfdocumenttoolparameter.h"

#include <QPointer>
#include <QString>
#include <QVariantMap>

#include <memory>
#include <optional>
#include <vector>

namespace pdf
{

class PDFAppContext;

/// The values of an open tool for a new version of its document (PDFAppToolParameterModel::mapValues)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolValueMapper
{
public:
    virtual ~PDFAppToolValueMapper();

    /// The values made for the new version
    /// \param values The values (the current ones or a step of Undo and Redo)
    /// \param isCurrent \p values are the current values
    virtual QVariantMap mapValues(const QVariantMap& values, bool isCurrent) const = 0;
};

/// The only model of the values of the parameters of an open tool (plan of the first
/// batch, chapter 2.1): the widgets of the panels, the binder PDFAppSettingControl and
/// the runner all use it.
///  - The values are canonical (PDFDocumentToolParameters): an invalid value of a
///    widget is refused with its translated reason and nothing changes.
///  - The start values are the last values of the tool (PDFToolParameterRepository):
///    a hostile stored value gives the default. A Secret and a parameter with
///    setStored(false) are never read nor written. A Secret is never set at all (S5.2 of
///    step 5: it keeps its empty default, so no step of Undo / Redo holds a password).
///  - Undo and Redo are snapshots of all values; each accepted change is one step and
///    Undo is disabled until the first change (K6). They are what Undo and Redo of the
///    tool act on while the tool is open, never the document (owner, 2026-11-01).
///  - The last values are written by \p storeLastValues, when the result of the tool
///    is accepted - not by a change, which is canceled later.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolParameterModel : public PDFAppToolUndoTarget
{
    Q_OBJECT

private:
    using BaseClass = PDFAppToolUndoTarget;

public:
    /// Most undo steps
    static constexpr int MAXIMUM_HISTORY = 100;

    /// \param context Context of the application (the repository of the last values), may be null
    /// \param toolId Id of the tool of the catalog
    /// \param definitions Definitions of the parameters of the tool
    /// \param parent Parent object
    explicit PDFAppToolParameterModel(PDFAppContext* context, QString toolId, PDFDocumentToolParameterDefinitions definitions, QObject* parent);
    virtual ~PDFAppToolParameterModel() override;

    const QString& getToolId() const { return m_toolId; }
    const PDFDocumentToolParameterDefinitions& getDefinitions() const { return m_definitions; }

    /// The definitions of the tool asked again after a change of the language: only
    /// their translated texts change, the values stay
    void updateDefinitionTexts(PDFDocumentToolParameterDefinitions definitions);

    /// Canonical values of all parameters (a required parameter without a value is
    /// left out); what the runner gets
    const QVariantMap& getValues() const { return m_values; }

    /// Canonical value of the parameter, invalid for an unknown name or a missing value
    QVariant getValue(const QString& name) const { return m_values.value(name); }

    /// Sets a value of the user. A value equal to the current one does nothing. A Secret is
    /// always refused (plan of step 5 of phase 2, S5.2): the values and every step of Undo and
    /// Redo would keep the password; the GUI of the tool keeps it in its field and gives it only
    /// to the run (PDFDocumentToolGUI::getRunParameters). The model keeps the default (empty)
    /// value of a Secret. The same refusal for setValues, setFollowingValue and mapValues.
    /// \returns the translated reason of a refusal, empty on success
    QString setValue(const QString& name, const QVariant& value);

    /// The reason of the refusal of a Secret (setValue)
    static QString getSecretRefusalText();

    /// Sets more values as one undo step; one invalid value refuses all of them.
    /// \returns the translated reason of a refusal, empty on success
    QString setValues(const QVariantMap& values);

    /// Sets more values as one undo step with the text of the step (Manage Pages "Group" -
    /// the tooltip "Undo Group" of 387:12569; plan of step 3b of phase 2, RB3 d): the text goes
    /// with the step to Redo and back. An empty text = a step without a text (the tooltip is the
    /// title of the command). \returns the translated reason of a refusal, empty on success
    QString setValues(const QVariantMap& values, const QString& stepText);

    /// Sets a value, which follows the view, not the user (the pages of the modes Current
    /// and Selected of a page selection): no undo step (K6: Undo waits for the first change
    /// of the user), the steps keep it. \returns the translated reason of a refusal.
    QString setFollowingValue(const QString& name, const QVariant& value);

    /// The values follow a new version of the document (an assistant has removed or moved
    /// pages below the tool: its marks follow their pages): the current values and every step
    /// of Undo and Redo are made for it by \p mapper; no undo step, \p changed for each changed
    /// current value (the last thing: the slots may delete the model). A mapped value, which
    /// is not valid, keeps the value it had.
    void mapValues(const PDFAppToolValueMapper& mapper);

    /// Errors of the current values (required parameters without a value)
    std::vector<PDFDocumentToolParameterError> getErrors() const;

    /// Values of the parameter in the current values and in every step of Undo and Redo (a
    /// value of the history refers to data, which must live while the step does: the parked
    /// inputs of Merge); an invalid value of a step without the parameter is left out
    std::vector<QVariant> getHistoryValues(const QString& name) const;

    virtual bool canUndo() const override { return !m_undoStack.empty(); }
    virtual bool canRedo() const override { return !m_redoStack.empty(); }
    virtual void undo() override;
    virtual void redo() override;

    /// The text of the step, which Undo / Redo takes back / does again (setValues with a text);
    /// empty = none or a step without a text
    virtual QString getUndoText() const override;
    virtual QString getRedoText() const override;

    /// Number of the steps of Undo recorded by the changes of the user since the model was made
    /// (also those dropped by MAXIMUM_HISTORY; Undo and Redo record none): a reader of undoStateChanged
    /// tells a new step from Undo, Redo and a following value (PDFAppToolCompositeUndoTarget)
    quint64 getRecordedStepCount() const { return m_recordedStepCount; }

    /// Stores the current values as the last values of the tool (the result has been
    /// accepted). A Secret and a parameter with setStored(false) are left out.
    PDFDatabaseError storeLastValues();

    /// The same for the values \p values of the parameters (PDFDocumentToolGUI::getLastValues: without a value, which
    /// belongs to the document)
    PDFDatabaseError storeLastValues(const QVariantMap& values);

    /// Definition of the binder of a parameter (Enum: Option, Integer, Real, Bool,
    /// Color: a text with the color control, a path or a text: a text). The key is
    /// "tool.<name>"; std::nullopt for a type the binder has no control of (page
    /// selection, a Secret) and for a name the settings do not accept.
    std::optional<PDFSettingDefinition> toSettingDefinition(const QString& name) const;

    /// Store of the binder: PDFAppSettingControl writes into this model. The store may
    /// outlive the model (a binder deleted later), then it refuses nothing and does nothing.
    std::shared_ptr<PDFAppValueStore> createValueStore();

    /// Definition of the binder for an Integer parameter offered as a choice of values
    /// ("Downsample to", 294:1789: 72 ... 300 dpi): an Option of the values, each with its
    /// title \p titleFormat ("%1 dpi"). The current value, which is not offered (a value set
    /// by an assistant and stored as the last one), is an extra option: the control shows
    /// the value used. std::nullopt for another type. The store: \p createChoiceValueStore.
    std::optional<PDFSettingDefinition> toChoiceDefinition(const QString& name, const std::vector<int>& values, const QString& titleFormat) const;

    /// Store of the binder of \p toChoiceDefinition: the options are numbers in texts
    std::shared_ptr<PDFAppValueStore> createChoiceValueStore();

Q_SIGNALS:
    /// A value has changed (once per a changed parameter; also by Undo and Redo)
    void changed(const QString& name);

private:
    /// One step of Undo or Redo: the values to go back to and the text of the change
    struct Step
    {
        QVariantMap values;
        QString text;
    };

    /// Replaces the values, emits \p changed for what differs and \p undoStateChanged
    void applyValues(const QVariantMap& values);

    /// \p values with the canonical values of \p mapped (an invalid one is left out)
    QVariantMap mergeMappedValues(const QVariantMap& values, const QVariantMap& mapped) const;

    void loadLastValues();

    QPointer<PDFAppContext> m_context;
    QString m_toolId;
    PDFDocumentToolParameterDefinitions m_definitions;
    QVariantMap m_values;
    std::vector<Step> m_undoStack;
    std::vector<Step> m_redoStack;
    quint64 m_recordedStepCount = 0;
};

}   // namespace pdf

#endif // PDFAPPTOOLPARAMETERMODEL_H
