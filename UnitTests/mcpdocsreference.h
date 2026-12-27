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

#ifndef MCPDOCSREFERENCE_H
#define MCPDOCSREFERENCE_H

#include "pdfappmcptoolset.h"

#include "pdfmcpschema.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <cmath>
#include <vector>

namespace pdftest
{

/// A tool call written in a document of the server: a fenced block ```json of
/// the parameters of tools/call, {"name": <tool>, "arguments": {...}}
class McpDocumentedCall
{
public:
    QString toolName;
    QJsonObject arguments;
    int line = 0;               ///< Line of the block (from 1)
    QString error;              ///< Not empty, when the block is not a valid call
};

/// The generated reference tables of the documents of the MCP server (resources/mcp/docs/tools/<tool>.md): the tests
/// compare them with the files (PDF4QT_MCP_DOCS_DUMP=<folder> writes them), and the calls and URIs of a document
class McpDocsReference
{
public:
    McpDocsReference() = delete;

    /// Name of a permission for the documents ("Read documents")
    static QString getPermissionText(int permissionKind)
    {
        switch (pdf::PDFAppMcpPermissionKind(permissionKind))
        {
            case pdf::PDFAppMcpPermissionKind::None:
                return QStringLiteral("none (always available)");
            case pdf::PDFAppMcpPermissionKind::Read:
                return QStringLiteral("Read documents");
            case pdf::PDFAppMcpPermissionKind::Edit:
                return QStringLiteral("Edit documents");
            case pdf::PDFAppMcpPermissionKind::Files:
                return QStringLiteral("Open and save files");
        }
        return QString();
    }

    /// Text of the type of a schema ("integer 1–500, default 100")
    static QString getTypeText(const pdf::PDFMcpSchema& schema, bool isPlural = false)
    {
        QString text = getNoun(schema, isPlural);
        if (schema.getType() != pdf::PDFMcpSchema::Type::Array && schema.getType() != pdf::PDFMcpSchema::Type::Object)
        {
            const QStringList constraints = getConstraints(schema);
            if (!constraints.isEmpty())
            {
                text += QStringLiteral(", ") + constraints.join(QStringLiteral(", "));
            }
        }
        return text;
    }

    /// Table of the properties of an input object (Parameter | Type | Required | Description)
    static QString createParameterTable(const pdf::PDFMcpSchema& schema)
    {
        QStringList rows;
        addRows(schema, QString(), true, rows);
        if (rows.isEmpty())
        {
            return QStringLiteral("No parameters.\n");
        }
        rows.prepend(QStringLiteral("| --- | --- | --- | --- |"));
        rows.prepend(QStringLiteral("| Parameter | Type | Required | Description |"));
        return rows.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }

    /// Table of the properties of an output object (Field | Type | Description)
    static QString createResultTable(const pdf::PDFMcpSchema& schema)
    {
        QStringList rows;
        addRows(schema, QString(), false, rows);
        if (rows.isEmpty())
        {
            return QStringLiteral("No fields.\n");
        }
        rows.prepend(QStringLiteral("| --- | --- | --- |"));
        rows.prepend(QStringLiteral("| Field | Type | Description |"));
        return rows.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }

    /// Generated summary of a tool: its actions with their permissions and the
    /// table of the common parameters
    static QString createToolSummary(const pdf::PDFAppMcpToolSpec& tool)
    {
        QString text;
        text += QStringLiteral("| Action | Permission | Description |\n| --- | --- | --- |\n");
        for (const pdf::PDFAppMcpActionSpec& action : tool.actions)
        {
            text += QStringLiteral("| `%1` | %2 | %3 |\n").arg(action.name, action.permissionText.isEmpty() ? getPermissionText(int(action.permission)) : action.permissionText, escapeCell(action.description));
        }

        QStringList hints;
        hints << (tool.annotations.readOnlyHint ? QStringLiteral("read only") : QStringLiteral("changes PDF4QT or documents"));
        if (tool.annotations.destructiveHint)
        {
            hints << QStringLiteral("destructive");
        }
        if (tool.annotations.idempotentHint)
        {
            hints << QStringLiteral("idempotent");
        }
        text += QStringLiteral("\nHints of the tool: %1.\n").arg(hints.join(QStringLiteral(", ")));

        text += QStringLiteral("\n## Common parameters\n\n");
        pdf::PDFMcpSchema common = pdf::PDFMcpSchemaBuilder::object();
        for (const auto& property : tool.commonProperties)
        {
            common.addProperty(property.first, property.second);
        }
        text += createParameterTable(common);
        return text;
    }

    /// Generated reference of an action: heading, description, permission, the
    /// tables of the parameters and of the result
    static QString createActionReference(const pdf::PDFAppMcpToolSpec& tool, const pdf::PDFAppMcpActionSpec& action)
    {
        QString description = action.description;
        if (!description.endsWith(QLatin1Char('.')))
        {
            description += QLatin1Char('.');
        }

        // An action without a document (Blank PDF) still takes the result and its path; an action, whose
        // data are its result (Manage Certificates), takes neither (they are refused)
        QStringList common;
        for (const auto& property : tool.commonProperties)
        {
            const bool isDocumentProperty = property.first == QLatin1String("documentId") || property.first == QLatin1String("documentIds");
            const bool isResultProperty = property.first == QLatin1String("result") || property.first == QLatin1String("path");
            if ((action.usesDocument || !isDocumentProperty) && (action.usesResult || !isResultProperty))
            {
                common << QStringLiteral("`%1`").arg(property.first);
            }
        }

        QString text;
        text += QStringLiteral("## `%1.%2`\n\n").arg(tool.name, action.name);
        text += description + QStringLiteral("\n\n");
        text += QStringLiteral("- Permission: %1\n").arg(action.permissionText.isEmpty() ? getPermissionText(int(action.permission)) : action.permissionText);
        text += QStringLiteral("- Common parameters: %1\n").arg(common.isEmpty() ? QStringLiteral("none") : common.join(QStringLiteral(", ")));
        text += QStringLiteral("- Arguments: `{\"action\": \"%1\", \"%1\": {...}}`\n\n").arg(action.name);
        text += QStringLiteral("### Parameters of `%1`\n\n").arg(action.name);
        text += createParameterTable(action.input);
        text += QStringLiteral("\n### Result of `%1`\n\n").arg(action.name);
        text += QStringLiteral("`structuredContent` is `{\"action\": \"%1\", \"%1\": {...}}` with these fields:\n\n").arg(action.name);
        text += createResultTable(action.output);
        return text;
    }

    /// The tool calls of the fenced ```json blocks of a document, which have
    /// "name" and "arguments" (other JSON blocks are not calls)
    static std::vector<McpDocumentedCall> extractCalls(const QString& markdown)
    {
        std::vector<McpDocumentedCall> calls;
        const QStringList lines = markdown.split(QLatin1Char('\n'));
        for (qsizetype i = 0; i < lines.size(); ++i)
        {
            if (lines[i].trimmed() != QLatin1String("```json"))
            {
                continue;
            }

            const int startLine = int(i + 1);
            QStringList block;
            ++i;
            while (i < lines.size() && lines[i].trimmed() != QLatin1String("```"))
            {
                block << lines[i];
                ++i;
            }

            QJsonParseError error;
            const QJsonDocument document = QJsonDocument::fromJson(block.join(QLatin1Char('\n')).toUtf8(), &error);
            if (error.error != QJsonParseError::NoError || !document.isObject())
            {
                McpDocumentedCall call;
                call.line = startLine;
                call.error = error.error != QJsonParseError::NoError ? error.errorString() : QStringLiteral("not an object");
                calls.push_back(std::move(call));
                continue;
            }

            const QJsonObject object = document.object();
            if (!object.contains(QStringLiteral("name")) || !object.contains(QStringLiteral("arguments")))
            {
                // Another JSON block (a configuration, a result)
                continue;
            }

            McpDocumentedCall call;
            call.line = startLine;
            call.toolName = object.value(QStringLiteral("name")).toString();
            call.arguments = object.value(QStringLiteral("arguments")).toObject();
            if (object.size() != 2 || !object.value(QStringLiteral("name")).isString() || !object.value(QStringLiteral("arguments")).isObject())
            {
                call.error = QStringLiteral("a call has exactly a string \"name\" and an object \"arguments\"");
            }
            calls.push_back(std::move(call));
        }
        return calls;
    }

    /// The pdf4qt:// URIs of a document
    static QStringList extractUris(const QString& markdown)
    {
        static const QRegularExpression expression(QStringLiteral("pdf4qt://[A-Za-z0-9_.~/{}%-]+"));
        QStringList uris;
        QRegularExpressionMatchIterator iterator = expression.globalMatch(markdown);
        while (iterator.hasNext())
        {
            QString uri = iterator.next().captured(0);
            while (uri.endsWith(QLatin1Char('.')) || uri.endsWith(QLatin1Char(',')))
            {
                uri.chop(1);
            }
            uris << uri;
        }
        return uris;
    }

private:
    static QString formatNumber(double value)
    {
        if (std::isfinite(value) && std::floor(value) == value && std::abs(value) < 1.0e15)
        {
            return QString::number(qint64(value));
        }
        return QString::number(value, 'g', 12);
    }

    static QString formatDefault(const QJsonValue& value)
    {
        switch (value.type())
        {
            case QJsonValue::Bool:
                return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
            case QJsonValue::Double:
                return formatNumber(value.toDouble());
            case QJsonValue::String:
                return value.toString();
            default:
                return QString::fromUtf8(QJsonDocument(QJsonArray{ value }).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
        }
    }

    static QString escapeCell(QString text)
    {
        text.replace(QLatin1Char('|'), QStringLiteral("\\|"));
        text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        return text;
    }

    /// An object shown in one cell: its properties are scalars without descriptions ({left, bottom, right, top})
    static bool isInlineObject(const pdf::PDFMcpSchema& schema)
    {
        if (schema.getType() != pdf::PDFMcpSchema::Type::Object || schema.getProperties().empty())
        {
            return false;
        }
        for (const auto& property : schema.getProperties())
        {
            const pdf::PDFMcpSchema::Type type = property.second.getType();
            if (type == pdf::PDFMcpSchema::Type::Object || type == pdf::PDFMcpSchema::Type::Array || !property.second.getDescription().isEmpty() ||
                !property.second.getEnum().isEmpty())
            {
                return false;
            }
        }
        return true;
    }

    /// The constraints of a scalar ("one of `a`, `b`", "1–500", "at most 1024 characters", "default `x`")
    static QStringList getConstraints(const pdf::PDFMcpSchema& schema)
    {
        const QJsonObject json = schema.toQJson();
        QStringList constraints;
        if (!schema.getEnum().isEmpty())
        {
            QStringList values;
            for (const QString& value : schema.getEnum())
            {
                values << QStringLiteral("`%1`").arg(value);
            }
            constraints << QStringLiteral("one of %1").arg(values.join(QStringLiteral(", ")));
        }

        const bool hasMinimum = json.contains(QStringLiteral("minimum"));
        const bool hasMaximum = json.contains(QStringLiteral("maximum"));
        const double minimum = json.value(QStringLiteral("minimum")).toDouble();
        const double maximum = json.value(QStringLiteral("maximum")).toDouble();
        const bool isUnboundedMinimum = !hasMinimum || minimum <= -1.0e9;
        const bool isUnboundedMaximum = !hasMaximum || maximum >= 1.0e9;
        if (!isUnboundedMinimum && !isUnboundedMaximum)
        {
            constraints << QStringLiteral("%1–%2").arg(formatNumber(minimum), formatNumber(maximum));
        }
        else if (!isUnboundedMinimum)
        {
            constraints << QStringLiteral("≥ %1").arg(formatNumber(minimum));
        }
        else if (!isUnboundedMaximum)
        {
            constraints << QStringLiteral("≤ %1").arg(formatNumber(maximum));
        }

        if (json.contains(QStringLiteral("maxLength")))
        {
            constraints << QStringLiteral("at most %1 characters").arg(json.value(QStringLiteral("maxLength")).toInteger());
        }
        if (json.contains(QStringLiteral("default")))
        {
            constraints << QStringLiteral("default `%1`").arg(formatDefault(json.value(QStringLiteral("default"))));
        }
        return constraints;
    }

    static QString getNoun(const pdf::PDFMcpSchema& schema, bool isPlural)
    {
        switch (schema.getType())
        {
            case pdf::PDFMcpSchema::Type::String:
                return isPlural ? QStringLiteral("strings") : QStringLiteral("string");
            case pdf::PDFMcpSchema::Type::Integer:
                return isPlural ? QStringLiteral("integers") : QStringLiteral("integer");
            case pdf::PDFMcpSchema::Type::Number:
                return isPlural ? QStringLiteral("numbers") : QStringLiteral("number");
            case pdf::PDFMcpSchema::Type::Boolean:
                return isPlural ? QStringLiteral("booleans") : QStringLiteral("boolean");
            case pdf::PDFMcpSchema::Type::Object:
            {
                QString noun = isPlural ? QStringLiteral("objects") : QStringLiteral("object");
                if (isInlineObject(schema))
                {
                    QStringList names;
                    for (const auto& property : schema.getProperties())
                    {
                        names << property.first;
                    }
                    noun += QStringLiteral(" {%1}").arg(names.join(QStringLiteral(", ")));
                }
                return noun;
            }
            case pdf::PDFMcpSchema::Type::Array:
            {
                const QJsonObject json = schema.toQJson();
                const bool hasMinimum = json.contains(QStringLiteral("minItems"));
                const bool hasMaximum = json.contains(QStringLiteral("maxItems"));
                const qint64 minimum = json.value(QStringLiteral("minItems")).toInteger();
                const qint64 maximum = json.value(QStringLiteral("maxItems")).toInteger();
                QString count;
                if (hasMinimum && hasMaximum)
                {
                    count = minimum == maximum ? QString::number(minimum) : QStringLiteral("%1–%2").arg(minimum).arg(maximum);
                }
                else if (hasMaximum)
                {
                    count = QStringLiteral("at most %1").arg(maximum);
                }
                else if (hasMinimum && minimum > 0)
                {
                    count = QStringLiteral("at least %1").arg(minimum);
                }

                QString text = isPlural ? QStringLiteral("arrays of ") : QStringLiteral("array of ");
                if (!count.isEmpty())
                {
                    text += count + QLatin1Char(' ');
                }
                const pdf::PDFMcpSchema* items = schema.getItems();
                if (!items)
                {
                    return text + QStringLiteral("values");
                }
                text += getNoun(*items, true);
                if (items->getType() != pdf::PDFMcpSchema::Type::Array && items->getType() != pdf::PDFMcpSchema::Type::Object)
                {
                    const QStringList constraints = getConstraints(*items);
                    if (!constraints.isEmpty())
                    {
                        text += QStringLiteral(" (%1)").arg(constraints.join(QStringLiteral(", ")));
                    }
                }
                return text;
            }
        }
        return QString();
    }

    /// Rows of the properties of an object; nested objects and arrays of objects
    /// get rows of their own (items[].type)
    static void addRows(const pdf::PDFMcpSchema& schema, const QString& prefix, bool isInput, QStringList& rows)
    {
        for (const auto& property : schema.getProperties())
        {
            const QString path = prefix + property.first;
            const pdf::PDFMcpSchema& value = property.second;
            QStringList cells;
            cells << QStringLiteral("`%1`").arg(path);
            cells << escapeCell(getTypeText(value));
            if (isInput)
            {
                cells << (schema.getRequired().contains(property.first) ? QStringLiteral("yes") : QStringLiteral("no"));
            }
            cells << escapeCell(value.getDescription());
            rows << QStringLiteral("| %1 |").arg(cells.join(QStringLiteral(" | ")));

            // Nested properties
            const pdf::PDFMcpSchema* nested = &value;
            QString nestedPath = path;
            while (nested->getType() == pdf::PDFMcpSchema::Type::Array && nested->getItems())
            {
                nested = nested->getItems();
                nestedPath += QStringLiteral("[]");
            }
            if (nested->getType() == pdf::PDFMcpSchema::Type::Object && !isInlineObject(*nested) && !nested->getProperties().empty())
            {
                addRows(*nested, nestedPath + QLatin1Char('.'), isInput, rows);
            }
        }
    }
};

}   // namespace pdftest

#endif // MCPDOCSREFERENCE_H
