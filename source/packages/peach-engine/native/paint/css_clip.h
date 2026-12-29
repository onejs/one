#pragma once

#include "../core/style/effect_style.h"
#include "../layout/layout.h"
#include "box_geometry.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkRRect.h"
#include "include/pathops/SkPathOps.h"
#include "include/utils/SkParsePath.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace peach_paint::css_clip {

struct Length {
    float px, fraction;
    float resolve(float size) const { return px + fraction * size; }
    float radius(float size, float near, float far) const {
        if (px == -1 && fraction == 0) return near;
        if (px == -2 && fraction == 0) return far;
        return std::max(0.f, resolve(size));
    }
};

struct Command {
    char verb;
    bool relative;
    std::array<Length, 8> args;
};

struct Shape {
    int box = 0;
    char type = 'n';
    bool evenOdd = false;
    std::vector<Length> lengths;
    std::vector<Command> commands;
    std::optional<std::array<Length, 4>> legacy;
    SkPath svg;
    SkMatrix svgTransform;
    bool svgObjectBox = false;
    SkPath resolved;
    SkRect resolvedBox = SkRect::MakeEmpty();
    std::optional<SkRRect> resolvedRounded;
    bool cached = false;
};

inline bool readLength(const char*& next, Length& length) {
    if (*next != ' ') return false;
    char* end = nullptr;
    const float px = std::strtof(++next, &end);
    if (end == next || *end != ' ' || !std::isfinite(px)) return false;
    next = end + 1;
    const float fraction = std::strtof(next, &end);
    if (end == next || !std::isfinite(fraction)) return false;
    next = end;
    length = {px, fraction};
    return true;
}

inline bool readCommands(const char* next, std::vector<Command>& commands) {
    if (next[0] != ' ' || next[1] != 'M') return false;
    while (*next == ' ' && next[1]) {
        const auto token = static_cast<unsigned char>(next[1]);
        Command command{static_cast<char>(std::toupper(token)), std::islower(token) != 0, {}};
        next += 2;
        int count;
        switch (command.verb) {
            case 'M': case 'L': case 'T': count = 2; break;
            case 'H': case 'V': count = 1; break;
            case 'A': case 'Q': case 'S': count = 5; break;
            case 'C': count = 8; break;
            case 'Z': count = 0; break;
            default: return false;
        }
        for (int i = 0; i < count; ++i) if (!readLength(next, command.args[i])) return false;
        if (command.verb == 'A') {
            const auto flags = command.args[4].fraction;
            if (flags < 0 || flags > 7 || flags != int(flags)) return false;
        }
        commands.push_back(command);
    }
    return *next == '\0';
}

inline bool readSvgClip(const char* next, Shape& shape) {
    if (next[0] != ' ' || (next[1] != '0' && next[1] != '1')) return false;
    shape.svgObjectBox = next[1] == '1';
    next += 2;
    const auto number = [&](float& value) {
        if (*next != ' ') return false;
        char* end = nullptr;
        value = std::strtof(++next, &end);
        if (end == next || !std::isfinite(value)) return false;
        next = end;
        return true;
    };
    float a[6];
    for (float& value : a) if (!number(value)) return false;
    shape.svgTransform.setAll(a[0], a[2], a[4], a[1], a[3], a[5], 0, 0, 1);
    SkOpBuilder united;
    unsigned paths = 0;
    while (*next == '\n') {
        if (*++next != '0' && *next != '1') return false;
        SkPathBuilder path(*next++ == '1' ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
        while (*next == ' ') {
            const char verb = *++next;
            if (verb < '0' || verb > '4') return false;
            ++next;
            float points[6];
            constexpr int coordinates[] = {2, 2, 6, 4, 0};
            const int count = coordinates[verb - '0'];
            for (int i = 0; i < count; ++i) if (!number(points[i])) return false;
            switch (verb) {
                case '0': path.moveTo(points[0], points[1]); break;
                case '1': path.lineTo(points[0], points[1]); break;
                case '2': path.cubicTo(points[0], points[1], points[2], points[3], points[4], points[5]); break;
                case '3': path.quadTo(points[0], points[1], points[2], points[3]); break;
                case '4': path.close(); break;
            }
        }
        auto contour = path.detach();
        if (paths == 0) shape.svg = std::move(contour);
        else {
            if (paths == 1) united.add(shape.svg, kUnion_SkPathOp);
            united.add(contour, kUnion_SkPathOp);
        }
        ++paths;
    }
    return !*next && (paths < 2 || united.resolve(&shape.svg));
}

inline bool readShape(const std::string& text, Shape& shape) {
    const char* next = text.c_str();
    if (*next == 'l') {
        ++next;
        for (auto& edge : shape.legacy.emplace()) if (!readLength(next, edge)) return false;
        if (*next != '\n') return false;
        if (!*++next) return true;
    }
    if (next[0] < '0' || next[0] > '4' || next[1] != ' ' || !next[2])
        return false;
    shape.box = next[0] - '0';
    shape.type = next[2];
    next += 3;
    if (shape.type == 'v') return readSvgClip(next, shape);
    if (shape.type == 'p' || shape.type == 's' || shape.type == 'q') {
        if (next[0] != ' ' || (next[1] != '0' && next[1] != '1') || next[2] != ' ')
            return false;
        shape.evenOdd = next[1] == '1';
        next += shape.type == 's' ? 3 : 2;
    }
    if (shape.type == 'q') {
        if (!readCommands(next, shape.commands)) return false;
    } else if (shape.type == 's') {
        const auto parsed = SkParsePath::FromSVGString(next);
        if (!parsed) return false;
        shape.svg = parsed->makeFillType(shape.evenOdd ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
    } else {
        while (*next == ' ') {
            if (!readLength(next, shape.lengths.emplace_back())) return false;
        }
        const size_t size = shape.lengths.size();
        if (*next || (!(shape.type == 'b' && size == 0) &&
            !(shape.type == 'p' && size >= 2 && size % 2 == 0) &&
            !(shape.type == 'c' && size == 3) && !(shape.type == 'e' && size == 4) &&
            !(shape.type == 'i' && (size == 4 || size == 12))))
            return false;
    }
    return true;
}

inline Shape* parsedShape(int slot) {
    auto& path = peach_style_store::effectRecord(slot).clipPath;
    if (const auto* text = std::get_if<std::string>(&path)) {
        auto parsed = std::make_shared<Shape>();
        if (!readShape(*text, *parsed) || parsed->box > 3) parsed.reset();
        path = std::move(parsed);
    }
    const auto* parsed = std::get_if<std::shared_ptr<Shape>>(&path);
    return parsed ? parsed->get() : nullptr;
}

inline SkPath commandPath(const Shape& shape, const SkRect& box) {
    SkPathBuilder builder(shape.evenOdd ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
    const float w = box.width(), h = box.height();
    const SkPoint origin{box.left(), box.top()};
    SkPoint current = origin, contour = origin, previousControl = origin;
    char previous = 0;
    for (const auto& command : shape.commands) {
        const Length* values = command.args.data();
        const auto pair = [&](int at) {
            return SkPoint{values[at].resolve(w), values[at + 1].resolve(h)};
        };
        const SkPoint from = command.relative ? current : origin;
        SkPoint end = from + pair(0);
        const auto control = [&](int at) {
            const float anchor = values[at].px;
            return (anchor == 1 ? current : anchor == 2 ? end : origin) + pair(at + 1);
        };
        switch (command.verb) {
            case 'M': builder.moveTo(end); contour = end; break;
            case 'L': builder.lineTo(end); break;
            case 'H': end.fY = current.y(); builder.lineTo(end); break;
            case 'V': end = {current.x(), from.y() + values[0].resolve(h)}; builder.lineTo(end); break;
            case 'Q': case 'T': {
                const bool reflect = previous == 'Q' || previous == 'T';
                previousControl = command.verb == 'Q' ? control(2) :
                    reflect ? current + (current - previousControl) : current;
                builder.quadTo(previousControl, end);
                break;
            }
            case 'C': case 'S': {
                const bool reflect = previous == 'C' || previous == 'S';
                const auto first = command.verb == 'C' ? control(2) :
                    reflect ? current + (current - previousControl) : current;
                previousControl = control(command.verb == 'C' ? 5 : 2);
                builder.cubicTo(first, previousControl, end);
                break;
            }
            case 'A': {
                const int flags = int(values[4].fraction);
                const float basis = std::hypot(w, h) * 0.7071067811865475f;
                const auto radii = flags & 4 ? SkPoint{values[2].resolve(basis), values[2].resolve(basis)} : pair(2);
                builder.arcTo({std::max(0.f, radii.x()), std::max(0.f, radii.y())}, values[4].px,
                    flags & 1 ? SkPathBuilder::kLarge_ArcSize : SkPathBuilder::kSmall_ArcSize,
                    flags & 2 ? SkPathDirection::kCW : SkPathDirection::kCCW, end);
                break;
            }
            case 'Z': builder.close(); end = contour; break;
        }
        current = end;
        previous = command.verb;
    }
    return builder.detach();
}

inline SkRect legacyRect(const Shape& shape, float width, float height) {
    const auto& edges = *shape.legacy;
    const auto rect = SkRect::MakeLTRB(edges[3].resolve(width), edges[0].resolve(height),
                                      edges[1].resolve(width), edges[2].resolve(height));
    return rect.isEmpty() ? SkRect::MakeEmpty() : rect;
}

template <class Visitor>
void visitPath(const SkPath& path, Visitor visit) {
    SkPath::Iter iter(path, false);
    SkPoint points[4];
    for (auto verb = iter.next(points); verb != SkPath::kDone_Verb; verb = iter.next(points)) {
        if (verb == SkPath::kConic_Verb) {
            SkPoint quads[17];
            const int count = SkPath::ConvertConicToQuads(points[0], points[1], points[2], iter.conicWeight(), quads, 3);
            for (int index = 0; index < count; ++index) visit(SkPath::kQuad_Verb, quads + index * 2 + 1);
        } else visit(verb, points + (verb != SkPath::kMove_Verb));
    }
}

inline SkPath resolveShape(Shape& shape, const SkRect& box) {
    if (shape.type == 'b') return SkPath::Rect(box);
    if (shape.cached && shape.resolvedBox == box) return shape.resolved;
    shape.cached = true;
    shape.resolvedBox = box;
    const float w = box.width(), h = box.height();
    const float x = box.left(), y = box.top();
    const auto& lengths = shape.lengths;
    if (shape.type == 'q') {
        shape.resolved = commandPath(shape, box);
    } else if (shape.type == 'v') {
        auto transform = shape.svgTransform;
        if (shape.svgObjectBox) transform.preScale(w, h);
        transform.postTranslate(x, y);
        shape.resolved = shape.svg.makeTransform(transform);
    } else if (shape.type == 's') {
        shape.resolved = shape.svg.makeOffset(x, y);
    } else if (shape.type == 'p') {
        SkPathBuilder path(shape.evenOdd ? SkPathFillType::kEvenOdd : SkPathFillType::kWinding);
        path.moveTo(x + lengths[0].resolve(w), y + lengths[1].resolve(h));
        for (size_t index = 2; index < lengths.size(); index += 2)
            path.lineTo(x + lengths[index].resolve(w), y + lengths[index + 1].resolve(h));
        shape.resolved = path.close().detach();
    } else if (shape.type == 'i') {
        const float top = lengths[0].resolve(h), right = lengths[1].resolve(w);
        const float bottom = lengths[2].resolve(h), left = lengths[3].resolve(w);
        const auto rect = SkRect::MakeLTRB(x + left, y + top, x + w - right, y + h - bottom);
        if (rect.isEmpty()) shape.resolved = SkPath();
        else if (lengths.size() == 4) shape.resolved = SkPath::Rect(rect);
        else {
            SkVector radii[4];
            for (int index = 0; index < 4; ++index)
                radii[index] = {std::max(0.f, lengths[4 + index].resolve(rect.width())),
                                std::max(0.f, lengths[8 + index].resolve(rect.height()))};
            SkRRect rounded;
            rounded.setRectRadii(rect, radii);
            shape.resolved = SkPath::RRect(rounded);
        }
    } else {
        const float cx = lengths[0].resolve(w), cy = lengths[1].resolve(h);
        const float left = std::abs(cx), right = std::abs(w - cx);
        const float top = std::abs(cy), bottom = std::abs(h - cy);
        const bool circle = shape.type == 'c';
        const float rx = circle
            ? lengths[2].radius(std::hypot(w, h) * 0.7071067811865475f,
                                std::min({left, right, top, bottom}), std::max({left, right, top, bottom}))
            : lengths[2].radius(w, std::min(left, right), std::max(left, right));
        const float ry = circle ? rx : lengths[3].radius(h, std::min(top, bottom), std::max(top, bottom));
        shape.resolved = SkPath::Oval(SkRect::MakeXYWH(x + cx - rx, y + cy - ry, 2 * rx, 2 * ry));
    }
    return shape.resolved;
}

inline SkPath resolve(Shape& shape, int slot, float width, float height, const double* borderRadii) {
    double edges[4]{};
    if (shape.box == 3) {
        peach_layout::marginBoxOutsets(slot, edges);
        for (double& edge : edges) edge = -edge;
    } else if (shape.box) {
        double border[4]{};
        peach_layout::contentInsets(slot, edges, border);
        if (shape.box == 1) std::copy_n(border, 4, edges);
    }
    const auto box = SkRect::MakeLTRB(edges[3], edges[0], width - edges[1], height - edges[2]);
    if (shape.type != 'b') return resolveShape(shape, box);
    double scale = 1;
    if (shape.box == 3) {
        const double sums[]{borderRadii[0] + borderRadii[1], borderRadii[1] + borderRadii[2],
            borderRadii[2] + borderRadii[3], borderRadii[3] + borderRadii[0]};
        for (int side = 0; side < 4; ++side) {
            const double span = side % 2 ? height : width;
            if (sums[side] > span) scale = std::min(scale, span / sums[side]);
        }
    }
    SkVector radii[4];
    for (int index = 0; index < 4; ++index) {
        const int horizontal = index == 0 || index == 3 ? 3 : 1;
        const int vertical = index < 2 ? 0 : 2;
        radii[index] = {static_cast<float>(peach_box::spreadRadius(borderRadii[index] * scale, -edges[horizontal])),
                        static_cast<float>(peach_box::spreadRadius(borderRadii[index] * scale, -edges[vertical]))};
    }
    SkRRect rounded;
    rounded.setRectRadii(box, radii);
    if (shape.resolvedRounded != rounded) {
        shape.resolvedRounded = rounded;
        shape.resolved = SkPath::RRect(rounded);
    }
    return shape.resolved;
}

}  // namespace peach_paint::css_clip
