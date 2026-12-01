/********************************************************************************
 * Copyright (c) 2025 Contributors to the Eclipse Foundation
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
#ifndef SCORE_SOCOM_PAYLOAD_H
#define SCORE_SOCOM_PAYLOAD_H

#include <score/span.hpp>

#include <array>
#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

namespace score::socom
{

namespace detail
{

/// Stores optional, type-erased user data owned by a payload.
/// The value is stored inline and must fit in 128 bytes, have alignment no greater than
/// std::max_align_t, and be nothrow move constructible and destructible.
class PayloadUserData final
{
  public:
    PayloadUserData() = default;

    template <typename T, typename = std::enable_if_t<!std::is_same_v<std::decay_t<T>, PayloadUserData>>>
    explicit PayloadUserData(T&& user_data) noexcept
    {
        using UserDataType = std::remove_cv_t<std::remove_reference_t<T>>;
        static_assert(sizeof(UserDataType) <= kStorageSize, "Payload user data must fit in the inline storage");
        static_assert(alignof(UserDataType) <= alignof(std::max_align_t),
                      "Payload user data alignment exceeds the inline storage alignment");
        static_assert(std::is_nothrow_move_constructible<UserDataType>::value,
                      "Payload user data must be nothrow move constructible");
        static_assert(std::is_nothrow_destructible<UserDataType>::value,
                      "Payload user data must be nothrow destructible");
        static_assert(!std::is_lvalue_reference<T&&>::value,
                      "Payload user data must not be passed as an lvalue (use std::move)");

        ::new (static_cast<void*>(storage_.data())) UserDataType(std::forward<T>(user_data));
        ops_ = OperationsFor<UserDataType>();
    }

    ~PayloadUserData()
    {
        Reset();
    }

    PayloadUserData(const PayloadUserData&) = delete;
    PayloadUserData& operator=(const PayloadUserData&) = delete;

    PayloadUserData(PayloadUserData&& other) noexcept
    {
        MoveFrom(other);
    }

    PayloadUserData& operator=(PayloadUserData&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            MoveFrom(other);
        }
        return *this;
    }

    template <typename T>
    [[nodiscard]] T* Get() noexcept
    {
        using UserDataType = std::remove_cv_t<T>;
        if (ops_ != OperationsFor<UserDataType>())
        {
            return nullptr;
        }
        return std::launder(static_cast<UserDataType*>(static_cast<void*>(storage_.data())));
    }

    template <typename T>
    [[nodiscard]] const T* Get() const noexcept
    {
        using UserDataType = std::remove_cv_t<T>;
        if (ops_ != OperationsFor<UserDataType>())
        {
            return nullptr;
        }
        return std::launder(static_cast<const UserDataType*>(static_cast<const void*>(storage_.data())));
    }

  private:
    struct Operations
    {
        void (*destroy)(void*) noexcept;
        void (*move)(void*, void*) noexcept;
    };

    static constexpr std::size_t kStorageSize{128U};

    template <typename T>
    [[nodiscard]] static const Operations* OperationsFor() noexcept
    {
        static constexpr Operations kOps{
            [](void* storage) noexcept {
                std::launder(static_cast<T*>(storage))->~T();
            },
            [](void* destination, void* source) noexcept {
                ::new (destination) T(std::move(*std::launder(static_cast<T*>(source))));
                std::launder(static_cast<T*>(source))->~T();
            },
        };
        return &kOps;
    }

    void Reset() noexcept
    {
        if (ops_ != nullptr)
        {
            ops_->destroy(storage_.data());
            ops_ = nullptr;
        }
    }

    void MoveFrom(PayloadUserData& other) noexcept
    {
        if (other.ops_ != nullptr)
        {
            other.ops_->move(storage_.data(), other.storage_.data());
            ops_ = other.ops_;
            other.ops_ = nullptr;
        }
    }

    alignas(std::max_align_t) std::array<std::byte, kStorageSize> storage_{};
    const Operations* ops_{nullptr};
};

/// Implementation of a payload container shared between read-only and writable payloads.
class PayloadImpl final
{
  public:
    using Byte = std::byte;
    using Span = score::cpp::span<const Byte>;
    using WritableSpan = score::cpp::span<Byte>;

    PayloadImpl() = default;

    explicit PayloadImpl(Span data) noexcept : data_(data) {}

    explicit PayloadImpl(WritableSpan data) noexcept : data_(data), writable_data_(data.data()) {}

    template <typename T>
    PayloadImpl(Span data, T&& user_data) noexcept : data_(data), user_data_(std::forward<T>(user_data))
    {
    }

    template <typename T>
    PayloadImpl(WritableSpan data, T&& user_data) noexcept
        : data_(data), writable_data_(data.data()), user_data_(std::forward<T>(user_data))
    {
    }

    ~PayloadImpl() = default;

    PayloadImpl(const PayloadImpl&) = delete;
    PayloadImpl(PayloadImpl&&) noexcept = default;
    PayloadImpl& operator=(const PayloadImpl&) = delete;
    PayloadImpl& operator=(PayloadImpl&&) noexcept = default;

    [[nodiscard]] Span Data() const noexcept
    {
        return data_;
    }

    [[nodiscard]] WritableSpan WritableData() noexcept
    {
        if (writable_data_ == nullptr)
        {
            return {};
        }
        return WritableSpan{writable_data_, data_.size()};
    }

    template <typename T>
    [[nodiscard]] T* GetUserData() noexcept
    {
        return user_data_.Get<T>();
    }

    template <typename T>
    [[nodiscard]] const T* GetUserData() const noexcept
    {
        return user_data_.Get<T>();
    }

    bool Shrink(std::size_t size) noexcept
    {
        if (size > data_.size())
        {
            return false;
        }

        data_ = data_.subspan(0U, size);

        return true;
    }

    bool operator==(const PayloadImpl& other) const noexcept;

  private:
    Span data_{};
    /// Start of data_ if the buffer is writable, nullptr for a read-only payload.
    Byte* writable_data_{nullptr};
    PayloadUserData user_data_{};
};

}  // namespace detail

/// Read-only payload transferable by SOCom as a contiguous span of bytes with optional inline user data.
class Payload
{
  public:
    using Byte = detail::PayloadImpl::Byte;
    using Span = detail::PayloadImpl::Span;
    using WritableSpan = detail::PayloadImpl::WritableSpan;

    Payload() = default;

    explicit Payload(Span data) noexcept : impl_(data) {}

    template <typename T>
    Payload(Span data, T&& user_data) noexcept : impl_(data, std::forward<T>(user_data))
    {
    }

    ~Payload() = default;
    Payload(const Payload&) = delete;
    Payload(Payload&&) noexcept = default;
    Payload& operator=(const Payload&) = delete;
    Payload& operator=(Payload&&) noexcept = default;

    [[nodiscard]] Span Data() const noexcept
    {
        return impl_.Data();
    }

    template <typename T>
    [[nodiscard]] T* GetUserData() noexcept
    {
        return impl_.GetUserData<T>();
    }

    template <typename T>
    [[nodiscard]] const T* GetUserData() const noexcept
    {
        return impl_.GetUserData<T>();
    }

    [[nodiscard]] bool operator==(const Payload& other) const noexcept
    {
        return impl_ == other.impl_;
    }

    [[nodiscard]] bool operator!=(const Payload& other) const noexcept
    {
        return !(*this == other);
    }

  protected:
    explicit Payload(detail::PayloadImpl impl) noexcept : impl_(std::move(impl)) {}

    detail::PayloadImpl impl_;
};

/// Writable payload allocated by a recipient for zero-copy operations.
class WritablePayload : public Payload
{
  public:
    explicit WritablePayload(WritableSpan data) noexcept : Payload(detail::PayloadImpl{data}) {}

    template <typename T>
    WritablePayload(WritableSpan data, T&& user_data) noexcept
        : Payload(detail::PayloadImpl{data, std::forward<T>(user_data)})
    {
    }

    [[nodiscard]] WritableSpan WritableData() noexcept
    {
        return impl_.WritableData();
    }

    bool Shrink(std::size_t size) noexcept
    {
        return impl_.Shrink(size);
    }
};

/// Returns an empty payload instance suitable as a default payload argument.
Payload EmptyPayload();

}  // namespace score::socom

#endif  // SCORE_SOCOM_PAYLOAD_H
