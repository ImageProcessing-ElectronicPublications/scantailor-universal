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

#include "OutsideContentFinder.h"
#include "imageproc/BWColor.h"
#include "imageproc/BinaryImage.h"
#include "imageproc/ConnComp.h"
#include "imageproc/ConnCompEraser.h"
#include "imageproc/Connectivity.h"
#include "imageproc/Morphology.h"
#include "imageproc/PolygonRasterizer.h"
#include "imageproc/RasterOp.h"
#include "imageproc/SeedFill.h"
#include <QPolygonF>
#include <QSize>
#include <algorithm>

using namespace imageproc;

namespace
{

// All sizes are in pixels at 150 DPI, thus 6 pixels are about 1 mm.
int const PAPER_EDGE = 6;
int const MIN_LETTER_HEIGHT = 8;
int const MAX_LETTER_SIZE = 150;
int const MIN_LETTER_INK = 20;
int const MAX_ASPECT_RATIO = 12;
int const MIN_CUT = 3;
int const SPINE_WIDTH = 50;
int const TEXT_GAP = 12;
QSize const LETTER_GAP(25, 9);

bool isPrint(ConnComp const& cc)
{
    int const width = cc.width();
    int const height = cc.height();
    return height >= MIN_LETTER_HEIGHT && cc.pixCount() >= MIN_LETTER_INK && height <= MAX_ASPECT_RATIO * width;
}

// The areas above, below, left and right of the box.
std::vector<QRect> sidesOf(QRect const& box, QRect const& page)
{
    if (box.isEmpty()) {
        return std::vector<QRect>(1, page);
    }
    std::vector<QRect> sides;
    sides.push_back(QRect(page.topLeft(), QPoint(page.right(), box.top() - 1)));
    sides.push_back(QRect(QPoint(page.left(), box.bottom() + 1), page.bottomRight()));
    sides.push_back(QRect(QPoint(page.left(), box.top()), QPoint(box.left() - 1, box.bottom())));
    sides.push_back(QRect(QPoint(box.right() + 1, box.top()), QPoint(page.right(), box.bottom())));
    return sides;
}

// The caller knows that the block is near the side of the paper.
bool isSpineShadow(QRect const& block, QRect const& box)
{
    if (!box.isEmpty() && box.adjusted(-TEXT_GAP, 0, TEXT_GAP, 0).intersects(block)) {
        return false;
    }
    // A page number can be near the side too, but it is above or below the text and not tall.
    bool const beside_text = !box.isEmpty() && block.top() <= box.bottom() && block.bottom() >= box.top();
    return beside_text || block.height() > 4 * block.width();
}

} // anonymous namespace

OutsideContent
findOutsideContent(
    BinaryImage const& image, QPolygonF const& paper, QRect const& content_box)
{
    OutsideContent result;
    if (image.isNull()) {
        return result;
    }

    // Ink that touches the edge of the paper is a shadow or the background of the scanner.
    BinaryImage paper_edge(image.size(), WHITE);
    PolygonRasterizer::fillExcept(paper_edge, BLACK, paper, Qt::WindingFill);
    paper_edge.fillExcept(image.rect().adjusted(1, 1, -1, -1), BLACK);
    BinaryImage const side_strips(dilateBrick(paper_edge, QSize(2 * SPINE_WIDTH + 1, 1)));
    paper_edge = dilateBrick(paper_edge, QSize(2 * PAPER_EDGE + 1, 2 * PAPER_EDGE + 1));
    BinaryImage ink(image);
    rasterOp<RopSubtract<RopDst, RopSrc> >(ink, seedFill(paper_edge, image, CONN8));

    // The box edge can cut a letter, so the size test uses the complete letter.
    BinaryImage letters(image.size(), WHITE);
    QRect const tolerant_box(content_box.isEmpty() ? QRect() : content_box.adjusted(-MIN_CUT, -MIN_CUT, MIN_CUT, MIN_CUT));
    ConnCompEraser eraser(ink, CONN8);
    for (ConnComp cc; !(cc = eraser.nextConnComp()).isNull(); ) {
        if (!tolerant_box.contains(cc.rect()) && isPrint(cc)) {
            if (std::max(cc.width(), cc.height()) <= MAX_LETTER_SIZE) {
                letters.fill(cc.rect(), BLACK);
            } else {
                // The rectangle of a frame can contain the text, so a large shape keeps its own pixels.
                BinaryImage seed(image.size(), WHITE);
                seed.fill(QRect(cc.seed(), QSize(1, 1)), BLACK);
                rasterOp<RopOr<RopSrc, RopDst> >(letters, seedFill(seed, ink, CONN8));
            }
        }
    }
    if (!content_box.isEmpty()) {
        letters.fill(content_box.intersected(image.rect()), WHITE);
        ink.fill(content_box.intersected(image.rect()), WHITE);
    }

    // The words of one line come together to one block.
    std::vector<QRect> const sides(sidesOf(content_box, image.rect()));
    ConnCompEraser block_eraser(dilateBrick(letters, LETTER_GAP), CONN8);
    for (ConnComp cc; !(cc = block_eraser.nextConnComp()).isNull(); ) {
        // A block that goes around a corner of the box gives one rectangle for each side.
        for (QRect const& side : sides) {
            QRect const area(cc.rect().intersected(side));
            if (area.isEmpty()) {
                continue;
            }
            BinaryImage part(area.size());
            rasterOp<RopSrc>(part, part.rect(), letters, area.topLeft());
            QRect const part_rect(part.contentBoundingBox());
            if (part_rect.isEmpty()) {
                continue;
            }
            QRect const rect(part_rect.translated(area.topLeft()));
            if (side_strips.countBlackPixels(rect) == rect.width() * rect.height() && isSpineShadow(rect, content_box)) {
                continue;
            }
            // The rectangles of two blocks can overlap, so each letter counts one time only.
            letters.fill(rect, WHITE);
            result.blocks.push_back(rect);
            result.ink += ink.countBlackPixels(rect);
            ink.fill(rect, WHITE);
        }
    }
    return result;
}
