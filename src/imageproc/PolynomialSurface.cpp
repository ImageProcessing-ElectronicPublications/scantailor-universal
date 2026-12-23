/*
    Scan Tailor - Interactive post-processing tool for scanned pages.
    Copyright (C)  Joseph Artsimovich <joseph.artsimovich@gmail.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>
*/

#include "PolynomialSurface.h"
#include "AlignedArray.h"
#include "BinaryImage.h"
#include "GrayImage.h"
#include "Grayscale.h"
#include "BitOps.h"
#include <QDebug>
#include "MatT.h"
#include "VecT.h"
#include "MatrixCalc.h"
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <assert.h>

namespace imageproc
{

namespace
{

int const kBlock = 4;

unsigned char toPixel(float const sum)
{
    int const isum = (int)(sum * 255.0 + 0.5f);
    return isum <= 0 ? 0 : (isum >= 255 ? 255 : (unsigned char) isum);
}

// The block loop and the loop for the last pixels add the terms in the same order, so all pixels get the same rounding.
void renderRow(
    unsigned char* out, int const width, float const* coeffs, int const num_rows,
    float const* powers, int const num_powers)
{
    int x = 0;
    for (; x + 2 * kBlock <= width; x += 2 * kBlock) {
        float lo[kBlock];
        float hi[kBlock];
        for (int b = 0; b < kBlock; ++b) {
            lo[b] = 0;
            hi[b] = 0;
        }
        float const* c = coeffs;
        for (int i = 0; i < num_rows; ++i) {
            float const* p = powers + x;
            for (int j = 0; j < num_powers; ++j, ++c, p += width) {
                float const cj = *c;
                for (int b = 0; b < kBlock; ++b) {
                    lo[b] += p[b] * cj;
                }
                for (int b = 0; b < kBlock; ++b) {
                    hi[b] += p[kBlock + b] * cj;
                }
            }
        }
        for (int b = 0; b < kBlock; ++b) {
            out[x + b] = toPixel(lo[b]);
            out[x + kBlock + b] = toPixel(hi[b]);
        }
    }
    for (; x < width; ++x) {
        float sum = 0;
        float const* c = coeffs;
        for (int i = 0; i < num_rows; ++i) {
            float const* p = powers + x;
            for (int j = 0; j < num_powers; ++j, ++c, p += width) {
                sum += *p * *c;
            }
        }
        out[x] = toPixel(sum);
    }
}

} // anonymous namespace

PolynomialSurface::PolynomialSurface(
    int const hor_degree, int const vert_degree, GrayImage const& src)
    :   m_horDegree(hor_degree),
        m_vertDegree(vert_degree)
{
    // Note: m_horDegree and m_vertDegree may still change!

    if (hor_degree < 0) {
        throw std::invalid_argument("PolynomialSurface: horizontal degree is invalid");
    }
    if (vert_degree < 0) {
        throw std::invalid_argument("PolynomialSurface: vertical degree is invalid");
    }

    int const num_data_points = src.width() * src.height();
    if (num_data_points == 0) {
        m_horDegree = 0;
        m_vertDegree = 0;
        VecT<double>(1, 0.0).swap(m_coeffs);
        return;
    }

    maybeReduceDegrees(num_data_points);

    int const num_terms = calcNumTerms();
    VecT<double>(num_terms, 0.0).swap(m_coeffs);

    // The least squares equation is A^T*A*x = A^T*b
    // We will be building A^T*A and A^T*b incrementally.
    // This allows us not to build matrix A at all.
    MatT<double> AtA(num_terms, num_terms);
    VecT<double> Atb(num_terms);
    prepareDataForLeastSquares(src, AtA, Atb, m_horDegree, m_vertDegree);

    fixSquareMatrixRankDeficiency(AtA);

    try {
        DynamicMatrixCalc<double> mc;
        mc(AtA).solve(mc(Atb)).write(m_coeffs.data());
    } catch (std::runtime_error const&) {}
}

PolynomialSurface::PolynomialSurface(
    int const hor_degree, int const vert_degree,
    GrayImage const& src, BinaryImage const& mask)
    :   m_horDegree(hor_degree),
        m_vertDegree(vert_degree)
{
    // Note: m_horDegree and m_vertDegree may still change!

    if (hor_degree < 0) {
        throw std::invalid_argument("PolynomialSurface: horizontal degree is invalid");
    }
    if (vert_degree < 0) {
        throw std::invalid_argument("PolynomialSurface: vertical degree is invalid");
    }
    if (src.size() != mask.size()) {
        throw std::invalid_argument("PolynomialSurface: image and mask have different sizes");
    }

    int const num_data_points = mask.countBlackPixels();
    if (num_data_points == 0) {
        m_horDegree = 0;
        m_vertDegree = 0;
        VecT<double>(1, 0.0).swap(m_coeffs);
        return;
    }

    maybeReduceDegrees(num_data_points);

    int const num_terms = calcNumTerms();
    VecT<double>(num_terms, 0.0).swap(m_coeffs);

    // The least squares equation is A^T*A*x = A^T*b
    // We will be building A^T*A and A^T*b incrementally.
    // This allows us not to build matrix A at all.
    MatT<double> AtA(num_terms, num_terms);
    VecT<double> Atb(num_terms);
    prepareDataForLeastSquares(src, mask, AtA, Atb, m_horDegree, m_vertDegree);

    fixSquareMatrixRankDeficiency(AtA);

    try {
        DynamicMatrixCalc<double> mc;
        mc(AtA).solve(mc(Atb)).write(m_coeffs.data());
    } catch (std::runtime_error const&) {}
}

GrayImage
PolynomialSurface::render(QSize const& size) const
{
    if (size.isEmpty()) {
        return GrayImage();
    }

    GrayImage image(size);
    int const width = size.width();
    int const height = size.height();
    int const bpl = image.stride();
    int const num_coeffs = m_coeffs.size();

    // Pretend that both x and y positions of pixels
    // lie in range of [0, 1].
    double const xscale = calcScale(width);
    double const yscale = calcScale(height);

    AlignedArray<float, 4> vert_matrix(static_cast<size_t>(num_coeffs) * height);
    float* out = &vert_matrix[0];
    for (int y = 0; y < height; ++y) {
        double const y_adjusted = y * yscale;
        double pow = 1.0;
        int pos = 0;
        for (int i = 0; i <= m_vertDegree; ++i) {
            for (int j = 0; j <= m_horDegree; ++j, ++pos, ++out) {
                *out = static_cast<float>(m_coeffs[pos] * pow);
            }
            pow *= y_adjusted;
        }
    }

    int const num_powers = m_horDegree + 1;
    std::vector<float> powers(static_cast<size_t>(num_powers) * width);
    for (int x = 0; x < width; ++x) {
        double const x_adjusted = x * xscale;
        double pow = 1.0;
        for (int j = 0; j < num_powers; ++j) {
            powers[static_cast<size_t>(j) * width + x] = static_cast<float>(pow);
            pow *= x_adjusted;
        }
    }

    unsigned char* image_data = image.data(); // never call .data() inside omp

    #pragma omp parallel for schedule(static)
    for (int y = 0; y < height; ++y) {
        renderRow(
            image_data + y * bpl, width, &vert_matrix[0] + static_cast<size_t>(y) * num_coeffs,
            m_vertDegree + 1, powers.data(), num_powers
        );
    }

    return image;
}

void
PolynomialSurface::maybeReduceDegrees(int const num_data_points)
{
    assert(num_data_points > 0);

    while (num_data_points < calcNumTerms()) {
        if (m_horDegree > m_vertDegree) {
            --m_horDegree;
        } else {
            --m_vertDegree;
        }
    }
}

int
PolynomialSurface::calcNumTerms() const
{
    return (m_horDegree + 1) * (m_vertDegree + 1);
}

double
PolynomialSurface::calcScale(int const dimension)
{
    if (dimension <= 1) {
        return 0.0;
    } else {
        return 1.0 / (dimension - 1);
    }
}

void PolynomialSurface::prepareDataForLeastSquares(
    GrayImage const& image, MatT<double>& AtA, VecT<double>& Atb,
    int const h_degree, int const v_degree)
{
    BinaryImage const all_pixels(image.size(), BLACK);
    prepareDataForLeastSquares(image, all_pixels, AtA, Atb, h_degree, v_degree);
}

void PolynomialSurface::prepareDataForLeastSquares(
    GrayImage const& image, BinaryImage const& mask,
    MatT<double>& AtA, VecT<double>& Atb,
    int const h_degree, int const v_degree)
{
    int const width = image.width();
    int const height = image.height();

    uint8_t const* image_line = image.data();
    int const image_stride = image.stride();

    uint32_t const* mask_line = mask.data();
    int const mask_stride = mask.wordsPerLine();

    // Pretend that both x and y positions of pixels
    // lie in range of [0, 1].
    double const xscale = calcScale(width);
    double const yscale = calcScale(height);

    // To force data samples into [0, 1] range.
    double const data_scale = 1.0 / 255.0;

    // A product of two terms is x^a * y^b, so the sums need only the powers up to the double degree.
    int const num_x_powers = 2 * h_degree + 1;
    int const num_y_powers = 2 * v_degree + 1;

    std::vector<double> x_powers(static_cast<size_t>(num_x_powers) * width);
    for (int x = 0; x < width; ++x) {
        double const x_adjusted = xscale * x;
        double x_power = 1.0;
        for (int i = 0; i < num_x_powers; ++i) {
            x_powers[static_cast<size_t>(x) * num_x_powers + i] = x_power;
            x_power *= x_adjusted;
        }
    }

    std::vector<double> sums(static_cast<size_t>(num_x_powers) * num_y_powers, 0.0);
    std::vector<double> data_sums(static_cast<size_t>(h_degree + 1) * (v_degree + 1), 0.0);
    std::vector<double> row_sums(num_x_powers);
    std::vector<double> row_data_sums(h_degree + 1);

    uint32_t const msb = uint32_t(1) << 31;
    for (int y = 0; y < height; ++y, image_line += image_stride, mask_line += mask_stride) {
        std::fill(row_sums.begin(), row_sums.end(), 0.0);
        std::fill(row_data_sums.begin(), row_data_sums.end(), 0.0);

        for (int x = 0; x < width; ++x) {
            if (!(mask_line[x >> 5] & (msb >> (x & 31)))) {
                continue;
            }
            double const data_point = data_scale * image_line[x];
            double const* const powers = &x_powers[static_cast<size_t>(x) * num_x_powers];
            for (int i = 0; i < num_x_powers; ++i) {
                row_sums[i] += powers[i];
            }
            for (int i = 0; i <= h_degree; ++i) {
                row_data_sums[i] += powers[i] * data_point;
            }
        }

        double const y_adjusted = yscale * y;
        double y_power = 1.0;
        for (int i = 0; i < num_y_powers; ++i) {
            for (int j = 0; j < num_x_powers; ++j) {
                sums[static_cast<size_t>(i) * num_x_powers + j] += y_power * row_sums[j];
            }
            if (i <= v_degree) {
                for (int j = 0; j <= h_degree; ++j) {
                    data_sums[static_cast<size_t>(i) * (h_degree + 1) + j] += y_power * row_data_sums[j];
                }
            }
            y_power *= y_adjusted;
        }
    }

    double* p_AtA = AtA.data();
    double* p_Atb = Atb.data();
    int const num_terms = Atb.size();
    for (int i = 0; i < num_terms; ++i) {
        int const i_y = i / (h_degree + 1);
        int const i_x = i % (h_degree + 1);
        p_Atb[i] += data_sums[i];
        for (int j = 0; j < num_terms; ++j, ++p_AtA) {
            int const j_y = j / (h_degree + 1);
            int const j_x = j % (h_degree + 1);
            *p_AtA += sums[static_cast<size_t>(i_y + j_y) * num_x_powers + i_x + j_x];
        }
    }
}

void
PolynomialSurface::fixSquareMatrixRankDeficiency(MatT<double>& mat)
{
    assert(mat.cols() == mat.rows());

    int const dim = mat.cols();
    for (int i = 0; i < dim; ++i) {
        mat(i, i) += 1e-5; // Add a small value to the diagonal.
    }
}

} // namespace imagproc
