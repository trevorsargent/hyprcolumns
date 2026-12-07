#include "ColumnsAlgorithm.hpp"

#include <hyprland/src/layout/algorithm/Algorithm.hpp>
#include <hyprland/src/layout/space/Space.hpp>
#include <hyprland/src/layout/target/Target.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/managers/fullscreen/handler/FullscreenHandler.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/output/Monitor.hpp>

#include <hyprutils/string/VarList2.hpp>

#include <hyprland/src/desktop/view/window/WindowMetadata.hpp>
#include <hyprland/src/managers/eventLoop/EventLoopManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/layout/supplementary/DragController.hpp>

#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace Layout;

template <typename T>
static double totalWeight(const std::vector<T>& items) {
    double sum = 0;
    for (const auto& it : items)
        sum += it.weight;
    return sum;
}

static Config::ErrorResult msgError(std::string msg) {
    return Config::configError(std::move(msg), Config::eConfigErrorLevel::ERROR, Config::eConfigErrorCode::INVALID_ARGUMENT);
}

// Identifies a window for as long as it stays open; across a compositor restart
// nothing matches, and the layout starts fresh.
static std::string windowKey(const SP<ITarget>& t) {
    const auto W = t ? t->window() : nullptr;
    return W ? std::format("{:x} {}", (uintptr_t)W.get(), W->metadata().appID()) : "";
}

CColumnsAlgorithm::CColumnsAlgorithm() {
    m_endRestore = g_pEventLoopManager->doLaterLock([this] {
        m_restoring = false;
        m_saved.clear();
        for (auto& col : m_columns) {
            col.savedCol = -1;
            for (auto& cell : col.cells)
                cell.savedRow = -1;
        }
        save();
    });
}

CColumnsAlgorithm::~CColumnsAlgorithm() = default;

std::string CColumnsAlgorithm::stateFile() const {
    const char* dir = getenv("XDG_RUNTIME_DIR");
    if (!dir || !m_parent || !m_parent->space() || !m_parent->space()->workspace())
        return "";
    auto name = m_parent->space()->workspace()->addressableName();
    std::ranges::replace(name, '/', '_');
    return std::format("{}/hyprcolumns/ws-{}", dir, name);
}

// Format, one line per column or window, in order:
//   c <column weight>
//   w <window weight> <windowKey>
void CColumnsAlgorithm::save() const {
    // windows leave the layout one by one when Hyprland tears it down (plugin
    // unload, layout switch); saving then would erase what we want to restore
    if (m_restoring)
        return;
    const auto PATH = stateFile();
    if (PATH.empty())
        return;

    std::ostringstream out;
    for (const auto& col : m_columns) {
        out << "c " << col.weight << "\n";
        for (const auto& cell : col.cells)
            out << "w " << cell.weight << " " << windowKey(cell.target.lock()) << "\n";
    }

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(PATH).parent_path(), ec);
    std::ofstream(PATH, std::ios::trunc) << out.str();
}

void CColumnsAlgorithm::load() {
    m_loaded = true;
    std::ifstream in(stateFile());
    std::string   line;
    int           col = -1, row = 0;
    double        colWeight = 1;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string        kind;
        double             weight = 1;
        ls >> kind >> weight;
        if (!ls || weight <= 0)
            continue;
        if (kind == "c") {
            ++col;
            row       = 0;
            colWeight = weight;
        } else if (kind == "w" && col >= 0) {
            std::string key;
            std::getline(ls >> std::ws, key);
            m_saved[key] = {col, row++, colWeight, weight};
        }
    }
}

bool CColumnsAlgorithm::restore(SP<ITarget> t) {
    if (!m_restoring)
        return false;
    if (!m_loaded)
        load();

    const auto IT = m_saved.find(windowKey(t));
    if (IT == m_saved.end())
        return false;
    const auto& S = IT->second;

    // columns restored so far are kept in saved order; join ours or slot a new one in
    auto colIt = std::ranges::find_if(m_columns, [&](const auto& c) { return c.savedCol >= S.col; });
    if (colIt == m_columns.end() || colIt->savedCol != S.col)
        colIt = m_columns.insert(colIt, SColumn{{}, S.colWeight, S.col});

    auto& cells  = colIt->cells;
    auto  cellIt = std::ranges::find_if(cells, [&](const auto& c) { return c.savedRow > S.row; });
    cells.insert(cellIt, SCell{t, S.cellWeight, S.row});
    return true;
}

std::optional<std::string> CColumnsAlgorithm::layoutName() const {
    return "columns";
}

std::optional<CColumnsAlgorithm::SLocation> CColumnsAlgorithm::locate(const SP<ITarget>& t) const {
    if (!t)
        return std::nullopt;
    for (size_t c = 0; c < m_columns.size(); ++c)
        for (size_t r = 0; r < m_columns[c].cells.size(); ++r)
            if (m_columns[c].cells[r].target.lock() == t)
                return SLocation{c, r};
    return std::nullopt;
}

SP<ITarget> CColumnsAlgorithm::focusedTarget() const {
    const auto WINDOW = Desktop::focusState()->window();
    if (!WINDOW)
        return nullptr;
    const auto TARGET = WINDOW->layoutTarget();
    return locate(TARGET) ? TARGET : nullptr;
}

void CColumnsAlgorithm::insertNearFocus(SP<ITarget> t) {
    if (const auto FOCUSED = focusedTarget()) {
        const auto LOC = *locate(FOCUSED);
        addCell(m_columns[LOC.col], t, LOC.row + 1);
        return;
    }

    if (m_columns.empty())
        insertColumn(0, t);
    else
        addCell(m_columns.back(), t, m_columns.back().cells.size());
}

void CColumnsAlgorithm::detach(const SLocation& loc) {
    auto& cells = m_columns[loc.col].cells;
    cells.erase(cells.begin() + loc.row);
    if (cells.empty())
        m_columns.erase(m_columns.begin() + loc.col);
}

void CColumnsAlgorithm::moveToColumn(SP<ITarget> t, size_t col) {
    const auto LOC = locate(t);
    if (!LOC || LOC->col == col)
        return;

    const bool SOLO = m_columns[LOC->col].cells.size() == 1;

    // already alone in the last column: "a new column after the last" is where it is
    if (SOLO && col >= m_columns.size() && LOC->col == m_columns.size() - 1)
        return;

    detach(*LOC);
    if (SOLO && LOC->col < col)
        --col; // its old column vanished, shifting everything right of it

    if (col >= m_columns.size())
        insertColumn(m_columns.size(), t);
    else
        addCell(m_columns[col], t, m_columns[col].cells.size());
    recalculate();
    save();
}

void CColumnsAlgorithm::soloIntoNewColumn(SP<ITarget> t, size_t insertAt) {
    const auto LOC = locate(t);
    if (!LOC || m_columns[LOC->col].cells.size() == 1)
        return;

    detach(*LOC); // the column keeps other windows, so indices don't shift
    insertColumn(std::min(insertAt, m_columns.size()), t);
    recalculate();
    save();
}

void CColumnsAlgorithm::newTarget(SP<ITarget> target) {
    movedTarget(target, std::nullopt);
}

void CColumnsAlgorithm::movedTarget(SP<ITarget> target, std::optional<Vector2D> focalPoint) {
    // a dropped window was floating while dragged, so it comes back with no
    // focal point; the cursor says where it was dropped
    const bool DROPPED = !focalPoint && g_layoutManager->dragController()->wasDraggingWindow();
    if (DROPPED)
        focalPoint = g_pInputManager->getMouseCoordsInternal();

    if (restore(target)) {
    } else if (focalPoint && !m_columns.empty())
        placeAt(target, *focalPoint, DROPPED);
    else
        insertNearFocus(target);

    recalculate();
    save();
}

// Put a window at a point on screen: into the column under it, above the first
// window whose middle is below it. For a drop, the outermost strip of the screen
// on either side makes a new column there instead (a window arriving from
// another monitor lands at the edge, so it just joins the edge column).
void CColumnsAlgorithm::placeAt(SP<ITarget> t, const Vector2D& point, bool edgesMakeColumns) {
    const auto AREA = m_parent->space()->workArea();
    const auto EDGE = edgesMakeColumns ? AREA.w * 0.05 : -1.0;
    if (point.x < AREA.x + EDGE) {
        insertColumn(0, t);
        return;
    }
    if (point.x > AREA.x + AREA.w - EDGE) {
        insertColumn(m_columns.size(), t);
        return;
    }

    const auto COLSUM = totalWeight(m_columns);
    size_t     col    = 0;
    for (double x = AREA.x; col + 1 < m_columns.size(); ++col) {
        x += AREA.w * m_columns[col].weight / COLSUM;
        if (point.x < x)
            break;
    }

    auto&        cells   = m_columns[col].cells;
    const double CELLSUM = totalWeight(cells);
    size_t       row     = 0;
    for (double y = AREA.y; row < cells.size(); ++row) {
        const double H = AREA.h * cells[row].weight / CELLSUM;
        if (point.y < y + H / 2)
            break;
        y += H;
    }
    addCell(m_columns[col], t, row);
}

void CColumnsAlgorithm::removeTarget(SP<ITarget> target) {
    const auto LOC = locate(target);
    if (!LOC)
        return;

    if (Fullscreen::controller()->isFullscreen(target->window()))
        Fullscreen::controller()->setFullscreenMode(target->window(), Fullscreen::FSMODE_NONE);

    detach(*LOC);
    recalculate();

    // a window closing and Hyprland tearing the whole layout down look the same
    // from here; teardown destroys this instance first, which cancels the save
    m_pendingSave = g_pEventLoopManager->doLaterLock([this] { save(); });
}

constexpr double MIN_PX = 100;

// Grow item i (a column, or a window in its column) by `grow` pixels (negative
// shrinks it), taking the space from every item on one side at once, like
// master's smart resizing: growing takes from each in proportion to how much it
// can still give, shrinking hands space back in proportion to size, so the items
// on that side keep their relative sizes.
template <typename T>
static void resizeAgainstSide(std::vector<T>& cells, size_t i, double grow, bool before, double totalPx) {
    const double SUM  = totalWeight(cells);
    auto         px   = [&](const auto& c) { return totalPx * c.weight / SUM; };
    const size_t FROM = before ? 0 : i + 1;
    const size_t TO   = before ? i : cells.size();
    if (FROM == TO)
        return;

    double spare = 0, sizes = 0;
    for (size_t j = FROM; j < TO; ++j) {
        spare += std::max(0.0, px(cells[j]) - MIN_PX);
        sizes += px(cells[j]);
    }

    grow = std::clamp(grow, std::min(0.0, MIN_PX - px(cells[i])), spare);
    if (grow == 0)
        return;

    for (size_t j = FROM; j < TO; ++j) {
        const double SHARE = grow > 0 ? std::max(0.0, px(cells[j]) - MIN_PX) / spare : px(cells[j]) / sizes;
        cells[j].weight -= grow * SHARE * SUM / totalPx;
    }
    cells[i].weight += grow * SUM / totalPx;
}

// Apply one axis of a resize to item i. `delta` is how far the dragged edge
// moved, or, for a keyboard resize, how much to grow.
template <typename T>
static void resizeAlong(std::vector<T>& items, size_t i, double delta, bool grabbedStartEdge, bool keyboard, double totalPx) {
    const bool FIRST = i == 0, LAST = i + 1 == items.size();
    if (keyboard) { // the last item grows towards the start, the rest towards the end
        resizeAgainstSide(items, i, delta, LAST, totalPx);
        return;
    }
    // a dragged edge pushes against the items on its side; the screen edges
    // can't move, so there the items on the other side give instead
    const bool BEFORE = (grabbedStartEdge || LAST) && !FIRST;
    resizeAgainstSide(items, i, BEFORE ? -delta : delta, BEFORE, totalPx);
}

void CColumnsAlgorithm::resizeTarget(const Vector2D& delta, SP<ITarget> target, eRectCorner corner) {
    const auto LOC = locate(target);
    if (!LOC)
        return;

    const auto AREA     = m_parent->space()->workArea();
    const bool KEYBOARD = corner == CORNER_NONE;
    resizeAlong(m_columns, LOC->col, delta.x, corner & CORNER_LEFT, KEYBOARD, AREA.w);
    resizeAlong(m_columns[LOC->col].cells, LOC->row, delta.y, corner & CORNER_TOP, KEYBOARD, AREA.h);
    recalculate();
    save();
}

void CColumnsAlgorithm::insertColumn(size_t at, SP<ITarget> t) {
    // a new column takes an average share of the width
    const double WEIGHT = m_columns.empty() ? 1.0 : totalWeight(m_columns) / m_columns.size();
    m_columns.insert(m_columns.begin() + at, SColumn{{SCell{t, 1.0}}, WEIGHT});
}

void CColumnsAlgorithm::addCell(SColumn& col, SP<ITarget> t, size_t at) {
    const double WEIGHT = col.cells.empty() ? 1.0 : totalWeight(col.cells) / col.cells.size();
    col.cells.insert(col.cells.begin() + at, SCell{t, WEIGHT});
}

void CColumnsAlgorithm::recalculate(eRecalculateReason) {
    if (!m_parent || !m_parent->space())
        return;

    for (auto& col : m_columns)
        std::erase_if(col.cells, [](const auto& cell) { return cell.target.expired(); });
    std::erase_if(m_columns, [](const auto& col) { return col.cells.empty(); });

    if (Fullscreen::controller()->hasFullscreen(m_parent->space()->workspace(), true)) {
        m_defaultFullscreenHandler->syncTargetSizeAndPosition();
        return;
    }

    if (m_columns.empty())
        return;

    const auto   AREA     = m_parent->space()->workArea();
    const double COLSUM   = totalWeight(m_columns);
    double       x        = AREA.x;

    for (const auto& col : m_columns) {
        const double WIDTH   = AREA.w * col.weight / COLSUM;
        const double CELLSUM = totalWeight(col.cells);
        double       y       = AREA.y;
        for (const auto& cell : col.cells) {
            const double HEIGHT = AREA.h * cell.weight / CELLSUM;
            cell.target.lock()->setPositionGlobal(CBox{x, y, WIDTH, HEIGHT});
            y += HEIGHT;
        }
        x += WIDTH;
    }
}

void CColumnsAlgorithm::swapTargets(SP<ITarget> a, SP<ITarget> b) {
    const auto LA = locate(a);
    const auto LB = locate(b);
    if (LA)
        m_columns[LA->col].cells[LA->row].target = b;
    if (LB)
        m_columns[LB->col].cells[LB->row].target = a;
    save();
}

void CColumnsAlgorithm::moveTargetInDirection(SP<ITarget> t, Math::eDirection dir, bool) {
    const auto LOC = locate(t);
    if (!LOC)
        return;

    switch (dir) {
        case Math::DIRECTION_UP:
        case Math::DIRECTION_DOWN: {
            auto&      cells = m_columns[LOC->col].cells;
            const bool UP    = dir == Math::DIRECTION_UP;
            if ((UP && LOC->row == 0) || (!UP && LOC->row + 1 == cells.size()))
                return;
            // swap the windows but leave the sizes where they are
            std::swap(cells[LOC->row].target, cells[UP ? LOC->row - 1 : LOC->row + 1].target);
            recalculate();
            save();
            return;
        }
        case Math::DIRECTION_LEFT:
        case Math::DIRECTION_RIGHT: {
            const bool LEFT = dir == Math::DIRECTION_LEFT;
            const bool EDGE = LEFT ? LOC->col == 0 : LOC->col + 1 == m_columns.size();

            if (!EDGE) {
                moveToColumn(t, LEFT ? LOC->col - 1 : LOC->col + 1);
                return;
            }

            // at the edge, a shared column gives the window up to a new column there
            if (m_columns[LOC->col].cells.size() > 1) {
                soloIntoNewColumn(t, LEFT ? 0 : m_columns.size());
                return;
            }

            // a lone window at the edge goes to the next monitor, like the built-in layouts
            static auto PMONITORFALLBACK = CConfigValue<Config::INTEGER>("binds:window_direction_monitor_fallback");
            if (!*PMONITORFALLBACK || !t->space() || !t->space()->workspace())
                return;

            const auto MONITOR = t->space()->workspace()->m_monitor.lock();
            const auto TARGET  = State::monitorState()->query().relativeTo(MONITOR).inDirection(dir).run();
            if (!TARGET || TARGET == MONITOR)
                return;

            if (t->window())
                t->window()->presentation().setAnimationsToMove();
            t->assignToSpace(TARGET->m_activeWorkspace->space(), focalPointForDir(t, dir));
            return;
        }
        default: return;
    }
}

SP<ITarget> CColumnsAlgorithm::getNextCandidate(SP<ITarget> old) {
    const auto  POINT = old ? old->position().middle() : Vector2D{};
    SP<ITarget> best;
    double      bestDist = 0;
    for (const auto& col : m_columns) {
        for (const auto& cell : col.cells) {
            const auto T = cell.target.lock();
            if (!T || T == old)
                continue;
            const double DIST = T->position().middle().distanceSq(POINT);
            if (!best || DIST < bestDist) {
                best     = T;
                bestDist = DIST;
            }
        }
    }
    return best;
}

Config::ErrorResult CColumnsAlgorithm::layoutMsg(const std::string_view& sv) {
    Hyprutils::String::CVarList2 vars(std::string{sv}, 0, 's');
    if (vars.size() < 1)
        return msgError("columns: layoutmsg needs a command");

    const auto COMMAND = std::string{vars[0]};
    const auto FOCUSED = focusedTarget();

    if (COMMAND == "newcol") {
        if (!FOCUSED)
            return msgError("columns: no focused tiled window");
        const auto SIDE = vars.size() > 1 ? std::string{vars[1]} : "right";
        if (SIDE != "left" && SIDE != "right")
            return msgError(std::format("columns: newcol side must be left or right, not '{}'", SIDE));
        const auto COL = locate(FOCUSED)->col;
        soloIntoNewColumn(FOCUSED, SIDE == "left" ? COL : COL + 1);
        return {};
    }

    if (COMMAND == "movetocol") {
        if (vars.size() < 2)
            return msgError("columns: movetocol needs a column number");
        const auto ARG = std::string{vars[1]};
        size_t     n   = 0;
        if (std::from_chars(ARG.data(), ARG.data() + ARG.size(), n).ec != std::errc{} || n < 1)
            return msgError(std::format("columns: bad column number '{}'", ARG));
        if (!FOCUSED)
            return msgError("columns: no focused tiled window");
        moveToColumn(FOCUSED, n - 1);
        return {};
    }

    return msgError(std::format("columns: unknown layoutmsg '{}'", COMMAND));
}

std::optional<Vector2D> CColumnsAlgorithm::predictSizeForNewTarget() {
    const auto AREA = m_parent->space()->workArea();
    if (m_columns.empty())
        return AREA.size();

    const auto  FOCUSED = focusedTarget();
    const auto& COL     = FOCUSED ? m_columns[locate(FOCUSED)->col] : m_columns.back();
    return Vector2D{AREA.w * COL.weight / totalWeight(m_columns), AREA.h / (COL.cells.size() + 1)};
}
