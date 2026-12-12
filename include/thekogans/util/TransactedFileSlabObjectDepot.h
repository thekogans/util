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

#include <atomic>
#include <vector>
#include "thekogans/util/Config.h"
#include "thekogans/util/Types.h"
#include "thekogans/util/SpinLock.h"
#include "thekogans/util/TransactedFile.h"

namespace thekogans {
    namespace util {

        struct _LIB_THEKOGANS_UTIL_DECL TransactedFileSlabObjectDepot :
                public TransactedFile::ObjectDepot,
                public TransactedFile::Object,
                public Subscriber<TransactedFile::ObjectEvents> {
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (TransactedFileSlabObjectDepot)

            static constexpr ui32 DEFAULT_MAX_SLABS = 1024;
            static constexpr ui32 DEFAULT_MAX_SLOTS_PER_SLAB = 1024;

        private:
            struct Header {
                ui32 maxSlabs{DEFAULT_MAX_SLABS};
                ui32 maxSlotsPerSlab{DEFAULT_MAX_SLOTS_PER_SLAB};
                ui32 slotCount{1};
                ui32 freeHead{0};
                std::vector<TransactedFile::OffsetType> slabs;

                Header (
                    ui32 maxSlabs_ = DEFAULT_MAX_SLABS,
                    ui32 maxSlotsPerSlab_ = DEFAULT_MAX_SLOTS_PER_SLAB) :
                    maxSlabs (maxSlabs_),
                    maxSlotsPerSlab (maxSlotsPerSlab_),
                    slabs (maxSlabs, 0) {}

                inline std::size_t Size (Serializer & /*serializer*/) noexcept {
                    return
                        UI32_SIZE +                // magic
                        UI32_SIZE +                // maxSlabs
                        UI32_SIZE +                // maxSlotsPerSlab
                        UI32_SIZE +                // slotCount
                        UI32_SIZE +                // freeHead
                        TransactedFile::OffsetTypeSize * maxSlabs; // slabs
                }
            } header;

            friend Serializer &operator >> (Serializer &serializer, Header &header);
            friend Serializer &operator << (Serializer &serializer, const Header &header);

            struct alignas(64) Slot {
                TransactedFile::Object::Handle handle{0}; // Immutable once initialized
                ui32 references{0};
                TransactedFile::OffsetType offset{0};
                std::atomic<ui32> freeNext{0};            // Treiber freelist link
                std::atomic<bool> dirty{false};           // Dirty-list claim gate
                Slot *dirtyNext{nullptr};                 // Intrusive dirty-list link
                TransactedFile::Object::WeakPtr object;   // Single-owner weak reference
                SpinLock spinLock;                        // Per-slot object lifetime lock

                static constexpr std::size_t SIZE = UI32_SIZE + UI32_SIZE + UI64_SIZE + UI32_SIZE;
            };

            friend Serializer &operator >> (Serializer &serializer, Slot &slot);
            friend Serializer &operator << (Serializer &serializer, const Slot &slot);

            ui32 maxSlots;
            ui32 slabShift;
            ui32 slabMask;
            std::atomic<ui32> slotCount{1};
            std::atomic<TransactedFile::Object::Handle> freeHead{};
            std::atomic<Slot *> *slabs{nullptr};
            std::atomic<Slot *> dirtyHead{nullptr};
            std::atomic<bool> dirty{false};
            SpinLock spinLock;

            std::atomic<Slot *> *AllocSlabs ();
            void FreeSlabs ();
            Slot *GetSlab (
                ui32 index,
                bool existing);
            Slot *GetSlot (
                ui32 index,
                bool existing);
            Slot *AllocSlot ();
            void FreeSlot (Slot *slot) noexcept;
            void MarkSlotDirty (Slot *slot) noexcept;
            void GetDirtySlots (std::vector<Slot *> &slots);
            void PurgeDeadSlots (const BlockMap &allocatedBlockMap);

        public:
            TransactedFileSlabObjectDepot (
                ui32 maxSlabs = DEFAULT_MAX_SLABS,
                ui32 maxSlotsPerSlab = DEFAULT_MAX_SLOTS_PER_SLAB) :
                header (Align (maxSlabs), Align (maxSlotsPerSlab)),
                maxSlots (header.maxSlabs * header.maxSlotsPerSlab),
                slabShift (countr_zero (header.maxSlotsPerSlab)),
                slabMask ((1u << slabShift) - 1),
                slabs (AllocSlabs ()) {}
            ~TransactedFileSlabObjectDepot () {
                FreeSlabs ();
            }

            // TransactedFile::ObjectDepot
            virtual TransactedFile::Object::Handle AddObject (TransactedFile::Object::SharedPtr object) override;
            virtual TransactedFile::Object::SharedPtr GetObject (TransactedFile::Object::Handle handle) override;
            virtual ui32 GetObjectReferences (TransactedFile::Object::Handle handle) override;
            virtual void AddObjectReference (TransactedFile::Object::Handle handle) override;
            virtual void ReleaseObjectReference (TransactedFile::Object::Handle handle) override;
            virtual bool IsHandleValid (Object::Handle handle) override;

            // Serializable
            virtual std::size_t Size (Serializer &serializer) noexcept override;
            virtual void Read (Serializer &serializer) override;
            virtual void Write (Serializer &serializer) override;

            // TransactedFile::Object
            static void FreeObject (
                TransactedFile *file,
                TransactedFile::OffsetType offset);
            virtual void SetDirty () override;
            virtual void GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) override;

            // Subscriber<TransactedFile::ObjectEvents>
            virtual void OnTransactedFileObjectAllocBlock (
                TransactedFile::Object::SharedPtr object) noexcept override;
        };

    } // namespace util
} // namespace thekogans
