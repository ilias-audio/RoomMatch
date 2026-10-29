// pffft, the real-time FFT behind dsp::Convolver (external/pffft, FFTPACK-derived BSD-style licence), is C; the
// core library builds the C++ sources of its module folders, so this file compiles it unchanged as C++.
// Its scratch array is a variable-length array, a C++ extension of GCC and Clang (MSVC takes the _alloca
// branch); it is used only when no work buffer is passed, and the convolver always passes one.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wpedantic"
#if __has_warning("-Wvla-cxx-extension")
#pragma clang diagnostic ignored "-Wvla-cxx-extension"
#endif
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wvla"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#include "../../external/pffft/pffft.c"

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
