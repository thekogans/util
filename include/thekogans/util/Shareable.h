// Copyright 2016 Boris Kogan (boris@thekogans.net)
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

#if !defined (__thekogans_util_Shareable_h)
#define __thekogans_util_Shareable_h

#include "thekogans/util/Config.h"
#include "thekogans/util/RefCounted.h"

namespace thekogans {
    namespace util {

        struct _LIB_THEKOGANS_UTIL_DECL Shareable : public virtual RefCounted {
            THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (Shareable)

            struct Handle {
                static constexpr ui64 HANDLE_MASK = 1ULL << 63;
                static constexpr ui64 GENERATION_SHIFT = 32;
                static constexpr ui64 GENERATION_MASK = 0x7FFFFFFFULL;
                static constexpr ui64 INDEX_MASK = 0xFFFFFFFFULL;

                ui64 value{0};

                constexpr Handle () noexcept = default;
                constexpr explicit Handle (TransactedFile::AddressType offset) noexcept :
                    value (offset & ~HANDLE_MASK) {}
                constexpr Handle (ui32 index, ui32 generation) noexcept :
                    value (HANDLE_MASK |
                        ((static_cast<ui64> (generation) & GENERATION_MASK) << GENERATION_SHIFT) |
                        (static_cast<ui64> (index) & INDEX_MASK)) {}

                static constexpr std::size_t SIZE = UI64_SIZE;

                constexpr ui64 GetOffset () const noexcept {
                    return !IsHandle () ? value : 0;
                }

                constexpr ui32 GetIndex () const noexcept {
                    return static_cast<ui32> (IsHandle () ? value & INDEX_MASK : 0);
                }

                constexpr ui32 GetGeneration () const noexcept {
                    return static_cast<ui32> (IsHandle () ? ((value >> GENERATION_SHIFT) & GENERATION_MASK) : 0);
                }

                constexpr bool IsHandle () const noexcept {
                    return (value & HANDLE_MASK) != 0;
                }

                constexpr explicit operator bool () const noexcept {
                    return GetIndex () != 0;
                }

                constexpr bool operator == (const Handle &other) const noexcept {
                    return value == other.value;
                }

                constexpr bool operator != (const Handle &other) const noexcept {
                    return value != other.value;
                }
            } handle;
            SpinLock spinLock;

            inline Handle GetHandle () const {
                return handle;
            }
            virtual void AddReference () const = 0;
            virtual void ReleaseReference () const = 0;
        };

    } // Namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_Shareable_h)
