# CMakeLists.txt | Pdf4QtLibCore/CMakeLists.txt | rev 1.8.0
# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

set(_core_sources
    sources/pdfglobal.h
    sources/pdfaction.cpp
    sources/pdfaction.h
    sources/pdfalgorithmlcs.cpp
    sources/pdfalgorithmlcs.h
    sources/pdfannotation.cpp
    sources/pdfannotation.h
    sources/pdfannotationmanipulator.cpp
    sources/pdfannotationmanipulator.h
    sources/pdfannotationproperties.cpp
    sources/pdfannotationproperties.h
    sources/pdfblendfunction.cpp
    sources/pdfblendfunction.h
    sources/pdfccittfaxcodes.h
    sources/pdfccittfaxdecoder.cpp
    sources/pdfccittfaxdecoder.h
    sources/pdfccittfaxencoder.cpp
    sources/pdfccittfaxencoder.h
    sources/pdfcertificatemanager.cpp
    sources/pdfcertificatemanager.h
    sources/pdfpkcs12reader.cpp
    sources/pdfpkcs12reader.h
    sources/pdfcms.cpp
    sources/pdfcms.h
    sources/pdfdiff.cpp
    sources/pdfdiff.h
    sources/pdfdocumentbuilder.cpp
    sources/pdfdocumentbuilder.h
    sources/pdfdocumentmerger.cpp
    sources/pdfdocumentmerger.h
    sources/pdfdocumentsigner.cpp
    sources/pdfdocumentsigner.h
    sources/pdfpagegeometry.cpp
    sources/pdfpagegeometry.h
    sources/pdfdocumenttextindex.cpp
    sources/pdfdocumenttextindex.h
    sources/pdfdocumenttextflow.cpp
    sources/pdfdocumenttextflow.h
    sources/pdfdocumentwriter.cpp
    sources/pdfdocumentwriter.h
    sources/pdfdocumentsizebreakdown.cpp
    sources/pdfdocumentsizebreakdown.h
    sources/pdfdocumenttool.cpp
    sources/pdfdocumenttool.h
    sources/pdfdocumenttool_compress.cpp
    sources/pdfdocumenttool_compress.h
    sources/pdfdocumenttool_extracttext.cpp
    sources/pdfdocumenttool_extracttext.h
    sources/pdfdocumenttool_merge.cpp
    sources/pdfdocumenttool_merge.h
    sources/pdfdocumenttool_pages.cpp
    sources/pdfdocumenttool_pages.h
    sources/pdfdocumenttool_protect.cpp
    sources/pdfdocumenttool_protect.h
    sources/pdfdocumenttool_structure.cpp
    sources/pdfdocumenttool_structure.h
    sources/pdfdocumentpageoperations.cpp
    sources/pdfdocumentpageoperations.h
    sources/pdfdocumenthiddendatascan.cpp
    sources/pdfdocumenthiddendatascan.h
    sources/pdfdocumentlinkoperations.cpp
    sources/pdfdocumentlinkoperations.h
    sources/pdfdocumenttextexporter.cpp
    sources/pdfdocumenttextexporter.h
    sources/pdfoutputformatter.cpp
    sources/pdfoutputformatter.h
    sources/pdfdocumenttoolcatalog.cpp
    sources/pdfdocumenttoolcatalog.h
    sources/pdfdocumenttoolparameter.cpp
    sources/pdfdocumenttoolparameter.h
    sources/pdfdocumenttoolregistry.cpp
    sources/pdfdocumenttoolregistry.h
    sources/pdfdocumenttoolsearch.cpp
    sources/pdfdocumenttoolsearch.h
    sources/pdfdocumenttoolsuggestions.cpp
    sources/pdfdocumenttoolsuggestions.h
    # Step 3a of phase 2 (Pages): the shared part of the skeleton
    sources/pdfnewdocumentfinisher.cpp
    sources/pdfnewdocumentfinisher.h
    sources/pdfpagesizepresets.cpp
    sources/pdfpagesizepresets.h
    # Step 3a, package A (Split, Extract Pages, more files)
    sources/pdfdocumentsplitter.cpp
    sources/pdfdocumentsplitter.h
    sources/pdfdocumenttool_split.cpp
    sources/pdfdocumenttool_split.h
    sources/pdffilenametemplate.cpp
    sources/pdffilenametemplate.h
    sources/pdfoutlinebreakpoints.cpp
    sources/pdfoutlinebreakpoints.h
    sources/pdfpagerangelist.cpp
    sources/pdfpagerangelist.h
    # Step 3a, package B (Crop, Resize, Set Page Boxes)
    sources/pdfdocumenttool_geometry.cpp
    sources/pdfdocumenttool_geometry.h
    # Step 3a, package C (Insert Pages, Add Image as Page, DocMDP)
    sources/pdfdocmdppermissions.cpp
    sources/pdfdocmdppermissions.h
    sources/pdfdocumenttool_insert.cpp
    sources/pdfdocumenttool_insert.h
    # Step 3a, package D (Images to PDF, Interleave Pages, the plan of the pages)
    sources/pdfdocumentpageplan.cpp
    sources/pdfdocumentpageplan.h
    sources/pdfdocumenttool_images.cpp
    sources/pdfdocumenttool_images.h
    # Step 3b, package M1 (Manage Pages: the assembly, its file, the tool)
    sources/pdfdocumentassembly.cpp
    sources/pdfdocumentassembly.h
    sources/pdfdocumentassemblyfile.cpp
    sources/pdfdocumentassemblyfile.h
    sources/pdfdocumenttool_manage.cpp
    sources/pdfdocumenttool_manage.h
    # Step 4 of phase 2 (plan 9.1, 9.2): the list of the images (skeleton), P1 Optimize Images,
    # Grayscale, PDF to Images, Extract Images, P3 Black & White, P4 Audio Book and its audio
    sources/pdfdocumentcolorspacelist.cpp
    sources/pdfdocumentcolorspacelist.h
    sources/pdfdocumentimagelist.cpp
    sources/pdfdocumentimagelist.h
    sources/pdfdocumenttool_optimizeimages.cpp
    sources/pdfdocumenttool_optimizeimages.h
    sources/pdfdocumenttool_grayscale.cpp
    sources/pdfdocumenttool_grayscale.h
    sources/pdfdocumenttool_pdftoimages.cpp
    sources/pdfdocumenttool_pdftoimages.h
    sources/pdfdocumenttool_extractimages.cpp
    sources/pdfdocumenttool_extractimages.h
    sources/pdfdocumenttool_bitonal.cpp
    sources/pdfdocumenttool_bitonal.h
    # Step 5 of phase 2 (plan 10.1, R5-13): P1b the tools of the encryption, P1a the password strength
    sources/pdfdocumenttool_encryption.cpp
    sources/pdfdocumenttool_encryption.h
    sources/pdfpasswordstrength.cpp
    sources/pdfpasswordstrength.h
    # Step 6 of phase 2 (plan 10.1, 10.2 with R6-23): P1b the timestamp client, P2 the tools of the
    # signatures and the drawing, P3 the tool of the redaction and its check
    sources/pdftimestampclient.cpp
    sources/pdftimestampclient.h
    sources/pdfdocumenttool_signature.cpp
    sources/pdfdocumenttool_signature.h
    sources/pdfdocumenttool_signbyhand.cpp
    sources/pdfdocumenttool_signbyhand.h
    sources/pdfpagedrawing.cpp
    sources/pdfpagedrawing.h
    sources/pdfdocumenttool_redact.cpp
    sources/pdfdocumenttool_redact.h
    sources/pdfredactionverifier.cpp
    sources/pdfredactionverifier.h
    # Step 7a + 7b of phase 2 (plan 9.1, 9.2 with R7-17): the skeleton (table writer, resource walk), P1a
    # statistics and inspector, P1b report and XML, P3a ink coverage and output preview, P3b soft proof
    sources/pdfdocumenttooltablewriter.cpp
    sources/pdfdocumenttooltablewriter.h
    sources/pdfdocumenttooltablepdfwriter.cpp
    sources/pdfdocumenttooltablepdfwriter.h
    sources/pdfresourcewalk.cpp
    sources/pdfresourcewalk.h
    sources/pdfdocumenttool_statistics.cpp
    sources/pdfdocumenttool_statistics.h
    sources/pdfdocumenttool_objectinspector.cpp
    sources/pdfdocumenttool_objectinspector.h
    sources/pdfobjectinspector.cpp
    sources/pdfobjectinspector.h
    sources/pdfdocumenttool_report.cpp
    sources/pdfdocumenttool_report.h
    sources/pdfdocumentreport.cpp
    sources/pdfdocumentreport.h
    sources/pdfdocumentxmlexport.cpp
    sources/pdfdocumentxmlexport.h
    sources/pdfdocumenttool_inkcoverage.cpp
    sources/pdfdocumenttool_inkcoverage.h
    sources/pdfdocumenttool_outputpreview.cpp
    sources/pdfdocumenttool_outputpreview.h
    sources/pdfoutputpreviewanalyzer.cpp
    sources/pdfoutputpreviewanalyzer.h
    sources/pdfdocumenttool_softproof.cpp
    sources/pdfdocumenttool_softproof.h
    sources/pdfdocumenttool_compare.cpp
    sources/pdfdocumenttool_compare.h
    sources/pdfdiffreport.cpp
    sources/pdfdiffreport.h
    sources/pdfdocumenttool_measure.cpp
    sources/pdfdocumenttool_measure.h
    sources/pdfmeasurewriter.cpp
    sources/pdfmeasurewriter.h
    sources/pdfexecutionpolicy.cpp
    sources/pdfexecutionpolicy.h
    sources/pdfthreadannotations.cpp
    sources/pdfthreadannotations.h
    sources/pdffile.cpp
    sources/pdffile.h
    sources/pdfform.cpp
    sources/pdfform.h
    sources/pdfformfieldformat.cpp
    sources/pdfformfieldformat.h
    sources/pdfjavascriptscanner.cpp
    sources/pdfjavascriptscanner.h
    sources/pdfjbig2decoder.cpp
    sources/pdfjbig2decoder.h
    sources/pdfjbig2encoder.cpp
    sources/pdfjbig2encoder.h
    sources/pdfjsonhelper.cpp
    sources/pdfjsonhelper.h
    sources/pdfmeasure.cpp
    sources/pdfmeasure.h
    sources/pdfmultimedia.cpp
    sources/pdfmultimedia.h
    sources/pdfobject.cpp
    sources/pdfobject.h
    sources/pdfobjectutils.cpp
    sources/pdfobjectutils.h
    sources/pdfoptimizer.cpp
    sources/pdfoptimizer.h
    sources/pdfoptionalcontent.cpp
    sources/pdfoptionalcontent.h
    sources/pdfoutline.cpp
    sources/pdfoutline.h
    sources/pdfpagetransition.cpp
    sources/pdfpagetransition.h
    sources/pdfpainterutils.cpp
    sources/pdfpainterutils.h
    sources/pdfpathboolean.cpp
    sources/pdfpathboolean.h
    sources/pdfparser.cpp
    sources/pdfparser.h
    sources/pdfdocument.cpp
    sources/pdfdocument.h
    sources/pdfdocumentreader.cpp
    sources/pdfdocumentreader.h
    sources/pdfpattern.cpp
    sources/pdfpattern.h
    sources/pdfprogress.cpp
    sources/pdfprogress.h
    sources/pdfredact.cpp
    sources/pdfredact.h
    sources/pdfsecurityhandler.cpp
    sources/pdfsecurityhandler.h
    sources/pdfsignaturehandler.cpp
    sources/pdfsignaturehandler.h
    sources/pdfsnapper.cpp
    sources/pdfsnapper.h
    sources/pdfstructuretree.cpp
    sources/pdfstructuretree.h
    sources/pdftextlayout.cpp
    sources/pdftextlayout.h
    sources/pdftransparencyrenderer.cpp
    sources/pdftransparencyrenderer.h
    sources/pdfutils.cpp
    sources/pdfutils.h
    sources/pdfxfaengine.cpp
    sources/pdfxfaengine.h
    sources/pdfxreftable.cpp
    sources/pdfxreftable.h
    sources/pdfvisitor.cpp
    sources/pdfvisitor.h
    sources/pdfencoding.cpp
    sources/pdfencoding.h
    sources/pdfcatalog.cpp
    sources/pdfcatalog.h
    sources/pdfpage.cpp
    sources/pdfpage.h
    sources/pdfstreamfilters.cpp
    sources/pdfstreamfilters.h
    sources/pdfcolorspaces.cpp
    sources/pdfcolorspaces.h
    sources/pdfrenderer.cpp
    sources/pdfrenderer.h
    sources/pdfpagecontentprocessor.cpp
    sources/pdfpagecontentprocessor.h
    sources/pdfpainter.cpp
    sources/pdfpainter.h
    sources/pdffunction.cpp
    sources/pdffunction.h
    sources/pdfnametounicode.cpp
    sources/pdfnametounicode.h
    sources/pdffont.cpp
    sources/pdffont.h
    sources/pdfimagecompressor.cpp
    sources/pdfimagecompressor.h
    sources/pdfimageoptimizer.cpp
    sources/pdfimageoptimizer.h
    sources/pdfimagepagefactory.cpp
    sources/pdfimagepagefactory.h
    sources/pdfimage.cpp
    sources/pdfimage.h
    sources/pdfdocumentsanitizer.h
    sources/pdfdocumentsanitizer.cpp
    sources/pdfimageconversion.h
    sources/pdfimageconversion.cpp
    sources/pdfimagescaling.h
    sources/pdfimagescaling.cpp
    sources/pdfbitonaldocumentcreator.h
    sources/pdfbitonaldocumentcreator.cpp
    sources/pdfcolorconvertor.h
    sources/pdfcolorconvertor.cpp
    sources/pdfcontentstreamtext.h
    sources/pdfcontentstreamtext.cpp
    sources/pdfcontentoperation.h
    sources/pdfcontentoperation.cpp
    sources/pdfcontentresources.h
    sources/pdfcontentresources.cpp
    sources/pdfcontentstreamwriter.h
    sources/pdfcontentstreamwriter.cpp
    sources/pdfcontentextgstate.h
    sources/pdfcontentextgstate.cpp
    sources/pdfcontentnode.h
    sources/pdfcontentnode.cpp
    sources/pdfcontentstate.h
    sources/pdfcontentstate.cpp
    sources/pdfcontenttreebuilder.h
    sources/pdfcontenttreebuilder.cpp
    sources/pdfcontenttextlayout.h
    sources/pdfcontenttextlayout.cpp
    sources/pdfcontentstructure.h
    sources/pdfcontentstructure.cpp
    sources/pdfnumbertreewriter.h
    sources/pdfnumbertreewriter.cpp
    sources/pdfstructuretreewriter.h
    sources/pdfstructuretreewriter.cpp
    sources/pdfcontenteditsession.h
    sources/pdfcontenteditsession.cpp
    sources/pdfcontentundostack.h
    sources/pdfcontentundostack.cpp
    sources/pdfcontentcommands.h
    sources/pdfcontentcommands.cpp
    sources/pdfcontentcommandengine.h
    sources/pdfcontentarrange.h
    sources/pdfcontentarrange.cpp
    sources/pdfcontentdocumentwriter.h
    sources/pdfcontentdocumentwriter.cpp
    sources/pdfcontentjson.h
    sources/pdfcontentjson.cpp
    sources/pdfcontentdisplay.h
    sources/pdfcontentdisplay.cpp
    sources/pdfcontenttype3outline.h
    sources/pdfcontenttype3outline.cpp
    # Edit Content, stage E2: P21 the text (model, rewriting, fallback fonts, commands, widths of the 14
    # standard fonts from afm.qrc), P23 the search
    sources/pdfcontenttext.h
    sources/pdfcontenttext.cpp
    sources/pdfcontenttextwriter.h
    sources/pdfcontenttextwriter.cpp
    sources/pdfcontentfonts.h
    sources/pdfcontentfonts.cpp
    sources/pdfcontentcommands_text.h
    sources/pdfcontentcommands_text.cpp
    sources/pdfstandardfontmetrics.h
    sources/pdfstandardfontmetrics.cpp
    sources/pdfcontentsearch.h
    sources/pdfcontentsearch.cpp
    # Edit Content, stage E3: P31 the shapes and their commands (AddPath, EditPath, MakeClippingGroup,
    # ReleaseClipping; the resize of a path), P32 the snap engine, P33 the
    # images, the SVG import and their commands, P34 the path operations and their command
    sources/pdfcontentshapes.h
    sources/pdfcontentshapes.cpp
    sources/pdfcontentcommands_shapes.h
    sources/pdfcontentcommands_shapes.cpp
    sources/pdfcontentsnap.h
    sources/pdfcontentsnap.cpp
    sources/pdfcontentimages.h
    sources/pdfcontentimages.cpp
    sources/pdfcontentpaintdevice.h
    sources/pdfcontentpaintdevice.cpp
    sources/pdfcontentcommands_images.h
    sources/pdfcontentcommands_images.cpp
    sources/pdfcontentpathoperations.h
    sources/pdfcontentpathoperations.cpp
    sources/pdfcontentcommands_paths.h
    sources/pdfcontentcommands_paths.cpp
    sources/pdfcontentcolor.h
    sources/pdfcontentcolor.cpp
    sources/pdfcontentcommands_color.h
    sources/pdfcontentcommands_color.cpp
    sources/pdfcontentlayers.h
    sources/pdfcontentlayers.cpp
    sources/pdfoptionalcontentwriter.h
    sources/pdfoptionalcontentwriter.cpp
    sources/pdfcontentcommands_layers.h
    sources/pdfcontentcommands_layers.cpp
    sources/pdfcontentgroups.h
    sources/pdfcontentgroups.cpp
    sources/pdfshadingwriter.h
    sources/pdfshadingwriter.cpp
    sources/pdfcontentcommands_groups.h
    sources/pdfcontentcommands_groups.cpp
    sources/pdfcontentstructuretypes.h
    sources/pdfcontentstructuretypes.cpp
    sources/pdfcontenttagging.h
    sources/pdfcontenttagging.cpp
    sources/pdfnametreewriter.h
    sources/pdfnametreewriter.cpp
    sources/pdfcontentcommands_structure.h
    sources/pdfcontentcommands_structure.cpp
    sources/pdfcontentmcp.h
    sources/pdfcontentmcp.cpp
    sources/pdfcontentappender.h
    sources/pdfcontentappender.cpp
    sources/pdftruetypesubsetter.h
    sources/pdftruetypesubsetter.cpp
    sources/pdfcontentfontembedding.h
    sources/pdfcontentfontembedding.cpp
    sources/pdfcontentbinary.h
    sources/pdfcontenthash.h
    sources/pdfcontentfragment.h
    sources/pdfcontentfragment.cpp
    sources/pdfcontentfragmenttranslator.h
    sources/pdfdocumenttool_content.h
    sources/pdfdocumenttool_content.cpp
    sources/pdfdocumenttool_pagenumbers.h
    sources/pdfdocumenttool_pagenumbers.cpp
    sources/pdftextlayoutgenerator.h
    sources/pdftextlayoutgenerator.cpp
    sources/pdfwidgetsnapshot.cpp
    sources/pdfwidgetsnapshot.h
    cmaps.qrc
    aatl.qrc
    # The Adobe Core 14 AFM font metrics with their license file MustRead.html (afm/README.txt): the two
    # are never separated, the license forbids the distribution of the data without it
    afm.qrc
    sources/pdfcertificatestore.h
    sources/pdfcertificatestore.cpp
    sources/pdfblpainter.h
    sources/pdfblpainter.cpp
    sources/pdfocrmodel.h
    sources/pdfocrmodel.cpp
    sources/pdfocrconfiguration.h
    sources/pdfocrconfiguration.cpp
    sources/pdfocrengine.h
    sources/pdfocrengine.cpp
    sources/pdfocrpagepreparer.h
    sources/pdfocrpagepreparer.cpp
    sources/pdfocrproject.h
    sources/pdfocrproject.cpp
    sources/pdfocrexport.h
    sources/pdfocrexport.cpp
    sources/pdfocrcompression.h
    sources/pdfocrcompression.cpp
    sources/pdfocrapplyprocessor.h
    sources/pdfocrapplyprocessor.cpp
    sources/pdfocrdocumentrunner.h
    sources/pdfocrdocumentrunner.cpp
    sources/pdfscanpreparation.h
    sources/pdfscanpreparation.cpp
    # Scan to PDF: the pages of a scanner, their coding, the tool (Pdf4QtScanner talks to the scanner)
    sources/pdfscannedpage.h
    sources/pdfscannedpage.cpp
    sources/pdfscannedpagecodec.h
    sources/pdfscannedpagecodec.cpp
    sources/pdfdocumenttool_scan.h
    sources/pdfdocumenttool_scan.cpp
    sources/pdfocrtextlayerwriter.h
    sources/pdfocrtextlayerwriter.cpp
    sources/pdfocrmodelmanager.h
    sources/pdfocrmodelmanager.cpp
    sources/pdfocrjobcontroller.h
    sources/pdfocrjobcontroller.cpp
    sources/pdfocrsession.h
    sources/pdfocrsession.cpp
    sources/pdfocrparts.h
    sources/pdfocrparts.cpp
    sources/pdfocrtask.h
    sources/pdfocrtask.cpp
    sources/pdfocrenvironment.h
    sources/pdfocrenvironment.cpp
    sources/pdfocrruntime.h
    sources/pdfocrruntime.cpp
    sources/pdfocrdocumentstate.h
    sources/pdfocrdocumentstate.cpp
    sources/pdfocrsettings.h
    sources/pdfocrsettings.cpp
    sources/pdfocrsettingsstorage.h
    sources/pdfdocumenttool_ocr.h
    sources/pdfdocumenttool_ocr.cpp
    sources/pdfocrpagepass.h
    sources/pdfocrpagepass.cpp
    sources/pdfocrlanguages.h
    sources/pdfocrlanguages.cpp
    sources/pdfocrrunplanner.h
    sources/pdfocrrunplanner.cpp
    sources/pdfocrrun.h
    sources/pdfocrrun.cpp
    sources/pdfocrapplyplan.h
    sources/pdfocrapplyplan.cpp
    sources/pdfocrcanvasimages.h
    sources/pdfocrcanvasimages.cpp
    sources/pdfocrrerun.h
    sources/pdfocrrerun.cpp
    sources/pdfocrreviewedits.h
    sources/pdfocrreviewedits.cpp
    sources/pdfocrreviewcursor.h
    sources/pdfocrreviewcursor.cpp
    sources/pdfocrregionedits.h
    sources/pdfocrregionedits.cpp
    sources/pdfocrexportjob.h
    sources/pdfocrexportjob.cpp
    sources/pdfocrprojectjob.h
    sources/pdfocrprojectjob.cpp
    sources/pdfocrprojectrules.h
    sources/pdfocrprojectrules.cpp
    sources/pdfocrcompressionpreview.h
    sources/pdfocrcompressionpreview.cpp
    sources/pdfocrheadlessrun.h
    sources/pdfocrheadlessrun.cpp
    sources/pdfscanpreparationsession.h
    sources/pdfscanpreparationsession.cpp
    # Joint stage O5 + O6 + O8: one marked place per package, a package adds its files after its own line
    # ---- K12 (skeletons)
    sources/pdfocrbatchjob.h
    sources/pdfocrbatchjob.cpp
    sources/pdfocrmodelview.h
    sources/pdfocrmodelview.cpp
    sources/pdfdocumenttool_ocrbatch.h
    sources/pdfdocumenttool_ocrbatch.cpp
    sources/pdfdocumenttool_preparescans.h
    sources/pdfdocumenttool_preparescans.cpp
    # ---- LANG
    # ---- BATCHCORE
    sources/pdfocrbatchcommit.h
    sources/pdfocrbatchcommit.cpp
    sources/pdfocrbatchplanner.h
    sources/pdfocrbatchplanner.cpp
    # ---- PREPCORE
    sources/pdfscanprepworks.h
    sources/pdfscanprepworks.cpp
    # ---- WIRE
    # ---- FX13a
    sources/pdffilerename.h
    sources/pdffilerename.cpp
    # Stage O7: one marked place per package
    # ---- PERF (skeleton of K13)
    sources/pdfocrreplacejob.h
    sources/pdfocrreplacejob.cpp
    fonts.qrc
    ocr.qrc
)

if(PDF4QT_READER_ONLY)
    # Keep the parser, rendering, text search, annotations and forms together.
    # The annotation and form managers also reference the document builder and writer.
    set(_reader_modules
        action annotation annotationmanipulator annotationproperties blendfunction blpainter catalog
        ccittfaxdecoder ccittfaxencoder certificatemanager certificatestore cms colorconvertor
        colorspaces document documentbuilder documentreader documenttextindex documentwriter encoding
        executionpolicy file font form formfieldformat function image imageconversion imagescaling
        jbig2decoder jbig2encoder measure multimedia nametounicode object objectutils optionalcontent
        outline page pagecontentprocessor pagetransition painter painterutils parser pathboolean pattern
        pkcs12reader progress renderer resourcewalk securityhandler signaturehandler snapper streamfilters
        textlayout textlayoutgenerator threadannotations timestampclient utils visitor widgetsnapshot
        xfaengine xreftable
    )
    set(_core_sources sources/pdfglobal.h cmaps.qrc aatl.qrc fonts.qrc)
    foreach(_module IN LISTS _reader_modules)
        list(APPEND _core_sources sources/pdf${_module}.cpp sources/pdf${_module}.h)
    endforeach()
endif()
add_library(Pdf4QtLibCore SHARED ${_core_sources})

# The engine-independent audio types are also exercised by the core tests.
if(NOT PDF4QT_READER_ONLY AND (PDF4QT_ENABLE_SPEECH OR PDF4QT_BUILD_TESTS))
    target_sources(Pdf4QtLibCore PRIVATE
        sources/pdfdocumenttool_audiobook.cpp
        sources/pdfdocumenttool_audiobook.h
        sources/pdfspeechsynthesizer.cpp
        sources/pdfspeechsynthesizer.h
        sources/pdfaudiofilewriter.cpp
        sources/pdfaudiofilewriter.h
    )
endif()
if(NOT PDF4QT_ENABLE_SPEECH)
    target_compile_definitions(Pdf4QtLibCore PUBLIC PDF4QT_NO_SPEECH=1)
endif()
if(NOT PDF4QT_ENABLE_MCP)
    target_compile_definitions(Pdf4QtLibCore PUBLIC PDF4QT_NO_MCP=1)
endif()

include(GenerateExportHeader)

GENERATE_EXPORT_HEADER(Pdf4QtLibCore
                       EXPORT_MACRO_NAME
                       PDF4QTLIBCORESHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtlibcore_export.h")

# Search the selected Blend2D headers before common dependency prefixes,
# which may also contain a different version of Blend2D.
target_link_libraries(Pdf4QtLibCore PRIVATE blend2d::blend2d Pdf4QtImageProcessing)

if(PDF4QT_READER_ONLY)
    target_compile_definitions(Pdf4QtLibCore PRIVATE PDF4QT_READER_ONLY=1)
    target_link_libraries(Pdf4QtLibCore PRIVATE Qt6::Core Qt6::Gui Qt6::Xml ${LCMS2_LIBRARIES} OpenSSL::Crypto)
else()
    target_link_libraries(Pdf4QtLibCore PRIVATE Qt6::Core Qt6::Gui Qt6::Xml Qt6::Svg Qt6::Network)
    target_link_libraries(Pdf4QtLibCore PRIVATE ${LCMS2_LIBRARIES})
    target_link_libraries(Pdf4QtLibCore PRIVATE OpenSSL::SSL OpenSSL::Crypto)
endif()
target_link_libraries(Pdf4QtLibCore PRIVATE ZLIB::ZLIB)
target_link_libraries(Pdf4QtLibCore PRIVATE Freetype::Freetype)
if(UNIX)
    find_package(Fontconfig REQUIRED)
    target_link_libraries(Pdf4QtLibCore PRIVATE Fontconfig::Fontconfig)
endif()
target_link_libraries(Pdf4QtLibCore PRIVATE openjp2)
target_link_libraries(Pdf4QtLibCore PRIVATE JPEG::JPEG)

if(LINUX_GCC)
    target_link_libraries(Pdf4QtLibCore PUBLIC TBB::tbb)
endif()

if(MINGW)
    target_link_libraries(Pdf4QtLibCore PRIVATE secur32 mscms gdi32 user32 crypt32 ncrypt)
endif()

target_include_directories(Pdf4QtLibCore INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/sources)
target_include_directories(Pdf4QtLibCore PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})

target_link_libraries(Pdf4QtLibCore PRIVATE Clipper2::Clipper2)

pdf4qt_target_precompile_headers(Pdf4QtLibCore MODULES CORE GUI)

set_target_properties(Pdf4QtLibCore PROPERTIES
                      VERSION ${PDF4QT_VERSION}
                      SOVERSION ${PDF4QT_VERSION}
                      LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
                      RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

# The provider of the old algorithms of OpenSSL (PDFPkcs12Reader) is loaded only from the folder of the program; no
# import table names it, so nothing else copies it there. An OpenSSL linked statically has it in itself.
if(WIN32 AND EXISTS "${OPENSSL_INCLUDE_DIR}/../bin/legacy.dll")
    add_custom_command(TARGET Pdf4QtLibCore POST_BUILD
                       COMMAND ${CMAKE_COMMAND} -E copy_if_different
                               "${OPENSSL_INCLUDE_DIR}/../$<$<CONFIG:Debug>:debug/>bin/legacy.dll"
                               "$<TARGET_FILE_DIR:Pdf4QtLibCore>"
                       VERBATIM)
endif()

install(TARGETS Pdf4QtLibCore RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
