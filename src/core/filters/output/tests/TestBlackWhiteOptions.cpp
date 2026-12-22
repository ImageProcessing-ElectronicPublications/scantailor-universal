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

#include "BlackWhiteOptions.h"
#include <QDomDocument>
#include <QDomElement>
#include <QString>
#include <boost/test/unit_test.hpp>

namespace output
{

namespace tests
{

namespace
{

QDomElement parseElement(QDomDocument& doc, QString const& xml)
{
    doc.setContent(xml);
    return doc.documentElement();
}

} // anonymous namespace

BOOST_AUTO_TEST_SUITE(BlackWhiteOptionsTestSuite);

BOOST_AUTO_TEST_CASE(window_size_of_older_project_is_kept)
{
    QDomDocument doc;
    BlackWhiteOptions const options(parseElement(
        doc, "<bw thresholdAdj=\"5\" thresholdMethod=\"sauvola\" thresholdWinSize=\"61\" thresholdCoef=\"0.2\"/>"
    ));

    BOOST_CHECK(options.thresholdMethod() == T_SAUVOLA);
    BOOST_CHECK(options.getThresholdManual());
    BOOST_CHECK_EQUAL(options.thresholdRadius(), 30);
    BOOST_CHECK_CLOSE(options.thresholdCoef(), 0.2, 0.001);

    BlackWhiteOptions const saved(options.toXml(doc, "bw"));
    BOOST_CHECK(saved == options);
}

BOOST_AUTO_TEST_CASE(otsu_page_of_older_project_stays_automatic)
{
    QDomDocument doc;
    BlackWhiteOptions const options(parseElement(
        doc, "<bw thresholdAdj=\"0\" thresholdMethod=\"otsu\" thresholdWinSize=\"200\" thresholdCoef=\"0.3\"/>"
    ));

    BOOST_CHECK(options.thresholdMethod() == T_OTSU);
    BOOST_CHECK(!options.getThresholdManual());
}

BOOST_AUTO_TEST_CASE(automatic_values_of_new_project_stay_automatic)
{
    QDomDocument doc;
    BlackWhiteOptions const options(parseElement(doc, "<bw thresholdAdj=\"0\" thresholdMethod=\"wolf\"/>"));

    BOOST_CHECK(!options.getThresholdManual());
    BOOST_CHECK_EQUAL(options.thresholdRadius(), options.getThresholdDefaultRadius());
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace tests

} // namespace output
