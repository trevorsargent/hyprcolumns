#pragma once

#include <hyprland/src/layout/algorithm/TiledAlgorithm.hpp>

#include <map>
#include <vector>

struct SEventLoopDoLaterLock;

// Windows live in columns across the work area, stacked top to bottom within a
// column. Widths and heights are relative weights, so they can be resized and
// rescale when columns or windows come and go. A new window joins the focused
// window's column, and a column that loses its last window disappears.
class CColumnsAlgorithm : public Layout::ITiledAlgorithm {
  public:
    CColumnsAlgorithm();
    ~CColumnsAlgorithm() override;

    void                            newTarget(SP<Layout::ITarget> target) override;
    void                            movedTarget(SP<Layout::ITarget> target, std::optional<Vector2D> focalPoint = std::nullopt) override;
    void                            removeTarget(SP<Layout::ITarget> target) override;
    void                            resizeTarget(const Vector2D& delta, SP<Layout::ITarget> target, Layout::eRectCorner corner = Layout::CORNER_NONE) override;
    void                            recalculate(Layout::eRecalculateReason reason = Layout::RECALCULATE_REASON_UNKNOWN) override;
    void                            swapTargets(SP<Layout::ITarget> a, SP<Layout::ITarget> b) override;
    void                            moveTargetInDirection(SP<Layout::ITarget> t, Math::eDirection dir, bool silent) override;
    SP<Layout::ITarget>             getNextCandidate(SP<Layout::ITarget> old) override;
    Config::ErrorResult             layoutMsg(const std::string_view& sv) override;
    std::optional<Vector2D>         predictSizeForNewTarget() override;
    std::optional<std::string>      layoutName() const override;

    struct SCell {
        WP<Layout::ITarget> target;
        double              weight = 1.0;
        int                 savedRow = -1; // position in the saved layout while restoring
    };

    struct SColumn {
        std::vector<SCell> cells;
        double             weight = 1.0;
        int                savedCol = -1;
    };

    // Where a window sat when the layout was last saved, keyed by windowKey().
  private:
    struct SSaved {
        int    col, row;
        double colWeight, cellWeight;
    };

    struct SLocation {
        size_t col;
        size_t row;
    };

    std::vector<SColumn>     m_columns;

    // A fresh instance (plugin reload, layout switch) receives every existing
    // window in one synchronous burst; until that burst ends, windows found in
    // the saved layout go back where they were.
    bool                              m_restoring = true;
    bool                              m_loaded    = false;
    std::map<std::string, SSaved>     m_saved;
    UP<SEventLoopDoLaterLock>         m_endRestore;
    UP<SEventLoopDoLaterLock>         m_pendingSave;

    std::string              stateFile() const;
    void                     load();
    void                     save() const;
    bool                     restore(SP<Layout::ITarget> t);

    std::optional<SLocation> locate(const SP<Layout::ITarget>& t) const;
    SP<Layout::ITarget>      focusedTarget() const;
    void                     insertNearFocus(SP<Layout::ITarget> t);
    void                     placeAt(SP<Layout::ITarget> t, const Vector2D& point, bool edgesMakeColumns);
    void                     detach(const SLocation& loc);
    void                     moveToColumn(SP<Layout::ITarget> t, size_t col);
    void                     soloIntoNewColumn(SP<Layout::ITarget> t, size_t insertAt);
    void                     insertColumn(size_t at, SP<Layout::ITarget> t);
    void                     addCell(SColumn& col, SP<Layout::ITarget> t, size_t at);
};
