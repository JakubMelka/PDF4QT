// readerview.h | Pdf4QtApp/readerview.h | rev 1.7.2
#ifndef PDF4QT_READERVIEW_H
#define PDF4QT_READERVIEW_H

#include "pdfdocument.h"

#include <QWidget>

namespace pdf
{
class ReaderFeatures;
class PDFAction;
class PDFCMSManager;
class PDFToolManager;
class PDFWidget;
class PDFWidgetAnnotationManager;
class PDFWidgetFormManager;

/// One read-only document and its canvas. A second document gets a new tab.
class ReaderView final : public QWidget
{
    Q_OBJECT

public:
    explicit ReaderView(QWidget* parent = nullptr);
    ~ReaderView() override;

    /// Returns false with an empty error when the user cancels the password prompt.
    bool load(const QString& fileName, QString* error);

    PDFWidget* widget() const { return m_widget; }
    ReaderFeatures* features() const { return m_features; }
    bool isSelectingText() const;
    PDFDocumentPointer document() const { return m_document; }
    QString fileName() const { return m_fileName; }
    int currentPage() const;
    int pageCount() const;

    void setSelectText(bool enabled);
    void copySelection();
    void followLink(const PDFAction* action);

signals:
    void viewChanged();
    void message(const QString& text);

private:
    PDFDocumentPointer m_document;
    QString m_fileName;
    PDFCMSManager* m_cms;
    PDFWidget* m_widget;
    PDFWidgetAnnotationManager* m_annotations;
    PDFWidgetFormManager* m_forms;
    PDFToolManager* m_tools;
    ReaderFeatures* m_features;
};

} // namespace pdf

#endif // PDF4QT_READERVIEW_H
