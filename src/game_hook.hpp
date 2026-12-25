// Clerk Shop: hooks a game function, also when another mod got there first.
//
// VISE refuses a function that already starts with a jump, so with such a mod
// installed the plugin used to stop. Then the jump is aimed at us instead, and
// "the original" is whatever it went to before: ours runs first, then theirs,
// then the game. Nothing of the other mod is changed.
#pragma once
#include <vise.hpp>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

namespace clerk {

class GameHooks {
public:
    // code: the first bytes of the function in the game this plugin was made for.
    template <typename Fn>
    vise_status_t add(const vise::Host& host, uint64_t base, uint64_t rva, Fn* detour, Fn** original, vise_handle_t* handle,
                      std::span<const uint8_t> code)
    {
        const vise_status_t st = host.register_hook(rva, detour, original, handle, code);
        if (st != VISE_ERR_NOT_FOUND && st != VISE_ERR_ALREADY_REGISTERED)
            return st;
        void* before = nullptr;
        auto* at = reinterpret_cast<uint8_t*>(base + rva);
        if (!jumped(at, code) || !(before = redirect(at, std::bit_cast<void*>(detour), reinterpret_cast<void**>(original))))
            return st;
        ++shared_;
        return VISE_OK;
    }

    // The game's own code, with or without another mod's jump over the start.
    static bool known(const uint8_t* at, std::span<const uint8_t> code)
    {
        return std::memcmp(at, code.data(), code.size()) == 0 || jumped(at, code);
    }

    [[nodiscard]] unsigned shared() const { return shared_; }

    // From now on calls pass us by. The jump stays: the other mod may be gone
    // by the time somebody would put it back, and a call may be on its way.
    void release()
    {
        for (std::size_t i = 0u; i < used_; ++i)
            std::atomic_ref<void*>(page_[i].to).store(before_[i], std::memory_order_release);
        shared_ = 0u;
    }

private:
    static constexpr std::size_t jump_size = 5u;
    struct Stub { // jmp [to]
        uint8_t code[8];
        void* to;
    };

    static bool jumped(const uint8_t* at, std::span<const uint8_t> code)
    {
        return code.size() > jump_size + 3u && at[0] == 0xE9u && std::memcmp(at + jump_size, code.data() + jump_size, code.size() - jump_size) == 0;
    }

    static bool runs(const void* p)
    {
        MEMORY_BASIC_INFORMATION m{};
        constexpr DWORD exec = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        return VirtualQuery(p, &m, sizeof(m)) != 0u && m.State == MEM_COMMIT && (m.Protect & exec) != 0u && (m.Protect & PAGE_GUARD) == 0u;
    }

    // Memory that a jump at `at` can reach. Never freed: a call may still be in it.
    static Stub* page_near(const uint8_t* at)
    {
        constexpr uint64_t step = 0x10000u, reach = 0x7F000000u;
        const uint64_t from = reinterpret_cast<uint64_t>(at) & ~(step - 1u);
        for (const bool down : {true, false}) {
            uint64_t p = from;
            while (down ? p > from - (from < reach ? from : reach) + step : p < from + reach) {
                MEMORY_BASIC_INFORMATION m{};
                if (VirtualQuery(reinterpret_cast<const void*>(p), &m, sizeof(m)) == 0u)
                    break;
                if (m.State == MEM_FREE)
                    if (void* got = VirtualAlloc(reinterpret_cast<void*>(p), 0x1000u, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
                        return static_cast<Stub*>(got);
                // on to the next region; a free one is tried at every step
                const auto start = reinterpret_cast<uint64_t>(m.State == MEM_FREE ? reinterpret_cast<void*>(p) : m.AllocationBase);
                const uint64_t end = reinterpret_cast<uint64_t>(m.BaseAddress) + m.RegionSize;
                p = down ? (start & ~(step - 1u)) - step : m.State == MEM_FREE ? p + step : (end + step - 1u) & ~(step - 1u);
            }
        }
        return nullptr;
    }

    void* redirect(uint8_t* at, void* detour, void** original)
    {
        // the jump must lie in one aligned word, to change in one go
        if ((reinterpret_cast<uint64_t>(at) & 7u) != 0u || used_ == before_.size())
            return nullptr;
        if (!page_ && !(page_ = page_near(at)))
            return nullptr;
        auto& word = *reinterpret_cast<LONG64*>(at);
        const LONG64 old = std::atomic_ref<LONG64>(word).load();
        int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const uint8_t*>(&old) + 1, sizeof(rel));
        uint8_t* const before = at + jump_size + rel;
        Stub& stub = page_[used_];
        const int64_t distance = reinterpret_cast<uint8_t*>(&stub) - (at + jump_size);
        rel = static_cast<int32_t>(distance);
        if (reinterpret_cast<const uint8_t*>(&old)[0] != 0xE9u || rel != distance || !runs(before))
            return nullptr;
        stub = {{0xFF, 0x25, 0x02, 0, 0, 0, 0xCC, 0xCC}, detour};
        LONG64 mine = old;
        std::memcpy(reinterpret_cast<uint8_t*>(&mine) + 1, &rel, sizeof(rel));
        void* const was = *original;
        *original = before; // before the first call can come
        DWORD prot = 0u, unused = 0u;
        if (!VirtualProtect(at, sizeof(word), PAGE_EXECUTE_READWRITE, &prot)) {
            *original = was;
            return nullptr;
        }
        const bool done = InterlockedCompareExchange64(&word, mine, old) == old;
        VirtualProtect(at, sizeof(word), prot, &unused);
        if (!done) {
            *original = was;
            return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), at, sizeof(word));
        before_[used_++] = before;
        return before;
    }

    Stub* page_ = nullptr;
    std::array<void*, 0x1000u / sizeof(Stub)> before_{};
    std::size_t used_ = 0u;
    unsigned shared_ = 0u;
};

} // namespace clerk
