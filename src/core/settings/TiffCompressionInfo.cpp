#include "TiffCompressionInfo.h"

#include "TiffWriter.h"
#include <QPair>
#include <QResource>
#include <tiffio.h>

QMap<QString, TiffCompressionInfo>
init_data()
{
    Q_INIT_RESOURCE(core_resources);

    QMap<QString, TiffCompressionInfo> data;
    const QResource tiff_data(":/TiffCompressionMethods.tsv");
    const QStringList sl = QString::fromUtf8((char const*)tiff_data.data(), tiff_data.size()).split('\n');

    QStringList vals;
    for (QString const& s: sl) {
        vals = s.split('\t');
        if (vals.count() < 5 ||
                vals[0].startsWith("#")) continue;
        TiffCompressionInfo info;
        info.name = vals[0];
        info.id = vals[1].toInt();
        info.description = vals[2];
        info.always_shown = vals[3].toInt();
        info.for_bw_only = vals[4].toInt();
        data[info.name] = info;
    }
    return data;
}

QMap<QString, TiffCompressionInfo> const TiffCompressions::compression_data = init_data();

// The static initialization does all test writes before other threads can write tiffs.
static QMap<QString, QPair<bool, bool> >
init_usable()
{
    // The test writes of read-only codecs give errors that the user does not need to see.
    TIFFErrorHandler const old_error = TIFFSetErrorHandler(nullptr);
    TIFFErrorHandler const old_warning = TIFFSetWarningHandler(nullptr);
    QMap<QString, QPair<bool, bool> > usable;
    for (auto it = TiffCompressions::constBegin(); it != TiffCompressions::constEnd(); ++it) {
        bool const configured = TIFFIsCODECConfigured(uint16(it->id));
        usable[it.key()] = qMakePair(configured && TiffWriter::canWriteCompression(it->id, true),
                                     configured && !it->for_bw_only && TiffWriter::canWriteCompression(it->id, false));
    }
    TIFFSetErrorHandler(old_error);
    TIFFSetWarningHandler(old_warning);
    return usable;
}

static QMap<QString, QPair<bool, bool> > const usable_data = init_usable();

const TiffCompressionInfo&
TiffCompressions::info(QString const& name)
{
    // An unknown name gets an empty entry, as before, but the table does not change.
    static TiffCompressionInfo const unknown{};
    auto const it = compression_data.constFind(name);
    return it == compression_data.constEnd() ? unknown : *it;
}

QStringList const&
TiffCompressions::writableNames()
{
    // Libtiff cannot write the other names of the settings list, or it can write them only for rare pixel formats.
    static QStringList const names = {"LZW", "ADOBEDEFLATE", "DEFLATE", "LZMA", "PACKBITS", "JPEG", "NONE",
                                      "CCITTRLE", "CCITTFAX3", "CCITTFAX4"};
    return names;
}

bool
TiffCompressions::fitsImageType(QString const& name, bool for_color)
{
    auto const it = compression_data.constFind(name);
    if (it == compression_data.constEnd()) {
        return false;
    }
    return for_color ? !it->for_bw_only : it->id != COMPRESSION_JPEG;
}

bool
TiffCompressions::canWrite(QString const& name, bool for_color)
{
    return writableNames().contains(name) && canUse(name, for_color);
}

bool
TiffCompressions::canUse(QString const& name, bool for_color)
{
    if (!fitsImageType(name, for_color)) {
        return false;
    }
    auto const it = usable_data.constFind(name);
    return it != usable_data.constEnd() && (for_color ? it->second : it->first);
}
