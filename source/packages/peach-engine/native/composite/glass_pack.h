#ifndef PEACH_COMPOSITE_GLASS_PACK_H_
#define PEACH_COMPOSITE_GLASS_PACK_H_

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <vector>

#include "../fatal.h"
#include "glass_input.h"

// the uikit material's packer: a published uikit glass operation's values at a live box and
// device matrix, packed into the material's input. the walk (native/paint/glass_program.h) packs
// on each visit and the render thread on each tick, so a glass whose box or parameters animate
// draws the same uniforms on both.
namespace peach_glass_input {

inline std::vector<double> yccMatrix(double white, double black, double saturation, double fillAlpha) {
    constexpr double rgb[3][3] = {{0.2126, 0.7152, 0.0722},
                                 {-0.1146, -0.3854, 0.5}, {0.5, -0.4542, -0.0458}};
    constexpr double inverse[3][3] = {{1, 0, 1.5748}, {1, -0.187324, -0.468124}, {1, 1.8556, 0}};
    std::vector<double> result(12);
    const double gain[3] = {white - black, saturation, saturation};
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++)
            for (int channel = 0; channel < 3; channel++)
                result[column * 3 + row] += inverse[row][channel] * gain[channel] *
                        rgb[channel][column] * (1 - fillAlpha);
        result[9 + row] = black * (1 - fillAlpha) + fillAlpha;
    }
    return result;
}

// a uikit material's capture margin and shadow radius at a w by h box, from
// its glassMaterialCode and interaction intensity
struct MaterialReach {
    double margin;
    double shadowRadius;
};

inline MaterialReach materialReach(int material, double intensity, double w, double h) {
    if (material == 7) return {0.5333333333333333, 0};
    if (material == 6) return {84, 0};
    const double m = std::min(w, h), t = std::clamp((m - 64) / 96, 0.0, 1.0);
    // a sheet is regular glass in its own context: liquid-glass-pipeline.md
    const bool sheet = material == 8;
    const bool thumb = material == 4, clear = material != 0 && !sheet;
    const double progress = std::max(0.0, intensity);
    return {thumb   ? (2.0 / 3) * progress
            : clear ? 0.5333333333333333
            : sheet || t <= 0 ? 16
                    : 0.35 * m,
            thumb ? 8 * progress : clear ? 0 : 4 + 20 * t};
}

// how far past its box the material reads the backdrop and paints, the
// capture and the shadow at offset 8: glass-material.ts glassMaterialOutset
inline double materialExtent(int material, double intensity, double w, double h) {
    const MaterialReach reach = materialReach(material, intensity, w, h);
    return std::max({reach.margin, 8 + 3 * reach.shadowRadius, 16.0});
}

// the capture and paint geometry of a uikit glass at its live box
struct UIKitFrame {
    // the material's group box, the capture's device rect snapped to its texel size and clipped
    // to the surface, and how far past the group box the material paints
    double gx = 0, gy = 0, gw = 0, gh = 0;
    double X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    int left = 0, top = 0, right = 0, bottom = 0;
    double extent = 0;
    // everything the glass paints: its shadow extent around the group box joined with its layers'
    // outset around the box and any popover arrow (left, top, right, bottom)
    double painted[4] = {};
};
enum class UIKitPack { kNone, kFlat, kPacked };
// how the glass reads its backdrop, once its geometry is known: a capture of the frame's rect,
// its level's base, which spans the surface, or nothing while it paints nothing visible, packing
// still for its motion sample; kNone draws nothing
enum class UIKitBackdrop { kNone, kHidden, kCapture, kLevel };

// packs the uikit operation `v` at box x, y, w, h under `matrix` (the capture matrix, as floats
// widened, row major 3x3) on a surfaceWidth by surfaceHeight surface of `surfaceDpr` into
// `input`. `backdrop` sees the frame first and chooses the backdrop; kFlat asks for the flat
// fallback of a projective matrix, kNone for nothing
template <class Backdrop>
UIKitPack packUIKit(const double* v, double x, double y, double w, double h, const double* matrix,
                    double surfaceDpr, int surfaceWidth, int surfaceHeight, Backdrop&& backdrop,
                    double* input) {
    if (!(w > 0 && h > 0)) return UIKitPack::kNone;
    const auto saturate = [](double value) { return std::clamp(value, 0.0, 1.0); };
    struct Values {
        const double* data;
        size_t size;
        Values(std::initializer_list<double> values) : data(values.begin()), size(values.size()) {}
        Values(const std::vector<double>& values) : data(values.data()), size(values.size()) {}
    };
    const auto joined = [](std::initializer_list<Values> pieces) {
        size_t size = 0;
        for (const auto& piece : pieces) size += piece.size;
        std::vector<double> values;
        values.reserve(size);
        for (const auto& piece : pieces)
            if (piece.size) values.insert(values.end(), piece.data, piece.data + piece.size);
        return values;
    };
    static const std::vector<double> FACE_CLEAR = joined({{1.037677},
                                                          {-(0.022317)},
                                                          {-(0.022378)},
                                                          {-(0.075175)},
                                                          {0.984922},
                                                          {-(0.075041)},
                                                          {-(0.007502)},
                                                          {-(0.007604)},
                                                          {1.052419},
                                                          {0.125},
                                                          {0.125},
                                                          {0.125}});
    static const std::vector<double> FACE_DARK = joined({{1.23622},
                                                         {-(0.063773)},
                                                         {-(0.063847)},
                                                         {-(0.214656)},
                                                         {1.085462},
                                                         {-(0.214493)},
                                                         {-(0.021564)},
                                                         {-(0.021688)},
                                                         {1.27834},
                                                         {0.125},
                                                         {0.125},
                                                         {0.125}});
    static const std::vector<double> BLEED_CLEAR = joined({{0.99803},
                                                           {-(0.201964)},
                                                           {-(0.202032)},
                                                           {-(0.679529)},
                                                           {0.52058},
                                                           {-(0.679378)},
                                                           {-(0.068501)},
                                                           {-(0.068616)},
                                                           {1.13141},
                                                           {0.75},
                                                           {0.75},
                                                           {0.75}});
    static const std::vector<double> BLEED_DARK = joined({{0.867125},
                                                          {-(0.13287)},
                                                          {-(0.132927)},
                                                          {-(0.447074)},
                                                          {0.553017},
                                                          {-(0.446948)},
                                                          {-(0.045051)},
                                                          {-(0.045147)},
                                                          {0.954875},
                                                          {0.125},
                                                          {0.125},
                                                          {0.125}});
    // captured sidebar bleed: white .9, black .75, saturation 1.5, no fill.
    static const std::vector<double> BLEED_SIDEBAR = {
            1.21299, -0.2870020044, -0.28708764, -0.96563124, 0.5345048856,
            -0.96544236, -0.09735876, -0.0975028812, 1.40253, 0.75, 0.75, 0.75};
    static const std::vector<double> VIBRANT_CLEAR = joined({{1.3192},
                                                             {-(0.0142)},
                                                             {-(0.0142)},
                                                             {-(0.0478)},
                                                             {1.2856},
                                                             {-(0.0476)},
                                                             {-(0.0047)},
                                                             {-(0.0048)},
                                                             {1.3285},
                                                             {0.2},
                                                             {0.2},
                                                             {0.2},
                                                             {0.0},
                                                             {0.0},
                                                             {0.0},
                                                             {1.0},
                                                             {0.0}});
    static const std::vector<double> VIBRANT_DARK = joined({{1.1202},
                                                            {-(0.0563)},
                                                            {-(0.0563)},
                                                            {-(0.1894)},
                                                            {0.9871},
                                                            {-(0.1893)},
                                                            {-(0.019)},
                                                            {-(0.0191)},
                                                            {1.1574},
                                                            {0.1471},
                                                            {0.1471},
                                                            {0.1471},
                                                            {0.0},
                                                            {0.0},
                                                            {0.0},
                                                            {1.0},
                                                            {0.0}});
    static const std::vector<double> FACE_HOME_LIGHT = joined({{1.0191729563713074},
                                                               {-(0.030821399025230983)},
                                                               {-(0.030881343942508688)},
                                                               {-(0.10378185435510645)},
                                                               {0.9463133858768504},
                                                               {-(0.10364963836111085)},
                                                               {-(0.010391130626430503)},
                                                               {-(0.010492015461849014)},
                                                               {1.0395309536933899},
                                                               {0.125},
                                                               {0.125},
                                                               {0.125}});
    static const std::vector<double> FACE_HOME_DARK = joined({{0.9281690588799121},
                                                              {-(0.025825804420349527)},
                                                              {-(0.025880268659009446)},
                                                              {-(0.08696751372283187)},
                                                              {0.8671190106556815},
                                                              {-(0.08684738604931652)},
                                                              {-(0.008701547839289194)},
                                                              {-(0.008793208917541184)},
                                                              {0.9452276520261168},
                                                              {0.06750000268220901},
                                                              {0.06750000268220907},
                                                              {0.06750000268220901}});
    static const std::vector<double> VIBRANT_HOME_LIGHT = joined({{1.2624999284744263},
                                                                  {-(0.07079999893903732)},
                                                                  {-(0.07090000063180923)},
                                                                  {-(0.23849999904632568)},
                                                                  {1.0949000120162964},
                                                                  {-(0.23829999566078186)},
                                                                  {-(0.024000000208616257)},
                                                                  {-(0.02410000003874302)},
                                                                  {1.3092999458312988},
                                                                  {0.19999998807907104},
                                                                  {0.19999998807907104},
                                                                  {0.19999998807907104},
                                                                  {0.0},
                                                                  {0.0},
                                                                  {0.0},
                                                                  {1.0},
                                                                  {0.0}});
    static const std::vector<double> VIBRANT_HOME_DARK = joined({{1.0936999320983887},
                                                                 {-(0.1062999963760376)},
                                                                 {-(0.10639999806880951)},
                                                                 {-(0.357699990272522)},
                                                                 {0.8423999547958374},
                                                                 {-(0.35749998688697815)},
                                                                 {-(0.035999998450279236)},
                                                                 {-(0.03610000014305115)},
                                                                 {1.1639000177383423},
                                                                 {0.25},
                                                                 {0.25},
                                                                 {0.25},
                                                                 {0.0},
                                                                 {0.0},
                                                                 {0.0},
                                                                 {1.0},
                                                                 {0.0}});
    const auto switchFaceMatrix = [&joined](double progress) {
        const double black = 0.10000000149011612 * progress;
        return joined({{(1.0 - (0.2126 * black))},
                       {(0.0000053304 - (0.2126 * black))},
                       {(-(0.00005176) - (0.2126 * black))},
                       {(-(0.00007416) - (0.7152 * black))},
                       {(1.0000165904 - (0.7152 * black))},
                       {(0.00005176 - (0.7152 * black))},
                       {(0.00007416 - (0.0722 * black))},
                       {(-(0.0000219208) - (0.0722 * black))},
                       {(1.0 - (0.0722 * black))},
                       {black},
                       {black},
                       {black}});
    };
    const double DEG = 3.141592653589793 / 180;
    static const std::vector<double> FACE_KEYBOARD_LIGHT = {
            0.2195904, -0.020408320704, -0.0204220224, -0.0686769984, 0.171344781696, -0.0686467776, -0.0069134016, -0.006936460992, 0.2330688, 0.729, 0.736, 0.757};
    static const std::vector<double> FACE_KEYBOARD_DARK = {
            0.29685, -0.05314813436, -0.053168116, -0.178825956, 0.17120580664, -0.178781884, -0.018024044, -0.01805767228, 0.33195, 0.1375, 0.1375, 0.1375};
    static const std::vector<double> BLEED_KEYBOARD_LIGHT = {
            0.96614, -0.23385360352, -0.233922112, -0.786808992, 0.41329990848, -0.786657888, -0.079331008, -0.07944630496, 1.12058, 0.9, 0.9, 0.9};
    static const std::vector<double> BLEED_KEYBOARD_DARK = {
            0.867125, -0.1328696696, -0.13292676, -0.44707416, 0.5530165904, -0.44694824, -0.04505084, -0.0451469208, 0.954875, 0.125, 0.125, 0.125};
    // original casdf key-fill highlight matrix, identical in both appearances.
    static const std::vector<double> VIBRANT_KEYBOARD = {
            1.12019992, -0.0562999994, -0.0562999994,
            -0.189400002, 0.987099946, -0.189300001,
            -0.0189999994, -0.0190999992, 1.15740001,
            0.147100002, 0.147100002, 0.147100002, 0, 0, 0, 1, 0};
    const bool sidebar = v[0] == 6, keyboard = v[0] == 7, sheet = v[0] == 8;
    const bool keyboardPad = keyboard && v[14] != 0;
    const bool grouped = v[53] > 0;
    const double gx = grouped ? x + v[56] + v[54] / 4 : x,
                 gy = grouped ? y + v[57] + v[54] / 4 : y;
    const double gw = grouped ? v[58] - v[54] / 2 : w,
                 gh = grouped ? v[59] - v[54] / 2 : h;
    // the outer material follows the largest element; only the inner lens
    // and the blur's inner distance follow the smallest, including hidden buds.
    const bool sampledField = v[117] != 0;
    double m = sampledField ? v[118] + (v[119] - v[118]) * v[120]
                           : v[121] > 0 ? v[121] : std::min(w, h), innerSize = m;
    const auto regular = [&](double size, auto property) {
        if (!sampledField) return property(size);
        const double from = property(v[118]), to = property(v[119]);
        return from + (to - from) * v[120];
    };
    for (int i = 0; grouped && !sampledField && i < static_cast<int>(v[53]); i++) {
        const double size = std::min(v[62 + i * 7], v[63 + i * 7]);
        m = std::max(m, size);
        innerSize = std::min(innerSize, size);
    }
    const double t = sidebar ? 1 : regular(m, [&](double size) { return saturate((size - 64) / 96); });
    const bool dark = !sidebar && v[1] != 0, dock = v[0] == 2, search = v[0] == 3;
    const bool sliderThumb = v[0] == 5;
    const bool home = dock || search, thumb = v[0] == 4 || sliderThumb,
               clear = v[0] != 0 && !sidebar && !keyboard && !sheet;
    const double progress = std::max(0.0, v[2]);
    const double appearance = v[3];
    // a glass whose materialization is 0 draws nothing, rim included
    if (!(appearance > 0)) return UIKitPack::kNone;
    // a regular glass under a sheet's dimming view eases by v[50] to the inputs
    // liquid-glass-pipeline.md lists under "glass under a dimming sheet"
    const double flat = v[0] == 0 ? saturate(v[kUIKitCoveredFlattening]) : 0, kept = 1 - flat;
    const auto toward = [flat](double regular, double flattened) { return regular + (flattened - regular) * flat; };
    const double scale = keyboard ? (keyboardPad ? 0.25 : 0.5) : sidebar ? 0.25 : thumb ? 1 : clear ? 0.5
        : regular(m, [](double size) { return size <= 130 ? 0.5 : size <= 152.2 ? 1.0 / 3 : 0.25; });
    const MaterialReach reach = materialReach(static_cast<int>(v[0]), v[2], m, m);
    const double margin = (keyboardPad ? 0.5 : reach.margin) * appearance;
    // sheet-glass-recipe-uikitcore.md records the sheet's fixed margin, no bleed
    // or outer refraction, and distinct blur inputs.
    const double O[4] = {toward(keyboard || sheet || clear ? 1 : 0.8 * t, 0.4 + 0.4 * t),
                         toward(keyboard ? 1 : sheet || clear ? 0.5 : 0.4 * t, 0.4 + 0.4 * t),
                         toward(keyboard ? 0.32 : 0.5, 1), 1};
    const double bleedHeight = keyboard || sheet ? 0 : sidebar ? 84 : clear ? 0 : 0.35 * m,
                 bleedOpacity = (keyboard || sheet ? 0 : sidebar ? 0.5 : clear ? 0 : (dark ? 0.8 : 0.5) * t) * kept;
    const double shadowRadius = regular(m, [&](double size) {
        return materialReach(static_cast<int>(v[0]), v[2], size, size).shadowRadius * appearance;
    });
    const double innerAmount = regular(innerSize, [](double size) { return std::min(size / 2, 60.0); });
    const double innerHeight = regular(innerSize, [](double size) { return std::min(size / 4, 20.0); });
    const double blurFalloff = regular(m, [](double size) { return std::max(16.0, size / 4); });
    const double blurDistance = regular(m, [](double size) { return std::max(16.0, size / 5); });
    const double bleedBlur = regular(m, [](double size) { return size > 64 ? 0.35 * size : 0.0; });
    const double f = std::floor(1 / scale + 0.5);
    if (matrix[6] != 0 || matrix[7] != 0 || matrix[8] != 1) return UIKitPack::kFlat;
    const double a = matrix[0], b = matrix[1], tx = matrix[2], c = matrix[3], d = matrix[4],
                 ty = matrix[5];
    const double determinant = a * d - b * c;
    if (determinant == 0) return UIKitPack::kNone;
    const double dpr = std::max(0.001, std::min(std::hypot(a, c), std::hypot(b, d)));
    double capture[4] = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (int i = 0; i < 4; i++) {
        const double cx = (i & 1) ? gx + gw + margin : gx - margin;
        const double cy = (i & 2) ? gy + gh + margin : gy - margin;
        const double px = matrix[2] + cx * matrix[0] + cy * matrix[1];
        const double py = matrix[5] + cx * matrix[3] + cy * matrix[4];
        // javascript min and max: a nan corner poisons the bound
        capture[0] = std::isnan(px) || std::isnan(capture[0]) ? NAN : std::min(capture[0], px);
        capture[1] = std::isnan(py) || std::isnan(capture[1]) ? NAN : std::min(capture[1], py);
        capture[2] = std::isnan(px) || std::isnan(capture[2]) ? NAN : std::max(capture[2], px);
        capture[3] = std::isnan(py) || std::isnan(capture[3]) ? NAN : std::max(capture[3], py);
    }
    UIKitFrame frame;
    frame.gx = gx;
    frame.gy = gy;
    frame.gw = gw;
    frame.gh = gh;
    const double X0 = frame.X0 = std::floor(capture[0] / f) * f;
    const double Y0 = frame.Y0 = std::floor(capture[1] / f) * f;
    const double X1 = frame.X1 = std::ceil(capture[2] / f) * f;
    const double Y1 = frame.Y1 = std::ceil(capture[3] / f) * f;
    const int left = frame.left = std::max(0.0, X0), top = frame.top = std::max(0.0, Y0);
    frame.right = std::min(static_cast<double>(surfaceWidth), X1);
    frame.bottom = std::min(static_cast<double>(surfaceHeight), Y1);
    if (frame.right <= left || frame.bottom <= top) return UIKitPack::kNone;
    // the material paints its shadow extent and the layers their outset
    const double extent = frame.extent = std::max({margin, 8 + 3 * shadowRadius, 16.0});
    const double arrowLeft = v[8] < 0 ? v[10] : 0, arrowRight = v[8] > 0 ? v[10] : 0;
    const double arrowTop = v[9] < 0 ? v[10] : 0, arrowBottom = v[9] > 0 ? v[10] : 0;
    frame.painted[0] = std::min(gx - extent, x - 12 - arrowLeft);
    frame.painted[1] = std::min(gy - extent, y - 12 - arrowTop);
    frame.painted[2] = std::max(gx + gw + extent, x + w + 12 + arrowRight);
    frame.painted[3] = std::max(gy + gh + extent, y + h + 12 + arrowBottom);
    // a thumb reads its own capture, never a level's
    const UIKitBackdrop chosen = backdrop(static_cast<const UIKitFrame&>(frame), !thumb);
    if (chosen == UIKitBackdrop::kNone) return UIKitPack::kNone;
    const bool level = chosen == UIKitBackdrop::kLevel;
    const double k = scale * 1.6 * surfaceDpr, px = 1 / dpr;
    const double hx = w / 2, hy = h / 2, r = std::min({v[4], hx, hy});
    std::vector<double> su = {x + hx, y + hy, hx, hy, r, px};
    // top left, top right, bottom right, bottom left
    const bool cornered = !grouped && !v[5] && (v[15] != v[16] || v[16] != v[17] || v[17] != v[18]);
    for (int i = 0; cornered && i < 4; i++) su.push_back(std::min({v[15 + i], hx, hy}));
    if (v[5] && !grouped) {
        const double arrow[] = {v[6] - hx, v[7] - hy, v[8], v[9], v[10], v[11], v[12], v[13]};
        su.insert(su.end(), arrow, arrow + 8);
    }
    if (grouped) {
        const int peers = static_cast<int>(v[53]);
        int own = 0;
        while (own < peers && v[60 + own * 7 + 5] != 0) own++;
        su.insert(su.end(), {static_cast<double>(peers + 1), v[54], static_cast<double>(own)});
        // all members fold the same elements in canonical order.
        for (int i = 0; i < 9; i++) {
            if (i > peers) { su.insert(su.end(), 4, 0); continue; }
            if (i == own) { su.insert(su.end(), {x + hx, y + hy, hx, hy}); continue; }
            const double* member = v + 60 + (i < own ? i : i - 1) * 7;
            su.insert(su.end(), {x + member[0] + member[2] / 2,
                                 y + member[1] + member[3] / 2, member[2] / 2, member[3] / 2});
        }
        for (int i = 0; i < 9; i++) {
            if (i > peers) { su.insert(su.end(), 2, 0); continue; }
            if (i == own) { su.insert(su.end(), {r, 0}); continue; }
            const double* member = v + 60 + (i < own ? i : i - 1) * 7;
            su.insert(su.end(), {std::min({member[4], member[2] / 2, member[3] / 2}), member[6]});
        }
    }
    const bool threeX = surfaceDpr > 2.5;
    const double hlHeight = keyboard ? (keyboardPad ? 0.5 : 8.0 / 15) : sidebar ? 0 : home || threeX ? 1.6 / 3 : 0.5;
    const double dx = X1 - X0, dy = Y1 - Y0, invX = 1 / dx, invY = 1 / dy;
    const double spread = (dock     ? 87.29166666666667
                           : search ? 80
                                    : 80 + 10 * saturate((m - 96) / 96)) *
                          DEG;
    const double cosSpread = std::cos(spread), cosSpread65 = std::cos(spread * 0.65),
                 b15 = 1 / 0.075 - 2;
    const double bx = tx - left, by = ty - top;
    const std::vector<double> material =
        (thumb ? joined({{(a * invX)},
                         {(c * invY)},
                         {(b * invX)},
                         {(d * invY)},
                         {((tx - X0) * invX)},
                         {((ty - Y0) * invY)},
                         su,
                         // native-slider-filter-full: ios 27 held amount and height, both appearances.
                         {(-(sliderThumb ? 11.1 : 11.5) * progress)},
                         {((progress > 0.0) ? (1.0 / ((sliderThumb ? 6.66 : 6.9) * progress)) : 1e30)},
                         {0.0},
                         {1e30},
                         {-(progress)},
                         {0.0},
                         {0.0},
                         {1.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {(-(10.0) * progress)},
                         {0.0},
                         {0.0},
                         {0.0},
                         // the small lens spec blurs the content it lifts off by 6pt unlifted,
                         // falling to none as the lift completes (switch-lens-content-blur-follows-lift-uikitcore.md)
                         {(6.0 * k * std::max(0.0, 1.0 - progress))},
                         {0.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {1e30},
                         {0.0},
                         {progress},
                         {0.0},
                         {0.0},
                         {-(1.0)},
                         {1.0},
                         switchFaceMatrix(progress),
                         {saturate(progress)},
                         {0.0},
                         {1.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {1.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {1.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {0.0},
                         {7.0},
                         {((shadowRadius > 0.0) ? (1.0 / shadowRadius) : 1e30)},
                         {0.0018000000854954123},
                         (sliderThumb ? joined({{0.3375}, {dark ? 0.46544117647058825 : 0.4575},
                                                {0.5625}, {1.0}})
                          : dark ? joined({{0.37840908765792847},
                                         {0.5215908885002136},
                                         {0.4139821529388428},
                                         {1.0}})
                               : joined({{0.38411346077919006},
                                         {0.5158864855766296},
                                         {0.41728079319000244},
                                         {1.0}})),
                         {(8.0 * progress)},
                         {(4.0 * progress)},
                         {3.0},
                         {saturate(((dark ? 0.4 : 0.15) * progress))},
                         {(1.0 - progress)},
                         {1.0},
                         {0.0},
                         {progress},
                         {std::cos(((75.0 + (45.0 * progress)) * DEG))},
                         {((1.0 / (0.4 + (0.1 * progress))) - 2.0)},
                         {(-((2.0 / 3.0)) * progress)},
                         {-(0.3)},
                         {1.0},
                         {0.0},
                         {1.0}})
               : joined(
                     {{(a * invX)},
                      {(c * invY)},
                      {(b * invX)},
                      {(d * invY)},
                      {((tx - X0) * invX)},
                      {((ty - Y0) * invY)},
                      su,
                      {(keyboard ? -60.0 : sidebar ? -(60.0) : dock ? -(60.0)
                             : (search ? (dark ? -(13.2) : -(12.0))
                                       : (clear ? -(std::min({(0.65 * innerSize), 60.0}))
                                                : -(innerAmount * appearance))))},
                      {(1.0 / (keyboard ? 20.0 : sidebar ? 20.0 : dock ? 20.0
                                    : (search ? 6.0
                                              : (clear ? std::min({(0.36 * innerSize), 20.0})
                                                       : std::max(1e-30, innerHeight * appearance)))))},
                      {(keyboard || sheet ? 0.0 : sidebar ? 60.0 : home ? 0.0 : (clear ? (0.2 * m) : blurFalloff * appearance * kept))},
                      {(keyboard || sheet ? 1e30 : sidebar ? 1.0 / 48.0 : home ? 1e30 : (1.0 / (clear ? (0.125 * m) : std::max(1e-30, blurDistance * appearance * kept))))},
                      {-appearance},
                      {0.0},
                      {((keyboard ? 0.0 : sidebar ? 0.0 : home ? 0.20000000298023224 : (clear ? 0.0 : 0.6)) * appearance * kept)},
                      {(O[static_cast<int>(0.0)] * appearance)},
                      {((O[static_cast<int>(0.0)] - O[static_cast<int>(1.0)]) * appearance)},
                      {((O[static_cast<int>(1.0)] - O[static_cast<int>(2.0)]) * appearance)},
                      {((O[static_cast<int>(2.0)] - O[static_cast<int>(3.0)]) * appearance)},
                      {(keyboard ? std::min(-0.5f * static_cast<float>(std::min(std::abs(w), std::abs(h))), -66.67f) : sidebar ? -(120.0) : dock ? -(83.0) : (search ? -(15.0) : (-(innerSize) * appearance * kept / 2.0)))},
                      {keyboard ? -66.669998168945312 : -appearance * kept},
                      {keyboard ? -1.0 : 0.0},
                      {0.0},
                      {((keyboard ? (keyboardPad ? (dark ? 4.0 : 3.5) : (dark ? 2.0 : 1.5)) : clear ? 0.75 : sheet ? 4.0 * t : 5.0) * k * appearance)},
                      {(k * (keyboard || clear ? 0.0 : 8.0) * appearance)},
                      {((keyboard || clear || dark) ? 0.0 : 0.9 * appearance)},
                      {((!keyboard && !(clear) && dark) ? 0.9 * appearance : 0.0)},
                      {(keyboard || clear ? 0.0 : 0.5 * appearance)},
                      {(keyboard || clear ? 0.0 : saturate(appearance))},
                      {(keyboard || sheet ? 0.0 : sidebar ? 84.0 : clear ? 0.0 : (0.35 * m * appearance))},
                      {(bleedHeight * appearance > 0 ? (1.0 / (bleedHeight * appearance)) : 1e30)},
                      {((bleedOpacity > 0.0) ? ((k * (sidebar ? 84.0 : bleedBlur)) * 0.5 * appearance * kept) : 0.0)},
                      {1.0},
                      {0.0},
                      {saturate(bleedOpacity) * appearance},
                      ((!(clear) && dark) ? joined({{-(1.0)}, {1.0}}) : joined({{1.0}, {0.0}})),
                      (keyboard ? (dark ? FACE_KEYBOARD_DARK : FACE_KEYBOARD_LIGHT)
                            : home ? (dark ? FACE_HOME_DARK : FACE_HOME_LIGHT)
                            : (clear ? FACE_CLEAR : (dark ? (flat > 0 ? yccMatrix(1.125, toward(0.125, 0.08), 1.3, 0) : FACE_DARK)
                                   : yccMatrix(1 + 0.03 * appearance + (0.96 - 1.03) * flat, 0.4 * appearance, 1 + 0.2 * appearance, 0.2 * appearance)))),
                      {saturate(appearance)},
                      {(keyboard ? 0.0 : sidebar ? 0.0 : 1.0 - (clear ? 1.0 : (dark ? std::max({0.35, (0.6 - (0.6 * t))}) : 0.94))) * appearance},
                      (keyboard ? (dark ? BLEED_KEYBOARD_DARK : BLEED_KEYBOARD_LIGHT) : sidebar ? BLEED_SIDEBAR : clear ? BLEED_CLEAR : (dark ? BLEED_DARK : yccMatrix(1, 0.9 * appearance, 1 + 0.2 * appearance, 0))),
                      {keyboard ? 0.0 : sidebar ? 1.0 : 0.0},
                      {sidebar ? 0.0 : 8.0},
                      {(shadowRadius * kept > 0 ? (1.0 / (shadowRadius * kept)) : 1e30)},
                      {(keyboard || sidebar || clear ? 0.0 : (0.04 + ((dark ? 0.56 : 0.36) * t)) * appearance * kept)},
                      {0.0},
                      {0.0},
                      {0.0},
                      {((clear ? 0.1 : 0.3) * appearance)},
                      (keyboard || clear ? joined({{0.0}, {0.0}, {0.0}, {0.0}, {0.0}})
                             : joined({{8.0 * appearance}, {4.0 * appearance}, {1.0 + 4.0 * appearance}, {keyboard || sidebar ? 0.0 : 0.06 * appearance * kept}, {1.0}})),
                      {1.0},
                      {0.0},
                      {hlHeight},
                      {std::cos(toward((clear || dark) ? (75.0 * DEG) : 1.850049007113989, 120.0 * DEG))},
                      {1.0 / toward(0.4, 0.5) - 2.0},
                      {sidebar ? -0.5 : -(hlHeight)},
                      {keyboard ? (keyboardPad ? -0.25 : -0.3) : toward((home || threeX) ? -0.3 : -0.25, ((home || threeX) ? -0.3 : -0.25) * 0.75)},
                      {1.0},
                      {keyboard || sidebar ? 0.0 : 1.0},
                      {1.0}}));
    // the keyboard's mounted casdf key light is tilted 25 degrees, including
    // its diffuse band; see keyboard-material.md's native angle control.
    const double keyAngle = keyboard ? 25.0 * DEG : 0.0;
    const std::vector<double> highlightShader =
        (sidebar ? std::vector<double>{} : thumb ? joined({su,
                         {0.0},
                         {-(1.0)},
                         {1.0},
                         {1.0},
                         {(8.0 * progress)},
                         {(8.0 * progress)},
                         {std::cos((80.0 * DEG))},
                         {std::cos((80.0 * DEG))},
                         {std::cos((((80.0 * DEG) * 0.65) * progress))},
                         {std::cos((((80.0 * DEG) * 0.65) * progress))},
                         {0.0},
                         {((progress > 0.0) ? ((1.0 / (0.075 * progress)) - 2.0) : 1e30)},
                         {0.0},
                         {((progress > 0.0) ? ((1.0 / (0.075 * progress)) - 2.0) : 1e30)},
                         {0.75}})
               : joined({su,
                         {std::sin(keyAngle)},
                         {-std::cos(keyAngle)},
                         {1.0},
                         {1.0},
                         {8.0},
                         {8.0},
                         {cosSpread},
                         {cosSpread},
                         {cosSpread65},
                         {cosSpread65},
                         {0.0},
                         {b15},
                         {0.0},
                         {b15},
                         {0.75}}));
    const std::vector<double> outerWarp = (thumb ? joined({su,
                                                           {(d / determinant)},
                                                           {(-(c) / determinant)},
                                                           {(-(b) / determinant)},
                                                           {(a / determinant)},
                                                           {(((b * by) - (d * bx)) / determinant)},
                                                           {(((c * bx) - (a * by)) / determinant)},
                                                           {a},
                                                           {c},
                                                           {b},
                                                           {d},
                                                           {bx},
                                                           {by},
                                                           {36.0},
                                                           {1.0},
                                                           {0.0},
                                                           {0.0},
                                                           {1.0},
                                                           {0.0},
                                                           {0.5},
                                                           // native-controls-filter: slider 0 held, switch 9 held.
                                                           {sliderThumb ? std::min(0.0, 50.0 * (1.0 - progress))
                                                                        : 50.0 - 41.0 * progress}})
                                                 : joined({}));
    // the tint group is a separate sdf gradient and vibrant matrix, composited between
    // glassBackground and the key-fill highlight. v[23..34] hold the matrix's red, green and
    // blue rows, each three coefficients and a bias, and v[52] its alpha
    const bool tinted = v[52] > 0 && appearance > 0;
    const std::vector<double> tintShader = tinted
            ? joined({su, {dark ? 0.0 : -0.5333333333333333}})
            : std::vector<double>{};
    const std::vector<double> tintBlend = tinted
            ? std::vector<double>{v[23], v[27], v[31], v[24], v[28], v[32], v[25], v[29], v[33],
                                  v[26], v[30], v[34], 0, 0, 0, v[52] * appearance, 0, 1.2}
            : std::vector<double>{};
    // the capture origin in the backdrop: a level's base spans the surface
    const double header[] = {X0 - (level ? 0 : left),
                             Y0 - (level ? 0 : top),
                             f,
                             std::sqrt(std::max(0.0, std::min(2 - 4 * scale, 1.0))),
                             dx / f,
                             dy / f,
                             gx - extent,
                             gy - extent,
                             gw + 2 * extent,
                             gh + 2 * extent,
                             gx - 12 - arrowLeft,
                             gy - 12 - arrowTop,
                             gw + 24 + arrowLeft + arrowRight,
                             gh + 24 + arrowTop + arrowBottom,
                             tinted ? 1.0 : 0.0,
                             static_cast<double>(material.size()),
                             static_cast<double>(tintShader.size()),
                             static_cast<double>(tintBlend.size()),
                             static_cast<double>(highlightShader.size()),
                             sidebar ? 0.0 : 18.0,
                             static_cast<double>(outerWarp.size())};
    std::copy(header, header + 21, input);
    std::vector<double> vibrant = keyboard ? VIBRANT_KEYBOARD : sidebar ? std::vector<double>{} : thumb   ? VIBRANT_DARK
                                  : home  ? (dark ? VIBRANT_HOME_DARK : VIBRANT_HOME_LIGHT)
                                  : clear ? VIBRANT_CLEAR
                                          : VIBRANT_DARK;
    if (thumb) {
        vibrant[15] = saturate(progress);
        vibrant[16] = 0;
    }
    for (int i = 12; i <= 16 && !vibrant.empty(); i++) vibrant[i] *= appearance * kept;
    // _UIFlexInteraction.BigGlow over a held platter, measured on the mounted
    // ios 27 phone tab bar in both appearances: rgb unclamped before blending,
    // destination alpha kept
    static const std::vector<double> VIBRANT_INTERACTION_GLOW = {
            1.1575, -0.0425, -0.0426, -0.1431, 1.057, -0.143, -0.0144, -0.0145, 1.1856,
            0.05,   0.05,    0.05,    0,       0,     0,     1,      0,       0};
    const std::vector<double> glowShader =
            v[49] > 0 ? joined({su, {(49.0 / 58.0) * saturate(v[49])}}) : std::vector<double>{};
    const auto packed = joined({material, tintShader, tintBlend, highlightShader, vibrant, {thumb ? 1.0 : 0.0}, outerWarp,
                                glowShader,
                                glowShader.empty() ? std::vector<double>{}
                                                   : VIBRANT_INTERACTION_GLOW});
    if (packed.size() > kInShapeCorners - kInValues)
        peach_fatal("glass material uniforms exceed their input capacity");
    std::copy(packed.begin(), packed.end(), input + kInValues);
    input[kInShapeCorners] = cornered ? 1 : 0;
    input[kInFieldGaussian] = v[116];
    input[kInGrouped] = grouped ? (v[117] != 0 ? 2 : 1) : 0;
    input[kInGlowCount] = static_cast<double>(glowShader.size());
    input[kInShapeArrow] = v[5];
    // the sheet's presentation translates its glass with a fixed capture density.
    input[kInMotionSlot] = sheet ? -1 : v[40];
    return UIKitPack::kPacked;
}

}  // namespace peach_glass_input

#endif  // PEACH_COMPOSITE_GLASS_PACK_H_
