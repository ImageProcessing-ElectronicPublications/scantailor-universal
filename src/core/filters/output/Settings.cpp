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

#include "Settings.h"
#include "Params.h"
#include "PictureLayerProperty.h"
#include "FillColorProperty.h"
#include "RelinkablePath.h"
#include "AbstractRelinker.h"
#include "../../Utils.h"
#include <Qt>
#include <QColor>
#include <QMutexLocker>
#include <tiff.h>
#include <QResource>
#include "settings/ini_keys.h"
#include "settings/globalstaticsettings.h"
#include "settings/TiffCompressionInfo.h"
#include <QRegularExpression>

namespace output
{

Settings::Settings()
    :   m_defaultPictureZoneProps(initialPictureZoneProps()),
        m_defaultFillZoneProps(initialFillZoneProps()),
        m_tiffCompressionBWId(COMPRESSION_LZW),
        m_tiffCompressionColorId(COMPRESSION_LZW),
        m_tiffCompressionBWUsable(false),
        m_tiffCompressionColorUsable(false)
{
}

Settings::~Settings()
{
}

void
Settings::clear()
{
    QMutexLocker const locker(&m_mutex);

    initialPictureZoneProps().swap(m_defaultPictureZoneProps);
    initialFillZoneProps().swap(m_defaultFillZoneProps);
    m_perPageParams.clear();
    m_perPageOutputParams.clear();
    m_perPagePictureZones.clear();
    m_perPageFillZones.clear();
    m_tiffCompressionBW.clear();
    m_tiffCompressionColor.clear();
}

void
Settings::performRelinking(AbstractRelinker const& relinker)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams new_params;
    PerPageOutputParams new_output_params;
    PerPageZones new_picture_zones;
    PerPageZones new_fill_zones;

    for (PerPageParams::value_type const& kv : m_perPageParams) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_params.insert(PerPageParams::value_type(new_page_id, kv.second));
    }

    for (PerPageOutputParams::value_type const& kv : m_perPageOutputParams) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_output_params.insert(PerPageOutputParams::value_type(new_page_id, kv.second));
    }

    for (PerPageZones::value_type const& kv : m_perPagePictureZones) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_picture_zones.insert(PerPageZones::value_type(new_page_id, kv.second));
    }

    for (PerPageZones::value_type const& kv : m_perPageFillZones) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_fill_zones.insert(PerPageZones::value_type(new_page_id, kv.second));
    }

    m_perPageParams.swap(new_params);
    m_perPageOutputParams.swap(new_output_params);
    m_perPagePictureZones.swap(new_picture_zones);
    m_perPageFillZones.swap(new_fill_zones);
}

Params
Settings::getParams(PageId const& page_id) const
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::const_iterator const it(m_perPageParams.find(page_id));
    if (it != m_perPageParams.end()) {
        return it->second;
    } else {
        return Params();
    }
}

void
Settings::setParams(PageId const& page_id, Params const& params)
{
    QMutexLocker const locker(&m_mutex);
    Utils::mapSetValue(m_perPageParams, page_id, params);
}

void
Settings::setColorParams(PageId const& page_id, ColorParams const& prms, ColorParamsApplyFilter const& filter)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setColorParams(prms, filter);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        ColorParams::ColorMode old_mode = it->second.colorParams().colorMode();
        if (old_mode == ColorParams::MIXED && prms.colorMode() != old_mode) {
            //clearPictureAutoZonesForPage(page_id);
            PerPageZones::iterator const itz(m_perPagePictureZones.find(page_id));
            if (itz != m_perPagePictureZones.end()) {
                ZoneSet zones = itz->second;
                zones.remove_auto_zones();
                itz->second = zones;
            }
        }
        it->second.setColorParams(prms, filter);
    }
}

void
Settings::setDpi(PageId const& page_id, Dpi const& dpi)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setOutputDpi(dpi);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setOutputDpi(dpi);
    }
}

void
Settings::setDewarpingMode(PageId const& page_id, DewarpingMode const& mode)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setDewarpingMode(mode);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setDewarpingMode(mode);
    }
}

void
Settings::setDistortionModel(PageId const& page_id, dewarping::DistortionModel const& model)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setDistortionModel(model);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setDistortionModel(model);
    }
}

void
Settings::setDepthPerception(PageId const& page_id, DepthPerception const& depth_perception)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setDepthPerception(depth_perception);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setDepthPerception(depth_perception);
    }
}

void
Settings::setOutputRotation(PageId const& page_id, int const degrees)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setOutputRotation(degrees);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setOutputRotation(degrees);
    }
}

void
Settings::setDespeckleLevel(PageId const& page_id, DespeckleLevel level)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setDespeckleLevel(level);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else {
        it->second.setDespeckleLevel(level);
    }
}

void
Settings::setBlackOnWhite(PageId const& page_id, bool const black_on_white, bool const set_manually)
{
    QMutexLocker const locker(&m_mutex);

    PerPageParams::iterator const it(m_perPageParams.lower_bound(page_id));
    if (it == m_perPageParams.end() || m_perPageParams.key_comp()(page_id, it->first)) {
        Params params;
        params.setBlackOnWhite(black_on_white);
        params.setBlackOnWhiteSetManually(set_manually);
        m_perPageParams.insert(it, PerPageParams::value_type(page_id, params));
    } else if (set_manually || !it->second.isBlackOnWhiteSetManually()) {
        // This test runs under the mutex, so the detection does not replace a manual choice of the user.
        it->second.setBlackOnWhite(black_on_white);
        it->second.setBlackOnWhiteSetManually(set_manually);
    }
}

std::unique_ptr<OutputParams>
Settings::getOutputParams(PageId const& page_id) const
{
    QMutexLocker const locker(&m_mutex);

    PerPageOutputParams::const_iterator const it(m_perPageOutputParams.find(page_id));
    if (it != m_perPageOutputParams.end()) {
        return std::unique_ptr<OutputParams>(new OutputParams(it->second));
    } else {
        return std::unique_ptr<OutputParams>();
    }
}

void
Settings::removeOutputParams(PageId const& page_id)
{
    QMutexLocker const locker(&m_mutex);
    m_perPageOutputParams.erase(page_id);
}

void
Settings::setOutputParams(PageId const& page_id, OutputParams const& params)
{
    QMutexLocker const locker(&m_mutex);
    Utils::mapSetValue(m_perPageOutputParams, page_id, params);
}

ZoneSet
Settings::pictureZonesForPage(PageId const& page_id) const
{
    QMutexLocker const locker(&m_mutex);

    PerPageZones::const_iterator const it(m_perPagePictureZones.find(page_id));
    if (it != m_perPagePictureZones.end()) {
        return it->second;
    } else {
        return ZoneSet();
    }
}

ZoneSet
Settings::fillZonesForPage(PageId const& page_id) const
{
    QMutexLocker const locker(&m_mutex);

    PerPageZones::const_iterator const it(m_perPageFillZones.find(page_id));
    if (it != m_perPageFillZones.end()) {
        return it->second;
    } else {
        return ZoneSet();
    }
}

void
Settings::setPictureZones(PageId const& page_id, ZoneSet const& zones)
{
    QMutexLocker const locker(&m_mutex);
    Utils::mapSetValue(m_perPagePictureZones, page_id, zones);
}

void
Settings::setFillZones(PageId const& page_id, ZoneSet const& zones)
{
    QMutexLocker const locker(&m_mutex);
    Utils::mapSetValue(m_perPageFillZones, page_id, zones);
}

PropertySet
Settings::defaultPictureZoneProperties() const
{
    QMutexLocker const locker(&m_mutex);
    return m_defaultPictureZoneProps;
}

PropertySet
Settings::defaultFillZoneProperties() const
{
    QMutexLocker const locker(&m_mutex);
    return m_defaultFillZoneProps;
}

void
Settings::setDefaultPictureZoneProperties(PropertySet const& props)
{
    QMutexLocker const locker(&m_mutex);
    m_defaultPictureZoneProps = props;
}

void
Settings::setDefaultFillZoneProperties(PropertySet const& props)
{
    QMutexLocker const locker(&m_mutex);
    m_defaultFillZoneProps = props;
}

// The worker threads read the ids, so the setters find them once and the threads do not read the shared table.
static int
tiffCompressionId(QString const& name)
{
    return TiffCompressions::contains(name) ? TiffCompressions::info(name).id : COMPRESSION_LZW;
}

QString
Settings::knownTiffCompressionName(QString const& name)
{
    for (auto it = TiffCompressions::constBegin(); it != TiffCompressions::constEnd(); ++it) {
        if (it.key().compare(name, Qt::CaseInsensitive) == 0) {
            return it.key();
        }
    }
    return QString();
}

// A project value that this build cannot use gives the application value, which keeps the old behaviour of the settings file exactly.
static void
effectiveTiffCompression(QString const& project_name, int project_id, bool project_usable,
                         QString const& ini_name, int ini_id, QString& name, int& id)
{
    if (!project_name.isEmpty() && project_usable) {
        name = project_name;
        id = project_id;
    } else {
        name = ini_name;
        id = ini_id;
    }
}

Settings::TiffCompression
Settings::tiffCompression() const
{
    QMutexLocker const locker(&m_mutex);

    TiffCompression res;
    effectiveTiffCompression(m_tiffCompressionBW, m_tiffCompressionBWId, m_tiffCompressionBWUsable,
                             GlobalStaticSettings::m_tiff_compr_method_bw, GlobalStaticSettings::m_tiff_compression_bw_id,
                             res.bwName, res.bwId);
    effectiveTiffCompression(m_tiffCompressionColor, m_tiffCompressionColorId, m_tiffCompressionColorUsable,
                             GlobalStaticSettings::m_tiff_compr_method_color, GlobalStaticSettings::m_tiff_compression_color_id,
                             res.colorName, res.colorId);
    return res;
}

QString
Settings::storedTiffCompressionBW() const
{
    QMutexLocker const locker(&m_mutex);
    return m_tiffCompressionBW;
}

QString
Settings::storedTiffCompressionColor() const
{
    QMutexLocker const locker(&m_mutex);
    return m_tiffCompressionColor;
}

void
Settings::setTiffCompressionBW(QString const& name)
{
    if (!name.isEmpty() && !TiffCompressions::fitsImageType(name, false)) {
        return;
    }
    int const id = tiffCompressionId(name);
    bool const usable = TiffCompressions::canUse(name, false);
    QMutexLocker const locker(&m_mutex);
    m_tiffCompressionBW = name;
    m_tiffCompressionBWId = id;
    m_tiffCompressionBWUsable = usable;
}

void
Settings::setTiffCompressionColor(QString const& name)
{
    if (!name.isEmpty() && !TiffCompressions::fitsImageType(name, true)) {
        return;
    }
    int const id = tiffCompressionId(name);
    bool const usable = TiffCompressions::canUse(name, true);
    QMutexLocker const locker(&m_mutex);
    m_tiffCompressionColor = name;
    m_tiffCompressionColorId = id;
    m_tiffCompressionColorUsable = usable;
}

void
Settings::loadTiffCompression(QString const& bw_name, QString const& color_name)
{
    int const bw_id = tiffCompressionId(bw_name);
    int const color_id = tiffCompressionId(color_name);
    bool const bw_usable = TiffCompressions::canUse(bw_name, false);
    bool const color_usable = TiffCompressions::canUse(color_name, true);
    QMutexLocker const locker(&m_mutex);
    m_tiffCompressionBW = bw_name;
    m_tiffCompressionBWId = bw_id;
    m_tiffCompressionBWUsable = bw_usable;
    m_tiffCompressionColor = color_name;
    m_tiffCompressionColorId = color_id;
    m_tiffCompressionColorUsable = color_usable;
}

PropertySet
Settings::initialPictureZoneProps()
{
    PropertySet props;
    props.locateOrCreate<PictureLayerProperty>()->setLayer(PictureLayerProperty::PAINTER2);
    return props;
}

PropertySet
Settings::initialFillZoneProps()
{
    PropertySet props;
    props.locateOrCreate<FillColorProperty>()->setAuto(true);
    return props;
}

} // namespace output
