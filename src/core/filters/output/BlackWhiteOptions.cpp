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

#include "BlackWhiteOptions.h"
#include <QDomDocument>
#include <QDomElement>
#include <QString>
#include "settings/ini_keys.h"
#include "settings/globalstaticsettings.h"

namespace output
{

BlackWhiteOptions::BlackWhiteOptions()
    : m_thresholdAdjustment(GlobalStaticSettings::m_binrization_threshold_control_default)
    , m_thresholdForegroundAdjustment(m_thresholdAdjustment)
    , m_thresholdMethod(T_OTSU)
    , m_thresholdManual(false)
    , m_thresholdRadius(getThresholdDefaultRadius())
    , m_thresholdCoef(getThresholdDefaultCoef())
{
}

BlackWhiteOptions::BlackWhiteOptions(QDomElement const& el)
    : m_thresholdAdjustment(el.attribute("thresholdAdj").toInt())
    , m_thresholdForegroundAdjustment(el.attribute("thresholdForegAdj").toInt())
    , m_thresholdMethod(parseThresholdMethod(el.attribute("thresholdMethod")))
    , m_thresholdManual(el.attribute("manual") == "1")
    , m_thresholdRadius(el.attribute("thresholdRadius").toInt())
    , m_thresholdCoef(el.attribute("thresholdCoef").toDouble())
{
    // Older versions stored a window size and no manual mark, and Otsu does not use the size.
    if (!m_thresholdManual && m_thresholdMethod != T_OTSU && el.hasAttribute("thresholdWinSize"))
    {
        m_thresholdManual = true;
        m_thresholdRadius = el.attribute("thresholdWinSize").toInt() / 2;
    }
    if (!m_thresholdManual)
    {
        m_thresholdRadius = getThresholdDefaultRadius();
        m_thresholdCoef = getThresholdDefaultCoef();
    }
    else
    {
        if (m_thresholdRadius <= 0)
        {
            m_thresholdRadius = 100;
        }
        if (m_thresholdCoef < 0.0)
        {
            m_thresholdCoef = 0.0;
        }
    }
}

QDomElement
BlackWhiteOptions::toXml(QDomDocument& doc, QString const& name) const
{
    QDomElement el(doc.createElement(name));
    el.setAttribute("thresholdAdj", m_thresholdAdjustment);
    el.setAttribute("thresholdForegAdj", m_thresholdForegroundAdjustment);
    el.setAttribute("thresholdMethod", formatThresholdMethod(m_thresholdMethod));
    if (m_thresholdManual)
    {
        el.setAttribute("manual", "1");
        el.setAttribute("thresholdRadius", m_thresholdRadius);
        el.setAttribute("thresholdCoef", m_thresholdCoef);
    }

    return el;
}

int
BlackWhiteOptions::getThresholdDefaultRadius() const
{
    int threshold_radius = 1;
    switch (m_thresholdMethod)
    {
    case T_OTSU:
        break;
    case T_SAUVOLA:
    case T_WOLF:
    case T_BRADLEY:
        threshold_radius = 100;
        break;
    case T_WINDOW:
        threshold_radius = 50;
        break;
    case T_GRAD:
        threshold_radius = 15;
        break;
    case T_EDGEDIV:
        threshold_radius = 5;
        break;
    }

    return threshold_radius;
}

double
BlackWhiteOptions::getThresholdDefaultCoef() const
{
    double threshold_coef = 0.01;
    switch (m_thresholdMethod)
    {
    case T_OTSU:
        break;
    case T_SAUVOLA:
        threshold_coef = 0.34;
        break;
    case T_WOLF:
    case T_WINDOW:
        threshold_coef = 0.30;
        break;
    case T_BRADLEY:
        threshold_coef = 0.15;
        break;
    case T_GRAD:
    case T_EDGEDIV:
        threshold_coef = 0.75;
        break;
    }

    return threshold_coef;
}

bool
BlackWhiteOptions::operator==(BlackWhiteOptions const& other) const
{
    if (m_thresholdAdjustment != other.m_thresholdAdjustment) {
        return false;
    }
    if (m_thresholdForegroundAdjustment != other.m_thresholdForegroundAdjustment) {
        return false;
    }
    if (m_thresholdMethod != other.m_thresholdMethod)
    {
        return false;
    }
    if (m_thresholdManual != other.m_thresholdManual)
    {
        return false;
    }
    if (m_thresholdRadius != other.m_thresholdRadius)
    {
        return false;
    }
    if (m_thresholdCoef != other.m_thresholdCoef)
    {
        return false;
    }

    return true;
}

bool
BlackWhiteOptions::operator!=(BlackWhiteOptions const& other) const
{
    return !(*this == other);
}

ThresholdFilter
BlackWhiteOptions::parseThresholdMethod(QString const& str, bool* known)
{
    if (known)
    {
        *known = true;
    }
    if (str == "sauvola")
    {
        return T_SAUVOLA;
    }
    else if (str == "wolf")
    {
        return T_WOLF;
    }
    else if (str == "window")
    {
        return T_WINDOW;
    }
    else if (str == "bradley")
    {
        return T_BRADLEY;
    }
    else if (str == "grad")
    {
        return T_GRAD;
    }
    else if (str == "edgediv")
    {
        return T_EDGEDIV;
    }
    else
    {
        if (known)
        {
            *known = str == "otsu";
        }
        return T_OTSU;
    }
}

QString
BlackWhiteOptions::formatThresholdMethod(ThresholdFilter type)
{
    QString str = "";
    switch (type)
    {
    case T_OTSU:
        str = "otsu";
        break;
    case T_SAUVOLA:
        str = "sauvola";
        break;
    case T_WOLF:
        str = "wolf";
        break;
    case T_WINDOW:
        str = "window";
        break;
    case T_BRADLEY:
        str = "bradley";
        break;
    case T_GRAD:
        str = "grad";
        break;
    case T_EDGEDIV:
        str = "edgediv";
        break;
    }
    return str;
}
} // namespace output
