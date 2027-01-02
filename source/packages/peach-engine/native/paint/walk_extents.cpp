#include "walk_internal.h"
#include "../core/style/slot_records.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {

struct SvgViewport {
    double x = 0, y = 0, sx = 1, sy = 1, width = 0, height = 0;
};

std::vector<std::string> svgWords(const std::string& text) {
    std::vector<std::string> words;
    size_t start = 0;
    while (start < text.size()) {
        while (start < text.size() && (std::isspace(static_cast<unsigned char>(text[start])) ||
                                       text[start] == ',')) ++start;
        size_t end = start;
        while (end < text.size() && !std::isspace(static_cast<unsigned char>(text[end])) &&
               text[end] != ',') ++end;
        if (end > start) words.push_back(text.substr(start, end - start));
        start = end;
    }
    return words;
}

SvgViewport svgViewport(const peach_paint::PaintValue& props, double w, double h) {
    using namespace peach_paint;
    SvgViewport result;
    double vx = 0, vy = 0;
    result.width = w;
    result.height = h;
    const auto finiteNumber = [](const PaintValue& value) {
        return value.kind == kNumber && std::isfinite(value.number);
    };
    if (finiteNumber(props.get("minX")) && finiteNumber(props.get("minY")) &&
        finiteNumber(props.get("vbWidth")) && finiteNumber(props.get("vbHeight"))) {
        vx = props.get("minX").number;
        vy = props.get("minY").number;
        result.width = props.get("vbWidth").number;
        result.height = props.get("vbHeight").number;
    } else if (props.get("viewBox").kind == kString) {
        auto words = svgWords(props.get("viewBox").text);
        const auto& text = props.get("viewBox").text;
        if (!text.empty() && (std::isspace(static_cast<unsigned char>(text.front())) || text.front() == ','))
            words.insert(words.begin(), "");
        if (!text.empty() && (std::isspace(static_cast<unsigned char>(text.back())) || text.back() == ','))
            words.push_back("");
        if (words.size() == 4) {
            double values[4];
            bool valid = true;
            for (int i = 0; i < 4; ++i) {
                PaintValue value;
                value.kind = kString;
                value.text = words[i];
                values[i] = value.numericValue();
                valid &= std::isfinite(values[i]);
            }
            if (valid) { vx = values[0]; vy = values[1]; result.width = values[2]; result.height = values[3]; }
        }
    }
    if (result.width == 0 || result.height == 0 || !std::isfinite(w) || !std::isfinite(h) ||
        !std::isfinite(result.width) || !std::isfinite(result.height)) return result;
    auto words = svgWords(props.get("preserveAspectRatio").text);
    if (props.get("minX").defined()) {
        words = {props.get("align").kind == kString ? props.get("align").text : "xMidYMid",
                 props.get("meetOrSlice").number == 1 ? "slice" : "meet"};
        if (props.get("meetOrSlice").number == 2) words = {"none"};
    }
    if (!words.empty() && words.front() == "defer") words.erase(words.begin());
    const std::string align = words.empty() ? "xMidYMid" : words[0];
    const double sx = w / result.width, sy = h / result.height;
    if (align == "none") {
        result.sx = sx; result.sy = sy;
        result.x = -vx * sx; result.y = -vy * sy;
    } else {
        const double scale = words.size() > 1 && words[1] == "slice" ? jsMax(sx, sy) : jsMin(sx, sy);
        const double extraX = w - result.width * scale, extraY = h - result.height * scale;
        const double ax = align.rfind("xMid", 0) == 0 ? extraX / 2 : align.rfind("xMax", 0) == 0 ? extraX : 0;
        const double ay = align.find("YMid") != std::string::npos ? extraY / 2 : align.find("YMax") != std::string::npos ? extraY : 0;
        result.x = ax - vx * scale; result.y = ay - vy * scale;
        result.sx = result.sy = scale;
    }
    if (result.x == 0) result.x = 0;
    if (result.y == 0) result.y = 0;
    return result;
}

bool svgStroke(const peach_paint::PaintValue& value, bool root) {
    using namespace peach_paint;
    if (value.kind == kString) return value.truthy() && value.text != "none";
    if (value.kind != kObject) return value.truthy();
    const auto& type = value.get("type");
    if (type.kind != kNumber) return true;
    if (type.number == 0) return svgStroke(value.get("payload"), root);
    if (type.number == 1) return value.get("brushRef").kind == kString;
    if (type.number == 2) return true;
    if (type.number == 3 || type.number == 4) return !root;
    return true;
}

bool svgExplicit(const peach_paint::PaintValue& props, const char* name) {
    using namespace peach_paint;
    const auto& list = props.get("propList");
    if (list.kind != kArray) return props.get(name).defined();
    for (const auto& value : list.elements) if (value.kind == kString && value.text == name) return true;
    return false;
}

double svgLength(const peach_paint::PaintValue& value, double relative) {
    using namespace peach_paint;
    const double number = value.floatValue();
    if (!std::isfinite(number)) return 0;
    const auto end = value.text.find_last_not_of(" \t\r\n\f\v");
    return value.kind == kString && end != std::string::npos && value.text[end] == '%'
               ? (number / 100) * relative : number;
}

bool svgShapesExtent(InkExtent& extent, int parent, const std::array<double, 6>& matrix,
                     bool parentStroke, std::optional<double> parentStrokeWidth, double vw, double vh,
                     int depth = 0) {
    using namespace peach_paint;
    if (depth >= 256) return false;
    for (int slot = ints(parent)[kFirstChild]; slot >= 0; slot = ints(slot)[kNextSibling]) {
        if (ints(slot)[kTextRole] == kTextFragment) continue;
        const auto& props = nodeProps(slot);
        const std::string& type = props.get("__type").text;
        if (type == "svg-defs" || type == "svg-clippath" || type == "svg-mask" ||
            type == "svg-lineargradient" || type == "svg-radialgradient" || type == "svg-stop" ||
            type == "svg-symbol" || type == "svg-pattern" || type == "svg-marker" ||
            type == "svg-foreignobject" || type == "svg-filter" || type.rfind("svg-fe", 0) == 0) continue;
        if (props.get("filter").defined() || props.get("markerStart").defined() ||
            props.get("markerMid").defined() || props.get("markerEnd").defined() ||
            props.get("vectorEffect").text == "non-scaling-stroke" ||
            (props.get("vectorEffect").kind == kNumber && props.get("vectorEffect").number == 1)) return false;
        const bool stroke = svgExplicit(props, "stroke") ? svgStroke(props.get("stroke"), false) : parentStroke;
        const std::optional<double> strokeWidth = svgExplicit(props, "strokeWidth") ?
            std::optional<double>(props.get("strokeWidth").floatValue()) : parentStrokeWidth;
        auto current = matrix;
        const auto& local = props.get("matrix");
        bool mapped = local.truthy() && local.kind == kArray && local.elements.size() == 6;
        double m[6];
        if (mapped) for (int i = 0; i < 6; ++i) { m[i] = local.elements[i].numericValue(); mapped &= std::isfinite(m[i]); }
        if (mapped) {
            current = {matrix[0]*m[0]+matrix[2]*m[1], matrix[1]*m[0]+matrix[3]*m[1],
                       matrix[0]*m[2]+matrix[2]*m[3], matrix[1]*m[2]+matrix[3]*m[3],
                       matrix[0]*m[4]+matrix[2]*m[5]+matrix[4], matrix[1]*m[4]+matrix[3]*m[5]+matrix[5]};
        } else if (props.get("transform").truthy()) return false;
        const auto number = [&props](const char* name) {
            const double value = props.get(name).floatValue();
            return value == 0 || std::isnan(value) ? 0 : value;
        };
        double l = 0, t = 0, r = 0, b = 0;
        bool shape = true;
        if (type == "svg-path") {
            if (!props.get("d").truthy()) shape = false;
            else {
                const auto& data = props.get("d");
                if (data.kind != kString) return false;
                auto found = svgPathExtents.find(slot);
                if (found == svgPathExtents.end() || found->second.data != data.text) {
                    SvgPathExtent extent;
                    extent.data = data.text;
                    const auto path = SkParsePath::FromSVGString(data.text.c_str());
                    extent.present = path.has_value();
                    if (path) {
                        const auto bounds = path->getBounds();
                        extent.bounds[0] = bounds.fLeft; extent.bounds[1] = bounds.fTop;
                        extent.bounds[2] = bounds.fRight; extent.bounds[3] = bounds.fBottom;
                    }
                    found = svgPathExtents.insert_or_assign(slot,std::move(extent)).first;
                }
                const auto& path = found->second;
                shape = path.present;
                l = path.bounds[0]; t = path.bounds[1]; r = path.bounds[2]; b = path.bounds[3];
            }
        } else if (type == "svg-circle") {
            const double cx = number("cx"), cy = number("cy"), radius = number("r");
            shape = radius > 0; l = cx-radius; t = cy-radius; r = cx+radius; b = cy+radius;
        } else if (type == "svg-ellipse") {
            const double cx = number("cx"), cy = number("cy"), rx = number("rx"), ry = number("ry");
            shape = rx > 0 && ry > 0; l = cx-rx; t = cy-ry; r = cx+rx; b = cy+ry;
        } else if (type == "svg-rect") {
            l = svgLength(props.get("x"), vw); t = svgLength(props.get("y"), vh);
            const double width = svgLength(props.get("width"), vw), height = svgLength(props.get("height"), vh);
            shape = width > 0 && height > 0; r = l+width; b = t+height;
        } else if (type == "svg-line") {
            const double x1 = number("x1"), y1 = number("y1"), x2 = number("x2"), y2 = number("y2");
            l = jsMin(x1,x2); t = jsMin(y1,y2); r = jsMax(x1,x2); b = jsMax(y1,y2);
        } else if (type == "svg-polygon" || type == "svg-polyline") {
            if (props.get("points").kind != kString) return false;
            std::vector<double> points;
            auto words = svgWords(props.get("points").text);
            if (words.empty() && !props.get("points").text.empty()) words.emplace_back();
            for (const auto& word : words) {
                PaintValue value; value.kind = kString; value.text = word;
                const double number = value.numericValue();
                if (!std::isnan(number)) points.push_back(number);
            }
            if (points.size() % 2) return false;
            shape = points.size() >= 4;
            l = t = INFINITY; r = b = -INFINITY;
            for (size_t i = 0; i < points.size(); i += 2) {
                l = jsMin(l,points[i]); r = jsMax(r,points[i]); t = jsMin(t,points[i+1]); b = jsMax(b,points[i+1]);
            }
        } else if (type == "svg-g") shape = false;
        else return false;
        if (shape) {
            const double width = strokeWidth.value_or(1);
            if (stroke && !(width >= 0)) return false;
            const double outset = stroke ? width * 2 : 0;
            for (int i = 0; i < 4; ++i) {
                const double px = i&1 ? r+outset : l-outset, py = i&2 ? b+outset : t-outset;
                const double x = current[0]*px+current[2]*py+current[4], y = current[1]*px+current[3]*py+current[5];
                if (!std::isfinite(x) || !std::isfinite(y)) return false;
                extent.left = jsMin(extent.left,x); extent.top = jsMin(extent.top,y);
                extent.right = jsMax(extent.right,x); extent.bottom = jsMax(extent.bottom,y);
            }
        }
        if (!svgShapesExtent(extent,slot,current,stroke,strokeWidth,vw,vh,depth + 1)) return false;
    }
    return true;
}

// a node drawn from its recorded picture: its box says nothing about where that draws
bool recordedPicture(int slot) {
#if PEACH_LOCAL_PICTURE_CONTENTS
    if (slot >= 0 && slot < static_cast<int>(localPictureContents.size()) &&
        localPictureContents[slot].picture) return true;
#endif
    const auto saved = peach_leaf_record::read(slot);
    if (saved.type != PEACH_SCENE_SVG_PICTURE || saved.length < sizeof(peach_scene_svg_picture_record)) return false;
    peach_scene_svg_picture_record header;
    std::memcpy(&header, saved.bytes, sizeof header);
#ifndef PEACH_STANDALONE_CORE
    if (peach_core_scene::sceneController(slot) || peach_core_scene::sceneReplayed(slot) ||
        peach_uikit::ownsNode(peach_core_scene::sceneSlots().handle(slot))) return true;
#endif
    return header.contentsOnly;
}

bool pictureExtent(InkExtent& extent, int slot, double w, double h) {
    using namespace peach_paint;
#if PEACH_LOCAL_PICTURE_CONTENTS
    if (slot >= 0 && slot < static_cast<int>(localPictureContents.size()) &&
        localPictureContents[slot].picture) {
        const auto bounds = picturePaintBounds(slot, localPictureContents[slot].picture->cullRect(), w, h);
        if (bounds.isFinite() && !bounds.isEmpty())
            extent.join({true, bounds.left(), bounds.top(), bounds.right(), bounds.bottom()});
        return true;
    }
#endif
    if (recordedPicture(slot)) {
        const auto saved = peach_leaf_record::read(slot);
        peach_scene_svg_picture_record header;
        std::memcpy(&header, saved.bytes, sizeof header);
        if (header.bytes > saved.length - sizeof header) return false;
        // recorded svg roots carry their drawing without the source shape nodes.
        SkMemoryStream stream(saved.bytes + sizeof header, header.bytes);
        SkPictInfo info;
        if (!SkPicture_StreamIsSKP(&stream, &info) || !info.fCullRect.isFinite()) return false;
        const auto bounds = picturePaintBounds(slot, info.fCullRect, w, h);
        if (!bounds.isEmpty())
            extent.join({true, bounds.left(), bounds.top(), bounds.right(), bounds.bottom()});
        return true;
    }
    const auto& props = nodeProps(slot);
    const auto viewport = svgViewport(props,w,h);
    const auto& image = props.get("sfSymbolImage");
    if (image.truthy()) {
        const auto& rtl = image.get("rightToLeft");
        const auto& drawing = (nodeFacts(slot).flags & kNodeRtl) && rtl.truthy() ? rtl : image;
        const double pointSize = props.get("sfSymbolPointSize").number, scale = paintDevice.scale;
        const auto& box = props.get("sfSymbolImageBox").elements;
        if (box.size() != 4 || !std::isfinite(pointSize) || pointSize <= 0 ||
            !std::isfinite(scale) || scale <= 0) return false;
        const double reference = drawing.get("referencePointSize").number;
        const double base = drawing.get("basePointSize").number;
        const auto& canvas = drawing.get("referenceCanvasSize").elements;
        const auto& bearings = drawing.get("insets").elements;
        if (canvas.size() != 2 || bearings.size() != 4 ||
            !std::isfinite(reference) || reference <= 0 ||
            !std::isfinite(base) || base <= 0) return false;
        const double glyphScale = (pointSize*scale)/reference;
        double insets[4];
        for (int i = 0; i < 4; ++i) insets[i] = jsMax(0, std::floor((bearings[i].number*pointSize*scale)/base+0.5));
        const double pixelWidth = insets[0]+insets[2]+std::ceil(canvas[0].number*glyphScale);
        const double pixelHeight = insets[1]+insets[3]+std::ceil(canvas[1].number*glyphScale);
        const bool fit = props.get("sfSymbolContentFit").kind == kBoolean && props.get("sfSymbolContentFit").truthy();
        const double units = (fit ? reference : 24)/(pointSize*scale);
        const double width = pixelWidth*units, height = pixelHeight*units;
        const double left = fit ? -insets[0]*units : box[0].number+box[2].number/2-width/2;
        const auto& bitmapFit = props.get("sfSymbolImageBitmapFit");
        const double top = fit ? -(bitmapFit.kind == kBoolean && bitmapFit.truthy() ? insets[1] : pixelHeight-insets[1]-glyphScale*canvas[1].number)*units
                               : box[1].number+box[3].number/2-height/2;
        extent.left = jsMin(extent.left,viewport.x+left*viewport.sx-1);
        extent.top = jsMin(extent.top,viewport.y+top*viewport.sy-1);
        extent.right = jsMax(extent.right,viewport.x+left*viewport.sx+width*viewport.sx+1);
        extent.bottom = jsMax(extent.bottom,viewport.y+top*viewport.sy+height*viewport.sy+1);
        return true;
    }
    InkExtent shapes;
    const double width = props.get("strokeWidth").floatValue();
    const std::optional<double> strokeWidth = std::isnan(width) || width == 0 ? std::nullopt : std::optional<double>(width);
    const bool sized = svgShapesExtent(shapes,slot,{viewport.sx,0,0,viewport.sy,viewport.x,viewport.y},
                                      svgStroke(props.get("stroke"),true),strokeWidth,viewport.width,viewport.height);
    if (sized && shapes.left > shapes.right) return true;
    if (props.get("sfSymbolName").kind == kString) {
        if (!sized) return false;
        extent.left = jsMin(extent.left,shapes.left-1); extent.top = jsMin(extent.top,shapes.top-1);
        extent.right = jsMax(extent.right,shapes.right+1); extent.bottom = jsMax(extent.bottom,shapes.bottom+1);
    } else {
        extent.left = jsMin(extent.left,sized ? jsMax(0,shapes.left-1) : 0);
        extent.top = jsMin(extent.top,sized ? jsMax(0,shapes.top-1) : 0);
        extent.right = jsMax(extent.right,sized ? jsMin(w,shapes.right+1) : w);
        extent.bottom = jsMax(extent.bottom,sized ? jsMin(h,shapes.bottom+1) : h);
    }
    return true;
}

const peach_paint::PaintValue& paintStyleValue(int slot, const char* name) {
    static const peach_paint::PaintValue empty;
    const auto* key = peach_paint::styleFacts(slot).key(peach_paint::paintField(name));
    return key ? key->value : empty;
}

bool potentialPaintColor(const peach_paint::PaintValue& value) {
    using namespace peach_paint;
    if (value.kind == kUndefined || value.kind == kNull) return false;
    if (value.kind == kNumber) {
        if (!std::isfinite(value.number) || value.number == 0) return false;
        double integer = std::fmod(std::trunc(value.number), 4294967296.0);
        if (integer < 0) integer += 4294967296.0;
        return (static_cast<uint32_t>(integer) >> 24) != 0;
    }
    if (value.kind != kString) return true;
    auto text = value.text;
    const size_t first = text.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string::npos) return false;
    text = text.substr(first, text.find_last_not_of(" \t\r\n\f\v")-first+1);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    if (text == "transparent") return false;
    const auto hex = [](unsigned char c) { return std::isxdigit(c); };
    if (text[0] == '#') {
        if ((text.size() == 2 || text.size() == 5) && text.back() == '0' &&
            std::all_of(text.begin()+1,text.end(),hex)) return false;
        if (text.size() == 9 && text.substr(7) == "00" && std::all_of(text.begin()+1,text.end(),hex)) return false;
    }
    if (text.back() != ')') return true;
    const size_t start = std::min(text.find("rgba("), text.find("hsla("));
    if (start == std::string::npos || text.find(')',start) != text.size()-1) return true;
    const size_t separator = text.find_last_of(",/");
    if (separator == std::string::npos || separator < start) return true;
    std::string alpha = text.substr(separator+1,text.size()-separator-2);
    const auto begin = alpha.find_first_not_of(" \t\r\n\f\v");
    if (begin == std::string::npos) return true;
    alpha = alpha.substr(begin,alpha.find_last_not_of(" \t\r\n\f\v")-begin+1);
    if (alpha == "0") return false;
    return !(alpha.size() > 2 && alpha[0] == '0' && alpha[1] == '.' &&
             std::all_of(alpha.begin()+2,alpha.end(),[](char c) { return c == '0'; }));
}

using peach_paint::paintMirrorSources;
extern "C" uint64_t peach_scene_node_handle(int slot);
extern "C" int peach_scene_node_valid(uint64_t node);
extern "C" const char16_t* peach_selection_collect(int slot);
extern "C" int peach_selection_text_length();

bool mirrorChildren(int slot) {
    return peach_paint::liveMirrorStyleCount != 0 &&
           (peach_paint::styleFacts(slot).flags & peach_paint::kMirrorChildren);
}

int findPaintMirrorSource(int mirror, double tag);

static bool externalPaintSubtreeDepth(int slot, int depth) {
    using namespace peach_paint;
    if (liveMirrorStyleCount == 0 || depth >= 256) return false;
    auto& record = externalPaintSubtrees[slot];
    const int tag = ints(slot)[kTag];
    const double generation = doubles(slot)[kSubGen];
    if (record.tag == tag && record.generation == generation) return record.live;
    bool live = mirrorChildren(slot);
    for (int child = ints(slot)[kFirstChild]; !live && child >= 0; child = ints(child)[kNextSibling])
        live = externalPaintSubtreeDepth(child, depth + 1);
    record = {tag, generation, live};
    return live;
}

bool externalPaintSubtree(int slot) {
    return externalPaintSubtreeDepth(slot, 0);
}

int paintRoot(int slot) {
    for (int steps = 0; steps < 512; ++steps) {
        const int parent = ints(slot)[kParent];
        if (parent < 0 || parent == slot) break;
        slot = parent;
    }
    return slot;
}

int findPaintMirrorSource(int mirror, double tag) {
    using namespace peach_paint;
    const int root = paintRoot(mirror);
    const auto matches = [tag](int slot) {
        if (tag >= 0) return nodeFacts(slot).tag == tag;
        const auto& identity = paintStyleValue(slot, "_portalSourceIdentity");
        return identity.kind == kNumber && identity.number == tag;
    };
    const auto cached = paintMirrorSources.find(mirror);
    if (cached != paintMirrorSources.end()) {
        const auto& source = cached->second;
        if (peach_scene_node_valid(source.node) && matches(source.slot) &&
            paintRoot(source.slot) == root) return source.slot;
    }
    std::vector<int> queue{root};
    for (size_t at = 0; at < queue.size(); ++at) {
        const int candidate = queue[at];
        if (ints(candidate)[kTextRole] != kTextFragment && matches(candidate)) {
            paintMirrorSources[mirror] = {candidate,peach_scene_node_handle(candidate)};
            return candidate;
        }
        for (int child = ints(candidate)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            queue.push_back(child);
    }
    return -1;
}

int paintFieldSelection(int slot) {
    using namespace peach_paint;
    const auto& owner = nodeFacts(slot);
    if (paintPersonality != 1 || !(owner.flags & kNodeTextInput)) return -1;
    if ((owner.flags & kNodeSelection) && owner.selectionStart != owner.selectionEnd) return slot;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        const auto& facts = nodeFacts(child);
        if ((facts.flags & kNodeSelection) && facts.selectionStart != facts.selectionEnd) return child;
    }
    return -1;
}

bool extentClipsChildren(int slot, double w, double h) {
    using namespace peach_paint;
    if (nodeFacts(slot).clipMode != peach_scene::DerivedClip)
        return (ints(slot)[kFlags] & kOverflowClip) != 0;
    const bool scroll = nodeFacts(slot).kind == paintField("scrollview");
    const uint32_t pbits = styleFacts(slot).policyBits;
    if (!(pbits & (kPolicyOverflowHidden | kPolicyOverflowScroll)) &&
        !(scroll && !nodeFacts(slot).uikitScroll && !(pbits & kPolicyOverflowVisible)))
        return false;
    if (!scroll || (doubles(slot)[kWidth] > 0 && doubles(slot)[kHeight] > 0)) return true;
    const auto& facts = nodeFacts(slot);
    if (facts.uikitScroll) return !(facts.contentWidth > 0 || facts.contentHeight > 0);
    const int content = ints(slot)[kFirstChild];
    double width = facts.contentWidth, height = facts.contentHeight;
    if (content >= 0) {
        if (std::isfinite(doubles(content)[kWidth])) width = doubles(content)[kWidth];
        if (std::isfinite(doubles(content)[kHeight])) height = doubles(content)[kHeight];
    }
    if (std::isfinite(width) && std::isfinite(height)) return !(width > 0 || height > 0);
    double right = 0, bottom = 0;
    const auto measure = [&](auto&& measure, int current, double px, double py, int depth) -> void {
        if (depth >= 256 || peach_style_store::visualDisplay(current) == 1) return;
        const auto* d = doubles(current);
        const double x = px+d[kX], y = py+d[kY];
        if (std::isfinite(x) && std::isfinite(y)) {
            right = jsMax(right,x+d[kWidth]); bottom = jsMax(bottom,y+d[kHeight]);
        }
        for (int child = ints(current)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            if (ints(child)[kTextRole] != kTextFragment) measure(measure,child,x,y,depth + 1);
    };
    measure(measure,slot,0,0,0);
    return !((std::isfinite(width) ? width : right) > 0 || (std::isfinite(height) ? height : bottom) > 0);
}

const double* extentLayoutMatrix(int slot) {
    const int flags = ints(slot)[kFlags];
    if (!(flags & kLayoutTransform)) {
        if ((flags & kTransformStyle) && !(flags & kTransformUnbounded) &&
            !peach_style_store::flexTransform(slot))
            refreshLayoutMatrix(slot);
        else
            peach_scene_layout_matrix_write(slot, slot);
    }
    return ints(slot)[kFlags] & kLayoutTransform ? layoutMatrix(slot, false) : nullptr;
}

int nativePaintExtentParameters(int slot, double w, double h, bool subtree, double* output) {
    using namespace peach_paint;
    const auto& node = nodeFacts(slot);
    const bool text = node.kind == paintField("text"), svg = node.kind == paintField("svg-root");
    static const PaintValue kEmptyValue;
    const auto* sfPtr = findStyleFacts(slot);
    const uint32_t sfFlags = sfPtr ? sfPtr->flags : 0u;
    const uint32_t pbits = sfPtr ? sfPtr->policyBits : 0u;
    const PaintValue& portalTag = (sfFlags & kMirrorChildren) ? paintStyleValue(slot,"_portalSourceTag") : kEmptyValue;
    const PaintValue& mirrorTag = portalTag.defined() && portalTag.kind != kNull ? portalTag :
        ((sfFlags & kMirrorChildren) ? paintStyleValue(slot,"_mirrorChildrenOf") : kEmptyValue);
    const bool hasMirror = mirrorTag.defined();
    const auto* appearance = peach_core_scene::controllerAppearanceAt(slot);
    const bool glass = ((pbits & kPolicyLiquidGlass) && paintStyleValue(slot,"_liquidGlass").truthy()) ||
                       (appearance && !appearance->glass.empty()) ||
                       (ints(slot)[kPaintBits] & kPaintGlass) != 0 ||
                       (!glassPrograms.empty() && glassPrograms.has(slot));
    const bool glow = appearance && appearance->glow() &&
        (appearance->glow()->opacity > 0 || appearance->glow()->littleOpacity > 0);
    const int reads = (hasMirror || text || svg || (node.flags & (kNodeTextContent|kNodeTextInput)) ? kPaintExtentDescendants : 0) |
                      (hasMirror || glass ? kPaintExtentAncestors : 0);
    if (subtree && ((node.flags & kNodeHidden) || peach_style_store::visualDisplay(slot) == 1))
        return reads | kPaintExtentSkip;
    const int mirror = hasMirror && mirrorTag.kind == kNumber ? findPaintMirrorSource(slot,mirrorTag.number) : -1;
    if (hasMirror && mirror < 0) return reads | kPaintExtentUnknown;
    if (subtree && ((node.flags & kNodeLayoutAnimation) || (ints(slot)[kFlags] & kStickyHeader)))
        return reads | kPaintExtentUnknown;
    const bool contents = subtree && peach_style_store::visualDisplay(slot) == 2;
    const bool clips = extentClipsChildren(slot,w,h);
    InkExtent own;
    if (!contents) {
        const bool sized = w > 0 && h > 0;
        bool needsPicture = node.pictureContents;
        if (sized) {
            const bool plainKind = ((node.kind == paintField("view") || node.kind == paintField("portal-view")) &&
                                     !clips && !(node.flags & kNodeTextContent)) || svg;
            const bool boxEmpty = plainKind && !glass && !glow && !(pbits & (kPolicyBackdropFilter | kPolicyCoreAnimationWarp)) &&
                !(paintMode & 1) && !node.canvasOutline &&
                !node.imageContents && !surfaceFrameDraws(slot) &&
                !(pbits & kDecorationInk) &&
                peach_style_store::boxPaintsAtMostFill(slot,slot,slot,slot,slot,
                    (clips ? 1 : 0) | (!paintsAndroid ? 8 : 16) | (paintMode & 2 ? 32 : 0)) &&
                !peach_style_store::borderFillVisible(slot) &&
                (!sfPtr || !potentialPaintColor(paintStyleValue(slot,"backgroundColor"))) &&
                !peach_style_store::gradientLayerCount(slot);
            const int selection = paintFieldSelection(slot);
            if (!boxEmpty || selection >= 0) {
                if (selection >= 0) {
                    // past the 16.5pt knob, its shadow sits 2pt lower and blurs three sigmas of 8
                    output[12] = paintStyleValue(selection,"_swiftUIText").truthy() && !paintsAndroid ? 16 :
                                 paintPersonality == 1 ? 16.5 + 2 + 24 : 10;
                    output[23] = selection+1;
                }
                output[13] = 1;
                output[19] = svg ? 1 : 0;
            }
            needsPicture |= svg && boxEmpty;
        }
        // a picture can paint outside its view, even when the view has no fill.
        if ((sized || !clips) &&
            (needsPicture || (svg && nodeProps(slot).get("sfSymbolName").kind == kString)) &&
            !pictureExtent(own, slot, w, h)) return reads | kPaintExtentUnknown;
    }
    int flags = reads | (clips ? kPaintExtentClips : 0) |
                ((node.flags & kNodeLiveCapture) || (sfPtr && paintStyleValue(slot,"_sourceLayerProjection").truthy()) ? kPaintExtentKeep : 0) |
                (mirror >= 0 ? kPaintExtentMirror : contents || (!clips && !text && !svg) ? kPaintExtentChildren : 0);
    if (!contents) {
        const auto* filter = filterRecord(slot);
        if (!peach_style_store::effectRecord(slot).filterOps.empty() || (filter && filter->css)) {
            flags |= kPaintExtentFilter;
            if (filter && filter->css)
                for (int side = 0; side < 4; ++side) output[4 + side] += filterReach(*filter, slot);
        }
        // with no box to widen, the shadow its children cast widens theirs
        if (!(w > 0 && h > 0) && castsLayerShadow(slot)) {
            flags |= kPaintExtentFilter;
            const double reach = contentShadowReach(slot);
            for (int side = 0; side < 4; ++side) output[4 + side] += reach;
        }
    }
    if (subtree && !contents && peach_style_store::transformActive(slot))
        flags |= kPaintExtentTransform;
    if (contents || (w > 0 && h > 0 && !svg && !node.pictureContents && !(pbits & kPolicyCoreAnimationWarp) &&
                    (!sfPtr || !paintStyleValue(slot,"_coreAnimationShadowPath").truthy()) && !glass)) flags |= kPaintExtentSizeFree;
    output[0] = own.left; output[1] = own.top; output[2] = own.right; output[3] = own.bottom;
    if (mirror >= 0) {
        output[20] = mirror;
        output[21] = portalTag.defined() && !paintStyleValue(slot,"_portalSourceLayers").truthy() ? 1 : 2;
    }
    return flags;
}

// keep each paint mode warm, but visit only populated tables at slot retirement
template <class T, int Variants>
struct ExtentTables {
    peach_style_store::SlotRecords<T> tables[4 * Variants];
    unsigned active = 0;

    T& write(size_t slot, int variant = 0) {
        const int index = (paintMode & 3) * Variants + variant;
        auto& records = tables[index];
        if (records.empty()) active |= 1u << index;
        if (records.size() <= slot) records.resize(slot + 1);
        return records.write(slot);
    }

    void retire(size_t slot) {
        for (unsigned mask = active; mask; mask &= mask - 1) {
            const int index = std::countr_zero(mask);
            auto& records = tables[index];
            records.reset(slot);
            if (records.empty()) active &= ~(1u << index);
        }
    }
};

// [0..3] local own ink, [4..7] subtree filter reach, [8..11] box effect reach,
// [12] text/hairline pad, [13] box presence, [14..18] elevation/scale/window light,
// [19] additional symbol ink, [20..22] mirror identity, [23] selection slot plus one.
// subtree admission differs from the layer root's admission; each is published
// once per intrinsic change, never once per negative animation bounds tick.
ExtentTables<IntrinsicPaintExtent, 2> intrinsicPaintExtents;
double paintExtentParameters[kPaintExtentParameterCount];
// a paragraph paints its spans with their own sizes, so its largest one sets
// how far glyph ink can pass the line box
double maxTextFontSize(int slot, int depth = 0) {
    if (depth >= 256) return 0;
    double size = peach_style_store::textFontSize(slot);
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (ints(child)[kTextRole] != kTextFragment) size = jsMax(size, maxTextFontSize(child, depth + 1));
    return size;
}
const IntrinsicPaintExtent& intrinsicPaintExtent(int slot, double w, double h, bool subtree,
                                                 double ancestors) {
    paintInvalidationActive = true;
    if (ints(slot)[kTextRole] == kTextFragment) {
        static const IntrinsicPaintExtent kSkipRecord = [] {
            IntrinsicPaintExtent r;
            r.flags = kPaintExtentSkip;
            return r;
        }();
        return kSkipRecord;
    }
    auto& prior = intrinsicPaintExtents.write(slot, subtree);
    const double* d0 = doubles(slot);
    double clock0 = -1;
    if (retainedWalk) {
        const double* clock = peach_scene_bookkeeping_clock();
        clock0 = clock ? clock[0] : -1;
        if (prior.walkHitEpoch == walkEpoch && prior.walkHitClock0 == clock0 &&
            prior.walkHitSerial == extentParameterSerial &&
            prior.walkHitPaintFloor == extentPaintFloor &&
            prior.walkHitW == w && prior.walkHitH == h &&
            prior.key.self == d0[kSelfGen] && prior.key.transformed == extentTransformed(slot)) {
            return prior;
        }
    }
    // cross-frame static fast path: nodes with no ancestor/descendant/filter/mirror
    // reads and no transform or live-box driver depend only on their own stamp and size.
    if (prior.key.tag == ints(slot)[kTag] && prior.key.self == d0[kSelfGen] &&
        prior.key.subtree == 0 && prior.key.ancestors == 0 && prior.key.bounds == 0 &&
        prior.key.width == w && prior.key.height == h &&
        prior.key.layoutWidth == d0[kWidth] && prior.key.layoutHeight == d0[kHeight] &&
        prior.key.floor == extentParameterFloor &&
        prior.key.paintFloor == extentPaintFloor && !prior.key.transformed &&
        !(prior.flags & (kPaintExtentAncestors | kPaintExtentDescendants | kPaintExtentUnknown |
                         kPaintExtentFilter | kPaintExtentMirror)) &&
        !(ints(slot)[kFlags] & (kTransformStyle | kExtentTransform | kLiveExtentStyle |
                                kPresentedBox)) &&
        prior.key.parameters == (static_cast<size_t>(slot) < extentOwnGenerations.size()
                                         ? extentOwnGenerations[slot] : 0) &&
        !peach_classic_layout::active(slot) &&
        ((prior.flags & kPaintExtentSizeFree) || !peach_animation::drivesSlot(slot))) {
        return prior;
    }
    const auto stampWalkHit = [&](IntrinsicPaintExtent& rec) {
        if (!retainedWalk) return;
        rec.walkHitEpoch = walkEpoch;
        rec.walkHitClock0 = clock0;
        rec.walkHitSerial = extentParameterSerial;
        rec.walkHitPaintFloor = extentPaintFloor;
        rec.walkHitW = w;
        rec.walkHitH = h;
    };
    const ExtentParameterKey key = extentParameterKey(slot, w, h, prior.key, prior.flags, ancestors);
    if (prior.key.matches(key)) {
        stampWalkHit(prior);
        return prior;
    }
    const int sceneFlags = ints(slot)[kFlags];
    // a size-free record follows the box without the publisher: a painted box
    // grows by its effect reach and text pad, one more point under a point
    // wide, and a planar transform the lanes hold resolves at the box
    if ((prior.flags & kPaintExtentSizeFree) && w > 0 && h > 0 &&
        prior.key.matchesBesideSize(key) &&
        (!(prior.flags & kPaintExtentTransform) ||
         ((sceneFlags & kTransformStyle) && !(sceneFlags & kTransformUnbounded)))) {
        double* p = prior.parameters;
        if (p[13] != 0) {
            const double pad = p[12] - (prior.width < 1 || prior.height < 1 ? 1 : 0) +
                               (w < 1 || h < 1 ? 1 : 0);
            p[0] = -p[8] - pad;
            p[1] = -p[9] - pad;
            p[2] = w + p[10] + pad;
            p[3] = h + p[11] + pad;
            p[12] = pad;
        }
        prior.width = w;
        prior.height = h;
        prior.key = key;
        stampWalkHit(prior);
        return prior;
    }
    IntrinsicPaintExtent record;
    record.width = w;
    record.height = h;
    std::fill_n(paintExtentParameters, kPaintExtentParameterCount, 0);
    record.flags = nativePaintExtentParameters(slot, w, h, subtree, paintExtentParameters);
    std::copy_n(paintExtentParameters, kPaintExtentParameterCount, record.parameters);
    double* p = record.parameters;
    if (p[13] != 0) {
        // a painted box: its effect reach without elevation, its own ink with
        // that reach and the text pad, and the elevation projected at placement
        effectOutsets(slot, w, h, (record.flags & kPaintExtentClips) != 0, false, p + 8);
        // glyph ink past a text's line box, or a field's selection handles
        // past its content clip, and a point more under a point wide
        const bool paintsText = (ints(slot)[kFlags] & kTextNode) ||
                                (peach_scene::textSize(slot) > 0 && ints(slot)[kFirstChild] < 0);
        const int selection = static_cast<int>(p[23]) - 1;
        const double pad =
                jsMax(paintsText ? maxTextFontSize(slot) : 0,
                      selection >= 0 ? jsMax(maxTextFontSize(selection), p[12]) : 0) +
                (w < 1 || h < 1 ? 1 : 0);
        p[12] = pad;
        p[23] = 0;
        p[0] = jsMin(p[0], -p[8] - pad);
        p[1] = jsMin(p[1], -p[9] - pad);
        p[2] = jsMax(p[2], w + p[10] + pad);
        p[3] = jsMax(p[3], h + p[11] + pad);
        const double elevation = peach_style_store::shadowReach(slot).elevation;
        if (paintsAndroid && elevation > 0) {
            p[14] = elevation;
            p[15] = paintDevice.scale;
            p[16] = paintDevice.width / 2;
            p[17] = (500 * (std::min(paintDevice.width, paintDevice.height) / 450 + 2)) / 3;
            p[18] = 800;
        }
    }
    if (record.flags & kPaintExtentMirror)
        record.parameters[22] = ints(static_cast<int>(record.parameters[20]))[kTag];
    // a publisher can size a leaf, grow wasm memory, and publish newer lanes.
    record.key = extentParameterKey(slot, w, h, key, record.flags, ancestors);
    stampWalkHit(record);
    prior = record;
    return prior;
}

struct RetainedExtent {
    bool live = false;
    int32_t tag = -1;
    double boundsGen = NAN, subGen = NAN, paintFloor = NAN, paramFloor = NAN;
    double x = NAN, y = NAN, w = NAN, h = NAN, layoutW = NAN, layoutH = NAN, ancestors = NAN;
    uint64_t revision = 0;
    InkExtent extent;
};
ExtentTables<RetainedExtent, 4> retainedExtents;

InkExtent computePaintExtent(int slot, double x, double y, double w, double h,
                             bool skipPortalViews, bool subtree, bool transform,
                             bool includeChildren, double ancestors, bool applyFilter,
                             bool skipPromoted, bool letters) {
    if (std::isnan(ancestors)) ancestors = ancestorGeneration(slot);
    return placePaintExtent(intrinsicPaintExtent(slot, w, h, subtree, ancestors), slot, x, y, w, h,
                            skipPortalViews, subtree, transform, includeChildren, ancestors,
                            applyFilter, skipPromoted, letters);
}

InkExtent placePaintExtent(const IntrinsicPaintExtent& record, int slot,
                           double x, double y, double w, double h, bool skipPortalViews,
                           bool subtree, bool transform, bool includeChildren,
                           double ancestors, bool applyFilter, bool skipPromoted,
                           bool letters) {
    const int flags = record.flags;
    const bool ancDep = (flags & kPaintExtentAncestors) != 0;
    const auto unknownExtent = [&](bool posDep = false, bool childAncDep = false) {
        InkExtent unknown{false};
        unknown.positionDependent = posDep;
        unknown.ancestorDependent = ancDep || childAncDep;
        return unknown;
    };
    if (flags & kPaintExtentSkip) {
        InkExtent skip;
        skip.ancestorDependent = ancDep;
        return skip;
    }
    // the local ink is measurable, but placing an anchor needs the live camera matrix
    if ((flags & kPaintExtentUnknown) ||
        (transform && peach_paint::nodeFacts(slot).noteScale == peach_paint::CanvasNoteScale::anchor) ||
        (subtree && !skipPortalViews && (ints(slot)[kFlags] & kPortalView)))
        return unknownExtent();
    const double* parameters = record.parameters;
    double filterOutset[4] = {};
    if (flags & kPaintExtentFilter) {
        filterOutset[0] = parameters[4];
        filterOutset[1] = parameters[5];
        filterOutset[2] = parameters[6];
        filterOutset[3] = parameters[7];
    }
    const bool keep = (flags & kPaintExtentKeep) || (subtree && (ints(slot)[kFlags] & kPresentedBox));
    InkExtent extent{true, x + parameters[0], y + parameters[1],
                     x + parameters[2], y + parameters[3], false, false, ancDep};
    // a box retains its effect parameters, so placement and elevation projection
    // execute here with the renderer's arithmetic order, even during motion.
    if (parameters[13] != 0) {
        double left = parameters[8], top = parameters[9];
        double right = parameters[10], bottom = parameters[11];
        if ((!applyFilter && (flags & kPaintExtentFilter)) ||
            peach_style_store::effectRecord(slot).glass || !peach_core_scene::controllerGlass(slot).empty() ||
            glassPrograms.has(slot)) {
            double live[4];
            effectOutsets(slot, w, h, (flags & kPaintExtentClips) != 0, false, live, applyFilter);
            left = live[0]; top = live[1]; right = live[2]; bottom = live[3];
        }
        if (parameters[14] != 0) {
            double horizontal, vertical;
            elevationReach(slot, parameters[14], parameters[15], parameters[16], parameters[17],
                           parameters[18], horizontal, vertical);
            // expandOutsets uses comparisons: a nan candidate does not replace it.
            if (horizontal > left) left = horizontal;
            if (horizontal > right) right = horizontal;
            if (vertical > top) top = vertical;
            if (vertical > bottom) bottom = vertical;
        }
        // the pad reserves a font size on every side for glyphs past the line box
        auto* text = letters && paintFieldSelection(slot) < 0 ? textRecord(slot) : nullptr;
        if (text && !text->paragraph && !text->attributed) text = nullptr;
        const double pad = text ? 0 : parameters[12];
        InkExtent box{true, x - left - pad, y - top - pad,
                      x + w + right + pad, y + h + bottom + pad,
                      parameters[14] != 0, false, ancDep};
        if (text) {
            const SkRect& drawn = textLetters(*text);
            if (!drawn.isEmpty())
                box.join({true, x + drawn.fLeft - left, y + drawn.fTop - top,
                          x + drawn.fRight + right, y + drawn.fBottom + bottom});
        }
        if (parameters[19] != 0) extent.join(box);
        else extent = box;
    }
    extent.keep = keep;
    double glassExtent[4];
    if (glassPrograms.hasRectangle(slot) &&
        glassPrograms.rectangleVisualExtent(slot, ints(slot)[kTag], glassExtent))
        extent.join({true, x + glassExtent[0], y + glassExtent[1],
                     x + glassExtent[2], y + glassExtent[3]});
    if (flags & kPaintExtentMirror) {
        // the source changes apart from this node, so the extent is computed
        // afresh each time. a whole source draws without its own transform
        // (drawNodeImpl's portal source root)
        const int source = static_cast<int>(parameters[20]);
        if (source < 0 || ints(source)[kTag] != parameters[22]) return unknownExtent(true);
        const double childX = x - doubles(slot)[kScrollX];
        const double childY = y - doubles(slot)[kScrollY];
        if (parameters[21] == 1) {
            const double* d = doubles(source);
            const auto offset = peach_backdrop::sourcePortalOffset(slot, source);
            const bool posed = offset && (ints(source)[kFlags] & kPresentedBox);
            const InkExtent se = computePaintExtent(source,
                                                    childX + (offset ? offset->x : 0),
                                                    childY + (offset ? offset->y : 0),
                                                    d[posed ? kPresentedWidth : kWidth],
                                                    d[posed ? kPresentedHeight : kHeight],
                                                    skipPortalViews, true, false);
            if (!se.known) return unknownExtent(true, se.ancestorDependent);
            extent.join(se);
        } else {
            for (int child = ints(source)[kFirstChild]; child >= 0;
                 child = ints(child)[kNextSibling]) {
                if (skipPortalViews && (ints(child)[kFlags] & kPortalView)) continue;
                const double* d = doubles(child);
                const InkExtent ce = paintExtent(child, childX + d[kX], childY + d[kY],
                                                 d[kWidth], d[kHeight], skipPortalViews, true);
                if (!ce.known) return unknownExtent(true, ce.ancestorDependent);
                extent.join(ce);
            }
        }
        extent.positionDependent = true;
    }
    if (includeChildren && (flags & kPaintExtentChildren)) {
        const double childX = x - doubles(slot)[kScrollX];
        const double childY = y - doubles(slot)[kScrollY];
        const double childAncestors = std::isnan(ancestors)
                ? NAN
                : std::max(ancestors, doubles(slot)[kSelfGen]);
        for (int child = ints(slot)[kFirstChild]; child >= 0;
             child = ints(child)[kNextSibling]) {
            if (skipPortalViews && (ints(child)[kFlags] & kPortalView)) continue;
            if (skipPromoted && (peach_paint::nodeFacts(child).flags & peach_paint::kNodePromoted)) continue;
            const double* d = doubles(child);
            const InkExtent ce = skipPromoted
                ? computePaintExtent(child, childX + d[kX], childY + d[kY],
                                     d[kWidth], d[kHeight], skipPortalViews, true, true, true,
                                     childAncestors, true, true, letters)
                : paintExtent(child, childX + d[kX], childY + d[kY],
                              d[kWidth], d[kHeight], skipPortalViews, true,
                              childAncestors);
            if (!ce.known) {
                return unknownExtent(extent.positionDependent || ce.positionDependent,
                                     extent.ancestorDependent || ce.ancestorDependent);
            }
            extent.join(ce);
        }
        // a host's hosted portals paint over its children from its child
        // origin (walkHosted), each in its own portal pass's terms. the plan
        // that hosts them changes apart from this subtree, so the extent is
        // computed afresh each time
        const auto hosted = hostedPortals.find(slot);
        if (hosted != hostedPortals.end()) {
            for (const int32_t portal : hosted->second) {
                if (portal < 0) continue;
                const double* d = doubles(portal);
                InkExtent pe = paintExtent(portal, childX, childY, d[kWidth], d[kHeight], true, true);
                if (!pe.known) return unknownExtent(true, extent.ancestorDependent || pe.ancestorDependent);
                pe.positionDependent = true;
                extent.join(pe);
            }
        }
    }
    if (extent.left > extent.right) {
        if (!((applyFilter && (flags & kPaintExtentFilter)) ||
              (transform && (flags & kPaintExtentTransform)))) return extent;
        InkExtent empty;
        empty.positionDependent = extent.positionDependent;
        empty.keep = extent.keep;
        empty.ancestorDependent = extent.ancestorDependent;
        return empty;
    }
    if (applyFilter && (flags & kPaintExtentFilter)) {
        extent.left -= filterOutset[0];
        extent.top -= filterOutset[1];
        extent.right += filterOutset[2];
        extent.bottom += filterOutset[3];
    }
    if (transform && (flags & kPaintExtentTransform)) {
        const double* l = extentLayoutMatrix(slot);
        if (!l) return unknownExtent(extent.positionDependent, extent.ancestorDependent);
        // translate the layout matrix's origin into this recursive paint space.
        const double* d = doubles(slot);
        const double dx = x - d[kX], dy = y - d[kY];
        double matrix[9];
        const double m0 = l[0] + dx * l[6], m1 = l[1] + dx * l[7];
        const double m3 = l[3] + dy * l[6], m4 = l[4] + dy * l[7];
        matrix[0] = m0; matrix[1] = m1;
        matrix[2] = l[2] + dx * l[8] - m0 * dx - m1 * dy;
        matrix[3] = m3; matrix[4] = m4;
        matrix[5] = l[5] + dy * l[8] - m3 * dx - m4 * dy;
        matrix[6] = l[6]; matrix[7] = l[7];
        matrix[8] = l[8] - l[6] * dx - l[7] * dy;
        Rect mapped;
        if (!projectedBounds(matrix, extent.left, extent.top,
                             extent.right - extent.left, extent.bottom - extent.top, mapped))
            return unknownExtent(extent.positionDependent, extent.ancestorDependent);
        extent = {true, mapped.x, mapped.y, mapped.x + mapped.w, mapped.y + mapped.h,
                  extent.positionDependent, extent.keep, extent.ancestorDependent};
    }
    return extent;
}

InkExtent paintExtent(int slot, double x, double y, double w, double h,
                      bool skipPortalViews, bool subtree, double ancestors) {
    paintInvalidationActive = true;
    const int mode = (skipPortalViews ? 2 : 0) | (subtree ? 1 : 0);
    auto& record = retainedExtents.write(slot, mode);
    const int32_t tag = ints(slot)[kTag];
    const double* d = doubles(slot);
    const double boundsGen = d[kBoundsGen], subGen = d[kSubGen];
    const double layoutW = d[kWidth], layoutH = d[kHeight];
    const uint64_t revision = slot < static_cast<int>(retainedRevisions.size())
                                      ? retainedRevisions[slot] : 0;
    // position-independent extents translate linearly with (x, y), and only
    // glass/mirror subtrees depend on ancestor generation stamps.
    if (record.live && !record.extent.positionDependent && record.revision == revision &&
        record.tag == tag && record.boundsGen == boundsGen && record.subGen == subGen &&
        record.paintFloor == extentPaintFloor && record.paramFloor == extentParameterFloor &&
        record.w == w && record.h == h &&
        record.layoutW == layoutW && record.layoutH == layoutH) {
        bool ancOk = !record.extent.ancestorDependent;
        if (!ancOk) {
            if (std::isnan(ancestors)) ancestors = ancestorGeneration(slot);
            ancOk = record.ancestors == ancestors;
        }
        if (ancOk) {
            if (record.x == x && record.y == y) return record.extent;
            InkExtent shifted = record.extent;
            if (shifted.known && shifted.left <= shifted.right) {
                const double dx = x - record.x, dy = y - record.y;
                shifted.left += dx;
                shifted.top += dy;
                shifted.right += dx;
                shifted.bottom += dy;
            }
            return shifted;
        }
    }
    if (std::isnan(ancestors)) ancestors = ancestorGeneration(slot);
    const InkExtent extent =
            computePaintExtent(slot, x, y, w, h, skipPortalViews, subtree, true, true, ancestors);
    record.live = true;
    record.tag = tag;
    record.boundsGen = boundsGen;
    record.subGen = subGen;
    record.paintFloor = extentPaintFloor;
    record.paramFloor = extentParameterFloor;
    record.x = x;
    record.y = y;
    record.w = w;
    record.h = h;
    record.layoutW = layoutW;
    record.layoutH = layoutH;
    record.ancestors = ancestors;
    record.revision = revision;
    record.extent = extent;
    return extent;
}

int layerBounds(const Walk& walk, int slot, double x, double y, double w, double h,
                int parent, double* out) {
    extentPaintFloor = walk.floor;
    const InkExtent extent = paintExtent(slot, x, y, w, h, false, false);
    std::fill_n(out, 4, 0);
    if (!extent.known) return 0;
    // nodePaintBounds constructs a Float32Array before parentLayerBounds projects
    // it; preserve that narrowing, including the empty layer at the box origin.
    out[0] = static_cast<float>(extent.left > extent.right ? x : extent.left);
    out[1] = static_cast<float>(extent.left > extent.right ? y : extent.top);
    out[2] = static_cast<float>(extent.left > extent.right ? x : extent.right);
    out[3] = static_cast<float>(extent.left > extent.right ? y : extent.bottom);
    if (parent && (ints(slot)[kFlags] & kTransform)) {
        double matrix[9];
        paintMatrix(slot, x, y, matrix);
        Rect mapped;
        if (!projectedBounds(matrix, out[0], out[1], out[2] - out[0], out[3] - out[1], mapped))
            return 0;
        out[0] = mapped.x; out[1] = mapped.y;
        out[2] = mapped.x + mapped.w; out[3] = mapped.y + mapped.h;
    }
    return 1;
}
double paintExtentOutput[4];
struct LayoutPaintExtentRecord {
    PaintExtent extent;
    ExtentParameterKey parameters;
    double version = -1, bounds = NAN;
    bool android = false;
    uint64_t walkEpoch = 0;
    double clock0 = -1, clock1 = -1, paramSerial = -1, paramFloor = -1, paintFloor = -1;
};
ExtentTables<LayoutPaintExtentRecord, 1> paintExtents;

bool hasPaintExtents() {
    return intrinsicPaintExtents.active || retainedExtents.active || paintExtents.active;
}

void retirePaintExtents(int slot) {
    intrinsicPaintExtents.retire(slot);
    retainedExtents.retire(slot);
    paintExtents.retire(slot);
}

PaintExtent subtreePaintExtent(int slot, double version, bool android, double ancestors) {
    paintInvalidationActive = true;
    auto& cached = paintExtents.write(slot);
    const double* d0 = doubles(slot);
    const double* clock = retainedWalk ? peach_scene_bookkeeping_clock() : nullptr;
    const double clock0 = clock ? clock[0] : -1;
    const double clock1 = clock ? clock[1] : -1;
    if (retainedWalk && cached.walkEpoch == walkEpoch && cached.version == version &&
        cached.bounds == d0[kBoundsGen] && cached.android == android &&
        cached.clock0 == clock0 && cached.clock1 == clock1 &&
        cached.paramSerial == extentParameterSerial &&
        cached.paramFloor == extentParameterFloor &&
        cached.paintFloor == extentPaintFloor) {
        return cached.extent;
    }
    constexpr int reads = kPaintExtentDescendants | kPaintExtentAncestors;
    if (std::isnan(ancestors)) ancestors = ancestorGeneration(slot);
    if (cached.version == version && cached.bounds == d0[kBoundsGen] && cached.android == android &&
        cached.parameters.tag == ints(slot)[kTag] && cached.parameters.self == d0[kSelfGen] &&
        cached.parameters.subtree == 0 && cached.parameters.bounds == 0 &&
        cached.parameters.ancestors == ancestors &&
        cached.parameters.floor == extentParameterFloor &&
        cached.parameters.paintFloor == extentPaintFloor &&
        cached.parameters.width == d0[kWidth] && cached.parameters.height == d0[kHeight] &&
        cached.parameters.layoutWidth == d0[kWidth] &&
        cached.parameters.layoutHeight == d0[kHeight] &&
        cached.parameters.parameters == (static_cast<size_t>(slot) < extentParameterGenerations.size()
                                                 ? extentParameterGenerations[slot] : 0) &&
        !(ints(slot)[kFlags] & (kTransformStyle | kExtentTransform | kLiveExtentStyle |
                                kPresentedBox)) &&
        !peach_classic_layout::active(slot) && !peach_animation::drivesSlot(slot)) {
        if (retainedWalk) {
            cached.walkEpoch = walkEpoch;
            cached.clock0 = clock0;
            cached.clock1 = clock1;
            cached.paramSerial = extentParameterSerial;
            cached.paramFloor = extentParameterFloor;
            cached.paintFloor = extentPaintFloor;
        }
        return cached.extent;
    }
    ExtentParameterKey key;
    bool hasKey = false;
    if (cached.version == version && cached.bounds == d0[kBoundsGen] && cached.android == android) {
        key = extentParameterKey(slot, d0[kWidth], d0[kHeight], cached.parameters, reads, ancestors);
        hasKey = true;
        if (cached.parameters.matches(key)) {
            if (retainedWalk) {
                cached.walkEpoch = walkEpoch;
                cached.clock0 = clock0;
                cached.clock1 = clock1;
                cached.paramSerial = extentParameterSerial;
                cached.paramFloor = extentParameterFloor;
                cached.paintFloor = extentPaintFloor;
            }
            return cached.extent;
        }
    }
    const double* d = doubles(slot);
    const int flags = ints(slot)[kFlags];
    PaintExtent extent{!(flags & (kPaintEscapes | kStickyHeader)) &&
                       !(android && (flags & kElevationShadow)), 0, 0,
                       d[kWidth], d[kHeight]};
    if (extent.finite && recordedPicture(slot)) {
        InkExtent ink;
        if (!pictureExtent(ink, slot, d[kWidth], d[kHeight])) {
            extent.finite = false;
        } else if (ink.left <= ink.right) {
            extent.left = jsMin(extent.left, ink.left);
            extent.top = jsMin(extent.top, ink.top);
            extent.right = jsMax(extent.right, ink.right);
            extent.bottom = jsMax(extent.bottom, ink.bottom);
        }
    }
    if (extent.finite && !(flags & kExtentClip)) {
        const double childAncestors = std::max(ancestors, d[kSelfGen]);
        for (int child = ints(slot)[kFirstChild]; child >= 0;
             child = ints(child)[kNextSibling]) {
            const PaintExtent ce = subtreePaintExtent(child, version, android, childAncestors);
            const double* cd = doubles(child);
            if (!ce.finite) { extent.finite = false; break; }
            if (ints(child)[kFlags] & kExtentTransform) {
                Rect rect;
                const double* matrix = extentLayoutMatrix(child);
                if (!(ce.left >= 0) || !(ce.top >= 0) || !(ce.right <= cd[kWidth]) ||
                    !(ce.bottom <= cd[kHeight]) || !matrix ||
                    !projectedBounds(matrix, cd[kX], cd[kY],
                                     cd[kWidth], cd[kHeight], rect)) {
                    extent.finite = false;
                    break;
                }
                extent.left = jsMin(extent.left, rect.x);
                extent.top = jsMin(extent.top, rect.y);
                extent.right = jsMax(extent.right, rect.x + rect.w);
                extent.bottom = jsMax(extent.bottom, rect.y + rect.h);
            } else {
                extent.left = jsMin(extent.left, cd[kX] + ce.left);
                extent.top = jsMin(extent.top, cd[kY] + ce.top);
                extent.right = jsMax(extent.right, cd[kX] + ce.right);
                extent.bottom = jsMax(extent.bottom, cd[kY] + ce.bottom);
            }
        }
    }
    // a descendant publisher can grow the table; reacquire the node's lanes.
    d = doubles(slot);
    const double* postClock = retainedWalk ? peach_scene_bookkeeping_clock() : nullptr;
    cached = {extent, extentParameterKey(slot, d[kWidth], d[kHeight],
                                         hasKey ? key : cached.parameters, reads, ancestors),
              version, d[kBoundsGen], android,
              retainedWalk ? walkEpoch : 0,
              postClock ? postClock[0] : -1,
              postClock ? postClock[1] : -1,
              extentParameterSerial, extentParameterFloor, extentPaintFloor};
    double* memo = const_cast<double*>(d);
    memo[kBoundedVersion] = version;
    memo[kBounded] = extent.finite && extent.left >= 0 && extent.top >= 0 &&
                     extent.right <= d[kWidth] && extent.bottom <= d[kHeight] ? 1 : 0;
    return extent;
}

}  // namespace peach_walk

// the full paint extent, separate from the conservative layout-bounded cull memo.
extern "C" EMSCRIPTEN_KEEPALIVE int peach_scene_paint_extent(
        int slot, double x, double y, double w, double h, int skipPortalViews, int subtree) {
    if (slot < 0) return 0;
    const InkExtent extent = (subtree & 2)
        ? computePaintExtent(slot, x, y, w, h, skipPortalViews != 0, (subtree & 1) != 0, false,
                             true, NAN, (subtree & 4) == 0, (subtree & 8) != 0,
                             (subtree & 16) != 0)
        : paintExtent(slot, x, y, w, h, skipPortalViews != 0, subtree != 0);
    paintExtentOutput[0] = extent.left;
    paintExtentOutput[1] = extent.top;
    paintExtentOutput[2] = extent.right;
    paintExtentOutput[3] = extent.bottom;
    return extent.known ? 1 : 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_scene_paint_extent_out() {
    return paintExtentOutput;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_scene_paint_bounded(int slot, double version) {
    if (slot < 0) return 0;
    subtreePaintExtent(slot, version, paintsAndroid);
    return doubles(slot)[kBounded] == 1 ? 1 : 0;
}
