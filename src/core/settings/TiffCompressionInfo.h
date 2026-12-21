#ifndef TIFFCOMPRESSIONINFO_H
#define TIFFCOMPRESSIONINFO_H

#include <QMap>
#include <QStringList>

struct TiffCompressionInfo
{
    QString name;
    int id;
    QString description;
    bool always_shown;
    bool for_bw_only;
};

class TiffCompressions
{
public:
    static const TiffCompressionInfo& info(QString const& name);
    static bool contains(QString const& name) { return compression_data.contains(name); }
    static QStringList const& writableNames();
    // The color and grayscale tiffs cannot use a method only for black and white, and libtiff writes no black and white JPEG.
    static bool fitsImageType(QString const& name, bool for_color);
    static bool canWrite(QString const& name, bool for_color);
    // A project value can use each method that this build can really write for the image type.
    static bool canUse(QString const& name, bool for_color);
    static QMap<QString, TiffCompressionInfo>::const_iterator constBegin() { return compression_data.constBegin(); }
    static QMap<QString, TiffCompressionInfo>::const_iterator constEnd() { return compression_data.constEnd(); }
private:
    // The table stays constant after the static initialization, so the worker threads can read it without a lock.
    static QMap<QString, TiffCompressionInfo> const compression_data;
};

#endif // TIFFCOMPRESSIONINFO_H
