// Copyright 2011 Boris Kogan (boris@thekogans.net)
//
// This file is part of libthekogans_util.
//
// libthekogans_util is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// libthekogans_util is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with libthekogans_util. If not, see <http://www.gnu.org/licenses/>.

#if !defined (__thekogans_util_Constants_h)
#define __thekogans_util_Constants_h

#include <cstddef>
#include <climits>
#include <cfloat>
#include <type_traits>
#include "thekogans/util/Environment.h"
#if defined (TOOLCHAIN_OS_Windows)
    #include "thekogans/util/os/windows/WindowsHeader.h"
    #include <intrin.h>
#endif // defined (TOOLCHAIN_OS_Windows)
#include "thekogans/util/Config.h"
#include "thekogans/util/Types.h"

namespace thekogans {
    namespace util {

        /// \def THEKOGANS_UTIL_I64_LITERAL(n)
        /// Macro to define a platform independent
        /// 64 bit integer literal.
        #if defined (TOOLCHAIN_COMPILER_cl)
            #define THEKOGANS_UTIL_I64_LITERAL(n) n##I64
        #else // defined (TOOLCHAIN_COMPILER_cl)
            #define THEKOGANS_UTIL_I64_LITERAL(n) n##LL
        #endif // defined (TOOLCHAIN_COMPILER_cl)

        /// \def THEKOGANS_UTIL_UI64_LITERAL(n)
        /// Macro to define a platform independent
        /// 64 bit unsigned integer literal.
        #if defined (TOOLCHAIN_COMPILER_cl)
            #define THEKOGANS_UTIL_UI64_LITERAL(n) n##UI64
        #else // defined (TOOLCHAIN_COMPILER_cl)
            #define THEKOGANS_UTIL_UI64_LITERAL(n) n##ULL
        #endif // defined (TOOLCHAIN_COMPILER_cl)

        /// \brief
        /// Smallest 64 bit integer.
    #if !defined (LONGLONG_MIN)
        #define LONGLONG_MIN THEKOGANS_UTIL_I64_LITERAL (0x8000000000000000)
    #endif // !defined (LONGLONG_MIN)

        /// \brief
        /// Largest 64 bit integer.
    #if !defined (LONGLONG_MAX)
        #define LONGLONG_MAX THEKOGANS_UTIL_I64_LITERAL (0x7FFFFFFFFFFFFFFF)
    #endif // !defined (LONGLONG_MAX)

        /// \brief
        /// Largest 64 bit unsigned integer.
    #if !defined (ULONGLONG_MAX)
        #define ULONGLONG_MAX THEKOGANS_UTIL_UI64_LITERAL (0xffffffffffffffff)
    #endif // !defined (ULONGLONG_MAX)

        /// \brief
        /// Smallest 8 bit integer.
        const i8 I8_MIN = (i8)0x80;
        /// \brief
        /// Largest 8 bit integer.
        const i8 I8_MAX = 0x7f;

        /// \brief
        /// Smallest 8 bit unsigned integer.
        const ui8 UI8_MIN = 0x00;
        /// \brief
        /// Largest 8 bit unsigned integer.
        const ui8 UI8_MAX = 0xffU;

        /// \brief
        /// Smallest 16 bit integer.
        const i16 I16_MIN = (i16)0x8000;
        /// \brief
        /// Largest 16 bit integer.
        const i16 I16_MAX = 0x7fff;

        /// \brief
        /// Smallest 16 bit unsigned integer.
        const ui16 UI16_MIN = 0x0000;
        /// \brief
        /// Largest 16 bit unsigned integer.
        const ui16 UI16_MAX = 0xffffU;

        /// \brief
        /// Smallest 32 bit integer.
        const i32 I32_MIN = 0x80000000;
        /// \brief
        /// Largest 32 bit integer.
        const i32 I32_MAX = 0x7fffffff;

        /// \brief
        /// Smallest 32 bit unsigned integer.
        const ui32 UI32_MIN = 0x00000000;
        /// \brief
        /// Largest 32 bit unsigned integer.
        const ui32 UI32_MAX = 0xffffffffU;

        /// \brief
        /// Smallest 64 bit integer.
        const i64 I64_MIN = LONGLONG_MIN;
        /// \brief
        /// Largest 64 bit integer.
        const i64 I64_MAX = LONGLONG_MAX;

        /// \brief
        /// Smallest 64 bit unsigned integer.
        const ui64 UI64_MIN = 0;
        /// \brief
        /// Largest 64 bit unsigned integer.
        const ui64 UI64_MAX = ULONGLONG_MAX;

        /// \brief
        /// Smallest 32 bit float.
        const f32 F32_MIN = FLT_MIN;
        /// \brief
        /// Largest 32 bit float.
        const f32 F32_MAX = FLT_MAX;

        /// \brief
        /// Smallest 64 bit float.
        const f64 F64_MIN = DBL_MIN;
        /// \brief
        /// Largest 64 bit float.
        const f64 F64_MAX = DBL_MAX;

        /// \brief
        /// 16 bit invalid index.
        const ui16 NIDX16 = UI16_MAX;
        /// \brief
        /// 16 bit invalid offset.
        const ui16 NOFFS16 = NIDX16;
        /// \brief
        /// 32 bit invalid index.
        const ui32 NIDX32 = UI32_MAX;
        /// \brief
        /// 32 bit invalid offset.
        const ui32 NOFFS32 = NIDX32;
        /// \brief
        /// 64 bit invalid index.
        const ui64 NIDX64 = UI64_MAX;
        /// \brief
        /// 64 bit invalid offset.
        const ui64 NOFFS64 = NIDX64;

        /// \brief
        /// 16 bit magic number.
        const ui16 MAGIC16 = 0x4246; // "BF"
        /// \brief
        /// 32 bit magic number.
        const ui32 MAGIC32 = 0x46415253; // "FARS"
        /// \brief
        /// 64 bit magic number.
        const ui64 MAGIC64 = 0x4246415253544B4E; // "BFARSTKN"

        /// \brief
        /// Architecture word size invalid index, and magic number.
    #if defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||\
        defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
        const std::size_t NIDX = NIDX32;
        const std::size_t MAGIC = MAGIC32;
    #if !defined (SIZE_T_MAX)
        #define SIZE_T_MAX thekogans::util::UI32_MAX
    #endif // !defined (SIZE_T_MAX)
    #elif defined (TOOLCHAIN_ARCH_x86_64) || defined (TOOLCHAIN_ARCH_ppc64) ||\
        defined (TOOLCHAIN_ARCH_arm64) || defined (TOOLCHAIN_ARCH_mips64)
        const std::size_t NIDX = NIDX64;
        const std::size_t MAGIC = MAGIC64;
    #if !defined (SIZE_T_MAX)
        #define SIZE_T_MAX thekogans::util::UI64_MAX
    #endif // !defined (SIZE_T_MAX)
    #else // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
          // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
        #error Unknown TOOLCHAIN_ARCH.
    #endif // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
           // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
        /// \brief
        /// Architecture word size invalid offset.
        const std::size_t NOFFS = NIDX;

        /// \brief
        /// Ethernet MAC length.
        const std::size_t MAC_LENGTH = 6;

        /// \brief
        /// Fudge factor. Every routine which compares
        /// two f32s takes an eps parameter. eps defaults
        /// to EPSILON.
    #if !defined (EPSILON)
        #define EPSILON 0.000001f
    #endif // !defined (EPSILON)

        // conversion factors

        /// \brief
        /// Centimeters to meters.
        const f32 CM2M = 0.01f;
        /// \brief
        /// Feet to meters.
        const f32 FT2M = 0.304878f;
        /// \brief
        /// Inches to meters.
        const f32 IN2M = 0.025381f;
        /// \brief
        /// Meters to feet.
        const f32 M2FT = 3.28f;
        /// \brief
        /// Centimeters to feet.
        const f32 CM2FT = 0.032787f;
        /// \brief
        /// Inches to feet.
        const f32 IN2FT = 0.083333f;

        /// \brief
        /// PI
    #if !defined (PI)
        #define PI 3.14159265358979323846f
    #endif // !defined (PI)
        /// \brief
        /// PI / 2
    #if !defined (HALFPI)
        #define HALFPI (0.5f * PI)
    #endif // !defined (HALFPI)
        /// \brief
        /// 2 * PI
    #if !defined (TWOPI)
        #define TWOPI (2.0f * PI)
    #endif // !defined (TWOPI)

        /// \brief
        /// PI / 180
        static constexpr f32 PIOVER180 = 1.74532925199433E-002f;
        /// \brief
        /// 180 / PI
        static constexpr f32 PIUNDER180 = 5.72957795130823E+001f;

        /// \brief
        /// Convert radians to degrees.
        /// \param[in] x Angle in radians.
        /// \return Angle in degrees.
        inline constexpr f32 DEG (f32 x) {
            return x * PIUNDER180;
        }
        /// \brief
        /// Convert degrees to radians.
        /// \param[in] x Angle in degrees.
        /// \return Angle in radians.
        inline constexpr f32 RAD (f32 x) {
            return x * PIOVER180;
        }
        /// \brief
        /// Round a float to the nearest integer.
        /// \param[in] x float to round.
        /// \return Nearest integer.
        inline constexpr i32 ROUND (f32 x) {
            return x > 0 ? (i32)(x + 0.5f) : -(i32)(0.5f - x);
        }
        /// \brief
        /// Return the sign of the given float.
        /// \param[in] x float whose sign to test.
        /// \return -1 = negative, 0 = zero, 1 = positive.
        inline constexpr i32 SIGN (f32 x) {
            return x < 0.0f ? -1 : x > 0.0f ? 1 : 0;
        }
        /// \brief
        /// Return the sign of the given float.
        /// \param[in] x float whose sign to test.
        /// \return -1 = negative, 1 = positive or zero.
        inline constexpr i32 SIGN2 (f32 x) {
            return x < 0.0f ? -1 : 1;
        }

        /// \brief
        /// Test for zero within a given tolerance.
        /// \param[in] x Value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = zero, false = not zero.
        inline constexpr bool IS_ZERO (
                f32 x,
                f32 eps = EPSILON) {
            return x > -eps && x < eps;
        }
        /// \brief
        /// Test two values for equality within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 Second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = equal, false = not equal.
        inline constexpr bool IS_EQ (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return IS_ZERO (x1 - x2, eps);
        }
        /// \brief
        /// Test two values for difference within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = not equal, false = equal.
        inline constexpr bool IS_NE (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return !IS_EQ (x1, x2, eps);
        }
        /// \brief
        /// Test two values for strict order within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 Second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = x1 < x2, false = x1 >= x2.
        inline constexpr bool IS_LT (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return x1 + eps < x2;
        }
        /// \brief
        /// Test two values for order within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = x1 <= x2, false = x1 > x2.
        inline constexpr bool IS_LE (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return x1 < x2 || IS_EQ (x1, x2, eps);
        }
        /// \brief
        /// Test two values for strict order within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 Second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = x1 > x2, false = x1 <= x2.
        inline constexpr bool IS_GT (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return x1 > x2 + eps;
        }
        /// \brief
        /// Test two values for order within a given tolerance.
        /// \param[in] x1 First value to test.
        /// \param[in] x2 Second value to test.
        /// \param[in] eps Tolerance to test to.
        /// \return true = x1 >= x2, false = x1 < x2.
        inline constexpr bool IS_GE (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return x1 > x2 || IS_EQ (x1, x2, eps);
        }
        /// \brief
        /// Test a value for range (exclusive).
        /// \param[in] x Value to test.
        /// \param[in] min Minimum range value.
        /// \param[in] max Maximum range value.
        /// \return true = min < x < max, false = x <= min or x >= max.
        inline constexpr bool IS_BETWEEN (
                f32 x,
                f32 min,
                f32 max) {
            return (min < x && x < max) || (max < x && x < min);
        }
        /// \brief
        /// Test a value for range (inclusive).
        /// \param[in] x Value to test.
        /// \param[in] min Minimum range value.
        /// \param[in] max Maximum range value.
        /// \param[in] eps Tolerance to test to.
        /// \return true = min <= x <= max, false = x < min or x > max.
        inline constexpr bool IS_BETWEEN_EQ (
                f32 x,
                f32 min,
                f32 max,
                f32 eps = EPSILON) {
            return IS_BETWEEN (x, min, max) || IS_EQ (x, min, eps) || IS_EQ (x, max, eps);
        }
        /// \brief
        /// Compare two values.
        /// \param[in] x1 First value to compare.
        /// \param[in] x2 Second value to compare.
        /// \param[in] eps Tolerance to test to.
        /// \return true = x1 == x2, false = x1 != x2.
        inline constexpr i32 COMPARE (
                f32 x1,
                f32 x2,
                f32 eps = EPSILON) {
            return IS_EQ (x1, x2, eps) ? 0 : x1 > x2 ? 1 : -1;
        }

        /// \brief
        /// Clamp value to range.
        /// \param[in] x Value to clamp.
        /// \param[in] min Minimum range value.
        /// \param[in] max Maximum range value.
        /// \return min <= x <= max.
        template <typename T>
        inline T CLAMP (
                const T &x,
                const T &min,
                const T &max) {
            return x < min ? min : x > max ? max : x;
        }

        /// \brief
        /// Interpolate within a given range.
        /// \param[in] t Interpolation point (0 < t < 1).
        /// \param[in] x1 Minimum range value.
        /// \param[in] x2 Maximum range value.
        /// \return x1 <= x <= x2.
        template <typename T>
        inline T LERP (
                f32 t,
                const T &x1,
                const T &x2) {
            return (T)(x1 + t * (x2 - x1));
        }

        /// \brief
        /// Exchange the given object with the new value and return the old value.
        /// \param[in, out] object Object whose value to excahnge.
        /// \param[in] newValue Value to set the object to.
        /// \return Old value.
        template<typename T>
        T EXCHANGE (
                T &object,
                const T newValue) {
            T oldValue = std::move (object);
            object = std::move (newValue);
            return std::move (oldValue);
        }

        /// \brief
        /// Return true if the given arithmetic value is even.
        /// \param[in] value Arithmetic value to test.
        /// \return true if the given arithmetic value is even.
        template<typename T>
        constexpr bool IS_EVEN (T value) {
            // Ensure value is an arithmetic type.
            static_assert (
                std::is_arithmetic<T>::value || my_is_arithmetic_v<T>,
                "Template parameter must be an arithmetic type.");
            return (value % 2) == 0;
        }

        /// \brief
        /// Return true if the given arithmetic value is odd.
        /// \param[in] value Arithmetic value to test.
        /// \return true if the given arithmetic value is odd.
        template<typename T>
        constexpr bool IS_ODD (T value) {
            // Ensure value is an arithmetic type.
            static_assert (
                std::is_arithmetic<T>::value || my_is_arithmetic_v<T>,
                "Template parameter must be an arithmetic type.");
            return (value % 2) == 1;
        }

    #if !defined (MIN)
        template<
            typename _T,
            typename _U>
        constexpr _T MIN (_T t, _U u) {
            static_assert (
                (std::is_arithmetic<_T>::value || my_is_arithmetic_v<_T>) &&
                (std::is_arithmetic<_U>::value || my_is_arithmetic_v<_U>),
                "Template parameters must be an arithmetic type.");
            return t < u ? t : u;
        }
    #endif // !defined (MIN)

    #if !defined (MAX)
        template<
            typename _T,
            typename _U>
        constexpr _T MAX (_T t, _U u) {
            static_assert (
                (std::is_arithmetic<_T>::value || my_is_arithmetic_v<_T>) &&
                (std::is_arithmetic<_U>::value || my_is_arithmetic_v<_U>),
                "Template parameters must be an arithmetic type.");
            return t < u ? u : t;
        }
    #endif // !defined (MAX)

    #if defined (TOOLCHAIN_OS_Windows)
        /// \brief
        /// Emulate __builtin_clzll on Windows.
        /// \param[in] value Value whose leading zero count to return.
        /// \return Leading zero count of the given value.
        inline constexpr std::size_t __builtin_clzll (ui64 value) {
            unsigned long mostSignificantOneBit = 0;
        #if defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||\
            defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            if (_BitScanReverse (
                    &mostSignificantOneBit,
                    THEKOGANS_UTIL_UI64_GET_UI32_AT_INDEX (value, 0)) == 0 &&
                _BitScanReverse (
                    &mostSignificantOneBit,
                    THEKOGANS_UTIL_UI64_GET_UI32_AT_INDEX (value, 1)) != 0) {
                mostSignificantOneBit += 32;
            }
        #elif defined (TOOLCHAIN_ARCH_x86_64) || defined (TOOLCHAIN_ARCH_ppc64) ||\
            defined (TOOLCHAIN_ARCH_arm64) || defined (TOOLCHAIN_ARCH_mips64)
            _BitScanReverse64 (&mostSignificantOneBit, value);
        #else // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
              // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            #error Unknown TOOLCHAIN_ARCH.
        #endif // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
               // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            return 63 - mostSignificantOneBit;
        }

        /// \brief
        /// Emulate __builtin_clz on Windows.
        /// \param[in] value Value whose leading zero count to return.
        /// \return Leading zero count of the given value.
        inline constexpr std::size_t __builtin_clz (ui32 value) {
            unsigned long mostSignificantOneBit = 0;
            _BitScanReverse (&mostSignificantOneBit, value);
            return 32 - mostSignificantOneBit;
        }

        /// \brief
        /// Emulate __builtin_ctzll on Windows.
        /// \param[in] value Value whose trailing zero count to return.
        /// \return Trailing zero count of the given value.
        inline constexpr std::size_t __builtin_ctzll (ui64 value) {
            unsigned long leasetSignificantOneBit = 0;
        #if defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||\
            defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            if (_BitScanForward (
                    &leasetSignificantOneBit,
                    THEKOGANS_UTIL_UI64_GET_UI32_AT_INDEX (value, 1)) == 0 &&
                _BitScanForward (
                    &leasetSignificantOneBit,
                    THEKOGANS_UTIL_UI64_GET_UI32_AT_INDEX (value, 0)) != 0) {
                leasetSignificantOneBit += 32;
            }
        #elif defined (TOOLCHAIN_ARCH_x86_64) || defined (TOOLCHAIN_ARCH_ppc64) ||\
            defined (TOOLCHAIN_ARCH_arm64) || defined (TOOLCHAIN_ARCH_mips64)
            _BitScanForward64 (&leasetSignificantOneBit, value);
        #else // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
              // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            #error Unknown TOOLCHAIN_ARCH.
        #endif // defined (TOOLCHAIN_ARCH_i386) || defined (TOOLCHAIN_ARCH_ppc32) ||
               // defined (TOOLCHAIN_ARCH_arm32) || defined (TOOLCHAIN_ARCH_mips32)
            return leasetSignificantOneBit;
        }

        /// \brief
        /// Emulate __builtin_ctz on Windows.
        /// \param[in] value Value whose trailing zero count to return.
        /// \return Trailing zero count of the given value.
        inline constexpr std::size_t __builtin_ctz (ui32 value) {
            unsigned long leasetSignificantOneBit = 0;
            _BitScanForward (&leasetSignificantOneBit, value);
            return leasetSignificantOneBit;
        }
    #endif // defined (TOOLCHAIN_OS_Windows)

        /// \brief
        /// Return the count of '1' bits in value.
        /// \param[in] value Value to examine.
        /// \return Number of 1 bits in value.
        inline constexpr std::size_t OneBitCount (std::size_t value) {
        #if defined (__GNUC__) || defined (__clang__)
            if constexpr (sizeof (std::size_t) == 8) {
                return __builtin_popcountll (value);
            }
            else {
                return __builtin_popcount (value);
            }
        #elif defined (_MSC_VER)
            if constexpr (sizeof (std::size_t) == 8) {
                return __popcnt64 (value));
            }
            else {
                return __popcnt (value);
            }
        #else // defined (__GNUC__) || defined (__clang__)
            // Fallback SWAR (SIMD Within A Register) algorithm
            value = value - ((value >> 1) & (std::size_t)~(std::size_t)0 / 3);
            value = (value & (std::size_t)~(std::size_t)0 / 15 * 3) + ((value >> 2) & (std::size_t)~(std::size_t)0 / 15 * 3);
            value = (value + (value >> 4)) & (std::size_t)~(std::size_t)0 / 255 * 15;
            return (std::size_t)(value * ((std::size_t)~(std::size_t)0 / 255)) >> (sizeof (std::size_t) - 1) * CHAR_BIT;
        #endif // defined (__GNUC__) || defined (__clang__)
        }

        /// \brief
        /// Return the count of trailing 0 bits.
        /// VERY IMPORTANT: If value == 0, return BitWidth<std::size_t>::value.
        /// \param[in] value Value to check.
        /// \return Number of trailing bits after the first 1.
        inline constexpr std::size_t TrailingZeroBitCount (std::size_t value) {
            if (value == 0) {
                return BitWidth<std::size_t>::value;
            }
        #if defined (__GNUC__) || defined (__clang__)
            if constexpr (sizeof (std::size_t) == 8) {
                return __builtin_ctzll (value);
            }
            else {
                return __builtin_ctz (value);
            }
        #elif defined (_MSC_VER)
            unsigned long index;
            if constexpr (sizeof (std::size_t) == 8) {
                _BitScanForward64 (&index, value);
            }
            else {
                _BitScanForward (&index, value);
            }
            return static_cast<std::size_t> (index);
        #else // defined (__GNUC__) || defined (__clang__)
            // Fallback cross-platform bit-twiddling if no intrinsic is found
            std::size_t count = 0;
            if constexpr (sizeof (std::size_t) >= 8) {
                if ((value & 0xFFFFFFFF) == 0) {
                    count += 32;
                    value >>= 32;
                }
            }
            if ((value & 0xFFFF) == 0) {
                count += 16;
                value >>= 16;
            }
            if ((value & 0xFF) == 0) {
                count += 8;
                value >>= 8;
            }
            if ((value & 0xF) == 0) {
                count += 4;
                value >>= 4;
            }
            if ((value & 0x3) == 0) {
                count += 2;
                value >>= 2;
            }
            if ((value & 0x1) == 0) {
                count += 1;
            }
            return count;
        #endif // defined (__GNUC__) || defined (__clang__)
        }

        /// \brief
        /// Return true if the value is a power of 2.
        /// \param[in] value Value to examine.
        /// \return true == the value is a power of 2.
        inline constexpr bool IsPowerOf2 (std::size_t value) {
            return value > 0 && (value & (value - 1)) == 0;
        }
        /// \brief
        /// Return the count of '0' bits in value.
        /// \param[in] value Value to examine.
        /// \return Number of 0 bits in value.
        inline constexpr std::size_t ZeroBitCount (std::size_t value) {
            return BitWidth<std::size_t>::value - OneBitCount (value);
        }
        /// \brief
        /// Align value to the next power of 2.
        /// If value is already aligned, leave it alone.
        /// \param[in] value Value to align.
        /// \return Value aligned to power of 2 boundary.
        inline constexpr std::size_t Align (std::size_t value) {
            if (value > 0) {
                --value;
                value |= value >> 1;
                value |= value >> 2;
                value |= value >> 4;
                value |= value >> 8;
                value |= value >> 16;
                // Conditionally shift for 64-bit platforms (where sizeof (size_t) == 8)
                if constexpr (sizeof (std::size_t) >= 8) {
                    value |= value >> 32;
                }
            }
            return value + 1;
        }

        // ============================================================================
        // COUNT TRAILING ZEROS
        // ============================================================================
        template<typename T>
        [[nodiscard]] inline constexpr int countr_zero (T x) noexcept {
            static_assert(std::is_integral_v<T> && !std::is_signed_v<T>,
                "Type must be an unsigned integer.");
            if (x == 0) {
                return BitWidth<T>::value;
            }
        #if defined (_MSC_VER)
            // --- MSVC Implementation Branch ---
            unsigned long index = 0;
            if constexpr (sizeof (T) <= Width<ui32>::value) {
                // _BitScanForward handles types up to 32-bit (returns trailing zeros via index)
                _BitScanForward (&index, static_cast<unsigned long> (x));
            }
            else {
                // _BitScanForward64 handles 64-bit types
                _BitScanForward64 (&index, static_cast<unsigned __int64> (x));
            }
            return static_cast<int> (index);
        #elif defined (__GNUC__) || defined (__clang__)
            // --- GCC / Clang Implementation Branch ---
            if constexpr (sizeof (T) <= sizeof (unsigned int)) {
                return __builtin_ctz (static_cast<unsigned int> (x));
            }
            else if constexpr (sizeof (T) == sizeof (unsigned long)) {
                return __builtin_ctzl (x);
            }
            else {
                return __builtin_ctzll (x);
            }
        #else
            // Fallback for uncommon compilers (guarantees compilation, but relies on loop)
            int count = 0;
            while ((x & 1) == 0) {
                count++;
                x >>= 1;
            }
            return count;
        #endif
        }

        // ============================================================================
        // COUNT LEADING ZEROS
        // ============================================================================
        template<typename T>
        [[nodiscard]] inline constexpr int countl_zero (T x) noexcept {
            static_assert(std::is_integral_v<T> && !std::is_signed_v<T>,
                "Type must be an unsigned integer.");
            if (x == 0) {
                return BitWidth<T>::value;
            }
        #if defined (_MSC_VER)
            // --- MSVC Branch ---
            unsigned long index = 0;
            if constexpr (sizeof (T) <= Width<ui32>::value) {
                // _BitScanReverse finds the most significant set bit index from LSB (0-based)
                _BitScanReverse (&index, static_cast<unsigned long> (x));
                return 31 - static_cast<int> (index);
            }
            else {
                _BitScanReverse64 (&index, static_cast<unsigned __int64> (x));
                return 63 - static_cast<int> (index);
            }
        #elif defined (__GNUC__) || defined (__clang__)
            // --- GCC / Clang Branch ---
            if constexpr (sizeof (T) <= sizeof (unsigned int)) {
                // __builtin_clz assumes a 32-bit int width, adjust for smaller types
                constexpr int int_bits = sizeof (unsigned int) * CHAR_BIT;
                return __builtin_clz (static_cast<unsigned int> (x)) - (int_bits - BitWidth<T>::value);
            }
            else if constexpr (sizeof (T) == sizeof (unsigned long)) {
                return __builtin_clzl (x);
            }
            else {
                return __builtin_clzll (x);
            }
        #else
            // Fallback
            int count = 0;
            for (int i = total_bits; i-- >= 0;) {
                if ((x >> i) & 1) {
                    break;
                }
                ++count;
            }
            return count;
        #endif
        }

        // ============================================================================
        // POPULATION COUNT
        // ============================================================================
        template<typename T>
        [[nodiscard]] inline constexpr int popcount (T x) noexcept {
            static_assert (std::is_integral_v<T> && !std::is_signed_v<T>,
                "Type must be an unsigned integer.");
        #if defined (_MSC_VER)
            // --- MSVC Branch ---
            if constexpr (sizeof (T) <= Width<ui16>::value) {
                return static_cast<int> (__popcnt16 (static_cast<unsigned short> (x)));
            }
            else if constexpr (sizeof (T) == Width<ui32>::value) {
                return static_cast<int> (__popcnt (static_cast<unsigned int> (x)));
            }
            else {
                return static_cast<int> (__popcnt64 (static_cast<unsigned __int64> (x)));
            }

        #elif defined (__GNUC__) || defined (__clang__)
            // --- GCC / Clang Branch ---
            if constexpr (sizeof (T) <= sizeof (unsigned int)) {
                return __builtin_popcount (static_cast<unsigned int> (x));
            }
            else if constexpr (sizeof (T) == sizeof(unsigned long)) {
                return __builtin_popcountl (x);
            }
            else {
                return __builtin_popcountll (x);
            }
        #else
            // Fallback (Brian Kernighan's algorithm)
            int count = 0;
            while (x) {
                ++count;
                x &= (x - 1);
            }
            return count;
        #endif
        }

        // ==========================================
        // Count leading ones
        // ==========================================
        template <typename T, typename = std::enable_if_t<std::is_unsigned_v<T>>>
        [[nodiscard]] inline constexpr int countl_one (T val) noexcept {
            // If the type is smaller than unsigned int, bitwise inversion (~) promotes it to int.
            // We mask or cast back to T to prevent upper-register sign extension bits from corrupting the count.
            return countl_zero (static_cast<T> (~val));
        }

        // ==========================================
        // Count trailing ones
        // ==========================================
        template <typename T, typename = std::enable_if_t<std::is_unsigned_v<T>>>
        [[nodiscard]] inline constexpr int countr_one (T val) noexcept {
            return countr_zero (static_cast<T> (~val));
        }

        template <typename T, typename = std::enable_if_t<std::is_unsigned_v<T>>>
        [[nodiscard]] inline constexpr int bit_width (T x) noexcept {
            return Width<T>::value - countl_zero (x);
        }

        inline std::size_t FastIntHash  (ui64 x) noexcept {
            x += 0x9e3779b97f4a7c15ULL;
            x ^= x >> 30;
            x *= 0xbf58476d1ce4e5b9ULL;
            x ^= x >> 27;
            x *= 0x94d049bb133111ebULL;
            x ^= x >> 31;
            return static_cast<std::size_t> (x);
        }

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_Constants_h)
