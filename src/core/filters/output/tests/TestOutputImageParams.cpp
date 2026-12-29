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

#include "OutputImageParams.h"
#include <QDomDocument>
#include <QDomElement>
#include <boost/test/unit_test.hpp>

namespace output
{

namespace tests
{

BOOST_AUTO_TEST_SUITE(OutputImageParamsTestSuite);

BOOST_AUTO_TEST_CASE(page_without_detection_has_no_result_in_project)
{
    QDomDocument doc;
    OutputImageParams const params(doc.createElement("image"));
    QDomElement const el(params.toXml(doc, "image"));

    BOOST_CHECK(!params.grayscaleMeasured());
    BOOST_CHECK(!el.hasAttribute("grayscaleDetected"));
    BOOST_CHECK(!el.hasAttribute("grayscaleChroma"));
}

BOOST_AUTO_TEST_CASE(detection_result_is_kept_in_project)
{
    QDomDocument doc;
    OutputImageParams params(doc.createElement("image"));
    params.setGrayscaleDetection(3.25, true);
    OutputImageParams const loaded(params.toXml(doc, "image"));

    BOOST_CHECK(loaded.grayscaleMeasured());
    BOOST_CHECK(loaded.grayscaleDetected());
    BOOST_CHECK_CLOSE(loaded.grayscaleChroma(), 3.25, 0.001);
}

BOOST_AUTO_TEST_CASE(moved_box_does_not_match)
{
    QDomDocument doc;
    QDomElement el(doc.createElement("image"));
    el.setAttribute("tiff-compression", "lzw");
    OutputImageParams const old_project(el);
    OutputImageParams first(el);
    first.setContentOnScan(QRectF(100.5, 200, 1000, 1500));
    OutputImageParams const loaded(first.toXml(doc, "image"));
    OutputImageParams second(el);
    second.setContentOnScan(QRectF(100.5, 240, 1000, 1500));

    BOOST_CHECK(first.matches(loaded));
    BOOST_CHECK(first.matchesExceptPlace(loaded));
    BOOST_CHECK(!first.matches(second));
    BOOST_CHECK(!first.matchesExceptPlace(second));
    OutputImageParams split(first);
    split.setOutlineOnScan(QPolygonF(QRectF(0, 0, 1200, 1800)));
    BOOST_CHECK(first.matches(split));
    BOOST_CHECK(!first.matchesExceptPlace(split));
    BOOST_CHECK(split.matchesExceptPlace(OutputImageParams(split.toXml(doc, "image"))));
    BOOST_CHECK(old_project.matches(first));
    BOOST_CHECK(!old_project.matchesExceptPlace(first));
}

BOOST_AUTO_TEST_CASE(page_without_midtones_keeps_negative_chroma)
{
    QDomDocument doc;
    OutputImageParams params(doc.createElement("image"));
    params.setGrayscaleDetection(-1.0, false);
    QDomElement const el(params.toXml(doc, "image"));
    OutputImageParams const loaded(el);

    BOOST_CHECK(!el.hasAttribute("grayscaleChroma"));
    BOOST_CHECK(loaded.grayscaleMeasured());
    BOOST_CHECK(!loaded.grayscaleDetected());
    BOOST_CHECK_LT(loaded.grayscaleChroma(), 0.0);
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace tests

} // namespace output
