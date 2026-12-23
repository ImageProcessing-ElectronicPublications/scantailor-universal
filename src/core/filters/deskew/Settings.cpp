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
#include "Utils.h"
#include "RelinkablePath.h"
#include "AbstractRelinker.h"
#include <QMutexLocker>
#include "settings/ini_keys.h"
#include "settings/globalstaticsettings.h"
#include "CommandLine.h"
#include <cmath>
#include <iostream>
#include <vector>

namespace deskew
{

Settings::Settings() :
    m_avg(0.0),
    m_sigma(0.0)
{
    m_maxDeviation = CommandLine::get().getSkewDeviation();
}

Settings::~Settings()
{
}

void
Settings::clear()
{
    QMutexLocker locker(&m_mutex);
    m_perPageParams.clear();
    m_perPageBlackOnWhite.clear();
    m_perPagePictureEdges.clear();
}

void
Settings::performRelinking(AbstractRelinker const& relinker)
{
    QMutexLocker locker(&m_mutex);
    PerPageParams new_params;

    for (PerPageParams::value_type const& kv : m_perPageParams) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_params.insert(PerPageParams::value_type(new_page_id, kv.second));
    }

    m_perPageParams.swap(new_params);

    std::map<PageId, bool> new_black_on_white;
    for (std::map<PageId, bool>::value_type const& kv : m_perPageBlackOnWhite) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_black_on_white.insert(std::map<PageId, bool>::value_type(new_page_id, kv.second));
    }
    m_perPageBlackOnWhite.swap(new_black_on_white);

    std::map<PageId, bool> new_picture_edges;
    for (std::map<PageId, bool>::value_type const& kv : m_perPagePictureEdges) {
        RelinkablePath const old_path(kv.first.imageId().filePath(), RelinkablePath::File);
        PageId new_page_id(kv.first);
        new_page_id.imageId().setFilePath(relinker.substitutionPathFor(old_path));
        new_picture_edges.insert(std::map<PageId, bool>::value_type(new_page_id, kv.second));
    }
    m_perPagePictureEdges.swap(new_picture_edges);
}

void Settings::updateDeviation(std::set<PageId> const& pages)
{
    // Batch threads can change the page parameters while the main thread calculates the statistics.
    QMutexLocker locker(&m_mutex);

    // The settings also keep the pages from before a split, and these pages must not change the average.
    std::vector<Params*> params;
    for (PerPageParams::value_type& kv : m_perPageParams) {
        if (pages.count(kv.first) != 0) {
            params.push_back(&kv.second);
        }
    }
    if (params.empty()) {
        m_avg = 0.0;
        m_sigma = 0.0;
        return;
    }

    // A task can read the average at any time, so it must never see a partial sum.
    double avg = 0.0;
    for (Params const* p : params) {
        avg += p->deskewAngle();
    }
    m_avg = avg / params.size();
#ifdef DEBUG
    std::cout << "avg skew = " << m_avg << std::endl;
#endif

    double sigma2 = 0.0;
    for (Params* p : params) {
        p->computeDeviation(m_avg);
        sigma2 += p->deviation() * p->deviation();
    }
    sigma2 = sigma2 / params.size();
    m_sigma = sqrt(sigma2);
#ifdef DEBUG
    std::cout << "sigma2 = " << sigma2 << std::endl;
    std::cout << "sigma = " << m_sigma << std::endl;
#endif
}

void
Settings::setPageParams(PageId const& page_id, Params const& params)
{
    QMutexLocker locker(&m_mutex);
    Utils::mapSetValue(m_perPageParams, page_id, params);
}

void
Settings::clearPageParams(PageId const& page_id)
{
    QMutexLocker locker(&m_mutex);
    m_perPageParams.erase(page_id);
}

std::unique_ptr<Params>
Settings::getPageParams(PageId const& page_id) const
{
    QMutexLocker locker(&m_mutex);

    PerPageParams::const_iterator it(m_perPageParams.find(page_id));
    if (it != m_perPageParams.end()) {
        return std::unique_ptr<Params>(new Params(it->second));
    } else {
        return std::unique_ptr<Params>();
    }
}

void
Settings::setDegress(std::set<PageId> const& pages, Params const& params)
{
    QMutexLocker const locker(&m_mutex);
    for (PageId const& page : pages) {
        Utils::mapSetValue(m_perPageParams, page, params);
    }
}

void
Settings::setBlackOnWhite(PageId const& page_id, bool const black_on_white)
{
    QMutexLocker const locker(&m_mutex);
    m_perPageBlackOnWhite[page_id] = black_on_white;
}

bool
Settings::getBlackOnWhite(PageId const& page_id, bool* black_on_white) const
{
    QMutexLocker const locker(&m_mutex);
    std::map<PageId, bool>::const_iterator const it(m_perPageBlackOnWhite.find(page_id));
    if (it == m_perPageBlackOnWhite.end()) {
        return false;
    }
    *black_on_white = it->second;
    return true;
}

void
Settings::clearBlackOnWhite(PageId const& page_id)
{
    QMutexLocker const locker(&m_mutex);
    m_perPageBlackOnWhite.erase(page_id);
}

void
Settings::setPictureEdges(PageId const& page_id, bool const use_picture_edges)
{
    QMutexLocker const locker(&m_mutex);
    m_perPagePictureEdges[page_id] = use_picture_edges;
}

bool
Settings::getPictureEdges(PageId const& page_id, bool* use_picture_edges) const
{
    QMutexLocker const locker(&m_mutex);
    std::map<PageId, bool>::const_iterator const it(m_perPagePictureEdges.find(page_id));
    if (it == m_perPagePictureEdges.end()) {
        return false;
    }
    *use_picture_edges = it->second;
    return true;
}

bool
Settings::usePictureEdges(PageId const& page_id) const
{
    bool use_picture_edges = false;
    if (getPictureEdges(page_id, &use_picture_edges)) {
        return use_picture_edges;
    }
    CommandLine const& cli = CommandLine::get();
    // The CLI does not read the GUI settings file, so its global value is the default of the setting.
    return cli.hasDeskewPictures() ? cli.isDeskewPictures() : GlobalStaticSettings::m_deskewPictureEdges;
}

} // namespace deskew
