// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#ifndef PDFCOLOR_H
#define PDFCOLOR_H

#include "pdfglobal.h"
#include "pdfconstants.h"

#include <array>
#include <type_traits>

namespace pdf
{

/// Color of any color space: the components in the order of the space, by value and without an allocation. Every color space
/// has at most \p MAXIMUM_SIZE components, one with more is refused, when it is read from a document
/// (PDFAbstractColorSpace::createColorSpace). A number of components, which is given by a document, has to be checked before
/// a color is created from it.
///
/// The items of \p getValues behind the components are always zero.
class PDFColor
{
public:
    using value_type = PDFColorComponent;

    static constexpr size_t MAXIMUM_SIZE = PDF_MAX_COLOR_COMPONENTS;
    using Values = std::array<PDFColorComponent, MAXIMUM_SIZE>;

    constexpr PDFColor() = default;

    template<typename... Arguments, typename std::enable_if<(sizeof...(Arguments) > 0) && sizeof...(Arguments) <= MAXIMUM_SIZE && (std::is_convertible_v<Arguments, PDFColorComponent> && ...), int>::type = 0>
    constexpr PDFColor(Arguments... components) :
        m_values{ components... },  // Not ({ ... }): that is a copy of a temporary array
        m_size(sizeof...(Arguments))
    {

    }

    /// Number of the components
    constexpr size_t size() const { return m_size; }

    /// Returns true, if the color has no component
    constexpr bool empty() const { return m_size == 0; }

    /// Returns the component at the fixed index, which must be lesser than the size
    template<size_t index>
    constexpr const PDFColorComponent& get() const
    {
        static_assert(index < MAXIMUM_SIZE);
        Q_ASSERT(index < m_size);
        return m_values[index];
    }

    /// Returns the component at the fixed index, which must be lesser than the size
    template<size_t index>
    constexpr PDFColorComponent& get()
    {
        static_assert(index < MAXIMUM_SIZE);
        Q_ASSERT(index < m_size);
        return m_values[index];
    }

    constexpr const PDFColorComponent& operator[](size_t index) const
    {
        Q_ASSERT(index < m_size);
        return m_values[index];
    }

    constexpr PDFColorComponent& operator[](size_t index)
    {
        Q_ASSERT(index < m_size);
        return m_values[index];
    }

    /// All items, those behind the components are zero
    constexpr const Values& getValues() const { return m_values; }

    /// Removes all components
    constexpr void clear() { resize(0); }

    /// Adds a component. A color with \p MAXIMUM_SIZE components is not changed (it is an error of the caller).
    constexpr void push_back(PDFColorComponent component)
    {
        Q_ASSERT(m_size < MAXIMUM_SIZE);
        if (m_size < MAXIMUM_SIZE)
        {
            m_values[m_size++] = component;
        }
    }

    /// Changes the number of the components. The added ones are zero, also when the color had more of them before.
    /// \param size New size, a larger one than \p MAXIMUM_SIZE is \p MAXIMUM_SIZE (it is an error of the caller)
    constexpr void resize(size_t size)
    {
        Q_ASSERT(size <= MAXIMUM_SIZE);
        const size_t newSize = size < MAXIMUM_SIZE ? size : MAXIMUM_SIZE;
        for (size_t i = newSize; i < m_size; ++i)
        {
            m_values[i] = 0.0f;
        }
        m_size = quint32(newSize);
    }

    /// Returns the last component. The color must not be empty.
    constexpr const PDFColorComponent& back() const
    {
        Q_ASSERT(m_size > 0);
        return m_values[m_size > 0 ? m_size - 1 : 0];
    }

    /// Removes the last component. An empty color is not changed (it is an error of the caller).
    constexpr void pop_back()
    {
        Q_ASSERT(m_size > 0);
        resize(m_size > 0 ? m_size - 1 : 0);
    }

    /// Colors are equal, if they have the same number of components and the components are equal as numbers
    constexpr bool operator==(const PDFColor& other) const
    {
        if (m_size != other.m_size)
        {
            return false;
        }

        for (size_t i = 0; i < m_size; ++i)
        {
            if (m_values[i] != other.m_values[i])
            {
                return false;
            }
        }

        return true;
    }

private:
    Values m_values = { };
    quint32 m_size = 0;
};

static_assert(std::is_trivially_copyable_v<PDFColor>);

}   // namespace pdf

#endif // PDFCOLOR_H
