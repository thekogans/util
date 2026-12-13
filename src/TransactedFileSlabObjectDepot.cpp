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

#include "thekogans/util/TransactedFileSlabObjectDepot.h"

namespace thekogans {
    namespace util {

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (
            thekogans::util::TransactedFileSlabObjectDepot,
            1,
            TransactedFileSlabObjectDepot::Header::SIZE)

        Serializer &operator >> (Serializer &serializer, TransactedFileSlabObjectDepot::Header &header) {
            serializer >> header.maxSlabs >> header.maxSlotsPerSlab >> header.slotCount >> header.freeHead >> header.slabsOffset;
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFileSlabObjectDepot::Header &header) {
            serializer << header.maxSlabs << header.maxSlotsPerSlab << header.slotCount << header.freeHead << header.slabsOffset;
            return serializer;
        }

        Serializer &operator >> (Serializer &serializer, TransactedFileSlabObjectDepot::Slot &slot) {
            ui32 generation;
            ui32 freeNext;
            serializer >> generation >> slot.references >> slot.offset >> freeNext;
            slot.handle = {slot.handle.GetIndex (), generation};
            slot.freeNext.store (freeNext, std::memory_order_relaxed);
            slot.dirty.store (false, std::memory_order_relaxed);
            slot.dirtyNext = nullptr;
            slot.object.Reset ();
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFileSlabObjectDepot::Slot &slot) {
            serializer << slot.handle.GetGeneration () << slot.references << slot.offset <<
                slot.freeNext.load (std::memory_order_relaxed);
            return serializer;
        }

        std::atomic<TransactedFileSlabObjectDepot::Slot *> *TransactedFileSlabObjectDepot::AllocSlabs () {
            std::atomic<Slot *> *slabs = new std::atomic<Slot *>[header.maxSlabs];
            for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                slabs[i].store (nullptr, std::memory_order_relaxed);
            }
            return slabs;
        }

        void TransactedFileSlabObjectDepot::FreeSlabs () {
            if (slabs != nullptr) {
                for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                    delete [] slabs[i].exchange (nullptr, std::memory_order_relaxed);
                }
                delete [] slabs;
                slabs = nullptr;
            }
        }

        TransactedFileSlabObjectDepot::Slot *TransactedFileSlabObjectDepot::GetSlab (
                ui32 index,
                bool existing) {
            Slot *slab = nullptr;
            if (THEKOGANS_UTIL_LIKELY (index < header.maxSlabs)) {
                slab = slabs[index].load (std::memory_order_acquire);
                if (THEKOGANS_UTIL_UNLIKELY (slab == nullptr)) {
                    LockGuard<SpinLock> guard (spinLock);
                    slab = slabs[index].load (std::memory_order_relaxed);
                    if (THEKOGANS_UTIL_LIKELY (slab == nullptr)) {
                        if (!existing || header.slabs[index] != 0) {
                            slab = new Slot[header.maxSlotsPerSlab];
                            ui32 baseIndex = index << slabShift;
                            if (header.slabs[index] == 0) {
                                header.slabs[index] = file->GetAllocator ()->Alloc (Slot::SIZE * header.maxSlotsPerSlab);
                                dirtySlabs.push_back (index);
                                TransactedFile::BlockRange range (file, header.slabs[index], false);
                                for (ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range << slab[i];
                                    slab[i].handle = {baseIndex++, slab[i].handle.GetGeneration ()};
                                }
                                SetDirty ();
                            }
                            else {
                                TransactedFile::BlockRange range (file, header.slabs[index]);
                                for (ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range >> slab[i];
                                    slab[i].handle = {baseIndex++, slab[i].handle.GetGeneration ()};
                                }
                            }
                            slabs[index].store (slab, std::memory_order_release);
                        }
                    }
                }
            }
            return slab;
        }

        TransactedFileSlabObjectDepot::Slot *TransactedFileSlabObjectDepot::GetSlot (
                ui32 index,
                bool existing) {
            if (THEKOGANS_UTIL_LIKELY (index < slotCount.load (std::memory_order_acquire))) {
                Slot *slab = GetSlab (index >> slabShift, existing);
                if (THEKOGANS_UTIL_LIKELY (slab != nullptr)) {
                    return &slab[index & slabMask];
                }
            }
            return nullptr;
        }

        TransactedFileSlabObjectDepot::Slot *TransactedFileSlabObjectDepot::AllocSlot () {
            TransactedFile::Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (head.GetIndex () != 0) {
                Slot *slot = GetSlot (head.GetIndex (), false);
                Object::Handle desired{slot->freeNext.load (std::memory_order_relaxed), head.GetGeneration () + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    slot->freeNext.store (0, std::memory_order_relaxed);
                    return slot;
                }
            }
            ui32 index = slotCount.load (std::memory_order_acquire);
            while (index < maxSlots) {
                if (slotCount.compare_exchange_weak (
                        index,
                        index + 1,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return GetSlot (index, false);
                }
            }
            return nullptr;
        }

        void TransactedFileSlabObjectDepot::FreeSlot (Slot *slot) noexcept {
            slot->handle.IncGeneration ();
            slot->references = 0;
            slot->offset = 0;
            slot->object.Reset ();
            MarkSlotDirty (slot);
            TransactedFile::Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (true) {
                slot->freeNext.store (head.GetIndex (), std::memory_order_relaxed);
                Object::Handle desired{slot->handle.GetIndex (), head.GetGeneration () + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return;
                }
            }
        }

        void TransactedFileSlabObjectDepot::MarkSlotDirty (Slot *slot) noexcept {
            if (!slot->dirty.exchange (true, std::memory_order_acq_rel)) {
                Slot *head = dirtyHead.load (std::memory_order_relaxed);
                do {
                    slot->dirtyNext = head;
                } while (!dirtyHead.compare_exchange_weak (
                        head, slot,
                        std::memory_order_release,
                        std::memory_order_relaxed));
                SetDirty ();
            }
        }

        void TransactedFileSlabObjectDepot::GetDirtySlots (std::vector<Slot *> &slots) {
            slots.clear ();
            Slot *curr = dirtyHead.exchange (nullptr, std::memory_order_acquire);
            while (curr != nullptr) {
                slots.push_back (curr);
                Slot *next = curr->dirtyNext;
                curr->dirty.store (false, std::memory_order_release);
                curr->dirtyNext = nullptr;
                curr = next;
            }
            std::sort (slots.begin (), slots.end (),
                [] (const Slot *a, const Slot *b) noexcept {
                    return a->handle.GetIndex () < b->handle.GetIndex ();
                });
            dirty.store (false, std::memory_order_relaxed);
        }

        // Private to ObjectDepot (friended to TransactedFile maintenance)
        void TransactedFileSlabObjectDepot::PurgeDeadSlots (const BlockMap &allocatedBlockMap) {
            const ui32 count = slotCount.load (std::memory_order_relaxed);
            for (ui32 i = 1; i < count; ++i) {
                Slot *slot = GetSlot (i, true);
                if (slot != nullptr && slot->references > 0) {
                    // Check if the underlying offset is missing from valid allocated blocks
                    if (slot->offset == 0 || allocatedBlockMap.find (
                            TransactedFile::Block (file, slot->offset)) == allocatedBlockMap.end ()) {
                        FreeSlot (slot); // Bumps generation, resets offset/references, pushes to freeHead without calling DestroyObject
                    }
                }
            }
        }

        TransactedFile::Object::Handle TransactedFileSlabObjectDepot::AddObject (Object::SharedPtr object) {
            if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileSlabObjectDepot::AddObject can "
                        "only be called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                TransactedFile::Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle)) {
                    AddObjectReference (handle);
                    return handle;
                }
                else {
                    Slot *slot = AllocSlot ();
                    if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                        LockGuard<SpinLock> guard (slot->spinLock);
                        slot->references = 1;
                        slot->offset = object->GetOffset ();
                        slot->object.Reset (object.Get ());
                        SetObjectHandle (*object, slot->handle);
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        MarkSlotDirty (slot);
                        return object->GetHandle ();
                    }
                }
            }
            return {};
        }

        TransactedFile::Object::SharedPtr TransactedFileSlabObjectDepot::GetObject (Object::Handle handle) {
            Slot *slot = GetSlot (handle.GetIndex (), true);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                LockGuard<SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                    if (auto existing = slot->object.GetSharedPtr ()) {
                        return existing;
                    }
                    TransactedFile::Object::SharedPtr object;
                    if (slot->offset != 0) {
                        TransactedFile::ObjectRange range (file, slot->offset);
                        range >> object;
                        if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                            SetObjectHandle (*object, handle);
                            object->Producer<ObjectEvents>::Subscribe (*this);
                            slot->object = object;
                        }
                    }
                    return object;
                }
            }
            return nullptr;
        }

        ui32 TransactedFileSlabObjectDepot::GetObjectReferences (TransactedFile::Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (slot->handle.GetGeneration () == handle.GetGeneration ()) {
                        return slot->references;
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to GetObjectReferences (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
            }
            return 0;
        }

        void TransactedFileSlabObjectDepot::AddObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileSlabObjectDepot::AddSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                        if (slot->references > 0) {
                            ++slot->references;
                            MarkSlotDirty (slot);
                        }
                        else {
                            THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                                "Structural Logic Error: Attempting to add reference to unallocated slot (%u, %u).",
                                handle.GetIndex (), handle.GetGeneration ());
                        }
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to AddObjectReference (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
            }
        }

        void TransactedFileSlabObjectDepot::ReleaseObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileSlabObjectDepot::ReleaseSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                TransactedFile::OffsetType offset{0};
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                        THEKOGANS_UTIL_ASSERT (slot->references > 0, "Underflow in ReleaseReference.");
                        if (slot->references > 0) {
                            if (--slot->references == 0) {
                                offset = slot->offset;
                                FreeSlot (slot);
                            }
                            else {
                                MarkSlotDirty (slot);
                            }
                        }
                        else {
                            THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                                "Structural Logic Error: Attempting to release reference on an unallocated slot (%u, %u).",
                                handle.GetIndex (), handle.GetGeneration ());
                        }
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Structural Logic Error: Stale handle generation (%u != %u) for slot %u.",
                            handle.GetGeneration (), slot->handle.GetGeneration (), handle.GetIndex ());
                    }
                }
                else {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Invalid handle passed to ReleaseObjectReference (%u, %u).",
                        handle.GetGeneration (), handle.GetIndex ());
                }
                if (offset != 0) {
                    Object::DestroyObject (file, offset);
                }
            }
        }

        bool TransactedFileSlabObjectDepot::IsHandleValid (Object::Handle handle) {
            if (handle) {
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    return slot->handle.GetGeneration () == handle.GetGeneration () && slot->references > 0;
                }
            }
            return false;
        }

        void TransactedFileSlabObjectDepot::Read (Serializer &serializer) {
            ui32 magic;
            serializer >> magic;
            if (magic == MAGIC32) {
                if (header.slabsOffset == 0) {
                    FreeSlabs ();
                }
                serializer >> header;
                maxSlots = header.maxSlabs * header.maxSlotsPerSlab;
                slabShift = countr_zero (header.maxSlotsPerSlab);
                slabMask = (1u << slabShift) - 1;
                slotCount.store (header.slotCount, std::memory_order_relaxed);
                freeHead.store ({header.freeHead, 0}, std::memory_order_relaxed);
                if (slabs == nullptr) {
                    if (header.slabsOffset != 0) {
                        header.slabs.resize (header.maxSlabs);
                        TransactedFile::BlockRange range (file, header.slabsOffset);
                        for (ui32 i = 0; i < header.maxSlabs; ++i) {
                            range >> header.slabs[i];
                        }
                    }
                    else {
                        header.slabs.assign (header.maxSlabs, 0);
                    }
                    slabs = AllocSlabs ();
                }
                else {
                    for (ui32 slabIndex : dirtySlabs) {
                        header.slabs[slabIndex] = 0;
                    }
                    std::vector<Slot *> dirtySlots;
                    GetDirtySlots (dirtySlots);
                    for (Slot *slot : dirtySlots) {
                        ui32 slabIndex = slot->handle.GetIndex () >> slabShift;
                        if (header.slabs[slabIndex] != 0) {
                            ui32 slotIndex = slot->handle.GetIndex () & slabMask;
                            TransactedFile::Range range (
                                file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE);
                            range >> *slot;
                        }
                    }
                    for (ui32 slabIndex : dirtySlabs) {
                        delete [] slabs[slabIndex].exchange (nullptr, std::memory_order_relaxed);
                    }
                    dirtySlabs.clear ();
                }
            }
        }

        void TransactedFileSlabObjectDepot::Write (Serializer &serializer) {
            if (!dirtySlabs.empty ()) {
                std::sort (dirtySlabs.begin (), dirtySlabs.end ());
                for (ui32 slabIndex : dirtySlabs) {
                    TransactedFile::Range range (
                        file,
                        header.slabsOffset + TransactedFile::OffsetTypeSize * slabIndex,
                        TransactedFile::OffsetTypeSize,
                        false);
                    range << header.slabs[slabIndex];
                }
                dirtySlabs.clear ();
            }
            std::vector<Slot *> dirtySlots;
            GetDirtySlots (dirtySlots);
            for (Slot *slot : dirtySlots) {
                // Free abandoned slot.
                if (slot->references > 0 && slot->offset == 0) {
                    slot->handle.IncGeneration ();
                    slot->references = 0;
                    slot->object.Reset ();
                    slot->freeNext = freeHead.load (std::memory_order_relaxed).GetIndex ();
                    freeHead.store ({slot->freeNext, 0}, std::memory_order_relaxed);
                }
                ui32 slabIndex = slot->handle.GetIndex () >> slabShift;
                ui32 slotIndex = slot->handle.GetIndex () & slabMask;
                TransactedFile::Range range (
                    file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE, false);
                range << *slot;
            }
            header.slotCount = slotCount.load (std::memory_order_relaxed);
            header.freeHead = freeHead.load (std::memory_order_relaxed).GetIndex ();
            serializer << MAGIC32 << header;
        }

        void TransactedFileSlabObjectDepot::FreeObject (
                TransactedFile *file,
                TransactedFile::OffsetType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                TransactedFile::ObjectRange range (file, offset);
                Header header;
                range >> header;
                {
                    TransactedFile::BlockRange range (file, header.slabsOffset);
                    for (ui32 i = 0; i < header.maxSlabs; ++i) {
                        TransactedFile::OffsetType slabOffset;
                        range >> slabOffset;
                        file->GetAllocator ()->Free (slabOffset);
                    }
                }
                file->GetAllocator ()->Free (header.slabsOffset);
                TransactedFile::Object::FreeObject (file, offset);
            }
        }

        void TransactedFileSlabObjectDepot::SetDirty () {
            if (!dirty.exchange (true, std::memory_order_acq_rel)) {
                TransactedFile::Object::SetDirty ();
            }
        }

        void TransactedFileSlabObjectDepot::AllocBlock () {
            Object::AllocBlock ();
            if (header.slabsOffset == 0) {
                header.slabsOffset = file->GetAllocator ()->Alloc (
                    header.maxSlabs * TransactedFile::OffsetTypeSize);
                TransactedFile::BlockRange range (file, header.slabsOffset, false);
                for (ui32 i = 0; i < header.maxSlabs; ++i) {
                    range << header.slabs[i];
                }
                dirtySlabs.clear ();
            }
        }

        void TransactedFileSlabObjectDepot::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            TransactedFile::Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
            RecordReference (file, header.slabsOffset, allocatedBlockMap);
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                if (header.slabs[i] != 0) {
                    RecordReference (file, header.slabs[i], allocatedBlockMap);
                }
            }
        }

        void TransactedFileSlabObjectDepot::OnTransactedFileObjectAllocBlock (Object::SharedPtr object) noexcept {
            if (object != nullptr) {
                TransactedFile::Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle)) {
                    Slot *slot = GetSlot (handle.GetIndex (), true);
                    if (slot != nullptr) {
                        LockGuard<SpinLock> guard (slot->spinLock);
                        if (slot->handle.GetGeneration () == handle.GetGeneration ()) {
                            slot->offset = object->GetOffset ();
                            MarkSlotDirty (slot);
                        }
                    }
                }
            }
        }

    } // namespace util
} // namespace thekogans
