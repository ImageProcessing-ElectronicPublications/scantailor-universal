/*
    Scan Tailor - Interactive post-processing tool for scanned pages.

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

#include "OrderByOutsideContentProvider.h"
#include "Params.h"
#include "PageId.h"
#include <QObject>
#include <QString>
#include <memory>

namespace select_content
{

OrderByOutsideContentProvider::OrderByOutsideContentProvider(IntrusivePtr<Settings> const& settings)
    :   m_ptrSettings(settings)
{
}

int
OrderByOutsideContentProvider::outsideInk(PageId const& page) const
{
    std::unique_ptr<Params> const params(m_ptrSettings->getPageParams(page));
    return params.get() ? params->outsideInk() : -1;
}

bool
OrderByOutsideContentProvider::precedes(
    PageId const& lhs_page, bool const lhs_incomplete,
    PageId const& rhs_page, bool const rhs_incomplete) const
{
    // The value -1 puts the pages with a question mark at the bottom.
    int const lhs_ink = lhs_incomplete ? -1 : outsideInk(lhs_page);
    int const rhs_ink = rhs_incomplete ? -1 : outsideInk(rhs_page);
    if (lhs_ink != rhs_ink) {
        return lhs_ink > rhs_ink;
    }
    return lhs_page < rhs_page;
}

QString
OrderByOutsideContentProvider::hint(PageId const& page) const
{
    int const ink = outsideInk(page);
    if (ink < 0) {
        return QObject::tr("outside the box: ?");
    }
    double const mm_per_pixel = 25.4 / 150;
    return QObject::tr("outside the box: %1 mm²").arg(ink * mm_per_pixel * mm_per_pixel, 0, 'f', 1);
}

} // namespace select_content
