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

#include "../Settings.h"
#include "../../deskew/Settings.h"
#include <boost/test/unit_test.hpp>
#include <cmath>
#include <set>

namespace select_content
{

namespace tests
{

namespace
{

PageId page(PageId::SubPage const sub_page)
{
    return PageId(ImageId(QString("scan.jpg")), sub_page);
}

std::set<PageId> splitPages()
{
    return std::set<PageId> { page(PageId::LEFT_PAGE), page(PageId::RIGHT_PAGE) };
}

} // anonymous namespace

BOOST_AUTO_TEST_SUITE(StatisticsTestSuite);

BOOST_AUTO_TEST_CASE(test_content_ignores_the_page_from_before_the_split)
{
    Settings settings;
    settings.setPageParams(page(PageId::SINGLE_PAGE), Params(Dependencies()));
    settings.setPageParams(page(PageId::LEFT_PAGE), Params(QRectF(0, 0, 10, 10), QSizeF(100, 100), Dependencies(), MODE_AUTO));
    settings.setPageParams(page(PageId::RIGHT_PAGE), Params(QRectF(0, 0, 10, 10), QSizeF(60, 60), Dependencies(), MODE_AUTO));
    settings.updateDeviation(splitPages());

    BOOST_CHECK_CLOSE(settings.avg(), 40.0, 1e-6);
    BOOST_CHECK_CLOSE(settings.std(), 10.0, 1e-6);
    BOOST_CHECK_CLOSE(settings.getPageParams(page(PageId::LEFT_PAGE))->deviation(), -10.0, 1e-6);
    BOOST_CHECK(settings.getPageParams(page(PageId::SINGLE_PAGE)).get());
}

BOOST_AUTO_TEST_CASE(test_deskew_ignores_the_page_from_before_the_split)
{
    deskew::Settings settings;
    settings.setPageParams(page(PageId::SINGLE_PAGE), deskew::Params(6.0, deskew::Dependencies(), MODE_AUTO));
    settings.setPageParams(page(PageId::LEFT_PAGE), deskew::Params(1.0, deskew::Dependencies(), MODE_AUTO));
    settings.setPageParams(page(PageId::RIGHT_PAGE), deskew::Params(3.0, deskew::Dependencies(), MODE_AUTO));
    settings.updateDeviation(splitPages());

    BOOST_CHECK_CLOSE(settings.avg(), 2.0, 1e-6);
    BOOST_CHECK_CLOSE(settings.std(), 1.0, 1e-6);
}

BOOST_AUTO_TEST_CASE(test_no_pages_give_a_number)
{
    Settings settings;
    settings.updateDeviation(std::set<PageId>());
    BOOST_CHECK_EQUAL(settings.avg(), 0.0);

    deskew::Settings deskew_settings;
    deskew_settings.updateDeviation(std::set<PageId>());
    BOOST_CHECK_EQUAL(deskew_settings.std(), 0.0);
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace tests

} // namespace select_content
