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

#include "LoadedImageCache.h"

LoadedImageCache::LoadedImageCache(uint64_t const max_bytes)
    :   m_freeBytes(max_bytes)
{
}

bool
LoadedImageCache::find(ImageId const& image_id, FilterData& data) const
{
    std::lock_guard<std::mutex> const lock(m_mutex);
    auto const it(m_images.find(image_id));
    if (it == m_images.end()) {
        return false;
    }
    data = it->second.first;
    return true;
}

void
LoadedImageCache::insert(ImageId const& image_id, FilterData const& data)
{
    uint64_t const bytes = data.loadedBytes();
    if (bytes == 0) {
        // An image that is not loaded can still need its task, and the task does not live as long as the cache.
        return;
    }
    std::lock_guard<std::mutex> const lock(m_mutex);
    if (bytes <= m_freeBytes && m_images.insert(std::make_pair(image_id, std::make_pair(data, bytes))).second) {
        m_freeBytes -= bytes;
    }
}

void
LoadedImageCache::remove(ImageId const& image_id)
{
    std::lock_guard<std::mutex> const lock(m_mutex);
    auto const it(m_images.find(image_id));
    if (it != m_images.end()) {
        m_freeBytes += it->second.second;
        m_images.erase(it);
    }
}
