/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 ********************************************************************************/

#include "score/gateway_ipc_binding/impl/provider_service_binding.h"

#include "score/gateway_ipc_binding/error.h"
#include "score/gateway_ipc_binding/gateway_ipc_binding_mw_com.h"
#include "score/gateway_ipc_binding/test/unit/ipc_binding_test_fixture.h"
#include "score/gateway_ipc_binding/test/unit/mw_com_mocks.h"
#include "score/socom/client_connector.h"
#include "score/socom/error.h"
#include "score/socom/event.h"
#include "score/socom/payload.h"
#include "score/socom/service_interface_definition.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace score::gateway_ipc_binding::mw_com
{
namespace
{

using ::testing::_;
using ::testing::AtLeast;
using ::testing::ByMove;
using ::testing::Each;
using ::testing::ElementsAre;
using ::testing::ElementsAreArray;
using ::testing::Expectation;
using ::testing::InSequence;
using ::testing::MockFunction;
using ::testing::NiceMock;
using ::testing::Ref;
using ::testing::Return;

constexpr socom::EventId kSocomEvent0{0U};
constexpr socom::EventId kSocomEvent1{1U};
constexpr socom::EventId kOutOfRangeTwoEventId{2U};

constexpr std::size_t kPayloadLengthFieldSize{4U};
constexpr std::size_t kReservedPrefixOffset{4U};
constexpr std::size_t kReservedPrefixSize{4U};

// Hand-calculated sample geometry from the 8-byte prefix + 8-byte alignment specification:
// - Default single-event fixture: max_payload_size = 16 -> addressed = 24 -> sample_size = 24.
// - Two-event fixture event 0:    max_payload_size = 20 -> addressed = 28 -> sample_size = 32.
// - Two-event fixture event 1:    max_payload_size = 4  -> addressed = 12 -> sample_size = 16.
constexpr std::size_t kDefaultEvent0SampleSize{24U};

constexpr std::size_t kTwoEvent0MaxPayload{20U};
constexpr std::size_t kTwoEvent0SampleSize{32U};
constexpr std::size_t kTwoEvent0OversizedPayload{21U};
constexpr std::size_t kTwoEvent0AlignmentPaddingSize{4U};

constexpr std::size_t kTwoEvent1MaxPayload{4U};
constexpr std::size_t kTwoEvent1SampleSize{16U};
constexpr std::size_t kTwoEvent1EmptyTailSize{8U};

constexpr std::size_t kZeroPayloadCount{0U};
constexpr std::size_t kSignBitVectorLength{4U};
constexpr std::size_t kSignBitTailSize{20U};
constexpr std::size_t kConcurrentWorkerCount{3U};
constexpr std::size_t kConcurrentIterations{64U};
constexpr std::size_t kExpectedTeardownCallbackCount{2U};
constexpr std::chrono::seconds kConcurrencyTimeout{5};
constexpr std::chrono::milliseconds kInFlightSendOverlapWindow{20};

constexpr std::byte kGarbageFillByte{0xDD};
constexpr std::byte kAltFillByte{0xAA};
constexpr std::byte kFullFillByte{0xEE};
constexpr std::byte kOversizedFillByte{0x5A};
constexpr std::byte kZeroByte{0x00};

constexpr std::array<std::byte, kSignBitVectorLength> kSignBitPayload{
    std::byte{0x00},
    std::byte{0x7F},
    std::byte{0x80},
    std::byte{0xFF},
};

constexpr std::array<std::byte, kTwoEvent0MaxPayload> kPinned20BytePayload{
    std::byte{0x80}, std::byte{0x81}, std::byte{0x82}, std::byte{0x83}, std::byte{0x84},
    std::byte{0x85}, std::byte{0x86}, std::byte{0x87}, std::byte{0x88}, std::byte{0x89},
    std::byte{0x8A}, std::byte{0x8B}, std::byte{0x8C}, std::byte{0x8D}, std::byte{0x8E},
    std::byte{0x8F}, std::byte{0x90}, std::byte{0x91}, std::byte{0x92}, std::byte{0x93},
};

constexpr std::array<std::byte, kReservedPrefixSize> kExpectedReservedZeros{
    kZeroByte,
    kZeroByte,
    kZeroByte,
    kZeroByte,
};

constexpr std::array<std::byte, kPayloadLengthFieldSize> kExpectedLength0Prefix{
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
};

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
constexpr std::array<std::byte, kPayloadLengthFieldSize> kExpectedLength4Prefix{
    std::byte{0x04},
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
};
constexpr std::array<std::byte, kPayloadLengthFieldSize> kExpectedLength20Prefix{
    std::byte{0x14},
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
};
#elif __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
constexpr std::array<std::byte, kPayloadLengthFieldSize> kExpectedLength4Prefix{
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x04},
};
constexpr std::array<std::byte, kPayloadLengthFieldSize> kExpectedLength20Prefix{
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x00},
    std::byte{0x14},
};
#else
#error "Unsupported host byte order"
#endif

template <std::size_t SampleBytes>
struct TrackedSampleBuffer
{
    alignas(kSampleAlignment) std::array<std::byte, SampleBytes> bytes{};
    bool* released_flag{nullptr};
    std::vector<std::string>* teardown_trace{nullptr};
};

static_assert(std::is_standard_layout_v<TrackedSampleBuffer<kTwoEvent0SampleSize>>);
static_assert(offsetof(TrackedSampleBuffer<kTwoEvent0SampleSize>, bytes) == 0U);

template <std::size_t SampleBytes>
score::Result<score::mw::com::impl::SampleAllocateePtr<void>> MakeTrackedAllocatedSample(
    TrackedSampleBuffer<SampleBytes>& buffer,
    score::mw::com::impl::SampleAllocateeGuard guard) noexcept
{
    score::mw::com::impl::mock_binding::SampleAllocateePtr mock_ptr{
        static_cast<void*>(&buffer),
        +[](void* const raw) noexcept {
            if (raw != nullptr)
            {
                auto* const tracked = static_cast<TrackedSampleBuffer<SampleBytes>*>(raw);
                if (tracked->released_flag != nullptr)
                {
                    *tracked->released_flag = true;
                }
                if (tracked->teardown_trace != nullptr)
                {
                    tracked->teardown_trace->emplace_back("allocation_released");
                }
            }
        },
    };
    return score::mw::com::impl::MakeSampleAllocateePtr(std::move(mock_ptr), std::move(guard));
}

class DestructorTrackingClientConnectorMock final : public ::testing::NiceMock<score::socom::ClientConnectorMock>
{
  public:
    explicit DestructorTrackingClientConnectorMock(std::vector<std::string>* const trace) noexcept : trace_{trace} {}

    ~DestructorTrackingClientConnectorMock() noexcept override
    {
        if (trace_ != nullptr)
        {
            trace_->emplace_back("connector_destroyed");
        }
    }

  private:
    std::vector<std::string>* trace_;
};

class ConcurrentSampleArena final
{
  public:
    static constexpr std::size_t kMaxSlotBytes{kTwoEvent0SampleSize};

    struct Slot
    {
        alignas(kSampleAlignment) std::array<std::byte, kMaxSlotBytes> bytes{};
        ConcurrentSampleArena* owner{nullptr};
        bool active{false};
    };

    static_assert(std::is_standard_layout_v<Slot>);
    static_assert(offsetof(Slot, bytes) == 0U);
    static_assert(kDefaultEvent0SampleSize <= kMaxSlotBytes);
    static_assert(kTwoEvent1SampleSize <= kMaxSlotBytes);

    score::Result<score::mw::com::impl::SampleAllocateePtr<void>> Allocate(
        const std::size_t sample_bytes,
        score::mw::com::impl::SampleAllocateeGuard guard)
    {
        if (sample_bytes > kMaxSlotBytes)
        {
            return score::MakeUnexpected(score::mw::com::impl::ComErrc::kSampleAllocationFailure);
        }
        Slot* slot_ptr{nullptr};
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            auto slot = std::make_unique<Slot>();
            slot->owner = this;
            slot->active = true;
            slot_ptr = slot.get();
            slots_.push_back(std::move(slot));
            ++active_slots_;
        }
        score::mw::com::impl::mock_binding::SampleAllocateePtr mock_ptr{
            static_cast<void*>(slot_ptr),
            +[](void* const raw) noexcept {
                if (raw != nullptr)
                {
                    auto* const released_slot = static_cast<Slot*>(raw);
                    if (released_slot->owner != nullptr)
                    {
                        released_slot->owner->ReleaseSlot(*released_slot);
                    }
                }
            },
        };
        return score::mw::com::impl::MakeSampleAllocateePtr(std::move(mock_ptr), std::move(guard));
    }

    [[nodiscard]] std::size_t ActiveSlots() const noexcept
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        return active_slots_;
    }

  private:
    void ReleaseSlot(Slot& slot) noexcept
    {
        const std::lock_guard<std::mutex> lock{mutex_};
        if (slot.active)
        {
            slot.active = false;
            if (active_slots_ > 0U)
            {
                --active_slots_;
            }
        }
    }

    mutable std::mutex mutex_{};
    std::vector<std::unique_ptr<Slot>> slots_{};
    std::size_t active_slots_{0U};
};

class ConcurrentFakeSkeleton final : public score::mw::com::impl::SkeletonBinding
{
  public:
    score::Result<void> PrepareOffer(SkeletonEventBindings&,
                                     SkeletonFieldBindings&,
                                     std::optional<RegisterShmObjectTraceCallback>) override
    {
        return {};
    }

    void PrepareStopOffer(std::optional<UnregisterShmObjectTraceCallback>) override {}

    score::mw::com::impl::BindingType GetBindingType() const noexcept override
    {
        return score::mw::com::impl::BindingType::kLoLa;
    }

    bool VerifyAllMethodHandlersRegistered() const override
    {
        return true;
    }
};

class FakeSkeletonEventBase : public score::mw::com::impl::GenericSkeletonEventBinding
{
  public:
    ~FakeSkeletonEventBase() noexcept override = default;

    FakeSkeletonEventBase(const FakeSkeletonEventBase&) = delete;
    FakeSkeletonEventBase& operator=(const FakeSkeletonEventBase&) = delete;
    FakeSkeletonEventBase(FakeSkeletonEventBase&&) = delete;
    FakeSkeletonEventBase& operator=(FakeSkeletonEventBase&&) = delete;

    score::Result<score::mw::com::impl::SampleAllocateePtr<void>> Allocate(
        score::mw::com::impl::SampleAllocateeGuard guard) override
    {
        return sample_arena_->Allocate(sample_bytes_, std::move(guard));
    }

    score::Result<score::mw::com::impl::SamplePtr<void>> GetLatestSample(score::mw::com::impl::QualityType) override
    {
        return score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure);
    }

    score::Result<void> PrepareOffer(const std::optional<score::mw::com::impl::InitializeSampleCallback>&) override
    {
        return {};
    }

    void PrepareStopOffer() override {}

    score::memory::DataTypeSizeInfo GetEventDataTypeSizeInfo() const override
    {
        return score::memory::DataTypeSizeInfo{sample_bytes_, kSampleAlignment};
    }

    score::mw::com::impl::BindingType GetBindingType() const noexcept override
    {
        return score::mw::com::impl::BindingType::kLoLa;
    }

    void SetSkeletonEventTracingData(score::mw::com::impl::tracing::SkeletonEventTracingData) noexcept override {}

    score::Result<void> Notify() override
    {
        return {};
    }

    score::Result<void> SetReceiveHandlerRegistrationChangedHandler(
        score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback) noexcept override
    {
        return {};
    }

    score::Result<void> UnsetReceiveHandlerRegistrationChangedHandler() noexcept override
    {
        return {};
    }

  protected:
    FakeSkeletonEventBase(const std::size_t sample_bytes, std::shared_ptr<ConcurrentSampleArena> sample_arena) noexcept
        : sample_bytes_{sample_bytes}, sample_arena_{std::move(sample_arena)}
    {
    }

  private:
    std::size_t sample_bytes_;
    std::shared_ptr<ConcurrentSampleArena> sample_arena_;
};

class ConcurrentFakeSkeletonEvent final : public FakeSkeletonEventBase
{
  public:
    ConcurrentFakeSkeletonEvent(
        const std::size_t sample_bytes,
        std::shared_ptr<ConcurrentSampleArena> sample_arena,
        std::shared_ptr<std::mutex> callback_mutex,
        std::shared_ptr<score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback> shared_callback,
        std::atomic<std::size_t>* const sent_count) noexcept
        : FakeSkeletonEventBase{sample_bytes, std::move(sample_arena)},
          callback_mutex_{std::move(callback_mutex)},
          shared_callback_{std::move(shared_callback)},
          sent_count_{sent_count}
    {
    }

    score::Result<void> Send(score::mw::com::impl::SampleAllocateePtr<void> sample,
                             const std::optional<SendTraceCallback>&) override
    {
        if (sample.Get() != nullptr && sent_count_ != nullptr)
        {
            sent_count_->fetch_add(1U, std::memory_order_relaxed);
        }
        return {};
    }

    score::Result<void> SetReceiveHandlerRegistrationChangedHandler(
        score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback callback) noexcept override
    {
        const std::lock_guard<std::mutex> lock{*callback_mutex_};
        *shared_callback_ = std::move(callback);
        return {};
    }

    score::Result<void> UnsetReceiveHandlerRegistrationChangedHandler() noexcept override
    {
        const std::lock_guard<std::mutex> lock{*callback_mutex_};
        *shared_callback_ = score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback{};
        return {};
    }

  private:
    std::shared_ptr<std::mutex> callback_mutex_;
    std::shared_ptr<score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback> shared_callback_;
    std::atomic<std::size_t>* sent_count_;
};

// Plain C++ fake instead of MOCK_METHOD: GoogleMock cannot hook ~GenericSkeletonEvent(), and
// destroying even a subclassed mock while Send() is paused in .WillOnce(...) frees gMock's
// expectations and running closure, causing heap-use-after-free instead of a clean failure.
class BlockingSendSkeletonEvent final : public FakeSkeletonEventBase
{
  public:
    BlockingSendSkeletonEvent(const std::size_t sample_bytes,
                              std::shared_ptr<ConcurrentSampleArena> sample_arena,
                              PromiseGate& entered_send,
                              std::shared_future<void> withdraw_invoking,
                              PromiseGate& release_send_gate,
                              std::atomic<bool>& destroyed,
                              std::atomic<bool>& destroyed_during_send) noexcept
        : FakeSkeletonEventBase{sample_bytes, std::move(sample_arena)},
          entered_send_{entered_send},
          withdraw_invoking_{std::move(withdraw_invoking)},
          release_send_gate_{release_send_gate},
          release_send_{release_send_gate.Future()},
          destroyed_{destroyed},
          destroyed_during_send_{destroyed_during_send}
    {
    }

    ~BlockingSendSkeletonEvent() noexcept override
    {
        // Store destroyed before signaling release_send_gate so waking Send() on premature
        // destruction guarantees visibility of destroyed == true.
        destroyed_.store(true, std::memory_order_release);
        release_send_gate_.Signal();
    }

    BlockingSendSkeletonEvent(const BlockingSendSkeletonEvent&) = delete;
    BlockingSendSkeletonEvent& operator=(const BlockingSendSkeletonEvent&) = delete;
    BlockingSendSkeletonEvent(BlockingSendSkeletonEvent&&) = delete;
    BlockingSendSkeletonEvent& operator=(BlockingSendSkeletonEvent&&) = delete;

    score::Result<void> Send(score::mw::com::impl::SampleAllocateePtr<void> sample,
                             const std::optional<SendTraceCallback>&) override
    {
        // SkeletonEventBase destroys sample_allocatee_tracker_ before binding_, so release the
        // guard up front to fail cleanly on destroyed_during_send instead of SIGABRT in tracker.
        sample.reset();
        // Copy members to stack locals before signaling: if serialization is broken,
        // withdraw_thread can destroy *this as soon as entered_send wakes it.
        auto withdraw_invoking = withdraw_invoking_;
        auto release_send = release_send_;
        auto& destroyed = destroyed_;
        auto& destroyed_during_send = destroyed_during_send_;
        auto& entered_send = entered_send_;
        entered_send.Signal();
        // Wait until withdraw_thread reaches the on_service_state_change call site before
        // starting the overlap window so thread-scheduling delay cannot mask a race.
        EXPECT_EQ(withdraw_invoking.wait_for(kConcurrencyTimeout), std::future_status::ready);
        static_cast<void>(release_send.wait_for(kInFlightSendOverlapWindow));
        if (destroyed.load(std::memory_order_acquire))
        {
            destroyed_during_send.store(true, std::memory_order_release);
        }
        return {};
    }

  private:
    PromiseGate& entered_send_;
    std::shared_future<void> withdraw_invoking_;
    PromiseGate& release_send_gate_;
    std::shared_future<void> release_send_;
    std::atomic<bool>& destroyed_;
    std::atomic<bool>& destroyed_during_send_;
};

class ConcurrentFakeClientConnector final : public socom::ClientConnector
{
  public:
    ConcurrentFakeClientConnector(socom::ServiceInterfaceDefinition config, socom::ServiceInstance instance) noexcept
        : config_{std::move(config)}, instance_{std::move(instance)}
    {
    }

    score::Result<socom::WritablePayload> AllocateMethodCallPayload(socom::MethodId) noexcept override
    {
        return score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected);
    }

    score::Result<void> SubscribeEvent(socom::EventId, socom::EventMode) const noexcept override
    {
        return {};
    }

    score::Result<void> UnsubscribeEvent(socom::EventId) const noexcept override
    {
        return {};
    }

    score::Result<void> RequestEventUpdate(socom::EventId) const noexcept override
    {
        return {};
    }

    score::Result<socom::MethodInvocation::Uptr> CallMethod(socom::MethodId,
                                                            socom::Payload,
                                                            socom::MethodCallReplyDataOpt) const noexcept override
    {
        return score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected);
    }

    const socom::ServiceInterfaceDefinition& GetConfiguration() const noexcept override
    {
        return config_;
    }

    const socom::ServiceInstance& GetServiceInstance() const noexcept override
    {
        return instance_;
    }

    bool IsServiceAvailable() const noexcept override
    {
        return true;
    }

  private:
    socom::ServiceInterfaceDefinition config_;
    socom::ServiceInstance instance_;
};

class DestructorTrackingSkeletonMock final : public ::testing::NiceMock<score::testing::Skeleton>
{
  public:
    explicit DestructorTrackingSkeletonMock(std::shared_ptr<std::atomic<bool>> destroyed) noexcept
        : destroyed_{std::move(destroyed)}
    {
    }

    ~DestructorTrackingSkeletonMock() noexcept override
    {
        if (destroyed_ != nullptr)
        {
            destroyed_->store(true, std::memory_order_release);
        }
    }

  private:
    std::shared_ptr<std::atomic<bool>> destroyed_;
};

// Intentionally unguarded by any mutex (C2): models real LoLa SkeletonEvent, where
// UnsetReceiveHandlerRegistrationChangedHandler() resets the stored callback without locking.
// Therefore, Unset MUST run strictly after StopOfferService() has drained notifications, or
// ThreadSanitizer will flag a real data race against concurrent Invoke() calls.
struct UnsynchronizedPeerCallbackSlot final
{
    score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback callback{};

    bool Invoke(const bool wanted) noexcept
    {
        if (callback.empty())
        {
            return false;
        }
        callback(wanted);
        return true;
    }
};

struct TeardownRaceState final
{
    std::mutex trace_mutex{};
    std::vector<std::string> trace{};
    std::atomic<std::size_t> stop_offer_count{0U};
    std::atomic<bool> teardown_started{false};
    std::atomic<bool> connector_destroying{false};
    std::atomic<std::size_t> subscribe_before_teardown{0U};
    std::atomic<std::size_t> subscribe_during_teardown{0U};
    std::atomic<std::size_t> unsubscribe_during_teardown{0U};
    std::atomic<std::size_t> calls_during_connector_dtor{0U};
    std::atomic<std::size_t> connector_dtor_callbacks_invoked{0U};
    std::atomic<std::size_t> stop_offer_callbacks_invoked{0U};
    std::atomic<bool> connector_dtor_timed_out{false};
    std::atomic<bool> stop_offer_timed_out{false};
    std::atomic<bool> worker_timed_out{false};
    std::atomic<bool> cancel_worker{false};
    PromiseGate worker_ready{};
    PromiseGate entered_connector_dtor{};
    PromiseGate connector_dtor_callbacks_done{};
    PromiseGate entered_stop_offer{};
    PromiseGate stop_offer_callbacks_done{};

    void PushTrace(std::string entry)
    {
        const std::lock_guard<std::mutex> lock{trace_mutex};
        trace.push_back(std::move(entry));
    }

    [[nodiscard]] std::vector<std::string> TraceSnapshot()
    {
        const std::lock_guard<std::mutex> lock{trace_mutex};
        return trace;
    }

    void UnblockAll() noexcept
    {
        cancel_worker.store(true, std::memory_order_release);
        entered_connector_dtor.Signal();
        connector_dtor_callbacks_done.Signal();
        entered_stop_offer.Signal();
        stop_offer_callbacks_done.Signal();
    }
};

class TeardownTrackingSkeleton final : public score::mw::com::impl::SkeletonBinding
{
  public:
    explicit TeardownTrackingSkeleton(TeardownRaceState& state) noexcept : state_{state} {}

    ~TeardownTrackingSkeleton() noexcept override
    {
        state_.PushTrace("skeleton_destroyed");
    }

    TeardownTrackingSkeleton(const TeardownTrackingSkeleton&) = delete;
    TeardownTrackingSkeleton& operator=(const TeardownTrackingSkeleton&) = delete;
    TeardownTrackingSkeleton(TeardownTrackingSkeleton&&) = delete;
    TeardownTrackingSkeleton& operator=(TeardownTrackingSkeleton&&) = delete;

    score::Result<void> PrepareOffer(SkeletonEventBindings&,
                                     SkeletonFieldBindings&,
                                     std::optional<RegisterShmObjectTraceCallback>) override
    {
        return {};
    }

    void PrepareStopOffer(std::optional<UnregisterShmObjectTraceCallback>) override
    {
        state_.stop_offer_count.fetch_add(1U, std::memory_order_relaxed);
        state_.PushTrace("stop_offer");
        // Models LoLa's StopOfferService() draining any in-flight receive-handler-registration
        // notifications before returning to the caller.
        state_.entered_stop_offer.Signal();
        if (!state_.stop_offer_callbacks_done.WaitFor(kConcurrencyTimeout))
        {
            state_.stop_offer_timed_out.store(true, std::memory_order_release);
        }
    }

    score::mw::com::impl::BindingType GetBindingType() const noexcept override
    {
        return score::mw::com::impl::BindingType::kLoLa;
    }

    bool VerifyAllMethodHandlersRegistered() const override
    {
        return true;
    }

  private:
    TeardownRaceState& state_;
};

class TeardownRaceSkeletonEvent final : public FakeSkeletonEventBase
{
  public:
    TeardownRaceSkeletonEvent(const std::size_t sample_bytes,
                              std::shared_ptr<ConcurrentSampleArena> sample_arena,
                              std::string unset_label,
                              std::shared_ptr<UnsynchronizedPeerCallbackSlot> slot,
                              TeardownRaceState& state,
                              const bool fail_unset) noexcept
        : FakeSkeletonEventBase{sample_bytes, std::move(sample_arena)},
          unset_label_{std::move(unset_label)},
          slot_{std::move(slot)},
          state_{state},
          fail_unset_{fail_unset}
    {
    }

    score::Result<void> Send(score::mw::com::impl::SampleAllocateePtr<void>,
                             const std::optional<SendTraceCallback>&) override
    {
        return {};
    }

    score::Result<void> SetReceiveHandlerRegistrationChangedHandler(
        score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback callback) noexcept override
    {
        slot_->callback = std::move(callback);
        return {};
    }

    score::Result<void> UnsetReceiveHandlerRegistrationChangedHandler() noexcept override
    {
        state_.PushTrace(unset_label_);
        if (fail_unset_)
        {
            return score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure);
        }
        // Directly resets the unsynchronized callback slot (no fake mutex), matching LoLa.
        if (!state_.stop_offer_timed_out.load(std::memory_order_acquire))
        {
            slot_->callback = score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback{};
        }
        return {};
    }

  private:
    std::string unset_label_;
    std::shared_ptr<UnsynchronizedPeerCallbackSlot> slot_;
    TeardownRaceState& state_;
    bool fail_unset_;
};

class TeardownRaceClientConnector final : public socom::ClientConnector
{
  public:
    TeardownRaceClientConnector(socom::ServiceInterfaceDefinition config,
                                socom::ServiceInstance instance,
                                TeardownRaceState& state) noexcept
        : config_{std::move(config)}, instance_{std::move(instance)}, state_{state}
    {
    }

    ~TeardownRaceClientConnector() noexcept override
    {
        state_.connector_destroying.store(true, std::memory_order_release);
        state_.PushTrace("connector_destroying");
        state_.entered_connector_dtor.Signal();
        if (!state_.connector_dtor_callbacks_done.WaitFor(kConcurrencyTimeout))
        {
            state_.connector_dtor_timed_out.store(true, std::memory_order_release);
        }
        state_.PushTrace("connector_destroyed");
    }

    score::Result<socom::WritablePayload> AllocateMethodCallPayload(socom::MethodId) noexcept override
    {
        return score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected);
    }

    score::Result<void> SubscribeEvent(socom::EventId, socom::EventMode) const noexcept override
    {
        if (state_.connector_destroying.load(std::memory_order_acquire))
        {
            state_.calls_during_connector_dtor.fetch_add(1U, std::memory_order_relaxed);
        }
        if (state_.teardown_started.load(std::memory_order_acquire))
        {
            state_.subscribe_during_teardown.fetch_add(1U, std::memory_order_relaxed);
        }
        else
        {
            state_.subscribe_before_teardown.fetch_add(1U, std::memory_order_relaxed);
        }
        return {};
    }

    score::Result<void> UnsubscribeEvent(socom::EventId) const noexcept override
    {
        if (state_.connector_destroying.load(std::memory_order_acquire))
        {
            state_.calls_during_connector_dtor.fetch_add(1U, std::memory_order_relaxed);
        }
        if (state_.teardown_started.load(std::memory_order_acquire))
        {
            state_.unsubscribe_during_teardown.fetch_add(1U, std::memory_order_relaxed);
        }
        return {};
    }

    score::Result<void> RequestEventUpdate(socom::EventId) const noexcept override
    {
        return {};
    }

    score::Result<socom::MethodInvocation::Uptr> CallMethod(socom::MethodId,
                                                            socom::Payload,
                                                            socom::MethodCallReplyDataOpt) const noexcept override
    {
        return score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected);
    }

    const socom::ServiceInterfaceDefinition& GetConfiguration() const noexcept override
    {
        return config_;
    }

    const socom::ServiceInstance& GetServiceInstance() const noexcept override
    {
        return instance_;
    }

    bool IsServiceAvailable() const noexcept override
    {
        return true;
    }

  private:
    socom::ServiceInterfaceDefinition config_;
    socom::ServiceInstance instance_;
    TeardownRaceState& state_;
};

class ProviderServiceBindingTest : public IpcBindingTestFixture
{
  protected:
    using PeerInterestHandler = score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback;

    struct PreparedProviderSkeleton
    {
        NiceMock<score::testing::Skeleton>* skeleton{nullptr};
        std::vector<NiceMock<score::testing::GenericSkeletonEvent>*> events{};
        std::shared_ptr<std::vector<PeerInterestHandler>> peer_handlers{};
    };

    static ServiceConfig MakeTwoEventProviderConfig(const std::size_t max_sample_count = kDefaultMaxSampleCount)
    {
        return MakeMultiEventServiceConfig(
            Role::kProvider,
            {
                EventConfig{std::string{kEvent0}, MwComEventId{kEvent0Id}, kTwoEvent0MaxPayload},
                EventConfig{std::string{kEvent1}, MwComEventId{kEvent1Id}, kTwoEvent1MaxPayload},
            },
            kValidBridgedSpecifier,
            kDefaultServiceId,
            max_sample_count);
    }

    static socom::ServerServiceInterfaceDefinition MakeServerDefinition(const ServiceConfig& config)
    {
        return socom::ServerServiceInterfaceDefinition{
            config.interface, socom::ToNumOfMethods(0U), socom::ToNumOfEvents(config.events.size())};
    }

    void StubProviderEventsResolved(const ServiceConfig& config)
    {
        if (config.events.size() == 1U)
        {
            StubInstanceResolved(
                config.instance_specifier, {config.events[0].name}, config.service_id, config.instance_id);
        }
        else if (config.events.size() == 2U)
        {
            StubInstanceResolved(config.instance_specifier,
                                 {config.events[0].name, config.events[1].name},
                                 config.service_id,
                                 config.instance_id);
        }
    }

    PreparedProviderSkeleton ExpectPreparedSkeleton(const ServiceConfig& config,
                                                    const std::vector<std::size_t>& laid_out_sample_sizes)
    {
        StubProviderEventsResolved(config);

        auto skel_mock = std::make_unique<NiceMock<score::testing::Skeleton>>();
        auto* const skel_ptr = skel_mock.get();
        auto handlers = std::make_shared<std::vector<PeerInterestHandler>>(config.events.size());

        PreparedProviderSkeleton prepared{skel_ptr, {}, handlers};
        prepared.events.reserve(config.events.size());

        EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_))
            .InSequence(GetSkeletonFactorySequence())
            .WillOnce(Return(ByMove(std::move(skel_mock))))
            .RetiresOnSaturation();

        for (std::size_t idx = 0U; idx < config.events.size(); ++idx)
        {
            auto event_mock = std::make_unique<NiceMock<score::testing::GenericSkeletonEvent>>();
            auto* const event_ptr = event_mock.get();
            const auto sample_bytes = laid_out_sample_sizes[idx];
            const auto size_info_alignment = ((sample_bytes % kSampleAlignment) == 0U) ? kSampleAlignment : 1U;

            ON_CALL(*event_ptr, GetEventDataTypeSizeInfo())
                .WillByDefault(Return(score::memory::DataTypeSizeInfo{sample_bytes, size_info_alignment}));
            ON_CALL(*event_ptr, SetReceiveHandlerRegistrationChangedHandler(_))
                .WillByDefault([handlers, idx](PeerInterestHandler callback) noexcept {
                    (*handlers)[idx] = std::move(callback);
                    return score::Result<void>{};
                });

            prepared.events.push_back(event_ptr);
            EXPECT_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, Ref(*skel_ptr), config.events[idx].name, _))
                .WillOnce(Return(ByMove(std::move(event_mock))))
                .RetiresOnSaturation();
        }

        return prepared;
    }

    void ExpectNoStopOfferCalls(NiceMock<score::testing::Skeleton>& skeleton)
    {
        EXPECT_CALL(skeleton, PrepareStopOffer(_)).Times(0);
        EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_)).Times(0);
        EXPECT_CALL(GetServiceDiscoveryMock(), StopOfferService(_, _)).Times(0);
    }
};

// ============================================================================
// 1. ProviderServiceBinding::Create() & sample-size validation
// ============================================================================

TEST_F(ProviderServiceBindingTest, CreateRejectsInvalidInstanceSpecifier)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "Provider configurations with empty or malformed mw::com instance specifiers",
                "ProviderServiceBinding::Create is invoked",
                "Creation returns kLogicErrorInvalidInstanceSpecifier without touching the skeleton factory");

    constexpr std::array<std::string_view, 2U> kInvalidSpecifiers{
        "",
        kInvalidBridgedSpecifier,
    };
    ASSERT_EQ(kInvalidSpecifiers.size(), 2U);

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_)).Times(0);
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    for (const auto invalid_specifier : kInvalidSpecifiers)
    {
        SCOPED_TRACE(invalid_specifier);
        const auto config = MakeServiceConfig(Role::kProvider, invalid_specifier);
        auto result = ProviderServiceBinding::Create(socom_runtime_, config);
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), MwComBindingError::kLogicErrorInvalidInstanceSpecifier);
    }
}

TEST_F(ProviderServiceBindingTest, CreateRejectsSkeletonSampleSizeMismatch)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A two-event provider configuration whose skeleton reports undersized or oversized sample geometry",
                "ProviderServiceBinding::Create is invoked",
                "Creation returns kRuntimeErrorSampleSizeMismatch without registering handlers or offering");

    struct SizeMismatchCase
    {
        std::string_view label;
        std::size_t event0_size;
        std::size_t event1_size;
    };
    constexpr std::array<SizeMismatchCase, 3U> kCases{{
        {"event0 undersized by 1 byte", kTwoEvent0SampleSize - 1U, kTwoEvent1SampleSize},
        {"event0 oversized by alignment step", kTwoEvent0SampleSize + kSampleAlignment, kTwoEvent1SampleSize},
        {"event1 (2 of 2) undersized by 1 byte", kTwoEvent0SampleSize, kTwoEvent1SampleSize - 1U},
    }};
    ASSERT_EQ(kCases.size(), 3U);

    const auto config = MakeTwoEventProviderConfig();
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    for (const auto& test_case : kCases)
    {
        auto prepared = ExpectPreparedSkeleton(config, {test_case.event0_size, test_case.event1_size});
        for (auto* const event_mock : prepared.events)
        {
            EXPECT_CALL(*event_mock, SetReceiveHandlerRegistrationChangedHandler(_)).Times(0);
        }
    }

    for (const auto& test_case : kCases)
    {
        SCOPED_TRACE(test_case.label);
        auto result = ProviderServiceBinding::Create(socom_runtime_, config);
        ASSERT_FALSE(result.has_value());
        EXPECT_EQ(result.error(), MwComBindingError::kRuntimeErrorSampleSizeMismatch);
    }
}

TEST_F(ProviderServiceBindingTest, CreateFailsWhenSkeletonCreationFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A valid provider configuration whose skeleton factory fails",
                "ProviderServiceBinding::Create is invoked",
                "Creation returns kRuntimeErrorServiceSetupFailed without offering");

    const auto config = MakeServiceConfig(Role::kProvider);
    StubProviderEventsResolved(config);
    ExpectSkeletonCreationFailure();
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    auto result = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MwComBindingError::kRuntimeErrorServiceSetupFailed);
}

TEST_F(ProviderServiceBindingTest, CreateFailsWhenSecondSkeletonEventCreationFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A two-event provider configuration where creation of the second skeleton event fails",
                "ProviderServiceBinding::Create is invoked",
                "Creation returns kRuntimeErrorServiceSetupFailed without offering");

    const auto config = MakeTwoEventProviderConfig();
    StubProviderEventsResolved(config);

    auto skel_mock = std::make_unique<NiceMock<score::testing::Skeleton>>();
    auto* const skel_ptr = skel_mock.get();
    auto event0_mock = std::make_unique<NiceMock<score::testing::GenericSkeletonEvent>>();
    ON_CALL(*event0_mock, GetEventDataTypeSizeInfo())
        .WillByDefault(Return(score::memory::DataTypeSizeInfo{kTwoEvent0SampleSize, kSampleAlignment}));

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_))
        .InSequence(GetSkeletonFactorySequence())
        .WillOnce(Return(ByMove(std::move(skel_mock))))
        .RetiresOnSaturation();
    EXPECT_CALL(
        GetGenericSkeletonEventFactoryMock(),
        Create(_, Ref(*skel_ptr), kEvent0, score::memory::DataTypeSizeInfo{kTwoEvent0SampleSize, kSampleAlignment}))
        .WillOnce(Return(ByMove(std::move(event0_mock))))
        .RetiresOnSaturation();
    EXPECT_CALL(
        GetGenericSkeletonEventFactoryMock(),
        Create(_, Ref(*skel_ptr), kEvent1, score::memory::DataTypeSizeInfo{kTwoEvent1SampleSize, kSampleAlignment}))
        .WillOnce(Return(ByMove(std::unique_ptr<score::mw::com::impl::SkeletonEventBinding>{})))
        .RetiresOnSaturation();
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    auto result = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MwComBindingError::kRuntimeErrorServiceSetupFailed);
}

TEST_F(ProviderServiceBindingTest, CreateUnsetsEarlierHandlersWhenSecondEventHandlerRegistrationFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A two-event provider where registration of the second peer-interest handler fails",
                "ProviderServiceBinding::Create is invoked",
                "The first event handler is unset during rollback and kRuntimeErrorServiceSetupFailed is returned");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    EXPECT_CALL(*prepared.events[0], SetReceiveHandlerRegistrationChangedHandler(_))
        .WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(*prepared.events[1], SetReceiveHandlerRegistrationChangedHandler(_))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)));
    EXPECT_CALL(*prepared.events[0], UnsetReceiveHandlerRegistrationChangedHandler()).Times(AtLeast(1));
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);

    auto result = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MwComBindingError::kRuntimeErrorServiceSetupFailed);
}

TEST_F(ProviderServiceBindingTest, CreateUnsetsHandlersWhenClientConnectorCreationFails)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "A two-event provider where SOCom MakeClientConnector fails after skeleton setup",
                "ProviderServiceBinding::Create is invoked",
                "Both skeleton event handlers are unset without StopOfferService and kRuntimeErrorServiceSetupFailed "
                "is returned");

    const auto config = MakeTwoEventProviderConfig(kZeroPayloadCount);
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    EXPECT_CALL(*prepared.events[0], UnsetReceiveHandlerRegistrationChangedHandler()).Times(AtLeast(1));
    EXPECT_CALL(*prepared.events[1], UnsetReceiveHandlerRegistrationChangedHandler()).Times(AtLeast(1));
    ExpectNoStopOfferCalls(*prepared.skeleton);
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(0);
    ExpectClientConnectorCreationFailure(socom::Error::kRuntimeErrorRequestRejected);

    auto result = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), MwComBindingError::kRuntimeErrorServiceSetupFailed);
}

TEST_F(ProviderServiceBindingTest, CreateConfiguresClientConnectorWithoutOfferingUntilAvailable)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A two-event provider configuration",
                "ProviderServiceBinding is created, started, receives kNotAvailable and kAvailable state transitions, "
                "and is destroyed",
                "ClientConnector matches the configured interface, the skeleton is offered only on kAvailable, "
                "duplicate kAvailable is a no-op, and teardown stops offer");

    const auto config = MakeTwoEventProviderConfig(kZeroPayloadCount);
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    socom::ClientConnector::Callbacks callbacks{};
    auto cc_mock = std::make_unique<NiceMock<socom::ClientConnectorMock>>();
    auto* const cc_ptr = cc_mock.get();

    std::optional<socom::ServiceInterfaceDefinition> captured_def{};
    std::optional<socom::ServiceInstance> captured_instance{};
    EXPECT_CALL(socom_runtime_, MakeClientConnector(_, _, _))
        .InSequence(GetClientConnectorSequence())
        .WillOnce([cc = std::move(cc_mock), &callbacks, &captured_def, &captured_instance](
                      socom::ServiceInterfaceDefinition definition,
                      socom::ServiceInstance instance,
                      socom::ClientConnector::Callbacks cb) mutable -> score::Result<socom::ClientConnector::Uptr> {
            captured_def.emplace(std::move(definition));
            captured_instance.emplace(std::move(instance));
            callbacks = std::move(cb);
            return std::move(cc);
        })
        .RetiresOnSaturation();

    MockFunction<void(std::string_view)> phase;
    const Expectation become_available = EXPECT_CALL(phase, Call("become_available"));
    const Expectation offer_skeleton = EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
                                           .After(become_available)
                                           .WillOnce(Return(score::Result<void>{}));
    const Expectation offer_discovery = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                            .After(become_available)
                                            .WillOnce(Return(score::Result<void>{}));
    const Expectation teardown = EXPECT_CALL(phase, Call("teardown")).After(offer_skeleton, offer_discovery);
    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1).After(teardown);

    EXPECT_CALL(*prepared.events[0], Allocate(_)).Times(0);
    EXPECT_CALL(*prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*prepared.events[1], Allocate(_)).Times(0);
    EXPECT_CALL(*prepared.events[1], Send(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);

    ASSERT_TRUE(captured_def.has_value());
    EXPECT_EQ(captured_def->interface, config.interface);
    EXPECT_EQ(captured_def->num_methods, 0U);
    ASSERT_TRUE(captured_instance.has_value());
    EXPECT_EQ(*captured_instance, config.instance);

    EXPECT_TRUE(binding->Start().has_value());
    EXPECT_TRUE(binding->Start().has_value());

    const auto server_def = MakeServerDefinition(config);
    // Initial kNotAvailable before ever offering and requested-update callback are safe no-ops.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
    callbacks.on_event_requested_update(*cc_ptr, kSocomEvent0, socom::EmptyPayload());

    phase.Call("become_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    // Duplicate kAvailable while already offered is a no-op.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

// ============================================================================
// 2. Valid -> Error -> Valid Offer / Recreation & Skeleton Retention Lifecycle
// ============================================================================

TEST_F(ProviderServiceBindingTest, FailedOfferRollsBackAndAllowsDirectAvailableRetry)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A ProviderServiceBinding whose first OfferService fails on PrepareOffer",
                "Peer interest arrives while unoffered and a direct kAvailable retry succeeds with LoLa PrepareOffer "
                "replaying active peer interest",
                "The failed offer does not subscribe or stop offer, and the direct retry offers and subscribes");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ASSERT_EQ(prepared.events.size(), 1U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    const Expectation first_offer_fails =
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
            .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)))
            .RetiresOnSaturation();
    const Expectation peer_wants = EXPECT_CALL(phase, Call("peer_wants_while_unoffered")).After(first_offer_fails);
    const Expectation direct_retry = EXPECT_CALL(phase, Call("direct_available_retry")).After(peer_wants);
    const Expectation retry_prepare = EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
                                          .After(direct_retry)
                                          .WillOnce(Return(score::Result<void>{}));
    const Expectation retry_event_prepare =
        EXPECT_CALL(*prepared.events[0], PrepareOffer(_))
            .After(direct_retry)
            .WillOnce([handlers = prepared.peer_handlers](
                          const std::optional<score::mw::com::impl::InitializeSampleCallback>&) {
                // Models LoLa synchronously replaying active peer interest during PrepareOffer().
                (*handlers)[0](true);
                return score::Result<void>{};
            });
    const Expectation retry_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                        .After(direct_retry)
                                        .WillOnce(Return(score::Result<void>{}));
    const Expectation retry_subscribe = EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
                                            .After(direct_retry)
                                            .WillOnce(Return(score::Result<void>{}));
    const Expectation teardown =
        EXPECT_CALL(phase, Call("teardown")).After(retry_prepare, retry_event_prepare, retry_offer, retry_subscribe);
    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1).After(teardown);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    // 1. First OfferService() fails via PrepareOffer(): StopOfferService must NOT run.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // 2. Peer interest arriving while unoffered must NOT subscribe on SOCom.
    phase.Call("peer_wants_while_unoffered");
    ASSERT_FALSE(prepared.peer_handlers->at(0).empty());
    prepared.peer_handlers->at(0)(true);

    // 3. Direct retry of kAvailable (without an intervening kNotAvailable!) offers and subscribes.
    phase.Call("direct_available_retry");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

TEST_F(ProviderServiceBindingTest, NotAvailableAfterFailedOfferIsSafeNoOp)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A ProviderServiceBinding whose initial OfferService failed",
                "kNotAvailable arrives followed by a recovering kAvailable",
                "kNotAvailable is a safe no-op without StopOfferService and the subsequent kAvailable offers cleanly");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    const Expectation first_offer_fails =
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
            .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kBindingFailure)))
            .RetiresOnSaturation();
    const Expectation not_avail = EXPECT_CALL(phase, Call("not_available_after_failed_offer")).After(first_offer_fails);
    const Expectation recover = EXPECT_CALL(phase, Call("recover_on_next_available")).After(not_avail);
    const Expectation second_prepare =
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _)).After(recover).WillOnce(Return(score::Result<void>{}));
    const Expectation second_offer =
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).After(recover).WillOnce(Return(score::Result<void>{}));
    const Expectation teardown = EXPECT_CALL(phase, Call("teardown")).After(second_prepare, second_offer);
    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1).After(teardown);

    EXPECT_CALL(*cc_ptr, SubscribeEvent(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // Must NOT call StopOfferService/PrepareStopOffer or destroy the existing skeleton.
    phase.Call("not_available_after_failed_offer");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    phase.Call("recover_on_next_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

TEST_F(ProviderServiceBindingTest, NotAvailableWithoutPeerInterestDestroysSkeletonAndRecoversAfterFailedRecreation)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "An offered ProviderServiceBinding with zero peer interest",
                "kNotAvailable withdraws and destroys the skeleton, a recreation fails, kNotAvailable repeats, and a "
                "later kAvailable succeeds",
                "Allocation fails while torn down, failed recreation rolls back safely, and the subsequent kAvailable "
                "recreates and offers the skeleton");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto first_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ExpectSkeletonCreationFailure();
    auto second_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    const Expectation first_prepare =
        EXPECT_CALL(*first_skeleton.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
    const Expectation first_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                        .WillOnce(Return(score::Result<void>{}))
                                        .RetiresOnSaturation();
    const Expectation withdraw_first =
        EXPECT_CALL(phase, Call("withdraw_and_destroy_first_skeleton")).After(first_prepare, first_offer);
    const Expectation first_stop =
        EXPECT_CALL(*first_skeleton.skeleton, PrepareStopOffer(_)).Times(1).After(withdraw_first);
    const Expectation recreate_fails = EXPECT_CALL(phase, Call("recreate_fails_on_available")).After(first_stop);
    const Expectation not_avail = EXPECT_CALL(phase, Call("not_available_after_failed_recreate")).After(recreate_fails);
    const Expectation recreate_succeeds = EXPECT_CALL(phase, Call("recreate_succeeds_on_available")).After(not_avail);
    const Expectation second_prepare = EXPECT_CALL(*second_skeleton.skeleton, PrepareOffer(_, _, _))
                                           .After(recreate_succeeds)
                                           .WillOnce(Return(score::Result<void>{}));
    const Expectation second_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                         .After(recreate_succeeds)
                                         .WillOnce(Return(score::Result<void>{}));
    const Expectation teardown = EXPECT_CALL(phase, Call("teardown")).After(second_prepare, second_offer);
    EXPECT_CALL(*second_skeleton.skeleton, PrepareStopOffer(_)).Times(1).After(teardown);

    EXPECT_CALL(*first_skeleton.events[0], UnsetReceiveHandlerRegistrationChangedHandler()).Times(AtLeast(1));
    EXPECT_CALL(*first_skeleton.events[0], Allocate(_)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("withdraw_and_destroy_first_skeleton");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    // While skeleton is torn down, payload allocation must fail cleanly.
    auto alloc_while_torn_down = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_FALSE(alloc_while_torn_down.has_value());
    EXPECT_EQ(alloc_while_torn_down.error(), MwComBindingError::kRuntimeErrorSampleAllocationFailed);

    // Recreation fails (GenericSkeleton::Create returns error -> skeleton_ stays std::nullopt).
    phase.Call("recreate_fails_on_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // Subsequent kNotAvailable must NOT dereference an empty std::optional<GenericSkeleton>.
    phase.Call("not_available_after_failed_recreate");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    // Subsequent kAvailable recreates the skeleton and offers it cleanly.
    phase.Call("recreate_succeeds_on_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

TEST_F(ProviderServiceBindingTest, DirectAvailableRetryAfterFailedSkeletonRecreationSucceeds)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "A ProviderServiceBinding whose skeleton was destroyed on kNotAvailable and failed recreation once",
                "A direct kAvailable retry arrives without an intervening kNotAvailable",
                "The skeleton is recreated and offered cleanly");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto first_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ExpectSkeletonCreationFailure();
    auto second_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    const Expectation first_prepare =
        EXPECT_CALL(*first_skeleton.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
    const Expectation first_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                        .WillOnce(Return(score::Result<void>{}))
                                        .RetiresOnSaturation();
    const Expectation first_stop =
        EXPECT_CALL(*first_skeleton.skeleton, PrepareStopOffer(_)).Times(1).After(first_prepare, first_offer);
    const Expectation recreate_fails = EXPECT_CALL(phase, Call("recreate_fails")).After(first_stop);
    const Expectation direct_retry = EXPECT_CALL(phase, Call("direct_available_retry")).After(recreate_fails);
    const Expectation second_prepare = EXPECT_CALL(*second_skeleton.skeleton, PrepareOffer(_, _, _))
                                           .After(direct_retry)
                                           .WillOnce(Return(score::Result<void>{}));
    const Expectation second_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                         .After(direct_retry)
                                         .WillOnce(Return(score::Result<void>{}));
    EXPECT_CALL(*second_skeleton.skeleton, PrepareStopOffer(_)).Times(1).After(second_prepare, second_offer);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    phase.Call("recreate_fails");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // Direct kAvailable retry without an intervening kNotAvailable must recreate and offer.
    phase.Call("direct_available_retry");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    binding.reset();
}

TEST_F(ProviderServiceBindingTest, NotAvailableWithPeerInterestRetainsSkeletonAndResubscribesOnReconnect)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_PropagatesSubscriptions",
                "A two-event ProviderServiceBinding with peer interest on event 0 across kNotAvailable and reconnect",
                "Service disconnects and reconnects while LoLa's PrepareOffer synchronously replays event 0 peer "
                "interest",
                "The skeleton is retained across kNotAvailable and event 0 resubscribes on reconnect while event 1 "
                "remains unsubscribed");

    const auto config = MakeTwoEventProviderConfig();
    // Only ONE skeleton creation expectation is registered: reconnect must retain it!
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    const Expectation first_avail = EXPECT_CALL(phase, Call("first_available"));
    const Expectation first_prepare = EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
                                          .After(first_avail)
                                          .WillOnce(Return(score::Result<void>{}))
                                          .RetiresOnSaturation();
    const Expectation first_ev0_prepare = EXPECT_CALL(*prepared.events[0], PrepareOffer(_))
                                              .After(first_avail)
                                              .WillOnce(Return(score::Result<void>{}))
                                              .RetiresOnSaturation();
    const Expectation first_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                        .After(first_avail)
                                        .WillOnce(Return(score::Result<void>{}))
                                        .RetiresOnSaturation();
    const Expectation first_sub = EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
                                      .After(first_avail)
                                      .WillOnce(Return(score::Result<void>{}))
                                      .RetiresOnSaturation();

    const Expectation temp_not_avail = EXPECT_CALL(phase, Call("temporary_not_available"))
                                           .After(first_prepare, first_ev0_prepare, first_offer, first_sub);
    const Expectation first_stop =
        EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1).After(temp_not_avail).RetiresOnSaturation();

    const Expectation reconnect_avail = EXPECT_CALL(phase, Call("reconnect_available")).After(first_stop);
    const Expectation second_prepare = EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _))
                                           .After(reconnect_avail)
                                           .WillOnce(Return(score::Result<void>{}));
    // Models real LoLa SkeletonEvent::PrepareOffer() synchronously replaying true for a peer
    // that remained subscribed while the skeleton was retained across StopOfferService() (M1).
    const Expectation second_ev0_prepare =
        EXPECT_CALL(*prepared.events[0], PrepareOffer(_))
            .After(reconnect_avail)
            .WillOnce([handlers = prepared.peer_handlers](
                          const std::optional<score::mw::com::impl::InitializeSampleCallback>&) {
                (*handlers)[0](true);
                return score::Result<void>{};
            });
    const Expectation second_offer = EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_))
                                         .After(reconnect_avail)
                                         .WillOnce(Return(score::Result<void>{}));
    const Expectation second_sub = EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
                                       .After(reconnect_avail)
                                       .WillOnce(Return(score::Result<void>{}));

    const Expectation teardown =
        EXPECT_CALL(phase, Call("teardown")).After(second_prepare, second_ev0_prepare, second_offer, second_sub);
    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1).After(teardown);

    EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent1, _)).Times(0);
    // SOCom drops subscriptions automatically when leaving available.
    EXPECT_CALL(*cc_ptr, UnsubscribeEvent(_)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    // Peer expresses interest only on event 0 before service becomes available.
    ASSERT_FALSE(prepared.peer_handlers->at(0).empty());
    prepared.peer_handlers->at(0)(true);

    phase.Call("first_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("temporary_not_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    phase.Call("reconnect_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

// Verifies M1: when a skeleton is retained across kNotAvailable and a peer unsubscribes while
// unoffered (so LoLa's PrepareOffer() does NOT replay true on re-offer), re-offering resets stale
// wanted_by_peer flags and does NOT issue ghost SubscribeEvent() calls on SOCom.
TEST_F(ProviderServiceBindingTest, NotAvailableWithPeerUnsubscribeDoesNotGhostSubscribeOnReconnect)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_PropagatesSubscriptions",
                "A two-event ProviderServiceBinding retaining its skeleton across kNotAvailable while peers silently "
                "unsubscribe",
                "Service reconnects once with only event 1 still interested and a second time with neither event "
                "interested",
                "Stale peer-interest flags are cleared before re-offering so dropped events never produce ghost SOCom "
                "subscriptions");

    const auto config = MakeTwoEventProviderConfig();
    // Only ONE skeleton is created across the entire test: every kNotAvailable retains it.
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    {
        const InSequence seq;
        // Cycle 1: Initial offer with peer interest on both events 0 and 1.
        EXPECT_CALL(phase, Call("first_available"));
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[0], PrepareOffer(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[1], PrepareOffer(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent1, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));

        // First disconnect retains skeleton; peer silently drops event 0 while unoffered.
        EXPECT_CALL(phase, Call("first_not_available"));
        EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1);

        // Cycle 2: Reconnect on retained skeleton; LoLa replays true ONLY for event 1 (not event 0).
        EXPECT_CALL(phase, Call("reconnect_only_ev1_active"));
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[0], PrepareOffer(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[1], PrepareOffer(_))
            .WillOnce([handlers = prepared.peer_handlers](
                          const std::optional<score::mw::com::impl::InitializeSampleCallback>&) {
                (*handlers)[1](true);
                return score::Result<void>{};
            });
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));
        // Only event 1 subscribes; event 0 MUST NOT ghost-subscribe!
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent1, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));

        // Second disconnect retains skeleton (event 1 was interested); peer silently drops event 1 too.
        EXPECT_CALL(phase, Call("second_not_available"));
        EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1);

        // Cycle 3: Reconnect on retained skeleton; LoLa replays nothing -> ZERO subscriptions!
        EXPECT_CALL(phase, Call("reconnect_no_peers_active"));
        EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[0], PrepareOffer(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*prepared.events[1], PrepareOffer(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));

        EXPECT_CALL(phase, Call("teardown"));
        EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(1);
    }

    EXPECT_CALL(*cc_ptr, UnsubscribeEvent(_)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    ASSERT_FALSE(prepared.peer_handlers->at(0).empty());
    ASSERT_FALSE(prepared.peer_handlers->at(1).empty());
    prepared.peer_handlers->at(0)(true);
    prepared.peer_handlers->at(1)(true);

    phase.Call("first_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("first_not_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    phase.Call("reconnect_only_ev1_active");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("second_not_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    phase.Call("reconnect_no_peers_active");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("teardown");
    binding.reset();
}

// Verifies that if mw::com reports peer interest dropping to zero across StopOfferService()
// during an available -> not_available transition, the binding re-checks peer interest after
// StopOfferService(), unsets handlers and destroys the skeleton instead of leaking/retaining it,
// and reconnects cleanly without ghost upstream subscriptions.
TEST_F(ProviderServiceBindingTest, NotAvailableDestroysSkeletonWithoutGhostSubscriptionsWhenPeerDropsDuringStopOffer)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_PropagatesSubscriptions",
                "A two-event ProviderServiceBinding whose peers withdraw interest concurrently during StopOfferService",
                "kNotAvailable completes while a worker drops peer interest on both events, then service reconnects",
                "The first skeleton is destroyed after handlers are unset and reconnect issues no ghost subscriptions");

    const auto config = MakeTwoEventProviderConfig();
    StubProviderEventsResolved(config);

    auto first_skeleton_destroyed = std::make_shared<std::atomic<bool>>(false);
    std::atomic<bool> stop_offer_wait_timed_out{false};
    std::atomic<bool> worker_wait_timed_out{false};
    std::atomic<bool> cancel_worker{false};
    std::atomic<std::size_t> peer_drops_invoked{0U};
    PromiseGate worker_ready_gate{};
    PromiseGate entered_stop_offer_gate{};
    PromiseGate peer_dropped_gate{};

    auto first_skel_mock = std::make_unique<DestructorTrackingSkeletonMock>(first_skeleton_destroyed);
    auto* const first_skel_ptr = first_skel_mock.get();
    auto first_handlers = std::make_shared<std::vector<PeerInterestHandler>>(config.events.size());
    std::vector<NiceMock<score::testing::GenericSkeletonEvent>*> first_events{};
    first_events.reserve(config.events.size());

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_))
        .InSequence(GetSkeletonFactorySequence())
        .WillOnce(Return(ByMove(std::move(first_skel_mock))))
        .RetiresOnSaturation();

    constexpr std::array<std::size_t, 2U> kEventSampleSizes{
        kTwoEvent0SampleSize,
        kTwoEvent1SampleSize,
    };
    for (std::size_t idx = 0U; idx < config.events.size(); ++idx)
    {
        auto event_mock = std::make_unique<NiceMock<score::testing::GenericSkeletonEvent>>();
        auto* const event_ptr = event_mock.get();
        const auto sample_bytes = kEventSampleSizes[idx];
        ON_CALL(*event_ptr, GetEventDataTypeSizeInfo())
            .WillByDefault(Return(score::memory::DataTypeSizeInfo{sample_bytes, kSampleAlignment}));
        ON_CALL(*event_ptr, SetReceiveHandlerRegistrationChangedHandler(_))
            .WillByDefault([first_handlers, idx](PeerInterestHandler callback) noexcept {
                (*first_handlers)[idx] = std::move(callback);
                return score::Result<void>{};
            });
        first_events.push_back(event_ptr);
        EXPECT_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, Ref(*first_skel_ptr), config.events[idx].name, _))
            .WillOnce(Return(ByMove(std::move(event_mock))))
            .RetiresOnSaturation();
    }

    auto second_skeleton = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(first_events.size(), 2U);
    ASSERT_EQ(second_skeleton.events.size(), 2U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);
    ASSERT_NE(cc_ptr, nullptr);

    MockFunction<void(std::string_view)> phase;
    {
        const InSequence seq;
        EXPECT_CALL(*first_skel_ptr, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(phase, Call("peer_interest"));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent1, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(phase, Call("not_available"));
        EXPECT_CALL(*first_skel_ptr, PrepareStopOffer(_))
            .WillOnce([&entered_stop_offer_gate, &peer_dropped_gate, &stop_offer_wait_timed_out](
                          std::optional<score::mw::com::impl::SkeletonBinding::UnregisterShmObjectTraceCallback>) {
                entered_stop_offer_gate.Signal();
                if (!peer_dropped_gate.WaitFor(kConcurrencyTimeout))
                {
                    stop_offer_wait_timed_out.store(true, std::memory_order_release);
                }
            });
        EXPECT_CALL(*first_events[0], UnsetReceiveHandlerRegistrationChangedHandler())
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(*first_events[1], UnsetReceiveHandlerRegistrationChangedHandler())
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(phase, Call("reconnect"));
        EXPECT_CALL(*second_skeleton.skeleton, PrepareOffer(_, _, _)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(phase, Call("fresh_interest"));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent1, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));
        EXPECT_CALL(phase, Call("teardown"));
        EXPECT_CALL(*second_skeleton.skeleton, PrepareStopOffer(_)).Times(1);
    }

    // SOCom drops subscriptions automatically when leaving available, and no samples are allocated
    // on the destroyed skeleton.
    EXPECT_CALL(*cc_ptr, UnsubscribeEvent(_)).Times(0);
    EXPECT_CALL(*first_events[0], Allocate(_)).Times(0);
    EXPECT_CALL(*first_events[1], Allocate(_)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    // Reverse destruction order unblocks all gates before joining the worker or tearing down.
    ScopedThread peer_drop_thread{};
    const ScopeExit unblock_on_exit{[&cancel_worker, &entered_stop_offer_gate, &peer_dropped_gate]() noexcept {
        cancel_worker.store(true, std::memory_order_release);
        entered_stop_offer_gate.Signal();
        peer_dropped_gate.Signal();
    }};

    ASSERT_FALSE(first_handlers->at(0).empty());
    ASSERT_FALSE(first_handlers->at(1).empty());

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("peer_interest");
    first_handlers->at(0)(true);
    first_handlers->at(1)(true);

    peer_drop_thread = ScopedThread{std::thread{[first_handlers,
                                                 &worker_ready_gate,
                                                 entered_stop_offer = entered_stop_offer_gate.Future(),
                                                 &cancel_worker,
                                                 &worker_wait_timed_out,
                                                 &peer_drops_invoked,
                                                 &peer_dropped_gate]() {
        worker_ready_gate.Signal();
        if (entered_stop_offer.wait_for(kConcurrencyTimeout) != std::future_status::ready)
        {
            worker_wait_timed_out.store(true, std::memory_order_release);
            peer_dropped_gate.Signal();
            return;
        }
        if (cancel_worker.load(std::memory_order_acquire))
        {
            peer_dropped_gate.Signal();
            return;
        }
        first_handlers->at(0)(false);
        peer_drops_invoked.fetch_add(1U, std::memory_order_relaxed);
        first_handlers->at(1)(false);
        peer_drops_invoked.fetch_add(1U, std::memory_order_relaxed);
        peer_dropped_gate.Signal();
    }}};
    ASSERT_TRUE(worker_ready_gate.WaitFor(kConcurrencyTimeout));

    phase.Call("not_available");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
    peer_drop_thread.Join();

    EXPECT_FALSE(stop_offer_wait_timed_out.load(std::memory_order_acquire));
    EXPECT_FALSE(worker_wait_timed_out.load(std::memory_order_acquire));
    EXPECT_EQ(peer_drops_invoked.load(std::memory_order_acquire), 2U);
    EXPECT_TRUE(first_skeleton_destroyed->load(std::memory_order_acquire));

    auto alloc_after_cleanup = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_FALSE(alloc_after_cleanup.has_value());
    EXPECT_EQ(alloc_after_cleanup.error(), MwComBindingError::kRuntimeErrorSampleAllocationFailed);

    // Reconnect must recreate a fresh skeleton and leave zero upstream SOME/IP subscriptions active
    // until a peer explicitly subscribes on the new skeleton.
    phase.Call("reconnect");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    phase.Call("fresh_interest");
    ASSERT_FALSE(second_skeleton.peer_handlers->at(1).empty());
    second_skeleton.peer_handlers->at(1)(true);

    phase.Call("teardown");
    binding.reset();
}

// ============================================================================
// 3. Demand-driven SOCom subscription reconciliation & re-entrancy
// ============================================================================

TEST_F(ProviderServiceBindingTest, ReconcilesPeerInterestAndAvailabilityInBothOrdersAndRetriesFailedSubscribe)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_PropagatesSubscriptions",
                "A ProviderServiceBinding receiving peer-interest toggles before and after kAvailable with an initial "
                "SubscribeEvent failure",
                "Peer interest toggles off and on across availability and duplicate notifications",
                "Failed SubscribeEvent does not unsubscribe on drop, retries succeed, and duplicate notifications are "
                "idempotent");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    MockFunction<void(std::string_view)> phase;
    {
        const InSequence seq;
        EXPECT_CALL(phase, Call("toggle_interest_while_unavailable"));
        EXPECT_CALL(phase, Call("available_without_interest"));
        EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).WillOnce(Return(score::Result<void>{}));

        EXPECT_CALL(phase, Call("first_subscribe_fails"));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
            .WillOnce(Return(score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected)));

        EXPECT_CALL(phase, Call("drop_interest_after_failed_subscribe"));
        EXPECT_CALL(phase, Call("retry_subscribe_succeeds"));
        EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
            .WillOnce(Return(score::Result<void>{}));

        EXPECT_CALL(phase, Call("duplicate_interest_true"));
        EXPECT_CALL(phase, Call("interest_false_unsubscribes"));
        EXPECT_CALL(*cc_ptr, UnsubscribeEvent(kSocomEvent0)).WillOnce(Return(score::Result<void>{}));

        EXPECT_CALL(phase, Call("duplicate_interest_false"));
    }

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);
    auto& peer_handler = prepared.peer_handlers->at(0);
    ASSERT_FALSE(peer_handler.empty());

    // Interest asserted then withdrawn before available must neither subscribe nor unsubscribe.
    phase.Call("toggle_interest_while_unavailable");
    peer_handler(true);
    peer_handler(false);

    phase.Call("available_without_interest");
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // Failed SubscribeEvent must NOT mark the event subscribed.
    phase.Call("first_subscribe_fails");
    peer_handler(true);

    // Dropping interest after failed subscribe must NOT call UnsubscribeEvent.
    phase.Call("drop_interest_after_failed_subscribe");
    peer_handler(false);

    // Re-asserting interest retries SubscribeEvent and succeeds.
    phase.Call("retry_subscribe_succeeds");
    peer_handler(true);

    // Duplicate true is idempotent.
    phase.Call("duplicate_interest_true");
    peer_handler(true);

    // Withdrawing interest while available unsubscribes once.
    phase.Call("interest_false_unsubscribes");
    peer_handler(false);

    // Duplicate false is idempotent.
    phase.Call("duplicate_interest_false");
    peer_handler(false);
}

TEST_F(ProviderServiceBindingTest, RetriesFailedSubscribeWhenAvailabilityCyclesAcrossEpoch)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_PropagatesSubscriptions",
                "A ProviderServiceBinding whose SubscribeEvent fails transiently while local availability cycles "
                "kNotAvailable -> kAvailable on a new offer epoch",
                "A concurrent thread drives kNotAvailable and kAvailable while SubscribeEvent is in flight and then "
                "SubscribeEvent returns an error",
                "The reconciler observes the new offer epoch and retries SubscribeEvent instead of dropping the "
                "subscription");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ASSERT_EQ(prepared.events.size(), 1U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    PromiseGate entered_first_subscribe{};
    PromiseGate cycle_completed{};
    std::atomic<bool> subscribe_wait_timed_out{false};
    std::atomic<bool> cycle_worker_timed_out{false};
    std::atomic<std::size_t> subscribe_calls{0U};

    EXPECT_CALL(*prepared.skeleton, PrepareOffer(_, _, _)).Times(2).WillRepeatedly(Return(score::Result<void>{}));
    EXPECT_CALL(*prepared.events[0], PrepareOffer(_))
        .WillOnce(Return(score::Result<void>{}))
        .WillOnce(
            [handlers = prepared.peer_handlers](const std::optional<score::mw::com::impl::InitializeSampleCallback>&) {
                (*handlers)[0](true);
                return score::Result<void>{};
            });
    EXPECT_CALL(GetServiceDiscoveryMock(), OfferService(_)).Times(2).WillRepeatedly(Return(score::Result<void>{}));
    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_)).Times(2);

    EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
        .Times(2)
        .WillOnce([&entered_first_subscribe, &cycle_completed, &subscribe_wait_timed_out, &subscribe_calls](
                      socom::EventId, socom::EventMode) noexcept {
            subscribe_calls.fetch_add(1U, std::memory_order_acq_rel);
            entered_first_subscribe.Signal();
            if (!cycle_completed.WaitFor(kConcurrencyTimeout))
            {
                subscribe_wait_timed_out.store(true, std::memory_order_release);
            }
            return score::MakeUnexpected(socom::Error::kRuntimeErrorRequestRejected);
        })
        .WillOnce([&subscribe_calls](socom::EventId, socom::EventMode) noexcept {
            subscribe_calls.fetch_add(1U, std::memory_order_acq_rel);
            return score::Result<void>{};
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    PromiseGate worker_ready{};
    ScopedThread cycle_worker{};
    const ScopeExit unblock_on_exit{[&entered_first_subscribe, &cycle_completed]() noexcept {
        entered_first_subscribe.Signal();
        cycle_completed.Signal();
    }};

    cycle_worker = ScopedThread{std::thread{[&callbacks,
                                             cc_ptr,
                                             &server_def,
                                             &worker_ready,
                                             entered = entered_first_subscribe.Future(),
                                             &cycle_completed,
                                             &cycle_worker_timed_out]() {
        worker_ready.Signal();
        if (entered.wait_for(kConcurrencyTimeout) != std::future_status::ready)
        {
            cycle_worker_timed_out.store(true, std::memory_order_release);
            cycle_completed.Signal();
            return;
        }
        callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
        callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
        cycle_completed.Signal();
    }}};
    ASSERT_TRUE(worker_ready.WaitFor(kConcurrencyTimeout));

    prepared.peer_handlers->at(0)(true);
    cycle_worker.Join();

    EXPECT_FALSE(subscribe_wait_timed_out.load(std::memory_order_acquire));
    EXPECT_FALSE(cycle_worker_timed_out.load(std::memory_order_acquire));
    EXPECT_EQ(subscribe_calls.load(std::memory_order_acquire), 2U);
}

TEST_F(ProviderServiceBindingTest, SynchronousEventDeliveryInsideSubscribeEventSucceedsWithoutDeadlock)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered ProviderServiceBinding whose SOCom SubscribeEvent synchronously allocates and delivers an "
                "event update",
                "Peer interest becomes true and triggers SubscribeEvent",
                "The synchronous event update is framed and sent over mw::com without deadlocking");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});

    alignas(kSampleAlignment) std::array<std::byte, kDefaultEvent0SampleSize> sample_buffer{};
    sample_buffer.fill(kGarbageFillByte);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&sample_buffer](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample_buffer.data(), std::move(guard));
        });

    const void* sent_sample_ptr{nullptr};
    EXPECT_CALL(*prepared.events[0], Send(_, _))
        .WillOnce([&sent_sample_ptr](
                      score::mw::com::impl::SampleAllocateePtr<void> sample,
                      const std::optional<score::mw::com::impl::GenericSkeletonEventBinding::SendTraceCallback>&) {
            sent_sample_ptr = sample.Get();
            return score::Result<void>{};
        });

    EXPECT_CALL(*cc_ptr, SubscribeEvent(kSocomEvent0, socom::EventMode::kUpdate))
        .WillOnce([&callbacks, cc_ptr](const socom::EventId event_id, socom::EventMode) noexcept {
            auto alloc = callbacks.on_event_payload_allocate(*cc_ptr, event_id);
            if (alloc.has_value())
            {
                std::copy(kSignBitPayload.begin(), kSignBitPayload.end(), alloc->WritableData().begin());
                static_cast<void>(alloc->Shrink(kSignBitPayload.size()));
                callbacks.on_event_update(*cc_ptr, event_id, std::move(*alloc));
            }
            return score::Result<void>{};
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));
    prepared.peer_handlers->at(0)(true);

    EXPECT_EQ(sent_sample_ptr, sample_buffer.data());
    EXPECT_THAT(score::cpp::span<const std::byte>(sample_buffer.data(), kPayloadLengthFieldSize),
                ElementsAreArray(kExpectedLength4Prefix));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample_buffer.data() + kReservedPrefixOffset, kReservedPrefixSize),
                ElementsAreArray(kExpectedReservedZeros));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample_buffer.data() + kSamplePrefixSize, kSignBitVectorLength),
                ElementsAreArray(kSignBitPayload));
}

// ============================================================================
// 4. Multi-event zero-copy allocation, wire prefix, and cross-event isolation
// ============================================================================

TEST_F(ProviderServiceBindingTest, AllocateRejectsOutOfRangeEventAndAllocationFailures)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_NoExceptionsAndErrorReporting",
                "An offered two-event ProviderServiceBinding receiving out-of-range and failing Allocate requests",
                "on_event_payload_allocate is called with an unknown event ID, an allocation error, and a null sample",
                "kLogicErrorUnknownEvent and kRuntimeErrorSampleAllocationFailed are returned cleanly");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce(Return(score::MakeUnexpected(score::mw::com::impl::ComErrc::kSampleAllocationFailure)))
        .WillOnce([](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(nullptr, std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // 1. Out-of-range event_id == config.events.size() (2).
    auto unknown_res = callbacks.on_event_payload_allocate(*cc_ptr, kOutOfRangeTwoEventId);
    ASSERT_FALSE(unknown_res.has_value());
    EXPECT_EQ(unknown_res.error(), MwComBindingError::kLogicErrorUnknownEvent);

    // 2. Allocate() returns ComErrc::kSampleAllocationFailure.
    auto alloc_err_res = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_FALSE(alloc_err_res.has_value());
    EXPECT_EQ(alloc_err_res.error(), MwComBindingError::kRuntimeErrorSampleAllocationFailed);

    // 3. Allocate() returns a null sample pointer.
    auto null_ptr_res = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_FALSE(null_ptr_res.has_value());
    EXPECT_EQ(null_ptr_res.error(), MwComBindingError::kRuntimeErrorSampleAllocationFailed);
}

TEST_F(ProviderServiceBindingTest, AllocateExposesZeroCopyPayloadAtPrefixOffsetWithExactMaxPayloadSize)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered two-event ProviderServiceBinding with distinct payload sizes",
                "on_event_payload_allocate is called for event 0 and event 1",
                "Each WritablePayload points directly at sample + 8 with exact max_payload_size excluding alignment "
                "padding");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    alignas(kSampleAlignment) std::array<std::byte, kTwoEvent0SampleSize> sample0{};
    alignas(kSampleAlignment) std::array<std::byte, kTwoEvent1SampleSize> sample1{};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&sample0](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample0.data(), std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_))
        .WillOnce([&sample1](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample1.data(), std::move(guard));
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // Event 0: sample_size = 32, addressed = 28 -> WritableData starts at sample0 + 8 with exact size 20
    // (excluding the 4 alignment-padding bytes [28..31]).
    auto payload0_res = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(payload0_res.has_value());
    EXPECT_EQ(payload0_res->WritableData().data(), sample0.data() + kSamplePrefixSize);
    EXPECT_EQ(payload0_res->WritableData().size(), kTwoEvent0MaxPayload);
    EXPECT_EQ(payload0_res->Data().data(), sample0.data() + kSamplePrefixSize);
    EXPECT_EQ(payload0_res->Data().size(), kTwoEvent0MaxPayload);
    EXPECT_FALSE(payload0_res->Shrink(kTwoEvent0OversizedPayload));
    EXPECT_EQ(payload0_res->Data().size(), kTwoEvent0MaxPayload);

    // Event 1: sample_size = 16, addressed = 12 -> WritableData starts at sample1 + 8 with exact size 4
    // (excluding the 4 alignment-padding bytes [12..15]).
    auto payload1_res = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent1);
    ASSERT_TRUE(payload1_res.has_value());
    EXPECT_EQ(payload1_res->WritableData().data(), sample1.data() + kSamplePrefixSize);
    EXPECT_EQ(payload1_res->WritableData().size(), kTwoEvent1MaxPayload);
    EXPECT_NE(payload1_res->WritableData().data(), payload0_res->WritableData().data());
}

TEST_F(ProviderServiceBindingTest, EventUpdateWritesHostLengthZeroesReservedBytesAndPreservesSignBitPayload)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered two-event ProviderServiceBinding with pre-filled sample buffers",
                "on_event_update forwards a 4-byte sign-bit payload, a 20-byte max payload, and a 0-byte payload",
                "The 8-byte prefix encodes exact length and zero reserved bytes while payload and tail bytes remain "
                "exact");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    alignas(kSampleAlignment) std::array<std::byte, kTwoEvent0SampleSize> sample0_signbit{};
    sample0_signbit.fill(kGarbageFillByte);

    alignas(kSampleAlignment) std::array<std::byte, kTwoEvent0SampleSize> sample0_full{};
    sample0_full.fill(kFullFillByte);

    alignas(kSampleAlignment) std::array<std::byte, kTwoEvent1SampleSize> sample1_empty{};
    sample1_empty.fill(kAltFillByte);

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&sample0_signbit](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample0_signbit.data(), std::move(guard));
        })
        .WillOnce([&sample0_full](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample0_full.data(), std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_))
        .WillOnce([&sample1_empty](score::mw::com::impl::SampleAllocateeGuard guard) {
            return score::testing::MakeAllocatedSample(sample1_empty.data(), std::move(guard));
        });

    std::vector<const void*> event0_sent_ptrs{};
    EXPECT_CALL(*prepared.events[0], Send(_, _))
        .Times(2)
        .WillRepeatedly(
            [&event0_sent_ptrs](
                score::mw::com::impl::SampleAllocateePtr<void> sample,
                const std::optional<score::mw::com::impl::GenericSkeletonEventBinding::SendTraceCallback>&) {
                event0_sent_ptrs.push_back(sample.Get());
                return score::Result<void>{};
            });

    const void* event1_sent_ptr{nullptr};
    EXPECT_CALL(*prepared.events[1], Send(_, _))
        .WillOnce([&event1_sent_ptr](
                      score::mw::com::impl::SampleAllocateePtr<void> sample,
                      const std::optional<score::mw::com::impl::GenericSkeletonEventBinding::SendTraceCallback>&) {
            event1_sent_ptr = sample.Get();
            return score::Result<void>{};
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // 1. Pre-filled 0xDD sample on event 0 with 4-byte sign-bit payload {0x00, 0x7F, 0x80, 0xFF}.
    auto signbit_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(signbit_alloc.has_value());
    std::copy(kSignBitPayload.begin(), kSignBitPayload.end(), signbit_alloc->WritableData().begin());
    ASSERT_TRUE(signbit_alloc->Shrink(kSignBitPayload.size()));
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*signbit_alloc));

    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_signbit.data(), kPayloadLengthFieldSize),
                ElementsAreArray(kExpectedLength4Prefix));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_signbit.data() + kReservedPrefixOffset, kReservedPrefixSize),
                ElementsAreArray(kExpectedReservedZeros));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_signbit.data() + kSamplePrefixSize, kSignBitVectorLength),
                ElementsAreArray(kSignBitPayload));
    const score::cpp::span<const std::byte> signbit_tail{
        sample0_signbit.data() + kSamplePrefixSize + kSignBitPayload.size(),
        kTwoEvent0SampleSize - (kSamplePrefixSize + kSignBitPayload.size()),
    };
    ASSERT_EQ(signbit_tail.size(), kSignBitTailSize);
    EXPECT_THAT(signbit_tail, Each(kGarbageFillByte));

    // 2. Exact max_payload_size (20 bytes) on event 0 leaves alignment padding [28..31] untouched.
    auto full_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(full_alloc.has_value());
    std::copy(kPinned20BytePayload.begin(), kPinned20BytePayload.end(), full_alloc->WritableData().begin());
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*full_alloc));

    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_full.data(), kPayloadLengthFieldSize),
                ElementsAreArray(kExpectedLength20Prefix));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_full.data() + kReservedPrefixOffset, kReservedPrefixSize),
                ElementsAreArray(kExpectedReservedZeros));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample0_full.data() + kSamplePrefixSize, kTwoEvent0MaxPayload),
                ElementsAreArray(kPinned20BytePayload));
    const score::cpp::span<const std::byte> full_padding{
        sample0_full.data() + kSamplePrefixSize + kTwoEvent0MaxPayload,
        kTwoEvent0SampleSize - (kSamplePrefixSize + kTwoEvent0MaxPayload),
    };
    ASSERT_EQ(full_padding.size(), kTwoEvent0AlignmentPaddingSize);
    EXPECT_THAT(full_padding, Each(kFullFillByte));

    // 3. Zero-byte payload boundary on event 1 writes 0 length and zeroes reserved bytes [4..7].
    auto empty_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent1);
    ASSERT_TRUE(empty_alloc.has_value());
    ASSERT_TRUE(empty_alloc->Shrink(kZeroPayloadCount));
    callbacks.on_event_update(*cc_ptr, kSocomEvent1, std::move(*empty_alloc));

    EXPECT_THAT(score::cpp::span<const std::byte>(sample1_empty.data(), kPayloadLengthFieldSize),
                ElementsAreArray(kExpectedLength0Prefix));
    EXPECT_THAT(score::cpp::span<const std::byte>(sample1_empty.data() + kReservedPrefixOffset, kReservedPrefixSize),
                ElementsAreArray(kExpectedReservedZeros));
    const score::cpp::span<const std::byte> empty_tail{
        sample1_empty.data() + kSamplePrefixSize,
        kTwoEvent1SampleSize - kSamplePrefixSize,
    };
    ASSERT_EQ(empty_tail.size(), kTwoEvent1EmptyTailSize);
    EXPECT_THAT(empty_tail, Each(kAltFillByte));

    ASSERT_EQ(event0_sent_ptrs.size(), 2U);
    EXPECT_EQ(event0_sent_ptrs[0], sample0_signbit.data());
    EXPECT_EQ(event0_sent_ptrs[1], sample0_full.data());
    EXPECT_EQ(event1_sent_ptr, sample1_empty.data());
}

TEST_F(ProviderServiceBindingTest, EventUpdateDropsCrossEventPayloads)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered two-event ProviderServiceBinding",
                "A payload allocated for event 0 is submitted to event 1 and vice versa",
                "Both cross-event updates are dropped without calling Send and their slots are released");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    bool cross_0_to_1_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> cross_0_to_1_buf{{}, &cross_0_to_1_released, nullptr};

    bool cross_1_to_0_released{false};
    TrackedSampleBuffer<kTwoEvent1SampleSize> cross_1_to_0_buf{{}, &cross_1_to_0_released, nullptr};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&cross_0_to_1_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(cross_0_to_1_buf, std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_))
        .WillOnce([&cross_1_to_0_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(cross_1_to_0_buf, std::move(guard));
        });

    EXPECT_CALL(*prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*prepared.events[1], Send(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // 1. Cross-event payload confusion (allocated on event 0, shrunk to 4 B <= event 1's max 4 B,
    //    then submitted to event 1): MUST be rejected without calling Send() on either event.
    {
        auto alloc0 = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
        ASSERT_TRUE(alloc0.has_value());
        ASSERT_TRUE(alloc0->Shrink(kTwoEvent1MaxPayload));
        EXPECT_FALSE(cross_0_to_1_released);
        callbacks.on_event_update(*cc_ptr, kSocomEvent1, std::move(*alloc0));
        EXPECT_TRUE(cross_0_to_1_released);
    }

    // 2. Reverse cross-event payload confusion (allocated on event 1, submitted to event 0).
    {
        auto alloc1 = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent1);
        ASSERT_TRUE(alloc1.has_value());
        EXPECT_FALSE(cross_1_to_0_released);
        callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*alloc1));
        EXPECT_TRUE(cross_1_to_0_released);
    }
}

TEST_F(ProviderServiceBindingTest, EventUpdateDropsUnallocatedForeignAndOutOfRangeEventPayloads)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "Two offered ProviderServiceBinding instances",
                "on_event_update receives out-of-range event IDs, unallocated payloads, and a payload from a foreign "
                "binding",
                "All invalid payloads are dropped without calling Send and allocated slots are released");

    const auto config = MakeTwoEventProviderConfig();
    auto foreign_config = MakeTwoEventProviderConfig();
    foreign_config.instance_specifier = std::string{kSecondBridgedSpecifier};
    foreign_config.service_id = kSecondServiceId;

    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    auto foreign_prepared = ExpectPreparedSkeleton(foreign_config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);
    ASSERT_EQ(foreign_prepared.events.size(), 2U);

    bool oob_event_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> oob_event_buf{{}, &oob_event_released, nullptr};

    bool foreign_event_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> foreign_event_buf{{}, &foreign_event_released, nullptr};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);
    socom::ClientConnector::Callbacks foreign_callbacks{};
    auto* const foreign_cc_ptr = ExpectClientConnectorCreated(&foreign_callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&oob_event_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(oob_event_buf, std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_)).Times(0);
    EXPECT_CALL(*prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*prepared.events[1], Send(_, _)).Times(0);

    EXPECT_CALL(*foreign_prepared.events[0], Allocate(_))
        .WillOnce([&foreign_event_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(foreign_event_buf, std::move(guard));
        });
    EXPECT_CALL(*foreign_prepared.events[1], Allocate(_)).Times(0);
    EXPECT_CALL(*foreign_prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*foreign_prepared.events[1], Send(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    auto foreign_binding_res = ProviderServiceBinding::Create(socom_runtime_, foreign_config);
    ASSERT_TRUE(foreign_binding_res.has_value());
    auto foreign_binding = std::move(*foreign_binding_res);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));
    foreign_callbacks.on_service_state_change(
        *foreign_cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(foreign_config));

    // 1. Out-of-range event_id on on_event_update drops and releases the allocated slot.
    {
        auto alloc_oob = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
        ASSERT_TRUE(alloc_oob.has_value());
        callbacks.on_event_update(*cc_ptr, kOutOfRangeTwoEventId, std::move(*alloc_oob));
    }
    EXPECT_TRUE(oob_event_released);

    // 2. Unallocated EmptyPayload() and unallocated span payload without AllocatedSample drop.
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, socom::EmptyPayload());
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, socom::Payload{kSignBitPayload});

    // 3. Foreign-binding payload (matching event_id, epoch, and size, but different owner) drops
    //    without calling Send() on either binding and releases its sample slot.
    {
        auto foreign_alloc = foreign_callbacks.on_event_payload_allocate(*foreign_cc_ptr, kSocomEvent0);
        ASSERT_TRUE(foreign_alloc.has_value());
        EXPECT_FALSE(foreign_event_released);
        callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*foreign_alloc));
        EXPECT_TRUE(foreign_event_released);
    }
}

TEST_F(ProviderServiceBindingTest, EventUpdateDropsPayloadExceedingMaxPayloadSize)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered ProviderServiceBinding with a 20-byte max payload size",
                "Shrink attempts to expand past 20 bytes and a spoofed 21-byte payload is submitted",
                "Shrink refuses expansion and the oversized payload is dropped without calling Send");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    bool bounded_alloc_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> bounded_alloc_buf{{}, &bounded_alloc_released, nullptr};

    bool spoofed_oversized_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> spoofed_oversized_buf{{}, &spoofed_oversized_released, nullptr};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&bounded_alloc_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(bounded_alloc_buf, std::move(guard));
        });
    EXPECT_CALL(*prepared.events[1], Allocate(_)).Times(0);
    EXPECT_CALL(*prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*prepared.events[1], Send(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // 1. Allocated WritablePayload is capped at max_payload_size (20 B) and refuses to expand into
    //    the 4-byte alignment padding [28..31].
    {
        auto alloc_bounded = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
        ASSERT_TRUE(alloc_bounded.has_value());
        EXPECT_FALSE(alloc_bounded->Shrink(kTwoEvent0OversizedPayload));
        EXPECT_EQ(alloc_bounded->Data().size(), kTwoEvent0MaxPayload);
    }
    EXPECT_TRUE(bounded_alloc_released);

    // 2. Spoofed Payload carrying a raw SampleAllocateePtr<void> and a 21-byte span
    //    (max_payload_size + 1) is rejected without calling Send() and releases the sample slot.
    std::array<std::byte, kTwoEvent0OversizedPayload> oversized_bytes{};
    oversized_bytes.fill(kOversizedFillByte);
    auto spoofed_sample = MakeTrackedAllocatedSample(spoofed_oversized_buf, {});
    ASSERT_TRUE(spoofed_sample.has_value());
    EXPECT_FALSE(spoofed_oversized_released);
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, socom::Payload{oversized_bytes, std::move(*spoofed_sample)});
    EXPECT_TRUE(spoofed_oversized_released);
}

TEST_F(ProviderServiceBindingTest, AbandoningOrMovingAllocatedPayloadTransfersAndReleasesSampleSlotExactlyOnce)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered ProviderServiceBinding allocating zero-copy WritablePayloads",
                "One allocated payload is abandoned directly and another is moved into a Payload before destruction",
                "Each underlying LoLa sample slot is released exactly once at the final owner's destruction");

    const auto config = MakeTwoEventProviderConfig();
    auto prepared = ExpectPreparedSkeleton(config, {kTwoEvent0SampleSize, kTwoEvent1SampleSize});
    ASSERT_EQ(prepared.events.size(), 2U);

    bool abandoned_released{false};
    TrackedSampleBuffer<kTwoEvent0SampleSize> buf_abandoned{{}, &abandoned_released, nullptr};

    bool moved_released{false};
    std::vector<std::string> moved_release_trace{};
    TrackedSampleBuffer<kTwoEvent0SampleSize> buf_moved{{}, &moved_released, &moved_release_trace};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*prepared.events[0], Allocate(_))
        .WillOnce([&buf_abandoned](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(buf_abandoned, std::move(guard));
        })
        .WillOnce([&buf_moved](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(buf_moved, std::move(guard));
        });
    EXPECT_CALL(*prepared.events[0], Send(_, _)).Times(0);
    EXPECT_CALL(*prepared.events[1], Send(_, _)).Times(0);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // 1. Abandoning WritablePayload without sending immediately returns the slot to LoLa.
    {
        auto abandoned = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
        ASSERT_TRUE(abandoned.has_value());
        EXPECT_FALSE(abandoned_released);
    }
    EXPECT_TRUE(abandoned_released);

    // 2. Moving WritablePayload into Payload transfers inline slot ownership without premature
    //    release on source destruction, and releases the slot once when Payload is destroyed.
    {
        std::optional<socom::Payload> moved_into_payload{};
        {
            auto source = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
            ASSERT_TRUE(source.has_value());
            moved_into_payload.emplace(std::move(*source));
            EXPECT_FALSE(moved_released);
        }
        EXPECT_FALSE(moved_released);
        EXPECT_TRUE(moved_release_trace.empty());

        moved_into_payload.reset();
        EXPECT_TRUE(moved_released);
        ASSERT_EQ(moved_release_trace.size(), 1U);
        EXPECT_EQ(moved_release_trace[0], "allocation_released");
    }
}

// ============================================================================
// 5. Destruction teardown order & multithreaded synchronization
// ============================================================================

TEST_F(ProviderServiceBindingTest, DestructorTearsDownConnectorActiveOfferAndHandlersInOrder)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "An offered ProviderServiceBinding",
                "The binding is destroyed",
                "Teardown destroys the SOCom client connector, calls StopOfferService, and unsets skeleton handlers "
                "strictly in that LoLa-safe order");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto prepared = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ASSERT_EQ(prepared.events.size(), 1U);

    std::vector<std::string> teardown_trace{};

    socom::ClientConnector::Callbacks callbacks{};
    auto cc_mock = std::make_unique<DestructorTrackingClientConnectorMock>(&teardown_trace);
    auto* const cc_ptr = cc_mock.get();
    EXPECT_CALL(socom_runtime_, MakeClientConnector(_, _, _))
        .InSequence(GetClientConnectorSequence())
        .WillOnce([cc = std::move(cc_mock), &callbacks](
                      socom::ServiceInterfaceDefinition,
                      socom::ServiceInstance,
                      socom::ClientConnector::Callbacks cb) mutable -> score::Result<socom::ClientConnector::Uptr> {
            callbacks = std::move(cb);
            return std::move(cc);
        })
        .RetiresOnSaturation();

    EXPECT_CALL(*prepared.skeleton, PrepareStopOffer(_))
        .WillOnce(
            [&teardown_trace](std::optional<score::mw::com::impl::SkeletonBinding::UnregisterShmObjectTraceCallback>) {
                teardown_trace.emplace_back("stop_offer");
            });
    EXPECT_CALL(*prepared.events[0], UnsetReceiveHandlerRegistrationChangedHandler())
        .WillOnce([&teardown_trace]() noexcept {
            teardown_trace.emplace_back("handler_unset");
            return score::Result<void>{};
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));
    EXPECT_TRUE(teardown_trace.empty());

    binding.reset();

    ASSERT_EQ(teardown_trace.size(), 3U);
    EXPECT_THAT(teardown_trace, ElementsAre("connector_destroyed", "stop_offer", "handler_unset"));
}

TEST_F(ProviderServiceBindingTest, NotAvailableAndReofferRejectStaleEpochPayloadsAcrossRecreatedAndRetainedSkeletons)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "A ProviderServiceBinding across skeleton teardown/recreation and retained-skeleton re-offer",
                "Payloads allocated before kNotAvailable are submitted while unavailable or after re-offer alongside a "
                "fresh payload",
                "Stale-epoch payloads are dropped and released while the fresh payload under the active epoch is sent");

    const auto config = MakeServiceConfig(Role::kProvider);
    auto first_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    auto second_skeleton = ExpectPreparedSkeleton(config, {kDefaultEvent0SampleSize});
    ASSERT_EQ(first_skeleton.events.size(), 1U);
    ASSERT_EQ(second_skeleton.events.size(), 1U);

    bool first_abandoned_released{false};
    TrackedSampleBuffer<kDefaultEvent0SampleSize> first_abandoned_buf{{}, &first_abandoned_released, nullptr};

    bool stale_unavail_released{false};
    TrackedSampleBuffer<kDefaultEvent0SampleSize> stale_unavail_buf{{}, &stale_unavail_released, nullptr};

    bool stale_retained_released{false};
    TrackedSampleBuffer<kDefaultEvent0SampleSize> stale_retained_buf{{}, &stale_retained_released, nullptr};

    bool fresh_valid_released{false};
    TrackedSampleBuffer<kDefaultEvent0SampleSize> fresh_valid_buf{{}, &fresh_valid_released, nullptr};

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);

    EXPECT_CALL(*first_skeleton.events[0], Allocate(_))
        .WillOnce([&first_abandoned_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(first_abandoned_buf, std::move(guard));
        });
    EXPECT_CALL(*first_skeleton.events[0], Send(_, _)).Times(0);

    EXPECT_CALL(*second_skeleton.events[0], Allocate(_))
        .WillOnce([&stale_unavail_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(stale_unavail_buf, std::move(guard));
        })
        .WillOnce([&stale_retained_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(stale_retained_buf, std::move(guard));
        })
        .WillOnce([&fresh_valid_buf](score::mw::com::impl::SampleAllocateeGuard guard) {
            return MakeTrackedAllocatedSample(fresh_valid_buf, std::move(guard));
        });

    const void* sent_sample_ptr{nullptr};
    EXPECT_CALL(*second_skeleton.events[0], Send(_, _))
        .WillOnce([&sent_sample_ptr](
                      score::mw::com::impl::SampleAllocateePtr<void> sample,
                      const std::optional<score::mw::com::impl::GenericSkeletonEventBinding::SendTraceCallback>&) {
            sent_sample_ptr = sample.Get();
            return score::Result<void>{};
        });

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);

    // 1. Producer releases in-flight WritablePayload before disabling its SOCom server connector;
    //    with wanted_by_peer == false, kNotAvailable destroys first_skeleton cleanly, and
    //    subsequent allocate / update while unavailable fail / drop safely.
    {
        auto first_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
        ASSERT_TRUE(first_alloc.has_value());
        EXPECT_FALSE(first_abandoned_released);
    }
    EXPECT_TRUE(first_abandoned_released);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
    auto unavail_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_FALSE(unavail_alloc.has_value());
    EXPECT_EQ(unavail_alloc.error(), MwComBindingError::kRuntimeErrorSampleAllocationFailed);
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, socom::Payload{kSignBitPayload});

    // 2. Recreating second_skeleton on kAvailable offers under a new epoch. With wanted_by_peer ==
    //    true, kNotAvailable retains second_skeleton; submitting a payload while unavailable or
    //    after re-offering under the next epoch rejects both stale payloads and releases their
    //    slots.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    auto stale_unavail = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    auto stale_retained = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(stale_unavail.has_value());
    ASSERT_TRUE(stale_retained.has_value());

    ASSERT_FALSE(second_skeleton.peer_handlers->at(0).empty());
    second_skeleton.peer_handlers->at(0)(true);
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);

    EXPECT_FALSE(stale_unavail_released);
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*stale_unavail));
    EXPECT_TRUE(stale_unavail_released);

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    EXPECT_FALSE(stale_retained_released);
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*stale_retained));
    EXPECT_TRUE(stale_retained_released);
    EXPECT_EQ(sent_sample_ptr, nullptr);

    // 3. Fresh allocation under the active offer epoch succeeds (valid -> stale rejected -> valid).
    auto fresh_valid = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(fresh_valid.has_value());
    ASSERT_TRUE(fresh_valid->Shrink(kSignBitPayload.size()));
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*fresh_valid));
    EXPECT_EQ(sent_sample_ptr, fresh_valid_buf.bytes.data());
    EXPECT_TRUE(fresh_valid_released);
}

TEST_F(ProviderServiceBindingTest, ConcurrentStateInterestAndPayloadOperationsSynchronizeSafely)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "A two-event ProviderServiceBinding exercised concurrently by state, peer-interest, and payload "
                "workers",
                "Three threads hammer availability transitions, peer interest toggles, and payload allocation/updates "
                "simultaneously",
                "All concurrent operations complete race-free, a final sample sends cleanly, and zero sample slots "
                "leak");

    const auto config = MakeTwoEventProviderConfig();
    StubProviderEventsResolved(config);

    // Declared before binding and worker threads so backing sample memory outlives all workers
    // even when kNotAvailable clears parked SampleAllocateePtrs mid-copy.
    auto sample_arena = std::make_shared<ConcurrentSampleArena>();
    auto callback_mutex = std::make_shared<std::mutex>();
    auto shared_peer_callback0 = std::make_shared<score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback>();
    auto shared_peer_callback1 = std::make_shared<score::mw::com::impl::ReceiveHandlerRegistrationChangedCallback>();
    std::atomic<std::size_t> sent_count{0U};

    ON_CALL(GetSkeletonBindingFactoryMock(), Create(_))
        .WillByDefault([](const score::mw::com::impl::InstanceIdentifier&) noexcept {
            return std::make_unique<ConcurrentFakeSkeleton>();
        });
    ON_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, _, kEvent0, _))
        .WillByDefault([sample_arena, callback_mutex, shared_peer_callback0, &sent_count](
                           const score::mw::com::impl::InstanceIdentifier&,
                           score::mw::com::impl::SkeletonBinding&,
                           std::string_view,
                           score::memory::DataTypeSizeInfo) {
            return std::make_unique<ConcurrentFakeSkeletonEvent>(
                kTwoEvent0SampleSize, sample_arena, callback_mutex, shared_peer_callback0, &sent_count);
        });
    ON_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, _, kEvent1, _))
        .WillByDefault([sample_arena, callback_mutex, shared_peer_callback1, &sent_count](
                           const score::mw::com::impl::InstanceIdentifier&,
                           score::mw::com::impl::SkeletonBinding&,
                           std::string_view,
                           score::memory::DataTypeSizeInfo) {
            return std::make_unique<ConcurrentFakeSkeletonEvent>(
                kTwoEvent1SampleSize, sample_arena, callback_mutex, shared_peer_callback1, &sent_count);
        });

    socom::ClientConnector::Callbacks callbacks{};
    socom::ClientConnector* cc_ptr{nullptr};
    EXPECT_CALL(socom_runtime_, MakeClientConnector(_, _, _))
        .InSequence(GetClientConnectorSequence())
        .WillOnce([&callbacks, &cc_ptr](
                      socom::ServiceInterfaceDefinition definition,
                      socom::ServiceInstance instance,
                      socom::ClientConnector::Callbacks cb) -> score::Result<socom::ClientConnector::Uptr> {
            auto fake_cc = std::make_unique<ConcurrentFakeClientConnector>(std::move(definition), std::move(instance));
            cc_ptr = fake_cc.get();
            callbacks = std::move(cb);
            return fake_cc;
        })
        .RetiresOnSaturation();

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    ASSERT_NE(cc_ptr, nullptr);
    const auto server_def = MakeServerDefinition(config);

    PromiseGate start_gate{};
    PromiseGate all_ready_gate{};
    std::atomic<std::size_t> ready_workers{0U};
    std::atomic<bool> start_gate_timed_out{false};

    auto wait_for_start =
        [&ready_workers, &all_ready_gate, &start_gate_timed_out](std::shared_future<void> start_future) -> bool {
        if (ready_workers.fetch_add(1U, std::memory_order_acq_rel) == (kConcurrentWorkerCount - 1U))
        {
            all_ready_gate.Signal();
        }
        if (start_future.wait_for(kConcurrencyTimeout) != std::future_status::ready)
        {
            start_gate_timed_out.store(true, std::memory_order_release);
            return false;
        }
        return true;
    };

    // Models SOCom's EnabledServerConnector::Disable() contract: local producers complete or
    // drop in-flight WritablePayloads before Disable() delivers ServiceState::kNotAvailable,
    // because GenericSkeleton::~GenericSkeleton() aborts if a SampleAllocateePtr outlives it.
    std::shared_mutex producer_session_mutex{};

    ScopedThread state_worker{};
    ScopedThread interest_worker{};
    ScopedThread payload_worker{};
    const ScopedGateSignaler unblock_workers_on_exit{start_gate};

    state_worker = ScopedThread{std::thread{[&callbacks,
                                             cc_ptr,
                                             &server_def,
                                             &producer_session_mutex,
                                             &wait_for_start,
                                             start_future = start_gate.Future()]() {
        if (!wait_for_start(start_future))
        {
            return;
        }
        for (std::size_t iter = 0U; iter < kConcurrentIterations; ++iter)
        {
            callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
            std::this_thread::yield();
            {
                const std::unique_lock<std::shared_mutex> producer_lock{producer_session_mutex};
                callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
            }
            std::this_thread::yield();
        }
    }}};

    interest_worker = ScopedThread{std::thread{[callback_mutex,
                                                shared_peer_callback0,
                                                shared_peer_callback1,
                                                &wait_for_start,
                                                start_future = start_gate.Future()]() {
        if (!wait_for_start(start_future))
        {
            return;
        }
        for (std::size_t iter = 0U; iter < kConcurrentIterations; ++iter)
        {
            const bool wanted = (iter < (kConcurrentIterations / 2U)) && ((iter % 2U) == 0U);
            {
                const std::lock_guard<std::mutex> lock{*callback_mutex};
                if (!shared_peer_callback0->empty())
                {
                    (*shared_peer_callback0)(wanted);
                }
                if (!shared_peer_callback1->empty())
                {
                    (*shared_peer_callback1)(false);
                }
            }
            std::this_thread::yield();
        }
    }}};

    payload_worker = ScopedThread{std::thread{
        [&callbacks, cc_ptr, &producer_session_mutex, &wait_for_start, start_future = start_gate.Future()]() {
            if (!wait_for_start(start_future))
            {
                return;
            }
            for (std::size_t iter = 0U; iter < kConcurrentIterations; ++iter)
            {
                const auto target_event = ((iter % 2U) == 0U) ? kSocomEvent0 : kSocomEvent1;
                const std::shared_lock<std::shared_mutex> producer_lock{producer_session_mutex};
                auto alloc = callbacks.on_event_payload_allocate(*cc_ptr, target_event);
                if (alloc.has_value())
                {
                    std::copy(kSignBitPayload.begin(), kSignBitPayload.end(), alloc->WritableData().begin());
                    static_cast<void>(alloc->Shrink(kSignBitPayload.size()));
                    if ((iter % 4U) != 3U)
                    {
                        callbacks.on_event_update(*cc_ptr, target_event, std::move(*alloc));
                    }
                }
                else
                {
                    callbacks.on_event_update(*cc_ptr, target_event, socom::Payload{kSignBitPayload});
                }
            }
        }}};

    ASSERT_TRUE(all_ready_gate.WaitFor(kConcurrencyTimeout));
    start_gate.Signal();

    state_worker.Join();
    interest_worker.Join();
    payload_worker.Join();
    ASSERT_FALSE(start_gate_timed_out.load(std::memory_order_acquire));

    // Final deterministic sanity check after concurrent storm: bring service available and send 1
    // event sample cleanly.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    auto final_alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(final_alloc.has_value());
    ASSERT_TRUE(final_alloc->Shrink(kZeroPayloadCount));
    const auto count_before_final = sent_count.load(std::memory_order_relaxed);
    callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(*final_alloc));
    EXPECT_EQ(sent_count.load(std::memory_order_relaxed), count_before_final + 1U);

    binding.reset();
    EXPECT_EQ(sample_arena->ActiveSlots(), 0U);
}

// Verifies that if SOCom reports kNotAvailable (with no subscribed mw::com peer) while
// on_event_update is mid-Send(), the binding waits for Send() and its sample allocation to
// finish before destroying the skeleton and its events, preventing use-after-free in Send().
TEST_F(ProviderServiceBindingTest, ConcurrentNotAvailableWaitsForInFlightSendBeforeDestroyingSkeleton)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ForwardsEventPayloads",
                "An offered ProviderServiceBinding with an in-flight Send call and no subscribed peer",
                "Another thread delivers kNotAvailable while Send is in progress",
                "Skeleton destruction waits until Send completes and releases all sample slots");

    const auto config = MakeServiceConfig(Role::kProvider);
    StubProviderEventsResolved(config);

    // Shared arena outlives the binding and tracks live SampleAllocateePtr slots so we can
    // verify the in-flight sample is released rather than leaked across concurrent withdrawal.
    auto sample_arena = std::make_shared<ConcurrentSampleArena>();
    PromiseGate withdraw_ready_gate{};
    PromiseGate entered_send_gate{};
    PromiseGate withdraw_invoking_gate{};
    PromiseGate release_send_gate{};
    std::atomic<bool> cancel_withdraw{false};
    std::atomic<bool> event_destroyed{false};
    std::atomic<bool> destroyed_during_send{false};

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_))
        .InSequence(GetSkeletonFactorySequence())
        .WillOnce([](const score::mw::com::impl::InstanceIdentifier&) noexcept {
            return std::make_unique<ConcurrentFakeSkeleton>();
        })
        .RetiresOnSaturation();
    EXPECT_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, _, kEvent0, _))
        .WillOnce([sample_arena,
                   &entered_send_gate,
                   withdraw_invoking_future = withdraw_invoking_gate.Future(),
                   &release_send_gate,
                   &event_destroyed,
                   &destroyed_during_send](const score::mw::com::impl::InstanceIdentifier&,
                                           score::mw::com::impl::SkeletonBinding&,
                                           std::string_view,
                                           score::memory::DataTypeSizeInfo) {
            return std::make_unique<BlockingSendSkeletonEvent>(kDefaultEvent0SampleSize,
                                                               sample_arena,
                                                               entered_send_gate,
                                                               withdraw_invoking_future,
                                                               release_send_gate,
                                                               event_destroyed,
                                                               destroyed_during_send);
        })
        .RetiresOnSaturation();

    socom::ClientConnector::Callbacks callbacks{};
    auto* const cc_ptr = ExpectClientConnectorCreated(&callbacks);
    ASSERT_NE(cc_ptr, nullptr);

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    const auto server_def = MakeServerDefinition(config);

    // Leave mw::com peer interest unsubscribed so kNotAvailable actually destroys the skeleton
    // instead of retaining it, and pre-allocate before spawning threads to isolate the race to
    // in-flight Send() vs skeleton teardown.
    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, server_def);
    auto alloc = callbacks.on_event_payload_allocate(*cc_ptr, kSocomEvent0);
    ASSERT_TRUE(alloc.has_value());
    ASSERT_TRUE(alloc->Shrink(kZeroPayloadCount));

    // Declare unblock_on_exit after the threads so reverse destruction order cancels withdrawal
    // and unblocks every gate before ~ScopedThread() joins on an early ASSERT_* failure.
    ScopedThread send_thread{};
    ScopedThread withdraw_thread{};
    const ScopeExit unblock_on_exit{
        [&cancel_withdraw, &entered_send_gate, &withdraw_invoking_gate, &release_send_gate]() noexcept {
            cancel_withdraw.store(true, std::memory_order_release);
            entered_send_gate.Signal();
            withdraw_invoking_gate.Signal();
            release_send_gate.Signal();
        }};

    // Pre-spawn withdraw_thread and wait until it is running so thread-creation latency
    // cannot delay withdrawal past the in-flight Send() window.
    withdraw_thread = ScopedThread{std::thread{[&callbacks,
                                                cc_ptr,
                                                &server_def,
                                                &withdraw_ready_gate,
                                                entered_future = entered_send_gate.Future(),
                                                &cancel_withdraw,
                                                &withdraw_invoking_gate]() {
        withdraw_ready_gate.Signal();
        if (entered_future.wait_for(kConcurrencyTimeout) != std::future_status::ready ||
            cancel_withdraw.load(std::memory_order_acquire))
        {
            return;
        }
        // Signal immediately before on_service_state_change because the binding's lock is
        // private, making call entry the closest observable point before withdrawal blocks.
        withdraw_invoking_gate.Signal();
        callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kNotAvailable, server_def);
    }}};
    ASSERT_TRUE(withdraw_ready_gate.WaitFor(kConcurrencyTimeout));

    send_thread = ScopedThread{std::thread{[&callbacks, cc_ptr, payload = std::move(*alloc)]() mutable {
        callbacks.on_event_update(*cc_ptr, kSocomEvent0, std::move(payload));
    }}};

    ASSERT_TRUE(entered_send_gate.WaitFor(kConcurrencyTimeout));
    ASSERT_TRUE(withdraw_invoking_gate.WaitFor(kConcurrencyTimeout));

    send_thread.Join();
    withdraw_thread.Join();

    // Both flags together prove skeleton destruction was deferred until Send() finished
    // rather than skipped, and zero active slots confirms the sample buffer was released.
    EXPECT_FALSE(destroyed_during_send.load(std::memory_order_acquire));
    EXPECT_TRUE(event_destroyed.load(std::memory_order_acquire));
    binding.reset();
    EXPECT_EQ(sample_arena->ActiveSlots(), 0U);
}

// Verifies C2: destroying ProviderServiceBinding while a concurrent mw::com notification thread
// fires subscription-change callbacks across client-connector reset and StopOfferService sets the
// stopping gate first, resets the SOCom connector, stops the offer (draining notifications), then
// unsets the unsynchronized skeleton handlers and destroys the skeleton, never calls
// SubscribeEvent/UnsubscribeEvent during teardown, and stays completely free of data races under
// ThreadSanitizer without any fake mutex around UnsetReceiveHandlerRegistrationChangedHandler().
TEST_F(ProviderServiceBindingTest, DestructorWithConcurrentPeerInterestResetsConnectorStopsOfferAndUnsetsHandlers)
{
    RecordTrace("GatewayIpcBinding.CR_GatewayIpcBinding_ConnectsServiceConnectors",
                "An offered two-event ProviderServiceBinding destroyed while a notification thread fires peer-interest "
                "callbacks across connector destruction and StopOfferService",
                "The binding is destroyed while concurrent callbacks fire on unsynchronized LoLa callback slots",
                "Teardown runs connector_destroying -> connector_destroyed -> stop_offer -> unset_event0 -> "
                "unset_event1 -> skeleton_destroyed with zero subscribe/unsubscribe calls during teardown and zero "
                "data races");

    const auto config = MakeTwoEventProviderConfig();
    StubProviderEventsResolved(config);

    auto sample_arena = std::make_shared<ConcurrentSampleArena>();
    auto slot0 = std::make_shared<UnsynchronizedPeerCallbackSlot>();
    auto slot1 = std::make_shared<UnsynchronizedPeerCallbackSlot>();
    TeardownRaceState state{};

    EXPECT_CALL(GetSkeletonBindingFactoryMock(), Create(_))
        .InSequence(GetSkeletonFactorySequence())
        .WillOnce([&state](const score::mw::com::impl::InstanceIdentifier&) {
            return std::make_unique<TeardownTrackingSkeleton>(state);
        })
        .RetiresOnSaturation();
    EXPECT_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, _, kEvent0, _))
        .WillOnce([sample_arena, slot0, &state](const score::mw::com::impl::InstanceIdentifier&,
                                                score::mw::com::impl::SkeletonBinding&,
                                                std::string_view,
                                                score::memory::DataTypeSizeInfo) {
            return std::make_unique<TeardownRaceSkeletonEvent>(
                kTwoEvent0SampleSize, sample_arena, "unset_event0", slot0, state, /*fail_unset=*/false);
        })
        .RetiresOnSaturation();
    EXPECT_CALL(GetGenericSkeletonEventFactoryMock(), Create(_, _, kEvent1, _))
        .WillOnce([sample_arena, slot1, &state](const score::mw::com::impl::InstanceIdentifier&,
                                                score::mw::com::impl::SkeletonBinding&,
                                                std::string_view,
                                                score::memory::DataTypeSizeInfo) {
            // Returning an error from Unset on event 1 confirms teardown still proceeds cleanly to
            // destroy the skeleton.
            return std::make_unique<TeardownRaceSkeletonEvent>(
                kTwoEvent1SampleSize, sample_arena, "unset_event1", slot1, state, /*fail_unset=*/true);
        })
        .RetiresOnSaturation();

    socom::ClientConnector::Callbacks callbacks{};
    socom::ClientConnector* cc_ptr{nullptr};
    EXPECT_CALL(socom_runtime_, MakeClientConnector(_, _, _))
        .InSequence(GetClientConnectorSequence())
        .WillOnce([&callbacks, &cc_ptr, &state](
                      socom::ServiceInterfaceDefinition definition,
                      socom::ServiceInstance instance,
                      socom::ClientConnector::Callbacks cb) -> score::Result<socom::ClientConnector::Uptr> {
            auto fake_cc =
                std::make_unique<TeardownRaceClientConnector>(std::move(definition), std::move(instance), state);
            cc_ptr = fake_cc.get();
            callbacks = std::move(cb);
            return fake_cc;
        })
        .RetiresOnSaturation();

    auto binding_res = ProviderServiceBinding::Create(socom_runtime_, config);
    ASSERT_TRUE(binding_res.has_value());
    auto binding = std::move(*binding_res);
    ASSERT_NE(cc_ptr, nullptr);

    // Reverse destruction order unblocks all gates before joining the worker or tearing down.
    ScopedThread notification_thread{};
    const ScopeExit unblock_on_exit{[&state]() noexcept {
        state.UnblockAll();
    }};

    callbacks.on_service_state_change(*cc_ptr, socom::ServiceState::kAvailable, MakeServerDefinition(config));

    // Subscribe event 0 before teardown so a concurrent false callback during teardown would call
    // UnsubscribeEvent(0), while event 1 stays unsubscribed so true would call SubscribeEvent(1).
    ASSERT_TRUE(slot0->Invoke(true));
    EXPECT_EQ(state.subscribe_before_teardown.load(std::memory_order_acquire), 1U);

    notification_thread = ScopedThread{std::thread{[slot0,
                                                    slot1,
                                                    &state,
                                                    entered_dtor = state.entered_connector_dtor.Future(),
                                                    entered_stop = state.entered_stop_offer.Future()]() {
        state.worker_ready.Signal();
        if (entered_dtor.wait_for(kConcurrencyTimeout) != std::future_status::ready)
        {
            state.worker_timed_out.store(true, std::memory_order_release);
            state.UnblockAll();
            return;
        }
        if (state.cancel_worker.load(std::memory_order_acquire))
        {
            state.UnblockAll();
            return;
        }
        // 1) Fire concurrent peer-interest callbacks while client_connector_ is being destroyed.
        if (slot0->Invoke(false))
        {
            state.connector_dtor_callbacks_invoked.fetch_add(1U, std::memory_order_relaxed);
        }
        if (slot1->Invoke(true))
        {
            state.connector_dtor_callbacks_invoked.fetch_add(1U, std::memory_order_relaxed);
        }
        state.connector_dtor_callbacks_done.Signal();

        if (entered_stop.wait_for(kConcurrencyTimeout) != std::future_status::ready)
        {
            state.worker_timed_out.store(true, std::memory_order_release);
            state.stop_offer_callbacks_done.Signal();
            return;
        }
        if (state.cancel_worker.load(std::memory_order_acquire))
        {
            state.stop_offer_callbacks_done.Signal();
            return;
        }
        // 2) Fire final peer-interest callbacks while StopOfferService() is draining notifications,
        //    then stop touching slot0/slot1 before StopOfferService() returns (matching real LoLa).
        if (slot0->Invoke(true))
        {
            state.stop_offer_callbacks_invoked.fetch_add(1U, std::memory_order_relaxed);
        }
        if (slot1->Invoke(false))
        {
            state.stop_offer_callbacks_invoked.fetch_add(1U, std::memory_order_relaxed);
        }
        state.stop_offer_callbacks_done.Signal();
    }}};
    ASSERT_TRUE(state.worker_ready.WaitFor(kConcurrencyTimeout));

    state.teardown_started.store(true, std::memory_order_release);
    binding.reset();
    notification_thread.Join();

    EXPECT_FALSE(state.connector_dtor_timed_out.load(std::memory_order_acquire));
    EXPECT_FALSE(state.stop_offer_timed_out.load(std::memory_order_acquire));
    EXPECT_FALSE(state.worker_timed_out.load(std::memory_order_acquire));
    EXPECT_EQ(state.connector_dtor_callbacks_invoked.load(std::memory_order_acquire), kExpectedTeardownCallbackCount);
    EXPECT_EQ(state.stop_offer_callbacks_invoked.load(std::memory_order_acquire), kExpectedTeardownCallbackCount);
    EXPECT_EQ(state.subscribe_before_teardown.load(std::memory_order_acquire), 1U);
    EXPECT_EQ(state.subscribe_during_teardown.load(std::memory_order_acquire), 0U);
    EXPECT_EQ(state.unsubscribe_during_teardown.load(std::memory_order_acquire), 0U);
    EXPECT_EQ(state.calls_during_connector_dtor.load(std::memory_order_acquire), 0U);
    EXPECT_EQ(state.stop_offer_count.load(std::memory_order_acquire), 1U);
    EXPECT_THAT(state.TraceSnapshot(),
                ElementsAre("connector_destroying",
                            "connector_destroyed",
                            "stop_offer",
                            "unset_event0",
                            "unset_event1",
                            "skeleton_destroyed"));
}

}  // namespace
}  // namespace score::gateway_ipc_binding::mw_com
