/*    Scan Tailor - Interactive post-processing tool for scanned pages.

    CommandLine - Interface for ScanTailor's parameters provided on CL.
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

#include <cstdlib>
#include <cstring>
#include <assert.h>
#include <iostream>
#include <tiff.h>
#include <tiffio.h>

#include <QDir>
#include <algorithm>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include "settings/ini_keys.h"

#include "Dpi.h"
#include "ImageId.h"
#include "version.h"
#include "CommandLine.h"
#include "ImageFileInfo.h"
#include "ImageMetadata.h"
#include "filters/page_split/LayoutType.h"
#include "filters/page_layout/Settings.h"
#include "Margins.h"
#include "Despeckle.h"
#include "ImageMetadataLoader.h"
#include "settings/TiffCompressionInfo.h"

CommandLine CommandLine::m_globalInstance;

// The same folder can have many spellings, such as "out/", "./out" or a symbolic link.
static QString
comparablePath(QString const& path)
{
    QFileInfo const info(path);
    QString const canonical(info.canonicalFilePath());
    return canonical.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : canonical;
}

void
CommandLine::set(CommandLine const& cl)
{
    assert(!m_globalInstance.isGlobal());

    m_globalInstance = cl;
    m_globalInstance.setGlobal();
}

bool
CommandLine::parseCli(QStringList const& argv)
{
    QRegularExpression rx("^--([^=]+)=(.*)$");
    QRegularExpression rx_switch("^--([^=]+)$");
    QRegularExpression rx_short("^-([^=]+)=(.*)$");
    QRegularExpression rx_short_switch("^-([^=]+)$");
    QRegularExpression rx_project("^.*\\.ScanTailor$", QRegularExpression::CaseInsensitiveOption);

    QList<QString> opts;
    opts << "help";
    opts << "verbose";
    opts << "json-progress";
    opts << "layout";
    opts << "layout-direction";
    opts << "orientation";
    opts << "detect-orientation";
    opts << "rotate";
    opts << "deskew";
    opts << "deskew-pictures";
    opts << "skew-deviation";
    opts << "disable-content-detection";
    opts << "enable-page-detection";
    opts << "enable-fine-tuning";
    opts << "force-disable-page-detection";
    opts << "content-detection";
    opts << "content-box";
    opts << "content-snap";
    opts << "fill-zone";
    opts << "content-deviation";
    opts << "enable-auto-margins";
    opts << "margins";
    opts << "margins-left";
    opts << "margins-right";
    opts << "margins-top";
    opts << "margins-bottom";
    opts << "default-margins";
    opts << "default-margins-left";
    opts << "default-margins-right";
    opts << "default-margins-top";
    opts << "default-margins-bottom";
    opts << "match-layout";
    opts << "match-layout-tolerance";
    opts << "match-layout-default";
    opts << "alignment";
    opts << "alignment-vertical";
    opts << "alignment-horizontal";
    opts << "alignment-tolerance";
    opts << "dpi";
    opts << "output-dpi";
    opts << "dpi-x";
    opts << "dpi-y";
    opts << "output-dpi-x";
    opts << "output-dpi-y";
    opts << "color-mode";
    opts << "white-margins";
    opts << "normalize-illumination";
    opts << "fill-offcut";
    opts << "fill-margins";
    opts << "filling-color";
    opts << "grayscale-first";
    opts << "threshold";
    opts << "bw-method";
    opts << "despeckle";
    opts << "dewarping";
    opts << "depth-perception";
    opts << "output-rotate";
    opts << "start-filter";
    opts << "end-filter";
    opts << "output-project";
    opts << "render-preview";
    opts << "render-preview-size";
    opts << "dump-masks";
    opts << "dump-content-mask-only";
    opts << "list-outside-content";
    opts << "save-project";
    opts << "output-dir";
    opts << "tiff-compression";
    opts << "tiff-compression-non-bw";
    opts << "picture-shape";
    opts << "language";
    opts << "disable-content-text-mask";
    opts << "window-title";
    opts << "page-detection-box";
    opts << "page-detection-tolerance";
    opts << "page-borders";
    opts << "page-borders-left";
    opts << "page-borders-top";
    opts << "page-borders-right";
    opts << "page-borders-bottom";
    opts << "disable-check-output";
    opts << "default-output-dpi";
    opts << "default-color-mode";
    opts << "tiff-force-rgb";
    opts << "tiff-force-grayscale";
    opts << "tiff-force-keep-color-space";
    opts << "pages";
    opts << "threads";

    QMap<QString, QString> shortMap;
    shortMap["h"] = "help";
    shortMap["help"] = "help";
    shortMap["v"] = "verbose";
    shortMap["l"] = "layout";
    shortMap["ld"] = "layout-direction";
    shortMap["o"] = "output-project";
    shortMap["j"] = "threads";

    // With --output-dir, the last argument is an input like the others, so the parser must know about the option first.
    bool const has_output_dir_option = std::any_of(argv.begin() + 1, argv.end(), [](QString const& arg) {
        return arg == "--output-dir" || arg.startsWith("--output-dir=");
    });
    QString output_dir_value;
    for (int i = 1; i < argv.size(); i++) {
        if (argv[i].startsWith("--output-dir=")) {
            output_dir_value = argv[i].mid(int(strlen("--output-dir=")));
        }
    }
    QString const output_dir_path(output_dir_value.isEmpty() ? QString() : comparablePath(output_dir_value));

    // skip first argument (scantailor)
    for (int i = 1; i < argv.size(); i++) {
#ifdef DEBUG
        std::cout << "arg[" << i << "]=" << argv[i].toLocal8Bit().constData() << std::endl;
#endif
        do {
            QRegularExpressionMatch match = rx.match(argv[i]);
            if (match.hasMatch()) {
                // option with a value
                QString key = match.captured(1);
                if (! opts.contains(key)) {
                    m_error = true;
                    std::cout << "Unknown option '" << key.toStdString() << "'" << std::endl;
                    continue;
                }
                m_options[key] = match.captured(2);
                break;
            }

            match = rx_switch.match(argv[i]);
            if (match.hasMatch()) {
                // option without value
                QString key = match.captured(1);
                if (! opts.contains(key)) {
                    m_error = true;
                    std::cout << "Unknown switch '" << key.toStdString() << "'" << std::endl;
                    continue;
                }
                // Without a value, these options would use the word "true" as a file or directory name.
                if (key == "output-project" || key == "output-dir" || key == "threads") {
                    std::cout << "Error: --" << key.toStdString() << " needs a value, as in --" << key.toStdString() << (key == "threads" ? "=4" : "=<name>") << std::endl;
                    m_error = true;
                    continue;
                }
                m_options[key] = "true";
                break;
            }

            match = rx_short.match(argv[i]);
            if (match.hasMatch()) {
                // option with a value
                QString key = shortMap[match.captured(1)];
                if (key == "") {
                    std::cout << "Unknown option: '" << match.captured(1).toStdString() << "'" << std::endl;
                    m_error = true;
                    continue;
                }
                m_options[key] = match.captured(2);
                break;
            }

            match = rx_short_switch.match(argv[i]);
            if (match.hasMatch()) {
                QString key = shortMap[match.captured(1)];
                if (key == "") {
                    std::cout << "Unknown switch: '" << match.captured(1).toStdString() << "'" << std::endl;
                    m_error = true;
                    continue;
                }
                if (key == "output-project") {
                    std::cout << "Error: -o needs a value, as in -o=<project_name>" << std::endl;
                    m_error = true;
                    continue;
                }
                if (key == "threads") {
                    std::cout << "Error: -j needs a value, as in -j=4" << std::endl;
                    m_error = true;
                    continue;
                }
                m_options[key] = "true";
                break;
            }

            match = rx_project.match(argv[i]);
            if (match.hasMatch()) {
                // project file
                CommandLine::m_projectFile = argv[i];
                break;
            }

            // handle input images and output directory
            QFileInfo file(argv[i]);
            if (i == (argv.size() - 1) && !has_output_dir_option) {
                // A lone argument stays an error, because it is often a file name with a typo.
                bool const have_input = !m_projectFile.isEmpty() || !m_files.empty() || !m_images.empty();
                if (!m_gui && have_input && !file.exists() && QDir().mkpath(file.filePath())) {
                    file.refresh();
                }
                if (file.isDir()) {
                    CommandLine::m_outputDirectory = file.filePath();
                } else {
                    std::cout << "Error: Last argument must be the output directory "
                              "(it could not be created, or it is a file)" << std::endl;
                    exit(1);
                }
            } else if (file.filePath() == "-") {
                // file names from stdin
                std::string line;
                while (std::getline(std::cin, line)) {
                    addImagesFromLine(QString::fromStdString(line));
                }
            } else if (file.isDir() && !output_dir_path.isEmpty() && comparablePath(argv[i]) == output_dir_path) {
                // The files in the output directory are results of an earlier run, so they must not become input images.
                std::cout << "Error: The argument \"" << argv[i].toLocal8Bit().constData()
                          << "\" is the --output-dir directory; its files are not input images" << std::endl;
                m_error = true;
            } else if (file.isDir()) {
                // add all files from given directory as images
                QDir dir(argv[i]);
                QStringList files = dir.entryList(QDir::Files, QDir::Name);
                for (int f = 0; f < files.count(); f++) {
                    addImage(dir.filePath(files[f]));
                }
            } else {
                // argument is image
                addImage(file.filePath());
            }

        } while (false);
    }

    // The name --output-dir is the same as in the CLI of ScanTailor Advanced.
    if (contains("output-dir")) {
        if (m_options.value("output-dir").isEmpty()) {
            std::cout << "Error: --output-dir needs a directory, as in --output-dir=<dir>" << std::endl;
            m_error = true;
        } else {
            CommandLine::m_outputDirectory = m_options.value("output-dir");
        }
    }

    setup();

#ifdef DEBUG
    QStringList params = m_options.keys();
    for (int i = 0; i < params.size(); i++) {
        std::cout << params[i].toLocal8Bit().constData() << "=" << m_options.value(params[i]).toLocal8Bit().constData() << std::endl;
    }
    std::cout << "Images: " << CommandLine::m_images.size() << std::endl;
#endif

    return m_error;
}

void
CommandLine::addImage(QString const& path)
{
    QFileInfo file(path);
    m_files.push_back(file);
}

void
CommandLine::addImagesFromLine(QString const& line)
{
    QString const trimmed = line.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    // Windows ignores a space at the end of a name, so the name without spaces at its ends comes first.
    for (QString const& name : { trimmed, line }) {
        if (QFileInfo::exists(name)) {
            addImage(name);
            return;
        }
    }
    // A path can have spaces, so a line is a list of names only when a part of it is a file.
    QStringList const names = line.simplified().split(' ');
    bool const is_list = std::any_of(
        names.begin(), names.end(), [](QString const& name) { return QFileInfo(name).isFile(); }
    );
    for (QString const& name : is_list ? names : QStringList(trimmed)) {
        addImage(name);
    }
}

void
CommandLine::setup()
{
    // setup parameters
    m_outputProjectFile = fetchOutputProjectFile();
    m_layoutType = fetchLayoutType();
    m_layoutDirection = fetchLayoutDirection();
    m_colorMode = fetchColorMode();
    m_defaultColorMode = fetchDefaultColorMode();
    m_autoLayer = fetchAutoLayer();
    m_pictureZonesLayer = fetchPictureZonesLayer();
    m_foregroundLayer = fetchForegroundLayer();
    m_dpi = fetchDpi();
    m_outputDpi = fetchDpi("output-dpi");
    m_defaultOutputDpi = fetchDpi("default-output-dpi");
    m_margins = fetchMargins();
    m_defaultMargins = fetchMargins("default-margins");
    m_pageBorders = fetchPageBorders();
    m_alignment = fetchAlignment();
    m_contentDetection = fetchContentDetection();
    m_contentRect = fetchContentRect();
    m_contentDeviation = fetchContentDeviation();
    m_orientation = fetchOrientation();
    m_threshold = fetchThreshold();
    m_despeckleLevel = fetchDespeckleLevel();
    m_deskewAngle = fetchDeskewAngle();
    m_deskewMode = fetchDeskewMode();
    m_skewDeviation = fetchSkewDeviation();
    m_startFilterIdx = fetchStartFilterIdx();
    m_endFilterIdx = fetchEndFilterIdx();
    m_matchLayoutTolerance = fetchMatchLayoutTolerance();
    m_dewarpingMode = fetchDewarpingMode();
    m_deskewPictures = fetchDeskewPictures();
    m_outputRotation = fetchOutputRotation();
    m_compressionBW = fetchCompressionBW();
    m_compressionColor = fetchCompressionColor();
    m_language = fetchLanguage();
    m_windowTitle = fetchWindowTitle();
    m_pageDetectionBox = fetchPageDetectionBox();
    m_pageDetectionTolerance = fetchPageDetectionTolerance();
    m_defaultNull = fetchDefaultNull();

#ifdef ENABLE_MUPDF
#define MUPDF_MASK "|pdf"
#else
#define MUPDF_MASK ""
#endif
    QRegularExpression exp("^.*(tif|tiff|jpg|jpeg|bmp|gif|png|pbm|pgm|ppm|xbm|xpm" MUPDF_MASK ")$", QRegularExpression::CaseInsensitiveOption);
    // setup images
    for (int i = 0; i < (int)m_files.size(); ++i) {
        QRegularExpressionMatch match = exp.match(m_files[i].filePath());
        if (! match.hasMatch()) {
#ifdef DEBUG
            std::cout << "Skipping file: " << m_files[i].filePath().toStdString() << std::endl;
#endif
            continue;
        }
        // create ImageFileInfo and push to images
        std::vector<ImageMetadata> vMetadata;
        if (!m_gui) {
            // The CLI reads the DPI, the size and the pages from the file with the loaders of the GUI.
            ImageMetadataLoader::load(
                m_files[i].absoluteFilePath(), [&](ImageMetadata const& m) { vMetadata.push_back(m); }
            );
            // PdfReader renders each page at the DPI that its loader gives, so a different DPI would not match the pixels.
            bool const pdf = m_files[i].suffix().compare("pdf", Qt::CaseInsensitive) == 0;
            bool const forced = hasDpi();
            for (ImageMetadata& m : vMetadata) {
                if (pdf) {
                    continue;
                }
                // The DPI checks of the Fix DPI dialog also catch the 72 and 96 placeholders and pages that are too large.
                bool const usable = m.horizontalDpiStatus() == ImageMetadata::DPI_OK
                                    && m.verticalDpiStatus() == ImageMetadata::DPI_OK;
                if (forced || !usable) {
                    m.setDpi(m_dpi);
                }
            }
        }
        if (vMetadata.empty()) {
            ImageMetadata metadata;
            metadata.setDpi(m_dpi);
            vMetadata.push_back(metadata);
        }
        ImageFileInfo image_info(m_files[i], vMetadata);
        m_images.push_back(image_info);
    }
}

void
CommandLine::printHelp()
{
    std::cout << std::endl;
    std::cout << "Scan Tailor is a post-processing tool for scanned pages." << std::endl;
    std::cout << "Version: " << VERSION << std::endl;
    std::cout << std::endl;
    std::cout << "ScanTailor usage: " << std::endl;
    std::cout << "\t1) scantailor" << std::endl;
    std::cout << "\t2) scantailor <project_file>" << std::endl;
    std::cout << "\t3) scantailor-cli [options] <images|directory|-> <output_directory>" << std::endl;
    std::cout << "\t4) scantailor-cli [options] <project_file> [output_directory]" << std::endl;
    std::cout << std::endl;
    std::cout << "1)" << std::endl;
    std::cout << "\tstart ScanTailor's GUI interface" << std::endl;
    std::cout << "2)" << std::endl;
    std::cout << "\tstart ScanTailor's GUI interface and load project file" << std::endl;
    std::cout << "3)" << std::endl;
    std::cout << "\tbatch processing images from command line; no GUI" << std::endl;
    std::cout << "\tfile names are collected from arguments, input directory or stdin (-), one name on each line" << std::endl;
    std::cout << "4)" << std::endl;
    std::cout << "\tbatch processing project from command line; no GUI" << std::endl;
    std::cout << "\tif output_directory is specified as last argument, it overwrites the one in project file" << std::endl;
    std::cout << std::endl;
    std::cout << "Options:" << std::endl;
    std::cout << "\t--help, -h" << std::endl;
    std::cout << "\t--verbose, -v" << std::endl;
    std::cout << "\t--json-progress\t\t\t\t-- print one JSON object per line on stdout for each stage and page;" << std::endl;
    std::cout << "\t\t\t\t\t\t   all other text (also --verbose text) goes to stderr;" << std::endl;
    std::cout << "\t\t\t\t\t\t   \"pages\" is the number of pages of the stage in this run, and \"index\" is the" << std::endl;
    std::cout << "\t\t\t\t\t\t   0-based position of the page in the project pages of that stage;" << std::endl;
    std::cout << "\t\t\t\t\t\t   \"warning\" lines tell about problems that do not stop the run; then the status in the" << std::endl;
    std::cout << "\t\t\t\t\t\t   \"run_end\" line is \"warning\" and the exit code stays 0; other values: ok, error;" << std::endl;
    std::cout << "\t\t\t\t\t\t   when filter 2 splits an image in the run, the later stages count each half;" << std::endl;
    std::cout << "\t\t\t\t\t\t   \"skipped\":true in an output page_done line: the output file was current" << std::endl;
    std::cout << "\t--language=<cs|de|...>\t-- default: language in settings file or system language if it's missing" << std::endl;
    std::cout << "\t--layout=, -l=<0|1|1.5|2>\t\t-- default: 0" << std::endl;
    std::cout << "\t\t\t  0: auto detect" << std::endl;
    std::cout << "\t\t\t  1: one page layout" << std::endl;
    std::cout << "\t\t\t1.5: one page layout but cutting is needed" << std::endl;
    std::cout << "\t\t\t  2: two page layout" << std::endl;
    std::cout << "\t--layout-direction=, -ld=<lr|rl>\t-- default: lr, and a project keeps its own direction;" << std::endl;
    std::cout << "\t\t\t\t\t\t   it sets the order and the output file names (1L, 2R) of the two halves of an image," << std::endl;
    std::cout << "\t\t\t\t\t\t   so for a project, it does not work together with --pages" << std::endl;
    std::cout << "\t--orientation=<left|right|upsidedown|none|auto>\n\t\t\t\t\t\t-- default: none" << std::endl;
    std::cout << "\t\t\t\t\t\t   auto: find the rotation of each image from its text; an image without a clear result keeps its rotation;" << std::endl;
    std::cout << "\t\t\t\t\t\t   with --pages, it also reads the other images of the project to find the book rotation" << std::endl;
    std::cout << "\t--detect-orientation=<list file>\t-- print one JSON line with the detected rotation for each image path in the file," << std::endl;
    std::cout << "\t\t\t\t\t\t   one path (or path, tab, page) per line, and stop; it needs no project and no output directory" << std::endl;
    std::cout << "\t--rotate=<0.0...360.0>\t\t\t-- it also sets deskew to manual mode" << std::endl;
    std::cout << "\t--deskew=<auto|manual>\t\t\t-- default: auto" << std::endl;
    std::cout << "\t--deskew-pictures[=<true|false|1|0>]\t-- default: " << (_key_deskew_picture_edges_def ? "true" : "false")
              << "; on a page that is mostly a photo or a plate, find the" << std::endl;
    std::cout << "\t\t\t\t\t\t   auto deskew angle from the straight edges of the picture, not from text lines;" << std::endl;
    std::cout << "\t\t\t\t\t\t   pages that have a deskew angle in the project keep it" << std::endl;
    std::cout << "\t--skew-deviation=<0.0...)\t\t-- default: 5.0; pages with bigger skew deviation will be painted in red" << std::endl;
    std::cout << "\t--disable-content-detection\t\t-- default: enabled" << std::endl;
    std::cout << "\t--enable-page-detection\t\t\t-- default: disabled" << std::endl;
    std::cout << "\t--enable-fine-tuning\t\t\t-- default: disabled; if page detection enabled it moves edges while corners are in black" << std::endl;
    std::cout << "\t--force-disable-page-detection\t\t-- switch page detection from page project off if enabled and set content detection to manual mode" << std::endl;
    std::cout << "\t--disable-content-text-mask\n\t\t\t\t\t\t-- disable using text mask to estimate a content box" << std::endl;
    std::cout << "\t--content-detection=<cautious|normal|aggressive>\n\t\t\t\t\t\t-- default: normal" << std::endl;
    std::cout << "\t--content-deviation=<0.0...)\t\t-- default: 1.0; pages with bigger content deviation will be painted in red" << std::endl;
    std::cout << "\t--content-box=<<left_offset>x<top_offset>:<width>x<height>>" << std::endl;
    std::cout << "\t\t\t\t\t\t-- if set the content detection is se to manual mode" << std::endl;
    std::cout << "\t\t\t\t\t\t   example: --content-box=100x100:1500x2500" << std::endl;
    std::cout << "\t--content-snap=<file>[:L|R]@<x>,<y>[:nearest|h|v|hv|left|right|top|bottom][;...]" << std::endl;
    std::cout << "\t\t\t\t\t\t-- like a double-click on the content box in the GUI (Select Content);" << std::endl;
    std::cout << "\t\t\t\t\t\t   <file>: name, or path (relative to the project) when names repeat:" << std::endl;
    std::cout << "\t\t\t\t\t\t   the nearest box edge snaps to the ink around page point x,y" << std::endl;
    std::cout << "\t\t\t\t\t\t   (h: left/right edge only, v: top/bottom only, hv: corner," << std::endl;
    std::cout << "\t\t\t\t\t\t   left|right|top|bottom: that edge, wherever the point is);" << std::endl;
    std::cout << "\t\t\t\t\t\t   a point outside the box adds that ink to the box. Sets manual mode." << std::endl;
    std::cout << "\t\t\t\t\t\t   example: --content-snap=\"0100.jpg:L@1830,420:h;0101.jpg:R@95,2400\"" << std::endl;
    std::cout << "\t--fill-zone=<file>[#<page>][:L|R]@<x>,<y>,<width>,<height>[:auto|#rrggbb][;...]" << std::endl;
    std::cout << "\t\t\t\t\t\t-- adds a fill zone to the page, as the Fill Zones tab of the GUI does (Output);" << std::endl;
    std::cout << "\t\t\t\t\t\t   the numbers are pixels of the scan file; default color: white;" << std::endl;
    std::cout << "\t\t\t\t\t\t   auto: the color of the pixels around the zone" << std::endl;
    std::cout << "\t\t\t\t\t\t   <file>: name, or path (relative to the project) when names repeat" << std::endl;
    std::cout << "\t\t\t\t\t\t   :L|R: the half of a split image; #<page>: the page of a multi-page file, from 1" << std::endl;
    std::cout << "\t\t\t\t\t\t   example: --fill-zone=\"0100.jpg:L@120,80,400,150;0101.jpg@95,2400,300,90:auto\"" << std::endl;
    std::cout << "\t--enable-auto-margins\t\t\t-- sets the margins to original ones (based on detected page or image size)" << std::endl;
    std::cout << "\t--margins=<number>\t\t\t-- sets left, top, right and bottom margins to same number." << std::endl;
    std::cout << "\t\t--margins-left=<number>" << std::endl;
    std::cout << "\t\t--margins-right=<number>" << std::endl;
    std::cout << "\t\t--margins-top=<number>" << std::endl;
    std::cout << "\t\t--margins-bottom=<number>" << std::endl;
    std::cout << "\t--default-margins=<number>\t\t\t-- sets left, top, right and bottom margins, for new pages, to same number." << std::endl;
    std::cout << "\t\t--default-margins-left=<number>" << std::endl;
    std::cout << "\t\t--default-margins-right=<number>" << std::endl;
    std::cout << "\t\t--default-margins-top=<number>" << std::endl;
    std::cout << "\t\t--default-margins-bottom=<number>" << std::endl;
    std::cout << "\t--match-layout=<true|false>\t\t-- default: true" << std::endl;
    std::cout << "\t--match-layout-tolerance=<0.0...)\t-- default: off" << std::endl;
    std::cout << "\t--match-layout-default=<true|false>\t-- default: true" << std::endl;
    std::cout << "\t--alignment=<center|original|auto>\t-- sets vertical to original and horizontal to center" << std::endl;
    std::cout << "\t\t--alignment-vertical=<top|center|bottom|original>" << std::endl;
    std::cout << "\t\t--alignment-horizontal=<left|center|right|original>" << std::endl;
    std::cout << "\t--alignment-tolerance=<float>\t\t-- sets tolerance for auto alignment" << std::endl;
    std::cout << "\t--dpi=<number>\t\t\t\t-- sets x and y dpi of the input images (overrides the DPI in the files).\n\t\t\t\t\t\t   default: the DPI in each file; 600 when it is missing or not plausible.\n\t\t\t\t\t\t   PDF pages always keep the DPI that they are rendered at." << std::endl;
    std::cout << "\t\t--dpi-x=<number>" << std::endl;
    std::cout << "\t\t--dpi-y=<number>" << std::endl;
    std::cout << "\t--output-dpi=<number>\t\t\t-- sets x and y output dpi. default: 600" << std::endl;
    std::cout << "\t\t--output-dpi-x=<number>" << std::endl;
    std::cout << "\t\t--output-dpi-y=<number>" << std::endl;
    std::cout << "\t--default-output-dpi=<number>\t\t-- default output dpi for pages created by split filter in gui" << std::endl;
    std::cout << "\t--color-mode=<black_and_white|color_grayscale|mixed>\n\t\t\t\t\t\t-- default: black_and_white" << std::endl;
    std::cout << "\t--picture-shape=<free|rectangular>\n\t\t\t\t\t\t-- default: free" << std::endl;
    std::cout << "\t--default-color-mode=<...>\t\t-- sets default value for new images created by split filter" << std::endl;
    std::cout << "\t--picture-shape=<free|rectangular>\n\t\t\t\t\t\t-- default: free" << std::endl;
    std::cout << "\t--white-margins\t\t\t\t-- default: false" << std::endl;
    std::cout << "\t--normalize-illumination\t\t-- default: false" << std::endl;
    std::cout << "\t--fill-offcut\t\t\t\t-- color mode only; default: false" << std::endl;
    std::cout << "\t--fill-margins\t\t\t\t-- color mode only, no effect with white margins; default: false" << std::endl;
    std::cout << "\t--filling-color=<background|white|black>\t-- color mode only; default: background" << std::endl;
    std::cout << "\t--grayscale-first[=<true|false|auto>]\t-- color and mixed modes only: convert the original image to grayscale" << std::endl;
    std::cout << "\t\t\t\t\t\t   before all other output steps, so that the output file is grayscale; default: false." << std::endl;
    std::cout << "\t\t\t\t\t\t   auto: convert only the pages where the pictures have no color;" << std::endl;
    std::cout << "\t\t\t\t\t\t   --json-progress then gives grayscale_detected and chroma in the page_done lines." << std::endl;
    std::cout << "\t\t\t\t\t\t   --white-margins, --normalize-illumination and the layer options reset it, so give it again with them." << std::endl;
    std::cout << "\t--threshold=<n>\t\t\t\t-- n<0 thinner, n>0 thicker; default: 0" << std::endl;
    std::cout << "\t--bw-method=<otsu|sauvola|wolf|window|bradley|grad|edgediv>" << std::endl;
    std::cout << "\t\t\t\t\t\t-- black and white output: one threshold for the page (otsu) or a local one; default: otsu" << std::endl;
    std::cout << "\t\t\t\t\t\t   a page with dewarping always uses otsu" << std::endl;
    std::cout << "\t--despeckle=<off|cautious|normal|aggressive>\n\t\t\t\t\t\t-- default: normal" << std::endl;
    std::cout << "\t--dewarping=<off|auto>\t\t\t-- default: off" << std::endl;
    std::cout << "\t--depth-perception=<1.0...3.0>\t\t-- default: 2.0" << std::endl;
    std::cout << "\t--output-rotate=<0|90|180|270|auto>\t-- turns only the final output image clockwise, for example a sideways table;" << std::endl;
    std::cout << "\t\t\t\t\t\t   filters 1-5 keep the book orientation. With 90 or 270, width and height swap. default: 0" << std::endl;
    std::cout << "\t\t\t\t\t\t   auto: find the rotation from the text of each output page; a page without a clear result keeps its rotation" << std::endl;
    std::cout << "\t--start-filter=<1...6>\t\t\t-- default: 4" << std::endl;
    std::cout << "\t--end-filter=<1...6>\t\t\t-- default: 6" << std::endl;
    std::cout << "\t--output-project=, -o=<project_name>" << std::endl;
    std::cout << "\t--threads=, -j=<n|auto>\t\t\t-- process n pages at the same time; default: auto, one page for each logical processor," << std::endl;
    std::cout << "\t\t\t\t\t\t   but at most one page for each GB of free memory, and fewer for large scans; with n > 1, each page uses one thread;" << std::endl;
    std::cout << "\t\t\t\t\t\t   n is at most the number of logical processors, and 2 on 32-bit builds; 0 is the same as auto" << std::endl;
    std::cout << "\t--pages=<file>[:L|R]|[#]<index>[-<index>][;...]" << std::endl;
    std::cout << "\t\t\t\t\t\t-- process only these pages; other pages keep their page settings and output files" << std::endl;
    std::cout << "\t\t\t\t\t\t   <file>: image name, or path (relative to the project) when names repeat;" << std::endl;
    std::cout << "\t\t\t\t\t\t   L|R: left or right half of a split image, else all pages of the image;" << std::endl;
    std::cout << "\t\t\t\t\t\t   when the run includes filter 2, a half selects both halves, because the split can move;" << std::endl;
    std::cout << "\t\t\t\t\t\t   <index>: 0-based page number in the project before this run, or a range like 3-7;" << std::endl;
    std::cout << "\t\t\t\t\t\t   an entry that matches no page, or more than one image, is an error;" << std::endl;
    std::cout << "\t\t\t\t\t\t   project-wide options (deviation limits, page detection box) still apply to all pages" << std::endl;
    std::cout << "\t\t\t\t\t\t   example: --pages=\"0100.jpg:L;0101.jpg;#12\"" << std::endl;
    std::cout << "\t--render-preview=<directory>\t\t-- after the last filter, write a PNG for each page of the run to the directory:" << std::endl;
    std::cout << "\t\t\t\t\t\t   the image after filters 1-3 with the page box and the content box of filter 4" << std::endl;
    std::cout << "\t\t--render-preview-size=<pixels>\t-- maximum length of the long side of a preview; default: 1200" << std::endl;
    std::cout << "\t--dump-masks=<directory>\t\t-- after the last filter, write the 150 DPI analysis masks of filter 4 for each page of the run:" << std::endl;
    std::cout << "\t\t\t\t\t\t   <page>_content.png (the ink), <page>_text.png and <page>_garbage.png (white = set)," << std::endl;
    std::cout << "\t\t\t\t\t\t   and <page>.json with the transforms between the scan, the page and the masks" << std::endl;
    std::cout << "\t\t--dump-content-mask-only\t-- do not make the text and garbage masks; this is faster" << std::endl;
    std::cout << "\t--list-outside-content\t\t\t-- after the last filter, list the pages of the run that have print outside the content box," << std::endl;
    std::cout << "\t\t\t\t\t\t   for example a page number; the most print comes first, with a rectangle for each block" << std::endl;
    std::cout << "\t\t\t\t\t\t   in page pixels (x,y,width,height); stains, stamps and notes are in the list too;" << std::endl;
    std::cout << "\t\t\t\t\t\t   print beside the text in the outer 8 mm of the paper is not in the list, because it looks like a shadow;" << std::endl;
    std::cout << "\t\t\t\t\t\t   ink that touches the paper edge or the split line is not in the list" << std::endl;
    std::cout << "\t--output-dir=<dir>\t\t\t-- the same as the output_directory argument; made if missing" << std::endl;
    std::cout << "\t--save-project[=<project_name>]\t\t-- without a name: write back to the input project" << std::endl;
    std::cout << "\t--tiff-compression=<lzw|deflate|packbits|jpeg|none|default>" << std::endl;
    std::cout << "\t\t\t\t\t\t-- for all output tiffs; the project keeps the value;" << std::endl;
    std::cout << "\t\t\t\t\t\t   without the option: the project value, else lzw; default removes the value;" << std::endl;
    std::cout << "\t\t\t\t\t\t   jpeg applies only to color and grayscale tiffs, ccitt* only to black" << std::endl;
    std::cout << "\t\t\t\t\t\t   and white tiffs; the other tiffs keep their value;" << std::endl;
    std::cout << "\t\t\t\t\t\t   deflate is Adobe Deflate (code 8); deflate-legacy gives the old code 32946;" << std::endl;
    std::cout << "\t\t\t\t\t\t   other names: adobedeflate, lzma, and ccittrle, ccittfax3, ccittfax4 for black and white only" << std::endl;
    std::cout << "\t--tiff-compression-non-bw=<lzw|deflate|packbits|jpeg|none|default>" << std::endl;
    std::cout << "\t\t\t\t\t\t-- only for color and grayscale tiffs, instead of --tiff-compression;" << std::endl;
    std::cout << "\t\t\t\t\t\t   the project keeps the value; default removes it, and then" << std::endl;
    std::cout << "\t\t\t\t\t\t   --tiff-compression applies to these tiffs if it is given" << std::endl;
    std::cout << "\t--tiff-force-rgb\t\t\t-- all output tiffs will be rgb" << std::endl;
    std::cout << "\t--tiff-force-grayscale\t\t\t-- all output tiffs will be grayscale" << std::endl;
    std::cout << "\t--tiff-force-keep-color-space\t\t-- output tiffs will be in original color space" << std::endl;
    std::cout << "\t--window-title=WindowTitle\t\t-- default: project name" << std::endl;
    std::cout << "\t--page-detection-box=<widthxheight>\t\t-- in mm" << std::endl;
    std::cout << "\t\t--page-detection-tolerance=<0.0..1.0>\t-- default: 0.1" << std::endl;
    std::cout << "\t--disable-check-output\t\t\t-- don't check if page is valid when switching to step 6";
    std::cout << std::endl;
}

page_split::LayoutType
CommandLine::fetchLayoutType()
{
    page_split::LayoutType lt = page_split::AUTO_LAYOUT_TYPE;

    if (!hasLayout()) {
        return lt;
    }

    if (m_options.value("layout") == "1") {
        lt = page_split::SINGLE_PAGE_UNCUT;
    } else if (m_options.value("layout") == "1.5") {
        lt = page_split::PAGE_PLUS_OFFCUT;
    } else if (m_options.value("layout") == "2") {
        lt = page_split::TWO_PAGES;
    }

    return lt;
}

Qt::LayoutDirection
CommandLine::fetchLayoutDirection()
{
    Qt::LayoutDirection l = Qt::LeftToRight;
    if (!hasLayoutDirection()) {
        return l;
    }

    QString ld = m_options.value("layout-direction").toLower();
    if (ld == "rl") {
        l = Qt::RightToLeft;
    }

    return l;
}

Dpi
CommandLine::fetchDpi(QString oname)
{
    int xdpi = 600;
    int ydpi = 600;

    if (oname == "default-output-dpi") {
        QSettings settings;
        xdpi = settings.value(_key_output_default_dpi_x, _key_output_default_dpi_x_def).toUInt();
        ydpi = settings.value(_key_output_default_dpi_y, _key_output_default_dpi_y_def).toUInt();
    }

    if (m_options.contains(oname + "-x")) {
        xdpi = m_options.value(oname + "-x").toInt();
    }
    if (m_options.contains(oname + "-y")) {
        ydpi = m_options.value(oname + "-y").toInt();
    }
    if (m_options.contains(oname)) {
        xdpi = m_options.value(oname).toInt();
        ydpi = m_options.value(oname).toInt();
    }

    return Dpi(xdpi, ydpi);
}

output::ColorParams::ColorMode
CommandLine::fetchColorMode()
{
    if (! hasColorMode()) {
        return output::ColorParams::BLACK_AND_WHITE;
    }

    QString cm = m_options.value("color-mode").toLower();

    if (cm == "color_grayscale") {
        return output::ColorParams::COLOR_GRAYSCALE;
    } else if (cm == "mixed") {
        return output::ColorParams::MIXED;
    }

    return output::ColorParams::BLACK_AND_WHITE;
}

output::ColorParams::ColorMode
CommandLine::fetchDefaultColorMode()
{
    if (! hasDefaultColorMode()) {
        return output::ColorParams::BLACK_AND_WHITE;
    }

    QString cm = m_options["default-color-mode"].toLower();

    if (cm == "color_grayscale") {
        return output::ColorParams::COLOR_GRAYSCALE;
    } else if (cm == "mixed") {
        return output::ColorParams::MIXED;
    }

    return output::ColorParams::BLACK_AND_WHITE;
}

bool
CommandLine::fetchAutoLayer()
{
    QString cm = m_options.value("autoLayer", "true").toLower();
    return (cm != "false");
}

bool
CommandLine::fetchPictureZonesLayer()
{
    QString cm = m_options.value("pictureZonesLayer", "false").toLower();
    return (cm != "false");
}

bool
CommandLine::fetchForegroundLayer()
{
    QString cm = m_options.value("foregroundLayer", "false").toLower();
    return (cm != "false");
}

MarginsWithAuto
CommandLine::fetchMargins(QString base, MarginsWithAuto def)
{
    MarginsWithAuto margins(def);

    if (m_options.contains(base)) {
        double m = m_options.value(base).toDouble();
        margins.setTop(m);
        margins.setBottom(m);
        margins.setLeft(m);
        margins.setRight(m);
    }

    QString lstr = base + "-left",
            tstr = base + "-top",
            rstr = base + "-right",
            bstr = base + "-bottom";

    if (m_options.contains(lstr)) {
        margins.setLeft(m_options.value(lstr).toFloat());
    }
    if (m_options.contains(rstr)) {
        margins.setRight(m_options.value(rstr).toFloat());
    }
    if (m_options.contains(tstr)) {
        margins.setTop(m_options.value(tstr).toFloat());
    }
    if (m_options.contains(bstr)) {
        margins.setBottom(m_options.value(bstr).toFloat());
    }

    margins.setAutoMargins(isAutoMarginsEnabled());

    return margins;
}

page_layout::Alignment
CommandLine::fetchAlignment()
{
    page_layout::Alignment alignment(page_layout::Alignment::TOP, page_layout::Alignment::HCENTER);

    if (m_options.contains("match-layout")) {
        m_defaultNull = false;
        if (m_options["match-layout"] == "false") {
            alignment.setNull(true);
        }
        if (m_options["match-layout"] == "true") {
            alignment.setNull(false);
            m_defaultNull = true;
        }
    }

    if (m_options.contains("alignment-tolerance")) {
        alignment.setTolerance(m_options["alignment-tolerance"].toFloat());
    }

    if (m_options.contains("alignment")) {
        if (m_options["alignment"] == "original") {
            alignment.setVertical(page_layout::Alignment::VORIGINAL);
        } else if (m_options["alignment"] == "auto") {
            alignment.setVertical(page_layout::Alignment::VAUTO);
        } else {
            alignment.setVertical(page_layout::Alignment::VCENTER);
        }
        alignment.setHorizontal(page_layout::Alignment::HCENTER);
    }

    if (m_options.contains("alignment-vertical")) {
        QString a = m_options.value("alignment-vertical").toLower();
        if (a == "top") {
            alignment.setVertical(page_layout::Alignment::TOP);
        }
        if (a == "center") {
            alignment.setVertical(page_layout::Alignment::VCENTER);
        }
        if (a == "bottom") {
            alignment.setVertical(page_layout::Alignment::BOTTOM);
        }
        if (a == "original") {
            alignment.setVertical(page_layout::Alignment::VORIGINAL);
        }
        if (a == "auto") {
            alignment.setVertical(page_layout::Alignment::VAUTO);
        }
    }

    if (m_options.contains("alignment-horizontal")) {
        QString a = m_options.value("alignment-horizontal").toLower();
        if (a == "left") {
            alignment.setHorizontal(page_layout::Alignment::LEFT);
        }
        if (a == "center") {
            alignment.setHorizontal(page_layout::Alignment::HCENTER);
        }
        if (a == "right") {
            alignment.setHorizontal(page_layout::Alignment::RIGHT);
        }
        if (a == "original") {
            alignment.setHorizontal(page_layout::Alignment::HORIGINAL);
        }
        if (a == "auto") {
            alignment.setHorizontal(page_layout::Alignment::HAUTO);
        }
    }

    return alignment;
}

Despeckle::Level
CommandLine::fetchContentDetection()
{
    Despeckle::Level level = Despeckle::NORMAL;

    if (hasContentDetection()) {
        QString cm = m_options.value("content-detection").toLower();
        if (cm == "cautious") {
            level = Despeckle::CAUTIOUS;
        } else if (cm == "aggressive") {
            level = Despeckle::AGGRESSIVE;
        }
    }

    return level;
}

QRectF
CommandLine::fetchContentRect()
{
    if (!hasContentRect()) {
        return QRectF();
    }

    QRegularExpression rx("^([\\d\\.]+)x([\\d\\.]+):([\\d\\.]+)x([\\d\\.]+)$");
    QRegularExpressionMatch match = rx.match(m_options.value("content-box"));

    if (match.hasMatch()) {
        return QRectF(match.captured(1).toFloat(), match.captured(2).toFloat(),
                      match.captured(3).toFloat(), match.captured(4).toFloat());
    }

    std::cout << "invalid --content-box=" << m_options.value("content-box").toLocal8Bit().constData() << std::endl;
    exit(1);
}

double
CommandLine::fetchContentDeviation()
{
    if (!hasContentDeviation()) {
        return 1.0;
    }

    return m_options["content-deviation"].toDouble();
}

CommandLine::Orientation
CommandLine::fetchOrientation()
{
    if (!hasOrientation()) {
        return TOP;
    }

    Orientation orient;
    QString cli_orient = m_options.value("orientation");

    if (cli_orient == "left") {
        orient = LEFT;
    } else if (cli_orient == "right") {
        orient = RIGHT;
    } else if (cli_orient == "upsidedown") {
        orient = UPSIDEDOWN;
    } else if (cli_orient == "auto") {
        orient = AUTO_ORIENTATION;
    } else if (cli_orient == "none") {
        orient = TOP;
    } else {
        std::cout << "Wrong orientation " << m_options.value("orientation").toLocal8Bit().constData() << std::endl;
        exit(1);
    }

    return orient;
}

QString
CommandLine::fetchOutputProjectFile()
{
    if (contains("output-project")) {
        return m_options.value("output-project");
    }
    // The name --save-project is the same as in the CLI of ScanTailor Advanced.
    if (contains("save-project")) {
        QString const value(m_options.value("save-project"));
        // Without a file name, the switch saves the result back to the input project.
        return value == "true" ? m_projectFile : value;
    }
    return QString();
}

int
CommandLine::fetchThreshold()
{
    if (!hasThreshold()) {
        return 0;
    }

    return m_options.value("threshold").toInt();
}

double
CommandLine::fetchDeskewAngle()
{
    if (!hasDeskewAngle()) {
        return 0.0;
    }

    return m_options.value("rotate").toDouble();
}

AutoManualMode CommandLine::fetchDeskewMode()
{
    if (!hasDeskew()) {
        return MODE_AUTO;
    }
    return (m_options["deskew"].toLower() == "manual") ? MODE_MANUAL : MODE_AUTO;
}

double
CommandLine::fetchSkewDeviation()
{
    if (!hasSkewDeviation()) {
        return 5.0;
    }

    return m_options["skew-deviation"].toDouble();
}

int
CommandLine::fetchStartFilterIdx()
{
    if (!hasStartFilterIdx()) {
        return 0;
    }

    return m_options.value("start-filter").toInt() - 1;
}

int
CommandLine::fetchEndFilterIdx()
{
    if (!hasEndFilterIdx()) {
        return 5;
    }

    return m_options.value("end-filter").toInt() - 1;
}

bool
CommandLine::fetchDeskewPictures()
{
    if (!hasDeskewPictures()) {
        return _key_deskew_picture_edges_def;
    }

    // A switch without a value gets "true" from the parser.
    QString const value = m_options.value("deskew-pictures").toLower();
    if (value == "true" || value == "1") {
        return true;
    }
    if (value == "false" || value == "0") {
        return false;
    }
    std::cout << "Wrong --deskew-pictures value " << m_options.value("deskew-pictures").toLocal8Bit().constData()
              << ", use true, false, 1 or 0" << std::endl;
    exit(1);
}

int
CommandLine::fetchOutputRotation()
{
    if (!hasOutputRotation()) {
        return 0;
    }

    QString const value = m_options.value("output-rotate");
    if (value == "auto") {
        m_outputRotationAuto = true;
        return 0;
    }
    bool ok = false;
    int const degrees = value.toInt(&ok);
    if (!ok || (degrees != 0 && degrees != 90 && degrees != 180 && degrees != 270)) {
        std::cout << "Wrong output rotation " << value.toLocal8Bit().constData()
                  << ", use 0, 90, 180, 270 or auto" << std::endl;
        exit(1);
    }

    return degrees;
}

output::DewarpingMode
CommandLine::fetchDewarpingMode()
{
    if (!hasDewarping()) {
        return output::DewarpingMode::OFF;
    }

    return output::DewarpingMode(m_options.value("dewarping").toLower());
}

output::DespeckleLevel
CommandLine::fetchDespeckleLevel()
{
    if (!hasDespeckle()) {
        return output::DESPECKLE_NORMAL;
    }

    return output::despeckleLevelFromString(m_options.value("despeckle"));
}

output::DepthPerception
CommandLine::fetchDepthPerception()
{
    if (!hasDepthPerception()) {
        return output::DepthPerception();
    }

    return output::DepthPerception(m_options.value("depth-perception"));
}

float
CommandLine::fetchMatchLayoutTolerance()
{
    if (! hasMatchLayoutTolerance()) {
        return (float) 0.2;
    }

    return m_options["match-layout-tolerance"].toFloat();
}

bool
CommandLine::hasMargins(QString base) const
{
    return (
               m_options.contains(base) ||
               m_options.contains(base + "-left") ||
               m_options.contains(base + "-right") ||
               m_options.contains(base + "-top") ||
               m_options.contains(base + "-bottom")
           );
}

bool
CommandLine::hasAlignment() const
{
    return (
               hasMatchLayoutTolerance() ||
               m_options.contains("alignment") ||
               m_options.contains("alignment-vertical") ||
               m_options.contains("alignment-horizontal") ||
               isAutoMarginsEnabled()
           );
}

bool
CommandLine::hasOutputDpi() const
{
    return (
               m_options.contains("output-dpi") ||
               m_options.contains("output-dpi-x") ||
               m_options.contains("output-dpi-y")
           );
}

bool CommandLine::hasLanguage() const
{
    return m_options.contains("language");
}

// The CLI name deflate gives Adobe Deflate as in Scan Tailor Experimental, because libtiff warns about the legacy Deflate code.
static QString tiffCompressionSettingName(QString const& cli_name)
{
    QString const name = cli_name.toUpper();
    // An empty name removes the project value, and the pages then use the application settings.
    if (name == "DEFAULT") {
        return QString();
    } else if (name == "DEFLATE") {
        return QString("ADOBEDEFLATE");
    } else if (name == "DEFLATE-LEGACY") {
        return QString("DEFLATE");
    }
    return name;
}

// The option applies to the tiffs of one image type only when the method fits that type, so the other value stays as it is.
static bool tiffCompressionFits(QString const& cli_name, bool for_color)
{
    QString const name = tiffCompressionSettingName(cli_name);
    return name.isEmpty() || TiffCompressions::fitsImageType(name, for_color);
}

bool CommandLine::hasTiffCompressionBW() const
{
    return contains("tiff-compression") && !m_options["tiff-compression"].isEmpty()
           && tiffCompressionFits(m_options["tiff-compression"], false);
}

bool CommandLine::hasTiffCompressionColor() const
{
    if (contains("tiff-compression-non-bw") && !m_options["tiff-compression-non-bw"].isEmpty()) {
        return true;
    }
    return contains("tiff-compression") && !m_options["tiff-compression"].isEmpty()
           && tiffCompressionFits(m_options["tiff-compression"], true);
}

QString CommandLine::fetchCompressionBW() const
{
    if (!m_options.contains("tiff-compression")) {
        return QString("LZW");
    } else {
        return tiffCompressionSettingName(m_options["tiff-compression"]);
    }
}

QString CommandLine::fetchCompressionColor() const
{
    QString const non_bw = tiffCompressionSettingName(m_options.value("tiff-compression-non-bw"));
    if (!non_bw.isEmpty()) {
        return non_bw;
    }
    // The value default of the non-bw option removes the color value, and --tiff-compression then gives a new value.
    QString const all = m_options.value("tiff-compression");
    if (!all.isEmpty() && tiffCompressionFits(all, true)) {
        return tiffCompressionSettingName(all);
    }
    return QString();
}

QString CommandLine::tiffCompressionError() const
{
    QStringList names;
    for (QString const& name : TiffCompressions::writableNames()) {
        if (TiffCompressions::canWrite(name, false) || TiffCompressions::canWrite(name, true)) {
            names << (name == "DEFLATE" ? QString("deflate-legacy") : name.toLower());
        }
    }
    names.sort();
    for (QString const& key : {QString("tiff-compression"), QString("tiff-compression-non-bw")}) {
        if (!m_options.contains(key)) {
            continue;
        }
        if (m_options[key].isEmpty()) {
            return "Error: --" + key + "= has no value. Use lzw, deflate, packbits, jpeg, none or default.";
        }
        QString const name = tiffCompressionSettingName(m_options[key]);
        if (name.isEmpty()) {
            continue;
        }
        // A method only for black and white cannot store the color and grayscale tiffs that this option is for.
        bool const bw_only = key == "tiff-compression-non-bw" && TiffCompressions::contains(name)
                             && TiffCompressions::info(name).for_bw_only;
        if (bw_only) {
            return "Error: --" + key + "=" + m_options[key] + " is only for black and white. Use lzw, deflate, packbits, jpeg or none.";
        }
        bool const usable = key == "tiff-compression-non-bw"
                            ? TiffCompressions::canWrite(name, true)
                            : TiffCompressions::canWrite(name, false) || TiffCompressions::canWrite(name, true);
        if (!usable) {
            return "Error: --" + key + "=" + m_options[key] + " is not a compression that the CLI can write. Use lzw, deflate, packbits, jpeg or none,"
                   + " or one of: " + names.join(", ") + ".";
        }
    }
    return QString();
}

QString CommandLine::fetchLanguage() const
{
    if (hasLanguage()) {
        return m_options["language"];
    }

    return "untranslated";
}

QString CommandLine::fetchWindowTitle() const
{
    if (hasWindowTitle()) {
        return m_options["window-title"];
    }

    return "";
}

QSizeF CommandLine::fetchPageDetectionBox() const
{
    if (! hasPageDetectionBox()) {
        return QSizeF();
    }

    QRegularExpression rx("^([\\d\\.]+)x([\\d\\.]+)$");
    if (m_options.contains("page-detection-box")) {
        QRegularExpressionMatch match = rx.match((m_options["page-detection-box"]));
        if (match.hasMatch()) {
            return QSizeF(match.captured(1).toFloat(), match.captured(2).toFloat());
        }
        std::cout << "invalid --page-detection-box=" << m_options["page-detection-box"].toLocal8Bit().constData() << std::endl;
        exit(1);
    } else {
        QSettings settings;
        if (settings.value(_key_content_sel_page_detection_target_page_size_enabled, _key_content_sel_page_detection_target_page_size_enabled_def).toBool()) {
            return settings.value(_key_content_sel_page_detection_target_page_size, _key_content_sel_page_detection_target_page_size_def).toSizeF();
        } else {
            return QSizeF();
        }
    }
}

double CommandLine::fetchPageDetectionTolerance() const
{
    if (hasPageDetectionTolerance()) {
        return m_options["page-detection-tolerance"].toFloat();
    }

    return 0.1;
}

bool CommandLine::fetchDefaultNull()
{

    if (contains("match-layout-default") && m_options["match-layout-default"] == "false") {
        m_defaultNull = true;
    } else {
        m_defaultNull = QSettings().value(_key_alignment_default_alig_null, _key_alignment_default_alig_null_def).toBool();
    }

    return m_defaultNull;
}

void CommandLine::updateSettings()
{
    CommandLine& cli = m_globalInstance;
    cli.m_defaultOutputDpi = cli.fetchDpi("default-output-dpi");
}
