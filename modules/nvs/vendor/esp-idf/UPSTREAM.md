# Espressif NVS

Source: Espressif ESP-IDF v5.5.6, `components/nvs_flash`. This directory
contains its storage, page, namespace and blob implementation and the
headers it uses. Files were copied from the installed v5.5.6 ESP-IDF
package. The Apache-2.0 license and original file notices are retained.

`nvs_page.cpp` carries the recovery and allocation changes described in the module
README. Names and licensing in the remaining upstream files are intact.
The small platform headers and backend in the surrounding module are
maintained here.
