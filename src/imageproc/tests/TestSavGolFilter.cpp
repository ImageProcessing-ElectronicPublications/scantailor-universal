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

#include "SavGolFilter.h"
#include "SavGolKernel.h"
#include "Grayscale.h"
#include "Utils.h"
#include <QImage>
#include <QSize>
#include <QPoint>
#include <QtGlobal>
#include <vector>
#include <algorithm>
#include <cstdlib>
#ifndef Q_MOC_RUN
#include <boost/test/unit_test.hpp>
#endif
#include <stdlib.h>
#include <stdint.h>

namespace imageproc
{

namespace tests
{

using namespace utils;

BOOST_AUTO_TEST_SUITE(SavGolFilterTestSuite);

namespace
{

QImage randomGray(int const w, int const h)
{
    QImage gray(w, h, QImage::Format_Indexed8);
    gray.setColorTable(createGrayscalePalette());
    for (int y = 0; y < h; ++y) {
        uint8_t* line = gray.scanLine(y);
        for (int x = 0; x < w; ++x) {
            line[x] = static_cast<uint8_t>(rand() & 0xff);
        }
    }
    return gray;
}

// A pixel by pixel copy of the serial algorithm, with the same order of float additions for each output.
QImage referenceSavGol(QImage const& src, QSize const& win, int const hd, int const vd)
{
    int const w = src.width();
    int const h = src.height();
    int const kw = win.width();
    int const kh = win.height();
    int const k_left = kw / 2;
    int const k_top = kh / 2;
    int const k_right = kw - k_left - 1;
    int const k_bottom = kh - k_top - 1;
    SavGolKernel const hor(QSize(kw, 1), QPoint(k_left, 0), hd, 0);
    SavGolKernel const vert(QSize(1, kh), QPoint(0, k_top), 0, vd);
    SavGolKernel full(win, QPoint(0, 0), hd, vd);

    QImage dst(w, h, QImage::Format_Indexed8);
    dst.setColorTable(createGrayscalePalette());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int const ox = x < k_left ? x : (x >= w - k_right ? x - (w - kw) : k_left);
            int oy = y < k_top ? y : (y >= h - k_bottom ? y - (h - kh) : k_top);
            float sum = 0.0f;
            if (ox == k_left && oy == k_top && x >= k_left && x < w - k_right) {
                for (int j = 0; j < kh; ++j) {
                    uint8_t const* line = src.constScanLine(y - k_top + j) + x - k_left;
                    float hsum = 0.0f;
                    for (int i = 0; i < kw; ++i) {
                        hsum += line[i] * hor[i];
                    }
                    sum += hsum * vert[j];
                }
            } else {
                // On the left side, the filter moves the origin down by one row, so the copy does too.
                if (x < k_left && y >= k_top && y < h - k_bottom) {
                    oy = k_top + 1;
                }
                full.recalcForOrigin(QPoint(ox, oy));
                int const left = x < k_left ? 0 : (x >= w - k_right ? w - kw : x - k_left);
                int const top = y < k_top ? 0 : (y >= h - k_bottom ? h - kh : y - k_top);
                sum = 0.5f;
                for (int j = 0; j < kh; ++j) {
                    uint8_t const* line = src.constScanLine(top + j) + left;
                    for (int i = 0; i < kw; ++i) {
                        sum += line[i] * full[j * kw + i];
                    }
                }
            }
            int const val = static_cast<int>(sum);
            dst.scanLine(y)[x] = static_cast<uint8_t>(qBound(0, val, 255));
        }
    }
    return dst;
}

int maxPixelDifference(QImage const& a, QImage const& b)
{
    int max_diff = 0;
    for (int y = 0; y < a.height(); ++y) {
        uint8_t const* la = a.constScanLine(y);
        uint8_t const* lb = b.constScanLine(y);
        for (int x = 0; x < a.width(); ++x) {
            max_diff = std::max(max_diff, std::abs(la[x] - lb[x]));
        }
    }
    return max_diff;
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(test_result_matches_serial_reference)
{
    struct Case {
        int w, h, kw, kh, hd, vd;
    };
    Case const cases[] = {
        {301, 203, 11, 11, 4, 4}, {37, 29, 11, 11, 4, 4}, {64, 40, 7, 7, 4, 4},
        {53, 61, 5, 5, 3, 3}, {90, 33, 11, 11, 2, 2}, {45, 38, 7, 5, 2, 3}
    };
    for (Case const& c : cases) {
        QImage const gray(randomGray(c.w, c.h));
        QSize const win(c.kw, c.kh);
        QImage const result(savGolFilter(gray, win, c.hd, c.vd));
        QImage const expected(referenceSavGol(gray, win, c.hd, c.vd));
        BOOST_REQUIRE(result.size() == expected.size());
        // With -ffast-math, a compiler can contract or reorder the float operations, so the test accepts a difference of one grey level.
        BOOST_REQUIRE(maxPixelDifference(result, expected) <= 1);
    }
}

BOOST_AUTO_TEST_CASE(test_result_does_not_depend_on_threads)
{
    int const w = 301;
    int const h = 203;
    QImage gray(w, h, QImage::Format_Indexed8);
    gray.setColorTable(createGrayscalePalette());
    for (int y = 0; y < h; ++y) {
        uint8_t* line = gray.scanLine(y);
        for (int x = 0; x < w; ++x) {
            line[x] = static_cast<uint8_t>(rand() & 0xff);
        }
    }

    OmpThreadsGuard threads;
    threads.set(1);
    QImage const expected(savGolFilter(gray, QSize(11, 11), 4, 4));
    threads.set(8);
    for (int run = 0; run < 10; ++run) {
        BOOST_REQUIRE(savGolFilter(gray, QSize(11, 11), 4, 4) == expected);
    }
}

BOOST_AUTO_TEST_SUITE_END();

} // namespace tests

} // namespace imageproc
