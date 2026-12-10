# QNX header stand-ins

Minimal declarations of the QNX 8.0 APIs Tactile uses, written from the
public QNX 8.0 documentation. They let `make check-qnx` type-check the
QNX-only sources on a Linux host without the QNX SDP.

They are not the real headers and are never used to build the driver.
The real check is `make` with QNX SDP 8.0.
