#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

namespace ModuleFramework::Detail
{
class ModuleAccessLock
{
public:
    bool tryAcquireShared() noexcept
    {
        auto current = this->state.load();
        while (!(current & (ModuleFramework::Detail::ModuleAccessLock::exclusiveBit
                            | ModuleFramework::Detail::ModuleAccessLock::blockedBit)))
        {
            if (current == ModuleFramework::Detail::ModuleAccessLock::readerMask)
                return false;
            if (this->state.compare_exchange_weak(current, current + 1))
                return true;
        }
        return false;
    }

    bool tryAcquireExclusive() noexcept
    {
        std::uint32_t expected = 0;
        return this->state.compare_exchange_strong(expected, ModuleFramework::Detail::ModuleAccessLock::exclusiveBit);
    }

    void releaseShared() noexcept
    {
        this->state.fetch_sub(1);
    }

    void releaseExclusive() noexcept
    {
        this->state.fetch_and(~ModuleFramework::Detail::ModuleAccessLock::exclusiveBit);
    }

    void block() noexcept
    {
        this->state.fetch_or(ModuleFramework::Detail::ModuleAccessLock::blockedBit);
    }

private:
    static constexpr std::uint32_t exclusiveBit = 1u << 30;
    static constexpr std::uint32_t blockedBit = 1u << 31;
    static constexpr std::uint32_t readerMask = ModuleFramework::Detail::ModuleAccessLock::exclusiveBit - 1;
    std::atomic<std::uint32_t> state{0};
};

class ActiveCall
{
public:
    ActiveCall() noexcept = default;

    explicit ActiveCall(ModuleFramework::Detail::ModuleAccessLock& lock) noexcept
        : lock(lock.tryAcquireShared() ? &lock : nullptr)
    {
    }

    ~ActiveCall()
    {
        this->release();
    }

    ActiveCall(const ModuleFramework::Detail::ActiveCall&) = delete;
    ModuleFramework::Detail::ActiveCall& operator=(const ModuleFramework::Detail::ActiveCall&) = delete;

    ActiveCall(ModuleFramework::Detail::ActiveCall&& other) noexcept
        : lock(std::exchange(other.lock, nullptr))
    {
    }

    ModuleFramework::Detail::ActiveCall& operator=(ModuleFramework::Detail::ActiveCall&& other) noexcept
    {
        if (this != &other)
        {
            this->release();
            this->lock = std::exchange(other.lock, nullptr);
        }
        return *this;
    }

    explicit operator bool() const noexcept
    {
        return this->lock != nullptr;
    }

private:
    void release() noexcept
    {
        if (auto* lock = std::exchange(this->lock, nullptr))
            lock->releaseShared();
    }

    ModuleFramework::Detail::ModuleAccessLock* lock = nullptr;
};

class ExclusiveAccess
{
public:
    explicit ExclusiveAccess(ModuleFramework::Detail::ModuleAccessLock& lock) noexcept
        : lock(lock.tryAcquireExclusive() ? &lock : nullptr)
    {
    }

    ~ExclusiveAccess()
    {
        if (this->lock)
            this->lock->releaseExclusive();
    }

    ExclusiveAccess(const ModuleFramework::Detail::ExclusiveAccess&) = delete;
    ModuleFramework::Detail::ExclusiveAccess& operator=(const ModuleFramework::Detail::ExclusiveAccess&) = delete;

    explicit operator bool() const noexcept
    {
        return this->lock != nullptr;
    }

private:
    ModuleFramework::Detail::ModuleAccessLock* lock;
};
}
