#ifndef TEXASSOLVER_PREFLOP_GAME_H
#define TEXASSOLVER_PREFLOP_GAME_H

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace preflop {

constexpr int kMaxSeats = 9;
constexpr int kAnte = 5;
constexpr int kSmallBlind = 5;
constexpr int kBigBlind = 10;
constexpr int kStartingStack = 1000;
constexpr int kMaxLive = kStartingStack - kAnte;
constexpr int kChipUnit = 5;
constexpr int kRaiseCap = 3;  // Open, 3-bet and 4-bet.

enum class Kind { Fold, Check, Call, Raise };

// A call or raise is specified by the resulting live contribution.
struct Action {
    Kind kind;
    int to;
};

struct Actions {
    std::array<Action, 5> entries{};
    std::size_t count = 0;

    const Action* begin() const { return entries.data(); }
    const Action* end() const { return entries.data() + count; }
    std::size_t size() const { return count; }
    const Action& operator[](std::size_t i) const {
        assert(i < count);
        return entries[i];
    }

    void add(Kind kind, int to) {
        assert(count < entries.size());
        entries[count++] = {kind, to};
    }
};

class Game {
public:
    int players;
    int actor = 0;
    int pot = 0;
    int highest = kBigBlind;
    int raises = 0;
    int lastRaise = kBigBlind;
    int lastAggressor = -1;
    std::array<int, kMaxSeats> live{};

    explicit Game(int playerCount) : players(playerCount), activeCount_(playerCount) {
        if (playerCount < 5 || playerCount > kMaxSeats) {
            throw std::invalid_argument("preflop supports 5 to 9 seats");
        }
        pot = kAnte * players + kSmallBlind + kBigBlind;
        live[players - 2] = kSmallBlind;
        live[players - 1] = kBigBlind;
        active_ = pending_ = (1u << players) - 1u;
    }

    bool isActive(int seat) const {
        return seat >= 0 && seat < players && (active_ & seatBit(seat)) != 0;
    }

    int activeCount() const { return activeCount_; }
    bool finished() const { return actor < 0; }
    int toCall() const { return finished() ? 0 : highest - live[actor]; }
    int remaining(int seat) const { return kMaxLive - live[seat]; }

    std::array<int, 3> openSizes() const {
        static constexpr std::array<std::array<int, 3>, 5> sizes{{
            {{30, 35, 40}}, {{30, 40, 45}}, {{35, 40, 50}}, {{35, 45, 55}}, {{40, 50, 60}},
        }};
        return sizes[players - 5];
    }

    int primaryOpenTo() const { return openSizes()[1]; }

    Actions actions() const {
        Actions result;
        if (finished()) return result;

        if (toCall() == 0) {
            result.add(Kind::Check, live[actor]);
        } else {
            result.add(Kind::Fold, live[actor]);
            // The only unopened limp in this abstraction is the small blind completing.
            if (raises > 0 || actor == players - 2) result.add(Kind::Call, highest);
        }

        if (raises >= kRaiseCap || highest == kMaxLive) return result;
        if (raises == 0) {
            for (int size : openSizes()) result.add(Kind::Raise, size);
        } else if (raises == 1) {
            int first = roundedRaiseTo(5, 8);
            int second = roundedRaiseTo(4, 5);
            result.add(Kind::Raise, first);
            if (second != first) result.add(Kind::Raise, second);
        } else {
            int size = roundedRaiseTo(4, 5);
            result.add(Kind::Raise, size);
            // The abstract 4-bet can also shove once its smaller size commits half the live stack.
            if (size < kMaxLive && size * 2 >= kMaxLive) result.add(Kind::Raise, kMaxLive);
        }
        return result;
    }

    // Apply one of the legal actions returned by actions().
    void apply(Action action) {
        assert(!finished());
#ifndef NDEBUG
        Actions legal = actions();
        assert(std::find_if(legal.begin(), legal.end(), [action](Action candidate) {
            return candidate.kind == action.kind && candidate.to == action.to;
        }) != legal.end());
#endif
        int previousActor = actor;
        Mask bit = seatBit(previousActor);
        pending_ &= ~bit;

        if (action.kind == Kind::Fold) {
            active_ &= ~bit;
            --activeCount_;
        } else if (action.kind == Kind::Call || action.kind == Kind::Raise) {
            pot += action.to - live[previousActor];
            live[previousActor] = action.to;
            if (action.kind == Kind::Raise) {
                lastRaise = std::max(lastRaise, action.to - highest);
                highest = action.to;
                ++raises;
                lastAggressor = previousActor;
                pending_ = active_ & ~bit;
            }
        }

        actor = -1;
        if (activeCount_ == 1 || pending_ == 0) return;

        for (int offset = 1; offset <= players; ++offset) {
            int seat = previousActor + offset;
            if (seat >= players) seat -= players;
            if ((pending_ & seatBit(seat)) != 0) {
                actor = seat;
                return;
            }
        }
    }

private:
    using Mask = std::uint16_t;
    Mask active_;
    Mask pending_;
    int activeCount_;

    static constexpr Mask seatBit(int seat) { return Mask(1u << seat); }

    int roundedRaiseTo(int numerator, int denominator) const {
        int units = kChipUnit * denominator;
        int scaled = denominator * highest + numerator * (pot + toCall());
        int to = ((scaled + units / 2) / units) * kChipUnit;
        return std::min(kMaxLive, std::max(highest + lastRaise, to));
    }
};

}  // namespace preflop

#endif
