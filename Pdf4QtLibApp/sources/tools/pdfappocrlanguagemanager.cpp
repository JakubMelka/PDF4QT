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

#include "pdfappocrlanguagemanager.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentpanels_common.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrlanguagemanagerdialogs.h"
#include "pdfappocrtablesort.h"
#include "pdfappocrworkspace.h"
#include "pdfapppagelayout.h"
#include "pdfappplaintext.h"
#include "pdfapptoolpathrules.h"
#include "pdfappworkspace.h"
#include "pdfcomponentpainter.h"
#include "pdfappleaveflow.h"
#include "pdfpainterutils.h"
#include "pdfthemeiconengine.h"
#include "pdfthememanager.h"

#include <QApplication>
#include <QDir>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace pdf
{

/// Helpers of the language manager
class PDFAppOcrLanguageManagerHelper
{
public:
    PDFAppOcrLanguageManagerHelper() = delete;

    static constexpr int FILTER_GAP = 8;
    static constexpr int BLOCK_GAP = 12;
    static constexpr int BUTTON_GAP = 8;
    static constexpr int CELL_PADDING = 8;
    static constexpr int TILE_GAP = 8;
    static constexpr int ICON_EXTENT = 14;
    static constexpr int MAXIMUM_ERROR_LENGTH = 300;    ///< A reason of the manager in a pill or a sentence (a text of a model is cut)

    /// The widths of the columns of the frame (Language takes the rest)
    static constexpr int CODE_WIDTH = 110;
    static constexpr int MODELS_WIDTH = 96;
    static constexpr int ORIGIN_WIDTH = 170;
    static constexpr int VERSION_WIDTH = 120;
    static constexpr int BYTES_WIDTH = 80;         ///< Not SIZE_WIDTH: a macro of <stdint.h> (C23) on glibc
    static constexpr int STATE_WIDTH = 230;

    static QVBoxLayout* createColumn(QWidget* widget, int spacing)
    {
        QVBoxLayout* layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(spacing);
        return layout;
    }

    static QHBoxLayout* createRow(QWidget* widget, int spacing)
    {
        QHBoxLayout* layout = new QHBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(spacing);
        return layout;
    }

    static void setReason(QWidget* widget, bool isEnabled, const QString& reason)
    {
        if (!widget)
        {
            return;
        }
        widget->setEnabled(isEnabled);
        const QString text = isEnabled ? QString() : reason;
        widget->setToolTip(text);
        widget->setAccessibleDescription(text);
    }

    /// The reason of a button of the selection: the runtime (\p runtimeReason, empty = it works), the bound of a
    /// request, then the button's own
    static QString getSelectionReason(const QString& runtimeReason, bool isTooMany, const QString& own)
    {
        if (!runtimeReason.isEmpty())
        {
            return runtimeReason;
        }
        return isTooMany ? PDFAppOcrLanguageTexts::getTooManyReason() : own;
    }

    /// Every model is hidden (an empty list is not)
    static bool isEveryHidden(const std::vector<PDFOCRModelInfo>& models)
    {
        for (const PDFOCRModelInfo& model : models)
        {
            if (!model.isHidden)
            {
                return false;
            }
        }
        return !models.empty();
    }

    /// The lower-case state of a model in a list ("installed", "available for download")
    static QString getStateWord(PDFOCRModelState state)
    {
        switch (state)
        {
            case PDFOCRModelState::BuiltIn:
                return PDFAppOcrLanguageTexts::tr("built-in");
            case PDFOCRModelState::Installed:
                return PDFAppOcrLanguageTexts::tr("installed");
            case PDFOCRModelState::Available:
                return PDFAppOcrLanguageTexts::tr("available for download");
            case PDFOCRModelState::UpdateAvailable:
                return PDFAppOcrLanguageTexts::tr("update available");
            case PDFOCRModelState::Downloading:
                return PDFAppOcrLanguageTexts::tr("downloading");
            case PDFOCRModelState::Verifying:
                return PDFAppOcrLanguageTexts::tr("verifying");
            case PDFOCRModelState::Error:
                return PDFAppOcrLanguageTexts::tr("error");
            case PDFOCRModelState::Incompatible:
                return PDFAppOcrLanguageTexts::tr("incompatible");
        }
        return QString();
    }

    /// The items joined in a sentence: "A", "A and B", "A, B and C", the rest as "and N more"
    static QString joinItems(const QStringList& items, int total)
    {
        if (items.isEmpty())
        {
            return QString();
        }

        const int more = total - int(items.size());
        if (more > 0)
        {
            return PDFAppOcrLanguageTexts::tr("%1 and %Ln more", nullptr, more).arg(items.join(PDFAppOcrLanguageTexts::tr(", ")));
        }
        if (items.size() == 1)
        {
            return items.front();
        }
        return PDFAppOcrLanguageTexts::tr("%1 and %2").arg(items.mid(0, items.size() - 1).join(PDFAppOcrLanguageTexts::tr(", ")), items.back());
    }

    /// The models of a request: a model identifier stays, a language code of the configuration ("ces", the imported
    /// "ces@<import>") is the model of the engine and the set of the request (the forms of PDFOCRModelManager)
    static QStringList getModelIds(const PDFOCRLanguageManagerRequest& request, const QString& engineId)
    {
        QStringList ids;
        for (const QString& id : request.modelIds.mid(0, PDFOCRModelView::MAXIMUM_MODELS))
        {
            const qsizetype at = id.indexOf(QChar('@'));
            if (id.contains(QChar('/')))
            {
                ids << id;
            }
            else if (at > 0)
            {
                ids << QStringLiteral("%1/custom/%2/%3").arg(engineId, id.mid(at + 1), id.left(at));
            }
            else
            {
                ids << QStringLiteral("%1/%2/%3").arg(engineId, PDFOCRConfiguration::getProfileIdentifier(request.profile), id);
            }
        }
        return ids;
    }

    /// A text of a model or of the manager in a sentence: one line, bounded
    static QString cut(const QString& text)
    {
        QString result = text.simplified();
        if (result.size() > MAXIMUM_ERROR_LENGTH)
        {
            result = result.left(MAXIMUM_ERROR_LENGTH) + QStringLiteral("…");
        }
        return result;
    }

    /// The key of a column of the table as a text (the columns sorted by a number have none)
    static QString getSortText(const PDFOCRModelInfo& model, int column)
    {
        switch (column)
        {
            case PDFAppOcrLanguageTableModel::LanguageColumn:
                return model.name.isEmpty() ? model.language : model.name;
            case PDFAppOcrLanguageTableModel::CodeColumn:
                return model.language;
            case PDFAppOcrLanguageTableModel::OriginColumn:
                return PDFAppOcrLanguageTexts::getOriginText(model.origin);
            case PDFAppOcrLanguageTableModel::VersionColumn:
                return PDFAppOcrLanguageTexts::getVersionText(model);
            default:
                break;
        }
        return QString();
    }

    /// The order of two rows by a column (< 0, 0, > 0): Models, Size and State by their numbers, the rest by the text of
    /// the cell (case insensitive, the same in every locale)
    static int compareRows(const PDFOCRModelInfo& left, const PDFOCRModelInfo& right, int column)
    {
        switch (column)
        {
            case PDFAppOcrLanguageTableModel::ModelsColumn:
                return int(left.profile) - int(right.profile);
            case PDFAppOcrLanguageTableModel::SizeColumn:
                return left.size < right.size ? -1 : (left.size > right.size ? 1 : 0);
            case PDFAppOcrLanguageTableModel::StateColumn:
                return int(left.state) - int(right.state);
            default:
                break;
        }
        return QString::compare(getSortText(left, column), getSortText(right, column), Qt::CaseInsensitive);
    }

    /// The comparator of the sort of the table (std::stable_sort)
    class RowComparator
    {
    public:
        explicit RowComparator(int column, bool isDescending) :
            m_column(column),
            m_isDescending(isDescending)
        {

        }

        bool operator()(const PDFOCRModelInfo& left, const PDFOCRModelInfo& right) const
        {
            const int result = compareRows(left, right, m_column);
            return m_isDescending ? result > 0 : result < 0;
        }

    private:
        int m_column;
        bool m_isDescending;
    };

    /// The window a request belongs to: the top-level window of the requester, past the dialogs over it (a button of a
    /// dialog of the window opens the manager of the window); the active window without a requester
    static QWidget* findWindow(const QObject* requester)
    {
        QWidget* window = nullptr;
        for (const QObject* object = requester; object && !window; object = object->parent())
        {
            if (const QWidget* widget = qobject_cast<const QWidget*>(object))
            {
                window = widget->window();
            }
        }
        if (!window)
        {
            window = QApplication::activeWindow();
        }

        // The window under the dialogs and the popups over it (a panel of the toolbar is a popup); bounded by the depth
        // of the windows (each step goes to a parent)
        while (window && window->parentWidget())
        {
            window = window->parentWidget()->window();
        }
        return window;
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrLanguageTexts
// -------------------------------------------------------------------------

QString PDFAppOcrLanguageTexts::getTitle()
{
    return tr("Manage OCR languages");
}

QString PDFAppOcrLanguageTexts::getSubtitle()
{
    return tr("Built-in models work without the internet. Other models are downloaded from the official Tesseract repositories (tessdata_fast, tessdata, tessdata_best) according to the catalog shipped with the application; every file is verified by its size and SHA-256. Documents and recognized text are never sent anywhere.");
}

QString PDFAppOcrLanguageTexts::getSearchPlaceholder()
{
    return tr("Name or code, for example Czech or ces");
}

QString PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile profile)
{
    switch (profile)
    {
        case PDFOCRModelProfile::Fast:
            return tr("Fast");
        case PDFOCRModelProfile::Standard:
            return tr("Standard");
        case PDFOCRModelProfile::Best:
            return tr("Quality");
    }
    return QString();
}

QString PDFAppOcrLanguageTexts::getProfileIconName(PDFOCRModelProfile profile)
{
    switch (profile)
    {
        case PDFOCRModelProfile::Fast:
            return QStringLiteral("zap");
        case PDFOCRModelProfile::Standard:
            return QStringLiteral("models-standard");
        case PDFOCRModelProfile::Best:
            return QStringLiteral("award");
    }
    return QStringLiteral("zap");
}

QString PDFAppOcrLanguageTexts::getOriginText(PDFOCRModelOrigin origin)
{
    switch (origin)
    {
        case PDFOCRModelOrigin::None:
            return tr("Not installed");
        case PDFOCRModelOrigin::BuiltIn:
            return tr("Built-in");
        case PDFOCRModelOrigin::Downloaded:
            return tr("Downloaded");
        case PDFOCRModelOrigin::Imported:
            return tr("Imported · unverified");
    }
    return QString();
}

QString PDFAppOcrLanguageTexts::getOriginIconName(PDFOCRModelOrigin origin)
{
    switch (origin)
    {
        case PDFOCRModelOrigin::None:
            return QStringLiteral("globe");
        case PDFOCRModelOrigin::BuiltIn:
            return QStringLiteral("drive");
        case PDFOCRModelOrigin::Downloaded:
            return QStringLiteral("download");
        case PDFOCRModelOrigin::Imported:
            return QStringLiteral("import");
    }
    return QStringLiteral("globe");
}

QString PDFAppOcrLanguageTexts::getStateText(const PDFOCRModelInfo& model)
{
    switch (model.state)
    {
        case PDFOCRModelState::BuiltIn:
            return tr("Built-in");
        case PDFOCRModelState::Installed:
            return tr("Installed");
        case PDFOCRModelState::Available:
            return tr("Available for download");
        case PDFOCRModelState::UpdateAvailable:
            return tr("Update available");
        case PDFOCRModelState::Downloading:
            return tr("Downloading");
        case PDFOCRModelState::Verifying:
            return tr("Verifying");
        case PDFOCRModelState::Error:
        {
            // "Error – checksum mismatch": the reason of the manager (a text of the application, cut to one line)
            const QString reason = PDFAppOcrLanguageManagerHelper::cut(model.errorMessage);
            return reason.isEmpty() ? tr("Error") : tr("Error – %1").arg(reason);
        }
        case PDFOCRModelState::Incompatible:
            return tr("Incompatible");
    }
    return QString();
}

QString PDFAppOcrLanguageTexts::getStateIconName(PDFOCRModelState state)
{
    switch (state)
    {
        case PDFOCRModelState::BuiltIn:
            return QStringLiteral("check");
        case PDFOCRModelState::Installed:
            return QStringLiteral("installed");
        case PDFOCRModelState::Available:
            return QStringLiteral("globe");
        case PDFOCRModelState::UpdateAvailable:
            return QStringLiteral("refresh-cw");
        case PDFOCRModelState::Downloading:
            return QStringLiteral("download");
        case PDFOCRModelState::Verifying:
            return QStringLiteral("shield");
        case PDFOCRModelState::Error:
        case PDFOCRModelState::Incompatible:
            return QStringLiteral("alert-circle");
    }
    return QStringLiteral("check");
}

PDFAccentHue PDFAppOcrLanguageTexts::getStateHue(PDFOCRModelState state)
{
    switch (state)
    {
        case PDFOCRModelState::BuiltIn:
            return PDFAccentHue::Neutral;
        case PDFOCRModelState::Installed:
            return PDFAccentHue::Green;
        case PDFOCRModelState::Available:
        case PDFOCRModelState::Downloading:
        case PDFOCRModelState::Verifying:
            return PDFAccentHue::Blue;
        case PDFOCRModelState::UpdateAvailable:
            return PDFAccentHue::Amber;
        case PDFOCRModelState::Error:
        case PDFOCRModelState::Incompatible:
            return PDFAccentHue::Red;
    }
    return PDFAccentHue::Neutral;
}

QString PDFAppOcrLanguageTexts::getVersionText(const PDFOCRModelInfo& model)
{
    // Frame convert-ocr-languages: "–" of an imported model, "4.0.0 → 4.1.0" of an update
    const QString dash = QStringLiteral("–");
    if (model.origin == PDFOCRModelOrigin::Imported)
    {
        return dash;
    }
    if (model.state == PDFOCRModelState::UpdateAvailable && !model.installedVersion.isEmpty() && !model.version.isEmpty() && model.installedVersion != model.version)
    {
        return tr("%1 → %2").arg(model.installedVersion, model.version);
    }
    if (!model.version.isEmpty())
    {
        return model.version;
    }
    return model.installedVersion.isEmpty() ? dash : model.installedVersion;
}

QString PDFAppOcrLanguageTexts::getSizeText(qint64 bytes)
{
    return bytes > 0 ? PDFAppLocale::formatDataSize(bytes, 1, QLocale::DataSizeSIFormat) : QStringLiteral("–");
}

QString PDFAppOcrLanguageTexts::getModelName(const PDFOCRModelInfo& model)
{
    // "German (deu)"; a model without a name is its code
    if (model.name.isEmpty() || model.name == model.language)
    {
        return model.language;
    }
    return tr("%1 (%2)").arg(model.name, model.language);
}

QString PDFAppOcrLanguageTexts::getDetailText(const std::vector<PDFOCRModelInfo>& selection)
{
    using Helper = PDFAppOcrLanguageManagerHelper;

    if (selection.empty())
    {
        return tr("Select a language to see its models, its license and its file.");
    }

    if (selection.size() == 1)
    {
        const PDFOCRModelInfo& model = selection.front();
        if (model.origin == PDFOCRModelOrigin::Imported)
        {
            // Frame convert-ocr-languages-imported (123)
            return tr("%1 · %2 · imported into the %3 models. Its origin is not verified – use it only if you trust its source.")
                .arg(model.name.isEmpty() ? model.language : model.name, model.language, getProfileText(model.profile));
        }

        // Frame convert-ocr-languages, the default detail line: "German (deu) · Quality · License: Apache 2.0 · File: … ·
        // 1 model selected, 15.2 MB"
        QStringList parts;
        parts << getModelName(model) << getProfileText(model.profile);
        if (!model.license.isEmpty())
        {
            parts << tr("License: %1").arg(Helper::cut(model.license));
        }
        if (!model.path.isEmpty())
        {
            parts << tr("File: %1").arg(QDir::toNativeSeparators(model.path));
        }
        if (model.isHidden)
        {
            parts << tr("hidden in the language lists");
        }
        if ((model.state == PDFOCRModelState::Error || model.state == PDFOCRModelState::Incompatible) && !model.errorMessage.isEmpty())
        {
            parts << tr("Error: %1").arg(Helper::cut(model.errorMessage));
        }
        // Frame convert-ocr-languages: "1 model selected, 15.2 MB" (the singular form, R13b-8)
        parts << tr("%Ln model selected, %1", nullptr, 1).arg(getSizeText(model.size));
        return parts.join(QStringLiteral(" · "));
    }

    // Frame 118: "2 models selected: German (deu) · Quality · installed, 15.2 MB; French (fra) · Fast · available for
    // download, 1.1 MB" with the total size; at most MAXIMUM_NAMED_MODELS named
    qint64 total = 0;
    QStringList items;
    for (const PDFOCRModelInfo& model : selection)
    {
        total += qMax(qint64(0), model.size);
        if (items.size() < MAXIMUM_NAMED_MODELS)
        {
            items << tr("%1 · %2 · %3, %4").arg(getModelName(model), getProfileText(model.profile), Helper::getStateWord(model.state), getSizeText(model.size));
        }
    }
    QString list = items.join(QStringLiteral("; "));
    const int more = int(selection.size()) - int(items.size());
    if (more > 0)
    {
        list = tr("%1; and %Ln more", nullptr, more).arg(list);
    }
    return tr("%Ln models selected: %1 · %2 in total", nullptr, int(selection.size())).arg(list, getSizeText(total));
}

QString PDFAppOcrLanguageTexts::getProgressText(const PDFOCRRuntime::DownloadProgress& progress)
{
    if (progress.models <= 0)
    {
        return QString();
    }

    // The singular forms as the batch writes them (R13b-8: no .ts makes "1 models" right)
    const bool isOne = progress.models == 1;
    if (progress.totalBytes > 0)
    {
        const qint64 percent = std::clamp<qint64>(qint64(100) * progress.receivedBytes / progress.totalBytes, 0, 100);
        return (isOne ? tr("Downloading %Ln model… %1 %", nullptr, progress.models) : tr("Downloading %Ln models… %1 %", nullptr, progress.models))
            .arg(PDFAppLocale::formatNumber(percent));
    }
    return (isOne ? tr("Downloading %Ln model… %1", nullptr, progress.models) : tr("Downloading %Ln models… %1", nullptr, progress.models))
        .arg(getSizeText(progress.receivedBytes));
}

QString PDFAppOcrLanguageTexts::getFootnote(const QString& userDirectory)
{
    return tr("User models are stored in %1 and are shared with the command line tool.").arg(QDir::toNativeSeparators(userDirectory));
}

QString PDFAppOcrLanguageTexts::getDownloadButtonText(qint64 bytes)
{
    return tr("Download %1").arg(getSizeText(bytes));
}

QString PDFAppOcrLanguageTexts::getDownloadItemDetail(const PDFOCRModelInfo& model, const QString& repository)
{
    // Frame 120: "tessdata_fast", "update 4.0.0 → 4.1.0 · tessdata_best"
    QStringList parts;
    if (model.state == PDFOCRModelState::UpdateAvailable)
    {
        parts << tr("update %1").arg(getVersionText(model));
    }
    if (!repository.isEmpty())
    {
        parts << repository;
    }
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppOcrLanguageTexts::getRemoveTitle(int count)
{
    return count == 1 ? tr("Remove %Ln user model?", nullptr, count) : tr("Remove %Ln user models?", nullptr, count);
}

QString PDFAppOcrLanguageTexts::getRemoveText(const std::vector<PDFOCRModelInfo>& models)
{
    // Frame 124: "German (deu) · Quality · 15.2 MB and Czech (custom) · ces@import1 · 12.9 MB. If a built-in version of
    // the language exists, it is used again. OCR projects are not affected."
    QStringList items;
    for (const PDFOCRModelInfo& model : models)
    {
        if (items.size() >= MAXIMUM_NAMED_MODELS)
        {
            break;
        }

        if (model.origin == PDFOCRModelOrigin::Imported)
        {
            items << tr("%1 · %2 · %3").arg(model.name.isEmpty() ? model.language : model.name, model.language, getSizeText(model.size));
        }
        else
        {
            items << tr("%1 · %2 · %3").arg(getModelName(model), getProfileText(model.profile), getSizeText(model.size));
        }
    }
    return tr("%1. If a built-in version of the language exists, it is used again. OCR projects are not affected.")
        .arg(PDFAppOcrLanguageManagerHelper::joinItems(items, int(models.size())));
}

QString PDFAppOcrLanguageTexts::getNoDownloadReason()
{
    return tr("Select a model that is available for download, has an update or failed to download.");
}

QString PDFAppOcrLanguageTexts::getNoUpdateReason()
{
    return tr("Select an installed model that has an update available.");
}

QString PDFAppOcrLanguageTexts::getNoCancelReason()
{
    return tr("Select a model that is being downloaded.");
}

QString PDFAppOcrLanguageTexts::getNoRetryReason()
{
    return tr("Select a model whose download failed.");
}

QString PDFAppOcrLanguageTexts::getNoRemoveReason()
{
    return tr("Select a downloaded or imported model. Built-in models cannot be removed; they can be hidden.");
}

QString PDFAppOcrLanguageTexts::getNoSelectionReason()
{
    return tr("Select the models first.");
}

QString PDFAppOcrLanguageTexts::getTooManyReason()
{
    return tr("At most %1 models can be changed at once.").arg(PDFAppLocale::formatNumber(PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST));
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageTableModel
// -------------------------------------------------------------------------

PDFAppOcrLanguageTableModel::PDFAppOcrLanguageTableModel(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppOcrLanguageTableModel::~PDFAppOcrLanguageTableModel()
{

}

int PDFAppOcrLanguageTableModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int PDFAppOcrLanguageTableModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant PDFAppOcrLanguageTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
    {
        return QVariant();
    }

    if (role == Qt::TextAlignmentRole)
    {
        return section == SizeColumn ? QVariant(int(Qt::AlignRight | Qt::AlignVCenter)) : QVariant(int(Qt::AlignLeft | Qt::AlignVCenter));
    }

    if (role != Qt::DisplayRole)
    {
        return QVariant();
    }

    switch (section)
    {
        case LanguageColumn:
            return tr("Language");
        case CodeColumn:
            return tr("Code");
        case ModelsColumn:
            return tr("Models");
        case OriginColumn:
            return tr("Origin");
        case VersionColumn:
            return tr("Version");
        case SizeColumn:
            return tr("Size");
        case StateColumn:
            return tr("State");
        default:
            break;
    }
    return QVariant();
}

QVariant PDFAppOcrLanguageTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= int(m_rows.size()))
    {
        return QVariant();
    }

    const PDFOCRModelInfo& model = m_rows[size_t(index.row())];
    const int column = index.column();
    switch (role)
    {
        case ModelIdRole:
            return model.id;

        case MutedRole:
            return !model.isUsable() || model.isHidden;

        case ProgressRole:
            return model.state == PDFOCRModelState::Downloading ? std::clamp(model.downloadProgress, 0, 100) : -1;

        case HueRole:
            return int(PDFAppOcrLanguageTexts::getStateHue(model.state));

        case IconNameRole:
            switch (column)
            {
                case LanguageColumn:
                    return model.isOrientationData() ? QStringLiteral("orientation-auto") : QStringLiteral("languages");
                case ModelsColumn:
                    return PDFAppOcrLanguageTexts::getProfileIconName(model.profile);
                case OriginColumn:
                    return PDFAppOcrLanguageTexts::getOriginIconName(model.origin);
                case StateColumn:
                    return PDFAppOcrLanguageTexts::getStateIconName(model.state);
                default:
                    break;
            }
            return QVariant();

        case Qt::DecorationRole:
            if (column == ModelsColumn || column == OriginColumn)
            {
                return PDFThemeIcons::getIcon(data(index, IconNameRole).toString());
            }
            return QVariant();

        case Qt::TextAlignmentRole:
            return column == SizeColumn ? QVariant(int(Qt::AlignRight | Qt::AlignVCenter)) : QVariant(int(Qt::AlignLeft | Qt::AlignVCenter));

        case Qt::ToolTipRole:
            if (column == StateColumn || column == LanguageColumn)
            {
                // The whole text of the cell (the pill and the name are elided) - plain text (R13b-2): the name of an
                // imported model comes from its file name, the error of a download quotes the reason of the server
                return PDFAppPlainText::toToolTip(data(index, Qt::DisplayRole).toString());
            }
            return QVariant();

        case Qt::DisplayRole:
            switch (column)
            {
                case LanguageColumn:
                {
                    const QString name = model.name.isEmpty() ? model.language : model.name;
                    return model.isHidden ? tr("%1 (hidden)").arg(name) : name;
                }
                case CodeColumn:
                    return model.language;
                case ModelsColumn:
                    return PDFAppOcrLanguageTexts::getProfileText(model.profile);
                case OriginColumn:
                    return PDFAppOcrLanguageTexts::getOriginText(model.origin);
                case VersionColumn:
                    return PDFAppOcrLanguageTexts::getVersionText(model);
                case SizeColumn:
                    return PDFAppOcrLanguageTexts::getSizeText(model.size);
                case StateColumn:
                    return PDFAppOcrLanguageTexts::getStateText(model);
                default:
                    break;
            }
            return QVariant();

        default:
            break;
    }
    return QVariant();
}

void PDFAppOcrLanguageTableModel::setRows(std::vector<PDFOCRModelInfo> rows)
{
    beginResetModel();
    m_rows = std::move(rows);
    if (m_rows.size() > size_t(PDFOCRModelView::MAXIMUM_MODELS))
    {
        m_rows.resize(size_t(PDFOCRModelView::MAXIMUM_MODELS));
    }
    sortRows();
    endResetModel();
}

void PDFAppOcrLanguageTableModel::sort(int column, Qt::SortOrder order)
{
    if (column < -1 || column >= ColumnCount)
    {
        return;
    }
    m_sortColumn = column;
    m_sortOrder = order;
    if (column < 0)
    {
        // The order of the filter comes with the next rows (the dialog makes them again at every change)
        return;
    }

    // The persistent indexes (the selection, the current row) follow their models: the identifiers of their rows
    // before the sort, their rows after it (a map made once)
    Q_EMIT layoutAboutToBeChanged(QList<QPersistentModelIndex>(), QAbstractItemModel::VerticalSortHint);
    const QModelIndexList oldIndexes = persistentIndexList();
    QStringList oldIds;
    for (const QModelIndex& index : oldIndexes)
    {
        oldIds << (index.row() >= 0 && index.row() < int(m_rows.size()) ? m_rows[size_t(index.row())].id : QString());
    }

    sortRows();

    std::map<QString, int> newRows;
    for (size_t row = 0; row < m_rows.size(); ++row)
    {
        newRows.emplace(m_rows[row].id, int(row));
    }
    QModelIndexList newIndexes;
    for (qsizetype i = 0; i < oldIndexes.size(); ++i)
    {
        const auto it = newRows.find(oldIds[i]);
        newIndexes << (it != newRows.end() ? index(it->second, oldIndexes[i].column()) : QModelIndex());
    }
    changePersistentIndexList(oldIndexes, newIndexes);
    Q_EMIT layoutChanged(QList<QPersistentModelIndex>(), QAbstractItemModel::VerticalSortHint);
}

void PDFAppOcrLanguageTableModel::sortRows()
{
    if (m_sortColumn < 0)
    {
        return;
    }

    // Stable, so equal keys keep the order of the filter
    std::stable_sort(m_rows.begin(), m_rows.end(), PDFAppOcrLanguageManagerHelper::RowComparator(m_sortColumn, m_sortOrder == Qt::DescendingOrder));
}

int PDFAppOcrLanguageTableModel::updateRows(const std::vector<PDFOCRModelInfo>& models)
{
    std::map<QString, const PDFOCRModelInfo*> byId;
    for (const PDFOCRModelInfo& model : models)
    {
        byId.emplace(model.id, &model);
    }

    // Only the rows, whose shown values changed, are told (a progress tick repaints its row)
    int changed = 0;
    for (size_t row = 0; row < m_rows.size(); ++row)
    {
        const auto it = byId.find(m_rows[row].id);
        if (it == byId.end())
        {
            continue;
        }

        const PDFOCRModelInfo& model = *it->second;
        PDFOCRModelInfo& current = m_rows[row];
        const bool isSame = current.state == model.state && current.downloadProgress == model.downloadProgress && current.errorMessage == model.errorMessage &&
                            current.isHidden == model.isHidden && current.installedVersion == model.installedVersion && current.origin == model.origin &&
                            current.size == model.size && current.path == model.path;
        if (!isSame)
        {
            current = model;
            ++changed;
            Q_EMIT dataChanged(index(int(row), 0), index(int(row), ColumnCount - 1));
        }
    }
    return changed;
}

int PDFAppOcrLanguageTableModel::findRow(const QString& modelId) const
{
    for (size_t row = 0; row < m_rows.size(); ++row)
    {
        if (m_rows[row].id == modelId)
        {
            return int(row);
        }
    }
    return -1;
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageDelegate
// -------------------------------------------------------------------------

PDFAppOcrLanguageDelegate::PDFAppOcrLanguageDelegate(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppOcrLanguageDelegate::~PDFAppOcrLanguageDelegate()
{

}

void PDFAppOcrLanguageDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    using Model = PDFAppOcrLanguageTableModel;
    using Helper = PDFAppOcrLanguageManagerHelper;

    const int column = index.column();
    if (column != Model::LanguageColumn && column != Model::CodeColumn && column != Model::StateColumn)
    {
        BaseClass::paint(painter, option, index);
        return;
    }

    // The background, the selection and the focus of the cell as the style draws them, without its text
    QStyleOptionViewItem itemOption = option;
    initStyleOption(&itemOption, index);
    itemOption.text.clear();
    itemOption.icon = QIcon();
    itemOption.features &= ~(QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration);
    const QWidget* widget = option.widget;
    const QStyle* style = widget ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &itemOption, painter, widget);

    const PDFComponentPainter::State state(option.state, option.direction);
    const QRectF cell = QRectF(option.rect).adjusted(Helper::CELL_PADDING, 0, -Helper::CELL_PADDING, 0);
    const bool isMuted = index.data(Model::MutedRole).toBool();
    const QString text = index.data(Qt::DisplayRole).toString();

    switch (column)
    {
        case Model::LanguageColumn:
        {
            // The tile (languages / orientation-auto; muted when not installed) and the name
            PDFComponentPainter::IconBadge badge;
            badge.iconName = index.data(Model::IconNameRole).toString();
            badge.extent = TILE_EXTENT;
            badge.iconExtent = Helper::ICON_EXTENT;
            badge.radius = 6;
            badge.fill = isMuted ? PDFThemeColors::BgSubtle : PDFThemeColors::AccentBlueBg;
            badge.iconColor = isMuted ? PDFThemeColors::IconMuted : PDFThemeColors::AccentBlueIcon;
            const QRectF tile(cell.left(), cell.center().y() - TILE_EXTENT / 2.0, TILE_EXTENT, TILE_EXTENT);
            PDFComponentPainter::paintIconBadge(painter, state.visualRect(cell, tile), badge, state);

            const QRectF textRect(tile.right() + Helper::TILE_GAP, cell.top(), qMax(0.0, cell.right() - tile.right() - Helper::TILE_GAP), cell.height());
            PDFComponentPainter::drawElidedText(painter, state, state.visualRect(cell, textRect), text, PDFThemeFonts::getFont(PDFThemeFonts::Role::Body),
                                                isMuted ? PDFThemeColors::TextSecondary : PDFThemeColors::TextPrimary, PDFComponentPainter::TextKind::Data);
            break;
        }

        case Model::CodeColumn:
        {
            // The code tag (a text of a model: drawn, never interpreted)
            const PDFComponentPainter::Tag tag{ text };
            const QSize size = PDFComponentPainter::getTagSize(tag);
            const QRectF tagRect(cell.left(), cell.center().y() - size.height() / 2.0, qMin(qreal(size.width()), cell.width()), size.height());
            PDFComponentPainter::paintTag(painter, state.visualRect(cell, tagRect), tag, PDFComponentPainter::State());
            break;
        }

        case Model::StateColumn:
        {
            // The pill of the state and the small bar of a download
            PDFComponentPainter::StatusBadge badge;
            badge.text = text;
            badge.iconName = index.data(Model::IconNameRole).toString();
            badge.hue = PDFAccentHue(index.data(Model::HueRole).toInt());
            const int progress = index.data(Model::ProgressRole).toInt();
            const qreal barSpace = progress >= 0 ? BAR_WIDTH + Helper::TILE_GAP : 0;
            const QSize size = PDFComponentPainter::getStatusBadgeSize(badge);
            const qreal badgeWidth = qMax(0.0, qMin(qreal(size.width()), cell.width() - barSpace));
            const QRectF badgeRect(cell.left(), cell.center().y() - size.height() / 2.0, badgeWidth, size.height());
            PDFComponentPainter::paintStatusBadge(painter, state.visualRect(cell, badgeRect), badge, PDFComponentPainter::State());

            if (progress >= 0 && cell.width() >= barSpace)
            {
                const QRectF track(badgeRect.right() + Helper::TILE_GAP, cell.center().y() - BAR_HEIGHT / 2.0, BAR_WIDTH, BAR_HEIGHT);
                const QRectF done(track.left(), track.top(), track.width() * progress / 100.0, track.height());
                PDFPainterStateGuard guard(painter);
                painter->setRenderHint(QPainter::Antialiasing, true);
                painter->setPen(Qt::NoPen);
                const PDFThemeManager* theme = PDFThemeManager::getInstance();
                painter->setBrush(theme->getColor(PDFThemeColors::BgTrack));
                painter->drawRoundedRect(state.visualRect(cell, track), BAR_HEIGHT / 2.0, BAR_HEIGHT / 2.0);
                if (done.width() > 0)
                {
                    painter->setBrush(theme->getColor(PDFThemeColors::AccentBlueIcon));
                    painter->drawRoundedRect(state.visualRect(cell, done), BAR_HEIGHT / 2.0, BAR_HEIGHT / 2.0);
                }
            }
            break;
        }

        default:
            break;
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageManagerDialog
// -------------------------------------------------------------------------

std::vector<PDFAppOcrChoice> PDFAppOcrLanguageManagerDialog::getModelsChoices()
{
    // Frame 119, the list Models (w 190)
    return
    {
        PDFAppOcrChoice{ int(PDFOCRModelViewProfile::All), tr("All models"), QString(), QStringLiteral("list"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewProfile::Fast), PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Fast), QString(), QStringLiteral("zap"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewProfile::Standard), PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Standard), QString(), QStringLiteral("models-standard"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewProfile::Quality), PDFAppOcrLanguageTexts::getProfileText(PDFOCRModelProfile::Best), QString(), QStringLiteral("award"), QString() },
    };
}

std::vector<PDFAppOcrChoice> PDFAppOcrLanguageManagerDialog::getStateChoices()
{
    // Frame 119, the list State (w 260)
    return
    {
        PDFAppOcrChoice{ int(PDFOCRModelViewState::All), tr("All states"), QString(), QStringLiteral("list"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::InstalledAndBuiltIn), tr("Installed and built-in"), QString(), QStringLiteral("drive"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::BuiltIn), tr("Built-in"), QString(), QStringLiteral("check"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::Installed), tr("Installed"), QString(), QStringLiteral("installed"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::Available), tr("Available for download"), QString(), QStringLiteral("globe"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::UpdateAvailable), tr("Update available"), QString(), QStringLiteral("refresh-cw"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::Downloading), tr("Downloading"), QString(), QStringLiteral("download"), QString() },
        PDFAppOcrChoice{ int(PDFOCRModelViewState::Error), tr("Error"), QString(), QStringLiteral("alert-circle"), QString() },
    };
}

PDFAppOcrLanguageManagerDialog::PDFAppOcrLanguageManagerDialog(PDFOCRRuntime* runtime, const PDFOCRLanguageManagerRequest& request, QWidget* parent) :
    BaseClass(PDFThemeIcons::Badge::Information, true, PDFAppOcrLanguageTexts::getTitle(), PDFAppOcrLanguageTexts::getSubtitle(), WIDTH, parent),
    PDFRetirable(this),
    m_runtime(runtime),
    m_engineId(request.engineId.isEmpty() ? QStringLiteral("tesseract") : request.engineId)
{
    using Helper = PDFAppOcrLanguageManagerHelper;

    setObjectName(QStringLiteral("ocrLanguageManager"));

    // The manager asks nothing the window waits for: documents opened meanwhile (another process, a drop) are opened
    // under it, as under a message box that only informs
    setProperty(PDFAppMainWindow::NON_BLOCKING_PROPERTY, true);

    QWidget* content = new QWidget(this);
    content->setObjectName(QStringLiteral("ocrLanguagesContent"));
    QVBoxLayout* layout = Helper::createColumn(content, Helper::BLOCK_GAP);
    layout->addWidget(createFilterRow());

    // The table: a model over the rows of the filter, the cells of the frame by the delegate
    m_model = new PDFAppOcrLanguageTableModel(this);
    m_view = new PDFTreeView(content);
    m_view->setObjectName(QStringLiteral("ocrLanguagesTable"));
    m_view->setRowStyle(PDFTreeView::RowStyle::Certificate);
    m_view->setRootIsDecorated(false);
    m_view->setItemsExpandable(false);
    m_view->setUniformRowHeights(true);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setItemDelegate(new PDFAppOcrLanguageDelegate(m_view));
    m_view->setModel(m_model);
    m_view->setAccessibleName(tr("Language models"));
    m_view->setFixedHeight(TABLE_HEIGHT);
    QHeaderView* header = m_view->header();
    header->setStretchLastSection(false);
    header->setSectionsMovable(false);
    header->setSectionResizeMode(QHeaderView::Fixed);
    header->setSectionResizeMode(PDFAppOcrLanguageTableModel::LanguageColumn, QHeaderView::Stretch);
    header->resizeSection(PDFAppOcrLanguageTableModel::CodeColumn, Helper::CODE_WIDTH);
    header->resizeSection(PDFAppOcrLanguageTableModel::ModelsColumn, Helper::MODELS_WIDTH);
    header->resizeSection(PDFAppOcrLanguageTableModel::OriginColumn, Helper::ORIGIN_WIDTH);
    header->resizeSection(PDFAppOcrLanguageTableModel::VersionColumn, Helper::VERSION_WIDTH);
    header->resizeSection(PDFAppOcrLanguageTableModel::SizeColumn, Helper::BYTES_WIDTH);
    header->resizeSection(PDFAppOcrLanguageTableModel::StateColumn, Helper::STATE_WIDTH);

    // A click on a column header sorts the rows by it (the model keeps the selection and the current row on their
    // models); until the first click the order of the filter
    header->setSortIndicator(-1, Qt::AscendingOrder);
    header->setSortIndicatorShown(true);
    header->setSectionsClickable(true);
    m_view->setSortingEnabled(true);

    // The header is not reached by the keyboard: Alt and the arrows sort (Ctrl and the arrows move the current row of
    // the selection of more rows); a child of the table
    new PDFAppOcrTableSort(m_view, Qt::AltModifier);
    m_view->setAccessibleDescription(tr("Alt with the arrow keys sorts by another column or changes the order."));
    layout->addWidget(m_view);

    // The detail line of the selection (texts of the models: plain text)
    m_detail = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, content);
    m_detail->setObjectName(QStringLiteral("ocrLanguagesDetail"));
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setWordWrap(true);
    layout->addWidget(m_detail);

    // "Downloading 2 models… 62 %"
    m_progressRow = new QWidget(content);
    m_progressRow->setObjectName(QStringLiteral("ocrLanguagesProgressRow"));
    QHBoxLayout* progressLayout = Helper::createRow(m_progressRow, Helper::BLOCK_GAP);
    m_progressBar = new QProgressBar(m_progressRow);
    m_progressBar->setObjectName(QStringLiteral("ocrLanguagesProgressBar"));
    m_progressBar->setRange(0, 100);
    m_progressBar->setTextVisible(false);
    m_progressBar->setAccessibleName(tr("Download progress"));
    progressLayout->addWidget(m_progressBar, 1);
    m_progressLabel = new PDFLabel(QString(), PDFThemeFonts::Role::Small, PDFThemeColors::TextSecondary, m_progressRow);
    m_progressLabel->setObjectName(QStringLiteral("ocrLanguagesProgress"));
    m_progressLabel->setTextFormat(Qt::PlainText);
    progressLayout->addWidget(m_progressLabel);
    m_progressRow->hide();
    layout->addWidget(m_progressRow);

    // The reason of a refused command or of a failed import / removal
    PDFAppParagraph* errorText = nullptr;
    m_errorRow = createErrorRow(content, &errorText);
    m_errorRow->setObjectName(QStringLiteral("ocrLanguagesError"));
    m_errorText = errorText;
    layout->addWidget(m_errorRow);

    layout->addWidget(createButtonRows());

    const QString userDirectory = runtime ? runtime->getModelManager()->getUserDirectory() : QString();
    m_footnote = new PDFLabel(PDFAppOcrLanguageTexts::getFootnote(userDirectory), PDFThemeFonts::Role::Small, PDFThemeColors::TextMuted, content);
    m_footnote->setObjectName(QStringLiteral("ocrLanguagesFootnote"));
    m_footnote->setTextFormat(Qt::PlainText);
    m_footnote->setWordWrap(true);
    layout->addWidget(m_footnote);
    addContent(content);

    // "Close" (Primary)
    m_closeButton = addActionButton(tr("Close"), true, false);
    m_closeButton->setObjectName(QStringLiteral("ocrLanguagesClose"));
    connect(m_closeButton.data(), &QPushButton::clicked, this, &PDFAppOcrLanguageManagerDialog::onCloseClicked);

    // The selection reacts from the event loop (the relay is a child); the runtime is outside of the subtree
    m_relay = new PDFAppItemViewSignalRelay(m_view, this);
    connect(m_relay.data(), &PDFAppItemViewSignalRelay::selectionChanged, this, &PDFAppOcrLanguageManagerDialog::onSelectionChanged);
    if (runtime)
    {
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppOcrLanguageManagerDialog::onModelsRefreshed);
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelStatesChanged, this, &PDFAppOcrLanguageManagerDialog::onModelStatesChanged);
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::activeRecognitionCountChanged, this, &PDFAppOcrLanguageManagerDialog::onRecognitionCountChanged);
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelDownloadFinished, this, &PDFAppOcrLanguageManagerDialog::onDownloadFinished);
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelImportFinished, this, &PDFAppOcrLanguageManagerDialog::onImportFinished);
        PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelRemovalFinished, this, &PDFAppOcrLanguageManagerDialog::onRemovalFinished);

        // The list may never have been read (the dialog opened from Settings before any tool): one refresh
        if (!runtime->isModelListReady() && !runtime->isModelRefreshRunning())
        {
            runtime->refreshModels();
        }
    }

    m_pendingSelection = Helper::getModelIds(request, m_engineId);
    rebuildRows();
}

PDFAppOcrLanguageManagerDialog::~PDFAppOcrLanguageManagerDialog()
{

}

QWidget* PDFAppOcrLanguageManagerDialog::createFilterRow()
{
    using Helper = PDFAppOcrLanguageManagerHelper;

    // The search field, "Models" + its list (w 190), "State" + its list (w 260)
    QWidget* row = new QWidget(this);
    row->setObjectName(QStringLiteral("ocrLanguagesFilters"));
    QHBoxLayout* layout = Helper::createRow(row, Helper::FILTER_GAP);

    m_search = new PDFLineEdit(row);
    m_search->setObjectName(QStringLiteral("ocrLanguagesSearch"));
    m_search->setPlaceholderText(PDFAppOcrLanguageTexts::getSearchPlaceholder());
    m_search->setClearButtonEnabled(true);
    m_search->setMaxLength(PDFOCRModelView::MAXIMUM_SEARCH_LENGTH);
    m_search->setAccessibleName(tr("Search languages"));
    layout->addWidget(m_search, 1);

    PDFLabel* modelsLabel = new PDFLabel(tr("Models"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, row);
    layout->addWidget(modelsLabel);
    m_modelsBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrLanguagesModels"), MODELS_LIST_WIDTH, row);
    m_modelsBox->setChoices(getModelsChoices());
    m_modelsBox->setValue(int(PDFOCRModelViewProfile::All));
    m_modelsBox->setAccessibleName(tr("Models"));
    m_modelsBox->setFixedWidth(MODELS_LIST_WIDTH - 60);
    layout->addWidget(m_modelsBox);

    PDFLabel* stateLabel = new PDFLabel(tr("State"), PDFThemeFonts::Role::Body, PDFThemeColors::TextSecondary, row);
    layout->addWidget(stateLabel);
    m_stateBox = new PDFAppOcrChoiceBox(QStringLiteral("ocrLanguagesState"), STATE_LIST_WIDTH, row);
    m_stateBox->setChoices(getStateChoices());
    m_stateBox->setValue(int(PDFOCRModelViewState::All));
    m_stateBox->setAccessibleName(tr("State"));
    m_stateBox->setFixedWidth(STATE_LIST_WIDTH - 110);
    layout->addWidget(m_stateBox);

    // Children: plain connections
    connect(m_search.data(), &QLineEdit::textChanged, this, &PDFAppOcrLanguageManagerDialog::onFilterChanged);
    connect(m_modelsBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrLanguageManagerDialog::onModelsChosen);
    connect(m_stateBox.data(), &PDFAppOcrChoiceBox::valueChosen, this, &PDFAppOcrLanguageManagerDialog::onStateChosen);
    return row;
}

QWidget* PDFAppOcrLanguageManagerDialog::createButtonRows()
{
    using Helper = PDFAppOcrLanguageManagerHelper;

    // The eight Secondary buttons of the frame in two rows (they wrap there)
    QWidget* block = new QWidget(this);
    block->setObjectName(QStringLiteral("ocrLanguagesButtons"));
    QVBoxLayout* layout = Helper::createColumn(block, Helper::BUTTON_GAP);
    QWidget* first = new QWidget(block);
    QHBoxLayout* firstLayout = Helper::createRow(first, Helper::BUTTON_GAP);
    QWidget* second = new QWidget(block);
    QHBoxLayout* secondLayout = Helper::createRow(second, Helper::BUTTON_GAP);
    layout->addWidget(first);
    layout->addWidget(second);

    struct Button
    {
        QPointer<QPushButton>* button;
        QString text;
        QString icon;
        QString name;
        QHBoxLayout* row;
        void (PDFAppOcrLanguageManagerDialog::*slot)();
    };
    const Button buttons[] = {
        { &m_downloadButton, tr("Download"), QStringLiteral("download"), QStringLiteral("ocrLanguagesDownload"), firstLayout, &PDFAppOcrLanguageManagerDialog::onDownloadClicked },
        { &m_updateButton, tr("Update"), QStringLiteral("refresh-cw"), QStringLiteral("ocrLanguagesUpdate"), firstLayout, &PDFAppOcrLanguageManagerDialog::onUpdateClicked },
        { &m_cancelButton, tr("Cancel Download"), QStringLiteral("x-circle"), QStringLiteral("ocrLanguagesCancelDownload"), firstLayout, &PDFAppOcrLanguageManagerDialog::onCancelClicked },
        { &m_retryButton, tr("Retry"), QStringLiteral("repeat"), QStringLiteral("ocrLanguagesRetry"), firstLayout, &PDFAppOcrLanguageManagerDialog::onRetryClicked },
        { &m_importButton, tr("Import from File…"), QStringLiteral("import"), QStringLiteral("ocrLanguagesImport"), firstLayout, &PDFAppOcrLanguageManagerDialog::onImportClicked },
        { &m_removeButton, tr("Remove User Model"), QStringLiteral("trash"), QStringLiteral("ocrLanguagesRemove"), firstLayout, &PDFAppOcrLanguageManagerDialog::onRemoveClicked },
        { &m_hideButton, tr("Hide / Show"), QStringLiteral("eye-off"), QStringLiteral("ocrLanguagesHide"), secondLayout, &PDFAppOcrLanguageManagerDialog::onHideClicked },
        { &m_openFolderButton, tr("Open Folder"), QStringLiteral("folder-open"), QStringLiteral("ocrLanguagesOpenFolder"), secondLayout, &PDFAppOcrLanguageManagerDialog::onOpenFolderClicked },
    };
    for (const Button& button : buttons)
    {
        QPushButton* pushButton = PDFAppPageWidgets::createButton(button.text, button.icon, false, button.row->parentWidget());
        pushButton->setObjectName(button.name);
        pushButton->setAccessibleName(button.text);
        button.row->addWidget(pushButton);
        *button.button = pushButton;
        connect(pushButton, &QPushButton::clicked, this, button.slot);
    }
    firstLayout->addStretch(1);
    secondLayout->addStretch(1);
    return block;
}

void PDFAppOcrLanguageManagerDialog::setFolderOpener(FolderOpener opener)
{
    getFolderOpener() = std::move(opener);
}

PDFAppOcrLanguageManagerDialog::FolderOpener& PDFAppOcrLanguageManagerDialog::getFolderOpener()
{
    static FolderOpener opener;
    return opener;
}

PDFAppDocumentChoiceDialog* PDFAppOcrLanguageManagerDialog::getQuestion() const
{
    return m_question.data();
}

PDFAppOcrLanguageImportDialog* PDFAppOcrLanguageManagerDialog::getImportDialog() const
{
    return m_importDialog.data();
}

QString PDFAppOcrLanguageManagerDialog::getErrorText() const
{
    return m_errorRow && !m_errorRow->isHidden() && m_errorText ? m_errorText->text() : QString();
}

PDFOCRModelViewFilter PDFAppOcrLanguageManagerDialog::getFilter() const
{
    PDFOCRModelViewFilter filter;
    filter.search = m_search ? m_search->text() : QString();
    filter.profile = PDFOCRModelViewProfile(m_modelsBox ? m_modelsBox->getValue(int(PDFOCRModelViewProfile::All)) : int(PDFOCRModelViewProfile::All));
    filter.state = PDFOCRModelViewState(m_stateBox ? m_stateBox->getValue(int(PDFOCRModelViewState::All)) : int(PDFOCRModelViewState::All));
    return filter;
}

bool PDFAppOcrLanguageManagerDialog::isRuntimeUsable(QString* reason) const
{
    const PDFOCRRuntime* runtime = m_runtime.data();
    if (!runtime || runtime->isShutDown() || m_isCloseRequested || PDFDeferredDeletion::isRetired(this))
    {
        if (reason)
        {
            *reason = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::ShutDown);
        }
        return false;
    }
    return true;
}

QStringList PDFAppOcrLanguageManagerDialog::getSelectedIds() const
{
    QStringList ids;
    const QItemSelectionModel* selection = m_view ? m_view->selectionModel() : nullptr;
    if (!selection || !m_model)
    {
        return ids;
    }

    // In the order of the rows (bounded by the rows)
    const std::vector<PDFOCRModelInfo>& rows = m_model->getRows();
    for (size_t row = 0; row < rows.size(); ++row)
    {
        if (selection->isRowSelected(int(row), QModelIndex()))
        {
            ids << rows[row].id;
        }
    }
    return ids;
}

int PDFAppOcrLanguageManagerDialog::selectModels(const QStringList& modelIds)
{
    QItemSelectionModel* selectionModel = m_view ? m_view->selectionModel() : nullptr;
    if (!selectionModel || !m_model)
    {
        return 0;
    }

    // One selection of the rows of the identifiers (a set: linear in the rows)
    const QSet<QString> wanted(modelIds.cbegin(), modelIds.cend());
    QItemSelection selection;
    int count = 0;
    int firstRow = -1;
    const std::vector<PDFOCRModelInfo>& rows = m_model->getRows();
    for (size_t row = 0; row < rows.size(); ++row)
    {
        if (wanted.contains(rows[row].id))
        {
            selection.select(m_model->index(int(row), 0), m_model->index(int(row), PDFAppOcrLanguageTableModel::ColumnCount - 1));
            firstRow = firstRow < 0 ? int(row) : firstRow;
            ++count;
        }
    }
    selectionModel->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (firstRow >= 0)
    {
        selectionModel->setCurrentIndex(m_model->index(firstRow, 0), QItemSelectionModel::NoUpdate);
        m_view->scrollTo(m_model->index(firstRow, 0));
    }
    return count;
}

std::vector<PDFOCRModelInfo> PDFAppOcrLanguageManagerDialog::getModelsOf(const QStringList& modelIds) const
{
    const QSet<QString> wanted(modelIds.cbegin(), modelIds.cend());
    std::vector<PDFOCRModelInfo> models;
    for (const PDFOCRModelInfo& model : m_models)
    {
        if (wanted.contains(model.id))
        {
            models.push_back(model);
        }
    }
    return models;
}

void PDFAppOcrLanguageManagerDialog::applyRequest(const PDFOCRLanguageManagerRequest& request)
{
    if (PDFDeferredDeletion::isRetired(this) || request.modelIds.isEmpty())
    {
        return;
    }

    // The models of the request are shown: the filters are cleared, the rows are selected
    if (m_search)
    {
        const QSignalBlocker blocker(m_search.data());
        m_search->clear();
    }
    if (m_modelsBox)
    {
        m_modelsBox->setValue(int(PDFOCRModelViewProfile::All));
    }
    if (m_stateBox)
    {
        m_stateBox->setValue(int(PDFOCRModelViewState::All));
    }
    m_pendingSelection = PDFAppOcrLanguageManagerHelper::getModelIds(request, request.engineId.isEmpty() ? m_engineId : request.engineId);
    rebuildRows();
}

void PDFAppOcrLanguageManagerDialog::setRequester(QObject* requester)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The previous requester is forgotten by the handle (it may be in its destructor)
    disconnect(m_requesterConnection);
    m_requesterConnection = QMetaObject::Connection();
    m_isRequesterDeleted = false;
    if (requester)
    {
        m_requesterConnection = PDFDeferredDeletion::connect(PDFDeferredDeletion::getNotifier(requester), &PDFLifetimeNotifier::aboutToBeDeleted, this,
                                                             &PDFAppOcrLanguageManagerDialog::onRequesterGone);
    }
}

void PDFAppOcrLanguageManagerDialog::onRequesterGone(QObject* requester)
{
    // The requester (or its page, tool, tab, window) is closed: the dialog and its question go with it, nothing is asked
    if (PDFDeferredDeletion::isRetired(requester))
    {
        PDFDeferredDeletion::retire(this);
        return;
    }

    // It was deleted without a retire: this runs inside its destructor - no focus moves and no window is hidden now, the
    // dialog is retired from the event loop
    m_isRequesterDeleted = true;
    QMetaObject::invokeMethod(this, &PDFAppOcrLanguageManagerDialog::onRequesterDeleted, Qt::QueuedConnection);
}

void PDFAppOcrLanguageManagerDialog::onRequesterDeleted()
{
    // Not when another requester has asked meanwhile
    if (m_isRequesterDeleted)
    {
        PDFDeferredDeletion::retire(this);
    }
}

void PDFAppOcrLanguageManagerDialog::refresh()
{
    rebuildRows();
}

void PDFAppOcrLanguageManagerDialog::rebuildRows()
{
    if (!m_model || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The list of the runtime (a copy under the lock of the manager), the rows of the filter (bounded by
    // PDFOCRModelView::MAXIMUM_MODELS); the selection by its identifiers
    const QStringList selection = getSelectedIds();
    const PDFOCRRuntime* runtime = m_runtime.data();
    m_models = runtime ? runtime->getModelManager()->getModels() : std::vector<PDFOCRModelInfo>();
    if (PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(runtime))
    {
        // A download the user canceled is shown as before it, not as an error (WIRE)
        opener->showCanceledDownloads(&m_models);
    }
    m_model->setRows(PDFOCRModelView::filter(m_models, getFilter()));

    // A pending selection (a request, the model of a finished import) is used by the first rebuild over a read list
    // that follows it, whether a row shows it or not (R13b-9: a model the list or the filter does not show never
    // replaces the user's selection later); before the first list it waits
    const bool isListReady = runtime && runtime->isModelListReady();
    if (!m_pendingSelection.isEmpty() && (isListReady || !runtime))
    {
        const QStringList pending = m_pendingSelection;
        m_pendingSelection.clear();
        if (selectModels(pending) == 0)
        {
            selectModels(selection);
        }
    }
    else
    {
        selectModels(selection);
    }
    updateState();
}

void PDFAppOcrLanguageManagerDialog::queueRebuild()
{
    if (!m_isRebuildQueued && !PDFDeferredDeletion::isRetired(this))
    {
        m_isRebuildQueued = true;
        QMetaObject::invokeMethod(this, &PDFAppOcrLanguageManagerDialog::onRebuildQueued, Qt::QueuedConnection);
    }
}

void PDFAppOcrLanguageManagerDialog::onRebuildQueued()
{
    m_isRebuildQueued = false;
    rebuildRows();
}

void PDFAppOcrLanguageManagerDialog::setError(const QString& text)
{
    if (m_errorText)
    {
        m_errorText->setText(text);
    }
    if (m_errorRow)
    {
        m_errorRow->setVisible(!text.isEmpty());
    }
    if (PDFAppOcrAnnouncer* announcer = text.isEmpty() ? nullptr : PDFAppOcrAnnouncer::get(this))
    {
        // The row appears away from the focus
        announcer->announce(text);
    }
}

void PDFAppOcrLanguageManagerDialog::updateState()
{
    using Helper = PDFAppOcrLanguageManagerHelper;
    using Texts = PDFAppOcrLanguageTexts;

    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const PDFOCRRuntime* runtime = m_runtime.data();
    QString runtimeReason;
    const bool isUsable = isRuntimeUsable(&runtimeReason);
    const QStringList selectedIds = getSelectedIds();
    const PDFOCRModelViewActions actions = PDFOCRModelView::getActions(m_models, selectedIds);
    const bool isTooMany = selectedIds.size() > PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST;
    const bool isWorkRunning = isUsable && runtime->isModelWorkRunning();
    const bool isManagementAllowed = isUsable && runtime->isModelManagementAllowed();

    // The reason of a button of the selection: the runtime first, then the bound of a request, then its own
    Helper::setReason(m_downloadButton, isUsable && !isTooMany && !(actions.downloadIds.isEmpty() && actions.updateIds.isEmpty() && actions.retryIds.isEmpty()),
                      Helper::getSelectionReason(runtimeReason, isTooMany, Texts::getNoDownloadReason()));
    Helper::setReason(m_updateButton, isUsable && !isTooMany && !actions.updateIds.isEmpty(), Helper::getSelectionReason(runtimeReason, isTooMany, Texts::getNoUpdateReason()));
    Helper::setReason(m_cancelButton, isUsable && !actions.cancelIds.isEmpty(), !isUsable ? runtimeReason : Texts::getNoCancelReason());
    Helper::setReason(m_retryButton, isUsable && !isTooMany && !actions.retryIds.isEmpty(), Helper::getSelectionReason(runtimeReason, isTooMany, Texts::getNoRetryReason()));

    // A change of the model files waits for the recognitions and for a work that runs (the sentences of the runtime)
    QString managementReason = runtimeReason;
    if (isUsable && !isManagementAllowed)
    {
        managementReason = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::RecognitionActive);
    }
    else if (isWorkRunning)
    {
        managementReason = PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::Busy);
    }
    const bool canManage = isUsable && isManagementAllowed && !isWorkRunning;
    Helper::setReason(m_importButton, canManage, managementReason);
    Helper::setReason(m_removeButton, canManage && !isTooMany && !actions.removeIds.isEmpty(),
                      !canManage ? managementReason : (isTooMany ? Texts::getTooManyReason() : Texts::getNoRemoveReason()));
    Helper::setReason(m_hideButton, isUsable && !isWorkRunning && !isTooMany && !selectedIds.isEmpty(),
                      !isUsable ? runtimeReason : (isWorkRunning ? PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal::Busy) : (isTooMany ? Texts::getTooManyReason() : Texts::getNoSelectionReason())));
    Helper::setReason(m_openFolderButton, isUsable, runtimeReason);

    // The detail line, the progress line (the values of the runtime, read per change)
    if (m_detail)
    {
        m_detail->setText(Texts::getDetailText(getModelsOf(selectedIds)));
    }
    const PDFOCRRuntime::DownloadProgress progress = isUsable ? runtime->getDownloadProgress() : PDFOCRRuntime::DownloadProgress();
    const QString progressText = isWorkRunning && progress.models == 0 ? tr("Changing the language models…") : Texts::getProgressText(progress);
    if (m_progressRow)
    {
        m_progressRow->setVisible(!progressText.isEmpty());
    }
    if (m_progressLabel)
    {
        m_progressLabel->setText(progressText);
    }
    if (m_progressBar)
    {
        // A busy bar without a known total
        const bool isKnown = progress.totalBytes > 0;
        m_progressBar->setRange(0, isKnown ? 100 : 0);
        m_progressBar->setValue(isKnown ? int(std::clamp<qint64>(qint64(100) * progress.receivedBytes / progress.totalBytes, 0, 100)) : 0);
        m_progressBar->setAccessibleDescription(progressText);
    }

    // Stage O7, for a screen reader: the start, the progress and the end of the downloads (a failed one is told by
    // onDownloadFinished)
    if (PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(this); announcer && announcer->isWorkWanted())
    {
        PDFAppOcrAnnouncer::Work work;
        work.isRunning = progress.models > 0;
        work.done = progress.receivedBytes;
        work.total = progress.totalBytes;
        work.name = tr("Download");
        work.startText = progress.models == 1 ? tr("The download of %Ln model has started.", nullptr, progress.models) : tr("The download of %Ln models has started.", nullptr, progress.models);
        work.endText = tr("The download has ended.");
        announcer->updateWork(work);
    }
}

void PDFAppOcrLanguageManagerDialog::onFilterChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        rebuildRows();
    }
}

void PDFAppOcrLanguageManagerDialog::onModelsChosen(int value)
{
    Q_UNUSED(value);
    onFilterChanged();
}

void PDFAppOcrLanguageManagerDialog::onStateChosen(int value)
{
    Q_UNUSED(value);
    onFilterChanged();
}

void PDFAppOcrLanguageManagerDialog::onSelectionChanged()
{
    updateState();
}

void PDFAppOcrLanguageManagerDialog::onModelsRefreshed()
{
    // The rows again from the event loop (a selection the relay has queued is read on the rows it was made on)
    queueRebuild();
}

void PDFAppOcrLanguageManagerDialog::onModelStatesChanged()
{
    if (PDFDeferredDeletion::isRetired(this) || !m_model)
    {
        return;
    }

    // Coalesced by the runtime: the states of the same models, only the changed rows are repainted
    const PDFOCRRuntime* runtime = m_runtime.data();
    if (runtime)
    {
        m_models = runtime->getModelManager()->getModels();
        if (PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(runtime))
        {
            opener->showCanceledDownloads(&m_models);
        }
        m_model->updateRows(m_models);
    }
    updateState();
}

void PDFAppOcrLanguageManagerDialog::onRecognitionCountChanged()
{
    updateState();
}

void PDFAppOcrLanguageManagerDialog::onDownloadFinished(const QString& modelId, bool isSuccess, const QString& message)
{
    // The state of the row says it ("Error – <reason>"); the list follows by the refresh of the runtime
    if (!isSuccess && !PDFDeferredDeletion::isRetired(this))
    {
        // Stage O7: a screen reader is told of a failure (never of a download the user canceled), before the end
        const PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(m_runtime.data());
        PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(this);
        if (announcer && !(opener && opener->isCanceledDownload(modelId)))
        {
            QString name = modelId;
            for (const PDFOCRModelInfo& model : m_models)
            {
                if (model.id == modelId)
                {
                    name = model.name;
                    break;
                }
            }
            announcer->announce(tr("The model %1 was not downloaded: %2").arg(name, PDFAppOcrLanguageManagerHelper::cut(message)));
        }
    }
    updateState();
}

void PDFAppOcrLanguageManagerDialog::onImportFinished(const PDFOCRError& error, const QString& modelId)
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Frame 123: the imported model is selected in the list of now - the end of an import comes after the
    // modelsRefreshed that carries it (R13a-11), so the rows are made again now (a filter that hides the model shows no
    // row: the selection of the user stays, R13b-9)
    if (error)
    {
        setError(PDFAppOcrLanguageManagerHelper::cut(error.message));
        updateState();
        return;
    }
    setError(QString());
    m_pendingSelection = QStringList({ modelId });
    rebuildRows();
}

void PDFAppOcrLanguageManagerDialog::onRemovalFinished(const PDFOCRError& error, int removedModels)
{
    Q_UNUSED(removedModels);
    if (!PDFDeferredDeletion::isRetired(this))
    {
        setError(error ? PDFAppOcrLanguageManagerHelper::cut(error.message) : QString());
        updateState();
    }
}

void PDFAppOcrLanguageManagerDialog::askDownload(const QStringList& modelIds)
{
    if (!isRuntimeUsable(nullptr) || m_question || m_importDialog || modelIds.isEmpty())
    {
        return;
    }

    // Frame 120 over the window (parented to it, owned by the dialog: its end closes the question unanswered)
    const PDFOCRRuntime* runtime = m_runtime.data();
    const PDFOCRModelManager* manager = runtime->getModelManager();
    PDFAppDocumentChoiceDialog* question = PDFAppOcrLanguageQuestions::createDownloadQuestion(getModelsOf(modelIds), manager->getCatalog(), manager->getUserDirectory(),
                                                                                             parentWidget() ? parentWidget() : this);
    PDFDeferredDeletion::setOwner(question, this);
    question->setWindowModality(Qt::WindowModal);   // as the manager (R13b-10): it blocks its window and the manager
    m_question = question;
    m_pendingDownloadIds = modelIds;
    PDFAppDocumentChoiceDialog::ask(question, this, &PDFAppOcrLanguageManagerDialog::onDownloadAnswered);
}

void PDFAppOcrLanguageManagerDialog::requestDownload()
{
    if (m_downloadButton && m_downloadButton->isEnabled())
    {
        // Frame 120: Download takes the models to download, to update and to download again of the selection
        const PDFOCRModelViewActions actions = PDFOCRModelView::getActions(m_models, getSelectedIds());
        askDownload(actions.downloadIds + actions.updateIds + actions.retryIds);
    }
}

void PDFAppOcrLanguageManagerDialog::requestUpdate()
{
    if (m_updateButton && m_updateButton->isEnabled())
    {
        askDownload(PDFOCRModelView::getActions(m_models, getSelectedIds()).updateIds);
    }
}

void PDFAppOcrLanguageManagerDialog::requestRetry()
{
    if (m_retryButton && m_retryButton->isEnabled())
    {
        askDownload(PDFOCRModelView::getActions(m_models, getSelectedIds()).retryIds);
    }
}

void PDFAppOcrLanguageManagerDialog::onDownloadAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    const QStringList pending = m_pendingDownloadIds;
    m_pendingDownloadIds.clear();
    if (choice != PDFAppDocumentChoice::Save || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // The models that can still be downloaded now (a state may have changed while the question was open)
    QStringList ids;
    for (const PDFOCRModelInfo& model : getModelsOf(pending))
    {
        if (PDFOCRModelView::canDownload(model) || PDFOCRModelView::canUpdate(model) || PDFOCRModelView::canRetry(model))
        {
            ids << model.id;
        }
    }

    // Not refused by a recognition: a download only adds files. The states come coalesced. A model asked again is no
    // canceled download any more.
    setError(QString());
    if (PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(m_runtime.data()))
    {
        opener->forgetCanceledDownloads(ids);
    }
    m_runtime->downloadModels(ids);
    updateState();
}

void PDFAppOcrLanguageManagerDialog::requestCancelDownload()
{
    if (m_cancelButton && m_cancelButton->isEnabled() && isRuntimeUsable(nullptr))
    {
        const QStringList ids = PDFOCRModelView::getActions(m_models, getSelectedIds()).cancelIds;
        if (PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(m_runtime.data()))
        {
            // Noted before the cancel: its end is a cancel of the user, not an error
            opener->noteCanceledDownloads(ids);
        }
        const PDFOCRRuntimeRefusal refusal = m_runtime->cancelDownloads(ids);
        setError(PDFOCRRuntime::getRefusalText(refusal));
        updateState();
    }
}

void PDFAppOcrLanguageManagerDialog::requestImport()
{
    if (!m_importButton || !m_importButton->isEnabled() || m_question || m_importDialog || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // Frame 122 over the window, owned by the dialog; the profile of the request is proposed
    const QStringList selection = getSelectedIds();
    const std::vector<PDFOCRModelInfo> models = getModelsOf(selection);
    const PDFOCRModelProfile profile = models.empty() ? PDFOCRModelProfile::Fast : models.front().profile;
    PDFAppOcrLanguageImportDialog* dialog = new PDFAppOcrLanguageImportDialog(profile, parentWidget() ? parentWidget() : this);
    PDFDeferredDeletion::setOwner(dialog, this);
    dialog->setWindowModality(Qt::WindowModal);     // as the manager (R13b-10)
    m_importDialog = dialog;
    PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrLanguageManagerDialog::onImportAnswered);
}

void PDFAppOcrLanguageManagerDialog::onImportAnswered(int code)
{
    PDFAppOcrLanguageImportDialog* dialog = m_importDialog.data();
    m_importDialog = nullptr;
    const QString fileName = dialog ? dialog->getFileName() : QString();
    const PDFOCRModelProfile profile = dialog ? dialog->getProfile() : PDFOCRModelProfile::Fast;
    if (dialog)
    {
        // The answer runs inside of the finished of the dialog: it is retired from the event loop
        PDFDeferredDeletion::retireLater(dialog);
    }
    if (code != QDialog::Accepted || fileName.isEmpty() || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // The runtime is the gate again (a recognition started meanwhile, a work that runs): its sentence
    const PDFOCRRuntimeRefusal refusal = m_runtime->importModel(fileName, m_engineId, profile);
    setError(PDFOCRRuntime::getRefusalText(refusal));
    updateState();
}

void PDFAppOcrLanguageManagerDialog::requestRemove()
{
    if (!m_removeButton || !m_removeButton->isEnabled() || m_question || m_importDialog || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // Frame 124 over the window, owned by the dialog
    const QStringList ids = PDFOCRModelView::getActions(m_models, getSelectedIds()).removeIds;
    PDFAppDocumentChoiceDialog* question = PDFAppOcrLanguageQuestions::createRemoveQuestion(getModelsOf(ids), parentWidget() ? parentWidget() : this);
    PDFDeferredDeletion::setOwner(question, this);
    question->setWindowModality(Qt::WindowModal);   // as the manager (R13b-10)
    m_question = question;
    m_pendingRemoveIds = ids;
    PDFAppDocumentChoiceDialog::ask(question, this, &PDFAppOcrLanguageManagerDialog::onRemoveAnswered);
}

void PDFAppOcrLanguageManagerDialog::onRemoveAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    const QStringList ids = m_pendingRemoveIds;
    m_pendingRemoveIds.clear();
    if (choice != PDFAppDocumentChoice::Discard || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // The runtime refuses it while a recognition runs or another work runs (its sentence); the end comes by
    // modelRemovalFinished
    const PDFOCRRuntimeRefusal refusal = m_runtime->removeUserModels(ids);
    setError(PDFOCRRuntime::getRefusalText(refusal));
    updateState();
}

void PDFAppOcrLanguageManagerDialog::requestHideShow()
{
    if (!m_hideButton || !m_hideButton->isEnabled() || !isRuntimeUsable(nullptr))
    {
        return;
    }

    // Every selected model hidden: Show; otherwise Hide (a hidden model stays in this table)
    const std::vector<PDFOCRModelInfo> models = getModelsOf(getSelectedIds());
    QStringList ids;
    for (const PDFOCRModelInfo& model : models)
    {
        ids << model.id;
    }
    const PDFOCRRuntimeRefusal refusal = m_runtime->setModelsHidden(ids, !PDFAppOcrLanguageManagerHelper::isEveryHidden(models));
    setError(PDFOCRRuntime::getRefusalText(refusal));
    updateState();
}

bool PDFAppOcrLanguageManagerDialog::requestOpenFolder()
{
    if (!m_openFolderButton || !m_openFolderButton->isEnabled() || !isRuntimeUsable(nullptr))
    {
        return false;
    }

    // The user folder of the models; a folder of another computer is never touched
    const QString folder = m_runtime->getModelManager()->getUserDirectory();
    if (folder.isEmpty() || PDFAppToolPathRules::isDeviceOrNetworkPath(folder))
    {
        setError(tr("The folder of the models is not a folder of this computer, so it is not opened."));
        return false;
    }
    if (!QDir().mkpath(folder))
    {
        setError(tr("The folder of the models cannot be created."));
        return false;
    }
    setError(QString());

    const QUrl url = QUrl::fromLocalFile(folder);
    if (const FolderOpener& opener = getFolderOpener())
    {
        return opener(url);
    }

    // The navigator of the window checks the address (an existing local folder) and gives it to the system; the last
    // call (foreign code)
    PDFAppMainWindow* mainWindow = qobject_cast<PDFAppMainWindow*>(parentWidget() ? parentWidget()->window() : nullptr);
    PDFAppNavigator* navigator = mainWindow ? mainWindow->getNavigator() : nullptr;
    return navigator && navigator->openExternalUrl(url);
}

void PDFAppOcrLanguageManagerDialog::requestClose()
{
    if (PDFDeferredDeletion::isRetired(this) || m_isCloseRequested)
    {
        return;
    }

    if (m_question || m_importDialog)
    {
        // A question is open over the dialog: it is answered first
        return;
    }

    const PDFOCRRuntime* runtime = m_runtime.data();
    if (runtime && !runtime->isShutDown() && runtime->isDownloading())
    {
        // Frame 121
        PDFAppDocumentChoiceDialog* question = PDFAppOcrLanguageQuestions::createCloseQuestion(parentWidget() ? parentWidget() : this);
        PDFDeferredDeletion::setOwner(question, this);
        question->setWindowModality(Qt::WindowModal);   // as the manager (R13b-10)
        m_question = question;
        PDFAppDocumentChoiceDialog::ask(question, this, &PDFAppOcrLanguageManagerDialog::onCloseAnswered);
        return;
    }

    // The last call: the opener retires the dialog in the answer of finished
    m_isCloseRequested = true;
    done(QDialog::Rejected);
}

void PDFAppOcrLanguageManagerDialog::onCloseAnswered(PDFAppDocumentChoice choice)
{
    m_question = nullptr;
    if (PDFDeferredDeletion::isRetired(this) || m_isCloseRequested)
    {
        return;
    }

    switch (choice)
    {
        case PDFAppDocumentChoice::Stop:
        {
            // "Cancel Downloads and Close": the downloads end (their files removed, installed models stay), then the
            // dialog - the last call
            if (PDFOCRRuntime* runtime = m_runtime.data())
            {
                // The models downloading now are canceled by the user (the opener keeps it for a dialog opened later); a
                // model being verified is not - the cancel does not reach it (R13b-5)
                if (PDFAppOcrLanguageManagerOpener* opener = PDFAppOcrLanguageManagerOpener::get(runtime))
                {
                    QStringList ids;
                    for (const PDFOCRModelInfo& model : runtime->getModelManager()->getModels())
                    {
                        if (model.state == PDFOCRModelState::Downloading)
                        {
                            ids << model.id;
                        }
                    }
                    opener->noteCanceledDownloads(ids);
                }
                runtime->cancelDownloads(QStringList());
            }
            m_isCloseRequested = true;
            done(QDialog::Rejected);
            break;
        }

        default:
            // "Continue Downloading" and Esc: the dialog stays, the downloads go on
            break;
    }
}

void PDFAppOcrLanguageManagerDialog::reject()
{
    // Escape and the close of the window as Close (the question of frame 121 while a download runs)
    requestClose();
}

void PDFAppOcrLanguageManagerDialog::retire()
{
    // Nothing of the runtime reaches the dialog any more (its connections are cut by the retire of the receiver);
    // the downloads, an import and a removal belong to the runtime and go on
    m_isCloseRequested = true;
    m_isRebuildQueued = false;
}

void PDFAppOcrLanguageManagerDialog::onDownloadClicked()
{
    requestDownload();
}

void PDFAppOcrLanguageManagerDialog::onUpdateClicked()
{
    requestUpdate();
}

void PDFAppOcrLanguageManagerDialog::onRetryClicked()
{
    requestRetry();
}

void PDFAppOcrLanguageManagerDialog::onCancelClicked()
{
    requestCancelDownload();
}

void PDFAppOcrLanguageManagerDialog::onImportClicked()
{
    requestImport();
}

void PDFAppOcrLanguageManagerDialog::onRemoveClicked()
{
    requestRemove();
}

void PDFAppOcrLanguageManagerDialog::onHideClicked()
{
    requestHideShow();
}

void PDFAppOcrLanguageManagerDialog::onOpenFolderClicked()
{
    requestOpenFolder();
}

void PDFAppOcrLanguageManagerDialog::onCloseClicked()
{
    requestClose();
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageManagerOpener
// -------------------------------------------------------------------------

PDFAppOcrLanguageManagerOpener::PDFAppOcrLanguageManagerOpener(PDFOCRRuntime* runtime) :
    BaseClass(runtime),
    m_runtime(runtime)
{
    setObjectName(QStringLiteral("ocrLanguageManagerOpener"));
}

PDFAppOcrLanguageManagerOpener::~PDFAppOcrLanguageManagerOpener()
{
    // The runtime is deleted at the end of the application (PDFAppContext::close) and the opener with it, never retired:
    // its open dialogs are retired here (inert at once, deleted later), so nothing of them outlives the runtime. The
    // runtime is being destroyed (its child) or has forgotten the opener in its shutdown: it is not called.
    const std::vector<QPointer<PDFAppOcrLanguageManagerDialog>> dialogs = std::move(m_dialogs);
    for (const QPointer<PDFAppOcrLanguageManagerDialog>& dialog : dialogs)
    {
        if (dialog)
        {
            PDFDeferredDeletion::retire(dialog.data());
        }
    }
}

bool PDFAppOcrLanguageManagerOpener::install(PDFOCRRuntime* runtime)
{
    if (!runtime || runtime->isShutDown())
    {
        return false;
    }
    if (!runtime->hasLanguageManager())
    {
        runtime->setLanguageManagerOpener(new PDFAppOcrLanguageManagerOpener(runtime));
    }
    return true;
}

void PDFAppOcrLanguageManagerOpener::registerPart()
{
    // Stage O5: "Manage OCR languages…" of the languages panel and of the callouts of the missing models
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::LanguageManager, true);
    PDFAppOcrContributions::addToolbar(std::make_shared<PDFAppOcrLanguageManagerContribution>());
}

PDFAppOcrLanguageManagerOpener* PDFAppOcrLanguageManagerOpener::get(const PDFOCRRuntime* runtime)
{
    // The opener is a direct child of its runtime (install)
    return runtime ? runtime->findChild<PDFAppOcrLanguageManagerOpener*>(QString(), Qt::FindDirectChildrenOnly) : nullptr;
}

void PDFAppOcrLanguageManagerOpener::noteCanceledDownloads(const QStringList& modelIds)
{
    for (const QString& modelId : modelIds)
    {
        if (m_canceledDownloads.size() >= PDFOCRModelView::MAXIMUM_MODELS)
        {
            // The bound of the models: a list longer than any catalog says nothing true any more
            m_canceledDownloads.clear();
        }
        m_canceledDownloads.insert(modelId);
    }
}

void PDFAppOcrLanguageManagerOpener::forgetCanceledDownloads(const QStringList& modelIds)
{
    for (const QString& modelId : modelIds)
    {
        m_canceledDownloads.remove(modelId);
    }
}

void PDFAppOcrLanguageManagerOpener::showCanceledDownloads(std::vector<PDFOCRModelInfo>* models)
{
    if (!models || m_canceledDownloads.isEmpty())
    {
        return;
    }

    for (PDFOCRModelInfo& model : *models)
    {
        if (!m_canceledDownloads.contains(model.id))
        {
            continue;
        }

        switch (model.state)
        {
            case PDFOCRModelState::Error:
                if (model.errorMessage == PDFOCRModelManager::getDownloadCanceledText())
                {
                    // The error of the manager is the cancel of the user: the state before the download
                    model.state = model.installedVersion.isEmpty() ? PDFOCRModelState::Available : PDFOCRModelState::UpdateAvailable;
                    model.errorMessage.clear();
                    model.downloadProgress = 0;
                }
                else
                {
                    // R13b-5: another end (a verification that the cancel did not reach failed by its size or hash):
                    // the error is shown as it is, the model is no canceled download any more
                    m_canceledDownloads.remove(model.id);
                }
                break;

            case PDFOCRModelState::Downloading:
            case PDFOCRModelState::Verifying:
                // The cancel is on its way (the manager ends the download from the event loop); a verification it does not
                // reach ends by its own result (the case above)
                break;

            default:
                // The model has another state by another way (a refresh, an install): nothing to show any more
                m_canceledDownloads.remove(model.id);
                break;
        }
    }
}

PDFAppOcrLanguageManagerDialog* PDFAppOcrLanguageManagerOpener::getDialog(const QWidget* window) const
{
    for (const QPointer<PDFAppOcrLanguageManagerDialog>& dialog : m_dialogs)
    {
        if (dialog && !PDFDeferredDeletion::isRetired(dialog.data()) && dialog->parentWidget() == window)
        {
            return dialog.data();
        }
    }
    return nullptr;
}

bool PDFAppOcrLanguageManagerOpener::openLanguageManager(const PDFOCRLanguageManagerRequest& request)
{
    PDFOCRRuntime* runtime = m_runtime.data();
    if (!runtime || runtime->isShutDown())
    {
        return false;
    }

    // A closed requester asks for nothing any more
    QObject* requester = request.requester.data();
    if (PDFDeferredDeletion::isRetired(requester))
    {
        return false;
    }

    QWidget* window = PDFAppOcrLanguageManagerHelper::findWindow(requester);
    if (!window)
    {
        return false;
    }

    // The dialogs that went (bounded by the windows)
    std::vector<QPointer<PDFAppOcrLanguageManagerDialog>> dialogs;
    for (const QPointer<PDFAppOcrLanguageManagerDialog>& dialog : m_dialogs)
    {
        if (dialog && !PDFDeferredDeletion::isRetired(dialog.data()))
        {
            dialogs.push_back(dialog);
        }
    }
    m_dialogs = std::move(dialogs);

    // A second request raises the open one, which follows the new requester from now on
    if (PDFAppOcrLanguageManagerDialog* dialog = getDialog(window))
    {
        dialog->setRequester(requester);
        dialog->applyRequest(request);
        dialog->raise();
        dialog->activateWindow();
        return true;
    }

    PDFAppOcrLanguageManagerDialog* dialog = new PDFAppOcrLanguageManagerDialog(runtime, request, window);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_dialogs.push_back(dialog);

    // A child of the window, but it goes with who asked for it (a row of a page, a panel of a tool: with the page, the
    // tool, the tab)
    dialog->setRequester(requester);

    // Modal to its window only (R13b-10, navrh.md 398 "scrim over the whole window"): a download of minutes blocks no
    // other window, and another window opens a dialog of its own. Shown without a nested event loop; the answer retires
    // it. The show runs foreign code (the events of the show).
    dialog->setWindowModality(Qt::WindowModal);
    QPointer<PDFAppOcrLanguageManagerDialog> guard(dialog);
    PDFAppDialogAnswer::show(dialog, this, &PDFAppOcrLanguageManagerOpener::onDialogAnswered);
    return guard && !PDFDeferredDeletion::isRetired(guard.data());
}

void PDFAppOcrLanguageManagerOpener::onDialogAnswered(int code)
{
    Q_UNUSED(code);

    // The answer of one of the dialogs (its sender): the dialog is retired, from the event loop (the answer runs
    // inside of its finished)
    const PDFAppDialogAnswer* answer = qobject_cast<const PDFAppDialogAnswer*>(sender());
    QDialog* dialog = answer ? answer->getDialog() : nullptr;
    if (dialog)
    {
        PDFDeferredDeletion::retireLater(dialog);
    }
}

// -------------------------------------------------------------------------
// PDFAppOcrLanguageManagerContribution
// -------------------------------------------------------------------------

void PDFAppOcrLanguageManagerContribution::attach(QToolButton* button, PDFDocumentToolGUI* gui, PDFAppOcrWorkspace* workspace) const
{
    Q_UNUSED(button);
    Q_UNUSED(gui);

    // The opener belongs to the runtime (a child of it), not to the toolbar: it outlives the tool (the dialog does not)
    if (workspace)
    {
        PDFAppOcrLanguageManagerOpener::install(workspace->getRuntime());
    }
}

}   // namespace pdf

#include "moc_pdfappocrlanguagemanager.cpp"
