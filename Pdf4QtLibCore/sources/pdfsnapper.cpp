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

#include "pdfsnapper.h"
#include "pdfsnapgeometry.h"
#include "pdfutils.h"
#include "pdfpainter.h"
#include "pdfwidgetsnapshot.h"

#include <QPainter>

#include <cmath>
#include <limits>

#include "pdfdbgheap.h"

namespace pdf
{

void PDFSnapInfo::addPageMediaBox(const QRectF& mediaBox)
{
    QPointF tl = mediaBox.topLeft();
    QPointF tr = mediaBox.topRight();
    QPointF bl = mediaBox.bottomLeft();
    QPointF br = mediaBox.bottomRight();
    QPointF center = mediaBox.center();

    m_snapPoints.insert(m_snapPoints.cend(), {
                            SnapPoint(SnapType::PageCorner, tl ),
                            SnapPoint(SnapType::PageCorner, tr ),
                            SnapPoint(SnapType::PageCorner, bl ),
                            SnapPoint(SnapType::PageCorner, br ),
                            SnapPoint(SnapType::PageCenter, center)
                        });

    addLine(tl, tr);
    addLine(tr, br);
    addLine(br, bl);
    addLine(tl, bl);
}

void PDFSnapInfo::addImage(const std::array<QPointF, 5>& points, const QImage& image)
{
    m_snapPoints.insert(m_snapPoints.cend(), {
                            SnapPoint(SnapType::ImageCorner, points[0]),
                            SnapPoint(SnapType::ImageCorner, points[1]),
                            SnapPoint(SnapType::ImageCorner, points[2]),
                            SnapPoint(SnapType::ImageCorner, points[3]),
                            SnapPoint(SnapType::ImageCenter, points[4])
                        });

    for (size_t i = 0; i < 4; ++i)
    {
        addLine(points[i], points[(i + 1) % 4]);
    }

    SnapImage snapImage;
    snapImage.imagePath.moveTo(points[0]);
    snapImage.imagePath.lineTo(points[1]);
    snapImage.imagePath.lineTo(points[2]);
    snapImage.imagePath.lineTo(points[3]);
    snapImage.imagePath.lineTo(points[0]);
    snapImage.image = image;
    m_snapImages.emplace_back(qMove(snapImage));
}

void PDFSnapInfo::addLine(const QPointF& start, const QPointF& end)
{
    QLineF line(start, end);
    m_snapPoints.emplace_back(SnapType::LineCenter, line.center());
    m_snapLines.emplace_back(line);
}

void PDFSnapInfo::addAnnotationPoint(const QPointF& point)
{
    m_snapPoints.emplace_back(SnapType::Annotation, point);
}

void PDFSnapInfo::addAnnotationRectangle(const QRectF& rectangle)
{
    if (!rectangle.isValid())
    {
        return;
    }

    const QPointF topLeft = rectangle.topLeft();
    const QPointF topRight = rectangle.topRight();
    const QPointF bottomRight = rectangle.bottomRight();
    const QPointF bottomLeft = rectangle.bottomLeft();

    addAnnotationPoint(rectangle.center());

    addAnnotationLine(topLeft, topRight);
    addAnnotationLine(topRight, bottomRight);
    addAnnotationLine(bottomRight, bottomLeft);
    addAnnotationLine(bottomLeft, topLeft);
}

void PDFSnapInfo::addAnnotationLine(const QPointF& start, const QPointF& end)
{
    m_snapPoints.emplace_back(SnapType::Annotation, start);
    m_snapPoints.emplace_back(SnapType::Annotation, end);
    m_snapPoints.emplace_back(SnapType::Annotation, QLineF(start, end).center());
    m_snapLines.emplace_back(start, end);
}

PDFSnapper::PDFSnapper()
{

}

void PDFSnapper::drawSnapPoints(QPainter* painter, const QColor& pointColor, const QColor& snappedColor) const
{
    Q_ASSERT(painter);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPen pen = painter->pen();
    pen.setCapStyle(Qt::RoundCap);
    pen.setWidth(m_snapPointPixelSize);
    pen.setColor(pointColor);
    painter->setPen(pen);

    for (const ViewportSnapPoint& snapPoint : m_snapPoints)
    {
        if (!isSnappingAllowed(snapPoint.pageIndex))
        {
            // We are drawing only snap points, which are on current page
            continue;
        }

        QPoint point = snapPoint.viewportPoint.toPoint();
        painter->drawPoint(point);
    }

    if (isSnapped())
    {
        pen.setColor(snappedColor);
        painter->setPen(pen);
        QPoint point = m_snappedPoint->viewportPoint.toPoint();
        painter->drawPoint(point);
    }

    painter->restore();
}

bool PDFSnapper::isSnappingAllowed(PDFInteger pageIndex) const
{
    return (m_currentPage == -1) || (m_currentPage == pageIndex);
}

void PDFSnapper::updateSnappedPoint(const QPointF& mousePoint)
{
    m_snappedPoint = std::nullopt;
    m_snappedImage = std::nullopt;
    m_mousePoint = mousePoint;

    // Iterate trough all points, check, if some satisfies condition
    const PDFReal toleranceSquared = m_snapPointTolerance * m_snapPointTolerance;
    if (m_isPathSnappingEnabled && !m_isSuspended)
    {
        updateSnappedPointByRank();
    }
    else if (!m_isSuspended)
    {
        for (const ViewportSnapPoint& snapPoint : m_snapPoints)
        {
            QPointF difference = mousePoint - snapPoint.viewportPoint;
            PDFReal distanceSquared = QPointF::dotProduct(difference, difference);
            if (distanceSquared < toleranceSquared && isSnappingAllowed(snapPoint.pageIndex))
            {
                m_snappedPoint = snapPoint;
                break;
            }
        }
    }

    // The image under the mouse cursor, which is seen there: the topmost one in the drawing order
    // (step 4 of phase 2, B64 / R4-12). The images of a page are in the order, in which its content
    // draws them (PDFPrecompiledPageGenerator::performImagePainting), a later one covers an earlier
    // one; the pages do not overlap in the viewport.
    for (auto it = m_snapImages.crbegin(); it != m_snapImages.crend(); ++it)
    {
        if (it->viewportPath.contains(mousePoint))
        {
            m_snappedImage = *it;
            break;
        }
    }
}

void PDFSnapper::updateSnappedPointByRank()
{
    int snappedRank = std::numeric_limits<int>::max();
    PDFReal snappedDistance = m_snapPointTolerance;
    auto offer = [&](const ViewportSnapPoint& snapPoint)
    {
        const int rank = PDFSnapGeometry::getRank(snapPoint.type);
        const PDFReal distance = QLineF(m_mousePoint, snapPoint.viewportPoint).length();
        if (distance < m_snapPointTolerance && (rank < snappedRank || (rank == snappedRank && distance < snappedDistance)))
        {
            m_snappedPoint = snapPoint;
            snappedRank = rank;
            snappedDistance = distance;
        }
    };

    for (const ViewportSnapPoint& snapPoint : m_snapPoints)
    {
        if (isSnappingAllowed(snapPoint.pageIndex))
        {
            offer(snapPoint);
        }
    }

    for (const PageGeometry& page : m_pageGeometries)
    {
        const PDFReal scale = std::sqrt(qAbs(page.pageToDeviceMatrix.determinant()));
        if (!isSnappingAllowed(page.pageIndex) || !page.pageRect.contains(m_mousePoint) || scale <= 0.0)
        {
            continue;
        }

        const std::optional<QPointF> referencePoint = m_currentPage == page.pageIndex ? m_referencePoint : std::nullopt;
        const QPointF pagePoint = page.pageToDeviceMatrix.inverted().map(m_mousePoint);
        if (const std::optional<PDFSnapInfo::SnapPoint> snapPoint = page.geometry->findPoint(pagePoint, m_snapPointTolerance / scale, referencePoint))
        {
            ViewportSnapPoint viewportSnapPoint;
            viewportSnapPoint.type = snapPoint->type;
            viewportSnapPoint.point = snapPoint->point;
            viewportSnapPoint.pageIndex = page.pageIndex;
            viewportSnapPoint.viewportPoint = page.pageToDeviceMatrix.map(snapPoint->point);
            offer(viewportSnapPoint);
        }
    }
}

void PDFSnapper::buildSnapPoints(const PDFWidgetSnapshot& snapshot)
{
    // First, clear all snap points
    m_snapPoints.clear();
    m_pageGeometries.clear();

    // Second, create snapping points from snapshot
    for (const PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
    {
        if (!item.compiledPage)
        {
            continue;
        }

        addSnapInfoImpl(item.pageIndex, item.pageToDeviceMatrix, *item.compiledPage->getSnapInfo());
        if (m_isPathSnappingEnabled)
        {
            m_pageGeometries.push_back({ item.pageIndex, QRectF(item.rect), item.pageToDeviceMatrix, item.compiledPage->getSnapGeometry() });
        }
    }

    // Third, update snap shot position
    updateSnappedPoint(m_mousePoint);
}

void PDFSnapper::buildSnapImages(const PDFWidgetSnapshot& snapshot)
{
    // First, clear all snap images
    m_snapImages.clear();

    // Second, create snapping points from snapshot
    for (const PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
    {
        if (!item.compiledPage)
        {
            continue;
        }

        const PDFSnapInfo* info = item.compiledPage->getSnapInfo();
        for (const PDFSnapInfo::SnapImage& snapImage : info->getSnapImages())
        {
            ViewportSnapImage viewportSnapImage;
            viewportSnapImage.image = snapImage.image;
            viewportSnapImage.imagePath = snapImage.imagePath;
            viewportSnapImage.viewportPath = item.pageToDeviceMatrix.map(snapImage.imagePath);
            m_snapImages.emplace_back(qMove(viewportSnapImage));
        }
    }
}

void PDFSnapper::addSnapInfo(PDFInteger pageIndex, const QTransform& pageToDeviceMatrix, const PDFSnapInfo& info)
{
    addSnapInfoImpl(pageIndex, pageToDeviceMatrix, info);
    updateSnappedPoint(m_mousePoint);
}

void PDFSnapper::addSnapInfoImpl(PDFInteger pageIndex, const QTransform& pageToDeviceMatrix, const PDFSnapInfo& info)
{
    for (const PDFSnapInfo::SnapPoint& snapPoint : info.getSnapPoints())
    {
        ViewportSnapPoint viewportSnapPoint;
        viewportSnapPoint.type = snapPoint.type;
        viewportSnapPoint.point = snapPoint.point;
        viewportSnapPoint.pageIndex = pageIndex;
        viewportSnapPoint.viewportPoint = pageToDeviceMatrix.map(snapPoint.point);
        m_snapPoints.push_back(qMove(viewportSnapPoint));
    }

    // Fill line projections snap points
    if (m_currentPage == pageIndex && m_referencePoint.has_value())
    {
        QPointF referencePoint = *m_referencePoint;
        for (const QLineF& line : info.getLines())
        {
            // Project point onto line.
            const qreal lineLength = line.length();
            if (qFuzzyIsNull(lineLength))
            {
                continue;
            }

            QPointF vector = referencePoint - line.p1();
            QPointF tangentVector = (line.p2() - line.p1()) / lineLength;
            const qreal absoluteParameter = QPointF::dotProduct(vector, tangentVector);
            if (absoluteParameter >= 0 && absoluteParameter <= lineLength)
            {
                QPointF projectedSnapPoint = line.pointAt(absoluteParameter / lineLength);
                const PDFReal tolerance = lineLength * 0.01;
                const PDFReal squaredTolerance = tolerance * tolerance;

                // Test, if projected snap point is not already present in snap points
                auto testSamePoints = [projectedSnapPoint, squaredTolerance](const ViewportSnapPoint& testedSnapPoint)
                {
                    return isFuzzyComparedPointsSame(projectedSnapPoint, testedSnapPoint.point, squaredTolerance);
                };
                if (m_snapPoints.cend() == std::find_if(m_snapPoints.cbegin(), m_snapPoints.cend(), testSamePoints))
                {
                    ViewportSnapPoint viewportSnapPoint;
                    viewportSnapPoint.type = SnapType::GeneratedLineProjection;
                    viewportSnapPoint.point = projectedSnapPoint;
                    viewportSnapPoint.pageIndex = pageIndex;
                    viewportSnapPoint.viewportPoint = pageToDeviceMatrix.map(projectedSnapPoint);
                    m_snapPoints.push_back(qMove(viewportSnapPoint));
                }
            }
        }
    }
}

void PDFSnapper::setSnapPointTolerance(int snapPointTolerance)
{
    m_snapPointTolerance = snapPointTolerance;
}

QPointF PDFSnapper::getSnappedPoint() const
{
    if (isSnapped())
    {
        return m_snappedPoint->viewportPoint;
    }

    return m_mousePoint;
}

const PDFSnapper::ViewportSnapImage* PDFSnapper::getSnappedImage() const
{
    if (m_snappedImage.has_value())
    {
        return &*m_snappedImage;
    }

    return nullptr;
}

void PDFSnapper::setReferencePoint(PDFInteger pageIndex, QPointF pagePoint)
{
    m_currentPage = pageIndex;
    m_referencePoint = pagePoint;
}

void PDFSnapper::clearReferencePoint()
{
    m_currentPage = -1;
    m_referencePoint = std::nullopt;
}

void PDFSnapper::clear()
{
    clearReferencePoint();

    m_snapPoints.clear();
    m_pageGeometries.clear();
    m_snapImages.clear();
    m_snappedPoint = std::nullopt;
    m_snappedImage = std::nullopt;
    m_mousePoint = QPointF();
}

}   // namespace pdf
