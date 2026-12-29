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
#include "OutputImageParams.h"
#include <QImage>
#include <QRect>
#include <QSize>
#include <QVector>
#include <boost/test/unit_test.hpp>

namespace output
{

namespace tests
{

BOOST_AUTO_TEST_SUITE(OutputMoverTestSuite);

namespace
{

QImage page(QImage::Format format, QPoint const& ink)
{
    QImage image(40, 30, format);
    if (format == QImage::Format_Mono) {
        image.setColorTable(QVector<QRgb>() << 0xffffffff << 0xff000000);
        image.fill(0);
        image.setPixel(ink, 1);
    } else {
        image.fill(Qt::white);
        image.setPixel(ink, 0xff102030);
    }
    image.setDotsPerMeterX(23622);
    image.setDotsPerMeterY(23622);
    return image;
}

int inkPixels(QImage const& image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            count += (image.pixel(x, y) & 0xffffff) != 0xffffff;
        }
    }
    return count;
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(content_goes_to_its_new_place)
{
    for (QImage::Format const format : {QImage::Format_Mono, QImage::Format_RGB32}) {
        QImage const moved(moveOutput(page(format, QPoint(12, 11)), QRect(10, 10, 20, 10), QSize(70, 50), QRect(33, 25, 20, 10)));
        BOOST_REQUIRE(!moved.isNull());
        BOOST_CHECK(moved.size() == QSize(70, 50));
        BOOST_CHECK_EQUAL(inkPixels(moved), 1);
        BOOST_CHECK((moved.pixel(35, 26) & 0xffffff) != 0xffffff);
        BOOST_CHECK_EQUAL(moved.dotsPerMeterX(), 23622);
    }
}

BOOST_AUTO_TEST_CASE(ink_outside_the_content_area_stops_the_move)
{
    for (QImage::Format const format : {QImage::Format_Mono, QImage::Format_RGB32}) {
        for (QPoint const& ink : {QPoint(5, 15), QPoint(35, 15), QPoint(15, 5), QPoint(15, 25)}) {
            BOOST_CHECK(moveOutput(page(format, ink), QRect(10, 10, 20, 10), QSize(70, 50), QRect(33, 25, 20, 10)).isNull());
        }
    }
}

BOOST_AUTO_TEST_CASE(one_pixel_of_rounding_is_accepted_without_ink_there)
{
    for (int const width : {19, 21}) {
        QRect const place(33, 25, width, 10);
        BOOST_CHECK(!moveOutput(page(QImage::Format_Mono, QPoint(12, 11)), QRect(10, 10, 20, 10), QSize(70, 50), place).isNull());
        BOOST_CHECK(moveOutput(page(QImage::Format_Mono, QPoint(29, 11)), QRect(10, 10, 20, 10), QSize(70, 50), place).isNull());
    }
}

BOOST_AUTO_TEST_CASE(another_content_size_stops_the_move)
{
    BOOST_CHECK(moveOutput(page(QImage::Format_Mono, QPoint(12, 11)), QRect(10, 10, 20, 10), QSize(70, 50), QRect(33, 25, 22, 10)).isNull());
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace tests

} // namespace output
