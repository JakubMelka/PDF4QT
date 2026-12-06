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

#ifndef PDFCONTENTCOLOR_H
#define PDFCONTENTCOLOR_H

#include "pdfcontentnode.h"
#include "pdfcontentstate.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QString>

#include <optional>
#include <vector>

namespace pdf
{
class PDFContentEditSession;

// Edit Content, stage E4, package P41 (colors and print). Plan: zadani_jadro.md 4.8 (colors, the table of the color
// spaces), 4.4 (R-4: resources); zadani_gui.md 4.19 (the card Fill and stroke); zadani.md KE.5, QE.9. The types of this
// header are complete (the stops of a shading, the blending space of a transparency group and the base color of an
// uncolored tiling pattern of package P43 use them); the bodies of PDFContentColorSpaces and PDFContentColorConverter
// are in pdfcontentcolor.cpp (package P41). The commands are in pdfcontentcommands_color.h.
//
// =====================================================================================================================
// CONTRACT 1 - A COLOR IN ANY COLOR SPACE, BY REFERENCE
// =====================================================================================================================
//
// What exists since stage E0 and is NOT changed: PDFContentColorValue (pdfcontentstate.h) carries a color as the
// content sets it - a device space by its name, or the object of the color space (a reference or a direct object), the
// components and a pattern -, and PDFContentStreamWriter::appendColor writes it:
//   - a device space:   "c g" / "r g b rg" / "c m y k k" (stroking: G, RG, K);
//   - any other space:  "/<name> cs  c1 ... cn scn" (stroking: "/<name> CS  c1 ... cn SCN"), where <name> is the name of
//     the color space object in the /ColorSpace resources of the written container (PDFContentResources::addObject(
//     ColorSpace, "CS", object): the name, under which the object is there already, else a new name - never a name in
//     use; R-4).
// The operator after cs / CS is ALWAYS scn / SCN. ISO 32000-2, 8.6.8 (the table of the color operators; the same
// in PDF 1.7, Table 4.24): SC / sc take the components of DeviceGray, CalGray, Indexed (1), DeviceRGB, CalRGB, Lab (3),
// DeviceCMYK (4); SCN / scn are "the same as SC / sc, but also support Pattern, Separation, DeviceN and ICCBased". So
// scn is valid for every family and the editor needs no second form. A reader of written content must accept both;
// a test, which compares bytes, expects scn / SCN.
//
// The editor creates NO color space object. A color space is used by reference:
//   - a reference of the document stays that reference in the resources of the container, which gets the color;
//   - a direct object (an array [/ICCBased 12 0 R] written directly in the /ColorSpace dictionary of a page) is added as
//     the same direct value (a copy of a direct value is no new indirect object);
//   - a name as the value of a /ColorSpace entry (/CS0 /DeviceRGB) is that name;
//   - the default color spaces (/DefaultGray, /DefaultRGB, /DefaultCMYK of the /ColorSpace resources) are kept as every
//     other resource entry and are never applied by the editor (NOTES.txt): a color the editor sets in DeviceRGB is
//     written as rg, whatever /DefaultRGB says.
// The container, which gets the color, may be another one than the container the space was listed from (the page, a
// form with its own resources, a form, which inherits the resources of its caller): the object is added to the
// resources of the container of the node, as every resource of a command is (PDFContentCommandWork).
//
// The families, their components and what the card shows (ISO 32000-2, 8.6.4 - 8.6.6; PDFContentColorComponentInfo):
//
//   family       n      range of a component                          initial color (8.6.x)      the card shows
//   DeviceGray   1      0 ... 1                                       0                          percent
//   DeviceRGB    3      0 ... 1                                       0 0 0                      percent
//   DeviceCMYK   4      0 ... 1                                       0 0 0 1                    percent
//   CalGray      1      0 ... 1                                       0                          percent
//   CalRGB       3      0 ... 1                                       0 0 0                      percent
//   Lab          3      L* 0 ... 100; a*, b* by /Range                0 and 0 clamped into the   numbers (L*, a*, b*),
//                       [amin amax bmin bmax], default -100 ... 100   range of a*, b*            never percent
//   ICCBased     /N     by /Range, default 0 ... 1 per component      0 clamped into the range   percent, when the range
//                       (/N is 1, 3 or 4)                             of each component          is 0 ... 1, else numbers
//   Indexed      1      an integer 0 ... hival (hival <= 255)         0                          one integer, no percent
//   Separation   1      a tint 0 ... 1                                1                          percent ("Tint")
//   DeviceN      n      a tint 0 ... 1 each (n <= MAXIMUM_COMPONENTS) 1 each                     percent, one field per
//                                                                                                colorant name
//   Pattern      -      no components of its own (the tint components of an uncolored pattern are those of the base
//                       space); never set by the color commands - see pdfcontentcommands_groups.h (SetPatternFill)
//
// Values (PDFContentColorSpaces::check): the number of the components must be n and every component finite, else the
// color is refused with a text. A component outside of its range is NOT refused: it is clamped to the nearest value of
// the range (ISO 32000-2, 8.6.8: a reader does the same, so the written value is what a reader would use); the component
// of Indexed is rounded to the nearest integer first (8.6.6.3). The written operands are the clamped values.
//
// Precision. The commands of E0 read a color of the content from the state of the renderer, whose components are of the
// type float (PDFContentCommandHelper::makeColorValue; the owner deferred it, GUI_overhaul/k_udelani.md item 15). The
// types here make it NO worse and do not fix it: PDFContentColor keeps its components as PDFReal (double), a value the
// user types or a conversion computes is written with the precision of the stream writer; a color read from the state
// (the color shown for an object the editor did not color) is still the float value. The same holds for Lab and
// ICCBased components outside of 0 ... 1: they are read from the operands as the state keeps them.
//
// What is colored (the commands of pdfcontentcommands_color.h): the fill and the stroke of a path, the fill and the
// stroke of a text (by its rendering mode). NOT colored by these commands: an image and an inline image (also a stencil
// mask, which is painted with the fill color: ISO 32000-2, 8.9.6.2 - it keeps the color of its place, as in E0), a
// shading (its colors are its stops: pdfshadingwriter.h), a use of a form, and everything inside of the cell of an
// uncolored tiling pattern (PDFContentContainer::isColorIgnored: ISO 32000-2, 8.7.3.3 - the color operators have no
// effect there).
//
// The spaces the menu of a paint row offers (PDFContentColorSpaces::list), in this order:
//   1. "Device": DeviceGray, DeviceRGB, DeviceCMYK - always, in this order;
//   2. "Profiles in the document": the CalGray, CalRGB, Lab and ICCBased spaces;
//   3. "Spot colors": the Separation and DeviceN spaces (not a Separation of the colorant /None; /All is offered);
//   then the row "Pattern..." (package P43: PDFAppEditContentPatternService) - not a part of this list.
// Groups 2 and 3 come from the /ColorSpace entries of the resources of the LOADED containers of the session (the pages
// the editor has opened, their forms and pattern cells; PDFContentContainer::getResources, the entries as they were
// read, the color spaces a command has added included) - no walk over the document (zadani.md QE.9: the palette of the
// edited pages). Each space once: two entries are the same space, when their objects are equal by
// PDFContentColorSpace::isEqual. Not offered: Indexed (a color of an Indexed space is one of its table; the index of an
// object already in such a space is shown and can be changed, the space is no target), Pattern, a name of a device
// space, a space, which cannot be read. Order inside of a group: by the label (QString::localeAwareCompare is NOT
// used - the plain order of the code points, so a test and a script see one order), then by the family, then by the
// reference (object number, generation), a direct object after every reference. Bound: the containers in the order of
// their keys, at most MAXIMUM_LISTED_SPACES spaces of groups 2 and 3 together; the entries beyond are not listed (the
// list says so by PDFContentColorSpaceList::isTruncated). A color space is resolved to the depth
// COLOR_SPACE_MAX_LEVEL_OF_RECURSION of pdfcolorspaces.h (PDFAbstractColorSpace::createColorSpace does it).
//
// Thread: every function of this header is called in the thread of the session (the GUI thread, or the thread of a run
// of the tool); the types are plain values and may be copied to any thread. Undo: nothing here changes the model.
//
// Failures (the texts of this header; all translated by the class named, each ends with a period):
//   "The color space cannot be read."                                          (resolve: not a color space, too deep)
//   "A color of the space %1 has %2 components, %3 were given."               (check; when the space has one component:
//                                                                               "... has 1 component, %Ln were given.",
//                                                                               when one was given: "... has %Ln
//                                                                               components, 1 was given.")
//   "A color component is not a number."                                       (check: not finite)
//   "A pattern is not a color of this command."                                (fromValue is given a pattern and the
//                                                                               caller asked for a plain color)
//
// Test rows (UnitTestsContentColor; expected values by hand from the table above and from ISO 32000-2, 8.6):
//   deviceSpaces            createDevice(DeviceGray / DeviceRGB / DeviceCMYK): n = 1 / 3 / 4, every range 0 ... 1,
//                           isPercent, the initial colors 0 / 0 0 0 / 0 0 0 1; deviceSpace is the name, object is null.
//   colorToValue            PDFContentColor{ createDevice(DeviceRGB), { 0.2, 0.4, 0.6 } }.toValue(): deviceSpace
//                           "DeviceRGB", a null colorSpaceObject, the three components, no pattern; a color of a space
//                           with an object: an empty deviceSpace and that object.
//   spaceEquality           isEqual: two device spaces of one family; two spaces of the same reference; a device space
//                           and a space with an object are different; two different references are different.
//   resolveLab              [/Lab << /WhitePoint [0.9505 1 1.089] /Range [-128 127 -128 127] >>]: Lab, n = 3, ranges
//                           0 ... 100, -128 ... 127, -128 ... 127, no percent, the initial color 0 0 0; without /Range:
//                           -100 ... 100.
//   resolveIccRange         an ICCBased stream with /N 3 and /Range [0 1 -1 1 0 2]: three components with these ranges,
//                           percent only for the first; the initial color 0 0 0; with /Range [0.5 1 0 1 0 1]: the
//                           initial color 0.5 0 0 (0 clamped into the range).
//   resolveIndexed          [/Indexed /DeviceRGB 3 <000000 FF0000 00FF00 0000FF>]: n = 1, range 0 ... 3, isInteger,
//                           baseFamily DeviceRGB; check of the component 1.6 gives 2, of 7 gives 3, of -1 gives 0.
//   resolveSeparation       [/Separation /PANTONE#20286#20C /DeviceCMYK <function>]: n = 1, the label and the colorant
//                           "PANTONE 286 C", the initial color 1, baseFamily DeviceCMYK; /None: isNone; /All: isAll.
//   resolveDeviceN          [/DeviceN [/Cyan /Orange] /DeviceCMYK <function>]: n = 2, the component names "Cyan",
//                           "Orange", the initial color 1 1.
//   resolveRefusals         a number, a dictionary, an array [/Foo], an array, which names itself as its base beyond
//                           the depth limit: no value and the text.
//   checkClamps             DeviceRGB (1.5, -0.2, 0.5) -> (1, 0, 0.5); Lab (120, -200, 50) with the default range ->
//                           (100, -100, 50); two components for DeviceRGB and a not-a-number: refused with the texts.
//   listOrder               a page with /ColorSpace << /CS0 9 0 R (ICCBased "B profile") /CS1 8 0 R (ICCBased
//                           "A profile") /CS2 [/Separation /Spot ...] /CS3 [/Indexed ...] /CS4 8 0 R /DefaultRGB 9 0 R >>:
//                           the list is DeviceGray, DeviceRGB, DeviceCMYK, "A profile" (8 0 R, once), "B profile"
//                           (9 0 R, once - /DefaultRGB is the same object), "Spot"; no Indexed.
//   listBound               MAXIMUM_LISTED_SPACES + 5 Separation spaces in the resources: MAXIMUM_LISTED_SPACES listed,
//                           isTruncated.
//   listOnlyLoaded          a space used only by a page, which is not loaded, is not listed; after the page is loaded
//                           it is.
//   writtenByReference      set_color (pdfcontentcommands_color.h) with a space listed from page 1 for a path of
//                           page 2: the /ColorSpace resources of page 2 have one new entry, whose value is the same
//                           reference; the document has no new object; the content has "/<that name> cs ... scn".
// Mutations to name: sc written instead of scn for ICCBased / Separation; a component of Lab clamped to 0 ... 1; the
// initial tint 0; a direct array turned into a new indirect object; the list read from the document instead of from the
// loaded containers; Indexed offered.

/// The family of a color space (ISO 32000-2, 8.6.3)
enum class PDFContentColorFamily
{
    Unknown,        ///< Not known (the family of a value, whose space was not resolved)
    DeviceGray,
    DeviceRGB,
    DeviceCMYK,
    CalGray,
    CalRGB,
    Lab,
    ICCBased,
    Indexed,
    Separation,
    DeviceN,
    Pattern
};

/// One component of a color space: what a field of the card shows and what a value may be
struct PDFContentColorComponentInfo
{
    QString name;               ///< Translated for the fixed families ("Gray", "Red", "Cyan", "L*", "Tint", "Index"); the name of the colorant for DeviceN; "1", "2", ... for an ICCBased space, whose alternate is not known
    PDFReal minimum = 0.0;      ///< The smallest value (the operand of the content)
    PDFReal maximum = 1.0;      ///< The largest value
    PDFReal initial = 0.0;      ///< The component of the initial color of the space (ISO 32000-2, 8.6.4 - 8.6.6)
    bool isPercent = true;      ///< The card shows 100 x value with a percent sign (minimum 0, maximum 1); else the value itself
    bool isInteger = false;     ///< Indexed: the value is an integer

    bool operator==(const PDFContentColorComponentInfo&) const = default;
};

/// A color space as the content names it: a device space, or an object of the document used by reference. A plain
/// value (copied freely, also between threads); it points to nothing.
struct PDF4QTLIBCORESHARED_EXPORT PDFContentColorSpace
{
    /// The most components of a space (ISO 32000-2, 8.6.6.5: a DeviceN space has at most 32 colorants)
    static constexpr size_t MAXIMUM_COMPONENTS = 32;

    PDFContentColorFamily family = PDFContentColorFamily::Unknown;
    QByteArray deviceSpace;                                             ///< "DeviceGray", "DeviceRGB" or "DeviceCMYK" (PDFContentColorValue::deviceSpace); empty otherwise
    PDFObject object;                                                   ///< The color space of cs / CS as it is in the resources: a reference, a direct array or a name (PDFContentColorValue::colorSpaceObject); null for a device space
    std::vector<PDFContentColorComponentInfo> components;               ///< One per component; empty for Pattern and for a space, which is not valid
    QString label;                                                      ///< The row of the menu: the translated name of a device space ("DeviceRGB" stays as it is), the description of an ICC profile or "ICC profile (N components)", "CalRGB", "Lab", the colorant of a Separation, the colorants of a DeviceN joined by ", ", "Indexed (N colors)"
    QByteArray colorant;                                                ///< Separation: the name of the colorant, decoded ("PANTONE 286 C"); empty otherwise
    PDFContentColorFamily baseFamily = PDFContentColorFamily::Unknown;  ///< Indexed: the family of the base space; Separation, DeviceN: of the alternate space; ICCBased: of /Alternate, else by /N (1 DeviceGray, 3 DeviceRGB, 4 DeviceCMYK)
    QByteArray profileSpace;                                            ///< ICCBased: the signature of the data color space of the profile - the bytes 16 - 19 of its header (ICC.1, 7.2.6): "GRAY", "RGB ", "CMYK", "Lab ", ... -, as PDFContentColorSpaces read it from the document; empty for a profile shorter than that, for every other family and for a space nobody resolved
    PDFInteger maximumIndex = 0;                                        ///< Indexed: hival
    bool isNone = false;                                                ///< Separation of the colorant /None, a DeviceN of /None colorants only: paints nothing (ISO 32000-2, 8.6.6.4)
    bool isAll = false;                                                 ///< Separation of the colorant /All

    /// The space names something: a device space, or an object with a known family
    bool isValid() const { return family != PDFContentColorFamily::Unknown; }

    /// A device space (written by g / rg / k and their stroking forms)
    bool isDevice() const { return !deviceSpace.isEmpty(); }

    /// A space, in which a transparency group may blend and into which a color is converted: DeviceGray, DeviceRGB,
    /// DeviceCMYK, CalGray, CalRGB, and ICCBased WITH A PROFILE OF GRAY, RGB OR CMYK DATA (ISO 32000-2, 11.6.6: not
    /// Lab, not a special space - Pattern, Indexed, Separation, DeviceN; 11.3.4 and 11.6.6 exclude the
    /// "lightness-chromaticity ICCBased colour spaces" too - a profile of L*a*b* data, which 8.6.5.5 allows for a
    /// space of three components, and the like). An ICCBased space is judged by profileSpace: "GRAY", "RGB " or
    /// "CMYK"; a space without it (its profile was not read) is no blending space. (PDFAbstractColorSpace::
    /// isBlendColorSpace of the old core answers by the family only.)
    bool isBlendSpace() const;

    /// The number of the components (0 for Pattern and for a space, which is not valid)
    size_t getComponentCount() const { return components.size(); }

    /// The two values name the same space: the same device space, or the same object - two references by equality,
    /// two direct objects by equality of their values (PDFObject::operator==). A device space never equals a space
    /// with an object (also not the name object /DeviceRGB of a /ColorSpace entry).
    bool isEqual(const PDFContentColorSpace& other) const;

    /// A device space: \p family DeviceGray, DeviceRGB or DeviceCMYK; a space, which is not valid, for any other
    /// family. The label and the names of the components are translated (PDFContentColorSpaces).
    static PDFContentColorSpace createDevice(PDFContentColorFamily family);
};

/// A color in a space: the space and the operands of the color operator. A plain value.
struct PDF4QTLIBCORESHARED_EXPORT PDFContentColor
{
    PDFContentColorSpace space;
    std::vector<PDFReal> components;        ///< The operands (the index of Indexed as a number; the tints)

    bool isValid() const { return space.isValid() && components.size() == space.getComponentCount(); }

    /// The color as a command and the stream writer take it (PDFContentColorValue: the device space or the object of
    /// the space, the components, no pattern). Nothing is checked or clamped here.
    PDFContentColorValue toValue() const;

    /// The initial color of a space (the component infos say it): what a paint row sets, when the user chooses a spot
    /// color of the menu (Separation with the tint 1.00 - choosing a space is no conversion for group 3)
    static PDFContentColor createInitial(const PDFContentColorSpace& space);
};

/// The spaces of PDFContentColorSpaces::list
struct PDFContentColorSpaceList
{
    std::vector<PDFContentColorSpace> device;       ///< DeviceGray, DeviceRGB, DeviceCMYK
    std::vector<PDFContentColorSpace> profiles;     ///< "Profiles in the document": CalGray, CalRGB, Lab, ICCBased
    std::vector<PDFContentColorSpace> spots;        ///< "Spot colors": Separation, DeviceN
    bool isTruncated = false;                       ///< More than PDFContentColorSpaces::MAXIMUM_LISTED_SPACES spaces: the rest is not listed
};

/// Reads the color spaces of the document for the editor (see the head of this file). Static, called in the thread of
/// the session.
class PDF4QTLIBCORESHARED_EXPORT PDFContentColorSpaces
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentColorSpaces)

public:
    PDFContentColorSpaces() = delete;

    /// The most spaces of the groups "Profiles in the document" and "Spot colors" together, which list returns
    static constexpr size_t MAXIMUM_LISTED_SPACES = 256;

    /// Describes a color space object: a reference, a direct array, or a name (a device space by its name gives the
    /// device space of createDevice - isDevice() is true and object is null; /Pattern and [/Pattern base] give the
    /// family Pattern with baseFamily of the base and the component infos of the base). Objects are read as the session
    /// sees them (PDFContentEditSession::getObject).
    /// \param session The session
    /// \param colorSpaceObject The object as it is in the resources
    /// \param errorText Translated reason, when there is no value
    static std::optional<PDFContentColorSpace> resolve(const PDFContentEditSession* session, const PDFObject& colorSpaceObject, QString* errorText);

    /// The space of a name of the /ColorSpace resources of a container (PDFContentContainer::getResources); a name of
    /// a device space ("DeviceRGB", also the abbreviations of an inline image are NOT taken) gives the device space,
    /// when the resources have no entry of that name.
    /// \param session The session
    /// \param container The key of a loaded container
    /// \param resourceName The name without the slash
    /// \param errorText Translated reason, when there is no value
    static std::optional<PDFContentColorSpace> resolveResource(const PDFContentEditSession* session, const PDFContentContainerKey& container, const QByteArray& resourceName, QString* errorText);

    /// The spaces the menu of a paint row offers (the head of this file: the groups, the order, the bound)
    static PDFContentColorSpaceList list(const PDFContentEditSession* session);

    /// The color of a value of the content or of an override (PDFContentColorValue): its space resolved, its
    /// components as they are. A pattern gives the family Pattern (the caller reads PDFContentColorValue::patternObject
    /// itself).
    /// \param session The session
    /// \param value The value
    /// \param errorText Translated reason, when there is no value
    static std::optional<PDFContentColor> fromValue(const PDFContentEditSession* session, const PDFContentColorValue& value, QString* errorText);

    /// Checks a color and clamps its components into the ranges of its space (the head of this file, "Values")
    /// \param color The color; its components are replaced by the clamped ones
    /// \param errorText Translated reason of a refusal
    /// \returns false: the space is not valid, the number of the components is wrong, a component is not finite
    static bool check(PDFContentColor* color, QString* errorText);

    /// The color for the display (a swatch, a field): converted by the color management of the session with the given
    /// rendering intent; an invalid color for a pattern, for a space, which cannot be read, and when the conversion
    /// fails
    static QColor getDisplayColor(const PDFContentEditSession* session, const PDFContentColor& color, RenderingIntent intent);

    /// The translated name of a family ("DeviceGray", "ICC profile", "Spot color", "Pattern", ...): the label of the
    /// kind in a paint row, when a space has no label of its own
    static QString getFamilyName(PDFContentColorFamily family);

    /// Added by package P41: the components of a color of a Separation, DeviceN or Indexed space in its alternate (base)
    /// space - the tint transform applied to the tints (ISO 32000-2, 8.6.6.4, 8.6.6.5), the entry of the table of an
    /// index (8.6.6.3); the family is PDFContentColorSpace::baseFamily. No value for any other space and when the
    /// space or its function cannot be read (the note of a spot color in the card Fill and stroke).
    static std::optional<std::vector<PDFReal>> getAlternateComponents(const PDFContentEditSession* session, const PDFContentColor& color);

    /// Added by the fix wave E4 (FX27a, decision 2): the color space of the content processor for a space - what the
    /// state of a show holds after "cs" of that space (ConvertColor of a text, show by show: the runs of the text get
    /// the converted color into their states). nullptr for Pattern and for a space, which cannot be read.
    static PDFColorSpacePointer createProcessorSpace(const PDFContentEditSession* session, const PDFContentColorSpace& space);
};

/// A profile, between which the color management converted a color (PDFContentColorConversion)
struct PDFContentColorProfile
{
    enum class Kind
    {
        None,           ///< No profile (nothing was converted by the color management)
        DeviceGray,     ///< The profile the color management of the session has for DeviceGray (PDFCMSSettings::deviceGray; the gray output intent of the document instead, when PDFCMSSettings::isConsiderOutputIntent and the document has one)
        DeviceRGB,      ///< The same for DeviceRGB (PDFCMSSettings::deviceRGB)
        DeviceCMYK,     ///< The same for DeviceCMYK (PDFCMSSettings::deviceCMYK)
        Xyz,            ///< No profile: a CalGray, CalRGB or Lab space of the document, whose colors are given to the color management as CIE XYZ (ISO 32000-2, 8.6.5.2 - 8.6.5.4)
        Icc             ///< The ICC profile of an ICCBased space of the document (ISO 32000-2, 8.6.5.5)
    };

    Kind kind = Kind::None;
    QString name;       ///< Icc: the description of the profile (its tag 'desc', as PDFContentColorSpace::label), empty when the profile has none; DeviceGray / DeviceRGB / DeviceCMYK: the name of the device profile of the color management (PDFCMS::getDeviceProfileName - fix wave E4, FX27a), empty when it has none (PDFCMSGeneric); empty for Xyz and None

    bool operator==(const PDFContentColorProfile&) const = default;
};

/// How one color was converted (PDFContentColorConverter::convert)
struct PDFContentColorConversion
{
    enum class Method
    {
        None,               ///< Nothing was converted (convert returned no value)
        ColorManagement,    ///< The color management of the session converted (PDFCMS::transformColorSpace answered true)
        Formulas,           ///< The color management converted nothing (it is off - PDFCMSGeneric -, or it refused these profiles): the formulas of ISO 32000-2, 10.4.2 (contract 2, step 4)
        Copied              ///< The two spaces are one space for the old core (two ICCBased objects of equal profile bytes): the components were copied, nobody was asked
    };

    Method method = Method::None;
    PDFContentColorProfile sourceProfile;   ///< ColorManagement only: the profile the color was converted FROM (of an Indexed, Separation or DeviceN color: the profile of its base / alternate space)
    PDFContentColorProfile targetProfile;   ///< ColorManagement only: the profile the color was converted INTO
    RenderingIntent intent = RenderingIntent::RelativeColorimetric;     ///< The intent the conversion was asked with (the formulas do not use it)

    bool operator==(const PDFContentColorConversion&) const = default;
};

/// Converts a color between two spaces (contract 2 in pdfcontentcommands_color.h, "The conversion of one color")
class PDF4QTLIBCORESHARED_EXPORT PDFContentColorConverter
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentColorConverter)

public:
    PDFContentColorConverter() = delete;

    /// The number of decimals of a converted component (a conversion never writes more: 10^-4 is below one step of
    /// a 12 bit device)
    static constexpr int CONVERTED_DECIMALS = 4;

    /// The space may be the target of a conversion: PDFContentColorSpace::isBlendSpace (so an ICCBased space only
    /// with a profile of gray, RGB or CMYK data)
    static bool isTarget(const PDFContentColorSpace& space);

    /// Converts one color
    /// \param session The session (its color management: PDFContentEditSession::getCms)
    /// \param source The color (not a pattern)
    /// \param target The target space (isTarget)
    /// \param intent The rendering intent of the object
    /// \param errorText Translated reason, when there is no value
    static std::optional<PDFContentColor> convert(const PDFContentEditSession* session, const PDFContentColor& source, const PDFContentColorSpace& target, RenderingIntent intent, QString* errorText);

    /// Converts one color and says how (the same as convert without \p conversion)
    /// \param conversion How the color was converted (may be nullptr); Method::None, when no value is returned
    static std::optional<PDFContentColor> convert(const PDFContentEditSession* session, const PDFContentColor& source, const PDFContentColorSpace& target, RenderingIntent intent, PDFContentColorConversion* conversion, QString* errorText);
};

}   // namespace pdf

#endif // PDFCONTENTCOLOR_H
