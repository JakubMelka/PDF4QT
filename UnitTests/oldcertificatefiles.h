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

#ifndef OLDCERTIFICATEFILES_H
#define OLDCERTIFICATEFILES_H

#include <QByteArray>
#include <QString>

namespace pdftest
{

/// Certificate files (.pfx) of old encryptions with an invented certificate (CN=Old Certificate, valid until 2126;
/// digitalSignature, keyEncipherment), made by the program openssl ("pkcs12 -export -legacy"). OpenSSL 3 of the
/// tested library cannot write them without its old algorithms.
class OldCertificateFiles
{
public:
    OldCertificateFiles() = delete;

    static QString getPassword() { return QStringLiteral("old-password"); }

    /// The certificate by RC2 with a key of 40 bits, the key by 3DES, the MAC by SHA-1: the default of Windows and
    /// of OpenSSL 1
    static QByteArray getRc2()
    {
        return QByteArray::fromBase64(
            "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"
            "G1w+jBhQVLcECJNwxygHZVe/AgIIAA==");
    }

    /// Also the key by RC2 with a key of 40 bits
    static QByteArray getRc2Key()
    {
        return QByteArray::fromBase64(
            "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"
            "u8dbJCOJrIkECF8OUAXK8KcQAgIIAA==");
    }

    /// Both by 3DES, the MAC by SHA-1: readable without the old algorithms of OpenSSL
    static QByteArray getTripleDes()
    {
        return QByteArray::fromBase64(
            "MIIJgQIBAzCCCUcGCSqGSIb3DQEHAaCCCTgEggk0MIIJMDCCA+8GCSqGSIb3DQEHBqCCA+AwggPcAgEAMIID1QYJKoZIhvcNAQcBMBwGCiqGSIb3DQEMAQMwDgQIJyvZej+OKmwCAggA"
            "gIIDqPKEzFNJW2CL2gip2mJeGAItpQyPqAqhHeUW8jKHcp/7t1ClQe5eVCxuXabmEPkYkzfueFk4R9q1IjAhPvFY1z50G46qwUI/cAU3iF2zYg4oDwTGqFLRoIOzueGG206hU2T0LJde"
            "+uC3lzYIeQCu8DI8JUIHtd7CABfZmiMFt333tUWX+zBCJ/ZFGJbmwlkIhFRhSom3bo8EgPItxngbTXqngFn++tCi2hRv/z13Piz1crcwF14WNHbcPgKVlK3dzFi62OYgGTvQsDeTS3xP"
            "HueXDg6WvNCRW7JA2gLUoUro4RL5PXNmXnNHKLZu/g4swaoXSudw/6JlUKjZ4FcbUbh5MgUXvSFVeROrXhQ1wYGFQU5veOKvT27xnNuPOSPWhVd3s69k7/Dx62pzh/XxvN2nxj+qu/9F"
            "6zCV7BpETXMqqikkqXsJPMgdwdqF/QrGwhMjfU0DsPsfsU5xXXOXr7fGLOwP0/2Uvj3DTJLs7K5iUfOyKjsQVWUSMU4hqmdmTGFfxiRTquSNVQq7NLL/Yz7lpullk37VsdImn4ggtk3H"
            "ydQyIToO1Qzh1S9wyKu/FHwgw/1Xh7nD+8S3tPaWiQJTlXJNPlTTPIMJHtsXIxoWl4zwVBuNHTmf1czAq42mh74QY60yDsVucTo155czfE/MLA80iy+3lw7sRgLJ7vQ/1z9MbyATiJuK"
            "S2uolPZhfLCoG2FAgFJ3ueVBgoGToE7gPHqkD/BZJmE6ayzW3UxlPdxPEYSHIkSRi1kj9RACs6ojniJyV47EiZl1xHYB1EVs0c3zMRKUswhvq6UQUZYSDEB4fYgTFoWQXE9d82w3QElS"
            "VJ/jS9CI2wU3vFfIYMtBVhNCsyg9PdPQ8Gds3J6IvrepEFI6jrWrU7p4AU/9lrvWJBPxXNa3N9yIc2ha6bwqD+qlQxsfVTJNLW7aZcNDd+7qaPyuCCIsd4XXnJbZKE+ajzkSeszqH3tw"
            "p7tZIY4MhOuXzF7nbo/iCcd0ZaTsqu8GD3CrPkGHR0lZEMjW78oDskpyRXhLRZMKIqV1t696IyhLBKv2afq4AYCWZLxyJdrtyJCycNHtFE8yXmuJHgfB4JHIzWYAU/aO8Y2iP75Icdm5"
            "UuR0DMn5wyxekrvUAxMA0vRWWyjXd8e9prDgXrHkw+XVNx/CotfqiRovqaTGurmyc7LFKAuOcjrDyEu3+XVFraF2iZraL1D50ved1rkyZQvd84kWTkOxzPTbNyeozegb8fRFejCCBTkG"
            "CSqGSIb3DQEHAaCCBSoEggUmMIIFIjCCBR4GCyqGSIb3DQEMCgECoIIE5jCCBOIwHAYKKoZIhvcNAQwBAzAOBAhU76wQ8MoB3QICCAAEggTASNH76xTHgHYa5rGNK4KrFRcK6WE4qZHO"
            "ByLbLvldkaPCsobEJkgmTOgfO2FuiaPXRberZFnW/c62vjtAi2uwEnaKx/NHxYkfgKulUKRNSqJNAkHDEcpM5qwzI91pV5gZO4iFZbGFj4jiqGdDkelb4mk0qqiW2Aykl1Sytxx0aD8q"
            "2p/sCPGK1mjhm6WNRYwj2MbyCgIYAQi/+oluwwM0uFYI+mmQEk3n0TWOp6ZhEffu1VR3T855jY39QIMIPLNOjh92hCim3Kw7+DK+DE7isahXqy0Bst3xW4UT+/Rk8KLgBKW1dXujwtR6"
            "Ygp/KNQYN9zjgwnQTlllCHDz2It0nZb5uBg8SxPKiu6vGspuhw8NHM3j6k/g+rxGShh4S5pEKHEwN8LLRkozaqlP5hq0e8XSAjZf0H+ATsFaddKpY0VSENJuHON4JE3HWMbyJ/uorSi/"
            "1u6FGtu8TfWca4AvbS+fchlVdGY/fwY9K3WC/tLTJc236XThHFveR4yuzvRcqTq2WHVdRNxjHo+p7qP3cUUOF55cGAoNetHNmWLidg82/AUPFiSF4QB2iUQvT1l37Hcu5iyBAvrJuoDp"
            "tJ4QZOGtbrDRubhNSxgVU6oimNqZKg/id3d6674GvvNU1PLbTkoJ9eHsJUeBxTwexG/zSnXN9JpKeUvQGDVo7MkH9T4PBMdeVDEVhpfmMOkCLD10l50KOu8HNAOlaoe77N9cfWPGWAHm"
            "mqN16TdJIaPNHq3JcRsTIWvynp+NYDAuCbr0Ij40rXzxFBd3nTVZEGXVUTI2JI4IVuRthCEfE/PB9zsli7zmRypWRL9HpXo1vPLvSSgk0tTxAYm3x9bGw2ZsWYaylIQ++hG98VtUemxJ"
            "4qSqI566bpMaQClZg6/pAjAR+1FI7L5+Tqra2QB6FV3kzYqj/UDU5su7AfHfku2AAlPqqQx+1hlPrl3FjU5d+o15CT2++WC6vashMb1+c65EjZz8QnWVfiTNQg+Qfb3kyolP0FsoDDKZ"
            "6c3LTxhMqEHOaIpbjHYDT//FyWSG0m1blSoxGRsSBfznghxborUI3wlujTV4VMOwVjBtY1YjSRU0P3divHD/JRl4jmYHgJcqKK2uC8s8K0O+viFjJP+G9/6z+g56iHCfmeJOIVoFUiDu"
            "P+aZKOZhKY6UgU8pPmn22uJyAzXXtyVmLG8OOpSzihT+PFD8xyuD4ZRk8J5tqA6ge2oD1yUiS475sQkg1N89oTDGSm3nJBPTIsHwzO9OTwhDvNpVv9o9GpGeW2voTeu7W0+3/lCExv9O"
            "Q0n7Qmhk7oczqBo1iJyyc+oVRg8Ton7hpnrmHQgr+Tz9GT2iFF+GEnHyy+Hv2BoMwqJbfVf+qej9DEkbTUa9BSgxbyZvymIZufkyKwlo+PylQjETkE8Tpw5AEFGgqBwPjiOQDksaLsL4"
            "oHDh8v74SCaFIh4vAKHi+t01X9MySbMrizcUg+LEDqBV3AFB55Z4IamWxW4Ej7jKRLrQ0Xn378uvvWTzxEdPF5olN3zf9WxrQv5crSjDepSXeu+OuEyOvUdfhCjddQDABn3GO6ZqF+aa"
            "JcQ2U7/Xjpps+Bc8YzW15VNYNKxhmauoNCEhFqCpZl9yHSocWDElMCMGCSqGSIb3DQEJFTEWBBTgFbfm0eNumf4eG6wNQmC0jNHqGjAxMCEwCQYFKw4DAhoFAAQUQE7bPM7DZo1kWdkI"
            "uYLh0MWJCPsECDEOgiy1XN/iAgIIAA==");
    }
};

}   // namespace pdftest

#endif // OLDCERTIFICATEFILES_H
