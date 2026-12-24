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

#include "Dependencies.h"
#include "Dpi.h"
#include "ImageId.h"
#include "IntrusivePtr.h"
#include "OrderByOutsideContentProvider.h"
#include "PageId.h"
#include "Params.h"
#include "Settings.h"
#include <QDomDocument>
#include <QPolygonF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <boost/test/unit_test.hpp>

namespace select_content
{

namespace tests
{

namespace
{

PageId page(int const number)
{
    return PageId(ImageId(QString("/%1.png").arg(number)), PageId::SINGLE_PAGE);
}

Params paramsWithInk(int const ink)
{
    Params params(QRectF(0, 0, 10, 10), QSizeF(1, 1), Dependencies(), MODE_MANUAL);
    params.setOutsideInk(ink, Dpi(300, 300));
    return params;
}

} // anonymous namespace

BOOST_AUTO_TEST_SUITE(OutsideContentOrderTestSuite)

BOOST_AUTO_TEST_CASE(test_a_change_of_the_page_makes_the_value_unknown)
{
    BOOST_CHECK_EQUAL(Params(Dependencies()).outsideInk(), -1);

    Params params(paramsWithInk(7));
    params.setContentRect(QRectF(0, 0, 10, 10));
    params.setPageRect(QRectF(0, 0, 10, 10));
    params.setDependencies(Dependencies());
    BOOST_CHECK_EQUAL(params.outsideInk(), 7);

    params.setContentRect(QRectF(0, 0, 10, 11));
    BOOST_CHECK_EQUAL(params.outsideInk(), -1);
    params.setOutsideInk(7, Dpi(300, 300));
    params.setPageRect(QRectF(0, 0, 20, 20));
    BOOST_CHECK_EQUAL(params.outsideInk(), -1);
    params.setOutsideInk(7, Dpi(300, 300));
    params.setDependencies(Dependencies(QPolygonF(QRectF(0, 0, 30, 30))));
    BOOST_CHECK_EQUAL(params.outsideInk(), -1);
}

BOOST_AUTO_TEST_CASE(test_the_project_keeps_only_a_known_value)
{
    QDomDocument doc;
    BOOST_CHECK(!paramsWithInk(-1).toXml(doc, "params").elementsByTagName("outside-ink").count());
    BOOST_CHECK_EQUAL(Params(paramsWithInk(-1).toXml(doc, "params")).outsideInk(), -1);
    BOOST_CHECK_EQUAL(Params(paramsWithInk(0).toXml(doc, "params")).outsideInk(), 0);
    BOOST_CHECK_EQUAL(Params(paramsWithInk(42).toXml(doc, "params")).outsideInk(), 42);
}

BOOST_AUTO_TEST_CASE(test_a_box_from_a_different_program_makes_the_value_unknown)
{
    QDomDocument doc;
    QDomElement el(paramsWithInk(42).toXml(doc, "params"));
    BOOST_CHECK(Params(el).outsideInkDpi() == Dpi(300, 300));
    el.namedItem("content-rect").toElement().setAttribute("height", "25");
    BOOST_CHECK_EQUAL(Params(el).outsideInk(), -1);
}

BOOST_AUTO_TEST_CASE(test_the_most_ink_is_first_and_unknown_pages_are_last)
{
    IntrusivePtr<Settings> const settings(new Settings);
    settings->setPageParams(page(1), paramsWithInk(-1));
    settings->setPageParams(page(2), paramsWithInk(0));
    settings->setPageParams(page(3), paramsWithInk(50));
    settings->setPageParams(page(4), paramsWithInk(50));
    OrderByOutsideContentProvider const order(settings);

    BOOST_CHECK(order.precedes(page(3), false, page(2), false));
    BOOST_CHECK(!order.precedes(page(2), false, page(3), false));
    BOOST_CHECK(order.precedes(page(2), false, page(1), false));
    BOOST_CHECK(order.precedes(page(3), false, page(4), false));
    BOOST_CHECK(!order.precedes(page(4), false, page(3), false));
    // A page without params and an incomplete page are unknown too.
    BOOST_CHECK(order.precedes(page(2), false, page(5), false));
    BOOST_CHECK(order.precedes(page(2), false, page(3), true));
    BOOST_CHECK(!order.precedes(page(3), false, page(3), false));
}

BOOST_AUTO_TEST_SUITE_END()

} // namespace tests

} // namespace select_content
