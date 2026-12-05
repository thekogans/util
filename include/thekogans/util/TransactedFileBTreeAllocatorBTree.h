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

#if !defined (__thekogans_util_TransactedFileBTreeAllocatorBTree_h)
#define __thekogans_util_TransactedFileBTreeAllocatorBTree_h

#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/SlabAllocatorImpl.h"

namespace thekogans {
    namespace util {

        struct TransactedFileBTreeAllocator;

        /// \struct TransactedFileBTreeAllocatorBTree TransactedFileBTreeAllocatorBTree.h
        /// thekogans/util/TransactedFileBTreeAllocatorBTree.h
        ///
        /// \brief
        /// BTree for managing \see{TransactedFileBTreeAllocator} free, random size block list.
        /// This class is private to and is only included in \see{TransactedFileBTreeAllocator}.
        /// This implementation is specifically tuned to act as \see{TransactedFileBTreeAllocator}
        /// free list manager. It's logic is subtly different from the general purpose
        /// \see{TransactedFileBTree} implementation. It has no need for values, just
        /// properly structured keys. Its search is also different as it results in near
        /// by entries being returned if they suit the need of an allocation. It's broken
        /// out in to its own file because TransactedFileBTreeAllocator.h was getting too
        /// big to maintain.
        struct TransactedFileBTreeAllocatorBTree :
                public virtual TransactedFile::Object,
                public Subscriber<TransactedFile::ObjectEvents>,
                public Producer<TransactedFileTransactionEvents> {
            /// \brief
            /// Object is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (TransactedFileBTreeAllocatorBTree)

            /// \struct TransactedFileBTreeAllocatorBTree::Key TransactedFileBTreeAllocatorBTree.h
            /// thekogans/util/TransactedFileBTreeAllocatorBTree.h
            ///
            /// \brief
            /// Key is structured on block {size, offset}.
            struct Key {
                /// \brief
                /// Block size.
                TransactedFile::SizeType size{0};
                /// \brief
                /// Block offset.
                TransactedFile::AddressType offset{0};

                /// \brief
                /// Key size on disk.
                static constexpr std::size_t SIZE =
                    TransactedFile::SizeTypeSize +
                    TransactedFile::AddressTypeSize;
            };

            // NOTE: The following constants are meant to be tuned during
            // system integration to provide the best performance for your
            // needs.
            /// \brief
            /// Default number of entries per \see{BTree::Node}.
            static constexpr ui32 DEFAULT_ENTRIES_PER_NODE = 256;
            /// \brief
            /// Number of \see{TransactedFileBTree::Node}s that will fit in to a \see{BlockAllocator} page.
            static const std::size_t DEFAULT_NODES_PER_PAGE = 5;

            TransactedFileBTreeAllocator *allocator{nullptr};
            /// \struct TransactedFileBTreeAllocatorBTree::Header TransactedFileBTreeAllocatorBTree.h
            /// thekogans/util/TransactedFileBTreeAllocatorBTree.h
            ///
            /// \brief
            /// Header contains global btree info.
            struct Header {
                /// \brief
                /// Entries per node.
                ui32 entriesPerNode{DEFAULT_ENTRIES_PER_NODE};
                ui32 nodesPerPage{DEFAULT_NODES_PER_PAGE};
                /// \brief
                /// Root node offset.
                TransactedFile::AddressType rootOffset{0};
                TransactedFile::AddressType freeNodeOffset{0};

                /// \brief
                /// Size of header on disk.
                static constexpr std::size_t SIZE =
                    UI32_SIZE +     // magic
                    UI32_SIZE +     // entriesPerNode
                    UI32_SIZE +     // nodesPerPage
                    TransactedFile::AddressTypeSize +  // rootOffset
                    TransactedFile::AddressTypeSize;   // freeNodeOffset
            } header;
            std::size_t nodeBlockSize;
            /// \brief
            /// An instance of \see{SlabAllocatorImpl} to allocate \see{Node}s.
            SlabAllocatorImpl::SharedPtr nodeAllocator;
            /// \struct TransactedFileBTreeAllocatorBTree::Node TransactedFileBTreeAllocatorBTree.h
            /// thekogans/util/TransactedFileBTreeAllocatorBTree.h
            ///
            /// \brief
            /// BTree nodes store sorted keys and pointers to children nodes.
            struct Node : public TransactedFile::Object {
                /// \brief
                /// Object is a \see{Serializable}.
                THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (Node)

                /// \brief
                TransactedFileBTreeAllocatorBTree *btree;
                /// \brief
                /// Count of entries.
                ui32 count{0};
                /// \brief
                /// Left most child node offset.
                TransactedFile::AddressType leftOffset{0};
                /// \brief
                /// Left most child node.
                Node *left{nullptr};
                /// \struct BTree::Node::Entry BTree.h thekogans/util/BTree.h
                ///
                /// \brief
                /// Node entries contain keys and right (grater then) children.
                struct Entry {
                    /// \brief
                    /// Entry key.
                    Key key{0, 0};
                    /// \brief
                    /// Right child node offset.
                    TransactedFile::AddressType rightOffset{0};
                    /// \brief
                    /// Right child node.
                    Node *right{nullptr};
                } *entries;

                /// \brief
                /// ctor.
                /// \param[in] file \see{TransactedFile} where the Node resides.
                /// \param[in] offset Node offset.
                /// \param[in] btree_.
                Node (TransactedFileBTreeAllocatorBTree *btree_ = nullptr);
                /// \brief
                /// dtor.
                virtual ~Node ();

                static std::size_t BlockSize (std::size_t entriesPerNode);
                /// \brief
                /// Given the number of entries, return the node size in bytes.
                /// \param[in] entriesPerNode Entries per node.
                /// \return Size of node in memory.
                static std::size_t Size (std::size_t entriesPerNode);
                /// \brief
                /// Allocate a node.
                /// \param[in] file \see{TransactedFile} where the Node resides.
                /// \param[in] offset Node offset.
                /// \param[in] btree
                /// \return New node.
                static Node *Alloc (
                    TransactedFileBTreeAllocatorBTree *btree,
                    TransactedFile *file,
                    TransactedFile::AddressType offset);

                /// \brief
                /// Return the child at the given index.
                /// \param[in] index Index of child to retrieve
                /// (0 == left, !0 == entries[index - 1].right).
                /// \return Child node at the given index. nullptr if no child at that index exists.
                Node *GetChild (ui32 index);
                /// \brief
                /// Search for a given key.
                /// \param[in] key \see{Key} to search for.
                /// \param[out] index If found will contain the index of the key.
                /// If not found will contain the index of the closest larger key.
                /// \return true == found the key.
                bool Find (
                    const Key &key,
                    ui32 &index) const;
                /// \brief
                /// Try to recursively insert the given entry.
                /// \param[in] entry \see{Entry} to insert.
                /// \return true == entry inserted. false == the entire sub-tree
                /// rooted at this node is full. Time to split the node.
                bool Insert (Entry &entry);
                /// \brief
                /// Try to recursively delete the given key.
                /// \param[in] key \see{Key} whose entry we want to delete.
                /// \return true == entry was deleted. false == key not found.
                bool Remove (const Key &key);
                /// \brief
                /// Maintain BTree structure.
                void RestoreBalance (ui32 index);
                /// \brief
                /// Maintain BTree structure.
                void RotateRight (
                    ui32 index,
                    Node *left,
                    Node *right);
                /// \brief
                /// Maintain BTree structure.
                void RotateLeft (
                    ui32 index,
                    Node *left,
                    Node *right);
                /// \brief
                /// Maintain BTree structure.
                void Merge (
                    ui32 index,
                    Node *left,
                    Node *right);
                /// \brief
                /// Split the node in the middle (splitIndex = btree->header.entriesPerNode / 2).
                /// \param[out] node Node that will receive entries >= splitIndex.
                void Split (Node *node);
                /// \brief
                /// Concatenate the given node's entries to this one.
                /// \param[in] node Node whose entries are to be concatenated.
                /// The empty node is deleted after.
                void Concatenate (Node *node);
                /// \brief
                /// Concatenate the given entry.
                /// \param[in] entry to concatenate.
                inline void Concatenate (const Entry &entry) {
                    InsertEntry (entry, count);
                }
                /// \brief
                /// Insert the given entry at the given index.
                /// \param[in] entry \see{Entry} to insert.
                /// \param[in] index Index to insert at.
                void InsertEntry (
                    const Entry &entry,
                    ui32 index);
                /// \brief
                /// Remove the entry at the given index.
                /// \param[in] index Index of entry to remove.
                void RemoveEntry (ui32 index);
                /// \brief
                /// Return true if the node is empty.
                /// \return true == node is empty.
                inline bool IsEmpty () const {
                    return count == 0;
                }
                /// \brief
                /// Return true if the node is full.
                /// \return true == node is full.
                inline bool IsFull () const {
                    return count == btree->header.entriesPerNode;
                }
                /// \brief
                /// Return true if less than half the nodes entries are occupied.
                /// \return true if less than half the nodes entries are occupied.
                inline bool IsPoor () const {
                    return count < btree->header.entriesPerNode / 2;
                }
                /// \brief
                /// Return true if more than half the nodes entries are occupied.
                /// \return true if more than half the nodes entries are occupied.
                inline bool IsPlentiful () const {
                    return count > btree->header.entriesPerNode / 2;
                }

                /// \brief
                /// Clear the cache.
                void Reset ();

                // RefCounted
                /// \brief
                /// Undo what \see{Alloc} did.
                virtual void Harakiri () override;

                // Serializable
                /// \brief
                /// Return the node size.
                /// \return btree.allocator.btreeNodeFileSize.
                virtual std::size_t Size (Serializer &serializer) noexcept override {
                    return BlockSize (btree->header.entriesPerNode);
                }
                /// \brief
                /// Read the node.
                /// \param[in] serializer \see{Serializer} to read the node from.
                virtual void Read (Serializer &serializer) override;
                /// \brief
                /// Write the node.
                /// \param[in] serializer \see{Serializer} to write the node to.
                virtual void Write (Serializer &serializer) override;

                // Object
                /// \brief
                static void FreeObject (
                    TransactedFile *file,
                    TransactedFile::AddressType offset);
                static void FreeNode (
                    TransactedFile *file,
                    TransactedFile::AddressType offset);

                virtual void AllocBlock () override;

                virtual void SetDirty () override;
                virtual void GetBlockMap (
                    BlockMap &allocatedBlockMap,
                    BlockMap &referencedBlockMap) override;

                /// \brief
                /// Node is neither copy or move constructable, nor assignable.
                THEKOGANS_UTIL_DISALLOW_COPY_MOVE_AND_ASSIGN (Node)
            } *root{nullptr};

            /// \brief
            /// ctor.
            /// \param[in] file \see{TransactedFile} to which this btree belongs.
            /// \param[in] offset \see{Header} offset.
            /// \param[in] entriesPerNode If we're creating the heap, contains entries per
            /// \see{Node}. If we're reading an existing heap, this value will come from the
            /// \see{Header}.
            TransactedFileBTreeAllocatorBTree (
                TransactedFileBTreeAllocator *allocator_ = nullptr,
                std::size_t entriesPerNode = DEFAULT_ENTRIES_PER_NODE,
                std::size_t nodesPerPage = DEFAULT_NODES_PER_PAGE) :
                allocator (allocator_),
                header{(ui32)entriesPerNode, (ui32)nodesPerPage},
                nodeBlockSize (Node::Size (entriesPerNode)) {}
            /// \brief
            /// dtor.
            virtual ~TransactedFileBTreeAllocatorBTree ();

            /// \brief
            /// Find the given key in the btree.
            /// \param[in] key Key to find.
            /// \return If found the given key will be returned.
            /// If not found, return the nearest larger key.
            Key Find (const Key &key);
            /// \brief
            /// Add the given key to the btree.
            /// \param[in] key Key to add.
            /// NOTE: Duplicate keys are ignored.
            void Insert (const Key &key);
            /// \brief
            /// Delete the given key from the btree.
            /// \param[in] key Key whose entry to delete.
            /// \return true == entry deleted. false == entry not found.
            bool Remove (const Key &key);

            struct _LIB_THEKOGANS_UTIL_DECL Iterator {
            protected:
                /// \brief
                /// Alias for std::pair<Node *, ui32>.
                using NodeIndex = std::pair<Node *, ui32>;
                /// \brief
                /// Stack of parents allowing us to navigate the tree.
                /// The nodes store no parent pointers. They would be
                /// a nightmare to maintain.
                std::vector<NodeIndex> parents;
                /// \brief
                /// Current node we're iterating over.
                NodeIndex node{nullptr, 0};
                /// \brief
                /// Flag indicating the iterator is done and will not
                /// return true from Next again. It is only set in \see{TransactedFileBTree::FindFirst}
                /// and \see{Next} below and only after it made sure that it properly
                /// initialized the iterator.
                bool finished{true};

            public:
                /// \brief
                /// Return true if the iterator is finished.
                /// \return true == the iterator is finished.
                inline bool IsFinished () const {
                    return finished;
                }

                /// \brief
                /// Step to the next entry in the range.
                /// \return true == Iterator is now pointing at the next entry.
                /// Use GetKey and GetValue to examine it's contents.
                /// false == the iterator is finished through the range or the
                /// range was empty to begin with.
                bool Next ();

                /// \brief
                /// If we're not finished, return the key associated with the current entry.
                /// \return Key associated with the current entry.
                Key GetKey () const;

            private:
                /// \brief
                /// Clear the internal state and reset the iterator.
                /// Used by \see{TransactedFileBTree} to manage passed in iterators.
                void Clear ();
                /// \brief
                /// Reset the iterator to the given \see{Node::Entry}.
                /// Used by \see{TransactedFileBTree} to manage passed in iterators.
                /// \param[in] node_ \see{Node}.
                /// \param[in] index Node entry index.
                void Reset (
                    Node *node_,
                    ui32 index);

                /// \brief
                /// TransactedFileBTreeAllocatorBTree is the only one trusted to access sensitive protected data.
                friend struct TransactedFileBTreeAllocatorBTree;
            };
            bool FindFirst (Iterator &it) const;

        protected:
            // Serializable
            /// \brief
            /// Our size is \see{Header::SIZE}.
            /// \return \see{Header::SIZE}.
            virtual std::size_t Size (Serializer &serializer) noexcept override {
                return Header::SIZE;
            }
            /// \brief
            /// Read \see{Header::SIZE}.
            /// \param[in] serializer \see{Serializer} to read the header from.
            virtual void Read (Serializer &serializer) override;
            /// \brief
            /// Write \see{Header::SIZE}.
            /// \param[in] serializer \see{Serializer} to write the header to.
            virtual void Write (Serializer &serializer) override;

            // TransactedFile::Object
            /// \brief
            /// Free \see{Header} block using \see{TransactedFileBTreeAllocator::FreeBTreeNode}.
            /// Also free the \see{Node} hierarchy @root.
            static void FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset);

            virtual bool IsDirty () override {
                return GetOffset () == 0 || root == nullptr || header.rootOffset != root->GetOffset ();
            }
            virtual void Init (
                TransactedFile *file,
                TransactedFile::AddressType offset) override;

            virtual void AllocBlock () override {
                if (IsDirty ()) {
                    Object::AllocBlock ();
                }
            }
            virtual void Flush () override {
                if (IsDirty ()) {
                    Object::Flush ();
                }
            }
            virtual void Reload () override {
                if (IsDirty ()) {
                    Object::Reload ();
                }
            }

            virtual void GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) override;

            virtual void OnTransactedFileObjectAllocBlock (Object::SharedPtr /*object*/) noexcept override {
                SetDirty ();
            }

            using Producer<TransactedFile::ObjectEvents>::GetSubscribers;
            using Producer<SerializableEvents>::GetSubscribers;
            using Producer<TransactedFileTransactionEvents>::GetSubscribers;

            using Producer<TransactedFile::ObjectEvents>::OnNewSubscriber;
            using Producer<SerializableEvents>::OnNewSubscriber;
            using Producer<TransactedFileTransactionEvents>::OnNewSubscriber;

            virtual std::size_t GetSubscribers (
                    std::vector<Producer<TransactedFileTransactionEvents>::SubscriberInfo> &subscribers_,
                    bool unsubscribe = false) override {
                std::size_t count = 0;
                if (file->GetTransactionPhase () != TransactedFile::Transaction::PHASE_ABORT || !IsDirty ()) {
                    count = Producer<TransactedFileTransactionEvents>::GetSubscribers (subscribers_, unsubscribe);
                }
                else {
                    Producer<TransactedFileTransactionEvents>::Unsubscribe ();
                }
                return count;
            }

            virtual void OnNewSubscriber (
                    Subscriber<TransactedFileTransactionEvents> & /*subscriber*/,
                    Producer<TransactedFileTransactionEvents>::EventDeliveryPolicy::SharedPtr /*eventDeliveryPolicy*/) override {
                SetDirty ();
            }

            /// \brief
            /// BTree is neither copy or move constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_MOVE_AND_ASSIGN (TransactedFileBTreeAllocatorBTree)
        };

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_TransactedFileBTreeAllocatorBTree_h)
