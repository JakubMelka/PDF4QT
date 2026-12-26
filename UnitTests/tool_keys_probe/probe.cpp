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

// Snippets of the self test of UnitTests/tool_keys.py (never compiled): each line with a key says by its mark, how the
// gate has to report it. The tables of the snippets are PROBE_REVIEWED and PROBE_OPEN of the script.

namespace pdf
{

PDFAppToolKeyGroup PDFProbeList::getKeyGroup()
{
    PDFAppToolKeyGroup group(tr("In the list"), QString(), PDFAppToolKeyGroup::Place::Part);
    group.add(KeyRemove, tr("Remove the row"), { QKeySequence(Qt::Key_Delete) });               // EXPECT LISTED
    return group;
}

// A key in a comment is none: Qt::Key_F5
/* nor here: Qt::Key_F6 */

PDFProbeList::PDFProbeList(QWidget* parent) :
    BaseClass(parent),
    m_key(0)
{
    setToolTip(QStringLiteral("Qt::Key_F7"));
    connect(m_button, &QToolButton::clicked, this, [this]() { m_key = Qt::Key_F8; });           // EXPECT MISSING
}

void PDFProbeList::keyPressEvent(QKeyEvent* event)
{
    if (const PDFAppToolKey* key = getKeyGroup().findKey(event))
    {
        Q_EMIT removeRequested();
        return;
    }
    switch (event->key())
    {
        case Qt::Key_Up:            // EXPECT REVIEWED
        case Qt::Key_Down:          // EXPECT REVIEWED
        {
            moveCurrent(event->key() == Qt::Key_Up ? -1 : 1);           // EXPECT REVIEWED
            break;
        }

        case Qt::Key_Home:          // EXPECT MISSING
        {
            if (event->matches(QKeySequence::Copy))         // EXPECT MISSING
            {
                copy();
            }
            break;
        }

        default:
            break;
    }
}

/// The text of a key names no key: QKeySequence::NativeText
QString PDFProbeList::getText() const
{
    return m_sequence.toString(QKeySequence::NativeText);
}

class PDFProbeInline : public PDFAppEditContentTool
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFProbeInline)

public:
    explicit PDFProbeInline(PDFAppEditContentContext* context) :
        PDFAppEditContentTool(context)
    {
    }

    virtual bool keyPress(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Return)         // EXPECT REVIEWED
        {
            finish();
            return true;
        }
        return event->key() == Qt::Key_Tab;         // EXPECT MISSING
    }

    virtual std::vector<PDFAppToolKey> getPageKeys() const override
    {
        PDFAppToolKeyGroup group;
        group.add(tr("Finish"), QKeySequence(Qt::Key_Return));          // EXPECT LISTED
        return group.keys;
    }
};

void PDFProbeEntries::registerParts(PDFAppEditContentRegistry* registry)
{
    using D = PDFAppEditContentActionDescriptor;
    registry->addAction(std::make_unique<PDFProbeEntry>(D{ .id = "probe", .title = QT_TR_NOOP("Probe"),
                                                           .keys = { D::key(Qt::CTRL | Qt::Key_B) } }));          // EXPECT LISTED
    registry->addTool(std::make_unique<PDFProbeToolEntry>(T{ .id = "tool", .key = QKeySequence(Qt::Key_B) }));     // EXPECT LISTED
    m_action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_J));          // EXPECT MISSING
}

}   // namespace pdf
