/*
    Scan Tailor - Interactive post-processing tool for scanned pages.
    Copyright (C) 2007-2009  Joseph Artsimovich <joseph_a@mail.ru>
    Copyright (C) 2011  Petr Kovar <pejuko@gmail.com>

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

#include <QCoreApplication>
#include <QDir>
#include "settings/ini_keys.h"
#include <QString>
#include <QStringList>
#include <QFileInfo>
#include <iostream>
#include <cmath>
#include <QFile>
#include <QImage>
#include <QJsonObject>
#include <QJsonValue>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "CommandLine.h"
#include "OpenMpWaitPolicy.h"
#include "PngMetadataLoader.h"
#include "TiffMetadataLoader.h"
#include "JpegMetadataLoader.h"
#ifdef ENABLE_OPENJPEG
#include "Jp2MetadataLoader.h"
#endif
#ifdef ENABLE_MUPDF
#include "PdfMetadataLoader.h"
#endif
#include "GenericMetadataLoader.h"
#include "ConsoleBatch.h"
#include "settings/globalstaticsettings.h"
#include <QSettings>
#include "config.h"
#include "ImageLoader.h"
#include "imageproc/BlockCache.h"
#include "imageproc/OrientationDetector.h"

// A check of many files must not change a project, thus this mode only reads the images and prints the results.
static int
detectOrientation(QString const& list_file)
{
    using imageproc::OrientationDetector;
    using imageproc::OrientationResult;

    QFile file(list_file);
    if (!file.open(QIODevice::ReadOnly)) {
        std::cerr << "Cannot read the list file " << list_file.toLocal8Bit().constData() << std::endl;
        return 1;
    }
    QStringList const lines(QString::fromUtf8(file.readAll()).split(QLatin1Char('\n')));
    for (QString const& line : lines) {
        // A multi-page file needs the page number, thus a line can hold the path, a tab and the zero-based page.
        QStringList const parts(line.trimmed().split(QLatin1Char('\t')));
        QString const path(parts.value(0).trimmed());
        if (path.isEmpty()) {
            continue;
        }
        int const page = parts.size() > 1 ? parts[1].trimmed().toInt() : 0;
        OrientationResult result;
        int exif = -1;
        try {
            QImage const image(ImageLoader::load(path, page));
            exif = OrientationDetector::exifRotation(path);
            result = image.isNull() ? OrientationResult(0, 0.0, false, QStringLiteral("cannot load the image"))
                     : OrientationDetector::detect(image, exif);
        } catch (std::exception const& e) {
            result = OrientationResult(0, 0.0, false, QString::fromLocal8Bit(e.what()));
        }
        QJsonObject ev;
        ev["event"] = QStringLiteral("orientation");
        ev["image"] = path;
        ev["page"] = page;
        // An image without a decision gets null, so that a script can tell it from a decision for 0 degrees.
        ev["orientation_detected"] = result.isDecided() ? QJsonValue(result.angle()) : QJsonValue();
        ev["confidence"] = std::round(result.confidence() * 1000.0) / 1000.0;
        ev["reason"] = result.reason();
        if (exif >= 0) {
            ev["exif_rotation"] = exif;
        }
        if (result.shapeAxis() >= 0) {
            ev["shape_axis"] = result.shapeAxis();
        }
        ConsoleBatch::printJsonLine(ev);
    }
    return 0;
}

// The same file can have many spellings, such as "./a.ScanTailor" or a symbolic link.
static QString
comparableFilePath(QString const& path)
{
    QFileInfo const info(path);
    QString const canonical(info.canonicalFilePath());
    return canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
}

static void
printRunError(QString const& message, ConsoleBatch const* batch = nullptr)
{
    QJsonObject ev;
    ev["event"] = QStringLiteral("run_end");
    ev["status"] = QStringLiteral("error");
    ev["error"] = message;
    if (batch) {
        ev["page_errors"] = batch->pageErrorCount();
        ev["warnings"] = batch->warningCount();
    }
    ConsoleBatch::printJsonLine(ev);
}

int main(int argc, char** argv)
{
#ifdef __GLIBC__
    // One arena that keeps big page buffers lets later pages reuse them, so the kernel maps and clears less memory.
    mallopt(M_ARENA_MAX, 1);
    mallopt(M_MMAP_THRESHOLD, 1 << 30);
#endif
#ifdef _WIN32
    // Windows gives each big block back to the system, and a new block costs a page fault for each 4 KB.
    imageproc::block_cache::enable();
#endif
    openmp_wait_policy::usePassiveWait(argv);
    Q_INIT_RESOURCE(core_resources);
    QCoreApplication app(argc, argv);
    ImageLoader::allowLargeImages();

#ifdef _WIN32
    // Get rid of all references to Qt's installation directory.
    app.setLibraryPaths(QStringList(app.applicationDirPath()));
#endif

    // This information is used by QSettings.
    app.setApplicationName(APPLICATION_NAME);
    app.setOrganizationName(ORGANIZATION_NAME);
    app.setOrganizationDomain(ORGANIZATION_DOMAIN);
    QSettings::setDefaultFormat(QSettings::IniFormat);

    // The CLI registers the metadata loaders of the GUI, so that it reads the DPI, the size and the pages of each file.
    PngMetadataLoader::registerMyself();
    TiffMetadataLoader::registerMyself();
    JpegMetadataLoader::registerMyself();
#ifdef ENABLE_OPENJPEG
    Jp2MetadataLoader::registerMyself();
#endif
#ifdef ENABLE_MUPDF
    PdfMetadataLoader::registerMyself();
#endif
    // Register this loader last, because it decodes the whole image.
    GenericMetadataLoader::registerMyself();

    // The parser can write text, thus send that text to stderr before parsing when stdout must carry only JSON lines.
    bool const json = app.arguments().contains(QStringLiteral("--json-progress"));
    if (json) {
        std::cout.rdbuf(std::cerr.rdbuf());
    }

    // parse command line arguments
    CommandLine cli(app.arguments(), false);
    CommandLine::set(cli);

    // The CLI reads the black on white keys of the GUI, so that both programs process a project in the same way.
    {
        QSettings settings;
        GlobalStaticSettings::m_blackOnWhiteDetection = settings.value(
            _key_black_on_white_detection, _key_black_on_white_detection_def).toBool();
        GlobalStaticSettings::m_blackOnWhiteDetectionAtOutput = settings.value(
            _key_black_on_white_detection_at_output, _key_black_on_white_detection_at_output_def).toBool();
    }

    if (cli.isError()) {
        cli.printHelp();
        if (json) {
            printRunError(QStringLiteral("invalid command line"));
        }
        return 1;
    }

    QString const tiff_compression_error = cli.tiffCompressionError();
    if (!tiff_compression_error.isEmpty()) {
        std::cerr << tiff_compression_error.toLocal8Bit().constData() << std::endl;
        if (json) {
            printRunError(QStringLiteral("invalid TIFF compression"));
        }
        return 1;
    }

    // The parser gives "true" for an option without a value, and that is not a list file.
    if (cli.hasDetectOrientation() && cli.getDetectOrientationList() == "true") {
        std::cerr << "Use --detect-orientation=<list file>." << std::endl;
        return 1;
    }
    if (cli.hasDetectOrientation() && !cli.hasHelp()) {
        return detectOrientation(cli.getDetectOrientationList());
    }

    // A project has its own output directory, so only a run on images needs one on the command line.
    bool const no_output = cli.outputDirectory().isEmpty() && cli.projectFile().isEmpty();
    if (cli.hasHelp() || no_output || (cli.images().size() == 0 && cli.projectFile().isEmpty())) {
        cli.printHelp();
        // A script that reads the JSON lines must see a failed run in the exit code too.
        if (json && !cli.hasHelp()) {
            printRunError(QStringLiteral("no input images or no output directory"));
            return 1;
        }
        return 0;
    }

    // The parser gives "true" for an option without a value, and that is not a directory.
    if (cli.renderPreviewGiven()
            && (!cli.hasRenderPreview() || cli.getRenderPreviewDirectory() == "true")) {
        std::cerr << "Use --render-preview=<directory>." << std::endl;
        if (json) {
            printRunError(QStringLiteral("invalid --render-preview value"));
        }
        return 1;
    }
    if (cli.dumpMasksGiven() && (!cli.hasDumpMasks() || cli.getDumpMasksDirectory() == "true")) {
        std::cerr << "Use --dump-masks=<directory>." << std::endl;
        if (json) {
            printRunError(QStringLiteral("invalid --dump-masks value"));
        }
        return 1;
    }
    if (cli.hasRenderPreviewSize() && cli.getRenderPreviewSize() <= 0) {
        std::cerr << "Use --render-preview-size=<pixels> with a positive number." << std::endl;
        if (json) {
            printRunError(QStringLiteral("invalid --render-preview-size value"));
        }
        return 1;
    }

    // The check comes before the processing, so that a missing file name does not lose the result of a long run.
    if (cli.isProjectSaveRequested() && !cli.hasOutputProject()) {
        std::cerr << "No project file to save to: give a name, or use a project as the input." << std::endl;
        if (json) {
            printRunError(QStringLiteral("no project file to save to"));
        }
        return 1;
    }

    // A wrong value must not change the direction of a project to the default one.
    if (cli.hasLayoutDirection() && !cli.isLayoutDirectionValid()) {
        std::cerr << "Use --layout-direction=<lr|rl>." << std::endl;
        if (json) {
            printRunError(QStringLiteral("invalid --layout-direction value"));
        }
        return 1;
    }

    // The parser only reads the options, so the CLI makes the directory of --output-dir here.
    if (!cli.outputDirectory().isEmpty() && !QDir().mkpath(cli.outputDirectory())) {
        std::cerr << "Cannot make the output directory: " << cli.outputDirectory().toStdString() << std::endl;
        if (json) {
            printRunError(QStringLiteral("cannot make the output directory"));
        }
        return 1;
    }

    std::unique_ptr<ConsoleBatch> cbatch;
    QString load_error;

    try {
        if (!cli.projectFile().isEmpty()) {
            cbatch.reset(new ConsoleBatch(cli.projectFile()));
        } else {
            cbatch.reset(new ConsoleBatch(cli.images(), cli.outputDirectory(), cli.getLayoutDirection()));
        }
        cbatch->process();
    } catch (PageLoadError const& e) {
        // The good pages have their results, so the previews still run, and a save to another project file too.
        std::cerr << e.what() << std::endl;
        load_error = QString::fromLocal8Bit(e.what());
    } catch (std::exception const& e) {
        std::cerr << e.what() << std::endl;
        if (json) {
            printRunError(QString::fromLocal8Bit(e.what()), cbatch.get());
        }
        exit(1);
    }

    // Previews come before the save, so that the saved project holds what they read, but a preview error does not stop the save.
    int preview_failures = 0;
    bool preview_failed = false;
    if (cli.hasRenderPreview()) {
        try {
            preview_failures = cbatch->renderPreviews(cli.getRenderPreviewDirectory(), cli.getRenderPreviewSize());
            preview_failed = preview_failures > 0;
        } catch (std::exception const& e) {
            std::cerr << e.what() << std::endl;
            preview_failed = true;
        }
    }

    // A page without masks is a warning, but a failure to write the files is an error.
    int mask_failures = 0;
    QString mask_error;
    if (cli.hasDumpMasks()) {
        try {
            bool write_failed = false;
            mask_failures = cbatch->dumpMasks(cli.getDumpMasksDirectory(), write_failed);
            if (write_failed) {
                mask_error = QStringLiteral("cannot write all masks");
            }
        } catch (std::exception const& e) {
            std::cerr << e.what() << std::endl;
            mask_error = QString::fromLocal8Bit(e.what());
        }
    }

    int outside_content_failures = 0;
    QString outside_content_error;
    if (cli.hasListOutsideContent()) {
        try {
            outside_content_failures = cbatch->listOutsideContent();
        } catch (std::exception const& e) {
            std::cerr << e.what() << std::endl;
            outside_content_error = QString::fromLocal8Bit(e.what());
        }
    }

    // Without a page that loads, the later filters did not run, so the CLI keeps the input project as it was.
    bool const keep_input_project = !load_error.isEmpty() && !cbatch->hasPagesLeft() && cli.hasOutputProject() && !cli.projectFile().isEmpty()
                                    && comparableFilePath(cli.outputProjectFile()) == comparableFilePath(cli.projectFile());
    if (keep_input_project) {
        std::cerr << "Note: the CLI did not save the project, because no page loaded and the output project is the input project."
                  << " Give a different file with -o to keep the results of this run." << std::endl;
    } else if (cli.hasOutputProject() && !cbatch->saveProject(cli.outputProjectFile())) {
        if (json) {
            printRunError(QStringLiteral("cannot write the project file"), cbatch.get());
        }
        return 1;
    }

    QString run_error(load_error);
    if (run_error.isEmpty() && preview_failed) {
        run_error = QStringLiteral("cannot write all previews");
    }
    if (run_error.isEmpty()) {
        run_error = mask_error;
    }
    if (run_error.isEmpty()) {
        run_error = outside_content_error;
    }

    if (json) {
        // The status is "error" only when the exit code is not zero, and a warning does not change the exit code.
        QJsonObject ev;
        ev["event"] = QStringLiteral("run_end");
        ev["status"] = !run_error.isEmpty() ? QStringLiteral("error")
                       : (cbatch->warningCount() > 0 ? QStringLiteral("warning") : QStringLiteral("ok"));
        ev["pages"] = cbatch->pageCount();
        ev["page_errors"] = cbatch->pageErrorCount();
        ev["warnings"] = cbatch->warningCount();
        if (cli.hasOutputProject() && !keep_input_project) {
            ev["project"] = QFileInfo(cli.outputProjectFile()).absoluteFilePath();
        }
        if (cli.hasRenderPreview()) {
            ev["preview_failures"] = preview_failures;
        }
        if (cli.hasDumpMasks()) {
            ev["mask_failures"] = mask_failures;
        }
        if (cli.hasListOutsideContent()) {
            ev["outside_content_failures"] = outside_content_failures;
        }
        if (!run_error.isEmpty()) {
            ev["error"] = run_error;
        }
        ConsoleBatch::printJsonLine(ev);
    }

    return run_error.isEmpty() ? 0 : 1;
}
