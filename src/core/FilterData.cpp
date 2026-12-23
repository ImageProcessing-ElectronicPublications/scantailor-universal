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

#include "FilterData.h"
#include "Dpm.h"
#include "Dpi.h"
#include "imageproc/Grayscale.h"
#include <mutex>

using namespace imageproc;

// The lock is recursive, because the threshold needs the gray image, and the gray image needs the original image.
class FilterData::Images
{
public:
    explicit Images(std::function<QImage()> const& load_image)
        :   m_loadImage(load_image),
            m_haveThreshold(false),
            m_bwThreshold(0)
    {
    }

    explicit Images(QImage const& orig_image, GrayImage const& gray_image = GrayImage())
        :   m_origImage(orig_image),
            m_grayImage(gray_image),
            m_haveThreshold(false),
            m_bwThreshold(0)
    {
    }

    QImage const& origImage()
    {
        std::lock_guard<std::recursive_mutex> const lock(m_mutex);
        if (m_loadImage) {
            m_origImage = m_loadImage();
            m_loadImage = nullptr;
        }
        return m_origImage;
    }

    GrayImage const& grayImage()
    {
        std::lock_guard<std::recursive_mutex> const lock(m_mutex);
        if (m_grayImage.isNull()) {
            m_grayImage = GrayImage(toGrayscale(origImage()));
        }
        return m_grayImage;
    }

    uint64_t loadedBytes()
    {
        std::lock_guard<std::recursive_mutex> const lock(m_mutex);
        if (m_loadImage || m_origImage.isNull()) {
            return 0;
        }
        uint64_t const orig_bytes = static_cast<uint64_t>(m_origImage.bytesPerLine()) * m_origImage.height();
        if (m_origImage.format() == QImage::Format_Indexed8 && m_origImage.colorCount() == 256 && m_origImage.isGrayscale()) {
            // The gray image shares the memory of such an original.
            return orig_bytes;
        }
        // A stage can make the gray image later, so its memory counts now.
        return orig_bytes + static_cast<uint64_t>(m_origImage.width()) * m_origImage.height();
    }

    BinaryThreshold bwThreshold()
    {
        std::lock_guard<std::recursive_mutex> const lock(m_mutex);
        if (!m_haveThreshold) {
            setBwThreshold(BinaryThreshold::otsuThreshold(grayImage()));
        }
        return m_bwThreshold;
    }

    void setBwThreshold(BinaryThreshold const threshold)
    {
        m_bwThreshold = threshold;
        m_haveThreshold = true;
    }
private:
    std::recursive_mutex m_mutex;
    std::function<QImage()> m_loadImage;
    QImage m_origImage;
    GrayImage m_grayImage;
    bool m_haveThreshold;
    BinaryThreshold m_bwThreshold;
};

FilterData::FilterData(QString const& filename, QImage const& image)
    :   m_origImageFilename(filename),
        m_origImageSize(image.size()),
        m_ptrImages(std::make_shared<Images>(image)),
        m_xform(image.rect(), Dpm(image)),
        m_blackOnWhite(true)
{
}

FilterData::FilterData(
    QString const& filename, QSize const& size, Dpm const& dpm, std::function<QImage()> const& load_image)
    :   m_origImageFilename(filename),
        m_origImageSize(size),
        m_ptrImages(std::make_shared<Images>(load_image)),
        m_xform(QRect(QPoint(0, 0), size), dpm),
        m_blackOnWhite(true)
{
}

FilterData::FilterData(FilterData const& other, ImageTransformation const& xform)
    :   m_origImageFilename(other.m_origImageFilename),
        m_origImageSize(other.m_origImageSize),
        m_ptrImages(other.m_ptrImages),
        m_xform(xform),
        m_blackOnWhite(other.m_blackOnWhite)
{
}

QImage const&
FilterData::origImage() const
{
    return m_ptrImages->origImage();
}

GrayImage const&
FilterData::grayImage() const
{
    return m_ptrImages->grayImage();
}

uint64_t
FilterData::loadedBytes() const
{
    return m_ptrImages->loadedBytes();
}

BinaryThreshold
FilterData::bwThreshold() const
{
    return m_ptrImages->bwThreshold();
}

static GrayImage invertGray(GrayImage const& src)
{
    GrayImage dst(src);
    int const width = dst.width();
    int const height = dst.height();
    int const stride = dst.stride();
    uint8_t* line = dst.data();
    for (int y = 0; y < height; ++y, line += stride) {
        for (int x = 0; x < width; ++x) {
            line[x] = static_cast<uint8_t>(255 - line[x]);
        }
    }
    return dst;
}

static QImage invertImage(QImage const& src)
{
    QImage dst(src);
    if (dst.format() == QImage::Format_Indexed8 && dst.colorTable() != createGrayscalePalette()) {
        // Inversion of the palette indices is correct only for the standard grayscale palette.
        dst = dst.convertToFormat(dst.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    }
    dst.invertPixels();
    return dst;
}

BinaryThreshold
FilterData::bwThresholdBlackOnWhite() const
{
    return m_blackOnWhite ? bwThreshold() : BinaryThreshold(256 - int(bwThreshold()));
}

GrayImage
FilterData::grayImageBlackOnWhite() const
{
    return m_blackOnWhite ? grayImage() : invertGray(grayImage());
}

FilterData
FilterData::inverted() const
{
    FilterData data(*this);
    data.m_ptrImages = std::make_shared<Images>(invertImage(origImage()), invertGray(grayImage()));
    data.m_ptrImages->setBwThreshold(BinaryThreshold(256 - int(bwThreshold())));
    data.m_blackOnWhite = !m_blackOnWhite;
    return data;
}

FilterData
FilterData::grayscaled() const
{
    FilterData data(*this);
    data.m_ptrImages = std::make_shared<Images>(grayImage().toQImage(), grayImage());
    data.m_ptrImages->setBwThreshold(bwThreshold());
    return data;
}
