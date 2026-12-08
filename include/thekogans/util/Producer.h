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

#if !defined (__thekogans_util_Producer_h)
#define __thekogans_util_Producer_h

#include <functional>
#include <vector>
#include <unordered_map>
#include "thekogans/util/RefCounted.h"
#include "thekogans/util/SpinLock.h"
#include "thekogans/util/LockGuard.h"
#include "thekogans/util/RunLoop.h"
#include "thekogans/util/JobQueue.h"

namespace thekogans {
    namespace util {

        /// \brief
        /// Forward declaration of \see{Subscriber}.
        template<typename T>
        struct Subscriber;

        /// \struct Producer Producer.h thekogans/util/Producer.h
        ///
        /// \brief
        /// Together with \see{Subscriber}, Producer implements a producer/subscriber pattern.
        /// Here's a simple use case:
        ///
        /// \code{.cpp}
        /// using namespace thekogans;
        ///
        /// struct Events1 {
        ///     virtual ~Events1 () {}
        ///
        ///     virtual void Ping (int count) {}
        /// };
        ///
        /// struct Events2 {
        ///     virtual ~Events2 () {}
        ///
        ///     virtual void Pong () {}
        /// };
        ///
        /// struct Producer :
        ///         public util::RefCountedSingleton<Producer>,
        ///         public util::Producer<Events1>,
        ///         public util::Producer<Events2> {
        ///     void foo () {
        ///         // Do some work.
        ///         ...
        ///         // Emit event.
        ///         util::Producer<Events1>::Produce (
        ///             std::bind (
        ///                 &Events1::Ping,
        ///                 std::placeholders::_1,
        ///                 5));
        ///     }
        ///
        ///     void bar () {
        ///         // Do some work.
        ///         ...
        ///         // Emit event.
        ///         util::Producer<Events2>::Produce (
        ///             std::bind (
        ///                 &Events2::Pong,
        ///                 std::placeholders::_1));
        ///     }
        /// };
        /// \endcode
        template <typename T>
        struct Producer : public virtual RefCounted {
            /// \brief
            /// Declare \see{RefCounted} pointers.
            THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (Producer<T>)

            /// \struct Producer::EventDeliveryPolicy Producer.h thekogans/util/Producer.h
            ///
            /// \brief
            /// An abstract base class encapsulating the mechanism by which events
            /// are delivered to subscribers.
            struct EventDeliveryPolicy : public virtual RefCounted {
                /// \brief
                /// Declare \see{RefCounted} pointers.
                THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (EventDeliveryPolicy)

                /// \brief
                /// Alias for std::function<void (T *)>.
                using Event = std::function<void (T *)>;


                /// \brief
                /// Must be overridden by concrete classes to deliver events using whatever
                /// means are appropriate to them.
                /// \param[in] event Event to deliver.
                /// \param[in] subscriber \see{Subscriber} to whom to deliver the event.
                virtual void DeliverEvent (
                    const Event &event,
                    typename Subscriber<T>::SharedPtr subscriber) = 0;
            };

            /// \struct Producer::ImmediateEventDeliveryPolicy Producer.h thekogans/util/Producer.h
            ///
            /// \brief
            /// Delivers the event immediately to the subscriber.
            struct ImmediateEventDeliveryPolicy : public EventDeliveryPolicy {
                /// \brief
                /// Deliver the given event immediately to the given subscriber.
                /// \param[in] event Event to deliver.
                /// \param[in] subscriber \see{Subscriber} to whom to deliver the event.
                virtual void DeliverEvent (
                        const typename EventDeliveryPolicy::Event &event,
                        typename Subscriber<T>::SharedPtr subscriber) override {
                    event (subscriber.Get ());
                }
            };

            /// \struct Producer::RunLoopEventDeliveryPolicy Producer.h thekogans/util/Producer.h
            ///
            /// \brief
            /// Queue a \see{RunLoop} lambda job that will deliver the given event to the given
            /// subscriber when the job is executed by the run loop.
            struct RunLoopEventDeliveryPolicy : public EventDeliveryPolicy {
                /// \brief
                /// \see{RunLoop} on which to queue the event delivery job.
                RunLoop::SharedPtr runLoop;

                /// \brief
                /// ctor.
                /// \param[in] runLoop_ \see{RunLoop} on which to queue the event delivery job.
                explicit RunLoopEventDeliveryPolicy (RunLoop::SharedPtr runLoop_) :
                    runLoop (runLoop_) {}

                /// \brief
                /// Deliver the given event to the given subscriber by queueing a job
                /// on the contained \see{RunLoop}.
                /// \param[in] event Event to deliver.
                /// \param[in] subscriber \see{Subscriber} to whom to deliver the event.
                virtual void DeliverEvent (
                        const typename EventDeliveryPolicy::Event &event,
                        typename Subscriber<T>::SharedPtr subscriber) override {
                    runLoop->EnqJob (
                        [event, subscriber] (
                                RunLoop::LambdaJob &job,
                                const std::atomic<bool> &done) {
                            if (job.IsRunning (done)) {
                                event (subscriber.Get ());
                            }
                        }
                    );
                }
            };

            /// \struct Producer::JobQueueEventDeliveryPolicy Producer.h thekogans/util/Producer.h
            ///
            /// \brief
            /// Gives each \see{Subscriber} it's own delivery \see{JobQueue}.
            struct JobQueueEventDeliveryPolicy : public RunLoopEventDeliveryPolicy {
                /// \brief
                /// ctor.
                /// \param[in] name \see{JobQueue} name. If set, \see{JobQueue::State::Worker}
                /// threads will be named name-%d.
                /// \param[in] jobExecutionPolicy JobQueue \see{RunLoop::JobExecutionPolicy}.
                /// \param[in] maxPendingJobs Max pending queue jobs.
                /// \param[in] workerCount Max workers to service the queue.
                /// \param[in] workerPriority Worker thread priority.
                /// \param[in] workerAffinity Worker thread processor affinity.
                /// \param[in] workerCallback Called to initialize/uninitialize
                /// the worker thread(s).
                JobQueueEventDeliveryPolicy (
                    const std::string &name = std::string (),
                    RunLoop::JobExecutionPolicy::SharedPtr jobExecutionPolicy =
                        new RunLoop::FIFOJobExecutionPolicy,
                    std::size_t workerCount = 1,
                    i32 workerPriority = THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY,
                    ui32 workerAffinity = THEKOGANS_UTIL_MAX_THREAD_AFFINITY,
                    JobQueue::WorkerCallback *workerCallback = nullptr) :
                    RunLoopEventDeliveryPolicy (
                        new JobQueue (
                            name,
                            jobExecutionPolicy,
                            workerCount,
                            workerPriority,
                            workerAffinity,
                            workerCallback)) {}
            };

            /// \brief
            /// Alias for std::pair<typename Subscriber<T>::WeakPtr,
            /// typename EventDeliveryPolicy::SharedPtr>.
            using SubscriberInfo = std::pair<
                typename Subscriber<T>::WeakPtr,
                typename EventDeliveryPolicy::SharedPtr>;

        private:
            /// \brief
            /// Alias for std::unordered_map<Subscriber<T> *, SubscriberInfo>.
            using Subscribers = std::unordered_map<Subscriber<T> *, SubscriberInfo>;
            /// \brief
            /// Map of registered subscribers.
            Subscribers subscribers;
            /// \brief
            /// Synchronization lock.
            SpinLock spinLock;

        public:
            /// \brief
            /// default ctor.
            Producer () {}
            /// \brief
            /// dtor.
            virtual ~Producer () {
                // We're going out of scope, unsubscribe all subscribers.
                Unsubscribe ();
            }

            /// \brief
            /// Return true if a given subscriber is subscribed to this producer.
            /// \param[in] subscriber \see{Subscriber} to check.
            /// \return true == the given subscriber is subscribed to our events.
            inline bool IsSubscribed (Subscriber<T> &subscriber) {
                LockGuard<SpinLock> guard (spinLock);
                return subscribers.find (&subscriber) != subscribers.end ();
            }

            /// \brief
            /// Called by \see{Subscriber} to add itself to the subscribers map.
            /// \param[in] subscriber \see{Subscriber} to add to the subscribers map.
            /// \param[in] eventDeliveryPolicy \see{EventDeliveryPolicy} by which
            /// events are delivered.
            /// \return true == subscribed, false == already subscribed.
            inline bool Subscribe (
                    Subscriber<T> &subscriber,
                    typename EventDeliveryPolicy::SharedPtr eventDeliveryPolicy =
                        new ImmediateEventDeliveryPolicy) {
                std::pair<typename Subscribers::iterator, bool> result{subscribers.end (), false};
                {
                    LockGuard<SpinLock> guard (spinLock);
                    result = subscribers.insert (
                        typename Subscribers::value_type (
                            &subscriber,
                            SubscriberInfo (
                                typename Subscriber<T>::WeakPtr (&subscriber),
                                eventDeliveryPolicy)));
                    if (!result.second) {
                        // A previous subscriber at this exact heap address expired without
                        // unsubscribing. Replace the stale tombstoned entry!
                        if (result.first->second.first.IsExpired ()) {
                            result.first->second = SubscriberInfo (
                                typename Subscriber<T>::WeakPtr (&subscriber),
                                eventDeliveryPolicy);
                            result.second = true;
                        }
                    }
                }
                if (THEKOGANS_UTIL_LIKELY (result.second)) {
                    OnNewSubscriber (subscriber, eventDeliveryPolicy);
                }
                return result.second;
            }

            /// \brief
            /// Called by \see{Subscriber} to remove itself from the subscribers map.
            /// \param[in] subscriber \see{Subscriber} to remove from the subscribers map.
            /// \return true == unsubscribed, false == was not subscribed.
            inline bool Unsubscribe (Subscriber<T> &subscriber) {
                LockGuard<SpinLock> guard (spinLock);
                return subscribers.erase (&subscriber) == 1;
            }

            /// \brief
            /// Unsubscribe all subscribers.
            inline void Unsubscribe () {
                LockGuard<SpinLock> guard (spinLock);
                subscribers.clear ();
            }

            /// \brief
            /// Return a vector of locked (SharedPtr) subscribers.
            /// \param[out] subscribers_ std::vector of \see{SharedSubscriberInfo} pairs to return.
            /// \param[in] unsubscribe true == unsubscribe all subscribers.
            virtual std::size_t GetSubscribers (
                    std::vector<SubscriberInfo> &subscribers_,
                    bool unsubscribe = false) {
                std::size_t count{0};
                LockGuard<SpinLock> guard (spinLock);
                if (!subscribers.empty ()) {
                    subscribers_.reserve (subscribers_.size () + subscribers.size ());
                    if (unsubscribe) {
                        for (auto &[key, subscriber] : subscribers) {
                            subscribers_.push_back (subscriber);
                            ++count;
                        }
                        subscribers.clear ();
                    }
                    else {
                        for (typename Subscribers::iterator
                                 it = subscribers.begin (),
                                 end = subscribers.end (); it != end;) {
                            if (!it->second.first.IsExpired ()) {
                                subscribers_.push_back (it->second);
                                ++count;
                                ++it;
                            }
                            else {
                                // Expired subscriber.
                                it = subscribers.erase (it);
                            }
                        }
                    }
                }
                return count;
            }

            /// \brief
            /// Produce an event for subscribers to consume.
            /// \param[in] event Event to deliver to all registered subscribers.
            void Produce (
                    const typename EventDeliveryPolicy::Event &event,
                    bool unsubscribe = false) {
                std::vector<SubscriberInfo> subscribers;
                GetSubscribers (subscribers, unsubscribe);
                for (const auto &subscriber : subscribers) {
                    typename Subscriber<T>::SharedPtr subscriber_ = subscriber.first.GetSharedPtr ();
                    if (subscriber_ != nullptr) {
                        subscriber.second->DeliverEvent (event, subscriber_);
                    }
                }
            }

            /// \brief
            /// Return the count of registered subscribers.
            /// \return The count of registered subscribers.
            inline std::size_t GetSubscriberCount () {
                LockGuard<SpinLock> guard (spinLock);
                return subscribers.size ();
            }

            virtual void OnNewSubscriber (
                Subscriber<T> & /*subscriber*/,
                typename EventDeliveryPolicy::SharedPtr /*eventDeliveryPolicy*/) {}

            /// \brief
            /// Producer is neither copy or move constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_MOVE_AND_ASSIGN (Producer)
        };

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_Subscriber_h)
