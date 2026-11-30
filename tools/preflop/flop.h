#ifndef TEXASSOLVER_PREFLOP_FLOP_H
#define TEXASSOLVER_PREFLOP_FLOP_H

#include "cards.h"
#include "game.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace preflop {

namespace flop_detail {

inline unsigned rankUnion(std::uint64_t bits) {
    return static_cast<std::uint16_t>(bits | (bits >> 16) | (bits >> 32) | (bits >> 48));
}

inline int highestRank(unsigned ranks) {
    return static_cast<int>(cards_detail::rankTables.top[ranks] >> 16) - 1;
}

inline const auto straightDraws = [] {
    std::array<std::uint8_t, 1 << 13> values{};
    for (unsigned ranks = 0; ranks < values.size(); ++ranks) {
        unsigned outs = 0;
        const auto add = [&](unsigned pattern) {
            const unsigned missing = pattern & ~ranks;
            if (missing != 0 && (missing & (missing - 1)) == 0) outs |= missing;
        };
        for (int low = 0; low < 9; ++low) add(31u << low);
        add((1u << 12) | 15u);
        for (; outs != 0; outs &= outs - 1) ++values[ranks];
    }
    return values;
}();

inline float ramp(float value, float low, float high) {
    return std::clamp((value - low) / (high - low), 0.0f, 1.0f);
}

constexpr std::uint16_t seatBit(int seat) { return std::uint16_t(1u << seat); }

}  // namespace flop_detail

// Strength ordering for the fixed flop policy. This is a heuristic score, not equity.
// Each evaluation reads just three public flop cards and one player's two hole cards.
class FlopTexture {
public:
    explicit FlopTexture(const int flop[3]) {
        for (int i = 0; i < 3; ++i) {
            bits_ |= cards_detail::rankBit(flop[i]);
            ++suits_[flop[i] % 4];
        }
        ranks_ = flop_detail::rankUnion(bits_);
        highest_ = flop_detail::highestRank(ranks_);
        paired_ = (flop[0] / 4 == flop[1] / 4) || (flop[0] / 4 == flop[2] / 4)
            || (flop[1] / 4 == flop[2] / 4);
        trips_ = (ranks_ & (ranks_ - 1)) == 0;
        for (int suit = 0; suit < 4; ++suit) {
            if (suits_[suit] == 3) flushSuit_ = suit;
        }
    }

    float score(std::uint64_t holeBits) const {
        using namespace flop_detail;
        const unsigned holeRanks = rankUnion(holeBits);
        const unsigned hits = holeRanks & ranks_;
        const int high = highestRank(holeRanks);
        const int low = highestRank(holeRanks & ~(1u << high));
        const int category = static_cast<int>(cards_detail::rankBits(bits_ | holeBits, flushSuit_) >> 20);
        if (category >= 4) return category >= 6 ? .98f : .93f;
        if (category == 3 && !trips_) return .90f;
        if (category == 2 && !paired_) return .85f;

        float strength;
        if (low < 0 && high > highest_) {
            strength = .77f + .003f * (high - highest_);
        } else if ((hits & (1u << highest_)) != 0) {
            const int kicker = high == highest_ ? low : high;
            strength = .62f + .005f * std::max(0, kicker);
        } else if (hits != 0) {
            const unsigned otherRanks = ranks_ & ~(1u << highest_);
            strength = (hits & (1u << highestRank(otherRanks))) != 0 ? .45f : .35f;
            strength += .003f * high;
        } else if (low < 0) {
            strength = .28f + .012f * high;
        } else {
            strength = .08f + (high > highest_ ? .065f : 0) + (low > highest_ ? .08f : 0)
                + (high == 12 ? .035f : 0);
        }

        bool flushDraw = false;
        bool backdoorFlush = false;
        for (int suit = 0; suit < 4; ++suit) {
            if (suits_[suit] == 0) continue;
            const unsigned suitedHole = static_cast<std::uint16_t>(holeBits >> (16 * suit));
            if (suitedHole == 0) continue;
            const int holeCount = (suitedHole & (suitedHole - 1)) == 0 ? 1 : 2;
            flushDraw |= suits_[suit] + holeCount == 4;
            backdoorFlush |= suits_[suit] == 1 && holeCount == 2;
        }
        const int straightOutRanks = flop_detail::straightDraws[ranks_ | holeRanks];
        strength += flushDraw ? .30f : (backdoorFlush ? .025f : 0);
        strength += straightOutRanks >= 2 ? .24f : (straightOutRanks == 1 ? .115f : 0);
        if (flushSuit_ >= 0 && !flushDraw) strength -= .035f;
        return std::clamp(strength, 0.0f, .94f);
    }

private:
    std::uint64_t bits_ = 0;
    std::array<int, 4> suits_{};
    unsigned ranks_ = 0;
    int highest_ = 0;
    int flushSuit_ = -1;
    bool paired_ = false;
    bool trips_ = false;
};

using FlopScores = std::array<float, kMaxSeats>;

struct FlopResult {
    std::uint16_t active;
    int pot;
    int paid;

    bool isActive(int seat) const { return (active & flop_detail::seatBit(seat)) != 0; }
};

// One possible half-pot bet on the flop followed by calls/folds, then a checkdown.
// The same per-seat uniform draws may be reused for different preflop alternatives.
inline FlopResult continueWithFlopScores(
        const Game& terminal, int hero, const FlopScores& scores,
        const std::array<double, kMaxSeats>& betDraws, const std::array<double, kMaxSeats>& callDraws) {
    using namespace flop_detail;

    FlopResult result{0, terminal.pot, 0};
    int postflopOrder[kMaxSeats];
    int count = 0;
    for (int position = 0; position < terminal.players; ++position) {
        int seat = (position + terminal.players - 2) % terminal.players;
        if (terminal.isActive(seat)) {
            result.active |= seatBit(seat);
            postflopOrder[count++] = seat;
        }
    }
    const int stack = kMaxLive - terminal.highest;
    if (count < 2 || stack == 0) return result;
    const int amount = std::min(stack, ((terminal.pot + kChipUnit) / (2 * kChipUnit)) * kChipUnit);
    if (amount == 0) return result;

    int bettor = -1;
    for (int position = 0; position < count; ++position) {
        int seat = postflopOrder[position];
        const bool aggressor = seat == terminal.lastAggressor;
        const bool last = position == count - 1;
        const float multiway = .042f * std::min(4, count - 2);
        const float valueThreshold = (aggressor ? .44f : .53f) + multiway - (last ? .045f : 0);
        const float bluff = ((aggressor ? .19f : .035f) + (last ? .065f : 0))
            / (1.0f + .7f * (count - 2));
        const float probability = bluff + (.94f - bluff)
            * ramp(scores[seat], valueThreshold, valueThreshold + .28f);
        if (betDraws[seat] < probability) {
            bettor = position;
            result.pot += amount;
            if (seat == hero) result.paid = amount;
            break;
        }
    }
    if (bettor < 0) return result;

    int responders = count - 1;
    int callers = 0;
    for (int offset = 1; offset < count; ++offset) {
        const int seat = postflopOrder[(bettor + offset) % count];
        const float price = static_cast<float>(amount) / (result.pot + amount);
        const float threshold = .385f + .85f * (price - .25f)
            + .028f * std::min(3, responders - 1) + .035f * std::min(3, callers);
        const float probability = ramp(scores[seat], threshold - .105f, threshold + .115f);
        if (callDraws[seat] < probability) {
            ++callers;
            result.pot += amount;
            if (seat == hero) result.paid = amount;
        } else {
            result.active &= ~seatBit(seat);
        }
        --responders;
    }
    return result;
}

inline FlopResult continueOnFlop(
        const Game& terminal, int hero, const std::array<Combo, kMaxSeats>& hole, const int flop[3],
        const std::array<double, kMaxSeats>& betDraws, const std::array<double, kMaxSeats>& callDraws) {
    const FlopTexture texture(flop);
    FlopScores scores{};
    for (int seat = 0; seat < terminal.players; ++seat) {
        if (terminal.isActive(seat)) scores[seat] = texture.score(hole[seat].rankMask);
    }
    return continueWithFlopScores(terminal, hero, scores, betDraws, callDraws);
}

}  // namespace preflop

#endif
