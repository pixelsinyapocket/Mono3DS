// Pixels inya pocket | GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace MonoView {
enum class Confidence { Unknown, Probable, Confirmed, Inactive, Uncertain };
enum class Relevance { Unknown, Essential, Contextual, Inactive };
enum class Surface { Both, Primary, Secondary, Overlay, Native, Keyboard };
enum class Route { Game, Native };
struct Evidence {
    Confidence confidence{};
    Relevance primary{}, secondary{};
    unsigned owner{}; // Session-local adapter context. Zero never owns actions.
    unsigned actions{};
    bool complete{}, keyboard{};
};
struct Decision {
    Surface surface = Surface::Both;
    Route route = Route::Game;
    unsigned owner{}, actions{};
};
constexpr Decision Resolve(Evidence e) {
    if (e.confidence == Confidence::Inactive && e.primary == Relevance::Essential &&
        e.secondary == Relevance::Inactive)
        return {Surface::Primary};
    if (e.confidence != Confidence::Confirmed)
        return {};
    if (e.primary == Relevance::Inactive && e.secondary == Relevance::Essential)
        return {Surface::Secondary};
    if (e.keyboard)
        return {Surface::Keyboard};
    if (e.primary == Relevance::Essential && e.secondary == Relevance::Contextual) {
        if (e.complete && e.owner && e.actions)
            return {Surface::Native, Route::Native, e.owner, e.actions};
        return {Surface::Overlay};
    }
    return {};
}

// Only a brief loss of evidence within an existing interaction may keep
// an overlay. Always use the current original LCD and drop synthetic actions.
struct Transition {
    unsigned owner{}, gaps{};
    Decision Apply(Evidence e) {
        if (e.confidence == Confidence::Uncertain && owner && e.owner == owner && gaps < 2) {
            ++gaps;
            return {Surface::Overlay};
        }
        const auto d = Resolve(e);
        owner = d.surface == Surface::Overlay || d.surface == Surface::Native ? e.owner : 0;
        gaps = 0;
        return d;
    }
};
} // namespace MonoView
