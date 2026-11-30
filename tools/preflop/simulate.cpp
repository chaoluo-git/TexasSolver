#include "cards.h"
#include "flop.h"
#include "game.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace preflop;
constexpr int kHands = 169;
constexpr int kCombos = 1326;
constexpr int kActions = 5;

std::uint64_t mix(std::uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

struct Random {
    std::uint64_t state;
    std::uint64_t next() { return mix(state += 0x9e3779b97f4a7c15ULL); }
    unsigned index(unsigned upper) {
        const std::uint64_t bound = upper;
        const std::uint64_t threshold = (std::uint64_t{0} - bound) % bound;
        std::uint64_t value;
        do { value = next(); } while (value < threshold);
        return static_cast<unsigned>(value % bound);
    }
    static double unit(std::uint64_t bits) { return (bits >> 11) * 0x1p-53; }
    double unit() { return unit(next()); }
};

int draw(Random& rng, std::uint64_t& used) {
    int card;
    std::uint64_t bit;
    do {
        card = static_cast<int>(rng.index(52));
        bit = std::uint64_t{1} << card;
    } while (used & bit);
    used |= bit;
    return card;
}

const std::array<const Combo*, kHands>& representatives() {
    static const auto table = [] {
        std::array<const Combo*, kHands> result{};
        for (const auto& combo : allCombos()) {
            if (!result[combo.hand]) result[combo.hand] = &combo;
        }
        return result;
    }();
    return table;
}

std::array<double, kHands> opponentStrengths(int trials, std::uint64_t seed) {
    std::array<double, kHands> score{};
    std::array<int, kHands> counts{};
    for (const auto& combo : allCombos()) ++counts[combo.hand];
    for (int hand = 0; hand < kHands; ++hand) {
        const Combo& hero = *representatives()[hand];
        Random rng{mix(seed + hand)};
        double wins = 0;
        for (int i = 0; i < trials; ++i) {
            auto used = hero.mask;
            const Combo villain{draw(rng, used), draw(rng, used)};
            int boardCards[5];
            for (int& card : boardCards) card = draw(rng, used);
            const Board board(boardCards);
            const auto x = board.rank(hero);
            const auto y = board.rank(villain);
            wins += x > y ? 1.0 : (x == y ? 0.5 : 0.0);
        }
        const int row = hand / 13;
        const int col = hand % 13;
        // A small playability adjustment shapes the opponent model, not the hero results.
        score[hand] = wins / trials + (row < col ? 0.022 : 0.0)
            + (row == col ? 0.012 : 0.0)
            + (row < col && col - row <= 2 ? 0.008 : 0.0);
    }
    std::array<int, kHands> order{};
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return score[a] > score[b]; });
    std::array<double, kHands> percentile{};
    int cumulative = 0;
    for (int hand : order) {
        percentile[hand] = (cumulative + 0.5 * counts[hand]) / kCombos;
        cumulative += counts[hand];
    }
    return percentile;
}

double mixFrequency(double rank, double cutoff, double margin) {
    return std::clamp((cutoff + margin - rank) / (2 * margin), 0.0, 1.0);
}

double openWidth(int players, int seat) {
    static constexpr std::array<double, 9> widths{{0, .30, .45, .32, .25, .21, .18, .16, .14}};
    return widths[players - seat - 1] + (players - 7) * .006;
}

int postflopPosition(int players, int seat) {
    return (seat + 2) % players;
}

struct Policy {
    double raiseWidth = 0;
    double continueWidth = 0;
    double raiseMargin = .025;
    double continueMargin = .04;
    bool canCheck = false;
    bool canCall = false;

    double raiseProb(double rank) const {
        return raiseWidth == 0 ? 0 : .99 * mixFrequency(rank, raiseWidth, raiseMargin);
    }
    double continueProb(double rank) const {
        return canCall || canCheck ? mixFrequency(rank, continueWidth, continueMargin) : 0;
    }
    double foldProb(double rank) const {
        return canCheck ? 0 : (1 - raiseProb(rank)) * (1 - continueProb(rank));
    }
};

Policy opponentPolicy(const Game& game, const Actions& options, bool pressure) {
    const int actor = game.actor;
    const int sb = game.players - 2;
    const int bb = game.players - 1;
    const bool canRaise = options[options.size() - 1].kind == Kind::Raise;
    const bool check = options[0].kind == Kind::Check;
    const bool call = options.size() >= 2 && options[1].kind == Kind::Call;
    if (game.raises == 0) {
        const bool afterComplete = actor == bb;
        return {canRaise ? (afterComplete ? .27 : openWidth(game.players, actor)) : 0,
                actor == sb ? .76 : 0, .04, .065, check, call};
    }
    const double price = static_cast<double>(game.toCall()) / (game.pot + game.toCall());
    const bool inPosition = postflopPosition(game.players, actor)
        > postflopPosition(game.players, game.lastAggressor);
    if (game.raises == 1) {
        const double width = openWidth(game.players, game.lastAggressor);
        const double widen = (width - .22) * .42;
        const double positionBase = actor == bb ? .43 : (actor == sb ? .20 : (inPosition ? .24 : .20));
        double reraise = .052 + widen * .32 + (inPosition ? 0 : .016);
        double defend = positionBase + widen + (.27 - price) * .85;
        if (game.activeCount() == 2) {
            const int opener = game.lastAggressor;
            const int initialLive = opener == sb ? kSmallBlind : (opener == bb ? kBigBlind : 0);
            const int invested = game.highest - initialLive;
            const double deadPotShare = static_cast<double>(game.pot - invested) / game.pot;
            // The last defender reacts to how much dead money an open can steal.
            defend = std::max(defend, deadPotShare + (inPosition ? .16 : .12));
            reraise += .025 + (opener == sb ? .04 : 0);
        }
        if (pressure && actor >= sb) {
            // The second profile tests stronger blind resistance at every table size.
            const int behind = game.players - game.lastAggressor - 1;
            const double pressureFactor = 1 - .09 * std::max(0, behind - 3);
            reraise += pressureFactor * (actor == sb ? .10 : (game.lastAggressor == sb ? .15 : .12));
            defend += pressureFactor * .12;
        }
        reraise = std::clamp(reraise, .025, pressure ? .32 : .17);
        defend = std::clamp(defend, .06, .88);
        return {canRaise ? reraise : 0, defend, .023, .048, check, call};
    }
    if (game.raises == 2) {
        const double defend = std::clamp((inPosition ? .15 : .11) + (.29 - price) * .45, .025, .38);
        return {canRaise ? .028 : 0, defend, .014, .028, check, call};
    }
    const bool allIn = game.highest == kMaxLive;
    const double defend = std::clamp((allIn ? .040 : .067) + (.31 - price) * .28, .012, .18);
    return {0, defend, .014, .017, check, call};
}

Action chooseAction(const Game& game, double strength, double u, bool pressure) {
    const auto options = game.actions();
    if (options.size() == 1) return options[0];
    const auto policy = opponentPolicy(game, options, pressure);
    const double raise = policy.raiseProb(strength);
    if (u < raise) {
        const std::size_t first = policy.canCall ? 2 : 1;
        const std::size_t count = options.size() - first;
        const double sizeDraw = u / raise;
        if (count == 3) return options[first + (sizeDraw < .25 ? 0 : (sizeDraw < .75 ? 1 : 2))];
        return options[first + (count == 2 && sizeDraw > .68 ? 1 : 0)];
    }
    if (policy.canCall && u < raise + (1 - raise) * policy.continueProb(strength)) return options[1];
    return options[0];
}

struct OpenDistribution {
    std::array<double, kCombos> cumulative{};

    OpenDistribution(const Policy& policy, const std::array<double, kHands>& strength) {
        const auto& combos = allCombos();
        double total = 0;
        for (int i = 0; i < kCombos; ++i) {
            total += policy.raiseProb(strength[combos[i].hand]);
            cumulative[i] = total;
        }
    }
    const Combo& drawAvailable(Random& rng, std::uint64_t used) const {
        const auto& combos = allCombos();
        for (;;) {
            const double value = rng.unit() * cumulative.back();
            auto offset = std::upper_bound(cumulative.begin(), cumulative.end(), value) - cumulative.begin();
            if (offset == kCombos) --offset;
            if ((combos[offset].mask & used) == 0) return combos[offset];
        }
    }
};

struct Result {
    int best = 0;
    std::array<double, kActions> ev{};
    std::array<double, kActions> error{};
    double effectiveSamples = 0;
};

struct Situation {
    Game game;
    int hero;
    int opener;
    int openTo;
    bool pressure;
    Actions actions;
    std::array<std::array<double, kHands>, kMaxSeats> foldWeights{};
    const OpenDistribution* openDistribution = nullptr;
    std::array<Result, kHands> rows;

    Situation(int players, int seat, int raiser, int size, bool defendMore,
              const std::array<double, kHands>& strengths, const OpenDistribution* distribution)
        : game(players), hero(seat), opener(raiser), openTo(size), pressure(defendMore),
          openDistribution(distribution) {
        while (game.actor != hero) {
            const int actor = game.actor;
            if (actor == opener) {
                game.apply({Kind::Raise, size});
            } else {
                const auto policy = opponentPolicy(game, game.actions(), pressure);
                for (int h = 0; h < kHands; ++h) {
                    foldWeights[actor][h] = policy.foldProb(strengths[h]);
                }
                game.apply({Kind::Fold, game.live[actor]});
            }
        }
        actions = game.actions();
    }
};

struct Deal {
    std::array<std::uint64_t, kMaxSeats> holeBits{};
    std::array<double, kMaxSeats> strengths{};
    std::array<std::uint32_t, kMaxSeats> ranks{};
    std::uint64_t used = 0;
    double weight = 1;
    std::uint64_t actionSeed = 0;
    std::optional<Board> board;
    std::optional<FlopTexture> flop;
    FlopScores flopScores{};
    std::array<double, kMaxSeats> flopBet{};
    std::array<double, kMaxSeats> flopCall{};
    std::uint16_t hasFlopScore = 0;

    Deal(const Situation& situation, const Combo& hero,
         const std::array<double, kHands>& strength, Random& rng) : used(hero.mask) {
        holeBits[situation.hero] = hero.rankMask;
        strengths[situation.hero] = strength[hero.hand];
        if (situation.openDistribution) {
            const auto& villain = situation.openDistribution->drawAvailable(rng, used);
            used |= villain.mask;
            holeBits[situation.opener] = villain.rankMask;
            strengths[situation.opener] = strength[villain.hand];
        }
        for (int seat = 0; seat < situation.game.players; ++seat) {
            if (seat == situation.hero || seat == situation.opener) continue;
            const Combo combo{draw(rng, used), draw(rng, used)};
            holeBits[seat] = combo.rankMask;
            strengths[seat] = strength[combo.hand];
            // Uniform disjoint deals are reweighted by every observed fold.
            if (!situation.game.isActive(seat)) weight *= situation.foldWeights[seat][combo.hand];
        }
        actionSeed = rng.next();
    }

    double payoffs(const Game& terminal, int hero, int heroStart, Random& rng) {
        if (!terminal.isActive(hero)) return heroStart - terminal.live[hero];
        int added = terminal.live[hero] - heroStart;
        if (terminal.activeCount() == 1) return terminal.pot - added;
        if (!board) {
            int boardCards[5];
            for (int& card : boardCards) card = draw(rng, used);
            board.emplace(boardCards);
            flop.emplace(boardCards);
            for (int seat = 0; seat < terminal.players; ++seat) {
                flopBet[seat] = Random::unit(mix(actionSeed + 317 + seat));
                flopCall[seat] = Random::unit(mix(actionSeed + 353 + seat));
            }
        }
        for (int seat = 0; seat < terminal.players; ++seat) {
            const auto bit = static_cast<std::uint16_t>(1u << seat);
            if (!(hasFlopScore & bit) && terminal.isActive(seat)) {
                flopScores[seat] = flop->score(holeBits[seat]);
                hasFlopScore |= bit;
            }
        }
        const auto continuation = continueWithFlopScores(terminal, hero, flopScores, flopBet, flopCall);
        added += continuation.paid;
        if (!continuation.isActive(hero)) return -added;
        if (continuation.active == (1u << hero)) return continuation.pot - added;
        const auto rankSeat = [&](int seat) {
            if (ranks[seat] == 0) ranks[seat] = board->rankWithMask(holeBits[seat]);
            return ranks[seat];
        };
        const auto heroRank = rankSeat(hero);
        int ties = 1;
        for (int seat = 0; seat < terminal.players; ++seat) {
            if (seat == hero || !continuation.isActive(seat)) continue;
            const auto other = rankSeat(seat);
            if (other > heroRank) return -added;
            ties += other == heroRank;
        }
        // Split odd chips are represented by each winner's fractional share.
        return static_cast<double>(continuation.pot) / ties - added;
    }
};

double rollout(const Situation& spot, Action action, Deal& deal, Random& rng) {
    if (action.kind == Kind::Fold) return 0;
    Game game = spot.game;
    const int live = game.live[spot.hero];
    game.apply(action);
    while (!game.finished()) {
        const int seat = game.actor;
        // Later hero decisions and opponent actions follow the same explicit policy.
        const double u = Random::unit(mix(deal.actionSeed + 53 * game.raises + seat));
        game.apply(chooseAction(game, deal.strengths[seat], u, spot.pressure));
        if (!game.isActive(spot.hero)) return live - game.live[spot.hero];
    }
    return deal.payoffs(game, spot.hero, live, rng);
}

struct GapMoments {
    double linear = 0;
    double square = 0;
};

Result simulate(const Situation& spot, int hand, int trials, std::uint64_t seed,
                const std::array<double, kHands>& strength) {
    Result result;
    double total = 0;
    double squares = 0;
    std::array<std::array<GapMoments, kActions>, kActions> gaps{};
    Random rng{seed};
    const auto& hero = *representatives()[hand];
    const int count = static_cast<int>(spot.actions.size());
    for (int i = 0; i < trials; ++i) {
        Deal deal(spot, hero, strength, rng);
        const double weight = deal.weight;
        if (weight == 0) continue;
        const double squaredWeight = weight * weight;
        total += weight;
        squares += squaredWeight;
        std::array<double, kActions> chipValues{};
        for (int a = 0; a < count; ++a) {
            chipValues[a] = rollout(spot, spot.actions[a], deal, rng);
            result.ev[a] += weight * chipValues[a];
        }
        for (int a = 0; a < count; ++a) {
            for (int b = 0; b < a; ++b) {
                const double difference = chipValues[a] - chipValues[b];
                gaps[a][b].linear += squaredWeight * difference;
                gaps[a][b].square += squaredWeight * difference * difference;
            }
        }
    }
    if (total <= 0 || squares <= 0) throw std::runtime_error("no positive likelihood deals for a situation");
    result.effectiveSamples = total * total / squares;
    for (int a = 0; a < count; ++a) {
        result.ev[a] /= total;
        if (result.ev[a] > result.ev[result.best]) result.best = a;
    }
    for (int a = 0; a < count; ++a) {
        if (a == result.best) continue;
        const int hi = std::max(a, result.best);
        const int lo = std::min(a, result.best);
        const double mean = result.ev[hi] - result.ev[lo];
        const auto& pair = gaps[hi][lo];
        const double variance = (pair.square - 2 * mean * pair.linear + mean * mean * squares) / (total * total);
        result.error[a] = std::sqrt(std::max(0.0, variance));
    }
    return result;
}

void writeResults(std::ostream& out, const std::vector<Situation>& spots, const int trials,
                  int equityTrials, std::uint64_t seed, double elapsed) {
    out << "{\"hands\":[";
    for (int h = 0; h < kHands; ++h) {
        if (h) out << ',';
        out << '\"' << handName(h) << '\"';
    }
    out << "],\"meta\":{\"samples\":" << trials << ",\"equitySamples\":" << equityTrials
        << ",\"seed\":\"" << seed << "\",\"model\":\"weighted-flop-v3\",\"elapsedSeconds\":"
        << std::fixed << std::setprecision(3) << elapsed
        << ",\"profiles\":[{\"id\":\"pressure\",\"label\":\"强防守\","
           "\"description\":\"小盲和大盲面对开注时提高防守及再加注频率，对后位开注的调整更明显。\"},"
           "{\"id\":\"baseline\",\"label\":\"基础防守\","
           "\"description\":\"按开注位置、跟注价格和已投入的死钱决定防守强度。\"}]},\"scenarios\":[\n";
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const auto& spot = spots[i];
        if (i) out << ",\n";
        out << "{\"players\":" << spot.game.players << ",\"hero\":" << spot.hero
            << ",\"profile\":\"" << (spot.pressure ? "pressure" : "baseline")
            << "\",\"mode\":\"" << (spot.opener < 0 ? "rfi" : "vsOpen") << "\",\"opener\":";
        if (spot.opener < 0) out << "null,\"openTo\":null";
        else out << spot.opener << ",\"openTo\":" << spot.openTo;
        out << ",\"pot\":" << spot.game.pot << ",\"actions\":[";
        const auto count = spot.actions.size();
        for (std::size_t a = 0; a < count; ++a) {
            if (a) out << ',';
            const auto action = spot.actions[a];
            static constexpr const char* names[] = {"fold", "check", "call", "raise"};
            out << "{\"kind\":\"" << names[static_cast<int>(action.kind)] << "\",\"to\":"
                << action.to << ",\"add\":" << action.to - spot.game.live[spot.hero] << '}';
        }
        double minEss = trials;
        for (const auto& row : spot.rows) minEss = std::min(minEss, row.effectiveSamples);
        out << "],\"minEffectiveSamples\":" << minEss << ",\"rows\":[";
        for (int h = 0; h < kHands; ++h) {
            if (h) out << ',';
            const auto& row = spot.rows[h];
            out << '[' << row.best << ",[";
            for (std::size_t a = 0; a < count; ++a) {
                if (a) out << ',';
                out << row.ev[a];
            }
            out << "],[";
            for (std::size_t a = 0; a < count; ++a) {
                if (a) out << ',';
                out << row.error[a];
            }
            out << "]]";
        }
        out << "]}";
    }
    out << "]}\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "Usage: preflop-sim OUTPUT SAMPLES EQUITY_SAMPLES SEED THREADS\n";
        return 2;
    }
    try {
        const int samples = std::stoi(argv[2]);
        const int equitySamples = std::stoi(argv[3]);
        const auto seed = std::stoull(argv[4]);
        const int threads = std::stoi(argv[5]);
        if (samples < 128 || equitySamples < 128 || threads < 1 || threads > 64) {
            throw std::invalid_argument("use at least 128 samples and 1–64 threads");
        }
        const auto start = std::chrono::steady_clock::now();
        const auto strengths = opponentStrengths(equitySamples, seed ^ 0xca5ad15eULL);
        std::vector<OpenDistribution> openDistributions;
        openDistributions.reserve(60);
        std::vector<Situation> spots;
        spots.reserve(720);
        for (bool pressure : {true, false}) {
            for (int players = 5; players <= 9; ++players) {
                const auto choices = Game(players).openSizes();
                const std::size_t first = openDistributions.size();
                Game initial(players);
                for (int seat = 0; seat < players - 1; ++seat) {
                    spots.emplace_back(players, seat, -1, 0, pressure, strengths, nullptr);
                    openDistributions.emplace_back(opponentPolicy(initial, initial.actions(), pressure), strengths);
                    initial.apply({Kind::Fold, initial.live[seat]});
                }
                for (int opener = 0; opener < players - 1; ++opener) {
                    for (int hero = opener + 1; hero < players; ++hero) {
                        for (const int amount : choices) {
                            spots.emplace_back(players, hero, opener, amount, pressure, strengths,
                                               &openDistributions[first + opener]);
                        }
                    }
                }
            }
        }
        const auto total = spots.size() * kHands;
        std::cerr << spots.size() << " situations, " << total << " hand rows, " << samples
                  << " paired deals per row, " << threads << " workers\n";
        std::atomic<std::size_t> next{0};
        std::atomic<std::size_t> finished{0};
        std::atomic<bool> failure{false};
        std::vector<std::thread> pool;
        for (int worker = 0; worker < threads; ++worker) {
            pool.emplace_back([&] {
                try {
                    for (;;) {
                        const auto i = next.fetch_add(1, std::memory_order_relaxed);
                        if (i >= total || failure.load(std::memory_order_relaxed)) break;
                        auto& spot = spots[i / kHands];
                        const int hand = static_cast<int>(i % kHands);
                        const auto rowSeed = mix(seed + i % (total / 2) + 0x50464c4f50ULL);
                        spot.rows[hand] = simulate(spot, hand, samples, rowSeed, strengths);
                        const auto done = finished.fetch_add(1, std::memory_order_relaxed) + 1;
                        if (done % (10 * kHands) == 0 || done == total) {
                            std::cerr << "Calculated " << done << " / " << total << " hands\n";
                        }
                    }
                } catch (const std::exception& error) {
                    failure.store(true, std::memory_order_relaxed);
                    std::cerr << error.what() << '\n';
                }
            });
        }
        for (auto& thread : pool) thread.join();
        if (failure) return 1;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::ofstream out(argv[1]);
        if (!out) throw std::runtime_error("cannot open output file");
        writeResults(out, spots, samples, equitySamples, seed, seconds);
        out.close();
        if (!out) throw std::runtime_error("could not write all results");
        std::cerr << "Finished in " << std::fixed << std::setprecision(1) << seconds << " seconds\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
