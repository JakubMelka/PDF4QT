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

# Test of the commands 'PdfTool encrypt' and 'PdfTool decrypt' (issue #443). The document has
# an identifier (/ID), from which the encryption key is derived (except AES-256). The encrypted
# document must be opened by both passwords, the decrypted one without any password.
#
#   cmake -DPDFTOOL=<PdfTool executable> -DWORK_DIR=<directory> -P pdftoolencrypt.cmake

if(NOT PDFTOOL OR NOT WORK_DIR)
    message(FATAL_ERROR "PDFTOOL and WORK_DIR must be set.")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(objects
    "<< /Type /Catalog /Pages 2 0 R >>"
    "<< /Type /Pages /Kids [3 0 R] /Count 1 >>"
    "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] >>"
    "<< /Title (Document title) >>"
)

set(pdf "%PDF-1.7\n")
set(table "0000000000 65535 f \n")
set(number 0)
foreach(object IN LISTS objects)
    math(EXPR number "${number} + 1")
    string(LENGTH "${pdf}" offset)
    string(LENGTH "${offset}" digits)
    math(EXPR padding "10 - ${digits}")
    string(REPEAT "0" ${padding} zeros)
    string(APPEND table "${zeros}${offset} 00000 n \n")
    string(APPEND pdf "${number} 0 obj\n${object}\nendobj\n")
endforeach()
string(LENGTH "${pdf}" xrefOffset)
math(EXPR size "${number} + 1")
string(APPEND pdf "xref\n0 ${size}\n${table}")
string(APPEND pdf "trailer\n<< /Size ${size} /Root 1 0 R /Info 4 0 R")
string(APPEND pdf " /ID [<00112233445566778899AABBCCDDEEFF> <00112233445566778899AABBCCDDEEFF>] >>\n")
string(APPEND pdf "startxref\n${xrefOffset}\n%%EOF\n")

# Runs PdfTool, the output must match (or must not match) the regular expression
function(run_tool expectedMatch pattern)
    execute_process(COMMAND "${PDFTOOL}" ${ARGN}
                    WORKING_DIRECTORY "${WORK_DIR}"
                    RESULT_VARIABLE result
                    OUTPUT_VARIABLE output
                    ERROR_VARIABLE output)
    string(REPLACE ";" " " command "${ARGN}")
    if(expectedMatch AND (NOT result EQUAL 0 OR NOT output MATCHES "${pattern}"))
        message(FATAL_ERROR "PdfTool ${command}: '${pattern}' not found, exit code ${result}\n${output}")
    elseif(NOT expectedMatch AND output MATCHES "${pattern}")
        message(FATAL_ERROR "PdfTool ${command}: unexpected '${pattern}'\n${output}")
    endif()
endfunction()

foreach(algorithm rc4 aes-128 aes-256)
    set(file "${WORK_DIR}/${algorithm}.pdf")
    file(WRITE "${file}" "${pdf}")

    run_tool(TRUE "" encrypt --enc-algorithm ${algorithm} --enc-user-password user --enc-owner-password owner "${file}")
    run_tool(TRUE "Document title" info --pswd user "${file}")
    run_tool(TRUE "Document title" info --pswd owner "${file}")
    run_tool(FALSE "Document title" info --pswd wrong "${file}")

    run_tool(TRUE "" decrypt --pswd owner "${file}")
    run_tool(TRUE "Document title" info "${file}")
endforeach()
