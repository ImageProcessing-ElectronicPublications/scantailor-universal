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

#ifndef OUTPUT_OUTPUT_IMAGE_PARAMS_H_
#define OUTPUT_OUTPUT_IMAGE_PARAMS_H_

#include "Dpi.h"
#include "ColorParams.h"
#include "Params.h"
#include "DewarpingMode.h"
#include "dewarping/DistortionModel.h"
#include "DepthPerception.h"
#include "DespeckleLevel.h"
#include <QSize>
#include <QRect>
#include <QRectF>
#include <QPolygonF>

class ImageTransformation;
class QDomDocument;
class QDomElement;
class QTransform;

namespace output
{

/**
 * \brief Parameters of the output image used to determine if we need to re-generate it.
 */
class OutputImageParams
{
public:
    OutputImageParams(QSize const& out_image_size,
                      QRect const& content_rect, ImageTransformation xform,
                      Dpi const& dpi, ColorParams const& color_params,
                      DewarpingMode const& dewarping_mode,
                      dewarping::DistortionModel const& distortion_model,
                      DepthPerception const& depth_perception,
                      DespeckleLevel despeckle_level,
                      QString const& tiff_compression_bw,
                      QString const& tiff_compression_color);

    explicit OutputImageParams(QDomElement const& el);

    DewarpingMode const& dewarpingMode() const
    {
        return m_dewarpingMode;
    }

    dewarping::DistortionModel const& distortionModel() const
    {
        return m_distortionModel;
    }

    void setDistortionModel(dewarping::DistortionModel const& model)
    {
        m_distortionModel = model;
    }

    DepthPerception const& depthPerception() const
    {
        return m_depthPerception;
    }

    DespeckleLevel despeckleLevel() const
    {
        return m_despeckleLevel;
    }

    QString const& TiffCompression() const
    {
        return m_TiffCompression;
    }

    void setTiffCompression(QString const& compression)
    {
        m_TiffCompression = compression;
    }
    bool isBlackOnWhite() const
    {
        return m_blackOnWhite;
    }

    void setBlackOnWhite(bool black_on_white)
    {
        m_blackOnWhite = black_on_white;
    }

    // Only pages with the automatic grayscale detection have a result.
    bool grayscaleMeasured() const
    {
        return m_grayscaleMeasured;
    }

    // A negative value means that the content area has too few mid-tone pixels for a measurement.
    double grayscaleChroma() const
    {
        return m_grayscaleChroma;
    }

    bool grayscaleDetected() const
    {
        return m_grayscaleDetected;
    }

    void setGrayscaleDetection(double chroma, bool detected)
    {
        m_grayscaleMeasured = true;
        m_grayscaleChroma = chroma;
        m_grayscaleDetected = detected;
    }

    int outputRotation() const
    {
        return m_outputRotation;
    }

    void setOutputRotation(int degrees)
    {
        m_outputRotation = degrees;
    }

    // The bounds of the content area in the scan, which projects of older versions do not have.
    void setContentOnScan(QRectF const& bounds)
    {
        m_contentOnScan = bounds;
    }

    // The page outline from the page split, because the output is white outside it.
    void setOutlineOnScan(QPolygonF const& outline)
    {
        m_outlineOnScan = outline;
    }

    QDomElement toXml(QDomDocument& doc, QString const& name) const;

    /**
     * \brief Returns true if two sets of parameters are close enough
     *        to avoid re-generating the output image.
     */
    bool matches(OutputImageParams const& other) const;

    // The same page, but the content area has another place or the page has another size.
    bool matchesExceptPlace(OutputImageParams const& other) const;

    QSize const& imageSize() const
    {
        return m_size;
    }

    QRect const& contentRect() const
    {
        return m_contentRect;
    }
private:
    class PartialXform
    {
    public:
        PartialXform();

        PartialXform(QTransform const& xform);

        PartialXform(QDomElement const& el);

        QDomElement toXml(QDomDocument& doc, QString const& name) const;

        bool matches(PartialXform const& other) const;
    private:
        static bool closeEnough(double v1, double v2);

        double m_11;
        double m_12;
        double m_21;
        double m_22;
    };

    static bool colorParamsMatch(
        ColorParams const& cp1, DespeckleLevel dl1,
        ColorParams const& cp2, DespeckleLevel dl2);

    /** Pixel size of the output image. */
    QSize m_size;

    /** Content rectangle in output image coordinates. */
    QRect m_contentRect;

    /**
     * Some parameters from the transformation matrix that maps
     * source image coordinates to unscaled (disregarding dpi changes)
     * output image coordinates.
     */
    PartialXform m_partialXform;

    /** DPI of the output image. */
    Dpi m_dpi;

    /** Non-geometric parameters used to generate the output image. */
    ColorParams m_colorParams;

    /** Two curves and two lines connecting their endpoints.  Used for dewarping. */
    dewarping::DistortionModel m_distortionModel;

    /** \see imageproc::CylindricalSurfaceDewarper */
    DepthPerception m_depthPerception;

    /** Off / Auto / Manual */
    DewarpingMode m_dewarpingMode;

    /** Despeckle level of the output image. */
    DespeckleLevel m_despeckleLevel;

    /** Tiff compression method of the output image. */
    QString m_TiffCompression;

    // The writer picks the codec from the image format, so a change of either setting can change the output file.
    QString m_TiffCompressionColor;

    bool m_blackOnWhite;

    bool m_grayscaleMeasured;

    double m_grayscaleChroma;

    bool m_grayscaleDetected;

    // The size and the content box above stay in the unrotated output geometry.
    int m_outputRotation;

    QRectF m_contentOnScan;

    QPolygonF m_outlineOnScan;
};

} // namespace output

#endif
