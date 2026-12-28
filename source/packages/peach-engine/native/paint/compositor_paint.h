#ifndef PEACH_PAINT_COMPOSITOR_PAINT_H_
#define PEACH_PAINT_COMPOSITOR_PAINT_H_

namespace peach_paint {
inline double layerShadowReach(int slot) {
    namespace store = peach_style_store;
    const bool clips = policyText(policyStyle(slot,"overflow"),"hidden");
    const bool ownClip = paintOwnClip(slot,clips);
    if (store::boxShadowCount(slot) || !paintLegacyShadow(slot,ownClip) || ownClip) return 0;
    double path[5]{};
    const int pathed = store::borderShadowPath(slot,path);
    if (pathed == 2)
        for (const double value : path) if (!std::isfinite(value)) return NAN;
    if (!(store::shadowCastsFromPath(slot,policyContext.dark) || store::borderSquircle(slot) ||
          (styleFacts(slot).policyBits & (kPolicyLiquidGlass | kPolicyTenantBlur)) ||
          policySamplesBackdrop(slot,true))) return NAN;
    const double overhang = pathed == 2 ? std::max({0.0,-path[0],-path[1],
        path[0] + path[2] - policyNumber(slot,peach_scene::kWidth),
        path[1] + path[3] - policyNumber(slot,peach_scene::kHeight)}) : 0;
    const auto shadow = store::legacyShadow(slot,policyContext.dark);
    return overhang + std::max(std::abs(shadow.offsetX),std::abs(shadow.offsetY)) +
        3 * shadow.radius + 2;
}
}

extern "C" EMSCRIPTEN_KEEPALIVE double peach_paint_layer_policy(int slot, int operation, double value) {
    using namespace peach_paint;
    using namespace peach_scene;
    namespace store = peach_style_store;
    switch (operation) {
        case 0: return paintOwnClip(slot,value != 0);
        case 1: {
            const bool clips = paintClips(slot);
            const int bits = peach_scene_build_box(slot,slot,slot,-1,
                (clips ? kBoxClips : 0) | (paintOwnClip(slot,clips) ? kBoxClipsOwnLayer : 0) |
                (policyContext.dark ? kBoxDark : 0),policyNumber(slot,kWidth),policyNumber(slot,kHeight));
            return (bits & kPaintBorderOver) && !(bits & kPaintBorderClipsContent);
        }
        case 2: {
            if (styleFacts(slot).policyBits & kPolicySdfDisplacement) return 1;
            for (const auto& op : store::effectRecord(slot).filterOps) {
                const int code = static_cast<int>(op[0]);
                if (code == peach_filter_ops::kOpaqueBlur && !(op[1] > 0)) continue;
                if ((code == peach_filter_ops::kBlur || code == peach_filter_ops::kMetal) && op[1] == 0)
                    continue;
                return 1;
            }
            return 0;
        }
        case 3: return layerShadowReach(slot);
        case 4: {
            double path[5]{};
            return store::borderShadowPath(slot,path) == 2 ? path[static_cast<int>(value)] : NAN;
        }
        case 5:
        case 6: {
            double inset = 0;
            if (operation == 6) {
                readPaintMaterial(slot);
                const auto* mat = materialRecord(slot);
                inset = mat ? mat->insetX : 0;
            }
            const double rounded = value < 4 ? std::round(value * 8) / 8 : std::round(value);
            return std::ceil(3 * std::max(0.01, rounded)) +
                2 * (rounded >= 3 ? 8 : 1) + 2 + std::abs(inset);
        }
        case 8:
            peach_paint_glass_inputs_publish(slot);
            return glassNeedsJsPaint(slot);
        case 9: {
            // a canvas rim expands by one screen pixel and fades with the camera.
            if (canvasProps(slot).rimShadowZoom > 0) return NAN;
            if (policyNumber(slot, kShadowOpacity) <= 0) return 0;
            const auto* key = styleFacts(slot).key(paintField("boxShadow"));
            const size_t count = store::boxShadowCount(slot);
            if ((!key || key->value.kind == kNull || key->value.kind == kUndefined || policyText(key->value,"none")) &&
                count == 0) return 0;
            if (key && key->value.kind != kNull && key->value.kind != kUndefined && !policyText(key->value,"none") &&
                (!key->staticShadowInput() ||
                 (key->value.kind != kString && key->value.kind != kArray) ||
                 policyStyle(slot,"_boxShadowOpacity").defined())) return NAN;
            if (policyNumber(slot, kShadowOpacity) != 1) return NAN;
            double reach = 0;
            for (size_t i = 0; i < count; i++) {
                const auto shadow = store::boxShadow(slot,i,policyContext.dark);
                if (shadow.inset) return NAN;
                reach = std::max(reach,std::max(std::abs(shadow.offsetX),std::abs(shadow.offsetY)) +
                    std::max(0.0,shadow.spread) + 1.5 * shadow.blurRadius);
            }
            return reach;
        }
        case 10: {
            const int container = nearestGlassContainer(slot);
            if (container >= 0) peach_paint_glass_inputs_publish(container);
            const auto held = glassContainerFacts.find(container);
            return (held != glassContainerFacts.end() && held->second.state.members.size() > 1 ? 1 : 0) |
                (container >= 0 || policyStyle(slot,"_liquidGlassRect").get("merge").truthy() ? 2 : 0);
        }
    }
    peach_fatal("invalid compositor paint policy query");
}

extern "C" void peach_paint_layer_part(
        SkCanvas* canvas, int slot, int part, double dpr, double motionMs) {
    using namespace peach_paint;
    using namespace peach_scene;
    if (part == 2) {
        const auto* appearance = peach_core_scene::controllerAppearanceAt(slot);
        const auto* glow = appearance && appearance->glow() ? &*appearance->glow() : nullptr;
        if (!glow || !(glow->littleOpacity > 0 && glow->scale > 0)) return;
        const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
        const double w = policyNumber(slot, presented ? kPresentedWidth : kWidth);
        const double h = policyNumber(slot, presented ? kPresentedHeight : kHeight);
        if (!(w > 0 && h > 0)) return;
        double radius = std::min(w, h) / 2;
        const auto glass = peach_core_scene::controllerGlass(slot);
        if (!glass.empty()) {
            const double corner = glass[peach_glass_resolve::fieldOffset(
                peach_glass_resolve::Field::CornerRadius)];
            if (corner >= 0) radius = std::min(radius, corner);
        } else if (std::isfinite(glow->cornerRadius) && glow->cornerRadius >= 0) {
            radius = std::min(radius, glow->cornerRadius);
        }
        const bool clips = (ints(slot)[kFlags] & kOverflowClip) != 0;
        const double* r = doubles(slot) + kRadii;
        const double corners[4] = {
            clips && radius == 0 ? r[0] : radius,
            clips && radius == 0 ? r[1] : radius,
            clips && radius == 0 ? r[2] : radius,
            clips && radius == 0 ? r[3] : radius,
        };
        const double littleRadius = glow->scale * std::min(1.5 * std::min(w, h), 160.0) / 2;
        const double lightX = glow->x, lightY = glow->y;
        const double reach = kLittleGlowReach * littleRadius;
        SkPaint paint;
        paint.setColor(SK_ColorWHITE);
        paint.setShader(SkShaders::RadialGradient(
            {float(lightX), float(lightY)}, float(reach), littleGlowProfile()));
        SkAutoCanvasRestore restore(canvas, true);
        canvas->clipRect(SkRect::MakeLTRB(lightX - reach, lightY - reach,
                                          lightX + reach, lightY + reach));
        peach_box_fill(canvas, 1, 1, 1, 1, 0, 0, w, h, corners[0], corners[1], corners[2],
                       corners[3], doubles(slot)[kShape], true, -1, paint.getShader(), nullptr, 1,
                       dpr);
        return;
    }
    const double w = policyNumber(slot,kWidth), h = policyNumber(slot,kHeight);
    const bool clips = paintClips(slot);
    const int bits = peach_scene_build_box(slot,slot,slot,-1,
        (clips ? kBoxClips : 0) | (paintOwnClip(slot,clips) ? kBoxClipsOwnLayer : 0) |
        (policyContext.dark ? kBoxDark : 0),w,h);
    if (part == 0) {
        if (bits & kPaintBorder)
            paintNodeBorder(canvas,slot,0,0,w,h,doubles(slot)[kShape],bits,dpr,policyContext.android);
    } else {
        peach_scene_build_shadows(slot,slot,slot,
            (layerShadowReach(slot) > 0 ? kShadowsLegacy : 0) | (policyContext.dark ? kShadowsDark : 0),w,h,0);
        paintShadows(canvas,0,slot,kShadowOuter,0,0,w,h,doubles(slot) + kRadii,1,dpr,motionMs);
    }
}
#endif
