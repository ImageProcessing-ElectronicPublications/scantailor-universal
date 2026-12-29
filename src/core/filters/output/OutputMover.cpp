/*
    Scan Tailor - Interactive post-processing tool for scanned pages.

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "OutputMover.h"
#include "imageproc/BinaryImage.h"
#include "imageproc/BWColor.h"
#include "imageproc/RasterOp.h"
#include <QImage>
#include <QRect>
#include <QSize>
#include <QVector>
#include <stdlib.h>
#include <string.h>

using namespace imageproc;

namespace output
{

namespace
{

// The new place can start at another part of a pixel, so the rounded size can differ by one pixel.
bool sizesAreClose(QSize const& a, QSize const& b)
{
    return abs(a.width() - b.width()) <= 1 && abs(a.height() - b.height()) <= 1;
}

// The area that the move keeps, without an edge that exists in only one of the two sizes.
QRect keptArea(QRect const& old_content, QSize const& new_size)
{
    QRect kept(old_content);
    if (new_size.width() != old_content.width()) {
        kept.setWidth(old_content.width() - 1);
    }
    if (new_size.height() != old_content.height()) {
        kept.setHeight(old_content.height() - 1);
    }
    return kept;
}

QImage moveBinary(QImage const& image, QRect const& kept, QSize const& new_size, QPoint const& new_pos)
{
    BinaryImage const src(image);
    if (src.countBlackPixels() != src.countBlackPixels(kept)) {
        return QImage();
    }

    BinaryImage dst(new_size, WHITE);
    rasterOp<RopSrc>(dst, QRect(new_pos, kept.size()), src, kept.topLeft());
    return dst.toQImage();
}

// The output margins have this gray, because pure white is only for text.
QRgb const MARGIN_WHITE = 0xfffefefe;

bool isWhite(QImage const& image, QRect const& area)
{
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            QRgb const color = image.pixel(x, y);
            if (qRed(color) < 0xfe || qGreen(color) < 0xfe || qBlue(color) < 0xfe) {
                return false;
            }
        }
    }
    return true;
}

QImage moveColor(QImage const& image, QRect const& kept, QSize const& new_size, QPoint const& new_pos)
{
    int const width = image.width();
    int const height = image.height();
    if (!isWhite(image, QRect(0, 0, width, kept.top()))
            || !isWhite(image, QRect(0, kept.bottom() + 1, width, height - kept.bottom() - 1))
            || !isWhite(image, QRect(0, kept.top(), kept.left(), kept.height()))
            || !isWhite(image, QRect(kept.right() + 1, kept.top(), width - kept.right() - 1, kept.height()))) {
        return QImage();
    }

    QImage dst(new_size, image.format());
    if (dst.isNull()) {
        return QImage();
    }
    if (image.format() == QImage::Format_Indexed8) {
        QVector<QRgb> const colors(image.colorTable());
        int const white = colors.indexOf(MARGIN_WHITE);
        if (white < 0) {
            return QImage();
        }
        dst.setColorTable(colors);
        dst.fill(white);
    } else {
        dst.fill(MARGIN_WHITE);
    }

    int const pixel_bytes = image.depth() / 8;
    for (int y = 0; y < kept.height(); ++y) {
        memcpy(dst.scanLine(new_pos.y() + y) + new_pos.x() * pixel_bytes,
               image.constScanLine(kept.top() + y) + kept.left() * pixel_bytes,
               kept.width() * pixel_bytes);
    }
    return dst;
}

} // anonymous namespace

QImage
moveOutput(QImage const& image, QRect const& old_content, QSize const& new_size, QRect const& new_content)
{
    if (image.isNull() || !sizesAreClose(old_content.size(), new_content.size())
            || !image.rect().contains(old_content) || !QRect(QPoint(0, 0), new_size).contains(new_content)) {
        return QImage();
    }

    QRect const kept(keptArea(old_content, new_content.size()));
    if (kept.isEmpty()) {
        return QImage();
    }

    QImage moved;
    if (image.depth() == 1) {
        moved = moveBinary(image, kept, new_size, new_content.topLeft());
    } else if (image.depth() % 8 == 0) {
        moved = moveColor(image, kept, new_size, new_content.topLeft());
    }

    if (!moved.isNull()) {
        moved.setDotsPerMeterX(image.dotsPerMeterX());
        moved.setDotsPerMeterY(image.dotsPerMeterY());
    }
    return moved;
}

} // namespace output
