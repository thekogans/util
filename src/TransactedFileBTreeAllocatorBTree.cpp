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

#include <cstring>
#include "thekogans/util/Exception.h"
#include "thekogans/util/TransactedFileBTreeAllocator.h"
#include "thekogans/util/TransactedFileBTreeAllocatorBTree.h"

namespace thekogans {
    namespace util {

        inline Serializer &operator << (
                Serializer &serializer,
                const TransactedFileBTreeAllocatorBTree::Header &header) {
            serializer << header.entriesPerNode << header.rootOffset << header.freeNodeOffset;
            return serializer;
        }

        inline Serializer &operator >> (
                Serializer &serializer,
                TransactedFileBTreeAllocatorBTree::Header &header) {
            serializer >> header.entriesPerNode >> header.rootOffset >> header.freeNodeOffset;
            return serializer;
        }

        inline bool operator == (
                const TransactedFileBTreeAllocatorBTree::Key &key1,
                const TransactedFileBTreeAllocatorBTree::Key &key2) {
            return key1.size == key2.size && key1.offset == key2.offset;
        }

        inline bool operator != (
                const TransactedFileBTreeAllocatorBTree::Key &key1,
                const TransactedFileBTreeAllocatorBTree::Key &key2) {
            return key1.size != key2.size || key1.offset != key2.offset;
        }

        inline bool operator < (
                const TransactedFileBTreeAllocatorBTree::Key &key1,
                const TransactedFileBTreeAllocatorBTree::Key &key2) {
            return key1.size < key2.size ||
                (key1.size == key2.size && key1.offset < key2.offset);
        }

        inline bool operator > (
                const TransactedFileBTreeAllocatorBTree::Key &key1,
                const TransactedFileBTreeAllocatorBTree::Key &key2) {
            return key1.size > key2.size ||
                (key1.size == key2.size && key1.offset > key2.offset);
        }

        inline Serializer &operator << (
               Serializer &serializer,
               const TransactedFileBTreeAllocatorBTree::Key &key) {
            serializer << key.size << key.offset;
            return serializer;
        }

        inline Serializer &operator >> (
                Serializer &serializer,
                TransactedFileBTreeAllocatorBTree::Key &key) {
            serializer >> key.size >> key.offset;
            return serializer;
        }

        inline Serializer &operator << (
                Serializer &serializer,
                const TransactedFileBTreeAllocatorBTree::Node::Entry &entry) {
            serializer << entry.key << entry.rightOffset;
            return serializer;
        }

        inline Serializer &operator >> (
                Serializer &serializer,
                TransactedFileBTreeAllocatorBTree::Node::Entry &entry) {
            serializer >> entry.key >> entry.rightOffset;
            entry.right = nullptr;
            return serializer;
        }
        void TransactedFileBTreeAllocatorBTree::Iterator::Clear () {
            // Leave the prefix in case they want to reuse the iterator.
            parents.clear ();
            node = NodeIndex (nullptr, 0);
            finished = true;
        }

        bool TransactedFileBTreeAllocatorBTree::Iterator::Next () {
            if (!finished) {
                ++node.second;
                Node *child = node.first->GetChild (node.second);
                if (child != nullptr) {
                    parents.push_back (NodeIndex (node.first, node.second));
                    do {
                        parents.push_back (NodeIndex (child, 0));
                        child = child->GetChild (0);
                    } while (child != nullptr);
                    node = parents.back ();
                    parents.pop_back ();
                }
                else {
                    while (node.second >= node.first->count && !parents.empty ()) {
                        node = parents.back ();
                        parents.pop_back ();
                    }
                    if (node.second >= node.first->count) {
                        Clear ();
                    }
                }
            }
            return !finished;
        }

        TransactedFileBTreeAllocatorBTree::Key TransactedFileBTreeAllocatorBTree::Iterator::GetKey () const {
            assert (finished || (node.first != nullptr && node.second < node.first->count));
            return finished ? Key{0, 0} : node.first->entries[node.second].key;
        }

        void TransactedFileBTreeAllocatorBTree::Iterator::Reset (
                Node *node_,
                ui32 index) {
            node = NodeIndex (node_, index);
            finished = false;
        }

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (thekogans::util::TransactedFileBTreeAllocatorBTree::Node, 1, 0)

        TransactedFileBTreeAllocatorBTree::Node::Node (TransactedFileBTreeAllocatorBTree *btree_) :
                btree (btree_),
                entries ((Entry *)(this + 1)) {
            if (THEKOGANS_UTIL_LIKELY (btree != nullptr)) {
                SecureZeroMemory (entries, btree->header.entriesPerNode * sizeof (Entry));
            }
        }

        TransactedFileBTreeAllocatorBTree::Node::~Node () {
            Reset ();
        }

        std::size_t TransactedFileBTreeAllocatorBTree::Node::BlockSize (std::size_t entriesPerNode) {
                               // key         rightOffset
            constexpr std::size_t ENTRY_SIZE = Key::SIZE + TransactedFile::AddressTypeSize;
                // magic       count       leftOffset                        entries
            return UI32_SIZE + UI32_SIZE + TransactedFile::AddressTypeSize + entriesPerNode * ENTRY_SIZE;
        }

        std::size_t TransactedFileBTreeAllocatorBTree::Node::Size (std::size_t entriesPerNode) {
            return sizeof (Node) + entriesPerNode * sizeof (Entry);
        }

        TransactedFileBTreeAllocatorBTree::Node *TransactedFileBTreeAllocatorBTree::Node::Alloc (
                TransactedFileBTreeAllocatorBTree *btree,
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            Node *node = new (btree->nodeAllocator->Alloc ()) Node (btree);
            node->AddRef ();
            node->Init (file, offset);
            return node;
        }

        TransactedFileBTreeAllocatorBTree::Node *TransactedFileBTreeAllocatorBTree::Node::GetChild (ui32 index) {
            if (THEKOGANS_UTIL_UNLIKELY (index == 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (left == nullptr && leftOffset != 0)) {
                    left = Alloc (btree, file, leftOffset);
                }
                return left;
            }
            else {
                --index;
                if (THEKOGANS_UTIL_UNLIKELY (entries[index].right == nullptr && entries[index].rightOffset != 0)) {
                    entries[index].right = Alloc (btree, file, entries[index].rightOffset);
                }
                return entries[index].right;
            }
        }

        bool TransactedFileBTreeAllocatorBTree::Node::Find (
                const Key &key,
                ui32 &index) const {
            index = 0;
            ui32 last = count;
            while (index < last) {
                ui32 middle = index + ((last - index) >> 1);
                if (THEKOGANS_UTIL_UNLIKELY (key == entries[middle].key)) {
                    index = middle;
                    return true;
                }
                if (key < entries[middle].key) {
                    last = middle;
                }
                else {
                    index = middle + 1;
                }
            }
            return false;
        }

        bool TransactedFileBTreeAllocatorBTree::Node::Insert (Entry &entry) {
            ui32 index;
            // This search collapses all duplicate nodes in to one.
            // That means that you can insert the same node all you
            // want, but it will only be inserted the first time with
            // all subsequent ones being a noop.
            if (THEKOGANS_UTIL_LIKELY (!Find (entry.key, index))) {
                Node *child = GetChild (index);
                if (child == nullptr || !child->Insert (entry)) {
                    if (THEKOGANS_UTIL_LIKELY (!IsFull ())) {
                        InsertEntry (entry, index);
                    }
                    else {
                        // Node is full. Split it and insert the entry
                        // in to the proper daughter node. Return the
                        // entry at the split point to be added up the
                        // parent chain.
                        Node *right = Alloc (btree, file, 0);
                        Split (right);
                        ui32 splitIndex = btree->header.entriesPerNode / 2;
                        if (THEKOGANS_UTIL_LIKELY (index != splitIndex)) {
                            if (index < splitIndex) {
                                InsertEntry (entry, index);
                            }
                            else {
                                right->InsertEntry (entry, index - splitIndex);
                            }
                            entry = right->entries[0];
                            right->RemoveEntry (0);
                        }
                        right->leftOffset = entry.rightOffset;
                        right->left = entry.right;
                        entry.rightOffset = right->GetOffset ();
                        entry.right = right;
                        return false;
                    }
                }
            }
            return true;
        }

        bool TransactedFileBTreeAllocatorBTree::Node::Remove (const Key &key) {
            ui32 index;
            bool found = Find (key, index);
            Node *child = GetChild (found ? index + 1 : index);
            if (found) {
                if (child != nullptr) {
                    Node *leaf = child;
                    while (Node *leftChild = leaf->GetChild (0)) {
                        leaf = leftChild;
                    }
                    entries[index].key = leaf->entries[0].key;
                    child->Remove (leaf->entries[0].key);
                    SetDirty ();
                    if (child->IsPoor ()) {
                        RestoreBalance (index + 1);
                    }
                }
                else {
                    RemoveEntry (index);
                }
                return true;
            }
            else if (child != nullptr && child->Remove (key)) {
                if (child->IsPoor ()) {
                    RestoreBalance (index);
                }
                return true;
            }
            return false;
        }

        void TransactedFileBTreeAllocatorBTree::Node::RestoreBalance (ui32 index) {
            if (index == count) {
                Node *left = GetChild (index - 1);
                Node *right = GetChild (index);
                if (left != nullptr && right != nullptr) {
                    if (left->IsPlentiful ()) {
                        RotateRight (index - 1, left, right);
                    }
                    else {
                        Merge (index - 1, left, right);
                    }
                }
            }
            else {
                Node *left = GetChild (index);
                Node *right = GetChild (index + 1);
                if (left != nullptr && right != nullptr) {
                    if (left->IsPlentiful ()) {
                        RotateRight (index, left, right);
                    }
                    else if (right->IsPlentiful ()) {
                        RotateLeft (index, left, right);
                    }
                    else {
                        Merge (index, left, right);
                    }
                }
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::RotateRight (
                ui32 index,
                Node *left,
                Node *right) {
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            right->InsertEntry (entries[index], 0);
            ui32 lastIndex = left->count - 1;
            right->leftOffset = left->entries[lastIndex].rightOffset;
            right->left = left->entries[lastIndex].right;
            left->entries[lastIndex].rightOffset = right->offset;
            left->entries[lastIndex].right = right;
            entries[index] = left->entries[lastIndex];
            left->RemoveEntry (lastIndex);
            SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::RotateLeft (
                ui32 index,
                Node *left,
                Node *right) {
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            right->leftOffset = right->entries[0].rightOffset;
            right->left = right->entries[0].right;
            right->entries[0].rightOffset = right->offset;
            right->entries[0].right = right;
            left->Concatenate (entries[index]);
            entries[index] = right->entries[0];
            right->RemoveEntry (0);
            SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::Merge (
                ui32 index,
                Node *left,
                Node *right) {
            assert (left->count + right->count < btree->header.entriesPerNode);
            entries[index].rightOffset = right->leftOffset;
            entries[index].right = right->left;
            left->Concatenate (entries[index]);
            left->Concatenate (right);
            RemoveEntry (index);
            btree->allocator->FreeNode (right->GetOffset ());
            right->SetDestroyed ();
            right->Release ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::Split (Node *node) {
            ui32 splitIndex = btree->header.entriesPerNode / 2;
            node->count = count - splitIndex;
            std::memcpy (node->entries, entries + splitIndex, node->count * sizeof (Entry));
            count = splitIndex;
            SetDirty ();
            node->SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::Concatenate (Node *right) {
            std::memcpy (entries + count, right->entries, right->count * sizeof (Entry));
            count += right->count;
            right->count = 0;
            SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::InsertEntry (
                const Entry &entry,
                ui32 index) {
            std::memmove (entries + index + 1, entries + index, (count++ - index) * sizeof (Entry));
            entries[index] = entry;
            SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::RemoveEntry (ui32 index) {
            std::memmove (entries + index, entries + index + 1, (--count - index) * sizeof (Entry));
            SetDirty ();
        }

        void TransactedFileBTreeAllocatorBTree::Node::Reset () {
            if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                if (THEKOGANS_UTIL_LIKELY (left != nullptr)) {
                    left->Release ();
                    left = nullptr;
                }
                for (ui32 i = 0; i < count; ++i) {
                    if (THEKOGANS_UTIL_LIKELY (entries[i].right != nullptr)) {
                        entries[i].right->Release ();
                        entries[i].right = nullptr;
                    }
                }
                count = 0;
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::Harakiri () {
            this->~Node ();
            btree->nodeAllocator->Free (this);
        }

        void TransactedFileBTreeAllocatorBTree::Node::Read (Serializer &serializer) {
            Reset ();
            ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                serializer >> count;
                if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                    serializer >> leftOffset;
                    for (ui32 i = 0; i < count; ++i) {
                        serializer >> entries[i];
                    }
                }
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt TransactedFileBTreeAllocatorBTree::Node: @" THEKOGANS_UTIL_UI64_FORMAT,
                    GetOffset ());
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::Write (Serializer &serializer) {
            serializer << MAGIC32 << count;
            if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                if (THEKOGANS_UTIL_LIKELY (left != nullptr)) {
                    leftOffset = left->offset;
                }
                serializer << leftOffset;
                for (ui32 i = 0; i < count; ++i) {
                    if (THEKOGANS_UTIL_LIKELY (entries[i].right != nullptr)) {
                        entries[i].rightOffset = entries[i].right->offset;
                    }
                    serializer << entries[i];
                }
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileBTreeAllocatorBTree::Node::FreeObject can "
                        "only be called durring transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                TransactedFile::ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({TYPE, VERSION}))) {
                    ui32 magic;
                    range >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                        ui32 count;
                        range >> count;
                        if (THEKOGANS_UTIL_LIKELY (count > 0)) {
                            TransactedFile::AddressType leftOffset;
                            range >> leftOffset;
                            Node::FreeObject (file, leftOffset);
                            for (ui32 i = 0; i < count; ++i) {
                                Entry entry;
                                range >> entry;
                                Node::FreeObject (file, entry.rightOffset);
                            }
                        }
                        Object::FreeObject (file, offset);
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Corrupt BTree::Node @" THEKOGANS_UTIL_UI64_FORMAT,
                            offset);
                    }
                }
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::FreeNode (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileBTreeAllocatorBTree::Node::FreeNode can "
                        "only be called durring transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                TransactedFileBTreeAllocator *allocator =
                    dynamic_cast<TransactedFileBTreeAllocator *> (file->GetAllocator ());
                assert (allocator != nullptr);
                allocator->FreeNode (offset);
                file->Producer<TransactedFileStructureEvents>::Produce (
                    std::bind (
                        &TransactedFileStructureEvents::OnTransactedFileOffsetDestroyed,
                        std::placeholders::_1,
                        file,
                        offset));
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::AllocBlock () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling TransactedFileBTreeAllocatorBTree::Node::AllocBlock on a destroyed node.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (offset == 0) {
                    {
                        LockGuard<SpinLock> guard (btree->allocator->spinLock);
                        offset = btree->allocator->AllocNode ();
                        size = BlockSize (btree->header.entriesPerNode);
                    }
                    Producer<ObjectEvents>::Produce (
                        std::bind (
                            &ObjectEvents::OnTransactedFileObjectAllocBlock,
                            std::placeholders::_1,
                            this));
                }
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::SetDirty () {
            THEKOGANS_UTIL_ASSERT (!IsDestroyed (),
                "Calling TransactedFile::Object::SetDirty on a destroyed object.");
            if (THEKOGANS_UTIL_LIKELY (file != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFile::Object::SetDirty can only be "
                        "called durring transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                btree->Producer<TransactedFileTransactionEvents>::Subscribe (*this);
                Serializable::SetDirty ();
            }
        }

        void TransactedFileBTreeAllocatorBTree::Node::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            RecordReference (file, offset, allocatedBlockMap);
            for (ui32 i = 0; i <= count; ++i) {
                Node *child = GetChild (i);
                if (child != nullptr) {
                    child->GetBlockMap (allocatedBlockMap, referencedBlockMap);
                }
            }
        }

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (thekogans::util::TransactedFileBTreeAllocatorBTree, 1, 0)

        TransactedFileBTreeAllocatorBTree::~TransactedFileBTreeAllocatorBTree () {
            if (THEKOGANS_UTIL_LIKELY (root != nullptr)) {
                root->Producer<TransactedFile::ObjectEvents>::Unsubscribe (*this);
                root->Release ();
            }
        }

        TransactedFileBTreeAllocatorBTree::Key TransactedFileBTreeAllocatorBTree::Find (const Key &key) {
            Key result{UI64_MAX, 0};
            Node *node = root;
            while (node != nullptr) {
                ui32 index;
                if (node->Find (key, index)) {
                    return key;
                }
                if (index < node->count &&
                        node->entries[index].key > key && node->entries[index].key < result) {
                    result = node->entries[index].key;
                }
                node = node->GetChild (index);
            }
            return result;
        }

        void TransactedFileBTreeAllocatorBTree::Insert (const Key &key) {
            Node::Entry entry{key};
            if (THEKOGANS_UTIL_UNLIKELY (!root->Insert (entry))) {
                // The path to the leaf node is full.
                // Create a new root node and make the entry
                // its first.
                root->Producer<TransactedFile::ObjectEvents>::Unsubscribe (*this);
                Node *node = Node::Alloc (this, file, 0);
                node->leftOffset = root->GetOffset ();
                node->left = root;
                node->InsertEntry (entry, 0);
                root = node;
                root->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
            }
        }

        bool TransactedFileBTreeAllocatorBTree::Remove (const Key &key) {
            bool removed = root->Remove (key);
            if (THEKOGANS_UTIL_LIKELY (removed)) {
                if (THEKOGANS_UTIL_UNLIKELY (root->IsEmpty () && root->GetChild (0) != nullptr)) {
                    root->Producer<TransactedFile::ObjectEvents>::Unsubscribe (*this);
                    Node *node = root;
                    root = root->GetChild (0);
                    root->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
                    allocator->FreeNode (node->GetOffset ());
                    node->SetDestroyed ();
                    node->Release ();
                }
            }
            return removed;
        }

        bool TransactedFileBTreeAllocatorBTree::FindFirst (Iterator &it) const {
            it.Clear ();
            Node *node = root;
            if (THEKOGANS_UTIL_LIKELY (node != nullptr && node->count > 0)) {
                do {
                    it.parents.push_back (Iterator::NodeIndex (node, 0));
                    node = node->GetChild (0);
                } while (node != nullptr);
                it.finished = false;
            }
            if (!it.finished) {
                it.node = it.parents.back ();
                it.parents.pop_back ();
            }
            return !it.finished;
        }

        void TransactedFileBTreeAllocatorBTree::Read (Serializer &serializer) {
            ui32 magic;
            serializer >> magic;
            if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                serializer >> header;
            }
            else {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Corrupt TransactedFileBTreeAllocatorBTree: @" THEKOGANS_UTIL_UI64_FORMAT,
                    offset);
            }
            if (root != nullptr) {
                root->Producer<TransactedFile::ObjectEvents>::Unsubscribe (*this);
                root->Release ();
            }
            {
                Serializer::ContextGuard guard (serializer);
                SerializableHeader header{
                    Node::TYPE,
                    Node::VERSION,
                    Node::BlockSize (this->header.entriesPerNode)};
                nodeBlockSize = UI32_SIZE + serializer.Size (header) + header.size;
            }
            nodeAllocator.Reset (
                new SlabAllocatorImpl (
                    Node::Size (header.entriesPerNode),
                    header.nodesPerPage,
                    header.nodesPerPage / 4));
            root = Node::Alloc (this, file, header.rootOffset);
            root->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
        }

        void TransactedFileBTreeAllocatorBTree::Write (Serializer &serializer) {
            header.rootOffset = root->GetOffset ();
            serializer << MAGIC32 << header;
        }

        void TransactedFileBTreeAllocatorBTree::FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            if (file != nullptr && offset != 0) {
                TransactedFile::ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({TYPE, VERSION}))) {
                    ui32 magic;
                    range >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                        Header header;
                        range >> header;
                        Node::FreeObject (file, header.rootOffset);
                        Object::FreeObject (file, offset);
                    }
                    else {
                        THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                            "Corrupt BTree header @" THEKOGANS_UTIL_UI64_FORMAT,
                            offset);
                    }
                }
            }
        }

        void TransactedFileBTreeAllocatorBTree::Init (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            Object::Init (file, offset);
            if (offset == 0) {
                {
                    TransactedFile::Range range (file, 0, 0);
                    SerializableHeader header{
                        Node::TYPE,
                        Node::VERSION,
                        Node::BlockSize (this->header.entriesPerNode)};
                    nodeBlockSize = UI32_SIZE + range.Size (header) + header.size;
                }
                nodeAllocator.Reset (
                    new SlabAllocatorImpl (
                        Node::Size (header.entriesPerNode),
                        header.nodesPerPage,
                        header.nodesPerPage / 4));
                root = Node::Alloc (this, file, 0);
                root->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
            }
        }

        void TransactedFileBTreeAllocatorBTree::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            RecordReference (file, offset, allocatedBlockMap);
            if (offset != 0) {
                assert (root != nullptr);
                root->GetBlockMap (allocatedBlockMap, referencedBlockMap);
            }
        }

    } // namespace util
} // namespace thekogans
