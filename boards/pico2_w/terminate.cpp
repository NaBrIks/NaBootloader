#include "pico.h"

namespace __gnu_cxx
{
    // The library's desktop diagnostic links the demangler and stdio.
    [[noreturn]] void __verbose_terminate_handler()
    {
        panic("NaBootloader C++ runtime fault");
    }
}
