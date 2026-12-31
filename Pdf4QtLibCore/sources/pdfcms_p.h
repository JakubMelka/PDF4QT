#ifndef PDFCMS_P_H
#define PDFCMS_P_H

namespace pdf
{

class PDFCMS;
class PDFRenderErrorReporter;

namespace cms
{

// The display name of a device profile is optional, even for a working CMS.
bool lacksDeviceCMYKProfile(const PDFCMS* cms);
void reportCMYKConversionFailure(PDFRenderErrorReporter* reporter);

}   // namespace cms
}   // namespace pdf

#endif
