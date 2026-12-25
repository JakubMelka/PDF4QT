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

// The snippets of UnitTests/scanner_no_dialogs.py --self-test (never compiled)

#include <wia.h>
#include <twain.h>                                                                  // EXPECT TWAIN

namespace pdf
{

// A comment may say, that SelectDeviceDlg, TWAIN and powershell are not used
/* nor QProcess
   nor GetImageDlg */

void PDFProbeWia::dialogs()
{
    m_manager->SelectDeviceDlg(nullptr, 0, 0, &id, &device);                        // EXPECT WIA-DIALOG
    m_manager->SelectDeviceDlgID(nullptr, 0, 0, &id);                               // EXPECT WIA-DIALOG
    m_manager->GetImageDlg(0, id, nullptr, folder, name, &count, &paths, &item);    // EXPECT WIA-DIALOG
    IWiaDevMgr2_GetImageDlg_Proxy(m_manager, 0, id, nullptr, folder);               // EXPECT WIA-DIALOG
    m_item->DeviceDlg(0, nullptr, folder, name, &count, &paths, &items);            // EXPECT WIA-DIALOG
    m_oldManager->AddDeviceDlg(nullptr, 0);                                         // EXPECT WIA-DIALOG
    m_oldItem->
        DeviceDlg(nullptr, 0, 0, &count, &items);                                   // EXPECT WIA-DIALOG
    const long flags = WIA_DEVICE_DIALOG_SINGLE_IMAGE;                              // EXPECT WIA-DIALOG
    CLSIDFromProgID(L"WIA.CommonDialog", &identifier);                              // EXPECT WIA-DIALOG
    if (iid == IID_IWiaErrorHandler)                                                // EXPECT WIA-DIALOG
    {
        *object = static_cast<IWiaAppErrorHandler*>(this);                          // EXPECT MISPLACED
    }

    m_transfer->Download(0, &callback);
    m_manager->EnumDeviceInfo(WIA_DEVINFO_ENUM_LOCAL, &enumerator);
    m_manager->CreateDevice(0, id, &item);
}

void PDFProbeSource::source()
{
    LoadLibraryW(L"TWAINDSM.dll");                                                  // EXPECT TWAIN
    const char* path = "C:/Windows/twain_32/wiatwain.ds"; /* a text */              // EXPECT TWAIN
}

void PDFProbeProgram::start()
{
    QProcess::startDetached(QStringLiteral("viewer"));                              // EXPECT PROGRAM
    m_process.setProgram("PowerShell.exe");                                         // EXPECT PROGRAM
    const char* script = R"(
        scanimage --format=tiff // EXPECT PROGRAM
    )";
    ShellExecuteW(nullptr, L"open", L"ms-settings:printers", nullptr, nullptr, 0);  // EXPECT PROGRAM
    CreateProcessW(nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &information); // EXPECT PROGRAM
    QDesktopServices::openUrl(QUrl("https://example.com//a"));                      // EXPECT PROGRAM
    Launcher::LaunchUriAsync(uri);                                                  // EXPECT PROGRAM
    std::system("lpstat");                                                          // EXPECT PROGRAM
    FILE* pipe = popen("lsusb", "r");                                               // EXPECT PROGRAM
    m_manager->RegisterEventCallbackProgram(0, id, &guid, line, name, text, icon);  // EXPECT PROGRAM
    m_stillImage->LaunchApplicationForDevice(name, nullptr, nullptr);               // EXPECT PROGRAM
    const pid_t child = fork();                                                     // EXPECT PROGRAM
    syscall(SYS_execve, name);                                                      // EXPECT PROGRAM
    _wspawnl(_P_NOWAIT, name, name, nullptr);                                       // EXPECT PROGRAM
    const int system = 1;
    PDFFileSystem::createFileSystem(system);
    QProcessEnvironment::systemEnvironment();
    device.system(1);
}

void PDFProbeWindow::windows()
{
    MessageBoxW(nullptr, L"Paper jam", L"Scanner", MB_OK);                          // EXPECT WINDOW
    TaskDialogIndirect(&configuration, nullptr, nullptr, nullptr);                  // EXPECT WINDOW
    CreateWindowExW(0, name, name, 0, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr); // EXPECT WINDOW
    CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, &object); // EXPECT WINDOW
    auto create = &CreateWindowExW;                                                 // EXPECT WINDOW
    OleUIBusy(&busy);                                                               // EXPECT WINDOW
    QDialog dialog(this);                                                           // EXPECT WINDOW
    QProgressDialog* progress = nullptr;                                            // EXPECT WINDOW
    QWizard wizard;                                                                 // EXPECT WINDOW
    auto box = new QDialog(this);                                                   // EXPECT WINDOW
    QDialog* own = PDFAppDialogAnswer::create(this);
    own->done(QDialog::Accepted);
    connect(m_button, &QPushButton::clicked, own, &QDialog::reject);
    pdfviewer::PDFAppFileDialogs::requestSaveFile(this);
}

}   // namespace pdf
