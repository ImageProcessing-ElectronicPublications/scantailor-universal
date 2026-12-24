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

#ifndef OUTSIDECONTENTFINDER_H_
#define OUTSIDECONTENTFINDER_H_

#include <QRect>
#include <vector>

class QPolygonF;

namespace imageproc
{
class BinaryImage;
}

struct OutsideContent {
    std::vector<QRect> blocks;
    // The number of black pixels of the blocks outside the content box.
    int ink;

    OutsideContent() : ink(0) {}
};

// Finds print, such as a page number or a cut letter, outside the content box of a 150 DPI binary page.
OutsideContent findOutsideContent(
    imageproc::BinaryImage const& image, QPolygonF const& paper, QRect const& content_box);

#endif
