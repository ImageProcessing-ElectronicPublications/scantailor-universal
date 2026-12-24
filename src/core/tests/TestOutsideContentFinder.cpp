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
#include <QPolygonF>
#include <QRect>
#include <boost/test/unit_test.hpp>
#include <initializer_list>

using namespace imageproc;

namespace
{

QRect const PAGE(0, 0, 900, 1300);
QRect const BOX(150, 150, 600, 1000);

OutsideContent find(std::initializer_list<QRect> const marks, QRect const& box = BOX)
{
    BinaryImage image(PAGE.size(), WHITE);
    // Text in the box must never be in the result.
    for (int y = BOX.top() + 20; y < BOX.bottom() - 20; y += 30) {
        for (int x = BOX.left(); x + 12 < BOX.right(); x += 16) {
            image.fill(QRect(x, y, 12, 14), BLACK);
        }
    }
    for (QRect const& mark : marks) {
        image.fill(mark, BLACK);
    }
    return findOutsideContent(image, QPolygonF(QRectF(PAGE)), box);
}

} // anonymous namespace

BOOST_AUTO_TEST_SUITE(OutsideContentFinderTestSuite)

BOOST_AUTO_TEST_CASE(test_text_in_the_box_is_not_outside)
{
    OutsideContent const found(find({}));
    BOOST_CHECK(found.blocks.empty());
    BOOST_CHECK_EQUAL(found.ink, 0);
}

BOOST_AUTO_TEST_CASE(test_the_digits_of_a_page_number_are_one_block)
{
    OutsideContent const found(find({QRect(440, 1200, 9, 15), QRect(453, 1200, 9, 15)}));
    BOOST_REQUIRE_EQUAL(found.blocks.size(), 1u);
    BOOST_CHECK(found.blocks[0] == QRect(440, 1200, 22, 15));
    BOOST_CHECK_EQUAL(found.ink, 2 * 9 * 15);
}

BOOST_AUTO_TEST_CASE(test_a_letter_that_the_box_cuts_is_found)
{
    OutsideContent const found(find({QRect(BOX.right() - 5, 163, 12, 6), QRect(BOX.right() - 5, 163, 5, 14)}));
    BOOST_REQUIRE_EQUAL(found.blocks.size(), 1u);
    BOOST_CHECK(found.blocks[0].left() == BOX.right() + 1);
}

BOOST_AUTO_TEST_CASE(test_a_letter_that_touches_the_box_edge_is_not_cut)
{
    BOOST_CHECK(find({QRect(BOX.right() - 9, 163, 12, 14)}).blocks.empty());
}

BOOST_AUTO_TEST_CASE(test_specks_and_scratches_are_not_print)
{
    BOOST_CHECK(find({QRect(400, 1200, 6, 6), QRect(500, 1160, 3, 60)}).blocks.empty());
}

BOOST_AUTO_TEST_CASE(test_ink_at_the_paper_edge_is_a_shadow)
{
    BOOST_CHECK(find({QRect(0, 200, 30, 120), QRect(300, 1270, 100, 30)}).blocks.empty());
}

BOOST_AUTO_TEST_CASE(test_a_broken_spine_shadow_is_not_print)
{
    BOOST_CHECK(find({QRect(20, 200, 15, 60), QRect(24, 500, 12, 90)}).blocks.empty());
    // The same ink next to the box can be the end of a text line.
    QRect const wide_box(40, 150, 700, 1000);
    BOOST_CHECK_EQUAL(find({QRect(24, 503, 14, 14)}, wide_box).blocks.size(), 1u);
}

BOOST_AUTO_TEST_CASE(test_a_block_around_a_corner_has_no_ink_of_the_box)
{
    // Three cut letters at the right edge touch the end of a line below the box.
    int const x = BOX.right() + 1;
    int const y = BOX.bottom() + 1;
    OutsideContent const found(find({
        QRect(x, y - 50, 12, 14), QRect(x, y - 30, 12, 14), QRect(x, y - 12, 12, 10),
        QRect(x - 40, y + 4, 12, 14), QRect(x - 20, y + 4, 12, 14), QRect(x, y + 4, 12, 14)
    }));
    BOOST_REQUIRE_EQUAL(found.blocks.size(), 2u);
    for (QRect const& block : found.blocks) {
        BOOST_CHECK(!block.intersects(BOX));
    }
    BOOST_CHECK_EQUAL(found.ink, 5 * 12 * 14 + 12 * 10);
}

BOOST_AUTO_TEST_CASE(test_a_page_number_near_the_side_of_the_paper_is_found)
{
    QRect const wide_box(25, 150, 730, 1000);
    BOOST_CHECK_EQUAL(find({QRect(25, 1200, 9, 15), QRect(37, 1200, 9, 15)}, wide_box).blocks.size(), 1u);
    BOOST_CHECK_EQUAL(find({QRect(20, 60, 9, 15)}).blocks.size(), 1u);
    // The digit 1 is narrow.
    BOOST_CHECK_EQUAL(find({QRect(20, 60, 5, 15)}).blocks.size(), 1u);
    BOOST_CHECK(find({QRect(20, 40, 8, 60)}).blocks.empty());
}

BOOST_AUTO_TEST_CASE(test_a_large_drawing_is_found)
{
    BOOST_CHECK_EQUAL(find({QRect(200, 30, 400, 100)}).blocks.size(), 1u);
}

BOOST_AUTO_TEST_CASE(test_a_frame_around_the_text_counts_only_its_own_ink)
{
    OutsideContent const found(find({
        QRect(100, 100, 700, 4), QRect(100, 1197, 700, 4), QRect(100, 100, 4, 1101), QRect(796, 100, 4, 1101)
    }));
    BOOST_CHECK(!found.blocks.empty());
    BOOST_CHECK_EQUAL(found.ink, 2 * 700 * 4 + 2 * (1101 - 8) * 4);
}

BOOST_AUTO_TEST_CASE(test_a_page_without_a_box)
{
    BOOST_CHECK(!find({}, QRect()).blocks.empty());
    BOOST_CHECK(findOutsideContent(BinaryImage(), QPolygonF(), QRect()).blocks.empty());
}

BOOST_AUTO_TEST_SUITE_END()
