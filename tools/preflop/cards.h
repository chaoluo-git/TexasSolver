#ifndef TEXASSOLVER_PREFLOP_CARDS_H
#define TEXASSOLVER_PREFLOP_CARDS_H

#include <array>
#include <cstdint>
#include <string>

namespace preflop {

// Card IDs group the four suits of each rank, from deuce to ace.
inline int handIndex(int first, int second) {
    const int firstRow = 12 - first / 4;
    const int secondRow = 12 - second / 4;
    if (firstRow == secondRow) {
        return firstRow * 13 + firstRow;
    }
    const int high = firstRow < secondRow ? firstRow : secondRow;
    const int low = firstRow < secondRow ? secondRow : firstRow;
    return first % 4 == second % 4 ? high * 13 + low : low * 13 + high;
}

inline std::string handName(int index) {
    static constexpr char ranks[] = "AKQJT98765432";
    const int row = index / 13;
    const int column = index % 13;
    if (row == column) {
        return std::string(2, ranks[row]);
    }
    if (row < column) {
        return {ranks[row], ranks[column], 's'};
    }
    return {ranks[column], ranks[row], 'o'};
}

namespace cards_detail {

// Suit lanes make rank multiplicities computable with bitwise intersections.
inline std::uint64_t rankBit(int card) {
    return std::uint64_t{1} << ((card % 4) * 16 + card / 4);
}

struct RankTables {
    std::array<std::uint32_t, 1 << 13> top{};
    std::array<std::uint8_t, 1 << 13> straight{};

    RankTables() {
        for (unsigned mask = 1; mask < top.size(); ++mask) {
            int shift = 16;
            for (int rank = 12; rank >= 0 && shift >= 0; --rank) {
                if ((mask & (1u << rank)) != 0) {
                    top[mask] |= static_cast<std::uint32_t>(rank + 1) << shift;
                    shift -= 4;
                }
            }
            for (int high = 12; high >= 4; --high) {
                if (((mask >> (high - 4)) & 31u) == 31u) {
                    straight[mask] = static_cast<std::uint8_t>(high + 1);
                    break;
                }
            }
            const unsigned wheel = (1u << 12) | 15u;
            if (straight[mask] == 0 && (mask & wheel) == wheel) {
                straight[mask] = 4; // Five-high straight.
            }
        }
    }
};

inline const RankTables rankTables;

inline std::uint32_t rankBits(std::uint64_t bits, int flushSuit) {
    // High bits identify the category, followed by ordered tiebreak ranks.
    constexpr int categoryShift = 20;
    if (flushSuit >= 0) {
        const unsigned suitRanks = static_cast<std::uint16_t>(bits >> (16 * flushSuit));
        const auto flushRanks = rankTables.top[suitRanks];
        if ((flushRanks & 15u) != 0) {
            const unsigned straight = rankTables.straight[suitRanks];
            // Five of one suit leave too few cards for a full house or quads.
            return straight != 0 ? (8u << categoryShift) | (straight << 16)
                                 : (5u << categoryShift) | flushRanks;
        }
    }

    const unsigned a = static_cast<std::uint16_t>(bits);
    const unsigned b = static_cast<std::uint16_t>(bits >> 16);
    const unsigned c = static_cast<std::uint16_t>(bits >> 32);
    const unsigned d = static_cast<std::uint16_t>(bits >> 48);
    const unsigned leftRanks = a | b;
    const unsigned rightRanks = c | d;
    const unsigned ranks = leftRanks | rightRanks;
    const unsigned leftPairs = a & b;
    const unsigned rightPairs = c & d;
    const unsigned quads = leftPairs & rightPairs;
    if (quads != 0) {
        return (7u << categoryShift) | rankTables.top[quads]
             | ((rankTables.top[ranks ^ quads] >> 4) & 0x0f000u);
    }

    const unsigned pairs = leftPairs | rightPairs | (leftRanks & rightRanks);
    const unsigned trips = (leftPairs & rightRanks) | (rightPairs & leftRanks);
    const unsigned straight = rankTables.straight[ranks];
    if (trips != 0) {
        const unsigned topTrip = rankTables.top[trips] >> 16;
        const unsigned tripBit = 1u << (topTrip - 1);
        const unsigned otherPairs = pairs ^ tripBit;
        if (otherPairs != 0) {
            return (6u << categoryShift) | (topTrip << 16)
                 | ((rankTables.top[otherPairs] >> 4) & 0x0f000u);
        }
        if (straight != 0) {
            return (4u << categoryShift) | (straight << 16);
        }
        return (3u << categoryShift) | (topTrip << 16)
             | ((rankTables.top[ranks ^ tripBit] >> 4) & 0x0ff00u);
    }

    if (straight != 0) {
        return (4u << categoryShift) | (straight << 16);
    }
    if (pairs != 0) {
        const unsigned topPairs = rankTables.top[pairs];
        const unsigned highPairBit = 1u << ((topPairs >> 16) - 1);
        const unsigned lowPair = (topPairs >> 12) & 15u;
        if (lowPair != 0) {
            const unsigned lowPairBit = 1u << (lowPair - 1);
            return (2u << categoryShift) | (topPairs & 0xff000u)
                 | ((rankTables.top[ranks ^ highPairBit ^ lowPairBit] >> 8) & 0x00f00u);
        }
        return (1u << categoryShift) | topPairs
             | ((rankTables.top[ranks ^ highPairBit] >> 4) & 0x0fff0u);
    }
    return rankTables.top[ranks];
}

} // namespace cards_detail

struct Combo {
    int first = 0;
    int second = 0;
    std::uint64_t mask = 0;
    int hand = 0;
    std::uint64_t rankMask = 0;

    Combo() = default;

    Combo(int first, int second)
        : first(first), second(second),
          mask((std::uint64_t{1} << first) | (std::uint64_t{1} << second)),
          hand(handIndex(first, second)),
          rankMask(cards_detail::rankBit(first) | cards_detail::rankBit(second)) {}
};

inline const std::array<Combo, 1326>& allCombos() {
    static const auto combos = [] {
        std::array<Combo, 1326> result{};
        int index = 0;
        for (int first = 0; first < 52; ++first) {
            for (int second = first + 1; second < 52; ++second) {
                result[index++] = Combo(first, second);
            }
        }
        return result;
    }();
    return combos;
}

class Board {
public:
    explicit Board(const int cards[5]) {
        std::array<int, 4> suitCounts{};
        for (int index = 0; index < 5; ++index) {
            const int card = cards[index];
            bits_ |= cards_detail::rankBit(card);
            const int suit = card % 4;
            if (++suitCounts[suit] == 3) {
                flushSuit_ = suit;
            }
        }
    }

    std::uint32_t rank(const Combo& hand) const {
        return rankWithMask(hand.rankMask);
    }

    std::uint32_t rank(int first, int second) const {
        return rankWithMask(cards_detail::rankBit(first) | cards_detail::rankBit(second));
    }

    std::uint32_t rankWithMask(std::uint64_t twoHoleCards) const {
        return cards_detail::rankBits(bits_ | twoHoleCards, flushSuit_);
    }

private:
    std::uint64_t bits_ = 0;
    int flushSuit_ = -1;
};

inline std::uint32_t rank7(const int cards[7]) {
    return Board(cards).rank(cards[5], cards[6]);
}

} // namespace preflop

#endif // TEXASSOLVER_PREFLOP_CARDS_H
