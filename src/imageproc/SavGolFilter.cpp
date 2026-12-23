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
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "BlockCache.h"
#include "SavGolFilter.h"
#include "SavGolKernel.h"
#include "Grayscale.h"
#include "AlignedArray.h"
#include <QImage>
#include <QSize>
#include <QPoint>
#include <QtGlobal>
#include <stdexcept>
#include <new>
#include <vector>
#include <stddef.h>
#ifdef _OPENMP
#include <omp.h>
#endif
#include <stdint.h>
#include <assert.h>

namespace imageproc
{

namespace
{

int calcNumTerms(int const hor_degree, int const vert_degree)
{
    return (hor_degree + 1) * (vert_degree + 1);
}

class Kernel : public SavGolKernel
{
public:
    Kernel(QSize const& size, QPoint const& origin,
           int hor_degree, int vert_degree)
        : SavGolKernel(size, origin, hor_degree, vert_degree) {}

    void convolve(
        uint8_t* dst, uint8_t const* src_top_left,
        int src_bpl) const;
};

inline void
Kernel::convolve(uint8_t* dst, uint8_t const* src_top_left, int src_bpl) const
{
    uint8_t const* p_src = src_top_left;
    float const* p_kernel = data();
    float sum = 0.5; // For rounding purposes.

    int const w = width();
    int const h = height();

    for (int y = 0; y < h; ++y, p_src += src_bpl) {
        for (int x = 0; x < w; ++x) {
            sum += p_src[x] * *p_kernel;
            ++p_kernel;
        }
    }

    int const val = static_cast<int>(sum);
    *dst = static_cast<uint8_t>(qBound(0, val, 255));
}

// Two fixed blocks of 8 let GCC at -O2 keep the sums in four registers.
int const kHalfBlock = 8;

// Each output adds its terms in the same order as a serial loop, so the result does not change.
template<typename T>
void weightedSums(
    float* out, int n, T const* src, ptrdiff_t step,
    float const* k, int nk, float init)
{
    int i = 0;
    for (; i + 2 * kHalfBlock <= n; i += 2 * kHalfBlock) {
        float lo[kHalfBlock];
        float hi[kHalfBlock];
        for (int b = 0; b < kHalfBlock; ++b) {
            lo[b] = init;
            hi[b] = init;
        }
        T const* p = src + i;
        for (int j = 0; j < nk; ++j, p += step) {
            float const kj = k[j];
            for (int b = 0; b < kHalfBlock; ++b) {
                lo[b] += p[b] * kj;
            }
            for (int b = 0; b < kHalfBlock; ++b) {
                hi[b] += p[kHalfBlock + b] * kj;
            }
        }
        for (int b = 0; b < kHalfBlock; ++b) {
            out[i + b] = lo[b];
            out[i + kHalfBlock + b] = hi[b];
        }
    }
    for (; i < n; ++i) {
        float sum = init;
        T const* p = src + i;
        for (int j = 0; j < nk; ++j, p += step) {
            sum += p[0] * k[j];
        }
        out[i] = sum;
    }
}

void storeClamped(uint8_t* dst, float const* sums, int n)
{
    for (int i = 0; i < n; ++i) {
        int const val = static_cast<int>(sums[i]);
        dst[i] = static_cast<uint8_t>(qBound(0, val, 255));
    }
}

// Same sums as Kernel::convolve for n neighbour outputs, in the same order of additions.
void convolveRun(
    uint8_t* dst, int n, uint8_t const* src_top_left, int src_bpl,
    SavGolKernel const& kernel, float* sums)
{
    int const w = kernel.width();
    int const h = kernel.height();
    float const* k = kernel.data();
    for (int i = 0; i < n; ++i) {
        sums[i] = 0.5f;
    }
    for (int y = 0; y < h; ++y) {
        uint8_t const* p_src = src_top_left + y * src_bpl;
        for (int x = 0; x < w; ++x) {
            float const kx = k[y * w + x];
            uint8_t const* p = p_src + x;
            for (int i = 0; i < n; ++i) {
                sums[i] += p[i] * kx;
            }
        }
    }
    storeClamped(dst, sums, n);
}

float* threadBuffer(std::vector<float>& buffers, int const width)
{
#ifdef _OPENMP
    return buffers.data() + static_cast<size_t>(width) * omp_get_thread_num();
#else
    return buffers.data();
#endif
}

QImage savGolFilterGrayToGray(
    QImage const& src, QSize const& window_size,
    int const hor_degree, int const vert_degree)
{
    int const width = src.width();
    int const height = src.height();

    // Kernel width and height.
    int const kw = window_size.width();
    int const kh = window_size.height();

    if (kw > width || kh > height) {
        return src;
    }

    /*
     * Consider a 5x5 kernel:
     * |x|x|T|x|x|
     * |x|x|T|x|x|
     * |L|L|C|R|R|
     * |x|x|B|x|x|
     * |x|x|B|x|x|
     */

    // Co-ordinates of the central point (C) of the kernel.
    QPoint const k_center(kw / 2, kh / 2);

    // Origin is the current hot spot of the kernel.
    // Normally it's at k_center, but sometimes we move
    // it to other locations to avoid parts of the kernel
    // from going outside of the image area.
    QPoint k_origin;

    // Length of the top segment (T) of the kernel.
    int const k_top = k_center.y();

    // Length of the bottom segment (B) of the kernel.
    int const k_bottom = kh - k_top - 1;

    // Length of the left segment (L) of the kernel.
    int const k_left = k_center.x();

    // Length of the right segment (R) of the kernel.
    int const k_right = kw - k_left - 1;

    uint8_t const* const src_data = src.bits();
    int const src_bpl = src.bytesPerLine();

    QImage dst(block_cache::createImage(width, height, QImage::Format_Indexed8));
    dst.setColorTable(createGrayscalePalette());
    if (width > 0 && height > 0 && dst.isNull()) {
        throw std::bad_alloc();
    }

    uint8_t* const dst_data = dst.bits();
    int const dst_bpl = dst.bytesPerLine();

    // The border loops stay serial, because all their iterations change the same kernel and k_origin.

    // Top-left corner.
    uint8_t const* src_line = src_data;
    Kernel kernel(window_size, QPoint(0, 0), hor_degree, vert_degree);
    for (int y = 0; y < k_top; ++y) {
        uint8_t* dst_line = dst_data + y * dst_bpl;
        k_origin.setY(y);
        for (int x = 0; x < k_left; ++x) {
            k_origin.setX(x);
            kernel.recalcForOrigin(k_origin);
            kernel.convolve(dst_line + x, src_line, src_bpl);
        }
    }

    std::vector<float> edge_sums(width);

    // Top area between two corners.
    k_origin.setX(k_center.x());
    src_line = src_data - k_left;
    for (int y = 0; y < k_top; ++y) {
        uint8_t* dst_line = dst_data + y * dst_bpl;
        k_origin.setY(y);
        kernel.recalcForOrigin(k_origin);
        convolveRun(dst_line + k_left, width - k_right - k_left, src_line + k_left, src_bpl, kernel, edge_sums.data());
    }

    // Top-right corner.
    k_origin.setY(0);
    src_line = src_data + width - kw;
    for (int y = 0; y < k_top; ++y) {
        uint8_t* dst_line = dst_data + y * dst_bpl;
        k_origin.setY(y);
        k_origin.setX(k_center.x() + 1);
        for (int x = width - k_right; x < width; ++x) {
            kernel.recalcForOrigin(k_origin);
            kernel.convolve(dst_line + x, src_line, src_bpl);
            k_origin.rx() += 1;
        }
    }

    // Central area.
#if 0
    // Simple but slow implementation.
    kernel.recalcForOrigin(k_center);
    src_line = src_data - k_left;
    dst_line = dst_data + dst_bpl * k_top;
    for (int y = k_top; y < height - k_bottom; ++y) {
        for (int x = k_left; x < width - k_right; ++x) {
            kernel.convolve(dst_line + x, src_line + x, src_bpl);
        }
        src_line += src_bpl;
        dst_line += dst_bpl;
    }
#else
    // Take advantage of Savitzky-Golay filter being separable.
    SavGolKernel const hor_kernel(
        QSize(window_size.width(), 1),
        QPoint(k_center.x(), 0), hor_degree, 0
    );
    SavGolKernel const vert_kernel(
        QSize(1, window_size.height()),
        QPoint(0, k_center.y()), 0, vert_degree
    );

    int const shift = kw - 1;

    // Allocate a 16-byte aligned temporary storage.
    // That may help the compiler to emit efficient SSE code.
    int const temp_stride = (width - shift + 3) & ~3;
    AlignedArray<float, 4> temp_array(static_cast<size_t>(temp_stride) * height);

    int const temp_width = width - shift;
    float const* const hor_k = hor_kernel.data();
    float const* const vert_k = vert_kernel.data();

#ifdef _OPENMP
    int const num_buffers = omp_get_max_threads();
#else
    int const num_buffers = 1;
#endif
    // Allocate the buffers here, because a bad_alloc in a parallel region ends the program.
    std::vector<float> thread_buffers(static_cast<size_t>(width) * num_buffers);

    // Horizontal pass.
    #pragma omp parallel
    {
        // The loop converts each source pixel to float once, not once for each kernel tap.
        float* const line = threadBuffer(thread_buffers, width);
        #pragma omp for schedule(static)
        for (int y = 0; y < height; ++y) {
            uint8_t const* src = src_data + y * src_bpl;
            for (int x = 0; x < width; ++x) {
                line[x] = src[x];
            }
            weightedSums(temp_array.data() + y * temp_stride, temp_width, line, 1, hor_k, kw, 0.0f);
        }
    }

    // Vertical pass.
    #pragma omp parallel
    {
        float* const sums = threadBuffer(thread_buffers, width);
        #pragma omp for schedule(static)
        for (int y = k_top; y < height - k_bottom; ++y) {
            float const* tmp = temp_array.data() + (y - k_top) * temp_stride;
            weightedSums(sums, temp_width, tmp, temp_stride, vert_k, kh, 0.0f);
            storeClamped(dst_data + y * dst_bpl + k_left, sums, temp_width);
        }
    }
#endif

    // Left area between two corners.
    k_origin.setY(k_center.y() + 1);
    for (int x = 0; x < k_left; ++x) {
        k_origin.setX(x);
        uint8_t const* src_line = src_data;
        uint8_t* dst_line = dst_data + dst_bpl * k_top;

        kernel.recalcForOrigin(k_origin);
        for (int y = k_top; y < height - k_bottom; ++y) {
            kernel.convolve(dst_line + x, src_line, src_bpl);
            src_line += src_bpl;
            dst_line += dst_bpl;
        }
    }

    // Right area between two corners.
    k_origin.setY(k_center.y());
    for (int x = width - k_right; x < width; ++x) {
        k_origin.setX(k_center.x() + x - (width - k_right - 1));
        uint8_t const* src_line = src_data + width - kw;
        uint8_t* dst_line = dst_data + dst_bpl * k_top;

        kernel.recalcForOrigin(k_origin);
        for (int y = k_top; y < height - k_bottom; ++y) {
            kernel.convolve(dst_line + x, src_line, src_bpl);
            src_line += src_bpl;
            dst_line += dst_bpl;
        }
    }

    // Bottom-left corner.
//  k_origin.setY(k_center.y() + 1);
    src_line = src_data + src_bpl * (height - kh);
    for (int y = height - k_bottom; y < height; ++y) {
        k_origin.setY(k_center.y() + y - (height - k_bottom - 1));
        uint8_t* dst_line = dst_data + dst_bpl * (height - k_bottom) + (y - height + k_bottom) * dst_bpl;
        for (int x = 0; x < k_left; ++x) {
            k_origin.setX(x);
            kernel.recalcForOrigin(k_origin);
            kernel.convolve(dst_line + x, src_line, src_bpl);
        }
    }

    // Bottom area between two corners.
    k_origin.setX(k_center.x());
    src_line = src_data + src_bpl * (height - kh) - k_left;
    for (int y = height - k_bottom; y < height; ++y) {
        k_origin.setY(k_center.y() + y - (height - k_bottom - 1));
        uint8_t* dst_line = dst_data + dst_bpl * (height - k_bottom) + (y - height + k_bottom) * dst_bpl;
        kernel.recalcForOrigin(k_origin);
        convolveRun(dst_line + k_left, width - k_right - k_left, src_line + k_left, src_bpl, kernel, edge_sums.data());
    }

    // Bottom-right corner.
    src_line = src_data + src_bpl * (height - kh) + (width - kw);
    for (int y = height - k_bottom; y < height; ++y) {
        k_origin.setY(k_center.y() + y - (height - k_bottom - 1));
        uint8_t* dst_line = dst_data + dst_bpl * (height - k_bottom) + (y - height + k_bottom) * dst_bpl;
        for (int x = width - k_right; x < width; ++x) {
            k_origin.setX(k_center.x() + x - (width - k_right - 1));
            kernel.recalcForOrigin(k_origin);
            kernel.convolve(dst_line + x, src_line, src_bpl);
        }
    }

    return dst;
}

} // anonymous namespace

QImage savGolFilter(
    QImage const& src, QSize const& window_size,
    int const hor_degree, int const vert_degree)
{
    if (hor_degree < 0 || vert_degree < 0) {
        throw std::invalid_argument("savGolFilter: invalid polynomial degree");
    }
    if (window_size.isEmpty()) {
        throw std::invalid_argument("savGolFilter: invalid window size");
    }

    if (calcNumTerms(hor_degree, vert_degree)
            > window_size.width() * window_size.height()) {
        throw std::invalid_argument(
            "savGolFilter: order is too big for that window");
    }

    return savGolFilterGrayToGray(
               toGrayscale(src), window_size, hor_degree, vert_degree
           );
}

} // namespace imageproc
