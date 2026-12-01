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

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace thekogans {
    namespace util {

        struct _LIB_THEKOGANS_UTIL_DECL TransactedFileObjectRegistry :
                public TransactedFile::Object,
                public Subscriber<TransactedFile::ObjectEvents>,
                public Subscriber<TransactedFileStructureEvents> {
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (TransactedFileObjectRegistry)

            static constexpr std::size_t DEFAULT_MAX_SLABS = 1024;
            static constexpr std::size_t DEFAULT_SLOTS_PER_SLAB = 1024;

        private:
            struct Header {
                ui32 maxSlabs{DEFAULT_MAX_SLABS};
                ui32 slotsPerSlab{DEFAULT_SLOTS_PER_SLAB};
                ui32 slotCount{0};
                ui32 freeSlotHead{0};
                ui32 slabCount{0};
                TransactedFile::AddressType *slabs;

                inline std::size_t Size () const noexcept {
                    return
                        UI32_SIZE +                                 // magic
                        UI32_SIZE +                                 // maxSlabs
                        UI32_SIZE +                                 // slotsPerSlab
                        UI32_SIZE +                                 // slotCount
                        UI32_SIZE +                                 // freeSlotHead
                        UI32_SIZE +                                 // slabCount
                        TransactedFile::AddressTypeSize * maxSlabs; // slabs
                }
            } header;

            friend Serializer &operator >> (Serializer &serializer, Header &header);
            friend Serializer &operator << (Serializer &serializer, const Header &header);

            struct alignas(64) Slot {
                Token token;                               // Immutable once initialized
                ui32 references{0};
                TransactedFile::AddressType offset{0};
                std::atomic<ui32> freeNext{0};             // Treiber freelist link
                std::atomic<bool> dirty{false};            // Dirty-list claim gate
                Slot *dirtyNext{nullptr};                  // Intrusive dirty-list link
                SpinLock spinLock;                         // Per-slot object lifetime lock
                TransactedFile::Object::WeakPtr object;    // Single-owner weak reference

                static constexpr std::size_t SIZE =
                    UI32_SIZE +                       // references
                    UI32_SIZE +                       // generation
                    TransactedFile::AddressTypeSize;  // offset/freeNext
            };

            friend Serializer &operator >> (Serializer &serializer, Slot &slot);
            friend Serializer &operator << (Serializer &serializer, const Slot &slot);

            struct Slab {
                TransactedFile::AddressType offset{0};
                std::unique_ptr<Slot[]> slots;

                Slab (
                    TransactedFile *file,
                    TransactedFile::AddressType offset,
                    ui32 baseIndex);
            };

            std::atomic<ui32> slotCount_{0};
            std::atomic<ui64> freeSlotHead_{0};
            std::atomic<std::size_t> dirtySlotCount_{0};
            std::atomic<Slot *> dirtySlotHead_{nullptr};
            std::atomic<bool> dirty_{false};
            std::atomic<Slab *> *slabs_{nullptr};
            SpinLock spinLock_;

            Slab *GetSlab (std::size_t slabIndex) noexcept;
            Slot *GetSlot (std::size_t slotIndex) noexcept;
            Slot *AllocSlot () noexcept;
            bool FreeSlot (Slot *slot) noexcept;
            void MarkSlotDirty (Slot *slot) noexcept;
            void GetDirtySlots (std::vector<Slot *> &slots);

        public:
            TransactedFileObjectRegistry (
                static std::size_t maxSlabs = DEFAULT_MAX_SLABS,
                static std::size_t slotsPerSlab = DEFAULT_SLOTS_PER_SLAB);
            ~TransactedFileObjectRegistry ();

            template<typename T, typename... Args>
            typename T::SharedPtr GetOrCreateObject (
                    Token token,
                    Args&&... args) {
                Slot *slot = GetSlot (token.index);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->token.generation == token.generation)) {
                        if (auto existing = slot->object.GetSharedPtr ()) {
                            assert (object->GetToken () == token);
                            return existing;
                        }
                        typename T:SharedPtr object = TransactedFile::Object::Create<T> (
                            file, slot->offset, std::forward<Args> (args)...);
                        if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                            object->token = token;
                            object->Producer<ObjectEvents>::Subscriber (*this);
                            slot->object = object;
                        }
                        return object;
                    }
                }
                return nullptr;
            }

            void AddObject (TransactedFile::Object::SharedPtr object);
            void AddObjectReference (Token token);
            void ReleaseObjectReference (Token token);

        protected:
            // Serializable
            virtual std::size_t Size (Serializer &serializer) noexcept override;
            virtual void Read (Serializer &serializer) override;
            virtual void Write (Serializer &serializer) override;

            // TransactedFile::Object
            static void FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset);
            virtual void SetDirty () override;
            virtual void GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) override;

            // Subscriber<TransactedFile::ObjectEvents>
            virtual void OnTransactedFileObjectAllocBlock (
                TransactedFile::Object::SharedPtr object) noexcept override;

            // Subscriber<TransactedFileStructureEvents>
            virtual void OnTransactedFileOffsetDestroyed (
                TransactedFile */*file*/,
                AddressType offset,
                TransactedFile::Object::Token token) noexcept override;
        };

    } // namespace util
} // namespace thekogans
