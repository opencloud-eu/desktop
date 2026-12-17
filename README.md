[![OpenCloud Desktop CI](https://github.com/opencloud-eu/desktop/actions/workflows/main.yml/badge.svg)](https://github.com/opencloud-eu/desktop/actions/workflows/main.yml)
# `OpenCloud Desktop`

## Introduction

`OpenCloud Desktop` is a tool to synchronize files from `OpenCloud`
with your computer.

## Download

### Binary packages

- Please have a look at our releases https://github.com/opencloud-eu/desktop/releases

#### Windows

The recommended way to install `OpenCloud Desktop` on Windows is the
[Microsoft Store](https://apps.microsoft.com/detail/9pbx43hcmldq?mode=direct).
Packages from the Store are signed by Microsoft and are updated automatically.

The releases also provide `.msix` packages (`x86_64` and `arm64`). They are
signed with a test certificate that Windows does not trust by default, so
the certificate has to be trusted once on each computer before the package
can be installed.

Using the graphical interface:

1. Right-click the `.msix` file, open **Properties** and the **Digital Signatures** tab.
2. Select the signature, then click **Details**, **View Certificate** and **Install Certificate...**
3. Choose **Local Machine** (administrator rights are required).
4. Choose **Place all certificates in the following store**, click **Browse...** and select **Trusted People**.
5. Double-click the `.msix` file to install it.

Using PowerShell, run as administrator in the folder of the downloaded package
(replace the file name with the one you downloaded):

```powershell
$cert = (Get-AuthenticodeSignature .\OpenCloud_Desktop-vX.Y.Z-x86_64.msix).SignerCertificate
$store = New-Object System.Security.Cryptography.X509Certificates.X509Store("TrustedPeople", "LocalMachine")
$store.Open("ReadWrite"); $store.Add($cert); $store.Close()
Add-AppxPackage .\OpenCloud_Desktop-vX.Y.Z-x86_64.msix
```

If the installation still fails with a certificate trust error (`0x800B0109`),
the test certificate was issued by a test root certificate authority, which
then also has to be added to **Trusted Root Certification Authorities**.

### Source code

The `OpenCloud Desktop` is developed in Git. Since Git makes it easy to
fork and improve the source code and to adapt it to your need, many copies
can be found on the Internet, in particular on GitHub. However, the
authoritative repository maintained by the developers is located at
https://github.com/opencloud-eu/desktop/.

## Reporting issues and contributing

If you find any bugs or have any suggestion for improvement, please
file an issue at https://github.com/opencloud-eu/desktop/issues. Do not
contact the authors directly by mail, as this increases the chance
of your report being lost.

If you created a patch, please submit a [Pull
Request](https://github.com/opencloud-eu/desktop/pulls).

## Maintainers and Contributors

`OpenCloud Desktop` is developed by the `OpenCloud` community and [receives
patches from a variety of authors](https://github.com/opencloud-eu/desktop/graphs/contributors).


## License

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    for more details.
