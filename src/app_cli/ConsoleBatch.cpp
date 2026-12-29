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

#include <vector>
#include <set>
#include <string>
#include <stdexcept>
#include <system_error>
#include <iostream>
#include <cstdint>
#include <cmath>
#include <assert.h>
#include <algorithm>
#include <atomic>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#ifdef _OPENMP
#include <omp.h>
#endif

#include "Utils.h"
#include "FreeMemory.h"
#include "LoadedImageCache.h"
#include "WorkerThreadPool.h"
#include "ProjectPages.h"
#include "PageSelectionAccessor.h"
#include "StageSequence.h"
#include "ProcessingTaskQueue.h"
#include "FileNameDisambiguator.h"
#include "OutputFileNameGenerator.h"
#include "ImageInfo.h"
#include "ImageFileInfo.h"
#include "PageInfo.h"
#include "PageSequence.h"
#include "ImageId.h"
#include "ThumbnailPixmapCache.h"
#include "LoadFileTask.h"
#include "ProjectWriter.h"
#include "ProjectReader.h"
#include "OrthogonalRotation.h"
#include "SelectedPage.h"
#include "ImageLoader.h"
#include "imageproc/OrientationDetector.h"
#include "ImageTransformation.h"
#include "ContentBoxCollector.h"
#include "ContentMask.h"
#include "FilterData.h"
#include "TaskStatus.h"
#include "settings/ini_keys.h"

#include "filters/fix_orientation/Settings.h"
#include "filters/fix_orientation/Filter.h"
#include "filters/fix_orientation/Task.h"
#include "filters/fix_orientation/CacheDrivenTask.h"
#include "filters/page_split/Settings.h"
#include "filters/page_split/Filter.h"
#include "filters/page_split/Task.h"
#include "filters/page_split/CacheDrivenTask.h"
#include "filters/deskew/Settings.h"
#include "filters/deskew/Filter.h"
#include "filters/deskew/Task.h"
#include "filters/deskew/CacheDrivenTask.h"
#include "filters/select_content/Settings.h"
#include "filters/select_content/Filter.h"
#include "filters/select_content/Task.h"
#include "filters/select_content/CacheDrivenTask.h"
#include "filters/select_content/ContentBoxFinder.h"
#include "filters/page_layout/Settings.h"
#include "filters/page_layout/Filter.h"
#include "filters/page_layout/Task.h"
#include "filters/page_layout/CacheDrivenTask.h"
#include "filters/output/Settings.h"
#include "filters/output/Params.h"
#include "filters/output/OutputParams.h"
#include "filters/output/FillZoneComparator.h"
#include "zones/ZoneSet.h"
#include "filters/output/Filter.h"
#include "filters/output/Task.h"
#include "filters/output/CacheDrivenTask.h"

#include <QMap>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QDomDocument>
#include <QFile>
#include <QRegularExpression>
#include <stdexcept>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>

#include "MultipleTargetsSupport.h"

#include "ConsoleBatch.h"
#include "CommandLine.h"

namespace
{

class PreviewCollector : public ContentBoxCollector
{
public:
    PreviewCollector()
        :   m_xform(QRectF(0, 0, 1, 1), Dpi(300, 300)),
            m_collected(false)
    {
    }

    virtual void process(ImageTransformation const& xform, QRectF const& content_rect)
    {
        m_xform = xform;
        m_contentRect = content_rect;
        m_collected = true;
    }

    bool collected() const
    {
        return m_collected;
    }

    ImageTransformation const& xform() const
    {
        return m_xform;
    }

    QRectF const& contentRect() const
    {
        return m_contentRect;
    }
private:
    ImageTransformation m_xform;
    QRectF m_contentRect;
    bool m_collected;
};

// Draws the boxes as select_content::ImageView::onPaint() does, to show the page as the GUI shows it.
void drawPreviewBoxes(
    QPainter& painter, QRectF const& display_rect,
    QRectF const& page_rect, QRectF const& content_rect, QColor const& content_color)
{
    if (content_rect.isNull()) {
        return;
    }

    if (!page_rect.isNull() && page_rect != display_rect) {
        QPen pen(QColor(0xee, 0xee, 0x00, 0xcc));
        pen.setWidth(1);
        pen.setCosmetic(true);
        painter.setPen(pen);
        painter.setBrush(QColor(0xee, 0xee, 0x00, 0xcc));

        QRectF const& r = display_rect;
        painter.drawRect(QRectF(QPointF(page_rect.left(), r.top()), QPointF(page_rect.right(), page_rect.top())));
        painter.drawRect(QRectF(QPointF(r.left(), r.top()), QPointF(page_rect.left(), r.bottom())));
        painter.drawRect(QRectF(QPointF(page_rect.left(), page_rect.bottom()), QPointF(page_rect.right(), r.bottom())));
        painter.drawRect(QRectF(QPointF(page_rect.right(), r.top()), QPointF(r.right(), r.bottom())));
    }

    painter.setRenderHints(QPainter::Antialiasing, true);

    QColor pen_color(content_color);
    pen_color.setAlpha(255);
    QPen pen(pen_color);
    pen.setWidth(1);
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.setBrush(content_color);
    painter.drawRect(content_rect);
}

QImage renderPreview(
    QImage const& image, ImageTransformation const& xform,
    QRectF const& page_rect, QRectF const& content_rect,
    QColor const& content_color, int const max_size)
{
    QPolygonF const crop_area(xform.resultingPreCropArea());
    QRectF const display_rect(crop_area.boundingRect());
    double const long_side = std::max(display_rect.width(), display_rect.height());
    double const scale = long_side > max_size ? max_size / long_side : 1.0;

    QImage preview(
        std::max(1, qRound(display_rect.width() * scale)),
        std::max(1, qRound(display_rect.height() * scale)),
        QImage::Format_RGB32
    );
    preview.fill(QColor(0xef, 0xef, 0xef));

    QTransform virtual_to_preview;
    virtual_to_preview.scale(scale, scale);
    virtual_to_preview.translate(-display_rect.left(), -display_rect.top());

    // Scale the image smoothly first, because a direct transform of a large scan gives jagged lines.
    QTransform const& t = xform.transform();
    double const scale_x = std::min(1.0, scale * std::hypot(t.m11(), t.m12()));
    double const scale_y = std::min(1.0, scale * std::hypot(t.m21(), t.m22()));
    QImage const small_image(
        (scale_x < 1.0 || scale_y < 1.0) ? image.scaled(
            std::max(1, qRound(image.width() * scale_x)),
            std::max(1, qRound(image.height() * scale_y)),
            Qt::IgnoreAspectRatio, Qt::SmoothTransformation
        ) : image
    );
    QTransform const pixmap_to_image(QTransform::fromScale(
        double(image.width()) / small_image.width(),
        double(image.height()) / small_image.height()
    ));

    QPainter painter(&preview);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Clip to the crop area only, because QPolygonF::intersected() with the image area gives an empty polygon for some deskewed pages.
    QPainterPath clip_path;
    clip_path.addPolygon(crop_area);
    painter.setWorldTransform(virtual_to_preview);
    painter.setClipPath(clip_path);

    painter.setWorldTransform(pixmap_to_image * xform.transform() * virtual_to_preview);
    painter.drawImage(QPointF(0, 0), small_image);

    painter.setClipping(false);
    painter.setWorldTransform(virtual_to_preview);
    drawPreviewBoxes(painter, display_rect, page_rect, content_rect, content_color);
    painter.end();

    return preview;
}

// The CLI makes the masks after the run, so that nothing can cancel them.
class NullTaskStatus : public TaskStatus
{
public:
    virtual void cancel() {}

    virtual bool isCancelled() const
    {
        return false;
    }

    virtual void throwIfCancelled() const {}
};

// Use the GUI cache tasks, and give select_content a next task, because without it the task changes the thumbnail flags.
IntrusivePtr<fix_orientation::CacheDrivenTask> createCollectTask(StageSequence& stages)
{
    IntrusivePtr<select_content::CacheDrivenTask> const select_content_task(
        stages.selectContentFilter()->createCacheDrivenTask(
            stages.pageLayoutFilter()->createCacheDrivenTask(
                IntrusivePtr<output::CacheDrivenTask>()
            )
        )
    );
    return stages.fixOrientationFilter()->createCacheDrivenTask(
               stages.pageSplitFilter()->createCacheDrivenTask(
                   stages.deskewFilter()->createCacheDrivenTask(select_content_task)
               )
           );
}

// Returns false when filters 1-4 are not complete for the page.
bool collectPage(
    fix_orientation::CacheDrivenTask& task, select_content::Settings& sc_settings,
    PageInfo const& page, PreviewCollector& collector)
{
    // A page marked for a new thumbnail still has a valid content box, so clear the mark for this pass and restore it.
    std::unique_ptr<select_content::Params> const sc_params(sc_settings.getPageParams(page.id()));
    bool const thumbnail_mark = sc_params.get()
                                && (sc_params->getForceReprocess() & select_content::Params::RegenerateThumbnail);
    if (thumbnail_mark) {
        select_content::Params cleared(*sc_params);
        cleared.setForceReprocess(select_content::Params::Regenerate(
            cleared.getForceReprocess() & ~select_content::Params::RegenerateThumbnail));
        sc_settings.setPageParams(page.id(), cleared);
    }

    try {
        task.process(page, &collector);
    } catch (...) {
        // The caller can continue after an error, so the saved project must keep the mark.
        if (thumbnail_mark) {
            sc_settings.setPageParams(page.id(), *sc_params);
        }
        throw;
    }
    if (thumbnail_mark) {
        sc_settings.setPageParams(page.id(), *sc_params);
    }
    return collector.collected();
}

// Qt maps a point (x, y) to (m11 x + m21 y + dx, m12 x + m22 y + dy).
QJsonArray transformToJson(QTransform const& t)
{
    QJsonArray a;
    a << t.m11() << t.m12() << t.m21() << t.m22() << t.dx() << t.dy();
    return a;
}

QJsonArray polygonToJson(QPolygonF const& poly)
{
    QJsonArray a;
    for (QPointF const& p : poly) {
        QJsonArray pt;
        pt << p.x() << p.y();
        a << pt;
    }
    return a;
}

// The PNG files use white for the set pixels, so that a viewer shows the ink as light marks on black.
bool saveMask(imageproc::BinaryImage const& mask, QString const& path)
{
    QImage image(mask.toQImage());
    image.setColor(0, 0xff000000);
    image.setColor(1, 0xffffffff);
    // The PNG writer also writes the unused bits at the end of each row, so clear them to get the same file each time.
    int const tail_bits = image.width() % 8;
    if (tail_bits != 0) {
        uchar const keep = uchar(0xff << (8 - tail_bits));
        for (int y = 0; y < image.height(); ++y) {
            image.scanLine(y)[image.width() / 8] &= keep;
        }
    }
    return image.save(path, "PNG");
}

} // namespace

static QJsonObject rectToJson(QRectF const& rect);

ConsoleBatch::ConsoleBatch(std::vector<ImageFileInfo> const& images, QString const& output_directory, Qt::LayoutDirection const layout)
    :   batch(true), debug(true), m_pageErrors(0), m_warnings(0),
        m_ptrDisambiguator(new FileNameDisambiguator),
        m_ptrPages(new ProjectPages(images, ProjectPages::AUTO_PAGES, layout)),
        m_hasPageFilter(false), m_runEndsBeforeSelectContent(false)
{
    PageSelectionAccessor const accessor((IntrusivePtr<PageSelectionProvider>())); // Won't really be used anyway.
    m_ptrStages = IntrusivePtr<StageSequence>(new StageSequence(m_ptrPages, accessor));

    //m_ptrThumbnailCache = IntrusivePtr<ThumbnailPixmapCache>(new ThumbnailPixmapCache(output_dir+"/cache/thumbs", QSize(200,200), 40, 5));
    m_ptrThumbnailCache = Utils::createThumbnailCache(output_directory);
    m_outFileNameGen = OutputFileNameGenerator(m_ptrDisambiguator, output_directory, m_ptrPages->layoutDirection());
}

ConsoleBatch::ConsoleBatch(QString const project_file)
    :   batch(true), debug(true), m_pageErrors(0), m_warnings(0), m_hasPageFilter(false), m_runEndsBeforeSelectContent(false)
{
    QFile file(project_file);
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error("Unable to open the project file.");
    }

    QDomDocument doc;
    if (!doc.setContent(&file)) {
        throw std::runtime_error("The project file is broken.");
    }

    file.close();

    m_ptrReader.reset(new ProjectReader(doc, project_file));
    m_ptrPages = m_ptrReader->pages();

    PageSelectionAccessor const accessor((IntrusivePtr<PageSelectionProvider>())); // Won't be used anyway.
    m_ptrDisambiguator = m_ptrReader->namingDisambiguator();

    m_ptrStages = IntrusivePtr<StageSequence>(new StageSequence(m_ptrPages, accessor));
    m_ptrReader->readFilterSettings(m_ptrStages->filters());

    CommandLine const& cli = CommandLine::get();
    QString output_directory = m_ptrReader->outputDirectory();
    if (!cli.outputDirectory().isEmpty()) {
        output_directory = cli.outputDirectory();
    } else if (output_directory.isEmpty() || !QDir(output_directory).exists()) {
        // When somebody removes the output folder, the CLI makes it again, but not for a path from another computer.
        bool foreign_path = output_directory.isEmpty() || !QFileInfo(output_directory).absoluteDir().exists();
#ifndef _WIN32
        static QRegularExpression const drive_rx("^[A-Za-z]:[\\\\/]");
        foreign_path = foreign_path || output_directory.contains(QLatin1Char('\\'))
                       || drive_rx.match(output_directory).hasMatch();
#else
        // A path from Linux or macOS has no drive letter, and Windows would put it on the current drive.
        QString const slash_path(QDir::fromNativeSeparators(output_directory));
        foreign_path = foreign_path || (slash_path.startsWith(QLatin1Char('/')) && !slash_path.startsWith(QLatin1String("//")));
#endif
        if (foreign_path || !QDir().mkpath(output_directory)) {
            throw std::runtime_error(
                "The output directory of the project does not exist: " + output_directory.toStdString()
                + ". Give one as the last argument or with --output-dir."
            );
        }
    }

    //m_ptrThumbnailCache = IntrusivePtr<ThumbnailPixmapCache>(new ThumbnailPixmapCache(output_directory+"/cache/thumbs", QSize(200,200), 40, 5));
    m_ptrThumbnailCache = Utils::createThumbnailCache(output_directory);
    m_outFileNameGen = OutputFileNameGenerator(m_ptrDisambiguator, output_directory, m_ptrPages->layoutDirection());
}

IntrusivePtr<LoadFileTask>
ConsoleBatch::createCompositeTask(
    PageInfo const& page,
    int const last_filter_idx,
    IntrusivePtr<output::Task>* output_task_out)
{
    IntrusivePtr<fix_orientation::Task> fix_orientation_task;
    IntrusivePtr<page_split::Task> page_split_task;
    IntrusivePtr<deskew::Task> deskew_task;
    IntrusivePtr<select_content::Task> select_content_task;
    IntrusivePtr<page_layout::Task> page_layout_task;
    IntrusivePtr<output::Task> output_task;

    if (batch) {
        debug = false;
    }

    if (last_filter_idx >= m_ptrStages->outputFilterIdx()) {
        output_task = m_ptrStages->outputFilter()->createTask(
                          page.id(), m_ptrThumbnailCache, m_outFileNameGen, batch, debug
                      );
        debug = false;
    }
    if (output_task_out) {
        *output_task_out = output_task;
    }
    if (last_filter_idx >= m_ptrStages->pageLayoutFilterIdx()) {
        page_layout_task = m_ptrStages->pageLayoutFilter()->createTask(
                               page.id(), output_task, batch, debug
                           );
        debug = false;
    }
    if (last_filter_idx >= m_ptrStages->selectContentFilterIdx()) {
        select_content_task = m_ptrStages->selectContentFilter()->createTask(
                                  page.id(), page_layout_task, batch, debug
                              );
        debug = false;
    }
    if (last_filter_idx >= m_ptrStages->deskewFilterIdx()) {
        deskew_task = m_ptrStages->deskewFilter()->createTask(
                          page.id(), select_content_task, batch, debug
                      );
        debug = false;
    }
    if (last_filter_idx >= m_ptrStages->pageSplitFilterIdx()) {
        page_split_task = m_ptrStages->pageSplitFilter()->createTask(
                              page, deskew_task, batch, debug
                          );
        debug = false;
    }
    if (last_filter_idx >= m_ptrStages->fixOrientationFilterIdx()) {
        fix_orientation_task = m_ptrStages->fixOrientationFilter()->createTask(
                                   page.id(), page_split_task, batch
                               );
        debug = false;
    }
    assert(fix_orientation_task);

    IntrusivePtr<LoadFileTask> load_task(
        new LoadFileTask(
            BackgroundTask::BATCH,
            page, m_ptrThumbnailCache, m_ptrPages, fix_orientation_task
        )
    );
    // The first load of a new project finds if the scan is gray.
    if (m_ptrReader || last_filter_idx > m_ptrStages->fixOrientationFilterIdx()) {
        load_task->allowLoadLater();
    }
    return load_task;
}

// The GUI uses a Qt resource image for empty pages, and the CLI cannot load it, so the CLI skips these pages as before.
static bool
isResourcePath(QString const& path)
{
    return path.startsWith(QLatin1Char(':'));
}

// Qt gives a cut JPEG file as a good image with a gray or an empty lower part, so only the file shows the loss.
static bool
isJpegCut(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    auto const byte = [&file]() {
        char c = 0;
        return file.getChar(&c) ? int(uchar(c)) : -1;
    };
    if (byte() != 0xFF || byte() != 0xD8) {
        return false;
    }
    // The end mark of a thumbnail in the header is not the end of the image, so the search starts after the header.
    for (;;) {
        int marker = byte();
        while (marker == 0xFF) {
            marker = byte();
        }
        if (marker == 0xDA) {
            break;
        }
        int const high = byte();
        int const low = byte();
        int const length = high * 256 + low;
        if (marker < 0 || low < 0 || length < 2 || !file.seek(file.pos() + length - 2) || byte() != 0xFF) {
            return file.atEnd();
        }
    }
    // The end mark is almost always in the last bytes, so only a file without it there is read in full.
    QByteArray const end_mark("\xFF\xD9", 2);
    qint64 const tail = 1024 * 1024;
    qint64 const image_start = file.pos();
    file.seek(std::max(image_start, file.size() - tail));
    if (file.readAll().contains(end_mark)) {
        return false;
    }
    file.seek(image_start);
    return !file.readAll().contains(end_mark);
}

void
ConsoleBatch::checkImageFiles()
{
    bool const json = CommandLine::get().isJsonProgress();
    std::set<QString> checked;
    int bad_files = 0;
    // The stages read only the images of --pages, so the other images can be missing.
    std::set<ImageId> selected_images;
    if (m_hasPageFilter) {
        for (PageId const& id : selectedPages(m_ptrPages->toPageSequence(PAGE_VIEW))) {
            selected_images.insert(id.imageId());
        }
    }
    PageSequence const images = m_ptrPages->toPageSequence(IMAGE_VIEW);
    for (PageInfo const& page : images) {
        QString const path = page.imageId().filePath();
        if (m_hasPageFilter && selected_images.count(page.imageId()) == 0) {
            continue;
        }
        if (isResourcePath(path) || !checked.insert(path).second) {
            continue;
        }
        QFileInfo const file(path);
        QString const native_path = QDir::toNativeSeparators(file.absoluteFilePath());
        QString error;
        if (!file.exists()) {
            std::cerr << "Error: The image file does not exist: "
                      << native_path.toLocal8Bit().constData() << std::endl;
            error = QStringLiteral("the image file does not exist");
        } else if (!file.isFile() || !file.isReadable()) {
            std::cerr << "Error: The image file cannot be read: "
                      << native_path.toLocal8Bit().constData() << std::endl;
            error = QStringLiteral("the image file cannot be read");
        }
        if (error.isEmpty()) {
            if (isJpegCut(path)) {
                ++m_warnings;
                std::cerr << "Warning: The JPEG file has no end, so a part of the image is probably lost: "
                          << native_path.toLocal8Bit().constData() << std::endl;
                if (json) {
                    QJsonObject ev;
                    ev["event"] = QStringLiteral("warning");
                    ev["warning"] = QStringLiteral("image_cut");
                    ev["image"] = file.fileName();
                    ev["image_path"] = native_path;
                    ev["message"] = QStringLiteral("The JPEG file has no end, so a part of the image is probably lost.");
                    printJsonLine(ev);
                }
            }
            continue;
        }
        ++bad_files;
        ++m_pageErrors;
        if (json) {
            // The CLI does this test before the first stage, thus the line has no stage and no page side.
            QJsonObject ev;
            ev["event"] = QStringLiteral("page_error");
            ev["image"] = file.fileName();
            ev["image_path"] = native_path;
            ev["error"] = error;
            printJsonLine(ev);
        }
    }

    if (bad_files > 0) {
        throw std::runtime_error(
            "Error: " + std::to_string(bad_files) + " image file(s) are missing or cannot be read. No page was processed."
        );
    }
}

// The first exception stops the start of new pages, and the other workers finish their current pages before it goes on.
static void
runPages(int const count, int const threads, std::function<void(int)> const& process_page)
{
    if (threads <= 1 || count <= 1) {
        for (int i = 0; i < count; ++i) {
            process_page(i);
        }
        return;
    }

    std::atomic<int> next(0);
    std::atomic<bool> stop(false);
    std::exception_ptr error;
    std::mutex error_mutex;
    std::vector<std::thread> workers;
    auto const join_all = [&]() {
        for (std::thread& worker : workers) {
            worker.join();
        }
    };
    try {
        for (int t = 0; t < std::min(threads, count); ++t) {
            workers.emplace_back([&]() {
#ifdef _OPENMP
                // The pages already use all the processor cores, so more OpenMP threads for each page only make it slower.
                omp_set_num_threads(1);
#endif
                for (int i = next++; i < count && !stop; i = next++) {
                    try {
                        process_page(i);
                    } catch (...) {
                        std::lock_guard<std::mutex> const lock(error_mutex);
                        if (!error) {
                            error = std::current_exception();
                        }
                        stop = true;
                    }
                }
            });
        }
    } catch (std::system_error const&) {
        // If the system refuses more threads, the workers that started do all the pages, or this thread does them.
        if (workers.empty()) {
            for (int i = 0; i < count; ++i) {
                process_page(i);
            }
            return;
        }
    } catch (...) {
        // Without the join, the destructor of a running std::thread stops the program.
        stop = true;
        join_all();
        throw;
    }
    join_all();
    if (error) {
        std::rethrow_exception(error);
    }
}

// The measured peak is about 20 bytes for each pixel of the output, or of the scan if the scan has more pixels.
static uint64_t const MEMORY_PER_PIXEL = 24;
static uint64_t const MIN_MEMORY_PER_PAGE = uint64_t(1) << 30;

static uint64_t
largestPixelCount(CommandLine const& cli, PageInfo const& page, output::Settings& output_settings)
{
    double const default_output_dpi = 600.0;
    Dpi const scan_dpi(page.metadata().dpi());
    Dpi output_dpi(cli.hasOutputDpi() ? cli.getOutputDpi() : output_settings.getParams(page.id()).outputDpi());
    double width = page.metadata().size().width();
    double height = page.metadata().size().height();
    // PdfReader renders each side of a page to at least this number of pixels, so a smaller size is still in points.
    double const min_rendered_side = 4000.0;
    bool const is_pdf = page.imageId().filePath().endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive);
    if (is_pdf && std::min(width, height) < min_rendered_side) {
        width *= scan_dpi.horizontal() / 72.0;
        height *= scan_dpi.vertical() / 72.0;
    }
    double const scan_pixels = width * height;
    if (scan_dpi.isNull()) {
        return static_cast<uint64_t>(scan_pixels);
    }
    double const x_scale = (output_dpi.isNull() ? default_output_dpi : output_dpi.horizontal()) / scan_dpi.horizontal();
    double const y_scale = (output_dpi.isNull() ? default_output_dpi : output_dpi.vertical()) / scan_dpi.vertical();
    return static_cast<uint64_t>(scan_pixels * std::max(1.0, x_scale * y_scale));
}

static uint64_t
memoryPerPage(CommandLine const& cli, ProjectPages const& pages, output::Settings& output_settings)
{
    uint64_t memory_per_page = MIN_MEMORY_PER_PAGE;
    for (PageInfo const& page : pages.toPageSequence(PAGE_VIEW)) {
        memory_per_page = std::max(memory_per_page, largestPixelCount(cli, page, output_settings) * MEMORY_PER_PIXEL);
    }
    return memory_per_page;
}

// The pages in work have priority, and half of the other free memory stays for other programs.
static uint64_t
imageCacheBytes(CommandLine const& cli, ProjectPages const& pages, output::Settings& output_settings, int const threads)
{
    if (sizeof(void*) <= 4) {
        return 0;
    }
    uint64_t const max_bytes = uint64_t(2) << 30;
    uint64_t const free_bytes = freeMemoryBytes();
    uint64_t const work_bytes = threads * memoryPerPage(cli, pages, output_settings);
    return free_bytes > work_bytes ? std::min(max_bytes, (free_bytes - work_bytes) / 2) : 0;
}

static int
autoThreadCount(CommandLine const& cli, ProjectPages const& pages, output::Settings& output_settings, int const max_threads)
{
    if (sizeof(void*) <= 4) {
        // The address space of a 32-bit process is smaller than the free memory.
        return 1;
    }
    uint64_t const pages_in_memory = freeMemoryBytes() / memoryPerPage(cli, pages, output_settings);
    return static_cast<int>(std::max<uint64_t>(1, std::min<uint64_t>(pages_in_memory, max_threads)));
}

// Images with the same name in different folders share one output file, and two threads must not write it at the same time.
static bool
hasSharedOutputFiles(ProjectPages const& pages, OutputFileNameGenerator const& file_names)
{
    std::set<QString> names;
    for (PageInfo const& page : pages.toPageSequence(PAGE_VIEW)) {
        // Some file systems do not see a difference between upper and lower case.
        if (!names.insert(file_names.fileNameFor(page.id()).toLower()).second) {
            return true;
        }
    }
    return false;
}

static int
threadCount(
    CommandLine const& cli, ProjectPages const& pages,
    OutputFileNameGenerator const& file_names, output::Settings& output_settings)
{
    // The GUI thread pool has the same limit, because each page needs much memory.
    int const max_threads = WorkerThreadPool::maxThreadCount();
    QString const value = cli.threads();
    if (!cli.hasThreads() || value == QLatin1String("auto") || value == QLatin1String("0")) {
        return hasSharedOutputFiles(pages, file_names) ? 1 : autoThreadCount(cli, pages, output_settings, max_threads);
    }
    bool ok = false;
    int const threads = value.toInt(&ok);
    if (!ok || threads < 1) {
        throw std::runtime_error("Error: --threads needs a number of 0 or more, or auto.");
    }
    return hasSharedOutputFiles(pages, file_names) ? 1 : std::min(threads, max_threads);
}

// The pages of one image stay in one thread and share the QImage, so that they can use one loaded image.
static void
runPagesByImage(
    ProjectPages const& project_pages, std::set<PageId> const& selection, int const threads,
    std::function<void(PageInfo const&, QImage&)> const& process_page)
{
    std::vector<std::vector<PageInfo> > images;
    for (PageInfo const& page : project_pages.toPageSequence(PAGE_VIEW)) {
        if (selection.count(page.id()) == 0) {
            continue;
        }
        if (images.empty() || !(images.back().front().imageId() == page.imageId())) {
            images.emplace_back();
        }
        images.back().push_back(page);
    }
    runPages(static_cast<int>(images.size()), threads, [&](int const index) {
        QImage image;
        for (PageInfo const& page : images[index]) {
            process_page(page, image);
        }
    });
}

// process the image vector **images** and save output to **output_dir**
void
ConsoleBatch::process()
{
    CommandLine const& cli = CommandLine::get();

    // get first filter id
    int startFilterIdx = m_ptrStages->fixOrientationFilterIdx();
    if (cli.hasStartFilterIdx()) {
        unsigned int sf = cli.getStartFilterIdx();
        if (sf >= m_ptrStages->filters().size()) {
            throw std::runtime_error("Start filter out of range");
        }
        startFilterIdx = sf;
    }

    // get last filter id
    int endFilterIdx = m_ptrStages->outputFilterIdx();
    if (cli.hasEndFilterIdx()) {
        unsigned int ef = cli.getEndFilterIdx();
        if (ef >= m_ptrStages->filters().size()) {
            throw std::runtime_error("End filter out of range");
        }
        endFilterIdx = ef;
    }

    if (cli.hasBwMethod()) {
        // Check the name before the first filter, so that a typo does not stop a long run at its end.
        bool known = false;
        output::BlackWhiteOptions::parseThresholdMethod(cli.getBwMethod(), &known);
        if (!known) {
            throw std::runtime_error("Error: --bw-method must be otsu, sauvola, wolf, window, bradley, grad or edgediv.");
        }
    }

    if (cli.hasDespeckle() && !cli.isDespeckleLevelKnown()) {
        throw std::runtime_error("Error: --despeckle must be off, cautious, normal or aggressive.");
    }

    int const split_idx = m_ptrStages->pageSplitFilterIdx();
    bool const split_in_run = startFilterIdx <= split_idx && endFilterIdx >= split_idx;
    // A load error ends the run early, but a missing preview is a note only when the user asked for a run without filter 4.
    m_runEndsBeforeSelectContent = endFilterIdx < m_ptrStages->selectContentFilterIdx();

    // Read --pages before the file check, because only the images of the selected pages must exist.
    if (cli.hasPages()) {
        parsePageFilter(cli.pages(), split_in_run);
    }

    if (cli.hasLayoutDirection() && cli.getLayoutDirection() != m_ptrPages->layoutDirection()) {
        changeLayoutDirection(cli.getLayoutDirection());
    }

    if (cli.hasFillZone()) {
        // A split in a later run makes new pages, and the zones of the whole image would be lost.
        if (startFilterIdx > m_ptrStages->outputFilterIdx() || endFilterIdx < m_ptrStages->outputFilterIdx()) {
            throw std::runtime_error("Error: --fill-zone needs filter 6 in the run.");
        }
        parseFillZones(cli.fillZone());
    }

    // Stop before the filters write output or change settings, because these images will fail later.
    checkImageFiles();

    // Filter 2 can move the split line of both halves, so the other half also needs the later filters.
    if (m_hasPageFilter && split_in_run) {
        for (PageId const& id : m_filterPages) {
            m_filterImages.insert(id.imageId());
        }
        m_filterPages.clear();
    }

    m_pagesLeft = true;
    if (startFilterIdx <= endFilterIdx) {
        // The automask and the thumbnails need the cache directory, and the GUI makes it at project load.
        Utils::maybeCreateCacheDir(m_outFileNameGen.outDir());
        // The thumbnail cache makes its own directory only when it starts.
        m_ptrThumbnailCache = Utils::createThumbnailCache(m_outFileNameGen.outDir());
    }

    bool const json = cli.isJsonProgress();
    int const threads = threadCount(
        cli, *m_ptrPages, m_outFileNameGen, *m_ptrStages->outputFilter()->getSettings()
    );
    LoadedImageCache image_cache(
        imageCacheBytes(cli, *m_ptrPages, *m_ptrStages->outputFilter()->getSettings(), threads)
    );
    std::set<ImageId> failed_images;
    int failed_pages = 0;
    // A page without an image has no real parameters, and default ones would change the statistics of the other pages.
    auto const loaded_pages = [&failed_images](PageSequence const& all) {
        PageSequence loaded;
        for (PageInfo const& page : all) {
            if (failed_images.count(page.imageId()) == 0) {
                loaded.append(page);
            }
        }
        return loaded;
    };

    // run filters
    for (int j = startFilterIdx; j <= endFilterIdx; j++) {
        if (cli.isVerbose()) {
            std::cout << "Filter: " << (j + 1) << "\n";
        }

        // Pages outside --pages still count in the aggregate size, as in a GUI batch from the current page.
        bool const check_agg_size = m_hasPageFilter && j == m_ptrStages->pageLayoutFilterIdx();
        // At the output stage, a page without current page layout settings changes the aggregate size, and other pages can then have the old size.
        bool const check_output_agg_size = j == m_ptrStages->outputFilterIdx();
        QSizeF const agg_size_before = (check_agg_size || check_output_agg_size)
                                       ? m_ptrStages->pageLayoutFilter()->getSettings()->getAggregateHardSizeMM()
                                       : QSizeF();

        // process pages
        PageSequence page_sequence = m_ptrPages->toPageSequence(PAGE_VIEW);
        std::set<PageId> const selection = selectedPages(loaded_pages(page_sequence));
        // These two filters need no image for their options, and a repaired scan must have the options later.
        setupFilter(j, j >= m_ptrStages->pageLayoutFilterIdx() ? selectedPages(page_sequence) : selection);

        // The JSON index is the position in the project pages of this stage, and a split in this run can change it.
        std::vector<PageInfo> pages;
        std::vector<int> project_indexes;
        std::map<ImageId, int> pages_left;
        int project_index = 0;
        for (PageInfo const& page : page_sequence) {
            if (selection.count(page.id()) != 0) {
                pages.push_back(page);
                project_indexes.push_back(project_index);
                ++pages_left[page.imageId()];
            }
            ++project_index;
        }
        int const num_pages = int(pages.size());
        // An inserted empty page has no image, so it cannot show that a scan loaded.
        int const num_scans = int(std::count_if(pages.begin(), pages.end(), [](PageInfo const& page) {
            return !isResourcePath(page.imageId().filePath());
        }));
        if (json) {
            QJsonObject ev;
            ev["event"] = QStringLiteral("stage_start");
            ev["stage"] = j + 1;
            ev["name"] = stageName(j);
            ev["pages"] = num_pages;
            printJsonLine(ev);
        }

        bool const auto_rotation = j == m_ptrStages->outputFilterIdx() && cli.isOutputRotationAuto();
        std::mutex mutex;
        int const failed_before = failed_pages;
        auto process_page = [&](int const page_index) {
            PageInfo const& page = pages[page_index];
            QJsonObject ev;
            if (json) {
                ev["stage"] = j + 1;
                ev["name"] = stageName(j);
                ev["index"] = project_indexes[page_index];
                ev["pages"] = num_pages;
                ev["image"] = QFileInfo(page.imageId().filePath()).fileName();
                if (page.imageId().isMultiPageFile()) {
                    ev["image_page"] = page.imageId().page();
                }
                ev["side"] = page.id().subPageAsString();
            }

            IntrusivePtr<LoadFileTask> bgTask;
            IntrusivePtr<output::Task> output_task;
            {
                std::lock_guard<std::mutex> const lock(mutex);
                if (cli.isVerbose()) {
                    std::cout << "\tProcessing: " << page.imageId().filePath().toLocal8Bit().constData() << "\n";
                }
                bgTask = createCompositeTask(page, j, &output_task);
                bgTask->setImageCache(&image_cache);
            }
            FilterResultPtr result;
            imageproc::OrientationResult rotation_result;
            bool output_reused = false;
            try {
                result = (*bgTask)();
                output_reused = output_task && output_task->outputReused();
                // The detector needs the finished page, thus a page that must turn goes through the output stage again.
                if (auto_rotation && !bgTask->loadFailed() && detectOutputRotation(page.id(), rotation_result)) {
                    IntrusivePtr<LoadFileTask> again_task;
                    {
                        std::lock_guard<std::mutex> const lock(mutex);
                        again_task = createCompositeTask(page, j);
                        again_task->setImageCache(&image_cache);
                    }
                    result = (*again_task)();
                    output_reused = false;
                }
            } catch (std::exception const& e) {
                std::lock_guard<std::mutex> const lock(mutex);
                ++m_pageErrors;
                if (json) {
                    ev["event"] = QStringLiteral("page_error");
                    ev["error"] = QString::fromLocal8Bit(e.what());
                    printJsonLine(ev);
                }
                throw;
            }

            std::lock_guard<std::mutex> const lock(mutex);
            // After the last filter, only the other page of the same scan can use the image again.
            if (--pages_left[page.imageId()] == 0 && j == endFilterIdx) {
                image_cache.remove(page.imageId());
            }
            if (auto_rotation && !bgTask->loadFailed()) {
                m_outputRotationResults[page.id()] = rotation_result;
            }
            bool const load_error = bgTask->loadFailed() && !isResourcePath(page.imageId().filePath());
            if (load_error) {
                std::cerr << "Error: The image cannot be loaded: "
                          << QDir::toNativeSeparators(QFileInfo(page.imageId().filePath()).absoluteFilePath()).toLocal8Bit().constData();
                if (page.imageId().isMultiPageFile()) {
                    std::cerr << " (page " << page.imageId().page() << ")";
                }
                std::cerr << std::endl;
                failed_images.insert(page.imageId());
                ++failed_pages;
                ++m_pageErrors;
            }
            if (!json) {
                return;
            }
            if (load_error) {
                ev["event"] = QStringLiteral("page_error");
                ev["error"] = QStringLiteral("cannot load the image");
            } else {
                ev["event"] = QStringLiteral("page_done");
                // The CLI has no image for an inserted empty page, so the output stage does not run for it.
                if (output_task && !bgTask->loadFailed()) {
                    ev["skipped"] = output_reused;
                }
                QJsonObject const res(pageResult(j, page.id()));
                for (QJsonObject::const_iterator it = res.constBegin(); it != res.constEnd(); ++it) {
                    ev.insert(it.key(), it.value());
                }
            }
            printJsonLine(ev);
        };
        runPages(num_pages, threads, process_page);
        if (failed_pages > failed_before && failed_pages - failed_before == num_scans) {
            // No page is left for the later filters, so the run ends here as with --end-filter.
            endFilterIdx = j;
            m_pagesLeft = false;
            break;
        }

        if ((check_agg_size || check_output_agg_size) &&
                agg_size_before != m_ptrStages->pageLayoutFilter()->getSettings()->getAggregateHardSizeMM()) {
            QString const message = check_agg_size
                                    ? QStringLiteral("The aggregate page size changed. The pages that are not in --pages"
                                                     " keep their old output size. Run stages 5-6 on all pages to make the sizes equal again.")
                                    : QStringLiteral("The aggregate page size changed in stage 6, because some pages had no current"
                                                     " page layout settings. Some pages can have the old output size. Run stages 5-6 again.");
            ++m_warnings;
            std::cerr << "Warning: " << message.toLocal8Bit().constData() << std::endl;
            if (json) {
                QJsonObject ev;
                ev["event"] = QStringLiteral("warning");
                ev["stage"] = j + 1;
                ev["name"] = stageName(j);
                ev["warning"] = QStringLiteral("aggregate_size_changed");
                ev["message"] = message;
                printJsonLine(ev);
            }
        }
    }

    // setup rest filters with params from cli
    PageSequence const all_pages = m_ptrPages->toPageSequence(PAGE_VIEW);
    for (int j = endFilterIdx + 1; j <= m_ptrStages->count(); j++) {
        setupFilter(j, selectedPages(j >= m_ptrStages->pageLayoutFilterIdx() ? all_pages : loaded_pages(all_pages)));
    }

    reportLostFillZones();

    // update statistics for executed filters
    PageSequence const project_pages = loaded_pages(m_ptrPages->toPageSequence(PAGE_VIEW));
    for (int j = 0; j <= endFilterIdx; j++) {
        m_ptrStages->filterAt(j)->updateStatistics(project_pages);
    }

    if (failed_pages > 0) {
        throw PageLoadError("Error: " + std::to_string(failed_pages) + " page(s) failed because their images cannot be loaded.");
    }
}

int
ConsoleBatch::renderPreviews(QString const& directory, int const max_size)
{
    CommandLine const& cli = CommandLine::get();
    QDir const dir(directory);
    if (!dir.mkpath(".")) {
        throw std::runtime_error("Unable to create the preview directory.");
    }

    IntrusivePtr<fix_orientation::CacheDrivenTask> const task(createCollectTask(*m_ptrStages));
    select_content::Settings& sc_settings = *m_ptrStages->selectContentFilter()->getSettings();

    QSettings const settings;
    QColor const content_color(
        settings.value(_key_content_sel_content_color, _key_content_sel_content_color_def).toString()
    );

    int failures = 0;
    int const threads = threadCount(cli, *m_ptrPages, m_outFileNameGen, *m_ptrStages->outputFilter()->getSettings());
    std::mutex mutex;
    auto const render_page = [&](PageInfo const& page, QImage& image) {
        // The cache tasks, the file names and the messages use data that all pages share.
        std::unique_lock<std::mutex> lock(mutex);
        QString const file_name(
            QFileInfo(m_outFileNameGen.fileNameFor(page.id())).completeBaseName() + ".png"
        );

        PreviewCollector collector;
        if (!collectPage(*task, sc_settings, page, collector)) {
            // A run that ends before filter 4 cannot make a content box, so only that run gives a note and not an error.
            if (m_runEndsBeforeSelectContent) {
                std::cerr << "Note: no preview for " << file_name.toLocal8Bit().constData()
                          << ", because filters 1-4 are not complete for this page." << std::endl;
            } else {
                std::cerr << "No preview for " << file_name.toLocal8Bit().constData()
                          << ": filters 1-4 are not complete for this page." << std::endl;
                ++failures;
            }
            return;
        }

        QRectF page_rect;
        std::unique_ptr<select_content::Params> const params(sc_settings.getPageParams(page.id()));
        if (params.get()) {
            page_rect = params->pageRect();
        }

        // The two pages of a split image use the same image, thus load it one time only.
        lock.unlock();
        if (image.isNull()) {
            image = ImageLoader::load(page.imageId());
        }
        if (image.isNull()) {
            lock.lock();
            std::cerr << "Unable to load " << page.imageId().filePath().toLocal8Bit().constData() << std::endl;
            ++failures;
            return;
        }

        QImage const preview(
            renderPreview(image, collector.xform(), page_rect, collector.contentRect(), content_color, max_size)
        );
        QString const path(dir.filePath(file_name));
        bool const saved = preview.save(path, "PNG");
        lock.lock();
        if (!saved) {
            std::cerr << "Unable to write " << path.toLocal8Bit().constData() << std::endl;
            ++failures;
        } else if (cli.isVerbose()) {
            std::cout << "Preview: " << path.toLocal8Bit().constData() << "\n";
        }
    };
    // The other pages did not change in this run, so their previews are not necessary.
    runPagesByImage(*m_ptrPages, selectedPages(m_ptrPages->toPageSequence(PAGE_VIEW)), threads, render_page);

    return failures;
}

int
ConsoleBatch::dumpMasks(QString const& directory, bool& write_failed)
{
    CommandLine const& cli = CommandLine::get();
    QDir const dir(directory);
    if (!dir.mkpath(".")) {
        throw std::runtime_error("Unable to create the mask directory.");
    }

    IntrusivePtr<fix_orientation::CacheDrivenTask> const task(createCollectTask(*m_ptrStages));
    select_content::Settings& sc_settings = *m_ptrStages->selectContentFilter()->getSettings();
    NullTaskStatus const status;

    int failures = 0;
    int const threads = threadCount(cli, *m_ptrPages, m_outFileNameGen, *m_ptrStages->outputFilter()->getSettings());
    std::mutex mutex;
    auto const dump_page = [&](PageInfo const& page, QImage& image) {
        QString stem;
        QString error;
        bool page_write_failed = false;
        try {
            PreviewCollector collector;
            std::unique_ptr<select_content::Params> params;
            {
                // The cache tasks and the file names use data that all pages share.
                std::lock_guard<std::mutex> const lock(mutex);
                stem = QFileInfo(m_outFileNameGen.fileNameFor(page.id())).completeBaseName();
                if (collectPage(*task, sc_settings, page, collector)) {
                    params = sc_settings.getPageParams(page.id());
                }
            }
            if (!params.get()) {
                throw std::runtime_error("filters 1-4 are not complete for this page");
            }

            // The two pages of a split image use the same image, thus load it one time only.
            if (image.isNull()) {
                image = ImageLoader::load(page.imageId());
            }
            if (image.isNull()) {
                throw std::runtime_error("cannot load the image");
            }

            // Filter 4 gets the image with the transformation of filter 3, so the masks repeat that step.
            ImageTransformation const& xform = collector.xform();
            FilterData data(FilterData(page.imageId().filePath(), image), xform);
            data.setBlackOnWhite(params->dependencies().isBlackOnWhite());

            // Use the same image as select_content::Task, so that the mask is the one that the content snap uses.
            ContentMask const content_mask(data.grayImageBlackOnWhite(), xform, status);
            if (content_mask.isNull()) {
                throw std::runtime_error("the page area is empty");
            }
            select_content::ContentBoxFinder::Masks finder_masks;
            // The search for the content box takes most of the time, and only the text and garbage masks need it.
            if (!cli.hasDumpContentMaskOnly()) {
                select_content::ContentBoxFinder::findContentBox(status, data, params->pageRect(), 0, &finder_masks);
            }

            ImageTransformation xform150(xform);
            xform150.preScaleToDpi(Dpi(150, 150));
            QRect const mask_rect(xform150.resultingRect().toRect());
            QTransform const original_to_mask(
                xform150.transform() * QTransform::fromTranslate(-mask_rect.left(), -mask_rect.top())
            );
            QTransform const page_to_mask(xform.transformBack() * original_to_mask);

            QJsonObject files;
            QString const content_file(stem + "_content.png");
            if (!saveMask(content_mask.image(), dir.filePath(content_file))) {
                page_write_failed = true;
                throw std::runtime_error("cannot write " + std::string(content_file.toLocal8Bit().constData()));
            }
            files["content"] = content_file;
            if (!finder_masks.text.isNull()) {
                QString const text_file(stem + "_text.png");
                if (!saveMask(finder_masks.text, dir.filePath(text_file))) {
                    page_write_failed = true;
                    throw std::runtime_error("cannot write " + std::string(text_file.toLocal8Bit().constData()));
                }
                files["text"] = text_file;
            }
            if (!finder_masks.garbage.isNull()) {
                QString const garbage_file(stem + "_garbage.png");
                if (!saveMask(finder_masks.garbage, dir.filePath(garbage_file))) {
                    page_write_failed = true;
                    throw std::runtime_error("cannot write " + std::string(garbage_file.toLocal8Bit().constData()));
                }
                files["garbage"] = garbage_file;
            }

            QJsonObject size;
            size["width"] = image.width();
            size["height"] = image.height();
            QJsonObject dpi;
            dpi["x"] = xform.origDpi().horizontal();
            dpi["y"] = xform.origDpi().vertical();
            QJsonObject mask;
            mask["width"] = content_mask.image().width();
            mask["height"] = content_mask.image().height();
            mask["dpi"] = 150;
            mask["files"] = files;

            QJsonObject transforms;
            transforms["original_to_page"] = transformToJson(xform.transform());
            transforms["original_to_mask"] = transformToJson(original_to_mask);
            transforms["page_to_mask"] = transformToJson(page_to_mask);

            QRectF const& content_rect = params->contentRect();
            QJsonObject page_box;
            page_box["page"] = rectToJson(params->pageRect());
            page_box["mask"] = rectToJson(page_to_mask.mapRect(params->pageRect()));
            QJsonObject content_box;
            content_box["empty"] = content_rect.isEmpty();
            if (!content_rect.isEmpty()) {
                content_box["page"] = rectToJson(content_rect);
                content_box["mask"] = rectToJson(page_to_mask.mapRect(content_rect));
            }

            QJsonObject out;
            out["stem"] = stem;
            out["image"] = QFileInfo(page.imageId().filePath()).absoluteFilePath();
            out["image_page"] = page.imageId().page();
            out["sub_page"] = page.id().subPageAsString();
            out["image_size"] = size;
            out["dpi"] = dpi;
            out["rotation"] = xform.preRotation().toDegrees();
            out["deskew_angle"] = xform.postRotation();
            out["crop_area"] = polygonToJson(xform.preCropArea());
            out["crop_area_mask"] = polygonToJson(page_to_mask.map(xform.resultingPreCropArea()));
            out["mask"] = mask;
            out["transforms"] = transforms;
            out["page_box"] = page_box;
            out["content_box"] = content_box;
            out["content_mode"] = params->mode() == MODE_AUTO ? QStringLiteral("auto") : QStringLiteral("manual");

            QFile json_file(dir.filePath(stem + ".json"));
            if (!json_file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                    || json_file.write(QJsonDocument(out).toJson(QJsonDocument::Indented)) < 0) {
                page_write_failed = true;
                throw std::runtime_error("cannot write " + std::string((stem + ".json").toLocal8Bit().constData()));
            }
            if (cli.isVerbose()) {
                std::lock_guard<std::mutex> const lock(mutex);
                std::cout << "Masks: " << dir.filePath(stem).toLocal8Bit().constData() << "\n";
            }
        } catch (std::exception const& e) {
            error = QString::fromLocal8Bit(e.what());
        }

        if (!error.isEmpty()) {
            std::lock_guard<std::mutex> const lock(mutex);
            write_failed = write_failed || page_write_failed;
            ++failures;
            ++m_warnings;
            std::cerr << "Warning: no masks for " << stem.toLocal8Bit().constData() << ": "
                      << error.toLocal8Bit().constData() << std::endl;
            if (cli.isJsonProgress()) {
                QJsonObject ev;
                ev["event"] = QStringLiteral("warning");
                ev["warning"] = QStringLiteral("dump_masks_failed");
                ev["image"] = QFileInfo(page.imageId().filePath()).fileName();
                ev["side"] = page.id().subPageAsString();
                ev["message"] = QStringLiteral("No masks for %1: %2").arg(stem, error);
                printJsonLine(ev);
            }
        }
    };

    runPagesByImage(*m_ptrPages, selectedPages(m_ptrPages->toPageSequence(PAGE_VIEW)), threads, dump_page);

    return failures;
}

int
ConsoleBatch::listOutsideContent()
{
    struct Row {
        // The 0-based page number in the project, because file names can repeat.
        int index;
        QString image;
        // The page in a file with more than one page, or 0 for other files.
        int image_page;
        QString side;
        OutsideContent found;
        std::vector<QRect> rects;
    };

    CommandLine const& cli = CommandLine::get();
    IntrusivePtr<fix_orientation::CacheDrivenTask> const task(createCollectTask(*m_ptrStages));
    select_content::Settings& sc_settings = *m_ptrStages->selectContentFilter()->getSettings();
    NullTaskStatus const status;

    int failures = 0;
    int const threads = threadCount(cli, *m_ptrPages, m_outFileNameGen, *m_ptrStages->outputFilter()->getSettings());
    std::mutex mutex;
    std::map<PageId, Row> rows;
    PageSequence const pages(m_ptrPages->toPageSequence(PAGE_VIEW));
    std::map<PageId, int> indexes;
    for (PageInfo const& page : pages) {
        indexes.insert(std::make_pair(page.id(), static_cast<int>(indexes.size())));
    }
    auto const search_page = [&](PageInfo const& page, QImage& image) {
        Row row;
        row.index = indexes.at(page.id());
        row.image = QFileInfo(page.imageId().filePath()).fileName();
        row.image_page = page.imageId().isMultiPageFile() ? page.imageId().page() : 0;
        row.side = page.id().subPageAsString();
        QString error;
        try {
            PreviewCollector collector;
            std::unique_ptr<select_content::Params> params;
            {
                // The cache tasks use data that all pages share.
                std::lock_guard<std::mutex> const lock(mutex);
                if (collectPage(*task, sc_settings, page, collector)) {
                    params = sc_settings.getPageParams(page.id());
                }
            }
            if (!params.get()) {
                throw std::runtime_error("filters 1-4 are not complete for this page");
            }

            // The two pages of a split image use the same image, thus load it one time only.
            if (image.isNull()) {
                image = ImageLoader::load(page.imageId());
            }
            if (image.isNull()) {
                throw std::runtime_error("cannot load the image");
            }

            FilterData data(FilterData(page.imageId().filePath(), image), collector.xform());
            data.setBlackOnWhite(params->dependencies().isBlackOnWhite());
            ContentMask const mask(data.grayImageBlackOnWhite(), collector.xform(), status);
            if (mask.isNull()) {
                throw std::runtime_error("the page area is empty");
            }
            row.found = mask.findOutsideContent(params->contentRect());
            for (QRect const& block : row.found.blocks) {
                row.rects.push_back(mask.toPageRect(block).toAlignedRect());
            }
        } catch (std::exception const& e) {
            error = QString::fromLocal8Bit(e.what());
        }

        std::lock_guard<std::mutex> const lock(mutex);
        if (error.isEmpty()) {
            if (!row.rects.empty()) {
                rows[page.id()] = row;
            }
            return;
        }
        ++failures;
        ++m_warnings;
        QString const message(QStringLiteral("No search for outside content in #%1 %2: %3").arg(row.index).arg(row.image, error));
        std::cerr << "Warning: " << message.toLocal8Bit().constData() << std::endl;
        if (cli.isJsonProgress()) {
            QJsonObject ev;
            ev["event"] = QStringLiteral("warning");
            ev["warning"] = QStringLiteral("outside_content_failed");
            ev["index"] = row.index;
            ev["image"] = row.image;
            if (row.image_page > 0) {
                ev["image_page"] = row.image_page;
            }
            ev["side"] = row.side;
            ev["message"] = message;
            printJsonLine(ev);
        }
    };

    runPagesByImage(*m_ptrPages, selectedPages(pages), threads, search_page);

    // The page order decides between pages with the same amount of ink.
    std::vector<Row const*> sorted;
    for (PageInfo const& page : pages) {
        std::map<PageId, Row>::const_iterator const it(rows.find(page.id()));
        if (it != rows.end()) {
            sorted.push_back(&it->second);
        }
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](Row const* lhs, Row const* rhs) {
        return lhs->found.ink > rhs->found.ink;
    });

    // The mask has 150 DPI.
    double const mm2_per_pixel = (25.4 / 150) * (25.4 / 150);
    for (Row const* row : sorted) {
        double const ink_mm2 = QString::number(row->found.ink * mm2_per_pixel, 'f', 2).toDouble();
        if (cli.isJsonProgress()) {
            QJsonArray blocks;
            for (QRect const& r : row->rects) {
                blocks << rectToJson(r);
            }
            QJsonObject ev;
            ev["event"] = QStringLiteral("outside_content");
            ev["index"] = row->index;
            ev["image"] = row->image;
            if (row->image_page > 0) {
                ev["image_page"] = row->image_page;
            }
            ev["side"] = row->side;
            ev["ink_mm2"] = ink_mm2;
            ev["blocks"] = blocks;
            printJsonLine(ev);
        } else {
            std::cout << "Outside content: #" << row->index << " " << row->image.toLocal8Bit().constData();
            if (row->image_page > 0) {
                std::cout << " page " << row->image_page;
            }
            if (row->side != QLatin1String("single")) {
                std::cout << " (" << row->side.toLocal8Bit().constData() << ")";
            }
            std::cout << ", " << ink_mm2 << " mm2:";
            for (QRect const& r : row->rects) {
                std::cout << " " << r.x() << "," << r.y() << "," << r.width() << "," << r.height();
            }
            std::cout << "\n";
        }
    }
    std::cout.flush();

    return failures;
}

void
ConsoleBatch::changeLayoutDirection(Qt::LayoutDirection const direction)
{
    // The new direction renames the output files of all split pages, but --pages promises to keep the other pages.
    if (m_hasPageFilter) {
        throw std::runtime_error("--layout-direction changes all pages of the project, so use it without --pages.");
    }

    // The GUI names an empty page after the half of an image before it, for example 0001_2R&ep1000.
    static QRegularExpression const empty_page_rx("_[12]([LR])&ep\\d+$");

    int old_files = 0;
    for (PageInfo const& page : m_ptrPages->toPageSequence(PAGE_VIEW)) {
        ImageId const& image_id = page.imageId();
        QString name;
        int label = 0;
        QRegularExpressionMatch empty_page;
        if (page.id().subPage() == PageId::SINGLE_PAGE) {
            m_ptrDisambiguator->getLabelAndOverridenFilename(image_id.filePath(), image_id.page(), label, name);
            empty_page = empty_page_rx.match(name);
            if (!empty_page.hasMatch()) {
                continue;
            }
        }
        if (QFile::exists(m_outFileNameGen.filePathFor(page.id()))) {
            ++old_files;
        }
        if (empty_page.hasMatch()) {
            // The number is the position in the spread and stays, thus only the letter of the half changes.
            name.replace(empty_page.capturedStart(1), 1, empty_page.captured(1) == "L" ? "R" : "L");
            m_ptrDisambiguator->registerFile(image_id.filePath(), image_id.page(), &name);
        }
        // A file from an earlier direction can have the new name, so filter 6 must write each file again.
        m_ptrStages->outputFilter()->getSettings()->removeOutputParams(page.id());
    }

    m_ptrPages->setLayoutDirection(direction);
    m_outFileNameGen = OutputFileNameGenerator(m_ptrDisambiguator, m_outFileNameGen.outDir(), direction);

    if (old_files > 0) {
        QString const message(QString(
            "The new layout direction changes the output file names, and %1 file(s) with the old names stay in the output directory."
        ).arg(old_files));
        ++m_warnings;
        std::cerr << "Warning: " << message.toLocal8Bit().constData() << std::endl;
        if (CommandLine::get().isJsonProgress()) {
            QJsonObject ev;
            ev["event"] = QStringLiteral("warning");
            ev["warning"] = QStringLiteral("old_output_files");
            ev["files"] = old_files;
            ev["message"] = message;
            printJsonLine(ev);
        }
    }
}

void
ConsoleBatch::parsePageFilter(QString const& value, bool const split_in_run)
{
    static QRegularExpression const index_rx("^#?(\\d+)(?:-(\\d+))?$");
    static QRegularExpression const file_rx("^(.+?)(?::([LRlr]))?$");
#ifdef _WIN32
    Qt::CaseSensitivity const cs = Qt::CaseInsensitive;
#else
    Qt::CaseSensitivity const cs = Qt::CaseSensitive;
#endif

    PageSequence const pages = m_ptrPages->toPageSequence(PAGE_VIEW);
    QStringList unknown;
    QStringList ambiguous;
    QStringList not_split;
    for (QString const& raw : value.split(';', QStringSkipEmptyParts)) {
        QString const item(raw.trimmed());
        if (item.isEmpty()) {
            continue;
        }
        bool found = false;
        QRegularExpressionMatch const index_m(index_rx.match(item));
        if (index_m.hasMatch()) {
            if (!item.startsWith('#')) {
                // A bare number that is also an image name without extension is probably a file, not an index.
                for (PageInfo const& page : pages) {
                    if (QFileInfo(page.imageId().filePath()).completeBaseName().compare(item, cs) == 0) {
                        ambiguous.append(item);
                        break;
                    }
                }
            }
            bool first_ok = false;
            bool last_ok = true;
            qulonglong const first = index_m.captured(1).toULongLong(&first_ok);
            qulonglong const last = index_m.captured(2).isEmpty()
                                    ? first : index_m.captured(2).toULongLong(&last_ok);
            if (first_ok && last_ok && first <= last && last < pages.numPages()) {
                for (qulonglong i = first; i <= last; ++i) {
                    PageId const& id = pages.pageAt(size_t(i)).id();
                    // Select the image, so that both halves stay selected if page_split cuts it in two later.
                    if (id.subPage() == PageId::SINGLE_PAGE) {
                        m_filterImages.insert(id.imageId());
                    } else {
                        m_filterPages.insert(id);
                    }
                }
                found = true;
            }
        } else {
            QRegularExpressionMatch const file_m(file_rx.match(item));
            QString want(QDir::cleanPath(QDir::fromNativeSeparators(file_m.captured(1))));
            while (want.startsWith("../")) {
                want.remove(0, 3);
            }
            QChar const side = file_m.captured(2).isEmpty() ? QChar() : file_m.captured(2).toUpper().at(0);
            // The pages of a multi-page file have one ImageId each, so count the files.
            std::set<QString> matched_files;
            bool unsplit_match = false;
            for (PageInfo const& page : pages) {
                // Compare the path to tell apart two scans with the same name in different folders.
                QString const file_path(QDir::fromNativeSeparators(page.imageId().filePath()));
                bool const same_file = want.contains('/')
                                       ? (file_path.compare(want, cs) == 0 ||
                                          file_path.endsWith(QChar('/') + want, cs))
                                       : want.compare(QFileInfo(file_path).fileName(), cs) == 0;
                if (!same_file) {
                    continue;
                }
                matched_files.insert(file_path);
                PageId::SubPage const sub_page = page.id().subPage();
                if (side.isNull()) {
                    m_filterImages.insert(page.imageId());
                    found = true;
                } else if (sub_page == PageId::SINGLE_PAGE) {
                    // When filter 2 can split the image in this run, an entry for one half selects the whole image.
                    if (split_in_run) {
                        m_filterImages.insert(page.imageId());
                        found = true;
                    } else {
                        unsplit_match = true;
                    }
                } else if ((side == 'L' && sub_page == PageId::LEFT_PAGE) ||
                           (side == 'R' && sub_page == PageId::RIGHT_PAGE)) {
                    m_filterPages.insert(page.id());
                    found = true;
                }
            }
            if (matched_files.size() > 1) {
                ambiguous.append(item);
            }
            // Some pages of a multi-page file can stay whole, so only an entry without a matched half gives this error.
            if (!found && unsplit_match) {
                not_split.append(item);
            }
        }
        if (!found && !not_split.contains(item)) {
            unknown.append(item);
        }
    }

    if (!not_split.isEmpty()) {
        throw std::runtime_error(
            ("Error: --pages: \"" + not_split.join("\", \"")
             + "\" is not split into halves; give the file without :L or :R, or include filter 2 in the run").toLocal8Bit().constData()
        );
    }
    if (!unknown.isEmpty()) {
        throw std::runtime_error(
            ("Error: --pages: no page matches \"" + unknown.join("\", \"") + "\"").toLocal8Bit().constData()
        );
    }
    if (!ambiguous.isEmpty()) {
        throw std::runtime_error(
            ("Error: --pages: more than one image matches \"" + ambiguous.join("\", \"")
             + "\"; give a longer path, or #<index> for a page index").toLocal8Bit().constData()
        );
    }
    if (m_filterPages.empty() && m_filterImages.empty()) {
        throw std::runtime_error("Error: --pages: the list is empty");
    }
    m_hasPageFilter = true;
}

std::set<PageId>
ConsoleBatch::selectedPages(PageSequence const& pages) const
{
    std::set<PageId> const current = pages.asPageIdSet();
    if (!m_hasPageFilter) {
        return current;
    }

    // A half that this run removed with a new split must not drop its image from the selection.
    std::set<ImageId> images(m_filterImages);
    for (PageId const& id : m_filterPages) {
        if (current.count(id) == 0) {
            images.insert(id.imageId());
        }
    }

    std::set<PageId> selection;
    for (PageId const& id : current) {
        if (m_filterPages.count(id) != 0 || images.count(id.imageId()) != 0) {
            selection.insert(id);
        }
    }
    return selection;
}

bool
ConsoleBatch::saveProject(QString const project_file)
{
    PageSequence const pages(m_ptrPages->toPageSequence(PAGE_VIEW));
    // A project without pages has no page to select, and pageAt() throws for it.
    if (pages.numPages() == 0) {
        std::cerr << "The project has no pages, so the CLI does not save it." << std::endl;
        return false;
    }
    PageInfo fpage = pages.pageAt(0);
    SelectedPage sPage(fpage.id(), IMAGE_VIEW);
    ProjectWriter writer(m_ptrPages, sPage, m_outFileNameGen);
    if (!writer.write(project_file, m_ptrStages->filters())) {
        std::cerr << "Cannot write the project file: " << project_file.toStdString() << std::endl;
        return false;
    }
    return true;
}

int
ConsoleBatch::pageCount() const
{
    return int(m_ptrPages->toPageSequence(PAGE_VIEW).numPages());
}

void
ConsoleBatch::printJsonLine(QJsonObject const& obj)
{
    // The JSON goes to the C stdout stream because the CLI sends std::cout text to stderr in this mode.
    QByteArray const line(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

QString
ConsoleBatch::stageName(int idx) const
{
    if (idx == m_ptrStages->fixOrientationFilterIdx()) {
        return QStringLiteral("fix_orientation");
    } else if (idx == m_ptrStages->pageSplitFilterIdx()) {
        return QStringLiteral("page_split");
    } else if (idx == m_ptrStages->deskewFilterIdx()) {
        return QStringLiteral("deskew");
    } else if (idx == m_ptrStages->selectContentFilterIdx()) {
        return QStringLiteral("select_content");
    } else if (idx == m_ptrStages->pageLayoutFilterIdx()) {
        return QStringLiteral("page_layout");
    } else if (idx == m_ptrStages->outputFilterIdx()) {
        return QStringLiteral("output");
    }
    return QString();
}

static QJsonObject
rectToJson(QRectF const& rect)
{
    QJsonObject obj;
    obj["x"] = rect.x();
    obj["y"] = rect.y();
    obj["width"] = rect.width();
    obj["height"] = rect.height();
    return obj;
}

static QJsonObject
lineToJson(QLineF const& line)
{
    QJsonObject obj;
    obj["x1"] = line.x1();
    obj["y1"] = line.y1();
    obj["x2"] = line.x2();
    obj["y2"] = line.y2();
    return obj;
}

static QJsonObject
marginsToJson(Margins const& margins)
{
    QJsonObject obj;
    obj["left"] = margins.left();
    obj["top"] = margins.top();
    obj["right"] = margins.right();
    obj["bottom"] = margins.bottom();
    return obj;
}

static QString
modeToString(AutoManualMode mode)
{
    return mode == MODE_MANUAL ? QStringLiteral("manual") : QStringLiteral("auto");
}

// A page without a decision gets null, so that a script can tell it from a decision for 0 degrees.
static void
addDetectionResult(QJsonObject& res, char const* key, imageproc::OrientationResult const& result)
{
    res[QLatin1String(key)] = result.isDecided() ? QJsonValue(result.angle()) : QJsonValue();
    res["confidence"] = std::round(result.confidence() * 1000.0) / 1000.0;
    res["reason"] = result.reason();
    // The shape of a scan without text shows why the book rotation was used or not.
    if (result.shapeAxis() >= 0) {
        res["shape_axis"] = result.shapeAxis();
    }
}

QJsonObject
ConsoleBatch::pageResult(int idx, PageId const& page_id) const
{
    QJsonObject res;
    if (idx == m_ptrStages->fixOrientationFilterIdx()) {
        res["rotation"] = m_ptrStages->fixOrientationFilter()->getSettings()
                          ->getRotationFor(page_id.imageId()).toDegrees();
        std::map<ImageId, imageproc::OrientationResult>::const_iterator const it(
            m_orientationResults.find(page_id.imageId()));
        if (it != m_orientationResults.end()) {
            addDetectionResult(res, "orientation_detected", it->second);
        }
    } else if (idx == m_ptrStages->pageSplitFilterIdx()) {
        page_split::Settings::Record const record(
            m_ptrStages->pageSplitFilter()->getSettings()->getPageRecord(page_id.imageId()));
        page_split::Params const* params = record.params();
        if (params) {
            page_split::PageLayout const& layout = params->pageLayout();
            res["layout"] = page_split::layoutTypeToString(layout.toLayoutType());
            res["split_mode"] = modeToString(params->splitLineMode());
            res["sub_pages"] = layout.numSubPages();
            QJsonArray cutters;
            for (int i = 0; i < layout.numCutters(); ++i) {
                cutters.append(lineToJson(layout.cutterLine(i)));
            }
            res["cutters"] = cutters;
        } else {
            res["layout"] = page_split::layoutTypeToString(record.combinedLayoutType());
        }
    } else if (idx == m_ptrStages->deskewFilterIdx()) {
        std::unique_ptr<deskew::Params> const params(
            m_ptrStages->deskewFilter()->getSettings()->getPageParams(page_id));
        if (params) {
            res["angle"] = params->deskewAngle();
            res["mode"] = modeToString(params->mode());
            if (!params->estimator().isEmpty()) {
                res["estimator"] = params->estimator();
            }
        }
    } else if (idx == m_ptrStages->selectContentFilterIdx()) {
        std::unique_ptr<select_content::Params> const params(
            m_ptrStages->selectContentFilter()->getSettings()->getPageParams(page_id));
        if (params) {
            res["content_rect"] = rectToJson(params->contentRect());
            res["page_rect"] = rectToJson(params->pageRect());
            res["mode"] = modeToString(params->mode());
        }
    } else if (idx == m_ptrStages->pageLayoutFilterIdx()) {
        page_layout::Settings const* settings = m_ptrStages->pageLayoutFilter()->getSettings();
        page_layout::Alignment const alignment(settings->getPageAlignment(page_id));
        MarginsWithAuto const margins(settings->getHardMarginsMM(page_id));
        QJsonObject margins_json(marginsToJson(margins));
        margins_json["auto"] = margins.isAutoMarginsEnabled();
        res["margins_mm"] = margins_json;
        QJsonObject align;
        align["vert"] = page_layout::Alignment::verticalToStr(alignment.vertical());
        align["hor"] = page_layout::Alignment::horizontalToStr(alignment.horizontal());
        align["null"] = alignment.isNull();
        res["alignment"] = align;
    } else if (idx == m_ptrStages->outputFilterIdx()) {
        output::Params const params(m_ptrStages->outputFilter()->getSettings()->getParams(page_id));
        QString const out_path(m_outFileNameGen.filePathFor(page_id));
        res["output_file"] = out_path;
        res["dpi"] = params.outputDpi().horizontal();
        switch (params.colorParams().colorMode()) {
        case output::ColorParams::BLACK_AND_WHITE:
            res["color_mode"] = QStringLiteral("bw");
            break;
        case output::ColorParams::COLOR_GRAYSCALE:
            res["color_mode"] = QStringLiteral("colorOrGray");
            break;
        case output::ColorParams::MIXED:
            res["color_mode"] = QStringLiteral("mixed");
            break;
        }
        output::GrayscaleFirst const grayscale_first = params.colorParams().colorGrayscaleOptions().grayscaleFirst();
        res["grayscale_first"] = grayscale_first == output::GRAYSCALE_FIRST_ON ? QStringLiteral("on")
                                 : grayscale_first == output::GRAYSCALE_FIRST_AUTO ? QStringLiteral("auto")
                                 : QStringLiteral("off");
        std::unique_ptr<output::OutputParams> const output_params(
            m_ptrStages->outputFilter()->getSettings()->getOutputParams(page_id));
        if (output_params && output_params->outputImageParams().grayscaleMeasured()) {
            res["grayscale_detected"] = output_params->outputImageParams().grayscaleDetected();
            double const chroma = output_params->outputImageParams().grayscaleChroma();
            // A null chroma means that the page had too few mid-tone pixels for a measurement.
            res["chroma"] = chroma >= 0.0 ? QJsonValue(qRound(chroma * 10.0) / 10.0) : QJsonValue();
        }
        if (params.outputRotation() != 0) {
            res["output_rotation"] = params.outputRotation();
        }
        std::map<PageId, imageproc::OrientationResult>::const_iterator const it(
            m_outputRotationResults.find(page_id));
        if (it != m_outputRotationResults.end()) {
            addDetectionResult(res, "output_rotation_detected", it->second);
        }
    }
    return res;
}

void
ConsoleBatch::setupFilter(int idx, std::set<PageId> allPages)
{
    if (idx == m_ptrStages->fixOrientationFilterIdx()) {
        setupFixOrientation(allPages);
    } else if (idx == m_ptrStages->pageSplitFilterIdx()) {
        setupPageSplit(allPages);
    } else if (idx == m_ptrStages->deskewFilterIdx()) {
        setupDeskew(allPages);
    } else if (idx == m_ptrStages->selectContentFilterIdx()) {
        setupSelectContent(allPages);
    } else if (idx == m_ptrStages->pageLayoutFilterIdx()) {
        setupPageLayout(allPages);
    } else if (idx == m_ptrStages->outputFilterIdx()) {
        setupOutput(allPages);
    }
}

void
ConsoleBatch::setupFixOrientation(std::set<PageId> allPages)
{
    IntrusivePtr<fix_orientation::Filter> fix_orientation = m_ptrStages->fixOrientationFilter();
    CommandLine const& cli = CommandLine::get();

    if (cli.hasOrientation() && cli.getOrientation() == CommandLine::AUTO_ORIENTATION) {
        setupAutoOrientation(allPages);
        return;
    }
    // The value "none" keeps the rotations of the project, as a run without the option does.
    if (cli.getOrientation() == CommandLine::TOP) {
        return;
    }

    for (PageId const& page : allPages) {

        OrthogonalRotation rotation;
        // FIX ORIENTATION FILTER
        if (cli.hasOrientation()) {
            switch (cli.getOrientation()) {
            case CommandLine::LEFT:
                rotation.prevClockwiseDirection();
                break;
            case CommandLine::RIGHT:
                rotation.nextClockwiseDirection();
                break;
            case CommandLine::UPSIDEDOWN:
                rotation.nextClockwiseDirection();
                rotation.nextClockwiseDirection();
                break;
            default:
                break;
            }
            fix_orientation->getSettings()->applyRotation(page.imageId(), rotation);
        }
    }
}

static OrthogonalRotation
rotationFromDegrees(int const degrees)
{
    OrthogonalRotation rotation;
    for (int i = 0; i < degrees / 90; ++i) {
        rotation.nextClockwiseDirection();
    }
    return rotation;
}

void
ConsoleBatch::setupAutoOrientation(std::set<PageId> const& pages)
{
    using imageproc::OrientationDetector;
    using imageproc::OrientationResult;

    CommandLine const& cli = CommandLine::get();
    std::set<ImageId> images;
    for (PageId const& page : pages) {
        if (!isResourcePath(page.imageId().filePath())) {
            images.insert(page.imageId());
        }
    }
    // With --pages, the other scans still vote for the book rotation, so that a sideways table keeps that rotation.
    std::set<ImageId> voters(images);
    if (m_hasPageFilter) {
        for (PageInfo const& page : m_ptrPages->toPageSequence(IMAGE_VIEW)) {
            if (!isResourcePath(page.imageId().filePath())) {
                voters.insert(page.imageId());
            }
        }
    }

    // The detector sees the whole scan before the split, so both pages of a spread get the same rotation.
    std::vector<ImageId> const ids(voters.begin(), voters.end());
    std::vector<OrientationResult> results(ids.size());
    int const threads = threadCount(cli, *m_ptrPages, m_outFileNameGen, *m_ptrStages->outputFilter()->getSettings());
    runPages(static_cast<int>(ids.size()), threads, [&](int const index) {
        ImageId const& image_id = ids[index];
        // One bad file must not stop the run, so it only gets no decision.
        try {
            QImage const image(ImageLoader::load(image_id));
            if (image.isNull()) {
                results[index] = OrientationResult(0, 0.0, false, QStringLiteral("cannot load the image"));
            } else {
                results[index] = OrientationDetector::detect(image, OrientationDetector::exifRotation(image_id.filePath()));
            }
        } catch (std::exception const& e) {
            results[index] = OrientationResult(0, 0.0, false, QString::fromLocal8Bit(e.what()));
        }
    });
    OrientationDetector::applyBookRotation(results);

    fix_orientation::Settings* const settings = m_ptrStages->fixOrientationFilter()->getSettings();
    for (size_t i = 0; i < ids.size(); ++i) {
        if (images.count(ids[i]) == 0) {
            continue;
        }
        OrientationResult const& result = results[i];
        m_orientationResults[ids[i]] = result;
        if (cli.isVerbose()) {
            std::cout << "Orientation: " << ids[i].filePath().toLocal8Bit().constData() << " ";
            if (result.isDecided()) {
                std::cout << result.angle();
            } else {
                std::cout << "none";
            }
            std::cout << " (" << result.reason().toLocal8Bit().constData()
                      << ", " << result.confidence() << ")" << std::endl;
        }
        // A book rule result without evidence of its own must not replace a rotation that the project already has.
        bool const fallback = result.isDecided() && result.confidence() == 0.0;
        if (result.isDecided() && !(fallback && settings->getRotationFor(ids[i]).toDegrees() != 0)) {
            settings->applyRotation(ids[i], rotationFromDegrees(result.angle()));
        }
    }
}

// Returns true when the page needs another output rotation, and the settings then already have the new value.
bool
ConsoleBatch::detectOutputRotation(PageId const& page_id, imageproc::OrientationResult& result)
{
    using imageproc::OrientationDetector;
    using imageproc::OrientationResult;

    output::Settings* const settings = m_ptrStages->outputFilter()->getSettings();
    QImage const out_image(ImageLoader::load(m_outFileNameGen.filePathFor(page_id), 0));
    result = out_image.isNull()
             ? OrientationResult(0, 0.0, false, QStringLiteral("no output file"))
             : OrientationDetector::detect(out_image);
    if (!result.isDecided()) {
        return false;
    }

    // The file on disk already has its old rotation, so the detected angle adds to it.
    std::unique_ptr<output::OutputParams> const stored(settings->getOutputParams(page_id));
    int const current = settings->getParams(page_id).outputRotation();
    int const file_rotation = stored ? stored->outputImageParams().outputRotation() : current;
    int const target = (file_rotation + result.angle()) % 360;
    // The report gives the rotation that the page needs, because a value relative to the file would mislead the user.
    result = OrientationResult(target, result.confidence(), true, result.reason());
    if (target == current) {
        return false;
    }
    settings->setOutputRotation(page_id, target);
    return true;
}

void
ConsoleBatch::setupPageSplit(std::set<PageId> allPages)
{
    IntrusivePtr<page_split::Filter> page_split = m_ptrStages->pageSplitFilter();
    CommandLine const& cli = CommandLine::get();

    // PAGE SPLIT
    if (cli.hasLayout()) {
        if (!m_hasPageFilter) {
            page_split->getSettings()->setLayoutTypeForAllPages(cli.getLayout());
        } else {
            // Same per-image update as the GUI "apply to" dialog, because pages outside --pages must keep their layout.
            page_split::Settings::UpdateAction update;
            // Set the type explicitly, because the project default layout can be a fixed type and not auto.
            update.setLayoutType(cli.getLayout());
            if (cli.getLayout() == page_split::AUTO_LAYOUT_TYPE) {
                update.clearParams();
            }
            for (PageId const& page : allPages) {
                page_split->getSettings()->updatePage(page.imageId(), update);
            }
        }
    }
}

void
ConsoleBatch::setupDeskew(std::set<PageId> allPages)
{
    IntrusivePtr<deskew::Filter> deskew = m_ptrStages->deskewFilter();
    CommandLine const& cli = CommandLine::get();

    for (PageId const& page : allPages) {

        // DESKEW FILTER
        OrthogonalRotation rotation;
        if (cli.hasDeskewAngle() || cli.hasDeskew()) {
            double angle = 0.0;
            if (cli.hasDeskewAngle()) {
                angle = cli.getDeskewAngle();
            }
            deskew::Dependencies deps(QPolygonF(), rotation);
            deskew::Params params(angle, deps, MODE_MANUAL);
            deskew->getSettings()->setPageParams(page, params);
        }
    }

    if (cli.hasSkewDeviation()) {
        deskew->getSettings()->setMaxDeviation(cli.getSkewDeviation());
    }
}

void
ConsoleBatch::setupSelectContent(std::set<PageId> allPages)
{
    IntrusivePtr<select_content::Filter> select_content = m_ptrStages->selectContentFilter();
    CommandLine const& cli = CommandLine::get();

    for (PageId const& page : allPages) {
        select_content::Dependencies deps;

        select_content::Params params(deps);
        std::unique_ptr<select_content::Params> old_params = select_content->getSettings()->getPageParams(page);

        if (old_params.get()) {
            params = *old_params;
        }

        // SELECT CONTENT FILTER
        if (cli.hasContentRect()) {
            params.setContentRect(cli.getContentRect());
            //QRectF rect(cli.getContentRect());
            //QSizeF size_mm(rect.width(), rect.height());
            //select_content::Params params(rect, size_mm, deps, MODE_MANUAL);
        }

        params.setContentDetect(cli.isContentDetectionEnabled());
        params.setPageDetect(cli.isPageDetectionEnabled());
        params.setFineTuneCorners(cli.isFineTuningEnabled());
        if (cli.hasPageBorders()) {
            params.setPageBorders(cli.getPageBorders());
        }

        select_content->getSettings()->setPageParams(page, params);
    }

    if (cli.hasContentDeviation()) {
        select_content->getSettings()->setMaxDeviation(cli.getContentDeviation());
    }

    if (cli.hasPageDetectionBox()) {
        select_content->getSettings()->setPageDetectionBox(cli.getPageDetectionBox());
    }

    if (cli.hasPageDetectionTolerance()) {
        select_content->getSettings()->setPageDetectionTolerance(cli.getPageDetectionTolerance());
    }
}

void
ConsoleBatch::setupPageLayout(std::set<PageId> allPages)
{
    IntrusivePtr<page_layout::Filter> page_layout = m_ptrStages->pageLayoutFilter();
    CommandLine const& cli = CommandLine::get();
    QMap<QString, float> img_cache;
    // The tolerance check compares each page with every project page, also the pages outside --pages.
    std::set<PageId> const projectPages = m_ptrPages->toPageSequence(PAGE_VIEW).asPageIdSet();

    for (PageId const& page : allPages) {
        // PAGE LAYOUT FILTER
        page_layout::Alignment alignment = cli.getAlignment();
        if (cli.hasMatchLayoutTolerance()) {
            QString const path = page.imageId().filePath();
            if (!img_cache.contains(path)) {
                QImage img(path);
                img_cache[path] = float(img.width()) / float(img.height());
            }
            float imgAspectRatio = img_cache[path];
            float tolerance = cli.getMatchLayoutTolerance();
            std::vector<float> diffs;
            for (PageId const& page : projectPages) {
                ImageId pimageId = page.imageId();
                QString ppath = pimageId.filePath();
                if (!img_cache.contains(ppath)) {
                    QImage img(ppath);
                    img_cache[ppath] = float(img.width()) / float(img.height());
                }
                float pimgAspectRatio = img_cache[ppath];
                float diff = imgAspectRatio - pimgAspectRatio;
                if (diff < 0.0) {
                    diff *= -1;
                }
                diffs.push_back(diff);
            }
            unsigned bad_diffs = 0;
            for (unsigned j = 0; j < diffs.size(); j++) {
                if (diffs[j] > tolerance) {
                    bad_diffs += 1;
                }
            }
            if (bad_diffs > (diffs.size() / 2)) {
                alignment.setNull(true);
            }
        }
        if (cli.hasMargins()) {
            page_layout->getSettings()->setHardMarginsMM(page, MarginsWithAuto(cli.getMargins()));
        }
        if (cli.hasAlignment()) {
            page_layout->getSettings()->setPageAlignment(page, alignment);
        }
    }
}

bool
ConsoleBatch::FillZoneRequest::matchesFile(ImageId const& image) const
{
#ifdef _WIN32
    Qt::CaseSensitivity const cs = Qt::CaseInsensitive;
#else
    Qt::CaseSensitivity const cs = Qt::CaseSensitive;
#endif
    // A path tells apart scans with the same name in different folders.
    QString const path(QDir::fromNativeSeparators(image.filePath()));
    return fileName.contains('/')
           ? (path.compare(fileName, cs) == 0 || path.endsWith(QChar('/') + fileName, cs))
           : fileName.compare(QFileInfo(path).fileName(), cs) == 0;
}

Zone
ConsoleBatch::FillZoneRequest::zone() const
{
    PropertySet props;
    *props.locateOrCreate<output::FillColorProperty>() = color;
    QPolygonF polygon;
    polygon << rect.topLeft() << rect.topRight() << rect.bottomRight() << rect.bottomLeft();
    return Zone(SerializableSpline(polygon), props);
}

bool
ConsoleBatch::FillZoneRequest::matches(PageId const& page) const
{
    // A zone on the wrong half or the wrong page of a file can hide print, so the entry must name them.
    QChar const page_side = page.subPage() == PageId::LEFT_PAGE ? QChar('L')
                            : page.subPage() == PageId::RIGHT_PAGE ? QChar('R') : QChar();
    return matchesFile(page.imageId()) && filePage == page.imageId().page() && side == page_side;
}

void
ConsoleBatch::parseFillZones(QString const& value)
{
    static QRegularExpression const rx(
        "^(.+?)(?:#(\\d+))?(?::([LRlr]))?@([0-9.]+),([0-9.]+),([0-9.]+),([0-9.]+)(?::(auto|#[0-9A-Fa-f]{6}))?$"
    );
    std::set<ImageId> selected_images;
    for (PageId const& id : selectedPages(m_ptrPages->toPageSequence(PAGE_VIEW))) {
        selected_images.insert(id.imageId());
    }
    PageSequence const images = m_ptrPages->toPageSequence(IMAGE_VIEW);
    QStringList bad;
    m_fillZones.clear();
    for (QString const& raw : value.split(';')) {
        QString const item(raw.trimmed());
        if (item.isEmpty()) {
            continue;
        }
        QRegularExpressionMatch const m(rx.match(item));
        if (!m.hasMatch()) {
            bad << item + " (wrong format)";
            continue;
        }
        double box[4] = { 0, 0, 0, 0 };
        bool ok = true;
        for (int i = 0; ok && i < 4; ++i) {
            box[i] = m.captured(i + 4).toDouble(&ok);
        }
        if (!ok || box[2] <= 0 || box[3] <= 0) {
            bad << item + " (wrong rectangle)";
            continue;
        }
        FillZoneRequest req;
        req.text = item;
        req.fileName = QDir::cleanPath(QDir::fromNativeSeparators(m.captured(1)));
        while (req.fileName.startsWith("../")) {
            req.fileName.remove(0, 3);
        }
        req.filePage = m.captured(2).toInt();
        req.side = m.captured(3).isEmpty() ? QChar() : m.captured(3).toUpper().at(0);
        req.rect = QRectF(box[0], box[1], box[2], box[3]);
        if (m.captured(8) == "auto") {
            req.color.setAuto(true);
        } else if (!m.captured(8).isEmpty()) {
            req.color.setColor(QColor(m.captured(8)));
        }

        std::set<QString> files;
        bool page_found = false;
        bool page_selected = false;
        bool rect_outside = false;
        for (PageInfo const& page : images) {
            ImageId const& image = page.imageId();
            if (req.matchesFile(image)) {
                files.insert(image.filePath());
                if (req.filePage == image.page()) {
                    page_found = true;
                    page_selected = selected_images.count(image) != 0;
                    // The size of a PDF page is not always in pixels.
                    QSize const size(page.metadata().size());
                    rect_outside = !size.isEmpty() && !image.filePath().endsWith(".pdf", Qt::CaseInsensitive)
                                   && !req.rect.intersects(QRectF(QPointF(0, 0), size));
                }
            }
        }
        if (files.empty()) {
            bad << item + " (no such image)";
        } else if (files.size() > 1) {
            bad << item + " (more than one image has this name; give a longer path)";
        } else if (!page_found) {
            bad << item + (req.filePage ? " (no such page in the file)" : " (the file has more pages; give #<page> after its name)");
        } else if (!page_selected) {
            bad << item + " (not in --pages)";
        } else if (rect_outside) {
            bad << item + " (the rectangle is outside the image)";
        } else {
            m_fillZones.push_back(req);
        }
    }
    if (bad.isEmpty() && m_fillZones.empty()) {
        bad << "the list is empty";
    }
    if (!bad.isEmpty()) {
        throw std::runtime_error(("Error: --fill-zone: " + bad.join("; ")).toLocal8Bit().constData());
    }
}

void
ConsoleBatch::addFillZones(std::set<PageId> const& pages)
{
    IntrusivePtr<output::Settings> const settings(m_ptrStages->outputFilter()->getSettings());
    for (FillZoneRequest const& req : m_fillZones) {
        auto const page = std::find_if(pages.begin(), pages.end(), [&req](PageId const& id) {
            return req.matches(id);
        });
        if (page == pages.end()) {
            continue;
        }
        Zone const zone(req.zone());
        ZoneSet zones(settings->fillZonesForPage(*page));
        // The same command can run again on a saved project, and it must not add the zone a second time.
        bool const exists = std::any_of(zones.begin(), zones.end(), [&zone](Zone const& old) {
            return output::FillZoneComparator::equal(old, zone);
        });
        if (!exists) {
            zones.add(zone);
            settings->setFillZones(*page, zones);
        }
    }
}

void
ConsoleBatch::reportLostFillZones()
{
    // A page split can run in any filter, and its new pages have no zones, so the CLI looks for the zones after the run.
    IntrusivePtr<output::Settings> const settings(m_ptrStages->outputFilter()->getSettings());
    PageSequence const pages = m_ptrPages->toPageSequence(PAGE_VIEW);
    QStringList unused;
    for (FillZoneRequest const& req : m_fillZones) {
        Zone const zone(req.zone());
        bool const kept = std::any_of(pages.begin(), pages.end(), [&](PageInfo const& page) {
            if (!req.matches(page.id())) {
                return false;
            }
            ZoneSet const zones(settings->fillZonesForPage(page.id()));
            return std::any_of(zones.begin(), zones.end(), [&zone](Zone const& old) {
                return output::FillZoneComparator::equal(old, zone);
            });
        });
        if (!kept) {
            unused << req.text;
        }
    }
    if (unused.isEmpty()) {
        return;
    }
    QString const message = "These --fill-zone entries are on no page. A split image needs :L or :R, and a whole image does not take them: "
                            + unused.join("; ");
    ++m_warnings;
    std::cerr << "Warning: " << message.toLocal8Bit().constData() << std::endl;
    if (CommandLine::get().isJsonProgress()) {
        QJsonObject ev;
        ev["event"] = QStringLiteral("warning");
        ev["warning"] = QStringLiteral("fill_zone_not_used");
        ev["zones"] = QJsonArray::fromStringList(unused);
        ev["message"] = message;
        printJsonLine(ev);
    }
}

void
ConsoleBatch::setupOutput(std::set<PageId> allPages)
{
    IntrusivePtr<output::Filter> output = m_ptrStages->outputFilter();
    CommandLine const& cli = CommandLine::get();

    // The project keeps these values, so a later run and the GUI do not write the pages again, and the settings file stays the same.
    if (cli.hasTiffCompressionBW()) {
        output->getSettings()->setTiffCompressionBW(cli.getTiffCompressionBW());
    }
    if (cli.hasTiffCompressionColor()) {
        output->getSettings()->setTiffCompressionColor(cli.getTiffCompressionColor());
    }

    for (PageId const& page : allPages) {

        // OUTPUT FILTER
        output::Params params(output->getSettings()->getParams(page));
        if (cli.hasOutputDpi()) {
            Dpi outputDpi = cli.getOutputDpi();
            params.setOutputDpi(outputDpi);
        }

        output::ColorParams colorParams = params.colorParams();
        if (cli.hasColorMode()) {
            colorParams.setColorModeWithDefaults(cli.getColorMode());
        }

        if (cli.hasWhiteMargins() || cli.hasNormalizeIllumination() ||
                cli.hasAutoLayer() || cli.hasPictureZonesLayer() || cli.hasForegroundLayer()) {
            output::ColorGrayscaleOptions cgo;
            if (cli.hasWhiteMargins()) {
                cgo.setWhiteMargins(true);
            }
            if (cli.hasNormalizeIllumination()) {
                cgo.setNormalizeIllumination(true);
            }
            if (cli.hasAutoLayer()) {
                cgo.setAutoLayerEnabled(true);
            }
            if (cli.hasPictureZonesLayer()) {
                cgo.setPictureZonesLayerEnabled(true);
            }
            if (cli.hasForegroundLayer()) {
                cgo.setForegroundLayerEnabled(true);
            }
            colorParams.setColorGrayscaleOptions(cgo);
        }

        // Start from the page options, so that the fill flags alone do not reset the other options.
        if (cli.hasFillOffcut() || cli.hasFillMargins() || cli.hasFillingColor()) {
            output::ColorGrayscaleOptions cgo(colorParams.colorGrayscaleOptions());
            if (cli.hasFillOffcut()) {
                cgo.setFillOffcut(true);
            }
            if (cli.hasFillMargins()) {
                cgo.setFillMargins(true);
            }
            if (cli.hasFillingColor()) {
                if (!cli.isFillingColorValid()) {
                    throw std::runtime_error("--filling-color must be background, white or black.");
                }
                cgo.setFillingColor(cli.getFillingColor());
            }
            colorParams.setColorGrayscaleOptions(cgo);
        }

        if (cli.hasGrayscaleFirst()) {
            QString const value = cli.getGrayscaleFirst();
            output::GrayscaleFirst mode;
            if (value == "true" || value == "1") {
                mode = output::GRAYSCALE_FIRST_ON;
            } else if (value == "false" || value == "0") {
                mode = output::GRAYSCALE_FIRST_OFF;
            } else if (value == "auto") {
                mode = output::GRAYSCALE_FIRST_AUTO;
            } else {
                // A typo must not change the option without a message.
                throw std::runtime_error("--grayscale-first must be true, false, 1, 0 or auto.");
            }
            output::ColorGrayscaleOptions cgo(colorParams.colorGrayscaleOptions());
            cgo.setGrayscaleFirst(mode);
            colorParams.setColorGrayscaleOptions(cgo);
        }

        if (cli.hasThreshold()) {
            // Default options would take the method of the page back to Otsu.
            output::BlackWhiteOptions bwo(colorParams.blackWhiteOptions());
            bwo.setThresholdAdjustment(cli.getThreshold());
            colorParams.setBlackWhiteOptions(bwo);
        }

        if (cli.hasBwMethod()) {
            output::ThresholdFilter const method = output::BlackWhiteOptions::parseThresholdMethod(cli.getBwMethod());
            output::BlackWhiteOptions bwo(colorParams.blackWhiteOptions());
            bwo.setThresholdMethod(method);
            // All pages of the run get the same result, also a page that had this method with manual values.
            bwo.setThresholdManual(false);
            bwo.setThresholdRadius(bwo.getThresholdDefaultRadius());
            bwo.setThresholdCoef(bwo.getThresholdDefaultCoef());
            colorParams.setBlackWhiteOptions(bwo);
        }

        params.setColorParams(colorParams);

        if (cli.hasDespeckle()) {
            params.setDespeckleLevel(cli.getDespeckleLevel());
        }

        if (cli.hasDewarping()) {
            params.setDewarpingMode(cli.getDewarpingMode());
        }
        if (cli.hasDepthPerception()) {
            params.setDepthPerception(cli.getDepthPerception());
        }
        // With auto, the page keeps its rotation until the detector sees the finished output page.
        if (cli.hasOutputRotation() && !cli.isOutputRotationAuto()) {
            params.setOutputRotation(cli.getOutputRotation());
        }

        output->getSettings()->setParams(page, params);
    }

    if (cli.hasFillZone()) {
        addFillZones(allPages);
    }

}
