# Makes OpenAL Soft prepare an impulse response (the echo of a baked room) four
# to five times faster, so that doing it while the player walks costs one frame
# a few milliseconds at most.
#
# OpenAL prepares all of it inside one call, holding a lock that every other
# sound call waits for, so it can be neither split over frames nor moved to a
# thread of ours. Nearly all of the time goes into a double-precision Fourier
# transform of each 256 samples. This builds the one file that does so with the
# single-precision transform which OpenAL runs on the live sound anyway. The
# output differs by 137 dB below the signal: rounding.
#
# This is a change to an LGPL library: THIRD_PARTY_NOTICES.md names it, and the
# file built says so at its top, with a date. Whoever changes _transform or what
# it replaces also changes that date.
# On an update of OpenAL that changes the code replaced, configuring stops here.
# Measure then whether upstream still needs this, and carry over what changed.

get_target_property(_openal_dir OpenAL SOURCE_DIR)
file(READ "${_openal_dir}/alc/effects/convolution.cpp" _convolution)
string(REPLACE "\r\n" "\n" _convolution "${_convolution}")  # git on Windows may add them

set(_begin "            /* Apply a double-precision forward FFT")
set(_end   "            std::advance(filteriter, ConvolveUpdateSize);")
string(FIND "${_convolution}" "${_begin}" _begin_at)
string(FIND "${_convolution}" "${_end}" _end_at)
set(_own_header "#include \"base.h\"")
string(FIND "${_convolution}" "${_own_header}" _header_at)
if(_begin_at LESS 0 OR _end_at LESS _begin_at OR _header_at LESS 0)
    message(FATAL_ERROR "external/openal_fast_ir.cmake does not fit this version of OpenAL Soft.")
endif()

math(EXPR _replaced_length "${_end_at} - ${_begin_at}")
string(SUBSTRING "${_convolution}" ${_begin_at} ${_replaced_length} _replaced_code)
string(SHA256 _replaced_hash "${_replaced_code}")
if(NOT _replaced_hash STREQUAL "18ccc933a36f1f6465ab32b9879a3b77b9f8930b3b97781b48ef875a12371a3e")
    message(FATAL_ERROR "OpenAL Soft changed the code that external/openal_fast_ir.cmake replaces (now ${_replaced_hash}). Read what it does now before replacing it.")
endif()

string(SUBSTRING "${_convolution}" 0 ${_begin_at} _before)
string(SUBSTRING "${_convolution}" ${_end_at} -1 _after)
set(_transform [=[
            /* Vestige: PFFFT's own forward transform, whose output is in the
             * order that pffft_zconvolve takes. Scaled by the FFT's length so
             * the iFFT'd output will be normalized.
             */
            auto iter = std::ranges::transform(sampleseg, ffttmp.begin(),
                [](const double d) noexcept -> float
                { return static_cast<float>(d) * (1.0f / float{ConvolveUpdateSize}); }).out;
            done += todo;
            std::ranges::fill(iter, ffttmp.end(), 0.0f);
            mFft.transform(ffttmp.begin(), filteriter, mFftWorkBuffer.begin(), PFFFT_FORWARD);
]=])
# The LGPL, section 2(b): a changed file says who changed it, and when.
set(_notice "/* This file is not the one OpenAL Soft publishes. Changed by the Vestige project,
 * 2026-12-28: the impulse response goes through PFFFT's single-precision forward
 * transform in place of a double-precision one.
 * https://github.com/milnet01/Vestige/blob/main/external/openal_fast_ir.cmake
 * makes the change; it is under the same licence as OpenAL Soft.
 */
")
set(_convolution "${_notice}${_before}${_transform}${_after}")
# The copy lies in another folder than the header beside the original.
string(REPLACE "${_own_header}" "#include \"alc/effects/base.h\"" _convolution "${_convolution}")

set(_faster "${CMAKE_CURRENT_BINARY_DIR}/openal_fast_ir/convolution.cpp")
file(CONFIGURE OUTPUT "${_faster}" CONTENT "${_convolution}" @ONLY)

get_target_property(_openal_sources OpenAL SOURCES)
list(LENGTH _openal_sources _count_before)
list(FILTER _openal_sources EXCLUDE REGEX "(^|/)alc/effects/convolution\\.cpp$")
list(LENGTH _openal_sources _count_after)
math(EXPR _replaced "${_count_before} - ${_count_after}")
if(NOT _replaced EQUAL 1)
    message(FATAL_ERROR "external/openal_fast_ir.cmake found ${_replaced} files to replace in OpenAL Soft, not one.")
endif()
set_property(TARGET OpenAL PROPERTY SOURCES ${_openal_sources} "${_faster}")
