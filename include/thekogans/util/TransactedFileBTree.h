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

#if !defined (__thekogans_util_TransactedFileBTree_h)
#define __thekogans_util_TransactedFileBTree_h

#include <string>
#include <vector>
#include "thekogans/util/Config.h"
#include "thekogans/util/Types.h"
#include "thekogans/util/RWLock.h"
#include "thekogans/util/SpinRWLock.h"
#include "thekogans/util/RWLockGuard.h"
#include "thekogans/util/Serializable.h"
#include "thekogans/util/Cloneable.h"
#include "thekogans/util/ToStringConvertible.h"
#include "thekogans/util/Serializer.h"
#include "thekogans/util/SlabAllocatorImpl.h"
#include "thekogans/util/TransactedFile.h"

namespace thekogans {
    namespace util {

        /// \struct TransactedFileBTree TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
        ///
        /// \brief
        /// A TransactedFileBTree is a \see{TransactedFile::Object}. It's an ordered, associative
        /// container capable of storing practically any key/value type. It's attributes are that
        /// all searches, insertions and deletions take O(H) where H is the height of the tree.
        /// These are TransactedFileBTree's bigest strengths. One of it's biggest weaknesses is
        /// the fact that iterators don't survive modifications (Insert/Remove). This is why I
        /// provide a forward iterator only. Use it to step through a range of nodes collecting
        /// their data. See an example provided with \see{TransactedFileBTree::Iterator}.
        /// TransactedFileBTree uses the full power of \see{DynamicCreatable} and \see{Serializable}
        /// for it's key and value. That means that key can be practically any random size object
        /// (as long as it derives from \see{TransactedFileBTree::Key} and implements the interface).
        /// And value can be any \see{Serializable} derived type.
        struct _LIB_THEKOGANS_UTIL_DECL TransactedFileBTree :
                public TransactedFile::Object,
                public Subscriber<TransactedFile::ObjectEvents>,
                public Producer<TransactedFileTransactionEvents> {
            /// \brief
            /// TransactedFileBTree is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (TransactedFileBTree)

            /// \struct TransactedFileBTree::Key TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
            ///
            /// \brief
            /// Key adds order to the \see{Serializable}.
            struct _LIB_THEKOGANS_UTIL_DECL Key :
                    public virtual Serializable,
                    public Cloneable,
                    public ToStringConvertible {
                /// \brief
                /// Key is a \see{util::DynamicCreatable} abstract base.
                THEKOGANS_UTIL_DECLARE_DYNAMIC_CREATABLE_ABSTRACT_BASE (Key)

            #if defined (THEKOGANS_UTIL_TYPE_Static)
                /// \brief
                /// Because Key uses dynamic initialization, when using
                /// it in static builds call this method to have the Key
                /// explicitly include all internal key types. Without
                /// calling this api, the only keys that will be available
                /// to your application are the ones you explicitly link to.
                static void StaticInit ();
            #endif // defined (THEKOGANS_UTIL_TYPE_Static)

                /// \brief
                /// Used to find keys with matching prefixs.
                /// NOTE: This represents the prefix.
                /// \param[in] key Key whose prefix to compare against.
                /// \return -1 == this is < key, 0 == this == key, 1 == this is greater than key.
                virtual i32 PrefixCompare (const Key &key) const = 0;
                /// \brief
                /// Used to order keys.
                /// \param[in] key Key to compare against.
                /// \return -1 == this is < key, 0 == this == key, 1 == this is greater than key.
                virtual i32 Compare (const Key &key) const = 0;
            };

            /// \brief
            /// Forward declaration of \see{Node} needed by \see{Iterator}.
            struct Node;

            /// \struct TransactedFileBTree::Iterator TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
            ///
            /// \brief
            /// Iterator implements a forward cursor over a range of btree entries.
            /// Call \see{FindFirst} below with a reference to an iterator and then
            /// use it to move forward through the range of entries. The range can either
            /// be based on a prefix or the entire tree. Since Iterator is unidirectional
            /// (forward only), there's no backing up (the code complexity is just not
            /// worth the added benefit). You get one shot through the range. This
            /// design also means that you cannot know, a priori, how many entries
            /// are in the range. You need to step through it to count them up.
            /// WARNING: \see{FindFirst} will return a live iterator pointing in to the
            /// actual data in the btree (not a copy). The nature of TransactedFileBTrees is such that
            /// almost any modification to its structure invalidates iterators currently
            /// in existance. This means that you CAN'T (or at least shouldn't) write
            /// code like this:
            ///
            /// Deleting a range of nodes:
            ///
            /// Ex:
            ///
            /// \code{.cpp}
            /// // WARNING: This is wrong! DON'T do this. It can lead
            /// // to very hard to track down crashes as the posibility
            /// // of a crash is completely dependent on the state of
            /// // the TransactedFileBTree.
            /// Iterator it (some prefix);
            /// for (btree.FindFirst (it); !it.IsFinished (); it.Next ()) {
            ///     btree.Remove (*it.GetKey ());
            /// }
            /// \endcode
            ///
            /// Instead you must write it like this:
            ///
            /// Ex:
            ///
            /// \code{.cpp}
            /// // This is the right way.
            /// std::vector<Key::SharedPtr> keys;
            /// Iterator it (some prefix);
            /// for (btree.FindFirst (it); !it.IsFinished (); it.Next ()) {
            ///     keys.push_back (it.GetKey ());
            /// }
            /// for (std::size_t i = 0, count = keys.size (); i < count; ++i) {
            ///     btree.Remove (*keys[i]);
            /// }
            /// \endcode
            struct _LIB_THEKOGANS_UTIL_DECL Iterator {
            protected:
                /// \brief
                /// Prefix to iterate over (nullptr == entire tree).
                Key::SharedPtr prefix;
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
                NodeIndex node;
                /// \brief
                /// Flag indicating the iterator is done and will not
                /// return true from Next again. It is only set in \see{TransactedFileBTree::FindFirst}
                /// and \see{Next} below and only after it made sure that it properly
                /// initialized the iterator.
                bool finished;

            public:
                /// \brief
                /// ctor.
                /// \param[in] prefix_ Prefix to iterate over (nullptr == entire tree).
                Iterator (Key::SharedPtr prefix_ = nullptr) :
                    prefix (prefix_),
                    node (nullptr, 0),
                    finished (true) {}

                /// \brief
                /// Return true if the iterator is finished.
                /// \return true == the iterator is finished.
                inline bool IsFinished () const {
                    return finished;
                }

                Iterator (Iterator &&) noexcept = default;
                Iterator &operator = (Iterator &&) noexcept = default;

                /// \brief
                /// Step to the next entry in the range.
                /// \return true == Iterator is now pointing at the next entry.
                /// Use GetKey and GetValue to examine it's contents.
                /// false == the iterator is finished through the range or the
                /// range was empty to begin with.
                bool Next (bool ignorePrefix = false);
                bool Prev (bool ignorePrefix = false);

                inline Iterator &operator ++ () {
                    Next (true);
                    return *this;
                }
                inline Iterator &operator -- () {
                    Prev (true);
                    return *this;
                }

                inline bool operator == (const Iterator &other) const {
                    if (finished && other.finished) {
                        return true;
                    }
                    if (finished != other.finished) {
                        return false;
                    }
                    return node == other.node; // same Node * and same entry index!
                }
                inline bool operator != (const Iterator &other) const {
                    return !(*this == other);
                }

                /// \brief
                /// If we're not finished, return the key associated with the current entry.
                /// \return Key associated with the current entry.
                Key::SharedPtr GetKey () const;
                /// \brief
                /// If we're not finished, return the value associated with the current entry.
                /// \return Value associated with the current entry.
                Serializable::SharedPtr GetValue () const;

            private:
                /// \brief
                /// Clear the internal state and reset the iterator.
                /// Used by \see{TransactedFileBTree} to manage passed in iterators.
                void Clear ();

                /// \brief
                /// TransactedFileBTree is the only one trusted to access sensitive protected data.
                friend struct TransactedFileBTree;
            };

            /// \struct TransactedFileBTree::Header TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
            ///
            /// \brief
            /// Header contains global btree info.
            struct Header {
                /// \brief
                /// Key type.
                SerializableHeader keyContext;
                /// \brief
                /// Value type.
                SerializableHeader valueContext;
                /// \brief
                /// Values can be stored as an aggregated \see{Serializable} array
                /// or as references to \see{TransactedFile::Object}.
                static const ui32 FLAGS_VALUE_IS_OBJECT = 1;
                /// \brief
                /// Combination of the above flags.
                Flags32 flags;
                /// \brief
                /// Entries per node.
                ui32 entriesPerNode;
                /// \brief
                /// Root node offset.
                TransactedFile::OffsetType rootOffset;

                /// \brief
                /// ctor.
                /// \param[in] keyContext_ \see{DynamicCreatable} type.
                /// \param[in] valueContext_ \see{DynamicCreatable} type.
                /// \param[in] entriesPerNode_ Entries per node.
                Header (
                    const SerializableHeader &keyContext_ = SerializableHeader (),
                    const SerializableHeader &valueContext_ = SerializableHeader (),
                    ui32 flags_ = 0,
                    ui32 entriesPerNode_ = DEFAULT_ENTRIES_PER_NODE) :
                    keyContext (keyContext_),
                    valueContext (valueContext_),
                    flags (flags_),
                    entriesPerNode (entriesPerNode_),
                    rootOffset (0) {}

                /// \brief
                /// Return true if values are stored as objects (\see{TransactedFile::Object}).
                /// \return true == values are stored as objects (\see{TransactedFile::Object}).
                inline bool IsValueIsObject () const {
                    return flags.Test (FLAGS_VALUE_IS_OBJECT);
                }

                /// \brief
                /// Return the serialized size of the header.
                std::size_t Size (Serializer &serializer) const;
            } header;
            /// \brief
            /// Key and Value types are cast in stone (in the ctor).
            /// Since we're going to be creating a lot of keys and values
            /// (every \see{Node::Entry} of every \see{Node}), we can save
            /// a ton on \see{DynamicCreatable::CreateType} by caching their
            /// factories and calling them directly when needed.
            DynamicCreatable::FactoryType keyFactory;
            /// \brief
            /// See comment for keyFactory.
            DynamicCreatable::FactoryType valueFactory;
            /// \brief
            /// An instance of \see{SlabAllocatorImpl} to allocate \see{Node}s.
            SlabAllocatorImpl::SharedPtr nodeAllocator;
            /// \struct TransactedFileBTree::Node TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
            ///
            /// \brief
            /// TransactedFileBTree nodes store sorted key/value pairs and pointers to children nodes.
            struct Node :
                    public TransactedFile::Object,
                    public Subscriber<SerializableEvents>,
                    public Subscriber<TransactedFile::ObjectEvents> {
                THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (Node)

                /// \brief
                /// TransactedFileBTree to which this node belongs.
                TransactedFileBTree *btree;
                /// \brief
                /// Count of entries.
                ui32 count{0};
                /// \brief
                /// Left most child node block offset.
                TransactedFile::OffsetType leftOffset{0};
                /// \brief
                /// Left most child node.
                Node *left{nullptr};
                /// \struct TransactedFileBTree::Node::Entry TransactedFileBTree.h thekogans/util/TransactedFileBTree.h
                ///
                /// \brief
                /// Node entries contain keys, values and right (grater then) children.
                struct Entry {
                    /// \brief
                    /// Entry key.
                    Key *key{nullptr};
                    /// \brief
                    /// Value address.
                    TransactedFile::Object::Address valueAddress{0};
                    /// \brief
                    /// \see{Serializable} encapsulating the value.
                    Serializable *value{nullptr};
                    /// \brief
                    /// Right child node block offset.
                    TransactedFile::OffsetType rightOffset{0};
                    /// \brief
                    /// Right child node.
                    Node *right{nullptr};

                    void Unsubscribe (
                        Node *node,
                        bool valueIsObject,
                        bool unsubscribeRight = true);
                    void Subscribe (
                        Node *node,
                        bool valueIsObject,
                        bool subscribeRight = true);
                    void Destroy (
                        Node *node,
                        bool valueIsObject);
                    void Reset (
                        Node *node,
                        bool valueIsObject,
                        bool resetRight = true);
                } *entries;

                /// \brief
                /// ctor.
                /// \param[in] btree_ TransactedFileBTree to which this node belongs.
                /// \param[in] offset Node offset on disk.
                Node (TransactedFileBTree *btree_ = nullptr);
                /// \brief
                /// dtor.
                virtual ~Node ();

                /// \brief
                /// Given the number of entries, return the node size in bytes.
                /// \param[in] entriesPerNode Entries per node.
                /// \return Size of node in memory.
                static std::size_t Size (std::size_t entriesPerNode) noexcept;
                static std::size_t SlotsPerPage (std::size_t entriesPerNode) noexcept;
                static std::size_t TLCSize (std::size_t entriesPerNode) noexcept;
                /// \brief
                /// Allocate a node.
                /// \param[in] btree TransactedFileBTree to which this node belongs.
                /// \param[in] offset Node offset on disk.
                static Node *Alloc (
                    TransactedFileBTree *btree,
                    TransactedFile *file,
                    TransactedFile::OffsetType offset);

                /// \brief
                /// Return key at entry index.
                /// \return \see{Key} at entry index.
                Key::SharedPtr GetKey (ui32 index);
                /// \brief
                /// Return value at entry index.
                /// \return Value at entry index.
                Serializable::SharedPtr GetValue (ui32 index);
                /// \brief
                /// Return the left child of an entry at the given index.
                /// NOTE: If you need the very last (right) child, call
                /// GetChild (node->count). If you find yourself with an entry
                /// index and you need its right child, call GetChild (index + 1).
                /// \param[in] index Index of entry whose left child to retrieve
                /// (0 == left, !0 == entries[index - 1].right).
                /// \return Left child node at the given index. nullptr if no child
                /// at that index exists.
                Node *GetChild (ui32 index);
                /// \brief
                /// Just like Find but begins at whatever the index was set to at call
                /// time. You should never need to call this method directly. The driver
                /// which starts the whole process is FindFirstPrefix and it will do the
                /// right thing. But if you ever find yourself callling this method directly
                /// don't forget to initialize index prior to call.
                /// \param[in] prefix Prefix to find.
                /// \param[in,out] index On entry contains the last index of entry
                /// to search. On successful return will contain the index of the matching
                /// entry.
                /// \return true == found the prefix.
                bool PrefixFind (
                    const Key &prefix,
                    ui32 &index) const;
                /// \brief
                /// Used by \see{TransactedFileBTree::FindFirst} to locate the start of the prefix.
                /// Due to the nature of binary search, \see{PrefixFind} can return
                /// true with a prefix found in the middle of the range. This method
                /// keeps reducing the search space (using \see{PrefixFind}) to locate
                /// the start of the range.
                /// \param[in] prefix Prefix to find.
                /// \param[out] index On true return, contains the index of the first
                /// entry in the node that matches the given prefix.
                /// \return true == found the prefix and it's the first occurence.
                bool FindFirstPrefix (
                    const Key &prefix,
                    ui32 &index) const;
                bool FindLastPrefix (
                    const Key &prefix,
                    ui32 &index) const;
                /// \brief
                /// Search for a given key.
                /// \param[in] key \see{Key} to search for.
                /// \param[out] index If found will contain the index of the key.
                /// If not found will contain the index of the closest larger key.
                /// \return true == found the key.
                bool Find (
                    const Key &key,
                    ui32 &index) const;
                bool FindUpperBound (
                    const Key &prefix,
                    ui32 &index) const;
                bool FindLowerBound (
                    const Key &prefix,
                    ui32 &index) const;

                /// \enum
                /// Insert return codes.
                enum InsertResult {
                    /// \brief
                    /// Entry was inserted.
                    Inserted,
                    /// \brief
                    /// Entry is a duplicate.
                    Duplicate,
                    /// \brief
                    /// Node is full.
                    Overflow
                };
                /// \brief
                /// Try to recursively insert the given entry.
                /// \param[in] entry \see{Entry} to insert.
                /// \param[out] it Iterator to update with the inserted entry.
                /// \return true == entry inserted. false == the entire sub-tree
                /// rooted at this node is full. Time to split the node.
                InsertResult Insert (
                    Entry &entry,
                    bool replaceValueIfDuplicate);
                /// \brief
                /// Try to recursively delete the given key.
                /// \param[in] key \see{Key} whose entry we want to delete.
                /// \return true == entry was deleted. false == key not found.
                bool Remove (const Key &key);
                /// \brief
                /// The algorithm checks the left and right children @index for
                /// conformity and performs necessary adjustments to maintain the
                /// TransactedFileBTree structure. If one of the children is poor an entry is
                /// rotated in to it from the other child. If they are both poor,
                /// the algorithm merges the two children in to one.
                /// \param[in] index Index of entry whos left and right child to check.
                void RestoreBalance (ui32 index);
                /// \brief
                /// Called by RestoreBalance to rotate an \see{Entry} from left
                /// child to right child.
                /// \param[in] index Index of \see{Entry}.
                /// \param[in] left Left child.
                /// \param[in] right Right child.
                void RotateRight (
                    ui32 index,
                    Node *left,
                    Node *right);
                /// \brief
                /// Called by RestoreBalance to rotate an \see{Entry} from right
                /// child to left child.
                /// \param[in] index Index of \see{Entry}.
                /// \param[in] left Left child.
                /// \param[in] right Right child.
                void RotateLeft (
                    ui32 index,
                    Node *left,
                    Node *right);
                /// \brief
                /// Called by RestoreBalance to merge two poor nodes in to one.
                /// \param[in] index Index of the \see{Entry} whos left
                /// and right children to merge.
                /// \param[in] left \see{Entry} left child.
                /// \param[in] right \see{Entry} right child.
                /// NOTE: The algorithm merges the entries from right
                /// together with entry @index in to the left child.
                /// Right is deleted after.
                void Merge (
                    ui32 index,
                    Node *left,
                    Node *right);
                void SetLeft (
                    Node *child,
                    TransactedFile::OffsetType offset);
                void SetEntry (
                    ui32 index,
                    const Entry &entry);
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
                void MoveEntries (
                    Node *src,
                    ui32 srcIndex,
                    ui32 dstIndex,
                    ui32 moveCount);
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
                /// Undo what Alloc does.
                virtual void Harakiri () override;

                // Serializable
                /// \brief
                /// Return the node size on disk.
                /// \return Node size.
                virtual std::size_t Size (Serializer &serializer) noexcept override;
                /// \brief
                /// Read the node from the given serializer.
                /// \param[in] serializer \see{Serializer} to read the node from.
                virtual void Read (Serializer &serializer) override;
                /// \brief
                /// Write the node to the given serializer.
                /// \param[in] serializer \see{Serializer} to write the node to.
                virtual void Write (Serializer &serializer) override;

                // TransactedFile::Object
                /// \brief
                /// Delete the node.
                /// \param[in] file \see{TransactedFile} to which the node belongs.
                /// \param[in] offset Node offset.
                static void FreeObject (
                    TransactedFile *file,
                    TransactedFile::OffsetType offset);

                virtual void SetDirty () override;
                virtual void GetBlockMap (
                    BlockMap &allocatedBlockMap,
                    BlockMap &referencedBlockMap) override;

                // SerializableEvents
                virtual void OnSerializableDirty (Serializable::SharedPtr /*serializable*/) noexcept override {
                    if (!btree->header.IsValueIsObject ()) {
                        SetDirty ();
                    }
                }

                // TransactedFile::ObjectEvents
                /// \brief
                /// Value allocated it's block.
                /// \param[in] value \see{TransactedFile::Object} that allocoated it's head block.
                virtual void OnTransactedFileObjectAllocBlock (
                        TransactedFile::Object::SharedPtr /*object*/) noexcept override {
                    SetDirty ();
                }
            } *root{nullptr};
            SpinRWLock rwLock;

            /// \brief
            /// Default number of entries per node.
            /// NOTE: This is a tunable parameter that should be used
            /// during system integration to provide the best performance
            /// for your needs. Once the heap is created though, this
            /// value is set in stone and the only way to change it is
            /// to delete the file and try again.
            static constexpr std::size_t DEFAULT_ENTRIES_PER_NODE = 256;

            /// \brief
            /// ctor.
            /// \param[in] file \see{TransactedFile} where the btree resides.
            /// \param[in] offset \see{TransactedFile} offset of the \see{Header} block.
            /// \param[in] keyContext \see{DynamicCreatable} key type.
            /// \param[in] valueContext \see{DynamicCreatable} value type. If empty,
            /// will store any type derived from \see{TransactedFile::Object}.
            /// \param[in] valueIsObject true == Values are stored as seperate objects
            /// (\see{TransactedFile::Object}). false == objects are stored
            /// in one contiguous array.
            /// \param[in] entriesPerNode If we're creating the btree, contains entries per
            /// \see{Node}. If we're reading an existing btree, this value will come from the
            /// \see{Header}.
            /// \param[in] allocator This is the \see{Allocator} used to allocate pages
            /// for the \see{SlabAllocatorImpl}. As with the previous parameter, the same
            /// advice aplies.
            /// PRO TIP: If you're interested in creating 'secure' TransactedFileBTrees, pass
            /// \see{thekogans::util::SecureAllocator}::Instance () for allocator.
            /// Keep in mind, secure pages are a scarce resource and should NOT be
            /// used like main application memory. But for small enough trees
            /// containing sensitive data like keys or other personal info, they
            /// might be just the ticket. You will probably need to call;
            /// \see{thekogans::util::SecureAllocator::ReservePages}.
            TransactedFileBTree (
                const SerializableHeader &keyContext = SerializableHeader (),
                const SerializableHeader &valueContext = SerializableHeader (),
                bool valueIsObject = false,
                std::size_t entriesPerNode = DEFAULT_ENTRIES_PER_NODE);
            /// \brief
            /// dtor.
            virtual ~TransactedFileBTree ();

            /// \brief
            /// Search for the given key in the btree.
            /// \param[in] key \see{Key} to search for.
            /// \return true == found.
            Serializable::SharedPtr Find (const Key &key);
            /// \brief
            /// Insert the given key in to the btree.
            /// \param[in] key Key to insert.
            /// \param[in] value Value associated with the given key.
            /// \return true == added. false == duplicate. If false, return
            /// the current entry in it.
            bool Insert (
                Key::SharedPtr key,
                Serializable::SharedPtr value);
            bool InsertOrReplace (
                Key::SharedPtr key,
                Serializable::SharedPtr value);
            /// \brief
            /// Delete the given key from the btree.
            /// \param[in] key Key to delete.
            /// \return true == entry deleted. false == entry not found.
            bool Remove (const Key &key);

            /// \brief
            /// Reset the iterator to point to the first occurence of it.prefix.
            /// If the prefix is a nullptr, point to the smallest entry (smallest
            /// as returned by \see{Key::Compare}, which could actually be the largest
            /// if the tree is in descending  order).
            /// IMPORTANT: It's practically imposible to deduce that an iterator
            /// has been invalidated by Insert/Delete. To maintain the btree structure
            /// the rotations and merges may delete some nodes while moving others.
            /// It is therefore important that any iterator be created, used quickly,
            /// and discarded.
            /// \param[in,out] it Iterator to reset.
            /// \return true == The iterator is pointing to the first occurance of
            /// it.prefix (or smallest element if it.prefix == nullptr). false == the
            /// iterator is empty.
            Iterator FindFirst (Key::SharedPtr prefix = nullptr);
            Iterator FindLast (Key::SharedPtr prefix = nullptr);

            Iterator LowerBound (Key::SharedPtr prefix);
            Iterator UpperBound (Key::SharedPtr prefix);

            inline Iterator Begin () {
                return FindFirst ();
            }
            inline Iterator RBegin () {
                return FindLast ();
            }
            inline Iterator End () {
                return Iterator (); // finished == true
            }

            // Forward scan over [firstPrefix, lastPrefix) (or full tree when both are nullptr):
            // Acquires `first` and `last` once, steps `batchSize` entries per lock acquisition,
            // releases the lock while invoking `callback(key, value)`, and resumes directly from `first`.
            template<typename Callback>
            void ForEach (
                    TransactedFileBTree::Key::SharedPtr firstPrefix,
                    TransactedFileBTree::Key::SharedPtr lastPrefix,
                    Callback &&callback,
                    std::size_t batchSize = 64) {
                THEKOGANS_UTIL_ASSERT (batchSize > 0, "batchSize must be > 0.");
                using Entry = std::pair<TransactedFileBTree::Key::SharedPtr, Serializable::SharedPtr>;
                std::vector<Entry> batch;
                batch.reserve (batchSize);
                TransactedFileBTree::Iterator first = LowerBound (firstPrefix);
                TransactedFileBTree::Iterator last = UpperBound (lastPrefix);
                while (true) {
                    batch.clear ();
                    {
                        RWLockGuard<SpinRWLock> guard (rwLock, true);
                        for (; first != last && batch.size () < batchSize; ++first) {
                            batch.emplace_back (first.GetKey (), first.GetValue ());
                        }
                    }
                    if (batch.empty ()) {
                        break;
                    }
                    for (const auto &[key, value] : batch) {
                        if (!callback (key, value)) {
                            return;
                        }
                    }
                    if (batch.size () < batchSize) {
                        break;
                    }
                }
            }

            // Symmetric reverse scan over `prefix` (or full tree when `prefix == nullptr`):
            template<typename Callback>
            void ForEachReverse (
                    TransactedFileBTree::Key::SharedPtr prefix,
                    Callback &&callback,
                    std::size_t batchSize = 64) {
                THEKOGANS_UTIL_ASSERT (batchSize > 0, "batchSize must be > 0.");
                using Entry = std::pair<TransactedFileBTree::Key::SharedPtr, Serializable::SharedPtr>;
                std::vector<Entry> batch;
                batch.reserve (batchSize);
                TransactedFileBTree::Iterator it = FindLast (prefix);
                while (true) {
                    batch.clear ();
                    {
                        RWLockGuard<SpinRWLock> guard (rwLock, true);
                        for (; !it.IsFinished () && batch.size () < batchSize; it.Prev ()) {
                            batch.emplace_back (it.GetKey (), it.GetValue ());
                        }
                    }
                    if (batch.empty ()) {
                        break;
                    }
                    for (const auto &[key, value] : batch) {
                        if (!callback (key, value)) {
                            return;
                        }
                    }
                    if (batch.size () < batchSize) {
                        break;
                    }
                }
            }

        protected:
            // Serializable
            /// \brief
            /// Return the \see{Header} size.
            /// \return \see{Header} size.
            virtual std::size_t Size (Serializer &serializer) noexcept override {
                return header.Size (serializer);
            }
            /// \brief
            /// Read the \see{Header} from the given serializer.
            /// \param[in] serializer \see{Serializer} to read the \see{Header} from.
            virtual void Read (Serializer &serializer) override;
            /// \brief
            /// Write the \see{Header} to the given serializer.
            /// \param[out] serializer \see{Serializer} to write the \see{Header} to.
            virtual void Write (Serializer &serializer) override;

        public:
            // TransactedFile::Object
            /// \brief
            /// Delete the btree.
            /// \param[in] file \see{TransactedFile} to which the btree belongs.
            /// \param[in] offset Btree offset.
            static void FreeObject (
                TransactedFile *file,
                TransactedFile::OffsetType offset);

            virtual bool IsDirty () override {
                return GetOffset () == 0 || root == nullptr || header.rootOffset != root->GetOffset ();
            }
            virtual void Init (
                TransactedFile *file,
                TransactedFile::OffsetType offset) override;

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

            void AssertSorted (
                Node *node,
                const Key *&prevKey);

            Node::InsertResult InsertHelper (
                Key::SharedPtr key,
                Serializable::SharedPtr value,
                bool replaceValueIfDuplicate);

        protected:
            /// \brief
            /// Needs access to private members.
            friend Serializer &operator << (
                Serializer &serializer,
                const Header &header);
            /// \brief
            /// Needs access to private members.
            friend Serializer &operator >> (
                Serializer &serializer,
                Header &header);

            /// \brief
            /// TransactedFileBTree is neither copy constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_AND_ASSIGN (TransactedFileBTree)
        };

        /// \brief
        /// Implement TransactedFileBTree::Key extraction operators.
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_EXTRACTION_OPERATORS (TransactedFileBTree::Key)

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_TransactedFileBTree_h)
