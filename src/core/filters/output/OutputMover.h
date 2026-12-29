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

#ifndef OUTPUT_OUTPUTMOVER_H_
#define OUTPUT_OUTPUTMOVER_H_

class QImage;
class QRect;
class QSize;

namespace output
{

// Gives a null image when the page has ink outside the content area or on an edge that the move can cut.
QImage moveOutput(QImage const& image, QRect const& old_content, QSize const& new_size, QRect const& new_content);

} // namespace output

#endif
