# ESP-IDF NVS adapter

[Русский](README.ru.md)

This optional CMake target, `nabootloader_nvs`, uses the namespace, blob
and page engines from Espressif NVS. Enable it with `-DNABOOTLOADER_NVS=ON`.
The public header is `nabootloader/nvs.h`. The port accepts a serialized
`nb_flash` device and a reserved partition. The API reads, writes and
erases binary values by namespace and key. Writes are synchronous.

The data partition carries the ESP-IDF NVS v2 image. Reserve at least
three data sectors and one separate 4 KiB sector for the adapter's erase intent.
An erase intent records which data sector to erase after live entries have
been copied. On mount, the adapter completes any pending erase before NVS
looks at the data pages. This covers interrupted sector erases that might
otherwise leave a valid page header in front of damaged data. Erasing a
data sector adds one erase of the intent sector. Physical wear and erase
latency should be measured for workloads with frequent writes.

The adapter translates short NOR writes to aligned page programs and masks
out unchanged bits. The licensed upstream sources are under
`vendor/esp-idf`. Two changes in `nvs_page.cpp` cover a partially written
entry and recovery of the previous version of a blob when the new blob
index has yet to be published. The vendor notices mark the edited file.

This first port exposes a blob service over unencrypted NVS. The host test
imports a fixture produced by the official ESP-IDF generator and checks
namespace isolation, replacement, deletion and remounting. It interrupts
ordinary updates and updates that reclaim a sector at each physical program
or erase operation. The NOR model covers cuts before an operation, erased
or programmed prefixes and suffixes, and cuts after an operation.

```sh
cmake -S . -B build -DNABOOTLOADER_NVS=ON
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

The Pico lab under `tests/rp2350` builds a baseline and a test image.
Both default to RAM execution. With no `NVS_LAB_FLASH_OFFSET`, the lab uses
a RAM NOR model. For a physical test, explicitly set the offset of a
verified empty 12 KiB range and set `NVS_LAB_INTENT_OFFSET` to a separate
verified empty sector. The lab protects every byte outside those ranges.
USB commands `w` run namespace and overwrite checks, `r` remounts and reads,
`p` pauses for a cold power cycle and `q` resets at the same point.
`e` cleans both scratch ranges and `b` returns to BOOTSEL.
`-DNVS_LAB_RAM_IMAGE=OFF` produces matching XIP artifacts for size comparison.

[ESP-IDF v5.5.6 NVS source](https://github.com/espressif/esp-idf/tree/v5.5.6/components/nvs_flash) ·
[ESP-IDF NVS documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/api-reference/storage/nvs_flash.html)

## Pico 2 W results

Pico SDK 2.3.1, Arm GCC 14.2.1, size-optimized builds.

| Measurement | Baseline | First NVS build | Optimized NVS build | Optimized difference |
| --- | ---: | ---: | ---: | ---: |
| XIP binary size | 24,524 B | 91,576 B | 41,952 B | 17,428 B |
| Static zero-initialized RAM | 2,988 B | 3,332 B | 3,288 B | 300 B |

The blank-sector scan used the global non-throwing array allocation from
libstdc++. Its implementation pulled in exception handling and C++ symbol
demangling. Using malloc and free for the same 512 B scan buffer saved
49,624 B of Flash. The optimized map contains no members from libstdc++.
The data format and sector recovery rules are unchanged. The host tests
again passed the ESP-IDF fixture and 268 simulated outage scenarios.

The first lab build measured up to 728 B of extra heap on the board at
the sampled checkpoints. Stack and transient peaks between checkpoints
were outside that measurement. The optimized build was checked by linking
the Pico images and running the host tests.

The earlier port lost one namespace value after physical power was
removed during an update. The revised code completed 268 interrupted
operations in the host NOR model. The revised Pico lab completed 96
overwrites on real Flash and recovered both namespace values after a
controlled reset during the next write. The revised build has yet to
repeat a physical power cut. The lab ran from SRAM, used test data at
`0xFD000–0xFFFFF` and the separate intent sector at `0x1FF000–0x1FFFFF`,
verified both ranges erased afterwards, and restarted the original
firmware. The existing settings journal was outside both ranges.
