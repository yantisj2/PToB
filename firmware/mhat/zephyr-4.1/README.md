# M-HAT Zephyr 4.1 controller integration

The M-HAT leaf uses the Zephyr 4.1 and nrfx 3 dependency closure through its
own dependency lock. These selected controller generators came from the
public firmware/t096 tree at commit b90613166c068551f58f0e2a78b990061eb414a1. The
CMake include paths point at the shared application headers. The existing
public Zephyr and ZMK patch provenance remains in the manifests.

M-HAT continues to build the shared RC application and protocol sources.
Update its controller closure and dependency lock together when upgrading
its SDK. T096 and HT1 have a separate controller integration.
