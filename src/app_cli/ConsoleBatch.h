/*
    Scan Tailor - Interactive post-processing tool for scanned pages.

    ConsoleBatch - Batch processing scanned pages from command line.
    Copyright (C) 2011 Petr Kovar <pejuko@gmail.com>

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

#ifndef CONSOLEBATCH_H_
#define CONSOLEBATCH_H_

#include <QRectF>
#include <QString>
#include <QJsonObject>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

#include "IntrusivePtr.h"
#include "BackgroundTask.h"
#include "FilterResult.h"
#include "OutputFileNameGenerator.h"
#include "PageId.h"
#include "filters/output/FillColorProperty.h"
#include "PageInfo.h"
#include "Zone.h"
#include "PageSequence.h"
#include "PageView.h"
#include "ProjectPages.h"
#include "ImageFileInfo.h"
#include "ThumbnailPixmapCache.h"
#include "OutputFileNameGenerator.h"
#include "StageSequence.h"
#include "PageSelectionAccessor.h"
#include "ProjectReader.h"
#include "imageproc/OrientationDetector.h"

class LoadFileTask;

namespace output
{
class Task;
}

// The good pages of a run with a bad image keep their results, so the caller still writes the previews and the project.
class PageLoadError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class ConsoleBatch
{
    // Member-wise copying is OK.
public:
    ConsoleBatch(
        std::vector<ImageFileInfo> const& images,
        QString                    const& output_directory,
        Qt::LayoutDirection        const  layout);
    ConsoleBatch(QString const project_file);

    void process();
    bool saveProject(QString const project_file);
    int pageCount() const;
    // False when the run stopped early, because no page had an image that loads.
    bool hasPagesLeft() const
    {
        return m_pagesLeft;
    }

    int pageErrorCount() const
    {
        return m_pageErrors;
    }
    int warningCount() const
    {
        return m_warnings;
    }

    static void printJsonLine(QJsonObject const& obj);
    int renderPreviews(QString const& directory, int max_size);
    int dumpMasks(QString const& directory, bool& write_failed);
    // Returns the number of pages that the search could not read.
    int listOutsideContent();
private:
    bool batch;
    bool debug;
    bool m_pagesLeft = false;
    int m_pageErrors;
    int m_warnings;
    IntrusivePtr<FileNameDisambiguator> m_ptrDisambiguator;
    IntrusivePtr<ProjectPages> m_ptrPages;
    IntrusivePtr<StageSequence> m_ptrStages;
    OutputFileNameGenerator m_outFileNameGen;
    IntrusivePtr<ThumbnailPixmapCache> m_ptrThumbnailCache;
    std::unique_ptr<ProjectReader> m_ptrReader;
    bool m_hasPageFilter;
    bool m_runEndsBeforeSelectContent;
    std::set<PageId> m_filterPages;
    std::set<ImageId> m_filterImages;
    std::map<ImageId, imageproc::OrientationResult> m_orientationResults;
    std::map<PageId, imageproc::OrientationResult> m_outputRotationResults;

    void changeLayoutDirection(Qt::LayoutDirection direction);

    void parsePageFilter(QString const& value, bool split_in_run);

    // The rectangle is in pixels of the scan file, as the project keeps the zones.
    struct FillZoneRequest {
        QString text;
        QString fileName;
        int filePage = 0;      // 0 for a file with one page
        QChar side;            // 'L', 'R' or 0 (an image that is not split)
        QRectF rect;
        output::FillColorProperty color;

        Zone zone() const;
        bool matchesFile(ImageId const& image) const;
        bool matches(PageId const& page) const;
    };

    void parseFillZones(QString const& value);

    void addFillZones(std::set<PageId> const& pages);
    void reportLostFillZones();

    std::vector<FillZoneRequest> m_fillZones;
    std::set<PageId> selectedPages(PageSequence const& pages) const;

    void setupFilter(int idx, std::set<PageId> allPages);
    void setupFixOrientation(std::set<PageId> allPages);
    void setupAutoOrientation(std::set<PageId> const& pages);
    bool detectOutputRotation(PageId const& page_id, imageproc::OrientationResult& result);
    void setupPageSplit(std::set<PageId> allPages);
    void setupDeskew(std::set<PageId> allPages);
    void setupSelectContent(std::set<PageId> allPages);
    void setupPageLayout(std::set<PageId> allPages);
    void setupOutput(std::set<PageId> allPages);

    void checkImageFiles();

    QString stageName(int idx) const;
    QJsonObject pageResult(int idx, PageId const& page_id) const;

    IntrusivePtr<LoadFileTask> createCompositeTask(
        PageInfo const& page,
        int const last_filter_idx,
        IntrusivePtr<output::Task>* output_task_out = nullptr
    );
};

#endif
