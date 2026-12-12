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

struct _LIB_THEKOGANS_UTIL_DECL ObjectDepot : public virtual RefCounted {
    THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (ObjectDepot)

    virtual Object::Handle AddObject (Object::SharedPtr /*object*/) = 0;
    virtual Object::SharedPtr GetObject (Object::Handle /*handle*/) = 0;
    virtual ui32 GetObjectReferences (Object::Handle /*handle*/) = 0;
    virtual void AddObjectReference (Object::Handle /*handle*/) = 0;
    virtual void ReleaseObjectReference (Object::Handle /*handle*/) = 0;
    virtual bool IsHandleValid (Object::Handle /*handle*/) = 0;

protected:
    void SetObjectHandle (Object &object, Object::Handle handle) {
        object.handle = handle;
    }
};
