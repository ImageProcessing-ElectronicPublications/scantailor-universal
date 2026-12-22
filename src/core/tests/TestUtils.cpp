/*
    Scan Tailor - Interactive post-processing tool for scanned pages.
    Copyright (C) 2007-2008  Joseph Artsimovich <joseph_a@mail.ru>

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

#include "Utils.h"
#include <boost/test/unit_test.hpp>

namespace Tests
{

BOOST_AUTO_TEST_SUITE(UtilsTestSuite);

BOOST_AUTO_TEST_CASE(test_double_to_string_keeps_the_number)
{
    double const values[] = {
        0.0, 0.1, -0.5, 10.0, 1.0 / 3.0, 25.4 / 600.0, 226.7373333333333 + 3e-14,
        29.811172465147088, -6.9245644849036267, 1e-300, 1.7976931348623157e308
    };
    for (double const value : values) {
        BOOST_CHECK_EQUAL(Utils::doubleToString(value).toDouble(), value);
    }
}

BOOST_AUTO_TEST_CASE(test_double_to_string_stays_short)
{
    BOOST_CHECK(Utils::doubleToString(0.1) == "0.1");
    BOOST_CHECK(Utils::doubleToString(25.4) == "25.4");
    BOOST_CHECK(Utils::doubleToString(600.0) == "600");
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace Tests
