#include "AYUI/Constraint.h"
#include "AYUI/Widget.h"
// AYWidget.h provides the full CompoundWidget definition that
// ConstraintPanel inherits from. Without this include the class
// hierarchy is incomplete and methods like getWidth/getHeight/
// addChild aren't visible.

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>
#include <utility>

namespace ayt::ui {

// ---------------------------------------------------------------------------
// ConstraintVar
// ---------------------------------------------------------------------------

namespace {
int g_nextVarId = 1;
}

ConstraintVar::ConstraintVar()
    : _id(g_nextVarId++), _fixed(false), _value(0.0f) {}

ConstraintVar::ConstraintVar(float fixed)
    : _id(g_nextVarId++), _fixed(true), _value(fixed) {}

ConstraintVar::~ConstraintVar() = default;

float ConstraintVar::getValue() const { return _value; }

void ConstraintVar::setValue(float v) {
    _value = v;
}

bool ConstraintVar::isFixed() const { return _fixed; }

void ConstraintVar::setFixed(float v) {
    _fixed = true;
    _value = v;
}

// ---------------------------------------------------------------------------
// makeConstraint helper
// ---------------------------------------------------------------------------

LinearConstraint makeConstraint(
    const std::vector<std::pair<float, ConstraintVar*>>& terms,
    ConstraintOp op,
    float rhs,
    float strength)
{
    LinearConstraint c(op, rhs);
    c.strength = strength;
    c.terms.reserve(terms.size());
    for (const auto& t : terms) {
        c.terms.push_back({t.first, t.second});
    }
    return c;
}

// ---------------------------------------------------------------------------
// CassowarySolver — simplified iterative solver
// ---------------------------------------------------------------------------

CassowarySolver::CassowarySolver() = default;
CassowarySolver::~CassowarySolver() = default;

int CassowarySolver::addConstraint(const LinearConstraint& c) {
    int id = _nextId++;
    _constraints.push_back({id, c});
    return id;
}

void CassowarySolver::removeConstraint(int id) {
    _constraints.erase(
        std::remove_if(_constraints.begin(), _constraints.end(),
            [id](const StoredConstraint& sc) { return sc.id == id; }),
        _constraints.end());
}

void CassowarySolver::clear() {
    _constraints.clear();
}

void CassowarySolver::solve() {
    if (_constraints.empty()) return;

    struct Term { double coeff; ConstraintVar* var; };
    struct Projection {
        std::vector<Term> terms;
        ConstraintOp op;
        double rhs;
        double strength;
        double normSquared = 0.0;
    };
    const auto addTerm = [](Projection& row, double coeff, ConstraintVar* var) {
        const auto existing = std::find_if(row.terms.begin(), row.terms.end(),
            [&](const Term& value) { return value.var == var; });
        if (existing == row.terms.end()) row.terms.push_back({coeff, var});
        else existing->coeff += coeff;
    };
    constexpr double kEpsilon = 1e-9;
    const auto removeZeros = [&](Projection& row) {
        std::erase_if(row.terms, [&](const Term& term) { return std::abs(term.coeff) <= kEpsilon; });
    };
    std::vector<Projection> equations;
    std::vector<Projection> projections;
    bool hasSoft = false;
    for (const auto& entry : _constraints) {
        const auto& source = entry.c;
        Projection projection{{}, source.op, source.rhs, std::clamp(source.strength, 0.0f, 1.0f)};
        for (const auto& term : source.terms) {
            if (term.var == nullptr) continue;
            if (term.var->isFixed()) {
                projection.rhs -= static_cast<double>(term.coeff) * term.var->getValue();
                continue;
            }
            addTerm(projection, term.coeff, term.var);
        }
        if (projection.op == ConstraintOp::EQ && projection.strength >= 1.0) {
            equations.push_back(std::move(projection));
        } else if (projection.strength > 0) {
            projections.push_back(std::move(projection));
        }
    }

    // Keep one dependent variable per independent required equality. Soft
    // stays and required inequalities operate only on the remaining variables.
    std::vector<Projection> basis;
    const auto eliminate = [&](Projection& row) {
        for (const auto& equation : basis) {
            const auto pivot = std::find_if(row.terms.begin(), row.terms.end(),
                [&](const Term& term) { return term.var == equation.terms.front().var; });
            if (pivot == row.terms.end()) continue;
            const double factor = pivot->coeff;
            if (factor == 0.0) continue;
            row.rhs -= factor * equation.rhs;
            for (const auto& term : equation.terms) addTerm(row, -factor * term.coeff, term.var);
        }
        removeZeros(row);
    };
    for (auto& equation : equations) {
        eliminate(equation);
        if (equation.terms.empty()) continue;
        const auto pivot = std::max_element(equation.terms.begin(), equation.terms.end(),
            [](const Term& a, const Term& b) { return std::abs(a.coeff) < std::abs(b.coeff); });
        std::iter_swap(equation.terms.begin(), pivot);
        const double divisor = equation.terms.front().coeff;
        equation.rhs /= divisor;
        for (auto& term : equation.terms) term.coeff /= divisor;
        basis.push_back(std::move(equation));
    }
    for (auto& row : projections) {
        eliminate(row);
        for (const auto& term : row.terms) row.normSquared += term.coeff * term.coeff;
        hasSoft |= row.strength < 1.0 && row.normSquared > 0.0;
    }

    constexpr int kMaxIterations = 256;
    constexpr double kConvergence = 1e-6;
    const auto solvePass = [&](bool requiredOnly) {
        for (int iter = 0; iter < kMaxIterations; ++iter) {
            bool changed = false;
            for (const auto& row : projections) {
                if (row.normSquared == 0.0 || (requiredOnly && row.strength < 1.0)) continue;
                double residual = row.rhs;
                for (const auto& term : row.terms) {
                    residual -= static_cast<double>(term.coeff) * term.var->getValue();
                }
                if ((row.op == ConstraintOp::LE && residual >= 0.0)
                    || (row.op == ConstraintOp::GE && residual <= 0.0)) continue;
                const double delta = residual * row.strength / row.normSquared;
                for (const auto& term : row.terms) {
                    const float old = term.var->getValue();
                    const float next = static_cast<float>(old + delta * term.coeff);
                    changed |= std::abs(static_cast<double>(next) - old) > kConvergence;
                    term.var->setValue(next);
                }
            }
            if (!changed) break;
        }
    };
    if (hasSoft) solvePass(false);
    solvePass(true);
    for (auto it = basis.rbegin(); it != basis.rend(); ++it) {
        double value = it->rhs;
        for (size_t i = 1; i < it->terms.size(); ++i) {
            value -= it->terms[i].coeff * it->terms[i].var->getValue();
        }
        it->terms.front().var->setValue(static_cast<float>(value));
    }
}

// ---------------------------------------------------------------------------
// ConstraintPanel
// ---------------------------------------------------------------------------

ConstraintPanel::ConstraintPanel() = default;

ConstraintPanel::~ConstraintPanel() = default;

ConstraintPanel::Vars ConstraintPanel::addConstraintWidget(
    Widget* w,
    const std::vector<ParentAnchor>& parents,
    const std::vector<SiblingAnchor>& siblings,
    float preferredW,
    float preferredH)
{
    if (w == nullptr) return {};
    Vars v;
    v.w.setValue(preferredW);
    v.h.setValue(preferredH);
    Entry e;
    e.widget = w;
    e.vars = v;
    e.parents = parents;
    e.siblings = siblings;
    e.preferredW = preferredW;
    e.preferredH = preferredH;
    _entries.push_back(e);
    addChild(w);
    return v;
}

size_t ConstraintPanel::count() const {
    return _entries.size();
}

void ConstraintPanel::solve() {
    _solver.clear();

    const float pW = getWidth();
    const float pH = getHeight();
    // For "inset" sides (Right/Bottom) the value is parent's far edge
    // minus the margin — margin is the inset distance from that edge.
    // For "outset" sides (Left/Top/CenterX/CenterY) the margin is added
    // to the corresponding parent coordinate. For Width/Height the
    // margin is added directly to the parent's size.
    auto parentVarFor = [&](ParentAnchor::Side s, float margin) -> float {
        switch (s) {
            case ParentAnchor::Left:   return 0.0f + margin;
            case ParentAnchor::Right:  return pW - margin;
            case ParentAnchor::Top:    return 0.0f + margin;
            case ParentAnchor::Bottom: return pH - margin;
            case ParentAnchor::CenterX: return pW * 0.5f + margin;
            case ParentAnchor::CenterY: return pH * 0.5f + margin;
            case ParentAnchor::Width:  return pW - margin;
            case ParentAnchor::Height: return pH - margin;
        }
        return 0.0f;
    };

    for (auto& e : _entries) {
        // Soft stays on w / h (preferred size).
        {
            LinearConstraint stayW(ConstraintOp::EQ, e.preferredW);
            stayW.strength = 0.001f;
            stayW.terms.push_back({1.0f, &e.vars.w});
            _solver.addConstraint(stayW);
        }
        {
            LinearConstraint stayH(ConstraintOp::EQ, e.preferredH);
            stayH.strength = 0.001f;
            stayH.terms.push_back({1.0f, &e.vars.h});
            _solver.addConstraint(stayH);
        }

        for (const auto& pa : e.parents) {
            float parentVal = parentVarFor(pa.side, pa.margin);
            LinearConstraint lc(ConstraintOp::EQ, parentVal);
            switch (pa.side) {
                case ParentAnchor::Left:
                    lc.terms.push_back({1.0f, &e.vars.x});
                    break;
                case ParentAnchor::Right:
                    lc.terms.push_back({1.0f, &e.vars.x});
                    lc.terms.push_back({1.0f, &e.vars.w});
                    break;
                case ParentAnchor::Top:
                    lc.terms.push_back({1.0f, &e.vars.y});
                    break;
                case ParentAnchor::Bottom:
                    lc.terms.push_back({1.0f, &e.vars.y});
                    lc.terms.push_back({1.0f, &e.vars.h});
                    break;
                case ParentAnchor::CenterX:
                    lc.terms.push_back({1.0f, &e.vars.x});
                    lc.terms.push_back({0.5f, &e.vars.w});
                    break;
                case ParentAnchor::CenterY:
                    lc.terms.push_back({1.0f, &e.vars.y});
                    lc.terms.push_back({0.5f, &e.vars.h});
                    break;
                case ParentAnchor::Width:
                    lc.terms.push_back({1.0f, &e.vars.w});
                    break;
                case ParentAnchor::Height:
                    lc.terms.push_back({1.0f, &e.vars.h});
                    break;
            }
            _solver.addConstraint(lc);
        }

        for (const auto& sa : e.siblings) {
            if (sa.sibling == nullptr) continue;
            for (auto& other : _entries) {
                if (other.widget == sa.sibling) {
                    float siblingVal = sa.margin;
                    LinearConstraint lc(ConstraintOp::EQ, siblingVal);
                    switch (sa.side) {
                        case SiblingAnchor::Left:
                            lc.terms.push_back({1.0f, &e.vars.x});
                            lc.terms.push_back({-1.0f, &other.vars.x});
                            break;
                        case SiblingAnchor::Right:
                            lc.terms.push_back({1.0f, &e.vars.x});
                            lc.terms.push_back({-1.0f, &other.vars.x});
                            lc.terms.push_back({-1.0f, &other.vars.w});
                            break;
                        case SiblingAnchor::Top:
                            lc.terms.push_back({1.0f, &e.vars.y});
                            lc.terms.push_back({-1.0f, &other.vars.y});
                            break;
                        case SiblingAnchor::Bottom:
                            lc.terms.push_back({1.0f, &e.vars.y});
                            lc.terms.push_back({-1.0f, &other.vars.y});
                            lc.terms.push_back({-1.0f, &other.vars.h});
                            break;
                        case SiblingAnchor::CenterX:
                            lc.terms.push_back({1.0f, &e.vars.x});
                            lc.terms.push_back({0.5f, &e.vars.w});
                            lc.terms.push_back({-1.0f, &other.vars.x});
                            lc.terms.push_back({-0.5f, &other.vars.w});
                            break;
                        case SiblingAnchor::CenterY:
                            lc.terms.push_back({1.0f, &e.vars.y});
                            lc.terms.push_back({0.5f, &e.vars.h});
                            lc.terms.push_back({-1.0f, &other.vars.y});
                            lc.terms.push_back({-0.5f, &other.vars.h});
                            break;
                    }
                    _solver.addConstraint(lc);
                    break;
                }
            }
        }
    }

    _solver.solve();

    for (const auto& e : _entries) {
        if (e.widget == nullptr) continue;
        e.widget->setPosition(
            math::FVector2(e.vars.x.getValue(), e.vars.y.getValue()));
        e.widget->setSize(
            math::FVector2(e.vars.w.getValue(), e.vars.h.getValue()));
    }
}

void ConstraintPanel::performLayout() {
    solve();
    // Cascade layout to children — inlined because calling
    // compoundDescendLayout(this) hit an MSVC ambiguity (Widget* vs
    // ConstraintPanel* in static_cast context). The Widget base
    // class's children list is what CompoundWidget::performLayout
    // would iterate anyway.
    for (size_t i = 0; i < _children.size(); ++i) {
        _children[i]->performLayout();
    }
}

} // namespace ayt::ui
