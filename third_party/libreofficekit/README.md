# LibreOfficeKit headers

Copied unchanged from LibreOffice (branch libreoffice-25-8, `include/LibreOfficeKit/`),
under the Mozilla Public License 2.0 (see the header of each file).

Linux builds use the headers from the system (Arch: libreoffice-fresh-sdk, Debian/Ubuntu:
libreofficekit-dev). The Windows build has no such package, so it uses these. The API only
ever grows, so they work with LibreOffice 25.8 and newer.
