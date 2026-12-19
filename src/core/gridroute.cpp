#include "gridroute.h"

#include <QSet>
#include <QtGlobal>

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <queue>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ppcb {

namespace {

// The eight directions, clockwise from the right, with y growing downwards;
// the level and upright ones are the even ones.
constexpr int DIRECTIONS = 8;
constexpr int STEP_COLUMN[DIRECTIONS] = {1, 1, 0, -1, -1, -1, 0, 1};
constexpr int STEP_ROW[DIRECTIONS] = {0, 1, 1, 1, 0, -1, -1, -1};

// No direction yet: at a start, or just after a change of layer.
constexpr int NO_DIRECTION = -1;

// A place of the search: a node and the direction of the step into it.
struct State
{
    GridNode node;
    int direction = NO_DIRECTION;
    // Steps since the last jump, up to GridRouteRules::jumpSpacing.
    int sinceJump = 0;
};

class Search
{
public:
    explicit Search(const GridRouteRules &rules) : rules_(rules) {}

    bool contains(const GridNode &node) const
    {
        return node.column >= 0 && node.column < rules_.columns && node.row >= 0
               && node.row < rules_.rows && node.layer >= 0 && node.layer < rules_.layers;
    }

    qint64 nodeKey(const GridNode &node) const
    {
        return (qint64(node.layer) * rules_.rows + node.row) * rules_.columns + node.column;
    }

    // How many counts of steps since a jump a state may hold.
    qint64 spacings() const { return qint64(rules_.jumpSpacing) + 1; }

    qint64 stateKey(const State &state) const
    {
        return (nodeKey(state.node) * (DIRECTIONS + 1) + (state.direction + 1)) * spacings()
               + state.sinceJump;
    }

    State stateOf(qint64 key) const
    {
        State state;
        state.sinceJump = int(key % spacings());
        key /= spacings();
        state.direction = int(key % (DIRECTIONS + 1)) - 1;
        qint64 node = key / (DIRECTIONS + 1);
        state.node.column = int(node % rules_.columns);
        node /= rules_.columns;
        state.node.row = int(node % rules_.rows);
        state.node.layer = int(node / rules_.rows);
        return state;
    }

    // What turning from 'from' to 'to' costs; negative when it is too sharp.
    qint64 bendCost(int from, int to) const
    {
        if (from == NO_DIRECTION || from == to)
            return 0;
        const int turn = std::abs(from - to);
        switch (qMin(turn, DIRECTIONS - turn)) {
        case 1:
            return rules_.bend45Cost;
        case 2:
            return rules_.bend90Cost;
        default:
            return -1;
        }
    }

    // The least a way from 'node' to a goal can cost: its length were
    // nothing in the way, so that the search finds the cheapest way. The
    // layer counts for nothing: each column and row of the goals once.
    qint64 estimate(const GridNode &node) const
    {
        if (rules_.goalEstimate)
            return rules_.goalEstimate(node);
        qint64 best = -1;
        for (const auto &[column, row] : goalPlaces_) {
            const qint64 dx = std::abs(column - node.column);
            const qint64 dy = std::abs(row - node.row);
            const qint64 cost = rules_.diagonal
                                    ? qMin(dx, dy) * rules_.diagonalCost
                                          + (qMax(dx, dy) - qMin(dx, dy)) * rules_.straightCost
                                    : (dx + dy) * rules_.straightCost;
            if (best < 0 || cost < best)
                best = cost;
        }
        return best;
    }

    QList<GridNode> run(const QList<GridNode> &starts, const QList<GridNode> &goals)
    {
        if (rules_.columns <= 0 || rules_.rows <= 0 || rules_.layers <= 0)
            return {};
        QSet<qint64> places;
        for (const GridNode &goal : goals) {
            if (!contains(goal) || goalKeys_.contains(nodeKey(goal)))
                continue;
            goalKeys_.insert(nodeKey(goal));
            const qint64 place = qint64(goal.row) * rules_.columns + goal.column;
            if (!places.contains(place)) {
                places.insert(place);
                goalPlaces_.push_back({goal.column, goal.row});
            }
        }
        if (goalKeys_.isEmpty() && !rules_.isGoal)
            return {};
        for (const GridNode &start : starts) {
            if (!contains(start))
                continue;
            const qint64 cost = rules_.startCost ? rules_.startCost(start) : 0;
            if (cost >= 0)
                reach(State{start, NO_DIRECTION, rules_.jumpSpacing}, cost, -1);
        }
        int expanded = 0;
        while (!open_.empty()) {
            const auto [estimated, cost, order, key] = open_.top();
            Q_UNUSED(estimated);
            Q_UNUSED(order);
            open_.pop();
            if (cost > best_.at(key).cost)
                continue; // reached cheaper since
            const State state = stateOf(key);
            if (goalKeys_.contains(nodeKey(state.node))
                || (rules_.isGoal && rules_.isGoal(state.node)))
                return pathTo(key);
            if (rules_.keepGoing && expanded % GRID_KEEP_GOING_EVERY == 0
                && !rules_.keepGoing())
                return {};
            if (++expanded > rules_.maxExpanded)
                return {};
            expand(state, cost, key);
        }
        return {};
    }

private:
    struct Reached
    {
        qint64 cost = 0;
        qint64 from = -1;
    };

    // Estimated total, cost so far, order of reaching, state: the lowest
    // first, and of equals the one reached first, so that the result does
    // not depend on the queue.
    using Entry = std::tuple<qint64, qint64, qint64, qint64>;

    void reach(const State &state, qint64 cost, qint64 from)
    {
        const qint64 key = stateKey(state);
        const auto found = best_.find(key);
        if (found != best_.end() && found->second.cost <= cost)
            return;
        // Nor when the same place was reached as cheaply farther from the last
        // jump, from where a way can do all it can from here. Not so where a
        // jump has just landed: landedLayerCost counts there.
        if (state.sinceJump > 0) {
            State farther = state;
            while (++farther.sinceJump <= rules_.jumpSpacing) {
                const auto there = best_.find(stateKey(farther));
                if (there != best_.end() && there->second.cost <= cost)
                    return;
            }
        }
        best_[key] = Reached{cost, from};
        open_.push(Entry{cost + estimate(state.node), cost, order_++, key});
    }

    void expand(const State &state, qint64 cost, qint64 key)
    {
        const int step = rules_.diagonal ? 1 : 2;
        for (int direction = 0; direction < DIRECTIONS; direction += step) {
            const GridNode next{state.node.column + STEP_COLUMN[direction],
                                state.node.row + STEP_ROW[direction], state.node.layer};
            if (!contains(next))
                continue;
            const qint64 bend = bendCost(state.direction, direction);
            if (bend < 0)
                continue;
            qint64 extra = 0;
            if (rules_.stepCost) {
                extra = rules_.stepCost(state.node, next);
                if (extra < 0)
                    continue;
            }
            const qint64 length = direction % 2 == 0 ? rules_.straightCost : rules_.diagonalCost;
            reach(State{next, direction, std::min(state.sinceJump + 1, rules_.jumpSpacing)},
                  cost + length + bend + extra, key);
        }
        // A jump only so many steps after the last one.
        if (rules_.jumps && state.sinceJump >= rules_.jumpSpacing) {
            for (const GridJump &jump : rules_.jumps(state.node)) {
                if (contains(jump.to) && jump.cost >= 0)
                    reach(State{jump.to, NO_DIRECTION, 0}, cost + jump.cost, key);
            }
        }
        // Every way starts as far from a jump as jumpSpacing asks.
        const bool landed = rules_.landedLayerCost && rules_.jumpSpacing > 0 && state.sinceJump == 0;
        const auto &layerCost = landed ? rules_.landedLayerCost : rules_.layerCost;
        if (!layerCost)
            return;
        for (int layer = 0; layer < rules_.layers; ++layer) {
            if (layer == state.node.layer)
                continue;
            const qint64 change = layerCost(state.node, layer);
            if (change < 0)
                continue;
            const GridNode next{state.node.column, state.node.row, layer};
            reach(State{next, NO_DIRECTION, state.sinceJump}, cost + change, key);
        }
    }

    QList<GridNode> pathTo(qint64 key) const
    {
        QList<GridNode> path;
        for (qint64 at = key; at >= 0; at = best_.at(at).from)
            path.append(stateOf(at).node);
        std::reverse(path.begin(), path.end());
        return path;
    }

    const GridRouteRules &rules_;
    // The columns and rows of the goals, each once.
    std::vector<std::pair<int, int>> goalPlaces_;
    QSet<qint64> goalKeys_;
    std::unordered_map<qint64, Reached> best_;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open_;
    qint64 order_ = 0;
};

} // namespace

QList<GridNode> gridRoute(const GridRouteRules &rules, const QList<GridNode> &starts,
                          const QList<GridNode> &goals)
{
    return Search(rules).run(starts, goals);
}

int gridPlaces(const GridRouteRules &rules)
{
    const qint64 places = qint64(std::max(rules.columns, 0)) * std::max(rules.rows, 0)
                          * std::max(rules.layers, 0) * (DIRECTIONS + 1);
    return int(std::min<qint64>(places, std::numeric_limits<int>::max()));
}

std::vector<int> gridDistances(const GridRouteRules &rules, const QList<GridNode> &places)
{
    constexpr int FAR_OFF = std::numeric_limits<int>::max();
    const int columns = std::max(rules.columns, 0);
    const int rows = std::max(rules.rows, 0);
    std::vector<int> away(std::size_t(columns) * rows, FAR_OFF);
    for (const GridNode &place : places) {
        if (place.column >= 0 && place.column < columns && place.row >= 0 && place.row < rows)
            away[std::size_t(place.row) * columns + place.column] = 0;
    }
    // Once down and once up, each node from the four gone over before it.
    const auto nearer = [&](int column, int row, int fromColumn, int fromRow, int cost) {
        if (fromColumn < 0 || fromColumn >= columns || fromRow < 0 || fromRow >= rows)
            return;
        const int from = away[std::size_t(fromRow) * columns + fromColumn];
        int &own = away[std::size_t(row) * columns + column];
        if (from != FAR_OFF)
            own = std::min(own, from + cost);
    };
    const auto sweep = [&](int column, int row, int back) {
        nearer(column, row, column + back, row, rules.straightCost);
        nearer(column, row, column, row + back, rules.straightCost);
        nearer(column, row, column - 1, row + back, rules.diagonalCost);
        nearer(column, row, column + 1, row + back, rules.diagonalCost);
    };
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column)
            sweep(column, row, -1);
    }
    for (int row = rows - 1; row >= 0; --row) {
        for (int column = columns - 1; column >= 0; --column)
            sweep(column, row, 1);
    }
    return away;
}

QList<GridNode> gridCorners(const QList<GridNode> &path)
{
    const auto stepOf = [](const GridNode &a, const GridNode &b) {
        return std::make_tuple(b.column - a.column, b.row - a.row, b.layer - a.layer);
    };
    QList<GridNode> corners;
    for (int i = 0; i < path.size(); ++i) {
        if (i == 0 || i == path.size() - 1
            || stepOf(path.at(i - 1), path.at(i)) != stepOf(path.at(i), path.at(i + 1)))
            corners.append(path.at(i));
    }
    return corners;
}

} // namespace ppcb
