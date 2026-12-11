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
#include "thekogans/util/TransactedFile.h"

namespace thekogans {
    namespace util {

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (thekogans::util::TransactedFile::ObjectDepot, 1, 0)

        Serializer &operator >> (Serializer &serializer, TransactedFile::ObjectDepot::Header &header) {
            serializer >> header.maxSlabs >> header.maxSlotsPerSlab >> header.slotCount >> header.freeHead;
            header.slabs.resize (header.maxSlabs);
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                serializer >> header.slabs[i];
            }
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFile::ObjectDepot::Header &header) {
            serializer << header.maxSlabs << header.maxSlotsPerSlab << header.slotCount << header.freeHead;
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                serializer << header.slabs[i];
            }
            return serializer;
        }

        Serializer &operator >> (Serializer &serializer, TransactedFile::ObjectDepot::Slot &slot) {
            ui32 generation;
            ui32 freeNext;
            serializer >> generation >> slot.references >> slot.offset >> freeNext;
            slot.handle = {0, generation};
            slot.freeNext.store (freeNext, std::memory_order_relaxed);
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFile::ObjectDepot::Slot &slot) {
            serializer << slot.handle.GetGeneration () << slot.references << slot.offset <<
                slot.freeNext.load (std::memory_order_relaxed);
            return serializer;
        }

        std::atomic<TransactedFile::ObjectDepot::Slot *> *TransactedFile::ObjectDepot::AllocSlabs () {
            std::atomic<Slot *> *slabs = new std::atomic<Slot *>[header.maxSlabs];
            for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                slabs[i].store (nullptr, std::memory_order_relaxed);
            }
            return slabs;
        }

        void TransactedFile::ObjectDepot::FreeSlabs () {
            if (slabs != nullptr) {
                for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                    delete [] slabs[i].exchange (nullptr, std::memory_order_relaxed);
                }
                delete [] slabs;
                slabs = nullptr;
            }
        }

        TransactedFile::ObjectDepot::Slot *TransactedFile::ObjectDepot::GetSlab (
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
                                BlockRange range (file, header.slabs[index], false);
                                for (ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range << slab[i];
                                    slab[i].handle = {baseIndex + i, slab[i].handle.GetGeneration ()};
                                }
                                SetDirty ();
                            }
                            else {
                                BlockRange range (file, header.slabs[index]);
                                for (ui32 i = 0; i < header.maxSlotsPerSlab; ++i) {
                                    range >> slab[i];
                                    slab[i].handle = {baseIndex + i, slab[i].handle.GetGeneration ()};
                                }
                            }
                            slabs[index].store (slab, std::memory_order_release);
                        }
                    }
                }
            }
            return slab;
        }

        TransactedFile::ObjectDepot::Slot *TransactedFile::ObjectDepot::GetSlot (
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

        TransactedFile::ObjectDepot::Slot *TransactedFile::ObjectDepot::AllocSlot () {
            Object::Handle head = freeHead.load (std::memory_order_acquire);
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

        void TransactedFile::ObjectDepot::FreeSlot (Slot *slot) noexcept {
            slot->handle.IncGeneration ();
            slot->references = 0;
            slot->offset = 0;
            slot->object.Reset ();
            MarkSlotDirty (slot);
            Object::Handle head = freeHead.load (std::memory_order_acquire);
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

        void TransactedFile::ObjectDepot::MarkSlotDirty (Slot *slot) noexcept {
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

        void TransactedFile::ObjectDepot::GetDirtySlots (std::vector<Slot *> &slots) {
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

        TransactedFile::Object::Handle TransactedFile::ObjectDepot::AddObject (Object::SharedPtr object) {
            if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFile::ObjectDepot::Add can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                if (THEKOGANS_UTIL_LIKELY (object->handle)) {
                    AddObjectReference (object->handle);
                    return object->handle;
                }
                else {
                    Slot *slot = AllocSlot ();
                    if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                        LockGuard<SpinLock> guard (slot->spinLock);
                        slot->references = 1;
                        slot->offset = object->GetOffset ();
                        slot->object.Reset (object.Get ());
                        object->handle = slot->handle;
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        MarkSlotDirty (slot);
                        return object->handle;
                    }
                }
            }
            return {};
        }

        TransactedFile::Object::SharedPtr TransactedFile::ObjectDepot::GetObject (Object::Handle handle) {
            Slot *slot = GetSlot (handle.GetIndex (), true);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                LockGuard<SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                    if (auto existing = slot->object.GetSharedPtr ()) {
                        return existing;
                    }
                    ObjectRange range (file, slot->offset);
                    Object::SharedPtr object;
                    range >> object;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->handle = handle;
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        slot->object = object;
                    }
                    return object;
                }
            }
            return nullptr;
        }

        void TransactedFile::ObjectDepot::AddObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFile::ObjectDepot::AddSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                Slot *slot = GetSlot (handle.GetIndex (), true);
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->handle.GetGeneration () == handle.GetGeneration ())) {
                        ++slot->references;
                        MarkSlotDirty (slot);
                    }
                    else {
                    }
                }
                else {
                }
            }
        }

        void TransactedFile::ObjectDepot::ReleaseObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_LIKELY (handle)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFile::ObjectDepot::ReleaseSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                AddressType offset{0};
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
                        }
                        else {
                        }
                    }
                    else {
                    }
                }
                else {
                }
                if (offset != 0) {
                    Object::DestroyObject (file, offset);
                }
            }
        }

        std::size_t TransactedFile::ObjectDepot::Size (Serializer &serializer) noexcept {
            return header.Size (serializer);
        }

        void TransactedFile::ObjectDepot::Read (Serializer &serializer) {
            ui32 magic;
            serializer >> magic;
            if (magic == MAGIC32) {
                FreeSlabs ();
                serializer >> header;
                maxSlots = header.maxSlabs * header.maxSlotsPerSlab;
                slabShift = countr_zero (header.maxSlotsPerSlab);
                slabMask = (1u << slabShift) - 1;
                slotCount.store (header.slotCount, std::memory_order_relaxed);
                freeHead.store ({header.freeHead, 0}, std::memory_order_relaxed);
                slabs = AllocSlabs ();
                dirtyHead = nullptr;
                dirty = false;
            }
        }

        void TransactedFile::ObjectDepot::Write (Serializer &serializer) {
            header.slotCount = slotCount.load (std::memory_order_relaxed);
            header.freeHead = freeHead.load (std::memory_order_relaxed).GetIndex ();
            serializer << MAGIC32 << header;
            std::vector<Slot *> dirtySlots;
            GetDirtySlots (dirtySlots);
            for (const Slot *slot : dirtySlots) {
                ui32 slabIndex = slot->handle.GetIndex () >> slabShift;
                ui32 slotIndex = slot->handle.GetIndex () & slabMask;
                Range range (file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE, false);
                range << *slot;
            }
        }

        void TransactedFile::ObjectDepot::FreeObject (
                TransactedFile *file,
                AddressType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                ObjectRange range (file, offset);
                Header header;
                range >> header;
                for (ui32 i = 0; i < header.maxSlabs; ++i) {
                    file->GetAllocator ()->Free (header.slabs[i]);
                }
                Object::FreeObject (file, offset);
            }
        }

        void TransactedFile::ObjectDepot::SetDirty () {
            if (!dirty.exchange (true, std::memory_order_acq_rel)) {
                Object::SetDirty ();
            }
        }

        void TransactedFile::ObjectDepot::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                if (header.slabs[i] != 0) {
                    RecordReference (file, header.slabs[i], allocatedBlockMap);
                }
            }
        }

        void TransactedFile::ObjectDepot::OnTransactedFileObjectAllocBlock (Object::SharedPtr object) noexcept {
            if (object != nullptr) {
                Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle.GetIndex () != 0)) {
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
