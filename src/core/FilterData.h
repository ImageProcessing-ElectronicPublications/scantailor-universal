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

#ifndef FILTERDATA_H_
#define FILTERDATA_H_

#include "imageproc/BinaryThreshold.h"
#include "imageproc/GrayImage.h"
#include "ImageTransformation.h"
#include <QImage>
#include <functional>
#include <memory>
#include <stdint.h>

class Dpm;

class FilterData
{
    // Member-wise copying is OK.
public:
    FilterData(QString const & filename, QImage const& image);

    // The function loads the image at the first use, because a page that is already done does not need its pixels.
    FilterData(QString const& filename, QSize const& size, Dpm const& dpm, std::function<QImage()> const& load_image);

    FilterData(FilterData const& other, ImageTransformation const& xform);

    imageproc::BinaryThreshold bwThreshold() const;

    ImageTransformation const& xform() const
    {
        return m_xform;
    }

    QString origImageFilename() const
    {
        return m_origImageFilename;
    }

    QImage const& origImage() const;

    // This does not load the image.
    QSize origImageSize() const
    {
        return m_origImageSize;
    }

    imageproc::GrayImage const& grayImage() const;

    // The memory for the images with the gray image, or 0 when the image is not loaded.
    uint64_t loadedBytes() const;

    bool isBlackOnWhite() const
    {
        return m_blackOnWhite;
    }

    void setBlackOnWhite(bool black_on_white)
    {
        m_blackOnWhite = black_on_white;
    }

    imageproc::BinaryThreshold bwThresholdBlackOnWhite() const;

    imageproc::GrayImage grayImageBlackOnWhite() const;

    // Returns a copy with inverted images, so that light content on a dark background becomes dark content on a light background.
    FilterData inverted() const;

    // Returns a copy where the original image is the grayscale image, so that a color tint does not reach the output.
    FilterData grayscaled() const;
private:
    class Images;

    QString m_origImageFilename;
    QSize m_origImageSize;
    // The copies of this object for the different stages share the images.
    std::shared_ptr<Images> m_ptrImages;
    ImageTransformation m_xform;
    bool m_blackOnWhite;
};

#endif
