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

#ifndef LOADEDIMAGECACHE_H_
#define LOADEDIMAGECACHE_H_

#include "NonCopyable.h"
#include "FilterData.h"
#include "ImageId.h"
#include <map>
#include <mutex>
#include <utility>
#include <stdint.h>

// Keeps the first images that fit into the memory limit, because each stage of a run uses the images in the same order.
class LoadedImageCache
{
    DECLARE_NON_COPYABLE(LoadedImageCache)
public:
    explicit LoadedImageCache(uint64_t max_bytes);

    // Returns false when the cache does not have the image.
    bool find(ImageId const& image_id, FilterData& data) const;

    void insert(ImageId const& image_id, FilterData const& data);

    void remove(ImageId const& image_id);
private:
    mutable std::mutex m_mutex;
    std::map<ImageId, std::pair<FilterData, uint64_t>> m_images;
    uint64_t m_freeBytes;
};

#endif
