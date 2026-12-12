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

#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/TransactedFileTypeDictionary.h"

namespace thekogans {
    namespace util {

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (
            thekogans::util::TransactedFile::Header, 1, TransactedFile::Header::SIZE)

        namespace {
            struct FileSerializer : public ReadOnlyFile {
                TransactedFileTypeDictionary::SharedPtr dictionary;

                FileSerializer (const std::string &path) :
                    ReadOnlyFile (HostEndian, path),
                    dictionary (new TransactedFileTypeDictionary) {}

                virtual DynamicCreatable::TypeDictionary *GetTypeDictionary () const override {
                    return dictionary.Get ();
                }
            };
        }

        void TransactedFile::Header::GetPageMapParameters (
                const std::string &path,
                ui8 &bitsPerSegment,
                ui8 &bitsPerLevel,
                ui8 &bitsPerPage,
                ui8 &bitsPerAddress) {
            FileSerializer file (path);
            ui32 magic = 0;
            file >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                // File is host endian.
            }
            else if (ByteSwap<GuestEndian, HostEndian> (magic) == MAGIC32) {
                // File is guest endian.
                file.endianness = GuestEndian;
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION ("Corrupt TransactedFile %s", path.c_str ());
            }
            file.Seek (BLOCK_OFFSET, SEEK_SET);
            file >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == Object::MAGIC)) {
                SerializableHeader header;
                file >> header;
                if (THEKOGANS_UTIL_LIKELY (header.WeakCompare ({TYPE, VERSION}))) {
                    file >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                        file >> bitsPerSegment >> bitsPerLevel >> bitsPerPage >> bitsPerAddress;
                    }
                }
            }
        }

        void TransactedFile::Header::Read (Serializer &serializer) {
            ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                LockGuard<SpinLock> guard (spinLock);
                if (file->dictionary != nullptr) {
                    Object::SharedPtr object = file->dictionary;
                    if (object != nullptr) {
                        object->Producer<ObjectEvents>::Unsubscribe (*this);
                    }
                    file->dictionary.Reset ();
                }
                if (file->allocator != nullptr) {
                    Object::SharedPtr object = file->allocator;
                    if (object != nullptr) {
                        object->Producer<ObjectEvents>::Unsubscribe (*this);
                    }
                    file->allocator.Reset ();
                }
                if (file->registry != nullptr) {
                    Object::SharedPtr object = file->registry;
                    if (object != nullptr) {
                        object->Producer<ObjectEvents>::Unsubscribe (*this);
                    }
                    file->registry.Reset ();
                }
                if (file->objectDepot != nullptr) {
                    Object::SharedPtr object = file->objectDepot;
                    if (object != nullptr) {
                        object->Producer<ObjectEvents>::Unsubscribe (*this);
                    }
                    file->objectDepot.Reset ();
                }
                serializer >> bitsPerSegment >> bitsPerLevel >> bitsPerPage >> bitsPerAddress >>
                    flags >> dictionaryOffset >> allocatorOffset >> registryOffset >> objectDepotOffset;
                file->dictionary.Reset (new TransactedFileTypeDictionary);
                {
                    ObjectRange dictionaryRange (file, dictionaryOffset);
                    Object::SharedPtr object;
                    dictionaryRange >> object;
                    file->dictionary = object;
                    assert (file->dictionary != nullptr);
                    object->Producer<ObjectEvents>::Subscribe (*this);
                }
                {
                    ObjectRange allocatorRange (file, allocatorOffset);
                    Object::SharedPtr object;
                    allocatorRange >> object;
                    file->allocator = object;
                    assert (file->allocator != nullptr);
                    object->Producer<ObjectEvents>::Subscribe (*this);
                }
                {
                    ObjectRange registryRange (file, registryOffset);
                    Object::SharedPtr object;
                    registryRange >> object;
                    file->registry = object;
                    assert (file->registry != nullptr);
                    object->Producer<ObjectEvents>::Subscribe (*this);
                }
                {
                    ObjectRange objectDepotRange (file, objectDepotOffset);
                    Object::SharedPtr object;
                    objectDepotRange >> object;
                    file->objectDepot = object;
                    assert (file->objectDepot != nullptr);
                    object->Producer<ObjectEvents>::Subscribe (*this);
                }
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt TransactedFile::Header in (%s).",
                    file->GetPath ().c_str ());
            }
        }

        void TransactedFile::Header::Write (Serializer &serializer) {
            LockGuard<SpinLock> guard (spinLock);
            if (file->dictionary != nullptr) {
                Object::SharedPtr object = file->dictionary;
                if (object != nullptr) {
                    dictionaryOffset = object->GetOffset ();
                }
            }
            if (file->allocator != nullptr) {
                Object::SharedPtr object = file->allocator;
                if (object != nullptr) {
                    allocatorOffset = object->GetOffset ();
                }
            }
            if (file->registry != nullptr) {
                Object::SharedPtr object = file->registry;
                if (object != nullptr) {
                    registryOffset = object->GetOffset ();
                }
            }
            if (file->objectDepot != nullptr) {
                Object::SharedPtr object = file->objectDepot;
                if (object != nullptr) {
                    objectDepotOffset = object->GetOffset ();
                }
            }
            serializer << MAGIC32 << bitsPerSegment << bitsPerLevel << bitsPerPage << bitsPerAddress <<
                flags << dictionaryOffset << allocatorOffset << registryOffset << objectDepotOffset;
        }

        void TransactedFile::Header::Init (
                TransactedFile *file,
                TransactedFile::OffsetType offset) noexcept {
            THEKOGANS_UTIL_ASSERT (offset == 0 || offset == BLOCK_OFFSET,
                "Violated Structural Invariant: Header offset must be @" THEKOGANS_UTIL_UI64_FORMAT, offset);
            Object::Init (file, offset);
            if (offset == 0) {
                Block block (file, this->offset = BLOCK_OFFSET, 0, UI32_SIZE + GetSize (*file));
                file->size = Block::SIZE + block.GetSize ();
                block.Write ();
                {
                    Object::SharedPtr object = file->dictionary;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        object->Init (file, 0);
                    }
                }
                {
                    Object::SharedPtr object = file->allocator;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        object->Init (file, 0);
                    }
                }
                {
                    Object::SharedPtr object = file->registry;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        object->Init (file, 0);
                    }
                }
                {
                    Object::SharedPtr object = file->objectDepot;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        object->Init (file, 0);
                    }
                }
            }
        }

        void TransactedFile::Header::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            RecordReference (file, offset, allocatedBlockMap);
            {
                Object::SharedPtr object = file->dictionary;
                if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                    object->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
            {
                Object::SharedPtr object = file->allocator;
                if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                    object->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
            {
                Object::SharedPtr object = file->registry;
                if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                    object->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
            {
                Object::SharedPtr object = file->objectDepot;
                if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                    object->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
        }

    } // namespace util
} // namespace thekogans
