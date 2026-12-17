import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class ALMXGlyphEntry extends SDKHandle{get GlyphIndexOffset(){return $callSDK0(0x66d3c6e64352c,this,[])}set GlyphIndexOffset(value){$callSDK0(0x8d96786897712,this,[value])}get HorizontalAdvance(){return $callSDK0(0x8362f8bed9f2d,this,[])}set HorizontalAdvance(value){$callSDK0(0xa1f1f719716c5,this,[value])}get VerticalAdvance(){return $callSDK0(0x70100e0b3946c,this,[])}set VerticalAdvance(value){$callSDK0(0xcd5880b95035a,this,[value])}get XOffsetToHOrigin(){return $callSDK0(0xec1e701bc2981,this,[])}set XOffsetToHOrigin(value){$callSDK0(0xc0b315163e26c,this,[value])}get YOffsetToVOrigin(){return $callSDK0(0xe2a1e96bc895e,this,[])}set YOffsetToVOrigin(value){$callSDK0(0xf787f6e15222c,this,[value])}static initGlyphIndexOffsetHorizontalAdvanceXOffsetToHOriginVerticalAdvanceYOffsetToVOrigin(GlyphIndexOffset,HorizontalAdvance,XOffsetToHOrigin,VerticalAdvance,YOffsetToVOrigin){return $callSDK0(345423017796971,void 0,[GlyphIndexOffset,HorizontalAdvance,XOffsetToHOrigin,VerticalAdvance,YOffsetToVOrigin])}static init(){return $callSDK0(0xa1f59469cb905,void 0,[])}}
class ALMXHeader extends SDKHandle{get FirstGlyph(){return $callSDK0(0xc053f760f7f35,this,[])}set FirstGlyph(value){$callSDK0(0x43b09e5103dd1,this,[value])}get Flags(){return $callSDK0(0xf7580987bbdc6,this,[])}set Flags(value){$callSDK0(0xecdbcfd7fe529,this,[value])}get LastGlyph(){return $callSDK0(0x94950b52dbbdb,this,[])}set LastGlyph(value){$callSDK0(0x8a12e490408b7,this,[value])}get NMasters(){return $callSDK0(0xd9f2961946c3b,this,[])}set NMasters(value){$callSDK0(0xaa6dcb723747c,this,[value])}get Version(){return $callSDK0(0xc6c563d46d1b6,this,[])}set Version(value){$callSDK0(0x5a4c50343cc9a,this,[value])}get lookup(){return $callSDK0(0xcf5f60915e129,this,[])}set lookup(value){$callSDK0(981410808915994,this,[value])}static init(){return $callSDK0(0x988cdf7f44c1f,void 0,[])}}
class AnchorPoint extends SDKHandle{get x(){return $callSDK0(0xe472bf0eefde6,this,[])}set x(value){$callSDK0(376152184450378,this,[value])}get y(){return $callSDK0(0x38ff6130d6b22,this,[])}set y(value){$callSDK0(0x5c35027320b61,this,[value])}static initXY(x,y){return $callSDK0(564141406441753,void 0,[x,y])}static init(){return $callSDK0(483420186671202,void 0,[])}}
class AnchorPointTable extends SDKHandle{get nPoints(){return $callSDK0(0xaa534e715b561,this,[])}set nPoints(value){$callSDK0(0x404c3e891d738,this,[value])}get points(){return $callSDK0(0x8b755d7daac6a,this,[])}set points(value){$callSDK0(0x6bbb4771b0e8,this,[value])}static initNPointsPoints(nPoints,points){return $callSDK0(0xe9fff53268530,void 0,[nPoints,points])}static init(){return $callSDK0(0xe1b210de3de5a,void 0,[])}}
class AnkrTable extends SDKHandle{get anchorPointTableOffset(){return $callSDK0(678334926129467,this,[])}set anchorPointTableOffset(value){$callSDK0(0xa8761d492854e,this,[value])}get flags(){return $callSDK0(0xcb6c933223163,this,[])}set flags(value){$callSDK0(0xab5a6e1efd595,this,[value])}get lookupTableOffset(){return $callSDK0(0x7e107f16c6a30,this,[])}set lookupTableOffset(value){$callSDK0(0x42a3548d80bc6,this,[value])}get version(){return $callSDK0(0x90e7c225312f1,this,[])}set version(value){$callSDK0(0xf6eee3726b360,this,[value])}static initVersionFlagsLookupTableOffsetAnchorPointTableOffset(version,flags,lookupTableOffset,anchorPointTableOffset){return $callSDK0(0x99351cc5dffe1,void 0,[version,flags,lookupTableOffset,anchorPointTableOffset])}static init(){return $callSDK0(0x7b148e9c9e7cc,void 0,[])}}
class AttributedString_AdaptiveImageGlyph extends SDKHandle{}
class AttributedString_LineHeight extends SDKHandle{}
class AttributeScopes_CoreTextAttributes extends SDKHandle{}
class AttributeScopes_CoreTextAttributes_LineHeightAttribute extends SDKHandle{}
class AttributeScopes_CoreTextAttributes_TextAlignmentAttribute extends SDKHandle{}
class BslnFormat0Part extends SDKHandle{get deltas(){return $callSDK0(471418890987111,this,[])}set deltas(value){$callSDK0(0x982f0c0f57151,this,[value])}static initDeltas(deltas){return $callSDK0(572316871508116,void 0,[deltas])}static init(){return $callSDK0(0xf80726b561f65,void 0,[])}}
class BslnFormat1Part extends SDKHandle{get deltas(){return $callSDK0(0x4cb31e7a33afd,this,[])}set deltas(value){$callSDK0(42320008344872,this,[value])}get mappingData(){return $callSDK0(0xe3817b8b3509d,this,[])}set mappingData(value){$callSDK0(0xd50ed77a22420,this,[value])}static initDeltasMappingData(deltas,mappingData){return $callSDK0(0xc8919bccd415,void 0,[deltas,mappingData])}static init(){return $callSDK0(0xa51a6cf4c4015,void 0,[])}}
class BslnFormat2Part extends SDKHandle{get ctlPoints(){return $callSDK0(0xc1caa77a412c0,this,[])}set ctlPoints(value){$callSDK0(0x9ae66d85a0353,this,[value])}get stdGlyph(){return $callSDK0(786007495322756,this,[])}set stdGlyph(value){$callSDK0(0xe3d8c7c86f75c,this,[value])}static initStdGlyphCtlPoints(stdGlyph,ctlPoints){return $callSDK0(0xaaa04c37d06ce,void 0,[stdGlyph,ctlPoints])}static init(){return $callSDK0(501283182033337,void 0,[])}}
class BslnFormat3Part extends SDKHandle{get ctlPoints(){return $callSDK0(0xf7230496a2e63,this,[])}set ctlPoints(value){$callSDK0(0x417006b0badf5,this,[value])}get mappingData(){return $callSDK0(0x5a75954a3cd01,this,[])}set mappingData(value){$callSDK0(832247738467051,this,[value])}get stdGlyph(){return $callSDK0(0x5b29f6d355634,this,[])}set stdGlyph(value){$callSDK0(0x454d582aafefd,this,[value])}static initStdGlyphCtlPointsMappingData(stdGlyph,ctlPoints,mappingData){return $callSDK0(0x51df1725cd69a,void 0,[stdGlyph,ctlPoints,mappingData])}static init(){return $callSDK0(0xaeef4f19d7efc,void 0,[])}}
class BslnFormatUnion extends SDKHandle{get fmt0Part(){return $callSDK0(0x7703b53ba668,this,[])}set fmt0Part(value){$callSDK0(0xf6bba84bc9728,this,[value])}get fmt1Part(){return $callSDK0(0x7f35569e09932,this,[])}set fmt1Part(value){$callSDK0(0xd24f723dd4734,this,[value])}get fmt2Part(){return $callSDK0(0xa4df71ca4e77d,this,[])}set fmt2Part(value){$callSDK0(0x6f6c6a053c45c,this,[value])}get fmt3Part(){return $callSDK0(0x6045a01549fe1,this,[])}set fmt3Part(value){$callSDK0(0x9e0119d160bea,this,[value])}static initFmt0Part(fmt0Part){return $callSDK0(0x8cad433a57872,void 0,[fmt0Part])}static initFmt1Part(fmt1Part){return $callSDK0(0x7116006e41c1b,void 0,[fmt1Part])}static initFmt2Part(fmt2Part){return $callSDK0(0xd91a7db81e31e,void 0,[fmt2Part])}static initFmt3Part(fmt3Part){return $callSDK0(0x95ea39c88161,void 0,[fmt3Part])}static init(){return $callSDK0(0xf99761351926,void 0,[])}}
class BslnTable extends SDKHandle{get defaultBaseline(){return $callSDK0(0x72dc8f33d6bf0,this,[])}set defaultBaseline(value){$callSDK0(0x624f2b27067f6,this,[value])}get format(){return $callSDK0(0xcf4616ff9968d,this,[])}set format(value){$callSDK0(0xde26dc5f4c6aa,this,[value])}get parts(){return $callSDK0(0xc61c75f1d695c,this,[])}set parts(value){$callSDK0(0xdd845433adaae,this,[value])}get version(){return $callSDK0(0xe8d5d54e542fa,this,[])}set version(value){$callSDK0(0x4ab579092366f,this,[value])}static init(){return $callSDK0(0x4e8b20b7f01fb,void 0,[])}}
const CTCharacterCollection={get kCTAdobeCNS1CharacterCollection(){return $callSDK0(80517551172331,void 0,[])},get kCTAdobeGB1CharacterCollection(){return $callSDK0(0xf4050f7c2115f,void 0,[])},get kCTAdobeJapan1CharacterCollection(){return $callSDK0(0xbdebb4e2e9349,void 0,[])},get kCTAdobeJapan2CharacterCollection(){return $callSDK0(598867541535336,void 0,[])},get kCTAdobeKorea1CharacterCollection(){return $callSDK0(0xfafc8ac8b2487,void 0,[])},get kCTIdentityMappingCharacterCollection(){return $callSDK0(0x44fbac6be44ce,void 0,[])},init(rawValue){return $callSDK0(0x9fd6adf540ec8,void 0,[rawValue])}};
class CTFont extends SDKHandle{static initFontStringRange(currentFont,string,range){return $callSDK0(0x5e6c5c792a5e1,void 0,[currentFont,string,range])}static initFontStringRangeLanguage(currentFont,string,range,language){return $callSDK0(0xb69b5ec5e99a0,void 0,[currentFont,string,range,language])}static initSize(uiType,size){return $callSDK0(0x38e6daa541441,void 0,[uiType,size])}static initSizeLanguage(uiType,size,language){return $callSDK0(0xc73512f8e5bca,void 0,[uiType,size,language])}static initSize18249(descriptor,size){return $callSDK0(0x76592d5a0f654,void 0,[descriptor,size])}static initTransform(descriptor,matrix){return $callSDK0(0x8090c007e7d02,void 0,[descriptor,matrix])}static initSize91390(name,size){return $callSDK0(0xb611c0695fc8f,void 0,[name,size])}static initTransform95962(name,matrix){return $callSDK0(783271909267078,void 0,[name,matrix])}}
class CTFontCollection extends SDKHandle{}
const CTFontCollectionCopyOptions={get standardSort(){return $callSDK0(0x7e25294553942,void 0,[])},get unique(){return $callSDK0(925782730673705,void 0,[])},init(rawValue){return $callSDK0(0xa5a5e72fc79d8,void 0,[rawValue])}};
const CTFontDescriptorMatchingState={init(rawValue){return $callSDK0(585368353833915,void 0,[rawValue])}};
const CTFontFormat={init(rawValue){return $callSDK0(0xd692fbc4733bd,void 0,[rawValue])}};
const CTFontManagerAutoActivationSetting={init(rawValue){return $callSDK0(0x68295cfd0e4b6,void 0,[rawValue])}};
const CTFontManagerScope={get user(){return $callSDK0(591674963039804,void 0,[])},init(rawValue){return $callSDK0(0xce853aef8cd78,void 0,[rawValue])}};
const CTFontOptions={get preferSystemFont(){return $callSDK0(0x3b06d4c4f0836,void 0,[])},get preventAutoActivation(){return $callSDK0(716073628546883,void 0,[])},get preventAutoDownload(){return $callSDK0(0xa085a335da82a,void 0,[])},init(rawValue){return $callSDK0(0x529e6790ea08e,void 0,[rawValue])}};
const CTFontOrientation={get kCTFontDefaultOrientation(){return $callSDK0(0x961545ec55b83,void 0,[])},get kCTFontHorizontalOrientation(){return $callSDK0(590703887145847,void 0,[])},get kCTFontVerticalOrientation(){return $callSDK0(0xf8150d328a531,void 0,[])},init(rawValue){return $callSDK0(0x5b6a36d6997d0,void 0,[rawValue])}};
const CTFontStylisticClass={get clarendonSerifsClass(){return $callSDK0(0xa05ea9a191071,void 0,[])},get classClarendonSerifs(){return $callSDK0(0x5e7de610c5de,void 0,[])},get classFreeformSerifs(){return $callSDK0(0xe61d8c0f30b4b,void 0,[])},get classModernSerifs(){return $callSDK0(871136268040767,void 0,[])},get classOldStyleSerifs(){return $callSDK0(0x6b597c80126ce,void 0,[])},get classOrnamentals(){return $callSDK0(0xf59ff09405628,void 0,[])},get classSansSerif(){return $callSDK0(0xfef65c20a9c89,void 0,[])},get classScripts(){return $callSDK0(0x6bcf7560ee8ad,void 0,[])},get classSlabSerifs(){return $callSDK0(0xb5d568437de50,void 0,[])},get classSymbolic(){return $callSDK0(0x5d7c96be209a1,void 0,[])},get classTransitionalSerifs(){return $callSDK0(0xf1f178dc17586,void 0,[])},get freeformSerifsClass(){return $callSDK0(0xab8299a08c07b,void 0,[])},get modernSerifsClass(){return $callSDK0(575245469481555,void 0,[])},get oldStyleSerifsClass(){return $callSDK0(0xba3bf86fbf1d1,void 0,[])},get ornamentalsClass(){return $callSDK0(0x73cf2dfa189a5,void 0,[])},get sansSerifClass(){return $callSDK0(0x3b3e6ebc3479c,void 0,[])},get scriptsClass(){return $callSDK0(0x5c999aaf4c362,void 0,[])},get slabSerifsClass(){return $callSDK0(683279668649738,void 0,[])},get symbolicClass(){return $callSDK0(0xc71d02d347c50,void 0,[])},get transitionalSerifsClass(){return $callSDK0(0x595d5a959dd16,void 0,[])},init(rawValue){return $callSDK0(0x5944642fd17bb,void 0,[rawValue])}};
const CTFontSymbolicTraits={get boldTrait(){return $callSDK0(0xd324edf089d47,void 0,[])},get classMaskTrait(){return $callSDK0(0x8fe1d8ddf90e5,void 0,[])},get colorGlyphsTrait(){return $callSDK0(0xf46945cd90741,void 0,[])},get compositeTrait(){return $callSDK0(714203625637879,void 0,[])},get condensedTrait(){return $callSDK0(23189749782364,void 0,[])},get expandedTrait(){return $callSDK0(0xc8a4aaa3a13b5,void 0,[])},get italicTrait(){return $callSDK0(0x5f4ce1550e802,void 0,[])},get monoSpaceTrait(){return $callSDK0(942538664125866,void 0,[])},get traitBold(){return $callSDK0(0xa721a094048f9,void 0,[])},get traitClassMask(){return $callSDK0(0xbb2b3ceb6668f,void 0,[])},get traitColorGlyphs(){return $callSDK0(0xbdb15e1463bcd,void 0,[])},get traitComposite(){return $callSDK0(0x8fb4636cabb49,void 0,[])},get traitCondensed(){return $callSDK0(0xa2cf105412729,void 0,[])},get traitExpanded(){return $callSDK0(0x5db53116940e1,void 0,[])},get traitItalic(){return $callSDK0(0x8cfdf08b60da8,void 0,[])},get traitMonoSpace(){return $callSDK0(0x4da32b4394a4c,void 0,[])},get traitUIOptimized(){return $callSDK0(0x4c1a3169ebecc,void 0,[])},get traitVertical(){return $callSDK0(0x824e58e9fcbdc,void 0,[])},get uiOptimizedTrait(){return $callSDK0(509437390727611,void 0,[])},get verticalTrait(){return $callSDK0(0xb322cec188fd3,void 0,[])},init(rawValue){return $callSDK0(0xef45648c5d5fe,void 0,[rawValue])}};
const CTFontTableOptions={init(rawValue){return $callSDK0(0xb3002866ed542,void 0,[rawValue])}};
const CTFontUIFontType={get kCTFontAlertHeaderFontType(){return $callSDK0(0x9f7230086aa0e,void 0,[])},get kCTFontApplicationFontType(){return $callSDK0(0xba1d43bb24abd,void 0,[])},get kCTFontControlContentFontType(){return $callSDK0(348595886497510,void 0,[])},get kCTFontEmphasizedSystemDetailFontType(){return $callSDK0(0x97c9b913b1966,void 0,[])},get kCTFontEmphasizedSystemFontType(){return $callSDK0(0xd1fd59d7c9a47,void 0,[])},get kCTFontLabelFontType(){return $callSDK0(420161026072983,void 0,[])},get kCTFontMenuItemCmdKeyFontType(){return $callSDK0(0xa84447f63e6c4,void 0,[])},get kCTFontMenuItemFontType(){return $callSDK0(0x6f6dc9e7da9b6,void 0,[])},get kCTFontMenuItemMarkFontType(){return $callSDK0(0x928cbc3feb601,void 0,[])},get kCTFontMenuTitleFontType(){return $callSDK0(0x92fdfa4668297,void 0,[])},get kCTFontMessageFontType(){return $callSDK0(562242265096957,void 0,[])},get kCTFontMiniEmphasizedSystemFontType(){return $callSDK0(0xb7a233bea9d5f,void 0,[])},get kCTFontMiniSystemFontType(){return $callSDK0(0xf7c4314bac571,void 0,[])},get kCTFontNoFontType(){return $callSDK0(0x935986f46afb0,void 0,[])},get kCTFontPaletteFontType(){return $callSDK0(0x4ad85c7bdadb2,void 0,[])},get kCTFontPushButtonFontType(){return $callSDK0(0x840e06adcdf93,void 0,[])},get kCTFontSmallEmphasizedSystemFontType(){return $callSDK0(0x840a134c2d25f,void 0,[])},get kCTFontSmallSystemFontType(){return $callSDK0(0x599d4c1e4795d,void 0,[])},get kCTFontSmallToolbarFontType(){return $callSDK0(592954858871787,void 0,[])},get kCTFontSystemDetailFontType(){return $callSDK0(0xb3b41fb765206,void 0,[])},get kCTFontSystemFontType(){return $callSDK0(0x980ea9af7c4fa,void 0,[])},get kCTFontToolTipFontType(){return $callSDK0(0xd1d07bec29080,void 0,[])},get kCTFontToolbarFontType(){return $callSDK0(0xf9ee7467b3b80,void 0,[])},get kCTFontUserFixedPitchFontType(){return $callSDK0(0xa557fccde9a10,void 0,[])},get kCTFontUserFontType(){return $callSDK0(0x9599470363e24,void 0,[])},get kCTFontUtilityWindowTitleFontType(){return $callSDK0(0x7ed7af145689d,void 0,[])},get kCTFontViewsFontType(){return $callSDK0(0x79d37c0fcb1d5,void 0,[])},get kCTFontWindowTitleFontType(){return $callSDK0(0xfe662ba6167ce,void 0,[])},init(rawValue){return $callSDK0(0x53559fb3a1249,void 0,[rawValue])}};
class CTFrame extends SDKHandle{}
const CTFramePathFillRule={init(rawValue){return $callSDK0(0x8ebab17866e41,void 0,[rawValue])}};
const CTFrameProgression={init(rawValue){return $callSDK0(0x472a6521a1417,void 0,[rawValue])}};
class CTFramesetter extends SDKHandle{}
class CTGlyphInfo extends SDKHandle{}
class CTLine extends SDKHandle{}
const CTLineBoundsOptions={get excludeTypographicLeading(){return $callSDK0(0xd9d2dc1afa30b,void 0,[])},get excludeTypographicShifts(){return $callSDK0(472640513371445,void 0,[])},get includeLanguageExtents(){return $callSDK0(551264301304053,void 0,[])},get useGlyphPathBounds(){return $callSDK0(0x77e19f14071d1,void 0,[])},get useHangingPunctuation(){return $callSDK0(0xbc587414b28b9,void 0,[])},get useOpticalBounds(){return $callSDK0(0xc9e517b63cf75,void 0,[])},init(rawValue){return $callSDK0(0xab5182d11b8dd,void 0,[rawValue])}};
const CTLineBreakMode={init(rawValue){return $callSDK0(0xe07ba63802f8d,void 0,[rawValue])}};
const CTLineTruncationType={init(rawValue){return $callSDK0(0x72c582f5e4fff,void 0,[rawValue])}};
class CTMutableFontCollection extends CTFontCollection{}
class CTParagraphStyle extends SDKHandle{}
class CTParagraphStyleSetting extends SDKHandle{get spec(){return $callSDK0(0xda57bad2ea472,this,[])}set spec(value){$callSDK0(0xdc53502b8c2e1,this,[value])}get value(){return $callSDK0(0x5ea16216299a0,this,[])}set value(value){$callSDK0(0xed3d0e5a235f2,this,[value])}get valueSize(){return $callSDK0(0x97a790f2bb699,this,[])}set valueSize(value){$callSDK0(0x3d45321a64e2d,this,[value])}static init(spec,valueSize,value){return $callSDK0(0x5e34f43b7c658,void 0,[spec,valueSize,value])}}
const CTParagraphStyleSpecifier={init(rawValue){return $callSDK0(0x6388faf1aaf80,void 0,[rawValue])}};
const CTRubyAlignment={init(rawValue){return $callSDK0(0x4ab59b306df73,void 0,[rawValue])}};
class CTRubyAnnotation extends SDKHandle{}
const CTRubyOverhang={init(rawValue){return $callSDK0(0xc3d3f4ef1989e,void 0,[rawValue])}};
const CTRubyPosition={init(rawValue){return $callSDK0(0x7c0cc14710e4,void 0,[rawValue])}};
class CTRun extends SDKHandle{}
class CTRunDelegate extends SDKHandle{}
class CTRunDelegateCallbacks extends SDKHandle{get dealloc(){return $callSDK0(0x48146777f972f,this,[])}get getAscent(){return $callSDK0(0x4fc1d70b642f9,this,[])}get getDescent(){return $callSDK0(0xc88e459a0d66,this,[])}get getWidth(){return $callSDK0(0x5f1052900a9cf,this,[])}get version(){return $callSDK0(0x7ef23cb6d4f27,this,[])}set version(value){$callSDK0(0x3f3fc1d812f85,this,[value])}}
const CTRunStatus={get hasNonIdentityMatrix(){return $callSDK0(0x6d219d3d50834,void 0,[])},get nonMonotonic(){return $callSDK0(0xd017b3297b4fc,void 0,[])},get rightToLeft(){return $callSDK0(0xe9d0ebeef1b9f,void 0,[])},init(rawValue){return $callSDK0(0xbd8337f584df1,void 0,[rawValue])}};
const CTTextAlignment={get kCTCenterTextAlignment(){return $callSDK0(0x613f4ac589c55,void 0,[])},get kCTJustifiedTextAlignment(){return $callSDK0(631399307307460,void 0,[])},get kCTLeftTextAlignment(){return $callSDK0(31348604372004,void 0,[])},get kCTNaturalTextAlignment(){return $callSDK0(0x85ee6ed588fa9,void 0,[])},get kCTRightTextAlignment(){return $callSDK0(0x852371e144b3f,void 0,[])},init(rawValue){return $callSDK0(0xc70a747fa4aa6,void 0,[rawValue])}};
class CTTextTab extends SDKHandle{}
class CTTypesetter extends SDKHandle{}
const CTUnderlineStyle={get double(){return $callSDK0(0xbd143113c7da6,void 0,[])},get single(){return $callSDK0(0x63508d1774892,void 0,[])},get thick(){return $callSDK0(0x7d22713f008b9,void 0,[])},init(rawValue){return $callSDK0(0xf91045457d7c6,void 0,[rawValue])}};
const CTUnderlineStyleModifiers={get patternDash(){return $callSDK0(427695106427687,void 0,[])},get patternDashDot(){return $callSDK0(873560959928979,void 0,[])},get patternDashDotDot(){return $callSDK0(0x3df5af1906529,void 0,[])},get patternDot(){return $callSDK0(0xc9b20ae994a16,void 0,[])},get patternSolid(){return $callSDK0(0x4c6b52e67bc23,void 0,[])},init(rawValue){return $callSDK0(0x5c1912f8c6c98,void 0,[rawValue])}};
const CTWritingDirection={init(rawValue){return $callSDK0(966167807789127,void 0,[rawValue])}};
class FontVariation extends SDKHandle{get name(){return $callSDK0(0x61b1e9f2f73b5,this,[])}set name(value){$callSDK0(0xb6da8d1c833,this,[value])}get value(){return $callSDK0(0x9a75970324642,this,[])}set value(value){$callSDK0(725211979341958,this,[value])}static init(){return $callSDK0(0x7dd6249f96249,void 0,[])}}
class JustDirectionTable extends SDKHandle{get justClass(){return $callSDK0(772597107481331,this,[])}set justClass(value){$callSDK0(0xe6e599103d2d9,this,[value])}get lookup(){return $callSDK0(0xdb9a7244e633d,this,[])}set lookup(value){$callSDK0(0xd4ca7e291dbd3,this,[value])}get postcomp(){return $callSDK0(0x942de928ea9c2,this,[])}set postcomp(value){$callSDK0(0xe7d272ea5d58e,this,[value])}get widthDeltaClusters(){return $callSDK0(0x430a5c651a50e,this,[])}set widthDeltaClusters(value){$callSDK0(586285073518447,this,[value])}static initJustClassWidthDeltaClustersPostcompLookup(justClass,widthDeltaClusters,postcomp,lookup){return $callSDK0(0xb612d710a84be,void 0,[justClass,widthDeltaClusters,postcomp,lookup])}static init(){return $callSDK0(0xdeee6ed92e4ec,void 0,[])}}
class JustPCAction extends SDKHandle{get actionCount(){return $callSDK0(0x4ed29ffdeaa20,this,[])}set actionCount(value){$callSDK0(0xd8cab159adb42,this,[value])}get actions(){return $callSDK0(0x5bbdae3983ded,this,[])}set actions(value){$callSDK0(0xc8dce8f98310,this,[value])}static initActionCountActions(actionCount,actions){return $callSDK0(315365892696901,void 0,[actionCount,actions])}static init(){return $callSDK0(0x3d8cb921c2ca1,void 0,[])}}
class JustPCActionSubrecord extends SDKHandle{get data(){return $callSDK0(0x688e9d6536004,this,[])}set data(value){$callSDK0(0x3a1d04e18ea93,this,[value])}get length(){return $callSDK0(0xfcff69802e2e9,this,[])}set length(value){$callSDK0(0x94b6d3cffeba8,this,[value])}get theClass(){return $callSDK0(346586141390770,this,[])}set theClass(value){$callSDK0(0xd4da0a562056,this,[value])}get theType(){return $callSDK0(0xb57fa0ce1f330,this,[])}set theType(value){$callSDK0(901506957678602,this,[value])}static initTheClassTheTypeLengthData(theClass,theType,length,data){return $callSDK0(668526979548996,void 0,[theClass,theType,length,data])}static init(){return $callSDK0(814704880384484,void 0,[])}}
class JustPCConditionalAddAction extends SDKHandle{get addGlyph(){return $callSDK0(0xc6204400a39f2,this,[])}set addGlyph(value){$callSDK0(0xf832e4a438057,this,[value])}get substGlyph(){return $callSDK0(0x75807d01d78ec,this,[])}set substGlyph(value){$callSDK0(294057332876337,this,[value])}get substThreshold(){return $callSDK0(0x5e7b84a2d3a6d,this,[])}set substThreshold(value){$callSDK0(0xb8ac3a11c82fb,this,[value])}static init(){return $callSDK0(817963486419944,void 0,[])}}
class JustPCDecompositionAction extends SDKHandle{get count(){return $callSDK0(0x7852e588ee9a0,this,[])}set count(value){$callSDK0(57581372666189,this,[value])}get glyphs(){return $callSDK0(602352743924074,this,[])}set glyphs(value){$callSDK0(0x875601730e2b1,this,[value])}get lowerLimit(){return $callSDK0(753028646981489,this,[])}set lowerLimit(value){$callSDK0(0x8a957831c8e33,this,[value])}get order(){return $callSDK0(0x7a33b4b4ec83a,this,[])}set order(value){$callSDK0(0xb9a77bcfce211,this,[value])}get upperLimit(){return $callSDK0(0xaf9f0557a0df0,this,[])}set upperLimit(value){$callSDK0(0x41cca348cebeb,this,[value])}static init(){return $callSDK0(0xb4383b898af27,void 0,[])}}
class JustPCDuctilityAction extends SDKHandle{get ductilityAxis(){return $callSDK0(0xce0d440dc9f2c,this,[])}set ductilityAxis(value){$callSDK0(977460327295274,this,[value])}get maximumLimit(){return $callSDK0(0x811b2774fd3e5,this,[])}set maximumLimit(value){$callSDK0(514698383748667,this,[value])}get minimumLimit(){return $callSDK0(0xbd9dbecbd2fb,this,[])}set minimumLimit(value){$callSDK0(0x814e9d8952b4b,this,[value])}get noStretchValue(){return $callSDK0(0x3a027fd6e2310,this,[])}set noStretchValue(value){$callSDK0(0x8e89a42ade50b,this,[value])}static init(){return $callSDK0(702724667507387,void 0,[])}}
class JustPCGlyphRepeatAddAction extends SDKHandle{get flags(){return $callSDK0(0x7b29698deef17,this,[])}set flags(value){$callSDK0(0xd120fbb7c33c,this,[value])}get glyph(){return $callSDK0(0xd9f97615b21d7,this,[])}set glyph(value){$callSDK0(0x8128be5dfb01d,this,[value])}static initFlagsGlyph(flags,glyph){return $callSDK0(0x9ccdca6bba1b1,void 0,[flags,glyph])}static init(){return $callSDK0(0xf0a1ac8177573,void 0,[])}}
class JustPostcompTable extends SDKHandle{get lookupTable(){return $callSDK0(0x88a7954d90db6,this,[])}set lookupTable(value){$callSDK0(0x6135848de50af,this,[value])}static initLookupTable(lookupTable){return $callSDK0(0xc1a3ce25b45,void 0,[lookupTable])}static init(){return $callSDK0(0xcb3e457d94f5,void 0,[])}}
class JustTable extends SDKHandle{get format(){return $callSDK0(0xfb2633d36ecdb,this,[])}set format(value){$callSDK0(0x69efecda489dc,this,[value])}get horizHeaderOffset(){return $callSDK0(0xb19da8450b75,this,[])}set horizHeaderOffset(value){$callSDK0(0x72653fc992841,this,[value])}get version(){return $callSDK0(634125377531805,this,[])}set version(value){$callSDK0(896125323861759,this,[value])}get vertHeaderOffset(){return $callSDK0(0x997289667965,this,[])}set vertHeaderOffset(value){$callSDK0(0x53dc689b75e53,this,[value])}static init(){return $callSDK0(0xd2aa35a0c762,void 0,[])}}
class JustWidthDeltaEntry extends SDKHandle{get afterGrowLimit(){return $callSDK0(0xca0ec1bc54913,this,[])}set afterGrowLimit(value){$callSDK0(0x59f15eec3d81f,this,[value])}get afterShrinkLimit(){return $callSDK0(0xe679be855d667,this,[])}set afterShrinkLimit(value){$callSDK0(0x87dc975daaa4c,this,[value])}get beforeGrowLimit(){return $callSDK0(0xc423993e8f8c1,this,[])}set beforeGrowLimit(value){$callSDK0(0x3cebd2c344e94,this,[value])}get beforeShrinkLimit(){return $callSDK0(0xb850a24f2e9e1,this,[])}set beforeShrinkLimit(value){$callSDK0(0xd7bf30b13f012,this,[value])}get growFlags(){return $callSDK0(0xf2ddaf7652252,this,[])}set growFlags(value){$callSDK0(0x5f5735636fff6,this,[value])}get justClass(){return $callSDK0(0x69494d9a5030a,this,[])}set justClass(value){$callSDK0(0xff6542b0c2944,this,[value])}get shrinkFlags(){return $callSDK0(601610457498756,this,[])}set shrinkFlags(value){$callSDK0(0xef3d88150a991,this,[value])}static init(){return $callSDK0(919944143092312,void 0,[])}}
class JustWidthDeltaGroup extends SDKHandle{get count(){return $callSDK0(0x7cf845d9d770f,this,[])}set count(value){$callSDK0(0x4376458b45170,this,[value])}get entries(){return $callSDK0(0xf945043daf902,this,[])}set entries(value){$callSDK0(0x932b1f22314a7,this,[value])}static initCountEntries(count,entries){return $callSDK0(0xb520e017389e9,void 0,[count,entries])}static init(){return $callSDK0(0xfe81c03f654ec,void 0,[])}}
class KernFormatSpecificHeader extends SDKHandle{get indexArray(){return $callSDK0(0xebac4c63ff83,this,[])}set indexArray(value){$callSDK0(0x896f9ee71ec4,this,[value])}get orderedList(){return $callSDK0(0xcf7ffb4553162,this,[])}set orderedList(value){$callSDK0(466937322106355,this,[value])}get simpleArray(){return $callSDK0(768181476111155,this,[])}set simpleArray(value){$callSDK0(0xaefc2685385ce,this,[value])}get stateTable(){return $callSDK0(0x58ccc19cb6038,this,[])}set stateTable(value){$callSDK0(0x9c12dfc22b07b,this,[value])}static initIndexArray(indexArray){return $callSDK0(69075506504720,void 0,[indexArray])}static initStateTable(stateTable){return $callSDK0(375774202656052,void 0,[stateTable])}static initOrderedList(orderedList){return $callSDK0(5661575360409,void 0,[orderedList])}static initSimpleArray(simpleArray){return $callSDK0(0x62ce2b7892329,void 0,[simpleArray])}static init(){return $callSDK0(0xe774629f891ee,void 0,[])}}
class KernIndexArrayHeader extends SDKHandle{get flags(){return $callSDK0(0x5ff171f3b389b,this,[])}set flags(value){$callSDK0(0x901bf51497ead,this,[value])}get glyphCount(){return $callSDK0(0x5b1cb27b20a95,this,[])}set glyphCount(value){$callSDK0(0x58c5691edcbee,this,[value])}get kernIndex(){return $callSDK0(0x441b630b0e577,this,[])}set kernIndex(value){$callSDK0(0x722bc3ba06a46,this,[value])}get kernValue(){return $callSDK0(50064898019243,this,[])}set kernValue(value){$callSDK0(0xa792594b76e8b,this,[value])}get kernValueCount(){return $callSDK0(0x81223fe6c651e,this,[])}set kernValueCount(value){$callSDK0(0x62ed91acff0c4,this,[value])}get leftClass(){return $callSDK0(0xa24bed3f40683,this,[])}set leftClass(value){$callSDK0(529270703789191,this,[value])}get leftClassCount(){return $callSDK0(0xc0425fbe4a059,this,[])}set leftClassCount(value){$callSDK0(0xf678b970c12f0,this,[value])}get rightClass(){return $callSDK0(0xef3a0bbb28d93,this,[])}set rightClass(value){$callSDK0(842834082029304,this,[value])}get rightClassCount(){return $callSDK0(0x66e24d8ed4598,this,[])}set rightClassCount(value){$callSDK0(0x99a407ce09023,this,[value])}static initGlyphCountKernValueCountLeftClassCountRightClassCountFlagsKernValueLeftClassRightClassKernIndex(glyphCount,kernValueCount,leftClassCount,rightClassCount,flags,kernValue,leftClass,rightClass,kernIndex){return $callSDK0(0x81cd6dd2ffc18,void 0,[glyphCount,kernValueCount,leftClassCount,rightClassCount,flags,kernValue,leftClass,rightClass,kernIndex])}static init(){return $callSDK0(0x76fd6f634e45a,void 0,[])}}
class KernKerningPair extends SDKHandle{get left(){return $callSDK0(0xa69649e1929ee,this,[])}set left(value){$callSDK0(0x9f7ea37dda92f,this,[value])}get right(){return $callSDK0(0x6a7305ae070f7,this,[])}set right(value){$callSDK0(0x3d7ec3fc961dd,this,[value])}static initLeftRight(left,right){return $callSDK0(0x87cab3b477216,void 0,[left,right])}static init(){return $callSDK0(0xdb89be9dd4952,void 0,[])}}
class KernOffsetTable extends SDKHandle{get firstGlyph(){return $callSDK0(912538552259483,this,[])}set firstGlyph(value){$callSDK0(0x5afe53e2c60d1,this,[value])}get nGlyphs(){return $callSDK0(0x4a31fa2f15088,this,[])}set nGlyphs(value){$callSDK0(0x6783a76bf2d47,this,[value])}get offsetTable(){return $callSDK0(0xe7bf457e11b25,this,[])}set offsetTable(value){$callSDK0(0xfb6416e82e5fc,this,[value])}static initFirstGlyphNGlyphsOffsetTable(firstGlyph,nGlyphs,offsetTable){return $callSDK0(0x698e63861ff0e,void 0,[firstGlyph,nGlyphs,offsetTable])}static init(){return $callSDK0(0x77e94e489415d,void 0,[])}}
class KernOrderedListEntry extends SDKHandle{get pair(){return $callSDK0(0x90ebd23974c7d,this,[])}set pair(value){$callSDK0(0xa0d0c6b248f85,this,[value])}get value(){return $callSDK0(0xd50d50f41c1a3,this,[])}set value(value){$callSDK0(0x41f015140a1b9,this,[value])}static initPairValue(pair,value){return $callSDK0(0x44ad910e82477,void 0,[pair,value])}static init(){return $callSDK0(0xbe8298c7647ca,void 0,[])}}
class KernOrderedListHeader extends SDKHandle{get entrySelector(){return $callSDK0(437229824689844,this,[])}set entrySelector(value){$callSDK0(0xed0836f34f231,this,[value])}get nPairs(){return $callSDK0(0x643e0139479a6,this,[])}set nPairs(value){$callSDK0(0xe248d225fc055,this,[value])}get rangeShift(){return $callSDK0(0x7eead4d348ad,this,[])}set rangeShift(value){$callSDK0(0xd44453e579311,this,[value])}get searchRange(){return $callSDK0(0xfc3082fad628a,this,[])}set searchRange(value){$callSDK0(0xb4c6e3213fdf,this,[value])}get table(){return $callSDK0(0xdc1704f0cff11,this,[])}set table(value){$callSDK0(0xedc6ea52dda6b,this,[value])}static initNPairsSearchRangeEntrySelectorRangeShiftTable(nPairs,searchRange,entrySelector,rangeShift,table){return $callSDK0(0xae86d55fc9e87,void 0,[nPairs,searchRange,entrySelector,rangeShift,table])}static init(){return $callSDK0(0xfd4af27ffbae4,void 0,[])}}
class KernSimpleArrayHeader extends SDKHandle{get firstTable(){return $callSDK0(0xcd64ab193ad8f,this,[])}set firstTable(value){$callSDK0(0xd6c223517fcc8,this,[value])}get leftOffsetTable(){return $callSDK0(0x6ff90783e43c1,this,[])}set leftOffsetTable(value){$callSDK0(0xa5a8a55908836,this,[value])}get rightOffsetTable(){return $callSDK0(0xa4b31ba123fde,this,[])}set rightOffsetTable(value){$callSDK0(0xc66b2e5864785,this,[value])}get rowWidth(){return $callSDK0(0xff2383749a980,this,[])}set rowWidth(value){$callSDK0(0xc3fa8e0004537,this,[value])}get theArray(){return $callSDK0(0x7e1520330f6a4,this,[])}set theArray(value){$callSDK0(0xe04764752d33b,this,[value])}static initRowWidthLeftOffsetTableRightOffsetTableTheArrayFirstTable(rowWidth,leftOffsetTable,rightOffsetTable,theArray,firstTable){return $callSDK0(0xa8d6b96a5e6c6,void 0,[rowWidth,leftOffsetTable,rightOffsetTable,theArray,firstTable])}static init(){return $callSDK0(0x4028499fb6405,void 0,[])}}
class KernStateEntry extends SDKHandle{get flags(){return $callSDK0(0xd360aa816002c,this,[])}set flags(value){$callSDK0(0xf9586e0979a1a,this,[value])}get newState(){return $callSDK0(0xd25c00eca4190,this,[])}set newState(value){$callSDK0(0xfb5e16debba47,this,[value])}static initNewStateFlags(newState,flags){return $callSDK0(0x65f9ce64cbb14,void 0,[newState,flags])}static init(){return $callSDK0(0x84a49bf014194,void 0,[])}}
class KernStateHeader extends SDKHandle{get firstTable(){return $callSDK0(65858497813493,this,[])}set firstTable(value){$callSDK0(0xda53fce5d553,this,[value])}get header(){return $callSDK0(0x8c25421e26460,this,[])}set header(value){$callSDK0(0x3b16f795dd63b,this,[value])}get valueTable(){return $callSDK0(0xb65b73e4ae86a,this,[])}set valueTable(value){$callSDK0(0x8b26a52585667,this,[value])}static initHeaderValueTableFirstTable(header,valueTable,firstTable){return $callSDK0(560019761288704,void 0,[header,valueTable,firstTable])}static init(){return $callSDK0(768871903354335,void 0,[])}}
class KernSubtableHeader extends SDKHandle{get fsHeader(){return $callSDK0(0x6efad9a50641f,this,[])}set fsHeader(value){$callSDK0(0x6c69e0d530dc9,this,[value])}get length(){return $callSDK0(0x9a50c7c14f128,this,[])}set length(value){$callSDK0(0x3e5c98cd208b5,this,[value])}get stInfo(){return $callSDK0(0x7433aa7c80a1d,this,[])}set stInfo(value){$callSDK0(0xe4546df521457,this,[value])}get tupleIndex(){return $callSDK0(0xe0190d3c100e5,this,[])}set tupleIndex(value){$callSDK0(886379610591992,this,[value])}static initLengthStInfoTupleIndexFsHeader(length,stInfo,tupleIndex,fsHeader){return $callSDK0(0xabbe8479380b1,void 0,[length,stInfo,tupleIndex,fsHeader])}static init(){return $callSDK0(0x8d42f1b97761a,void 0,[])}}
class KernTableHeader extends SDKHandle{get firstSubtable(){return $callSDK0(0xacc06c74cb112,this,[])}set firstSubtable(value){$callSDK0(0xda02d1fea99ce,this,[value])}get nTables(){return $callSDK0(0x90ffd5d5d6fab,this,[])}set nTables(value){$callSDK0(0xdb2304abfdad8,this,[value])}get version(){return $callSDK0(0xa6dc18df55c28,this,[])}set version(value){$callSDK0(0x3e8894de0fd27,this,[value])}static init(){return $callSDK0(0x4a6d12337261a,void 0,[])}}
class KernVersion0Header extends SDKHandle{get firstSubtable(){return $callSDK0(0xc57b2d06973ae,this,[])}set firstSubtable(value){$callSDK0(0x881263fe1e9f8,this,[value])}get nTables(){return $callSDK0(0xd0b18ee681dc,this,[])}set nTables(value){$callSDK0(0x88d71daf3a818,this,[value])}get version(){return $callSDK0(0xbb2aded924b72,this,[])}set version(value){$callSDK0(0x9dbe7b996137a,this,[value])}static initVersionNTablesFirstSubtable(version,nTables,firstSubtable){return $callSDK0(971402662288865,void 0,[version,nTables,firstSubtable])}static init(){return $callSDK0(0xd38d2a7d4cf26,void 0,[])}}
class KernVersion0SubtableHeader extends SDKHandle{get fsHeader(){return $callSDK0(53852447272280,this,[])}set fsHeader(value){$callSDK0(0x63e6ff6b5ba64,this,[value])}get length(){return $callSDK0(0x88b165eefc061,this,[])}set length(value){$callSDK0(950622270645009,this,[value])}get stInfo(){return $callSDK0(0x85fbb9828d20d,this,[])}set stInfo(value){$callSDK0(0x8590113a5c09b,this,[value])}get version(){return $callSDK0(621835297695187,this,[])}set version(value){$callSDK0(0x5cfbc4e1d2856,this,[value])}static initVersionLengthStInfoFsHeader(version,length,stInfo,fsHeader){return $callSDK0(874054494493561,void 0,[version,length,stInfo,fsHeader])}static init(){return $callSDK0(0xd6740a653b45,void 0,[])}}
class KerxAnchorPointAction extends SDKHandle{get currAnchorPoint(){return $callSDK0(0x45d70bf37ccf5,this,[])}set currAnchorPoint(value){$callSDK0(0xf6007f3229f21,this,[value])}get markAnchorPoint(){return $callSDK0(0xfe693dbd1ef13,this,[])}set markAnchorPoint(value){$callSDK0(0x921965260360b,this,[value])}static initMarkAnchorPointCurrAnchorPoint(markAnchorPoint,currAnchorPoint){return $callSDK0(23576777810269,void 0,[markAnchorPoint,currAnchorPoint])}static init(){return $callSDK0(915021264816906,void 0,[])}}
class KerxControlPointAction extends SDKHandle{get currControlPoint(){return $callSDK0(0x4ca627993b803,this,[])}set currControlPoint(value){$callSDK0(0xa6efe3107b315,this,[value])}get markControlPoint(){return $callSDK0(0xe176f9b75c595,this,[])}set markControlPoint(value){$callSDK0(0x5c0b30985ce3d,this,[value])}static initMarkControlPointCurrControlPoint(markControlPoint,currControlPoint){return $callSDK0(0xe8e4714021564,void 0,[markControlPoint,currControlPoint])}static init(){return $callSDK0(0x5f009caa6edad,void 0,[])}}
class KerxControlPointEntry extends SDKHandle{get actionIndex(){return $callSDK0(0xc5667ab3f90e0,this,[])}set actionIndex(value){$callSDK0(0x7c60144c7c10c,this,[value])}get flags(){return $callSDK0(0xd2e659b035216,this,[])}set flags(value){$callSDK0(0x9e3369a4b1f7a,this,[value])}get newState(){return $callSDK0(0xfaa36df0d443e,this,[])}set newState(value){$callSDK0(0x8b04bb6a5c912,this,[value])}static initNewStateFlagsActionIndex(newState,flags,actionIndex){return $callSDK0(0xca94085d53fa7,void 0,[newState,flags,actionIndex])}static init(){return $callSDK0(43777298249727,void 0,[])}}
class KerxControlPointHeader extends SDKHandle{get firstTable(){return $callSDK0(0x8515f8ba4bf68,this,[])}set firstTable(value){$callSDK0(0x6c6bcdfc638ec,this,[value])}get flags(){return $callSDK0(0x6a1dc952d684b,this,[])}set flags(value){$callSDK0(0xb0b7d8b9069ca,this,[value])}get header(){return $callSDK0(0x7e642efcbd43,this,[])}set header(value){$callSDK0(0xc76a476864870,this,[value])}static initHeaderFlagsFirstTable(header,flags,firstTable){return $callSDK0(538198193992992,void 0,[header,flags,firstTable])}static init(){return $callSDK0(0x707399a41a7b0,void 0,[])}}
class KerxCoordinateAction extends SDKHandle{get currX(){return $callSDK0(604218739700159,this,[])}set currX(value){$callSDK0(0xadaf66d7806f,this,[value])}get currY(){return $callSDK0(0xfff6afb53c427,this,[])}set currY(value){$callSDK0(0xa815c894cb1be,this,[value])}get markX(){return $callSDK0(0xb48a341c2ff8b,this,[])}set markX(value){$callSDK0(0xc15ddbdd2bafb,this,[value])}get markY(){return $callSDK0(0xeaebe8d5c5528,this,[])}set markY(value){$callSDK0(0x3fd3a0888827b,this,[value])}static initMarkXMarkYCurrXCurrY(markX,markY,currX,currY){return $callSDK0(0x472808b36e5bf,void 0,[markX,markY,currX,currY])}static init(){return $callSDK0(0x48278de3e3171,void 0,[])}}
class KerxFormatSpecificHeader extends SDKHandle{get controlPoint(){return $callSDK0(0x563a67eb5d203,this,[])}set controlPoint(value){$callSDK0(0x772309bc7a807,this,[value])}get indexArray(){return $callSDK0(0x8f0de4e4e0f6b,this,[])}set indexArray(value){$callSDK0(573899869951656,this,[value])}get orderedList(){return $callSDK0(0xa18f98f609f66,this,[])}set orderedList(value){$callSDK0(591486155780005,this,[value])}get simpleArray(){return $callSDK0(0x57168bed27bad,this,[])}set simpleArray(value){$callSDK0(0x7df675d5cc20c,this,[value])}get stateTable(){return $callSDK0(0x5fa9fdcf1190b,this,[])}set stateTable(value){$callSDK0(0x6323b74c4a9f0,this,[value])}static initIndexArray(indexArray){return $callSDK0(996445957756903,void 0,[indexArray])}static initStateTable(stateTable){return $callSDK0(0xc4b3e390ff8eb,void 0,[stateTable])}static initOrderedList(orderedList){return $callSDK0(0x490d4f4a6c4e6,void 0,[orderedList])}static initSimpleArray(simpleArray){return $callSDK0(0x666f1cfddd700,void 0,[simpleArray])}static initControlPoint(controlPoint){return $callSDK0(0x9668972999efb,void 0,[controlPoint])}static init(){return $callSDK0(0x56b3084ee6b01,void 0,[])}}
class KerxIndexArrayHeader extends SDKHandle{get columnCount(){return $callSDK0(0x7c447d50e20d4,this,[])}set columnCount(value){$callSDK0(0x7f5a3936e2567,this,[value])}get columnIndexTableOffset(){return $callSDK0(0x67cd616755e90,this,[])}set columnIndexTableOffset(value){$callSDK0(0xb56b598a76ff0,this,[value])}get flags(){return $callSDK0(566253734085100,this,[])}set flags(value){$callSDK0(0xccc6e0c9a907d,this,[value])}get kerningArrayOffset(){return $callSDK0(405423485757029,this,[])}set kerningArrayOffset(value){$callSDK0(0xb38623ca01cb2,this,[value])}get kerningVectorOffset(){return $callSDK0(0x8b7c85328d2fa,this,[])}set kerningVectorOffset(value){$callSDK0(614868826767045,this,[value])}get rowCount(){return $callSDK0(0xebefe5538a23f,this,[])}set rowCount(value){$callSDK0(0xd7448bd0fb689,this,[value])}get rowIndexTableOffset(){return $callSDK0(0xddccabec2114e,this,[])}set rowIndexTableOffset(value){$callSDK0(0x97ee03d2d9518,this,[value])}static initFlagsRowCountColumnCountRowIndexTableOffsetColumnIndexTableOffsetKerningArrayOffsetKerningVectorOffset(flags,rowCount,columnCount,rowIndexTableOffset,columnIndexTableOffset,kerningArrayOffset,kerningVectorOffset){return $callSDK0(0x3bc16056f3670,void 0,[flags,rowCount,columnCount,rowIndexTableOffset,columnIndexTableOffset,kerningArrayOffset,kerningVectorOffset])}static init(){return $callSDK0(0x75f10c67c70fc,void 0,[])}}
class KerxKerningPair extends SDKHandle{get left(){return $callSDK0(0x6cf007df2d0f7,this,[])}set left(value){$callSDK0(0xdef648f4b95e2,this,[value])}get right(){return $callSDK0(334954581452679,this,[])}set right(value){$callSDK0(861664553382894,this,[value])}static initLeftRight(left,right){return $callSDK0(0xd343d8fc8e52c,void 0,[left,right])}static init(){return $callSDK0(495482442883343,void 0,[])}}
class KerxOrderedListEntry extends SDKHandle{get pair(){return $callSDK0(491451691970691,this,[])}set pair(value){$callSDK0(0xcc5a5d14f5f43,this,[value])}get value(){return $callSDK0(287874997581722,this,[])}set value(value){$callSDK0(0xbf82cfae387d2,this,[value])}static initPairValue(pair,value){return $callSDK0(814269480733350,void 0,[pair,value])}static init(){return $callSDK0(573705027310537,void 0,[])}}
class KerxOrderedListHeader extends SDKHandle{get entrySelector(){return $callSDK0(0xdc5d1044c5010,this,[])}set entrySelector(value){$callSDK0(0xb9f8a24eb1604,this,[value])}get nPairs(){return $callSDK0(0x987a9e0fdd402,this,[])}set nPairs(value){$callSDK0(0xe49360a08afb4,this,[value])}get rangeShift(){return $callSDK0(0xdd72bc0af8ceb,this,[])}set rangeShift(value){$callSDK0(0x7773fb4dc070b,this,[value])}get searchRange(){return $callSDK0(0xbfb9da0a09f76,this,[])}set searchRange(value){$callSDK0(0xf749af7666cb0,this,[value])}get table(){return $callSDK0(0xdeecfb56b4614,this,[])}set table(value){$callSDK0(0xe08b908492adc,this,[value])}static initNPairsSearchRangeEntrySelectorRangeShiftTable(nPairs,searchRange,entrySelector,rangeShift,table){return $callSDK0(0x96af291355487,void 0,[nPairs,searchRange,entrySelector,rangeShift,table])}static init(){return $callSDK0(0xe169cfad9d258,void 0,[])}}
class KerxSimpleArrayHeader extends SDKHandle{get firstTable(){return $callSDK0(316990910199073,this,[])}set firstTable(value){$callSDK0(0xb96d8cc7c76b3,this,[value])}get leftOffsetTable(){return $callSDK0(0xb09597458f1f6,this,[])}set leftOffsetTable(value){$callSDK0(555860386306606,this,[value])}get rightOffsetTable(){return $callSDK0(0x73aeb7208abbd,this,[])}set rightOffsetTable(value){$callSDK0(0xb77a842e3b8d3,this,[value])}get rowWidth(){return $callSDK0(675712161911562,this,[])}set rowWidth(value){$callSDK0(0x41ac6b8c59866,this,[value])}get theArray(){return $callSDK0(0x46a482401a312,this,[])}set theArray(value){$callSDK0(522904392548021,this,[value])}static initRowWidthLeftOffsetTableRightOffsetTableTheArrayFirstTable(rowWidth,leftOffsetTable,rightOffsetTable,theArray,firstTable){return $callSDK0(0x45df1c910410c,void 0,[rowWidth,leftOffsetTable,rightOffsetTable,theArray,firstTable])}static init(){return $callSDK0(0x41e34cee093b7,void 0,[])}}
class KerxStateEntry extends SDKHandle{get flags(){return $callSDK0(0x9607da9163370,this,[])}set flags(value){$callSDK0(413250591894300,this,[value])}get newState(){return $callSDK0(377722649926161,this,[])}set newState(value){$callSDK0(0xa8848c54e6c21,this,[value])}get valueIndex(){return $callSDK0(0x5dd4736df8df4,this,[])}set valueIndex(value){$callSDK0(434309911891231,this,[value])}static initNewStateFlagsValueIndex(newState,flags,valueIndex){return $callSDK0(367875862845122,void 0,[newState,flags,valueIndex])}static init(){return $callSDK0(0x9c367f50f8cef,void 0,[])}}
class KerxStateHeader extends SDKHandle{get firstTable(){return $callSDK0(0xe2160249bca60,this,[])}set firstTable(value){$callSDK0(0x835df3d1975ca,this,[value])}get header(){return $callSDK0(0xafa9866353be6,this,[])}set header(value){$callSDK0(0x450fd01841087,this,[value])}get valueTable(){return $callSDK0(0x85f70eb1e43bf,this,[])}set valueTable(value){$callSDK0(0x714c7cbaf6f55,this,[value])}static initHeaderValueTableFirstTable(header,valueTable,firstTable){return $callSDK0(0xe514338f6f022,void 0,[header,valueTable,firstTable])}static init(){return $callSDK0(936030284173058,void 0,[])}}
class KerxSubtableHeader extends SDKHandle{get fsHeader(){return $callSDK0(0x89877ec7b20c8,this,[])}set fsHeader(value){$callSDK0(0xefcab59818b09,this,[value])}get length(){return $callSDK0(0x57a66a9f2d191,this,[])}set length(value){$callSDK0(0xbdbf138a2ba76,this,[value])}get stInfo(){return $callSDK0(0x95b54a912480f,this,[])}set stInfo(value){$callSDK0(0xd129d5f764176,this,[value])}get tupleCount(){return $callSDK0(351429692440450,this,[])}set tupleCount(value){$callSDK0(0xe4e8a0f767b1d,this,[value])}static initLengthStInfoTupleCountFsHeader(length,stInfo,tupleCount,fsHeader){return $callSDK0(0x80c9ed00dee10,void 0,[length,stInfo,tupleCount,fsHeader])}static init(){return $callSDK0(883672854235482,void 0,[])}}
class KerxTableHeader extends SDKHandle{get firstSubtable(){return $callSDK0(0x625406e2c450a,this,[])}set firstSubtable(value){$callSDK0(0x42e3c74116583,this,[value])}get nTables(){return $callSDK0(0xdc8ccee09ad77,this,[])}set nTables(value){$callSDK0(433524543707317,this,[value])}get version(){return $callSDK0(820990199252984,this,[])}set version(value){$callSDK0(0x459785f0bfa6f,this,[value])}static init(){return $callSDK0(0xf48a95d6a2e4c,void 0,[])}}
class LcarCaretClassEntry extends SDKHandle{get count(){return $callSDK0(0x7f500d6bf83f0,this,[])}set count(value){$callSDK0(0xe42e6cbab31d2,this,[value])}get partials(){return $callSDK0(0xb888ce6428ffe,this,[])}set partials(value){$callSDK0(0x6ef856e921cf8,this,[value])}static initCountPartials(count,partials){return $callSDK0(0x6ba99f6597e67,void 0,[count,partials])}static init(){return $callSDK0(0x96bc2adbe3004,void 0,[])}}
class LcarCaretTable extends SDKHandle{get format(){return $callSDK0(0xc54a62a4dd39f,this,[])}set format(value){$callSDK0(0x5f0359c849cdc,this,[value])}get lookup(){return $callSDK0(0xd8724b21fe168,this,[])}set lookup(value){$callSDK0(0x76d7dba9cd045,this,[value])}get version(){return $callSDK0(0xfd09500b14e07,this,[])}set version(value){$callSDK0(0xf67d4a8760503,this,[value])}static init(){return $callSDK0(0x5068c53878e39,void 0,[])}}
class LtagStringRange extends SDKHandle{get length(){return $callSDK0(0xa7edb9a66efca,this,[])}set length(value){$callSDK0(0xb932f8d9c94ef,this,[value])}get offset(){return $callSDK0(0x5743996d09110,this,[])}set offset(value){$callSDK0(60680609158469,this,[value])}static initOffsetLength(offset,length){return $callSDK0(0x854b0a9e88951,void 0,[offset,length])}static init(){return $callSDK0(0x5ca864b6054d9,void 0,[])}}
class LtagTable extends SDKHandle{get flags(){return $callSDK0(0x613db4bf0337f,this,[])}set flags(value){$callSDK0(536775464323508,this,[value])}get numTags(){return $callSDK0(0x9d471a14444d2,this,[])}set numTags(value){$callSDK0(0xf9bfc182f97fa,this,[value])}get tagRange(){return $callSDK0(352636579794613,this,[])}set tagRange(value){$callSDK0(0x9f837894534c4,this,[value])}get version(){return $callSDK0(0xb98f70b48a38d,this,[])}set version(value){$callSDK0(0x77491d36b3f2c,this,[value])}static initVersionFlagsNumTagsTagRange(version,flags,numTags,tagRange){return $callSDK0(0xfd0e1732f6385,void 0,[version,flags,numTags,tagRange])}static init(){return $callSDK0(0xdfdfdf98b382,void 0,[])}}
class MortChain extends SDKHandle{get defaultFlags(){return $callSDK0(0xaa7c492049b17,this,[])}set defaultFlags(value){$callSDK0(0xdbf97f42f65bd,this,[value])}get featureEntries(){return $callSDK0(0xf55bbab9ebe50,this,[])}set featureEntries(value){$callSDK0(0xc87cfa829ff20,this,[value])}get length(){return $callSDK0(0x3a298cc4a0e71,this,[])}set length(value){$callSDK0(0xe55e2d3ed411b,this,[value])}get nFeatures(){return $callSDK0(0xacc32930316c9,this,[])}set nFeatures(value){$callSDK0(0x7a1ea35229980,this,[value])}get nSubtables(){return $callSDK0(0x90a9c60436ee,this,[])}set nSubtables(value){$callSDK0(0xc1ae18fca92a9,this,[value])}static initDefaultFlagsLengthNFeaturesNSubtablesFeatureEntries(defaultFlags,length,nFeatures,nSubtables,featureEntries){return $callSDK0(0x56f131175bf5e,void 0,[defaultFlags,length,nFeatures,nSubtables,featureEntries])}static init(){return $callSDK0(404145239102272,void 0,[])}}
class MortContextualSubtable extends SDKHandle{get header(){return $callSDK0(0x7479b2c91b22,this,[])}set header(value){$callSDK0(0x58e2ea7e43252,this,[value])}get substitutionTableOffset(){return $callSDK0(902082355401302,this,[])}set substitutionTableOffset(value){$callSDK0(0x4c014d390fce7,this,[value])}static initHeaderSubstitutionTableOffset(header,substitutionTableOffset){return $callSDK0(0x5c77ceeca4e00,void 0,[header,substitutionTableOffset])}static init(){return $callSDK0(0x76448dfa2b3fe,void 0,[])}}
class MortFeatureEntry extends SDKHandle{get disableFlags(){return $callSDK0(0x725c6cc3abfee,this,[])}set disableFlags(value){$callSDK0(0xab7dc08d78b6b,this,[value])}get enableFlags(){return $callSDK0(0x645397d2760d8,this,[])}set enableFlags(value){$callSDK0(0xdf6819bc6f10,this,[value])}get featureSelector(){return $callSDK0(18635846086325,this,[])}set featureSelector(value){$callSDK0(0xdf8b263f5251,this,[value])}get featureType(){return $callSDK0(0xa32987e181722,this,[])}set featureType(value){$callSDK0(0xc4bc0effaba2e,this,[value])}static initFeatureTypeFeatureSelectorEnableFlagsDisableFlags(featureType,featureSelector,enableFlags,disableFlags){return $callSDK0(596610063525071,void 0,[featureType,featureSelector,enableFlags,disableFlags])}static init(){return $callSDK0(381357226909032,void 0,[])}}
class MortInsertionSubtable extends SDKHandle{get header(){return $callSDK0(0xaaf1d48fd1f3b,this,[])}set header(value){$callSDK0(0xec21b885a125b,this,[value])}static initHeader(header){return $callSDK0(0xcfb0e2c807e8,void 0,[header])}static init(){return $callSDK0(0x7fc198d3c8a67,void 0,[])}}
class MortLigatureSubtable extends SDKHandle{get componentTableOffset(){return $callSDK0(0xdb44ce2ebd80e,this,[])}set componentTableOffset(value){$callSDK0(0x9ef7f932df825,this,[value])}get header(){return $callSDK0(0x4183570ea5519,this,[])}set header(value){$callSDK0(0x78d6fe0c856c2,this,[value])}get ligatureActionTableOffset(){return $callSDK0(0x4b4beede52a16,this,[])}set ligatureActionTableOffset(value){$callSDK0(0xd12049d4a6955,this,[value])}get ligatureTableOffset(){return $callSDK0(0x65fd546d29c35,this,[])}set ligatureTableOffset(value){$callSDK0(591720333084755,this,[value])}static initHeaderLigatureActionTableOffsetComponentTableOffsetLigatureTableOffset(header,ligatureActionTableOffset,componentTableOffset,ligatureTableOffset){return $callSDK0(0x9eb27ed2614d0,void 0,[header,ligatureActionTableOffset,componentTableOffset,ligatureTableOffset])}static init(){return $callSDK0(0xb39d45caab0b4,void 0,[])}}
class MortRearrangementSubtable extends SDKHandle{get header(){return $callSDK0(413478856119150,this,[])}set header(value){$callSDK0(0x7cf3868f61741,this,[value])}static initHeader(header){return $callSDK0(0x864f9c058bb45,void 0,[header])}static init(){return $callSDK0(0xf5203f9d73fc6,void 0,[])}}
class MortSpecificSubtable extends SDKHandle{get contextual(){return $callSDK0(0x4252575eeacda,this,[])}set contextual(value){$callSDK0(0x45d1313b8bb14,this,[value])}get insertion(){return $callSDK0(0xfa8f6d2408891,this,[])}set insertion(value){$callSDK0(0x44197235acfc6,this,[value])}get ligature(){return $callSDK0(0x55ae8a42fbe45,this,[])}set ligature(value){$callSDK0(388866068557747,this,[value])}get rearrangement(){return $callSDK0(0x5e747909d99d9,this,[])}set rearrangement(value){$callSDK0(822746339290715,this,[value])}get swash(){return $callSDK0(804124082341709,this,[])}set swash(value){$callSDK0(0xe6be813c8e4f2,this,[value])}static initContextual(contextual){return $callSDK0(969053908325904,void 0,[contextual])}static initRearrangement(rearrangement){return $callSDK0(0xde5d20a7c774e,void 0,[rearrangement])}static initSwash(swash){return $callSDK0(0xc1ef980d14f82,void 0,[swash])}static initLigature(ligature){return $callSDK0(0x7e80bd454cb8e,void 0,[ligature])}static initInsertion(insertion){return $callSDK0(625481305119770,void 0,[insertion])}static init(){return $callSDK0(0xd9d02e1646403,void 0,[])}}
class MortSubtable extends SDKHandle{get coverage(){return $callSDK0(0x9788c1222473,this,[])}set coverage(value){$callSDK0(0x77cc213523c91,this,[value])}get flags(){return $callSDK0(0x5b7a92c0d69cf,this,[])}set flags(value){$callSDK0(0x818d76a94627c,this,[value])}get length(){return $callSDK0(324461668791362,this,[])}set length(value){$callSDK0(0x65cdbb1c7a29a,this,[value])}get u(){return $callSDK0(0x4ac791df5dd74,this,[])}set u(value){$callSDK0(584073734705216,this,[value])}static initLengthCoverageFlagsU(length,coverage,flags,u){return $callSDK0(0x603c1a85b7717,void 0,[length,coverage,flags,u])}static init(){return $callSDK0(0xf78f9eeca081b,void 0,[])}}
class MortSwashSubtable extends SDKHandle{get lookup(){return $callSDK0(0x3e714c74be976,this,[])}set lookup(value){$callSDK0(535468467533187,this,[value])}static initLookup(lookup){return $callSDK0(0xce82e0958d002,void 0,[lookup])}static init(){return $callSDK0(0x93feebbb4d636,void 0,[])}}
class MortTable extends SDKHandle{get chains(){return $callSDK0(0x51c5b2d6dbd66,this,[])}set chains(value){$callSDK0(0xe4dc8daa7252e,this,[value])}get nChains(){return $callSDK0(0x6b992dcf978f9,this,[])}set nChains(value){$callSDK0(0x499dd94f11272,this,[value])}get version(){return $callSDK0(0x4707642757adc,this,[])}set version(value){$callSDK0(688238371699633,this,[value])}static init(){return $callSDK0(0x72eb8007383f9,void 0,[])}}
class MorxChain extends SDKHandle{get defaultFlags(){return $callSDK0(0xc7bc5315b833d,this,[])}set defaultFlags(value){$callSDK0(0x842fde6e5b86c,this,[value])}get featureEntries(){return $callSDK0(949863803546656,this,[])}set featureEntries(value){$callSDK0(934263812841277,this,[value])}get length(){return $callSDK0(0xa069f2a00da4f,this,[])}set length(value){$callSDK0(0xbe113bea579d7,this,[value])}get nFeatures(){return $callSDK0(930003545582903,this,[])}set nFeatures(value){$callSDK0(298449398673720,this,[value])}get nSubtables(){return $callSDK0(479715296642709,this,[])}set nSubtables(value){$callSDK0(607065277038410,this,[value])}static initDefaultFlagsLengthNFeaturesNSubtablesFeatureEntries(defaultFlags,length,nFeatures,nSubtables,featureEntries){return $callSDK0(0xe01a885462f82,void 0,[defaultFlags,length,nFeatures,nSubtables,featureEntries])}static init(){return $callSDK0(326577131662721,void 0,[])}}
class MorxContextualSubtable extends SDKHandle{get header(){return $callSDK0(0x898b73f357c83,this,[])}set header(value){$callSDK0(0x6ae197feb5a5f,this,[value])}get substitutionTableOffset(){return $callSDK0(0xbcd3513c94fbb,this,[])}set substitutionTableOffset(value){$callSDK0(493678638899841,this,[value])}static initHeaderSubstitutionTableOffset(header,substitutionTableOffset){return $callSDK0(0x48f37300e8597,void 0,[header,substitutionTableOffset])}static init(){return $callSDK0(0x979002103917e,void 0,[])}}
class MorxInsertionSubtable extends SDKHandle{get header(){return $callSDK0(0xd03085dc2357b,this,[])}set header(value){$callSDK0(469560006683743,this,[value])}get insertionGlyphTableOffset(){return $callSDK0(0xa4edc5d0a2b2e,this,[])}set insertionGlyphTableOffset(value){$callSDK0(0x9b0a14a4fd91,this,[value])}static initHeaderInsertionGlyphTableOffset(header,insertionGlyphTableOffset){return $callSDK0(0xc72916f04c544,void 0,[header,insertionGlyphTableOffset])}static init(){return $callSDK0(0x51a87669c21b6,void 0,[])}}
class MorxLigatureSubtable extends SDKHandle{get componentTableOffset(){return $callSDK0(0xc7de546955a27,this,[])}set componentTableOffset(value){$callSDK0(0x9ba927ff44ea8,this,[value])}get header(){return $callSDK0(0x9f0df564021a7,this,[])}set header(value){$callSDK0(68654080055272,this,[value])}get ligatureActionTableOffset(){return $callSDK0(0x8085c59c5a68c,this,[])}set ligatureActionTableOffset(value){$callSDK0(0x610be61fd7965,this,[value])}get ligatureTableOffset(){return $callSDK0(0x7e9f8d75eaab9,this,[])}set ligatureTableOffset(value){$callSDK0(576048817583199,this,[value])}static initHeaderLigatureActionTableOffsetComponentTableOffsetLigatureTableOffset(header,ligatureActionTableOffset,componentTableOffset,ligatureTableOffset){return $callSDK0(0xb9b5373ea3812,void 0,[header,ligatureActionTableOffset,componentTableOffset,ligatureTableOffset])}static init(){return $callSDK0(0x6b03d31be06f,void 0,[])}}
class MorxRearrangementSubtable extends SDKHandle{get header(){return $callSDK0(0x6c3a2229d64d4,this,[])}set header(value){$callSDK0(0x700bc8bc3054c,this,[value])}static initHeader(header){return $callSDK0(0xf54f8e39b51ef,void 0,[header])}static init(){return $callSDK0(0xff00305d805f3,void 0,[])}}
class MorxSpecificSubtable extends SDKHandle{get contextual(){return $callSDK0(0x6392e09764d32,this,[])}set contextual(value){$callSDK0(0xf290203408758,this,[value])}get insertion(){return $callSDK0(0x57206cf579aa1,this,[])}set insertion(value){$callSDK0(0xdf98c5d73d20e,this,[value])}get ligature(){return $callSDK0(0xba0d4545731c0,this,[])}set ligature(value){$callSDK0(0xc9c35b6255fe6,this,[value])}get rearrangement(){return $callSDK0(0xdf72d6dc1a261,this,[])}set rearrangement(value){$callSDK0(0xcf4a9fa5f0abd,this,[value])}get swash(){return $callSDK0(0x6f2eafd52ec34,this,[])}set swash(value){$callSDK0(0xc72ae4f294577,this,[value])}static initContextual(contextual){return $callSDK0(0xefa7595154121,void 0,[contextual])}static initRearrangement(rearrangement){return $callSDK0(0x7cfda2e59f862,void 0,[rearrangement])}static initSwash(swash){return $callSDK0(0xa450be77f206d,void 0,[swash])}static initLigature(ligature){return $callSDK0(0x7e956c194629e,void 0,[ligature])}static initInsertion(insertion){return $callSDK0(0xdc59ae4ded8ff,void 0,[insertion])}static init(){return $callSDK0(0xcda498b1f1b49,void 0,[])}}
class MorxSubtable extends SDKHandle{get coverage(){return $callSDK0(0xdf90f37137442,this,[])}set coverage(value){$callSDK0(0xe00285c6edfa1,this,[value])}get flags(){return $callSDK0(0x3a93fd3053679,this,[])}set flags(value){$callSDK0(0x98fbe351d96a0,this,[value])}get length(){return $callSDK0(0x8ffe7ddb5551a,this,[])}set length(value){$callSDK0(0xe83eb8a3aca99,this,[value])}get u(){return $callSDK0(0xe5dbca21b8057,this,[])}set u(value){$callSDK0(0x486447b499f11,this,[value])}static initLengthCoverageFlagsU(length,coverage,flags,u){return $callSDK0(292317356504263,void 0,[length,coverage,flags,u])}static init(){return $callSDK0(0xbf90f9b16bd96,void 0,[])}}
class MorxTable extends SDKHandle{get chains(){return $callSDK0(0x3d921eaf5cd96,this,[])}set chains(value){$callSDK0(0xabd03ed1d6e65,this,[value])}get nChains(){return $callSDK0(0x88953850cf23e,this,[])}set nChains(value){$callSDK0(0x77d69246a70e7,this,[value])}get version(){return $callSDK0(0xb4367438d4336,this,[])}set version(value){$callSDK0(0xda8eadc0a385c,this,[value])}static init(){return $callSDK0(0x3eee49f847eaf,void 0,[])}}
class OpbdSideValues extends SDKHandle{get bottomSideShift(){return $callSDK0(0x7938b937028e6,this,[])}set bottomSideShift(value){$callSDK0(0x3acec41e91656,this,[value])}get leftSideShift(){return $callSDK0(613515445479669,this,[])}set leftSideShift(value){$callSDK0(961941241638912,this,[value])}get rightSideShift(){return $callSDK0(510475725148003,this,[])}set rightSideShift(value){$callSDK0(0x465c013bbb595,this,[value])}get topSideShift(){return $callSDK0(607913123146282,this,[])}set topSideShift(value){$callSDK0(0x64199f68f3da9,this,[value])}static initLeftSideShiftTopSideShiftRightSideShiftBottomSideShift(leftSideShift,topSideShift,rightSideShift,bottomSideShift){return $callSDK0(0xef4f1f838de3b,void 0,[leftSideShift,topSideShift,rightSideShift,bottomSideShift])}static init(){return $callSDK0(0x5a6d2c7fac5fc,void 0,[])}}
class OpbdTable extends SDKHandle{get format(){return $callSDK0(0xa1becdeb1455a,this,[])}set format(value){$callSDK0(0xe34897704f247,this,[value])}get lookupTable(){return $callSDK0(0x5d2e88a55a878,this,[])}set lookupTable(value){$callSDK0(0x56cbd7c599556,this,[value])}get version(){return $callSDK0(0xea0038ffb5687,this,[])}set version(value){$callSDK0(0xcd77d43c8d77e,this,[value])}static init(){return $callSDK0(0x395e751f903b8,void 0,[])}}
class PropLookupSegment extends SDKHandle{get firstGlyph(){return $callSDK0(0xab7b70af0fd30,this,[])}set firstGlyph(value){$callSDK0(0x9bb6b82d7e3f4,this,[value])}get lastGlyph(){return $callSDK0(0xb771b515482dd,this,[])}set lastGlyph(value){$callSDK0(0xd8e5fd7c1d6fe,this,[value])}get value(){return $callSDK0(0xebeeb2c590361,this,[])}set value(value){$callSDK0(0x759adcbac480f,this,[value])}static initLastGlyphFirstGlyphValue(lastGlyph,firstGlyph,value){return $callSDK0(0xf0d6e0349965c,void 0,[lastGlyph,firstGlyph,value])}static init(){return $callSDK0(0x71e1a781193cd,void 0,[])}}
class PropLookupSingle extends SDKHandle{get glyph(){return $callSDK0(702761781167890,this,[])}set glyph(value){$callSDK0(0xfb96a730f90c4,this,[value])}get props(){return $callSDK0(96999036114438,this,[])}set props(value){$callSDK0(0x7ac3364c5b485,this,[value])}static initGlyphProps(glyph,props){return $callSDK0(0x9e348f1b0c3b6,void 0,[glyph,props])}static init(){return $callSDK0(0xfa820e1b086de,void 0,[])}}
class PropTable extends SDKHandle{get defaultProps(){return $callSDK0(0x8b5f154afd073,this,[])}set defaultProps(value){$callSDK0(0x98b846c520a0f,this,[value])}get format(){return $callSDK0(0x638c91429600e,this,[])}set format(value){$callSDK0(0xe2c438efd2bac,this,[value])}get lookup(){return $callSDK0(0xb5c9f1cca3d51,this,[])}set lookup(value){$callSDK0(0xb6d132c49591,this,[value])}get version(){return $callSDK0(0x9223049a3466e,this,[])}set version(value){$callSDK0(0x69220a475e893,this,[value])}static init(){return $callSDK0(0x7a88d40a49a96,void 0,[])}}
class ROTAGlyphEntry extends SDKHandle{get GlyphIndexOffset(){return $callSDK0(0x5f0733de3f76b,this,[])}set GlyphIndexOffset(value){$callSDK0(0xe1ba90baf41b0,this,[value])}get HBaselineOffset(){return $callSDK0(0x9cd06525685e6,this,[])}set HBaselineOffset(value){$callSDK0(666563197799493,this,[value])}get VBaselineOffset(){return $callSDK0(458232374092340,this,[])}set VBaselineOffset(value){$callSDK0(785443265185034,this,[value])}static initGlyphIndexOffsetHBaselineOffsetVBaselineOffset(GlyphIndexOffset,HBaselineOffset,VBaselineOffset){return $callSDK0(0x9f90dc2a51eeb,void 0,[GlyphIndexOffset,HBaselineOffset,VBaselineOffset])}static init(){return $callSDK0(0x84dcbe5ef1ed4,void 0,[])}}
class ROTAHeader extends SDKHandle{get FirstGlyph(){return $callSDK0(0xc382010dbf682,this,[])}set FirstGlyph(value){$callSDK0(527741530203793,this,[value])}get Flags(){return $callSDK0(0x44a275ff6e37c,this,[])}set Flags(value){$callSDK0(0x9d38804509c26,this,[value])}get LastGlyph(){return $callSDK0(0x76a053538758f,this,[])}set LastGlyph(value){$callSDK0(0x9e0be9f0f4651,this,[value])}get NMasters(){return $callSDK0(0xd77da7ade344e,this,[])}set NMasters(value){$callSDK0(0x3bed6c95f078b,this,[value])}get Version(){return $callSDK0(0xcad10e2d92467,this,[])}set Version(value){$callSDK0(0x7a5d04f1cbfeb,this,[value])}get lookup(){return $callSDK0(866710134193883,this,[])}set lookup(value){$callSDK0(0x8ddd4f4f7330a,this,[value])}static init(){return $callSDK0(0xaa51699ee8740,void 0,[])}}
class sfntCMapEncoding extends SDKHandle{get offset(){return $callSDK0(0x511f3f0ea1170,this,[])}set offset(value){$callSDK0(0xcb6596aed8cfa,this,[value])}get platformID(){return $callSDK0(0xa1811b215a2e5,this,[])}set platformID(value){$callSDK0(414505350026806,this,[value])}get scriptID(){return $callSDK0(0x5d6c44a0fab40,this,[])}set scriptID(value){$callSDK0(0xabac35d01a5a0,this,[value])}static initPlatformIDScriptIDOffset(platformID,scriptID,offset){return $callSDK0(362338559863553,void 0,[platformID,scriptID,offset])}static init(){return $callSDK0(0x7224e4b324fc3,void 0,[])}}
class sfntCMapExtendedSubHeader extends SDKHandle{get format(){return $callSDK0(0x5579080fb6ca4,this,[])}set format(value){$callSDK0(0xcce358343260b,this,[value])}get language(){return $callSDK0(0xaebd68fc61bf1,this,[])}set language(value){$callSDK0(753594643299782,this,[value])}get length(){return $callSDK0(0x9ade827a43f58,this,[])}set length(value){$callSDK0(0x9cf6c4ea840bb,this,[value])}get reserved(){return $callSDK0(0xd397b8c798698,this,[])}set reserved(value){$callSDK0(548437395659742,this,[value])}static initFormatReservedLengthLanguage(format,reserved,length,language){return $callSDK0(0xb6d8d93b41704,void 0,[format,reserved,length,language])}static init(){return $callSDK0(980193717471425,void 0,[])}}
class sfntCMapHeader extends SDKHandle{get encoding(){return $callSDK0(0xc5b873a758690,this,[])}set encoding(value){$callSDK0(0x9d041529a2596,this,[value])}get numTables(){return $callSDK0(0x71a20e41d392f,this,[])}set numTables(value){$callSDK0(0x5a7c18d3b312d,this,[value])}get version(){return $callSDK0(0x8b35649b7cc8b,this,[])}set version(value){$callSDK0(69016165399584,this,[value])}static initVersionNumTablesEncoding(version,numTables,encoding){return $callSDK0(0xda6861ab7a934,void 0,[version,numTables,encoding])}static init(){return $callSDK0(0x888324908f10b,void 0,[])}}
class sfntCMapSubHeader extends SDKHandle{get format(){return $callSDK0(0xb31bd37dbe189,this,[])}set format(value){$callSDK0(0x85c603566b93,this,[value])}get languageID(){return $callSDK0(999584117167673,this,[])}set languageID(value){$callSDK0(0x9702326a6d3fb,this,[value])}get length(){return $callSDK0(0xdc0ad35d0fc92,this,[])}set length(value){$callSDK0(354359296404544,this,[value])}static initFormatLengthLanguageID(format,length,languageID){return $callSDK0(0xcf8710520d87d,void 0,[format,length,languageID])}static init(){return $callSDK0(0x8fb86812a5ebf,void 0,[])}}
class sfntDescriptorHeader extends SDKHandle{get descriptor(){return $callSDK0(0xd47b0b724ab75,this,[])}set descriptor(value){$callSDK0(0xe6cd8fb02558f,this,[value])}get descriptorCount(){return $callSDK0(0xc45bc9b8e0b8a,this,[])}set descriptorCount(value){$callSDK0(330751816253808,this,[value])}get version(){return $callSDK0(293201764799100,this,[])}set version(value){$callSDK0(0xdd662f99cf5f6,this,[value])}static init(){return $callSDK0(0xaa1052870ae3d,void 0,[])}}
class sfntDirectory extends SDKHandle{get entrySelector(){return $callSDK0(438346687667001,this,[])}set entrySelector(value){$callSDK0(0xe45f40f00152f,this,[value])}get format(){return $callSDK0(754006663441804,this,[])}set format(value){$callSDK0(0xabe5e867fffa6,this,[value])}get numOffsets(){return $callSDK0(0x5e4f358fbc0f4,this,[])}set numOffsets(value){$callSDK0(0x672f531f0a424,this,[value])}get rangeShift(){return $callSDK0(0xd74eaeb535492,this,[])}set rangeShift(value){$callSDK0(0x3aeef77e2160e,this,[value])}get searchRange(){return $callSDK0(0xbab15b880affa,this,[])}set searchRange(value){$callSDK0(0xe663a1f1b990b,this,[value])}get table(){return $callSDK0(0xebc43d57dc52d,this,[])}set table(value){$callSDK0(0xdf5f9006c4a3d,this,[value])}static initFormatNumOffsetsSearchRangeEntrySelectorRangeShiftTable(format,numOffsets,searchRange,entrySelector,rangeShift,table){return $callSDK0(0xb50eb02683dab,void 0,[format,numOffsets,searchRange,entrySelector,rangeShift,table])}static init(){return $callSDK0(0xb58f8a061d77d,void 0,[])}}
class sfntDirectoryEntry extends SDKHandle{get checkSum(){return $callSDK0(0x805267f4c38e7,this,[])}set checkSum(value){$callSDK0(0xcfeb8906be085,this,[value])}get length(){return $callSDK0(0xf0cc667cbd4db,this,[])}set length(value){$callSDK0(0x64f132ecb393e,this,[value])}get offset(){return $callSDK0(0xcd7df3c04bd2,this,[])}set offset(value){$callSDK0(0xb68293b79477d,this,[value])}get tableTag(){return $callSDK0(0x752d1569ce1a3,this,[])}set tableTag(value){$callSDK0(0x73f0ece12df1e,this,[value])}static initTableTagCheckSumOffsetLength(tableTag,checkSum,offset,length){return $callSDK0(0xa14450dd6e8bc,void 0,[tableTag,checkSum,offset,length])}static init(){return $callSDK0(0xf7d7f126f3735,void 0,[])}}
class sfntFeatureHeader extends SDKHandle{get featureNameCount(){return $callSDK0(0x9b9e2679b5828,this,[])}set featureNameCount(value){$callSDK0(0xe3e94b5fc1a64,this,[value])}get featureSetCount(){return $callSDK0(0x4a43c58795b05,this,[])}set featureSetCount(value){$callSDK0(0x5aae0afe7a5e0,this,[value])}get names(){return $callSDK0(0x508e7a263400f,this,[])}set names(value){$callSDK0(0xc01d47b5837e5,this,[value])}get reserved(){return $callSDK0(0xe34c7282bbca0,this,[])}set reserved(value){$callSDK0(0xd1dbe23e21949,this,[value])}get runs(){return $callSDK0(0x5164b9a1f8e54,this,[])}set runs(value){$callSDK0(0xbc132b54e0f1c,this,[value])}get settings(){return $callSDK0(0xd73237f111d55,this,[])}set settings(value){$callSDK0(0xf5ad5fd1a59cf,this,[value])}get version(){return $callSDK0(914115210350208,this,[])}set version(value){$callSDK0(0x5efca47c4cfc1,this,[value])}static initVersionFeatureNameCountFeatureSetCountReservedNamesSettingsRuns(version,featureNameCount,featureSetCount,reserved,names,settings,runs){return $callSDK0(0xccd4a34e2b53c,void 0,[version,featureNameCount,featureSetCount,reserved,names,settings,runs])}static init(){return $callSDK0(0x723d38425acf5,void 0,[])}}
class sfntFeatureName extends SDKHandle{get featureFlags(){return $callSDK0(0x8faec9b91f6c1,this,[])}set featureFlags(value){$callSDK0(0xec91e871737f3,this,[value])}get featureType(){return $callSDK0(0xc8d870b555e5f,this,[])}set featureType(value){$callSDK0(331546270548177,this,[value])}get nameID(){return $callSDK0(0x3bba16c279e84,this,[])}set nameID(value){$callSDK0(0xac4bd7b67001b,this,[value])}get offsetToSettings(){return $callSDK0(0xaa4a6cb685d0a,this,[])}set offsetToSettings(value){$callSDK0(0x68d3e14811f2d,this,[value])}get settingCount(){return $callSDK0(0x908eb800e15b6,this,[])}set settingCount(value){$callSDK0(877357733640085,this,[value])}static initFeatureTypeSettingCountOffsetToSettingsFeatureFlagsNameID(featureType,settingCount,offsetToSettings,featureFlags,nameID){return $callSDK0(0xf1486fbcce6b1,void 0,[featureType,settingCount,offsetToSettings,featureFlags,nameID])}static init(){return $callSDK0(0x41de6e9488086,void 0,[])}}
class sfntFontDescriptor extends SDKHandle{get name(){return $callSDK0(819432975929697,this,[])}set name(value){$callSDK0(2496818804178,this,[value])}get value(){return $callSDK0(0x97a7c6ebe1b83,this,[])}set value(value){$callSDK0(0x3b54e3b8ef0eb,this,[value])}static init(){return $callSDK0(0xe97b41ed37807,void 0,[])}}
class sfntFontFeatureSetting extends SDKHandle{get nameID(){return $callSDK0(0x79045e4be5b0e,this,[])}set nameID(value){$callSDK0(0x464b335f4e93b,this,[value])}get setting(){return $callSDK0(0x427900edd5906,this,[])}set setting(value){$callSDK0(0x44347eea90915,this,[value])}static initSettingNameID(setting,nameID){return $callSDK0(0x9352caf2c7a93,void 0,[setting,nameID])}static init(){return $callSDK0(624040885592976,void 0,[])}}
class sfntFontRunFeature extends SDKHandle{get featureType(){return $callSDK0(0xec5d2f1aab955,this,[])}set featureType(value){$callSDK0(37030483720176,this,[value])}get setting(){return $callSDK0(0xf7365fddc710c,this,[])}set setting(value){$callSDK0(0x4a5e45dc30ed7,this,[value])}static initFeatureTypeSetting(featureType,setting){return $callSDK0(0xfd7cfcc542453,void 0,[featureType,setting])}static init(){return $callSDK0(714811702969707,void 0,[])}}
class sfntInstance extends SDKHandle{get coord(){return $callSDK0(451089787838410,this,[])}set coord(value){$callSDK0(0xcf792aec9d463,this,[value])}get flags(){return $callSDK0(0xb9ee85273bf42,this,[])}set flags(value){$callSDK0(0x5e9608925f913,this,[value])}get nameID(){return $callSDK0(0x5d970d0b4adde,this,[])}set nameID(value){$callSDK0(0x5241bf8641c2e,this,[value])}static init(){return $callSDK0(456574930459913,void 0,[])}}
class SFNTLookupArrayHeader extends SDKHandle{get lookupValues(){return $callSDK0(9692077027168,this,[])}set lookupValues(value){$callSDK0(0x8484dcbbddf3e,this,[value])}static initLookupValues(lookupValues){return $callSDK0(621660357057801,void 0,[lookupValues])}static init(){return $callSDK0(0xed79f65d683a5,void 0,[])}}
class SFNTLookupBinarySearchHeader extends SDKHandle{get entrySelector(){return $callSDK0(0x6b383e05d0beb,this,[])}set entrySelector(value){$callSDK0(0xc05c0797ff831,this,[value])}get nUnits(){return $callSDK0(0x6e83d460f971a,this,[])}set nUnits(value){$callSDK0(26624225131477,this,[value])}get rangeShift(){return $callSDK0(0x39d36e465e5b2,this,[])}set rangeShift(value){$callSDK0(0x70a5b42a7fa54,this,[value])}get searchRange(){return $callSDK0(0x97dd67940066a,this,[])}set searchRange(value){$callSDK0(0xd148b76d8515f,this,[value])}get unitSize(){return $callSDK0(508521878410589,this,[])}set unitSize(value){$callSDK0(0xc9bd68f2482b4,this,[value])}static initUnitSizeNUnitsSearchRangeEntrySelectorRangeShift(unitSize,nUnits,searchRange,entrySelector,rangeShift){return $callSDK0(0x87981209be99e,void 0,[unitSize,nUnits,searchRange,entrySelector,rangeShift])}static init(){return $callSDK0(28986811731432,void 0,[])}}
class SFNTLookupFormatSpecificHeader extends SDKHandle{get segment(){return $callSDK0(0x6157c5fe3db96,this,[])}set segment(value){$callSDK0(0xf013a5d2913b6,this,[value])}get single(){return $callSDK0(0xbf35c122d51a2,this,[])}set single(value){$callSDK0(0xddf07a4b68c15,this,[value])}get theArray(){return $callSDK0(312679756860909,this,[])}set theArray(value){$callSDK0(0x54e84c81ce58c,this,[value])}get trimmedArray(){return $callSDK0(0x8d4ae2897d7a6,this,[])}set trimmedArray(value){$callSDK0(0xd8adfeae6661f,this,[value])}get vector(){return $callSDK0(449402123039312,this,[])}set vector(value){$callSDK0(0x93c7339937e33,this,[value])}static initTrimmedArray(trimmedArray){return $callSDK0(0xd2c97c11c249e,void 0,[trimmedArray])}static initSingle(single){return $callSDK0(0x6c0d734b0875d,void 0,[single])}static initVector(vector){return $callSDK0(520327636453898,void 0,[vector])}static initSegment(segment){return $callSDK0(0x768a4a92bdec2,void 0,[segment])}static initTheArray(theArray){return $callSDK0(968645482792855,void 0,[theArray])}static init(){return $callSDK0(0xf01b8e6f3af08,void 0,[])}}
class SFNTLookupSegment extends SDKHandle{get firstGlyph(){return $callSDK0(0xdad2095b52a04,this,[])}set firstGlyph(value){$callSDK0(0x45416ddb5fe1c,this,[value])}get lastGlyph(){return $callSDK0(0xf4fd6610e8965,this,[])}set lastGlyph(value){$callSDK0(0xc9f109bd0607d,this,[value])}get value(){return $callSDK0(0xaf85373f8da0d,this,[])}set value(value){$callSDK0(0x45c8279e8098d,this,[value])}static initLastGlyphFirstGlyphValue(lastGlyph,firstGlyph,value){return $callSDK0(0x661b9306ad526,void 0,[lastGlyph,firstGlyph,value])}static init(){return $callSDK0(0x6f0ced1524b67,void 0,[])}}
class SFNTLookupSegmentHeader extends SDKHandle{get binSearch(){return $callSDK0(0x5a8cc2077633f,this,[])}set binSearch(value){$callSDK0(0xb05fbfec54d91,this,[value])}get segments(){return $callSDK0(0xc96265a92cfb2,this,[])}set segments(value){$callSDK0(0xb20f90ea169f,this,[value])}static initBinSearchSegments(binSearch,segments){return $callSDK0(523187566491559,void 0,[binSearch,segments])}static init(){return $callSDK0(0xc3473dacbedba,void 0,[])}}
class SFNTLookupSingle extends SDKHandle{get glyph(){return $callSDK0(0x76645c7097fd7,this,[])}set glyph(value){$callSDK0(0x477a03fc7d388,this,[value])}get value(){return $callSDK0(0x4efd414893c52,this,[])}set value(value){$callSDK0(0xd17c145b5d00d,this,[value])}static initGlyphValue(glyph,value){return $callSDK0(957840043446596,void 0,[glyph,value])}static init(){return $callSDK0(941636207700391,void 0,[])}}
class SFNTLookupSingleHeader extends SDKHandle{get binSearch(){return $callSDK0(0x7219bdb660d7f,this,[])}set binSearch(value){$callSDK0(60540037933477,this,[value])}get entries(){return $callSDK0(0xd0986c35670ba,this,[])}set entries(value){$callSDK0(346862062664992,this,[value])}static initBinSearchEntries(binSearch,entries){return $callSDK0(0x7ea7a3ed7b45,void 0,[binSearch,entries])}static init(){return $callSDK0(0x825fc7f539a05,void 0,[])}}
class SFNTLookupTable extends SDKHandle{get format(){return $callSDK0(0x4a6e742f303bb,this,[])}set format(value){$callSDK0(0xf0aa71b99a49b,this,[value])}get fsHeader(){return $callSDK0(0x90d07f33ddcba,this,[])}set fsHeader(value){$callSDK0(0x598416fcaa2b6,this,[value])}static initFormatFsHeader(format,fsHeader){return $callSDK0(0xe3a2677dacd37,void 0,[format,fsHeader])}static init(){return $callSDK0(0xbe1407c54dd0c,void 0,[])}}
class SFNTLookupTrimmedArrayHeader extends SDKHandle{get count(){return $callSDK0(0xb1559de5f1907,this,[])}set count(value){$callSDK0(0x45474e73329b4,this,[value])}get firstGlyph(){return $callSDK0(0x45f3e5da4541d,this,[])}set firstGlyph(value){$callSDK0(0x985ed344c2078,this,[value])}get valueArray(){return $callSDK0(0xe7f8dae89e49d,this,[])}set valueArray(value){$callSDK0(0x3ab3ae8c122ed,this,[value])}static initFirstGlyphCountValueArray(firstGlyph,count,valueArray){return $callSDK0(637578810413681,void 0,[firstGlyph,count,valueArray])}static init(){return $callSDK0(0x6db1f74cf5c4f,void 0,[])}}
class SFNTLookupVectorHeader extends SDKHandle{get count(){return $callSDK0(0xb9880ae6146d4,this,[])}set count(value){$callSDK0(0xa96050b27336,this,[value])}get firstGlyph(){return $callSDK0(0xb22266593424b,this,[])}set firstGlyph(value){$callSDK0(0xf331a52b59e8,this,[value])}get valueSize(){return $callSDK0(0xd3b90f498fe1,this,[])}set valueSize(value){$callSDK0(0x9e4d8f2234597,this,[value])}get values(){return $callSDK0(0xd322e76b59a88,this,[])}set values(value){$callSDK0(0xbee0ced0ba888,this,[value])}static initValueSizeFirstGlyphCountValues(valueSize,firstGlyph,count,values){return $callSDK0(0xcb0307b8fd09e,void 0,[valueSize,firstGlyph,count,values])}static init(){return $callSDK0(823827557686152,void 0,[])}}
class sfntNameHeader extends SDKHandle{get count(){return $callSDK0(0xa4c2a101397af,this,[])}set count(value){$callSDK0(943500115742815,this,[value])}get format(){return $callSDK0(0x89443a546741a,this,[])}set format(value){$callSDK0(0x69f64e14a4af2,this,[value])}get rec(){return $callSDK0(0xd4658d35c61bd,this,[])}set rec(value){$callSDK0(0xd53516fe334dd,this,[value])}get stringOffset(){return $callSDK0(0xf3ccff8a3e107,this,[])}set stringOffset(value){$callSDK0(0x847e07b3704f2,this,[value])}static initFormatCountStringOffsetRec(format,count,stringOffset,rec){return $callSDK0(0x38e88a55910d0,void 0,[format,count,stringOffset,rec])}static init(){return $callSDK0(0xeb4d3a2ef35ed,void 0,[])}}
class sfntNameRecord extends SDKHandle{get languageID(){return $callSDK0(0x7b75d16fb5df9,this,[])}set languageID(value){$callSDK0(0x481a453480e76,this,[value])}get length(){return $callSDK0(0x536373c3b4737,this,[])}set length(value){$callSDK0(0x40419979fc7da,this,[value])}get nameID(){return $callSDK0(0xbd0d22ea735d4,this,[])}set nameID(value){$callSDK0(0x6dca8be803d50,this,[value])}get offset(){return $callSDK0(0xf6f66a9b5ac7a,this,[])}set offset(value){$callSDK0(0x8cf1e5e2bc022,this,[value])}get platformID(){return $callSDK0(0xf80d74d1813bb,this,[])}set platformID(value){$callSDK0(86944188694357,this,[value])}get scriptID(){return $callSDK0(0x805b94c48b5f2,this,[])}set scriptID(value){$callSDK0(0x5d7564be3d25c,this,[value])}static initPlatformIDScriptIDLanguageIDNameIDLengthOffset(platformID,scriptID,languageID,nameID,length,offset){return $callSDK0(0x9f6826f4ad05c,void 0,[platformID,scriptID,languageID,nameID,length,offset])}static init(){return $callSDK0(0x404850e24f2fb,void 0,[])}}
class sfntVariationAxis extends SDKHandle{get axisTag(){return $callSDK0(0xcad28811df651,this,[])}set axisTag(value){$callSDK0(0x63314c4c6fac6,this,[value])}get defaultValue(){return $callSDK0(0xb9b579778b78d,this,[])}set defaultValue(value){$callSDK0(0xf34ce1190042,this,[value])}get flags(){return $callSDK0(6114761259828,this,[])}set flags(value){$callSDK0(705709521481887,this,[value])}get maxValue(){return $callSDK0(0x6e056d6a7af34,this,[])}set maxValue(value){$callSDK0(0x3980accc4adfd,this,[value])}get minValue(){return $callSDK0(0x3b97adbba5c78,this,[])}set minValue(value){$callSDK0(0x9262c538d654d,this,[value])}get nameID(){return $callSDK0(0x901d5716e3343,this,[])}set nameID(value){$callSDK0(0xad03ff554a353,this,[value])}static init(){return $callSDK0(648619148767805,void 0,[])}}
class sfntVariationHeader extends SDKHandle{get axis(){return $callSDK0(0xcc5a2b0164935,this,[])}set axis(value){$callSDK0(585701455314886,this,[value])}get axisCount(){return $callSDK0(747037126897258,this,[])}set axisCount(value){$callSDK0(0x4629b442a6457,this,[value])}get axisSize(){return $callSDK0(0x6f7686e0ac676,this,[])}set axisSize(value){$callSDK0(0x417259486c917,this,[value])}get countSizePairs(){return $callSDK0(0x91b6d58d77a19,this,[])}set countSizePairs(value){$callSDK0(0x7e0551f5ac020,this,[value])}get instance(){return $callSDK0(0xb2f1934f6397a,this,[])}set instance(value){$callSDK0(0x4570ba85488d7,this,[value])}get instanceCount(){return $callSDK0(0x5e28f0545b39f,this,[])}set instanceCount(value){$callSDK0(0x89119bd6b3624,this,[value])}get instanceSize(){return $callSDK0(0x3cdc6aac887a5,this,[])}set instanceSize(value){$callSDK0(0xa2b7aa388af95,this,[value])}get offsetToData(){return $callSDK0(0x62788c04aefbc,this,[])}set offsetToData(value){$callSDK0(0xfce3e9d067908,this,[value])}get version(){return $callSDK0(0x49d4b8e4f55d7,this,[])}set version(value){$callSDK0(0xbd534c8ed3962,this,[value])}static init(){return $callSDK0(0xfca3847e81a3e,void 0,[])}}
class STClassTable extends SDKHandle{get classes(){return $callSDK0(0xe79fd17932ab8,this,[])}set classes(value){$callSDK0(0xa6e5e2aa82d23,this,[value])}get firstGlyph(){return $callSDK0(0x88b8760a26e9b,this,[])}set firstGlyph(value){$callSDK0(509972516919641,this,[value])}get nGlyphs(){return $callSDK0(0xabda101b0a800,this,[])}set nGlyphs(value){$callSDK0(0x4834476cd45ff,this,[value])}static initFirstGlyphNGlyphsClasses(firstGlyph,nGlyphs,classes){return $callSDK0(772957377079984,void 0,[firstGlyph,nGlyphs,classes])}static init(){return $callSDK0(0x9b49e833574ef,void 0,[])}}
class STEntryOne extends SDKHandle{get flags(){return $callSDK0(0xe51a945e0d66f,this,[])}set flags(value){$callSDK0(0x64ae202e42b6f,this,[value])}get newState(){return $callSDK0(0xfcbea60a90097,this,[])}set newState(value){$callSDK0(0x60a11e809cfae,this,[value])}get offset1(){return $callSDK0(0xe446b3a78d42e,this,[])}set offset1(value){$callSDK0(0x3d24bd9c50bb4,this,[value])}static initNewStateFlagsOffset1(newState,flags,offset1){return $callSDK0(0x9867b25508704,void 0,[newState,flags,offset1])}static init(){return $callSDK0(479976152187584,void 0,[])}}
class STEntryTwo extends SDKHandle{get flags(){return $callSDK0(0x9e00d91cade46,this,[])}set flags(value){$callSDK0(0x6c84a72728fd4,this,[value])}get newState(){return $callSDK0(0xbc8590f0e0adb,this,[])}set newState(value){$callSDK0(0xc67e2a2c3d2e5,this,[value])}get offset1(){return $callSDK0(0xa652e5f03eac1,this,[])}set offset1(value){$callSDK0(0x5ee17c9e7ffa4,this,[value])}get offset2(){return $callSDK0(0xfa235fc0ad78,this,[])}set offset2(value){$callSDK0(0x43f59ea58beed,this,[value])}static initNewStateFlagsOffset1Offset2(newState,flags,offset1,offset2){return $callSDK0(424615304556620,void 0,[newState,flags,offset1,offset2])}static init(){return $callSDK0(0xb4fef16147d9f,void 0,[])}}
class STEntryZero extends SDKHandle{get flags(){return $callSDK0(0xf0584c09e63ed,this,[])}set flags(value){$callSDK0(0xbb5c617c45729,this,[value])}get newState(){return $callSDK0(0x72ec291d5e2ad,this,[])}set newState(value){$callSDK0(0x95de43551ca25,this,[value])}static initNewStateFlags(newState,flags){return $callSDK0(21925912050431,void 0,[newState,flags])}static init(){return $callSDK0(0xec968bece0874,void 0,[])}}
class STHeader extends SDKHandle{get classTableOffset(){return $callSDK0(0x5f393c335a168,this,[])}set classTableOffset(value){$callSDK0(45130030724583,this,[value])}get entryTableOffset(){return $callSDK0(0xb365db17f5e71,this,[])}set entryTableOffset(value){$callSDK0(1679987688486,this,[value])}get filler(){return $callSDK0(0xa7521f09cb325,this,[])}set filler(value){$callSDK0(0xc4897d4598740,this,[value])}get nClasses(){return $callSDK0(0x646d5da7c8187,this,[])}set nClasses(value){$callSDK0(0x839bd56ba47dc,this,[value])}get stateArrayOffset(){return $callSDK0(67930972880190,this,[])}set stateArrayOffset(value){$callSDK0(0xe3a976cd98440,this,[value])}static initFillerNClassesClassTableOffsetStateArrayOffsetEntryTableOffset(filler,nClasses,classTableOffset,stateArrayOffset,entryTableOffset){return $callSDK0(0xc24ab03b13374,void 0,[filler,nClasses,classTableOffset,stateArrayOffset,entryTableOffset])}static init(){return $callSDK0(0x84e5e7fe3c788,void 0,[])}}
class STXEntryOne extends SDKHandle{get flags(){return $callSDK0(701724867346656,this,[])}set flags(value){$callSDK0(0xd5b208bf0dc09,this,[value])}get index1(){return $callSDK0(538504468584045,this,[])}set index1(value){$callSDK0(0x3bbe22325cbcf,this,[value])}get newState(){return $callSDK0(0x4d3daae86aed6,this,[])}set newState(value){$callSDK0(0xabfb4fe4d755,this,[value])}static initNewStateFlagsIndex1(newState,flags,index1){return $callSDK0(0xcad02f1d4aaf1,void 0,[newState,flags,index1])}static init(){return $callSDK0(0xd060d98fab797,void 0,[])}}
class STXEntryTwo extends SDKHandle{get flags(){return $callSDK0(0xc82452ac7198,this,[])}set flags(value){$callSDK0(0x465cf6438590d,this,[value])}get index1(){return $callSDK0(0xfa667c00c3c62,this,[])}set index1(value){$callSDK0(0xa4d616efdba60,this,[value])}get index2(){return $callSDK0(0x3d9013a6cd9c1,this,[])}set index2(value){$callSDK0(532302835572336,this,[value])}get newState(){return $callSDK0(0xb27f70956993d,this,[])}set newState(value){$callSDK0(0xd90f980e25675,this,[value])}static initNewStateFlagsIndex1Index2(newState,flags,index1,index2){return $callSDK0(0x7d345182a6d97,void 0,[newState,flags,index1,index2])}static init(){return $callSDK0(727546928094751,void 0,[])}}
class STXEntryZero extends SDKHandle{get flags(){return $callSDK0(0xe048e4f1fbfc8,this,[])}set flags(value){$callSDK0(0x554c9e03ec7b4,this,[value])}get newState(){return $callSDK0(0x6fe03e2d27b4b,this,[])}set newState(value){$callSDK0(0xd5954c64e4e6d,this,[value])}static initNewStateFlags(newState,flags){return $callSDK0(0x49f01107a5d33,void 0,[newState,flags])}static init(){return $callSDK0(0x42e7b8c9bd9c3,void 0,[])}}
class STXHeader extends SDKHandle{get classTableOffset(){return $callSDK0(0xd0c8cb72ba4e1,this,[])}set classTableOffset(value){$callSDK0(0xe469e01eb6d44,this,[value])}get entryTableOffset(){return $callSDK0(0xba941ce95d81a,this,[])}set entryTableOffset(value){$callSDK0(0xf39f894eda27e,this,[value])}get nClasses(){return $callSDK0(980458924425195,this,[])}set nClasses(value){$callSDK0(4221607494159,this,[value])}get stateArrayOffset(){return $callSDK0(0x8856a927a4757,this,[])}set stateArrayOffset(value){$callSDK0(291683703603433,this,[value])}static initNClassesClassTableOffsetStateArrayOffsetEntryTableOffset(nClasses,classTableOffset,stateArrayOffset,entryTableOffset){return $callSDK0(0xfc1a0dd726137,void 0,[nClasses,classTableOffset,stateArrayOffset,entryTableOffset])}static init(){return $callSDK0(0x81e4ed1ce0430,void 0,[])}}
class TrakTable extends SDKHandle{get format(){return $callSDK0(0x6f1968e27623b,this,[])}set format(value){$callSDK0(0xb7c0882a55c74,this,[value])}get horizOffset(){return $callSDK0(0x73c6acb9b748,this,[])}set horizOffset(value){$callSDK0(0x6afa8040cd2d6,this,[value])}get version(){return $callSDK0(0xc88c8588c4dd5,this,[])}set version(value){$callSDK0(0xcc88e6a32d16b,this,[value])}get vertOffset(){return $callSDK0(0xf28bb2b319c,this,[])}set vertOffset(value){$callSDK0(0xbde4d09feafb,this,[value])}static init(){return $callSDK0(0x554dc4167e358,void 0,[])}}
class TrakTableData extends SDKHandle{get nSizes(){return $callSDK0(0xb154bbb9149d8,this,[])}set nSizes(value){$callSDK0(0xc4ef25d99023c,this,[value])}get nTracks(){return $callSDK0(292559980352610,this,[])}set nTracks(value){$callSDK0(0x7240c248e3ffd,this,[value])}get sizeTableOffset(){return $callSDK0(0xcf96384770129,this,[])}set sizeTableOffset(value){$callSDK0(677216323038913,this,[value])}get trakTable(){return $callSDK0(0xe0e25995be539,this,[])}set trakTable(value){$callSDK0(0xe839022a864fa,this,[value])}static initNTracksNSizesSizeTableOffsetTrakTable(nTracks,nSizes,sizeTableOffset,trakTable){return $callSDK0(614534376664688,void 0,[nTracks,nSizes,sizeTableOffset,trakTable])}static init(){return $callSDK0(0xc0511d64e93f7,void 0,[])}}
class TrakTableEntry extends SDKHandle{get nameTableIndex(){return $callSDK0(0xec1a38a397844,this,[])}set nameTableIndex(value){$callSDK0(429282950552365,this,[value])}get sizesOffset(){return $callSDK0(0xadf10de2b1a57,this,[])}set sizesOffset(value){$callSDK0(0x68458227972bb,this,[value])}get track(){return $callSDK0(0xbef88e813baff,this,[])}set track(value){$callSDK0(2502458353569,this,[value])}static init(){return $callSDK0(0xb823ade7cdcfd,void 0,[])}}
function CTFontCollectionCopyFontAttribute(collection,attributeName,options){return $callSDK0(770276552017063,void 0,[collection,attributeName,options])}
function CTFontCollectionCopyFontAttributes(collection,attributeNames,options){return $callSDK0(0x926a14d48728b,void 0,[collection,attributeNames,options])}
function CTFontCollectionCreateCopyWithFontDescriptors(original,queryDescriptors,options){return $callSDK0(0x69a3f6e6bbdeb,void 0,[original,queryDescriptors,options])}
function CTFontCollectionCreateFromAvailableFonts(options){return $callSDK0(0x4f110d4c97534,void 0,[options])}
function CTFontCollectionCreateMatchingFontDescriptors(collection){return $callSDK0(0x727905128a278,void 0,[collection])}
function CTFontCollectionCreateMatchingFontDescriptorsWithOptions(collection,options){return $callSDK0(0x3ccff294a062e,void 0,[collection,options])}
function CTFontCollectionCreateWithFontDescriptors(queryDescriptors,options){return $callSDK0(0xb0d91a8711c06,void 0,[queryDescriptors,options])}
function CTFontCollectionGetTypeID(){return $callSDK0(0x76e4e47b89e1b,void 0,[])}
function CTFontCopyAttribute(font,attribute){return $callSDK0(0x703696ba0f264,void 0,[font,attribute])}
function CTFontCopyAvailableTables(font,options){return $callSDK0(799305226686730,void 0,[font,options])}
function CTFontCopyCharacterSet(font){return $callSDK0(0xa23e96f4fdbce,void 0,[font])}
function CTFontCopyDefaultCascadeListForLanguages(font,languagePrefList){return $callSDK0(0xf71be9a25ab38,void 0,[font,languagePrefList])}
function CTFontCopyDisplayName(font){return $callSDK0(0x69f9d50f8f7d2,void 0,[font])}
function CTFontCopyFamilyName(font){return $callSDK0(0x5c76583ba1900,void 0,[font])}
function CTFontCopyFeatureSettings(font){return $callSDK0(0xd3abe35cc1ea5,void 0,[font])}
function CTFontCopyFeatures(font){return $callSDK0(0xf87a3eeb146c6,void 0,[font])}
function CTFontCopyFontDescriptor(font){return $callSDK0(0x646d9ef16fa36,void 0,[font])}
function CTFontCopyFullName(font){return $callSDK0(0xea2542f1b6911,void 0,[font])}
function CTFontCopyName(font,nameKey){return $callSDK0(0x9804631eea045,void 0,[font,nameKey])}
function CTFontCopyNameForGlyph(font,glyph){return $callSDK0(0xc360942123e2f,void 0,[font,glyph])}
function CTFontCopyPostScriptName(font){return $callSDK0(0xc50cc7c43f02f,void 0,[font])}
function CTFontCopySupportedLanguages(font){return $callSDK0(0x5aeea091612d4,void 0,[font])}
function CTFontCopyTable(font,table,options){return $callSDK0(0xcb95c1a5987c3,void 0,[font,table,options])}
function CTFontCopyTraits(font){return $callSDK0(0xfb4dc5922b518,void 0,[font])}
function CTFontCopyVariation(font){return $callSDK0(0x94dd83dbabbf9,void 0,[font])}
function CTFontCopyVariationAxes(font){return $callSDK0(0xbb0004e0ae7b4,void 0,[font])}
function CTFontCreateCopyWithAttributes(font,size,matrix,attributes){return $callSDK0(354023730553614,void 0,[font,size,matrix,attributes])}
function CTFontCreateCopyWithFamily(font,size,matrix,family){return $callSDK0(688775260815069,void 0,[font,size,matrix,family])}
function CTFontCreateCopyWithSymbolicTraits(font,size,matrix,symTraitValue,symTraitMask){return $callSDK0(0xacfe55dcda84b,void 0,[font,size,matrix,symTraitValue,symTraitMask])}
function CTFontCreateForString(currentFont,string,range){return $callSDK0(0xff2f583715402,void 0,[currentFont,string,range])}
function CTFontCreateForStringWithLanguage(currentFont,string,range,language){return $callSDK0(0xe24fb2de03047,void 0,[currentFont,string,range,language])}
function CTFontCreatePathForGlyph(font,glyph,matrix){return $callSDK0(0x779d02c2d1e6c,void 0,[font,glyph,matrix])}
function CTFontCreateUIFontForLanguage(uiType,size,language){return $callSDK0(0x7e431c6656d67,void 0,[uiType,size,language])}
function CTFontCreateWithFontDescriptor(descriptor,size,matrix){return $callSDK0(0xda05885404acc,void 0,[descriptor,size,matrix])}
function CTFontCreateWithFontDescriptorAndOptions(descriptor,size,matrix,options){return $callSDK0(0x54a5ddeca218c,void 0,[descriptor,size,matrix,options])}
function CTFontCreateWithGraphicsFont(graphicsFont,size,matrix,attributes){return $callSDK0(0x79fe9897533f5,void 0,[graphicsFont,size,matrix,attributes])}
function CTFontCreateWithName(name,size,matrix){return $callSDK0(0x4610dd4964eab,void 0,[name,size,matrix])}
function CTFontCreateWithNameAndOptions(name,size,matrix,options){return $callSDK0(0x738c2d58decec,void 0,[name,size,matrix,options])}
function CTFontDescriptorCopyAttributes(descriptor){return $callSDK0(0x43951c00fbce9,void 0,[descriptor])}
function CTFontDescriptorCreateCopyWithAttributes(original,attributes){return $callSDK0(0xd67ab3664d4d7,void 0,[original,attributes])}
function CTFontDescriptorCreateCopyWithFamily(original,family){return $callSDK0(0x91abdcdf5d326,void 0,[original,family])}
function CTFontDescriptorCreateCopyWithFeature(original,featureTypeIdentifier,featureSelectorIdentifier){return $callSDK0(0xc00c1e0c7cda8,void 0,[original,featureTypeIdentifier,featureSelectorIdentifier])}
function CTFontDescriptorCreateCopyWithSymbolicTraits(original,symTraitValue,symTraitMask){return $callSDK0(512312583261071,void 0,[original,symTraitValue,symTraitMask])}
function CTFontDescriptorCreateCopyWithVariation(original,variationIdentifier,variationValue){return $callSDK0(0x4bab3f455e797,void 0,[original,variationIdentifier,variationValue])}
function CTFontDescriptorCreateMatchingFontDescriptor(descriptor,mandatoryAttributes){return $callSDK0(0xe703d6749eea5,void 0,[descriptor,mandatoryAttributes])}
function CTFontDescriptorCreateMatchingFontDescriptors(descriptor,mandatoryAttributes){return $callSDK0(0x6382eb178baff,void 0,[descriptor,mandatoryAttributes])}
function CTFontDescriptorCreateWithAttributes(attributes){return $callSDK0(0xf65799e98d5c6,void 0,[attributes])}
function CTFontDescriptorCreateWithNameAndSize(name,size){return $callSDK0(680116047226314,void 0,[name,size])}
function CTFontDescriptorGetTypeID(){return $callSDK0(0x5171bee857c46,void 0,[])}
function CTFontDrawGlyphs(font,glyphs,positions,count,context){return $callSDK0(0xd19cb5344eda5,void 0,[font,glyphs,positions,count,context])}
function CTFontDrawImageFromAdaptiveImageProviderAtPoint(font,provider,point,context){return $callSDK0(0x8ce325408e786,void 0,[font,provider,point,context])}
function CTFontGetAdvancesForGlyphs(font,orientation,glyphs,advances,count){return $callSDK0(360425058816072,void 0,[font,orientation,glyphs,advances,count])}
function CTFontGetAscent(font){return $callSDK0(0xc85edd756baf9,void 0,[font])}
function CTFontGetBoundingBox(font){return $callSDK0(0xcdc248be2b3fc,void 0,[font])}
function CTFontGetBoundingRectsForGlyphs(font,orientation,glyphs,boundingRects,count){return $callSDK0(0xa93c0e5712a0a,void 0,[font,orientation,glyphs,boundingRects,count])}
function CTFontGetCapHeight(font){return $callSDK0(0xb20a621a8e992,void 0,[font])}
function CTFontGetDescent(font){return $callSDK0(0x8b6c85efa85fd,void 0,[font])}
function CTFontGetGlyphCount(font){return $callSDK0(0x78b270f1244d,void 0,[font])}
function CTFontGetGlyphWithName(font,glyphName){return $callSDK0(0xe3edcecfd73ef,void 0,[font,glyphName])}
function CTFontGetGlyphsForCharacters(font,characters,glyphs,count){return $callSDK0(0xb50fa7f13fda0,void 0,[font,characters,glyphs,count])}
function CTFontGetLeading(font){return $callSDK0(0x6dc8e1672b03,void 0,[font])}
function CTFontGetLigatureCaretPositions(font,glyph,positions,maxPositions){return $callSDK0(0xd298bc08421f2,void 0,[font,glyph,positions,maxPositions])}
function CTFontGetMatrix(font){return $callSDK0(0x6f84f93919f1b,void 0,[font])}
function CTFontGetOpticalBoundsForGlyphs(font,glyphs,boundingRects,count,options){return $callSDK0(0x3f97bf100215d,void 0,[font,glyphs,boundingRects,count,options])}
function CTFontGetSize(font){return $callSDK0(0xc78f37d4108d3,void 0,[font])}
function CTFontGetSlantAngle(font){return $callSDK0(0x77d5e3e21e12d,void 0,[font])}
function CTFontGetStringEncoding(font){return $callSDK0(0xae2aa614e3f1c,void 0,[font])}
function CTFontGetSymbolicTraits(font){return $callSDK0(0xcb54e5b38aad8,void 0,[font])}
function CTFontGetTypeID(){return $callSDK0(0xfadf515b665d2,void 0,[])}
function CTFontGetTypographicBoundsForAdaptiveImageProvider(font,provider){return $callSDK0(0xaa0ed84902621,void 0,[font,provider])}
function CTFontGetUIFontType(font){return $callSDK0(0xbcfa8191c5974,void 0,[font])}
function CTFontGetUnderlinePosition(font){return $callSDK0(0xc0745f8e440b7,void 0,[font])}
function CTFontGetUnderlineThickness(font){return $callSDK0(0x5ebc38f8fd748,void 0,[font])}
function CTFontGetUnitsPerEm(font){return $callSDK0(0xd3f90bbe2bbc3,void 0,[font])}
function CTFontGetVerticalTranslationsForGlyphs(font,glyphs,translations,count){return $callSDK0(0xdcbf464715c5d,void 0,[font,glyphs,translations,count])}
function CTFontGetXHeight(font){return $callSDK0(512466085598667,void 0,[font])}
function CTFontHasTable(font,tag){return $callSDK0(0xb05c70d67538f,void 0,[font,tag])}
function CTFontManagerCopyRegisteredFontDescriptors(scope,enabled){return $callSDK0(0x55bac240c780c,void 0,[scope,enabled])}
function CTFontManagerCreateFontDescriptorFromData(data){return $callSDK0(968555868955859,void 0,[data])}
function CTFontManagerCreateFontDescriptorsFromData(data){return $callSDK0(0x8b3a448475e86,void 0,[data])}
function CTFontManagerRegisterGraphicsFont(font){return $callSDK0(31546144296250,void 0,[font,null])}
function CTFontManagerRequestFonts(fontDescriptors,completionHandler){return $callSDK0(0xef28142f24f79,void 0,[fontDescriptors,completionHandler],[null,{"callback":{"out":[]}}])}
function CTFontManagerUnregisterFontsForURL(fontURL,scope){return $callSDK0(404438217337149,void 0,[fontURL,scope,null])}
function CTFontManagerUnregisterGraphicsFont(font){return $callSDK0(0x4328f020deec0,void 0,[font,null])}
function CTFrameDraw(frame,context){return $callSDK0(0x8672d22eb945d,void 0,[frame,context])}
function CTFrameGetFrameAttributes(frame){return $callSDK0(0x7d2502976ffbc,void 0,[frame])}
function CTFrameGetLineOrigins(frame,range,origins){return $callSDK0(0x92c0499f7bb24,void 0,[frame,range,origins])}
function CTFrameGetLines(frame){return $callSDK0(513292955595594,void 0,[frame])}
function CTFrameGetPath(frame){return $callSDK0(0xc0b3d3a2b206f,void 0,[frame])}
function CTFrameGetStringRange(frame){return $callSDK0(0x84eb88e64426b,void 0,[frame])}
function CTFrameGetTypeID(){return $callSDK0(0xcd28da2e02568,void 0,[])}
function CTFrameGetVisibleStringRange(frame){return $callSDK0(0xc5538d5c42d5f,void 0,[frame])}
function CTFramesetterCreateFrame(framesetter,stringRange,path,frameAttributes){return $callSDK0(878402588893522,void 0,[framesetter,stringRange,path,frameAttributes])}
function CTFramesetterCreateWithAttributedString(attrString){return $callSDK0(45954382521436,void 0,[attrString])}
function CTFramesetterCreateWithTypesetter(typesetter){return $callSDK0(0xe687c3f8e3800,void 0,[typesetter])}
function CTFramesetterGetTypeID(){return $callSDK0(0xa499151342ddb,void 0,[])}
function CTFramesetterGetTypesetter(framesetter){return $callSDK0(0x5286a73017c2e,void 0,[framesetter])}
function CTFramesetterSuggestFrameSizeWithConstraints(framesetter,stringRange,frameAttributes,constraints,fitRange){return $callSDK0(0xf540699be2ed4,void 0,[framesetter,stringRange,frameAttributes,constraints,fitRange])}
function CTGetCoreTextVersion(){return $callSDK0(0x8d29045bbd231,void 0,[])}
function CTGlyphInfoCreateWithCharacterIdentifier(cid,collection,baseString){return $callSDK0(753572941720867,void 0,[cid,collection,baseString])}
function CTGlyphInfoCreateWithGlyph(glyph,font,baseString){return $callSDK0(0x53b89742b0089,void 0,[glyph,font,baseString])}
function CTGlyphInfoCreateWithGlyphName(glyphName,font,baseString){return $callSDK0(0xd800b3e815082,void 0,[glyphName,font,baseString])}
function CTGlyphInfoGetCharacterCollection(glyphInfo){return $callSDK0(0x4080d135c743f,void 0,[glyphInfo])}
function CTGlyphInfoGetCharacterIdentifier(glyphInfo){return $callSDK0(978801006015599,void 0,[glyphInfo])}
function CTGlyphInfoGetGlyph(glyphInfo){return $callSDK0(0xeda95e51f21c1,void 0,[glyphInfo])}
function CTGlyphInfoGetGlyphName(glyphInfo){return $callSDK0(723392976749220,void 0,[glyphInfo])}
function CTGlyphInfoGetTypeID(){return $callSDK0(0x8bad1b749cd5b,void 0,[])}
function CTLineCreateJustifiedLine(line,justificationFactor,justificationWidth){return $callSDK0(0xca68de5008af,void 0,[line,justificationFactor,justificationWidth])}
function CTLineCreateTruncatedLine(line,width,truncationType,truncationToken){return $callSDK0(0xe0ce3281fa919,void 0,[line,width,truncationType,truncationToken])}
function CTLineCreateWithAttributedString(attrString){return $callSDK0(365534948424441,void 0,[attrString])}
function CTLineDraw(line,context){return $callSDK0(0x8089d252ac0ca,void 0,[line,context])}
function CTLineGetBoundsWithOptions(line,options){return $callSDK0(0x6cad76a7a35c0,void 0,[line,options])}
function CTLineGetGlyphCount(line){return $callSDK0(0x4786e5b00a0e8,void 0,[line])}
function CTLineGetGlyphRuns(line){return $callSDK0(609047370878474,void 0,[line])}
function CTLineGetImageBounds(line,context){return $callSDK0(537101326771338,void 0,[line,context])}
function CTLineGetOffsetForStringIndex(line,charIndex,secondaryOffset){return $callSDK0(0x55d043f83eee6,void 0,[line,charIndex,secondaryOffset])}
function CTLineGetPenOffsetForFlush(line,flushFactor,flushWidth){return $callSDK0(0x8a14b19faa1a8,void 0,[line,flushFactor,flushWidth])}
function CTLineGetStringIndexForPosition(line,position){return $callSDK0(0x3bfa1995569f7,void 0,[line,position])}
function CTLineGetStringRange(line){return $callSDK0(0xc7d20eb24836a,void 0,[line])}
function CTLineGetTrailingWhitespaceWidth(line){return $callSDK0(0xc78f5e3ab2d61,void 0,[line])}
function CTLineGetTypeID(){return $callSDK0(0xc8a034ddcf211,void 0,[])}
function CTLineGetTypographicBounds(line,ascent,descent,leading){return $callSDK0(97194765039709,void 0,[line,ascent,descent,leading])}
function CTParagraphStyleCreate(settings,settingCount){return $callSDK0(0xf99db1ebacd26,void 0,[settings,settingCount])}
function CTParagraphStyleCreateCopy(paragraphStyle){return $callSDK0(0xce728469dfd29,void 0,[paragraphStyle])}
function CTParagraphStyleGetTypeID(){return $callSDK0(0x67e62fdde6fa2,void 0,[])}
function CTParagraphStyleGetValueForSpecifier(paragraphStyle,spec,valueBufferSize,valueBuffer){return $callSDK0(0xcd9e11233dd92,void 0,[paragraphStyle,spec,valueBufferSize,valueBuffer])}
function CTRubyAnnotationCreateCopy(rubyAnnotation){return $callSDK0(0xee9a27a532d88,void 0,[rubyAnnotation])}
function CTRubyAnnotationCreateWithAttributes(alignment,overhang,position,string,attributes){return $callSDK0(0xdd9d3a0b33742,void 0,[alignment,overhang,position,string,attributes])}
function CTRubyAnnotationGetAlignment(rubyAnnotation){return $callSDK0(0xc3b40c329fcf6,void 0,[rubyAnnotation])}
function CTRubyAnnotationGetOverhang(rubyAnnotation){return $callSDK0(617861379705072,void 0,[rubyAnnotation])}
function CTRubyAnnotationGetSizeFactor(rubyAnnotation){return $callSDK0(0xfb74e5b273bf0,void 0,[rubyAnnotation])}
function CTRubyAnnotationGetTextForPosition(rubyAnnotation,position){return $callSDK0(0xf812c6449f93d,void 0,[rubyAnnotation,position])}
function CTRubyAnnotationGetTypeID(){return $callSDK0(0xac74c25f313ce,void 0,[])}
function CTRunDelegateCreate(callbacks,refCon){return $callSDK0(38544188024961,void 0,[callbacks,refCon])}
function CTRunDelegateGetRefCon(runDelegate){return $callSDK0(402231878332975,void 0,[runDelegate])}
function CTRunDelegateGetTypeID(){return $callSDK0(0xa7a8ac67a147a,void 0,[])}
function CTRunDraw(run,context,range){return $callSDK0(0xa9e347461d8fa,void 0,[run,context,range])}
function CTRunGetAdvances(run,range,buffer){return $callSDK0(0x39f902437d1aa,void 0,[run,range,buffer])}
function CTRunGetAdvancesPtr(run){return $callSDK0(0x459a8d723102f,void 0,[run])}
function CTRunGetAttributes(run){return $callSDK0(0x5af1bad6c4224,void 0,[run])}
function CTRunGetBaseAdvancesAndOrigins(runRef,range,advancesBuffer,originsBuffer){return $callSDK0(396308986279273,void 0,[runRef,range,advancesBuffer,originsBuffer])}
function CTRunGetGlyphCount(run){return $callSDK0(0xc22786322bc64,void 0,[run])}
function CTRunGetGlyphs(run,range,buffer){return $callSDK0(643685948312029,void 0,[run,range,buffer])}
function CTRunGetGlyphsPtr(run){return $callSDK0(0x49c461b79d100,void 0,[run])}
function CTRunGetImageBounds(run,context,range){return $callSDK0(0x47cefdc313f28,void 0,[run,context,range])}
function CTRunGetPositions(run,range,buffer){return $callSDK0(0x9c7258a2f6cbe,void 0,[run,range,buffer])}
function CTRunGetPositionsPtr(run){return $callSDK0(757344319868699,void 0,[run])}
function CTRunGetStatus(run){return $callSDK0(87899336757273,void 0,[run])}
function CTRunGetStringIndices(run,range,buffer){return $callSDK0(0xa72e5c784ba89,void 0,[run,range,buffer])}
function CTRunGetStringIndicesPtr(run){return $callSDK0(0x9996b5a81c492,void 0,[run])}
function CTRunGetStringRange(run){return $callSDK0(0x776fb5eca4eb,void 0,[run])}
function CTRunGetTextMatrix(run){return $callSDK0(0x4fee4d0c5ce24,void 0,[run])}
function CTRunGetTypeID(){return $callSDK0(0xbe9322f748f5d,void 0,[])}
function CTRunGetTypographicBounds(run,range,ascent,descent,leading){return $callSDK0(0x9026e1ccc0285,void 0,[run,range,ascent,descent,leading])}
function CTTextTabCreate(alignment,location,options){return $callSDK0(0x48bc15c0ccc29,void 0,[alignment,location,options])}
function CTTextTabGetAlignment(tab){return $callSDK0(0x44689c98a706a,void 0,[tab])}
function CTTextTabGetLocation(tab){return $callSDK0(569190797194391,void 0,[tab])}
function CTTextTabGetOptions(tab){return $callSDK0(0xbd2e0b4ae000f,void 0,[tab])}
function CTTextTabGetTypeID(){return $callSDK0(940513010783859,void 0,[])}
function CTTypesetterCreateLine(typesetter,stringRange){return $callSDK0(699905407669066,void 0,[typesetter,stringRange])}
function CTTypesetterCreateLineWithOffset(typesetter,stringRange,offset){return $callSDK0(0x4b087b89be1ee,void 0,[typesetter,stringRange,offset])}
function CTTypesetterCreateWithAttributedString(string){return $callSDK0(0x6fa3133d5c71c,void 0,[string])}
function CTTypesetterCreateWithAttributedStringAndOptions(string,options){return $callSDK0(0x85ad87c41fab,void 0,[string,options])}
function CTTypesetterGetTypeID(){return $callSDK0(713706046575119,void 0,[])}
function CTTypesetterSuggestClusterBreak(typesetter,startIndex,width){return $callSDK0(0x5f5bd42d61ea6,void 0,[typesetter,startIndex,width])}
function CTTypesetterSuggestClusterBreakWithOffset(typesetter,startIndex,width,offset){return $callSDK0(0xfb27227ace4c,void 0,[typesetter,startIndex,width,offset])}
function CTTypesetterSuggestLineBreak(typesetter,startIndex,width){return $callSDK0(0xbde48fb4ab852,void 0,[typesetter,startIndex,width])}
function CTTypesetterSuggestLineBreakWithOffset(typesetter,startIndex,width,offset){return $callSDK0(0x65d630ac6eac1,void 0,[typesetter,startIndex,width,offset])}
const cmapFontTableTag=$callSDK0(0xbada069296ec8,void 0,[]);
const descriptorFontTableTag=$callSDK0(0x40c8e86826286,void 0,[]);
const featureFontTableTag=$callSDK0(0xaa3c695cfffe2,void 0,[]);
const kANKRCurrentVersion=$callSDK0(0xafd30e7cff62a,void 0,[]);
const kAllTypeFeaturesOffSelector=$callSDK0(0x7320ccd9558e4,void 0,[]);
const kAllTypeFeaturesOnSelector=$callSDK0(425262211357414,void 0,[]);
const kAllTypographicFeaturesType=$callSDK0(580359828970517,void 0,[]);
const kAlternateKanaType=$callSDK0(0xf18afae39e44f,void 0,[]);
const kAnnotationType=$callSDK0(678143075142759,void 0,[]);
const kCJKRomanSpacingType=$callSDK0(0xffc6cc7f63614,void 0,[]);
const kCJKSymbolAlternativesType=$callSDK0(0x7de585bca298c,void 0,[]);
const kCJKVerticalRomanPlacementType=$callSDK0(0xe2530b0d48be1,void 0,[]);
const kCaseSensitiveLayoutType=$callSDK0(712244430745218,void 0,[]);
const kCharacterAlternativesType=$callSDK0(684059563868449,void 0,[]);
const kCharacterShapeType=$callSDK0(0xc50dac90279f9,void 0,[]);
const kContextualAlternatesType=$callSDK0(0x402f7e4787f0e,void 0,[]);
const kCursiveConnectionType=$callSDK0(0x743a9b97688ae,void 0,[]);
const kDesignComplexityType=$callSDK0(0x87d0f4153f172,void 0,[]);
const kDiacriticsType=$callSDK0(0xb80510e37f871,void 0,[]);
const kFractionsType=$callSDK0(0xfbab6455b6ced,void 0,[]);
const kIdeographicAlternativesType=$callSDK0(763045703412094,void 0,[]);
const kIdeographicSpacingType=$callSDK0(0xfd7ca4abfa494,void 0,[]);
const kItalicCJKRomanType=$callSDK0(0xb532669c3b964,void 0,[]);
const kKanaSpacingType=$callSDK0(0x42b1f1855ef6b,void 0,[]);
const kLanguageTagType=$callSDK0(0xb2b29ed87cc97,void 0,[]);
const kLastFeatureType=$callSDK0(0xc5ac49bd9a4a6,void 0,[]);
const kLetterCaseType=$callSDK0(672670943817420,void 0,[]);
const kLigaturesType=$callSDK0(0xf03c906c705ee,void 0,[]);
const kLinguisticRearrangementType=$callSDK0(0xec7f1a8e8097c,void 0,[]);
const kLowerCaseType=$callSDK0(0xe403ca60bef31,void 0,[]);
const kMathematicalExtrasType=$callSDK0(0x68cfbe96c7943,void 0,[]);
const kNumberCaseType=$callSDK0(0x7003df9dbab0d,void 0,[]);
const kNumberSpacingType=$callSDK0(0xd0623eaf99be7,void 0,[]);
const kOrnamentSetsType=$callSDK0(0x9dc68dd40b1dd,void 0,[]);
const kOverlappingCharactersType=$callSDK0(0xfc74bad5d24ae,void 0,[]);
const kRubyKanaType=$callSDK0(0xf296d10ef49d,void 0,[]);
const kSmartSwashType=$callSDK0(0x6f3dda1680d2e,void 0,[]);
const kStyleOptionsType=$callSDK0(868730256560702,void 0,[]);
const kStylisticAlternativesType=$callSDK0(0xef27183691641,void 0,[]);
const kTextSpacingType=$callSDK0(0x78c5e750e83fa,void 0,[]);
const kTransliterationType=$callSDK0(0xb7c68d6ba5cbc,void 0,[]);
const kTypographicExtrasType=$callSDK0(0xb7df355850b0f,void 0,[]);
const kUnicodeDecompositionType=$callSDK0(43255980579714,void 0,[]);
const kUpperCaseType=$callSDK0(0x7500586f2aa90,void 0,[]);
const kVerticalPositionType=$callSDK0(0xe54902951ca3d,void 0,[]);
const kVerticalSubstitutionType=$callSDK0(0xdaf0120b9b626,void 0,[]);
const kAlternateHorizKanaOffSelector=$callSDK0(0xc1dc38db986f2,void 0,[]);
const kAlternateHorizKanaOnSelector=$callSDK0(746847467189317,void 0,[]);
const kAlternateVertKanaOffSelector=$callSDK0(0x69689d60c811d,void 0,[]);
const kAlternateVertKanaOnSelector=$callSDK0(0xd6123c394c459,void 0,[]);
const kBSLNHangingBaseline=$callSDK0(0x3d979e4cb7d0a,void 0,[]);
const kBSLNIdeographicCenterBaseline=$callSDK0(0xd862452f7178b,void 0,[]);
const kBSLNIdeographicHighBaseline=$callSDK0(0xc42e40492ca4c,void 0,[]);
const kBSLNIdeographicLowBaseline=$callSDK0(0xe9af080dee973,void 0,[]);
const kBSLNLastBaseline=$callSDK0(725306081571263,void 0,[]);
const kBSLNMathBaseline=$callSDK0(0xda341f7fc2c9e,void 0,[]);
const kBSLNNoBaseline=$callSDK0(0x937f0dcdedd0c,void 0,[]);
const kBSLNNoBaselineOverride=$callSDK0(624560260753614,void 0,[]);
const kBSLNNumBaselineClasses=$callSDK0(0xf9e74b8fd97e0,void 0,[]);
const kBSLNRomanBaseline=$callSDK0(0xe0e593100c231,void 0,[]);
const kBSLNControlPointFormatNoMap=$callSDK0(0x82c2790e6103d,void 0,[]);
const kBSLNControlPointFormatWithMap=$callSDK0(0xbbb98fe4cb4e3,void 0,[]);
const kBSLNCurrentVersion=$callSDK0(718317780120751,void 0,[]);
const kBSLNDistanceFormatNoMap=$callSDK0(0x3f5330d25a554,void 0,[]);
const kBSLNDistanceFormatWithMap=$callSDK0(850431918150413,void 0,[]);
const kBSLNTag=$callSDK0(0x666b29cdb3064,void 0,[]);
const kCJKVerticalRomanCenteredSelector=$callSDK0(461893493831888,void 0,[]);
const kCJKVerticalRomanHBaselineSelector=$callSDK0(0xc23becf5504e9,void 0,[]);
const kCTFontClassMaskShift=$callSDK0(0x67ece90fa2e45,void 0,[]);
const kCTFontPriorityComputer=$callSDK0(0x48cd31bd83bb7,void 0,[]);
const kCTFontPriorityDynamic=$callSDK0(0xdff2dee5f0b41,void 0,[]);
const kCTFontPriorityNetwork=$callSDK0(0xe136d903d9f78,void 0,[]);
const kCTFontPriorityProcess=$callSDK0(0x92259799f831f,void 0,[]);
const kCTFontPrioritySystem=$callSDK0(0xb066d381f0229,void 0,[]);
const kCTFontPriorityUser=$callSDK0(0xfa08859ecefb6,void 0,[]);
const kCTFontTableAcnt=$callSDK0(0xa2a1ec8e33416,void 0,[]);
const kCTFontTableAnkr=$callSDK0(0x950f2fa85f9a0,void 0,[]);
const kCTFontTableAvar=$callSDK0(0x468f50d45123e,void 0,[]);
const kCTFontTableBASE=$callSDK0(0x3c9887769c290,void 0,[]);
const kCTFontTableBdat=$callSDK0(0xea9829ba1fc69,void 0,[]);
const kCTFontTableBhed=$callSDK0(0x3975cedd03332,void 0,[]);
const kCTFontTableBloc=$callSDK0(0xf130a257d5611,void 0,[]);
const kCTFontTableBsln=$callSDK0(0x9e3a8fdd687ea,void 0,[]);
const kCTFontTableCBDT=$callSDK0(694831855843306,void 0,[]);
const kCTFontTableCBLC=$callSDK0(0x87a9198458022,void 0,[]);
const kCTFontTableCFF2=$callSDK0(519650347954687,void 0,[]);
const kCTFontTableCFF=$callSDK0(0x909b50fe1795d,void 0,[]);
const kCTFontTableCOLR=$callSDK0(0xcb31cbc0a73df,void 0,[]);
const kCTFontTableCPAL=$callSDK0(0xd3a3d63fd274d,void 0,[]);
const kCTFontTableCidg=$callSDK0(0xab687e9ff0348,void 0,[]);
const kCTFontTableCmap=$callSDK0(0x9989a3a9ba4e5,void 0,[]);
const kCTFontTableCvar=$callSDK0(616323658900467,void 0,[]);
const kCTFontTableCvt=$callSDK0(803213803989311,void 0,[]);
const kCTFontTableDSIG=$callSDK0(0xc8c1230ebb72d,void 0,[]);
const kCTFontTableEBDT=$callSDK0(0x95223471222c,void 0,[]);
const kCTFontTableEBLC=$callSDK0(79886730884256,void 0,[]);
const kCTFontTableEBSC=$callSDK0(0x957673b8c55a8,void 0,[]);
const kCTFontTableFdsc=$callSDK0(0xdfc9845d353b4,void 0,[]);
const kCTFontTableFeat=$callSDK0(739205623592963,void 0,[]);
const kCTFontTableFmtx=$callSDK0(0x64d8db4e0a68f,void 0,[]);
const kCTFontTableFond=$callSDK0(976574918634057,void 0,[]);
const kCTFontTableFpgm=$callSDK0(0x8f4a7471bb833,void 0,[]);
const kCTFontTableFvar=$callSDK0(0x5cdcc78a099f7,void 0,[]);
const kCTFontTableGDEF=$callSDK0(0xad6784f5a73b4,void 0,[]);
const kCTFontTableGPOS=$callSDK0(0xe2f76d7db0713,void 0,[]);
const kCTFontTableGSUB=$callSDK0(0xfd2893048a2bb,void 0,[]);
const kCTFontTableGasp=$callSDK0(0xbef6676c7282,void 0,[]);
const kCTFontTableGlyf=$callSDK0(0x3c03c00227c33,void 0,[]);
const kCTFontTableGvar=$callSDK0(0x3f042557b6585,void 0,[]);
const kCTFontTableHVAR=$callSDK0(0xae07dd8e9b803,void 0,[]);
const kCTFontTableHdmx=$callSDK0(0xcf132b4056393,void 0,[]);
const kCTFontTableHead=$callSDK0(0xb3fb97c246d52,void 0,[]);
const kCTFontTableHhea=$callSDK0(0x6dcf580af572c,void 0,[]);
const kCTFontTableHmtx=$callSDK0(0x793b101c7ce0,void 0,[]);
const kCTFontTableHsty=$callSDK0(0xa2cb9cec8427c,void 0,[]);
const kCTFontTableJSTF=$callSDK0(0xa185de57e3cd5,void 0,[]);
const kCTFontTableJust=$callSDK0(0xc8575c38cebff,void 0,[]);
const kCTFontTableKern=$callSDK0(0x584028e004370,void 0,[]);
const kCTFontTableKerx=$callSDK0(0x5bf7600d0350,void 0,[]);
const kCTFontTableLTSH=$callSDK0(0xe6d8cd3cfd9c1,void 0,[]);
const kCTFontTableLcar=$callSDK0(0x86733b63f8eb4,void 0,[]);
const kCTFontTableLoca=$callSDK0(516124911907511,void 0,[]);
const kCTFontTableLtag=$callSDK0(0x48ef1bc42a5d8,void 0,[]);
const kCTFontTableMATH=$callSDK0(0x7a98aaddffdc9,void 0,[]);
const kCTFontTableMERG=$callSDK0(0x4a09121efe0aa,void 0,[]);
const kCTFontTableMVAR=$callSDK0(0x9659870ac58f0,void 0,[]);
const kCTFontTableMaxp=$callSDK0(0x7884e843e5027,void 0,[]);
const kCTFontTableMeta=$callSDK0(0xd90ab32159981,void 0,[]);
const kCTFontTableMort=$callSDK0(0x490f6cd03c02b,void 0,[]);
const kCTFontTableMorx=$callSDK0(0xbf6395b058fbc,void 0,[]);
const kCTFontTableName=$callSDK0(0xc913efc2bc107,void 0,[]);
const kCTFontTableOS2=$callSDK0(0xac21549581c5a,void 0,[]);
const kCTFontTableOpbd=$callSDK0(0x868a96054614c,void 0,[]);
const kCTFontTablePCLT=$callSDK0(0xe946df69b26fa,void 0,[]);
const kCTFontTablePost=$callSDK0(0x4f5564563cd51,void 0,[]);
const kCTFontTablePrep=$callSDK0(0xffa7108ee71b0,void 0,[]);
const kCTFontTableProp=$callSDK0(0xed0d0b2592c0b,void 0,[]);
const kCTFontTableSTAT=$callSDK0(0x42b02a99bab61,void 0,[]);
const kCTFontTableSVG=$callSDK0(0x7cb0e70077b8f,void 0,[]);
const kCTFontTableSbit=$callSDK0(512671829677972,void 0,[]);
const kCTFontTableSbix=$callSDK0(0x85f2de0cfd168,void 0,[]);
const kCTFontTableTrak=$callSDK0(0xf0e9e2e962caf,void 0,[]);
const kCTFontTableVDMX=$callSDK0(0x81fe171723545,void 0,[]);
const kCTFontTableVORG=$callSDK0(0xf2a99bed3e2e2,void 0,[]);
const kCTFontTableVVAR=$callSDK0(0xa6cb07c5dbe70,void 0,[]);
const kCTFontTableVhea=$callSDK0(360485110867441,void 0,[]);
const kCTFontTableVmtx=$callSDK0(0x9bef28bf40a0f,void 0,[]);
const kCTFontTableXref=$callSDK0(0xf6de7f0e5d7b6,void 0,[]);
const kCTFontTableZapf=$callSDK0(445047456844202,void 0,[]);
const kCTRunDelegateCurrentVersion=$callSDK0(0x716dc7092b572,void 0,[]);
const kCTRunDelegateVersion1=$callSDK0(0xefdad95e334c,void 0,[]);
const kCTWritingDirectionEmbedding=$callSDK0(0xbaa854c5ea851,void 0,[]);
const kCTWritingDirectionOverride=$callSDK0(0xb11b4b4276a98,void 0,[]);
const kCanonicalCompositionOffSelector=$callSDK0(0x561de377808a7,void 0,[]);
const kCanonicalCompositionOnSelector=$callSDK0(0xc6c5aa9064f9f,void 0,[]);
const kCompatibilityCompositionOffSelector=$callSDK0(0x975ebc243361a,void 0,[]);
const kCompatibilityCompositionOnSelector=$callSDK0(0xb5959f1c181d4,void 0,[]);
const kTranscodingCompositionOffSelector=$callSDK0(0x3bcb8262ff66d,void 0,[]);
const kTranscodingCompositionOnSelector=$callSDK0(0x8acd0e96895eb,void 0,[]);
const kCaseSensitiveLayoutOffSelector=$callSDK0(0x64d9b3110534d,void 0,[]);
const kCaseSensitiveLayoutOnSelector=$callSDK0(0x939b6dcf4b8bf,void 0,[]);
const kCaseSensitiveSpacingOffSelector=$callSDK0(0x7d91544b92986,void 0,[]);
const kCaseSensitiveSpacingOnSelector=$callSDK0(815387422754460,void 0,[]);
const kContextualAlternatesOffSelector=$callSDK0(0xe9584f50ff0fb,void 0,[]);
const kContextualAlternatesOnSelector=$callSDK0(789696793137391,void 0,[]);
const kContextualSwashAlternatesOffSelector=$callSDK0(0xa977a63ffc556,void 0,[]);
const kContextualSwashAlternatesOnSelector=$callSDK0(0x4366038c7df8d,void 0,[]);
const kSwashAlternatesOffSelector=$callSDK0(0xfb20d59872c4b,void 0,[]);
const kSwashAlternatesOnSelector=$callSDK0(0xe1a0ebddeafa4,void 0,[]);
const kDefaultLowerCaseSelector=$callSDK0(0x8d031f05005c0,void 0,[]);
const kLowerCasePetiteCapsSelector=$callSDK0(0xe56f3aafb19ba,void 0,[]);
const kLowerCaseSmallCapsSelector=$callSDK0(0xeebe82c8f036b,void 0,[]);
const kDefaultUpperCaseSelector=$callSDK0(0x6b0697eef3ba0,void 0,[]);
const kUpperCasePetiteCapsSelector=$callSDK0(0x4ed4f68085dca,void 0,[]);
const kUpperCaseSmallCapsSelector=$callSDK0(0x8613081825494,void 0,[]);
const kDesignLevel1Selector=$callSDK0(0xb24330e88b0f3,void 0,[]);
const kDesignLevel2Selector=$callSDK0(0xe152cac15c272,void 0,[]);
const kDesignLevel3Selector=$callSDK0(0xb1d615e2eb48d,void 0,[]);
const kDesignLevel4Selector=$callSDK0(586750971091097,void 0,[]);
const kDesignLevel5Selector=$callSDK0(0x5fcd69d721c65,void 0,[]);
const kFontCopyrightName=$callSDK0(459020996101035,void 0,[]);
const kFontDescriptionName=$callSDK0(0x8c367ed5005fd,void 0,[]);
const kFontDesignerName=$callSDK0(0x4d08ded9beb67,void 0,[]);
const kFontDesignerURLName=$callSDK0(0x7bb1f1df20340,void 0,[]);
const kFontFamilyName=$callSDK0(0xb7799d4268fd3,void 0,[]);
const kFontFullName=$callSDK0(0xc96085652a386,void 0,[]);
const kFontLastReservedName=$callSDK0(0x39c6cc5e6118a,void 0,[]);
const kFontLicenseDescriptionName=$callSDK0(0xfd5429a8311e,void 0,[]);
const kFontLicenseInfoURLName=$callSDK0(0xc5718e43efc1b,void 0,[]);
const kFontMacCompatibleFullName=$callSDK0(0xea250ae32d72d,void 0,[]);
const kFontManufacturerName=$callSDK0(0xad12861fbb2cf,void 0,[]);
const kFontPostScriptCIDName=$callSDK0(0xe9337380cebfa,void 0,[]);
const kFontPostscriptName=$callSDK0(0xbf6e96d356bed,void 0,[]);
const kFontPreferredFamilyName=$callSDK0(0x57192e74758cc,void 0,[]);
const kFontPreferredSubfamilyName=$callSDK0(0xcc2fd1e619e37,void 0,[]);
const kFontSampleTextName=$callSDK0(506382755107816,void 0,[]);
const kFontStyleName=$callSDK0(0x7f2e770209293,void 0,[]);
const kFontTrademarkName=$callSDK0(0x63bd0b943ae0,void 0,[]);
const kFontUniqueName=$callSDK0(608702717922339,void 0,[]);
const kFontVendorURLName=$callSDK0(0x941dc1c716ae4,void 0,[]);
const kFontVersionName=$callSDK0(0xbf7abdc27654b,void 0,[]);
const kFontCustom16BitScript=$callSDK0(0x3e88957880c79,void 0,[]);
const kFontCustom816BitScript=$callSDK0(0xc9de8e6ddc01f,void 0,[]);
const kFontCustom8BitScript=$callSDK0(990465605369268,void 0,[]);
const kFontAlbanianLanguage=$callSDK0(0x704c57b16dc8d,void 0,[]);
const kFontAmharicLanguage=$callSDK0(0xbf0a80b1967b5,void 0,[]);
const kFontArabicLanguage=$callSDK0(0xbb71591f01eee,void 0,[]);
const kFontArmenianLanguage=$callSDK0(0xc4766922d2f5f,void 0,[]);
const kFontAssameseLanguage=$callSDK0(0xeced795c85c80,void 0,[]);
const kFontAymaraLanguage=$callSDK0(348887282277963,void 0,[]);
const kFontAzerbaijanArLanguage=$callSDK0(0x759317d1e91e2,void 0,[]);
const kFontAzerbaijaniLanguage=$callSDK0(0xb108b1a3ca407,void 0,[]);
const kFontBasqueLanguage=$callSDK0(0x44bff6b8dd5ba,void 0,[]);
const kFontBengaliLanguage=$callSDK0(0xd3b6c361881e6,void 0,[]);
const kFontBulgarianLanguage=$callSDK0(0x67020531b968e,void 0,[]);
const kFontBurmeseLanguage=$callSDK0(298172655772568,void 0,[]);
const kFontByelorussianLanguage=$callSDK0(0xf942e135f630c,void 0,[]);
const kFontCatalanLanguage=$callSDK0(0xce1b82082978,void 0,[]);
const kFontChewaLanguage=$callSDK0(0x40cfc94bcfe03,void 0,[]);
const kFontCroatianLanguage=$callSDK0(0x9fd8c88cff621,void 0,[]);
const kFontCzechLanguage=$callSDK0(481640524256232,void 0,[]);
const kFontDanishLanguage=$callSDK0(0x61499ef96833b,void 0,[]);
const kFontDutchLanguage=$callSDK0(0xd89917525bdcb,void 0,[]);
const kFontDzongkhaLanguage=$callSDK0(0xa33a63dcb1dd1,void 0,[]);
const kFontEnglishLanguage=$callSDK0(0x983858715edbc,void 0,[]);
const kFontEsperantoLanguage=$callSDK0(453882325706397,void 0,[]);
const kFontEstonianLanguage=$callSDK0(50994754566937,void 0,[]);
const kFontFaeroeseLanguage=$callSDK0(0xd50cd6d89ddbe,void 0,[]);
const kFontFarsiLanguage=$callSDK0(0x556128bce08c7,void 0,[]);
const kFontFinnishLanguage=$callSDK0(0x496f64c0906c9,void 0,[]);
const kFontFlemishLanguage=$callSDK0(58715507171318,void 0,[]);
const kFontFrenchLanguage=$callSDK0(0x991605e2f87e3,void 0,[]);
const kFontGallaLanguage=$callSDK0(0xc908a49c58e12,void 0,[]);
const kFontGeorgianLanguage=$callSDK0(0x92edbc44f1e88,void 0,[]);
const kFontGermanLanguage=$callSDK0(0xfd9009b052037,void 0,[]);
const kFontGreekLanguage=$callSDK0(0xebe2d4cfdcb78,void 0,[]);
const kFontGuaraniLanguage=$callSDK0(0xd3cd4f405b44a,void 0,[]);
const kFontGujaratiLanguage=$callSDK0(0x63be6792fad0,void 0,[]);
const kFontHebrewLanguage=$callSDK0(0xf831faf4066b4,void 0,[]);
const kFontHindiLanguage=$callSDK0(0x5e8c0941dc576,void 0,[]);
const kFontHungarianLanguage=$callSDK0(0xba5dfd79f6e1c,void 0,[]);
const kFontIcelandicLanguage=$callSDK0(0x706041e55e2fb,void 0,[]);
const kFontIndonesianLanguage=$callSDK0(770139907350786,void 0,[]);
const kFontIrishLanguage=$callSDK0(0x9f3e733ff0e91,void 0,[]);
const kFontItalianLanguage=$callSDK0(0xdb83c6d185241,void 0,[]);
const kFontJapaneseLanguage=$callSDK0(0xcc1f10d65f682,void 0,[]);
const kFontJavaneseRomLanguage=$callSDK0(0x9160a88b11f9c,void 0,[]);
const kFontKannadaLanguage=$callSDK0(0x850284d6e27cc,void 0,[]);
const kFontKashmiriLanguage=$callSDK0(0xcdf2256156ed9,void 0,[]);
const kFontKazakhLanguage=$callSDK0(0x9b5cd3bd6e8ea,void 0,[]);
const kFontKhmerLanguage=$callSDK0(0x90646a2efa0df,void 0,[]);
const kFontKirghizLanguage=$callSDK0(0x564330a8464e5,void 0,[]);
const kFontKoreanLanguage=$callSDK0(0x690463f212478,void 0,[]);
const kFontKurdishLanguage=$callSDK0(0x718b9812336cb,void 0,[]);
const kFontLaoLanguage=$callSDK0(0x773651c6c84e2,void 0,[]);
const kFontLappishLanguage=$callSDK0(0x5bd79504a7610,void 0,[]);
const kFontLatinLanguage=$callSDK0(0x51b553d2d23fa,void 0,[]);
const kFontLatvianLanguage=$callSDK0(0xc8612689b367d,void 0,[]);
const kFontLettishLanguage=$callSDK0(850285410665665,void 0,[]);
const kFontLithuanianLanguage=$callSDK0(769414409676260,void 0,[]);
const kFontMacedonianLanguage=$callSDK0(0x89c83e0740a92,void 0,[]);
const kFontMalagasyLanguage=$callSDK0(0x8eb8f7c096418,void 0,[]);
const kFontMalayArabicLanguage=$callSDK0(0xdf0e8381105dd,void 0,[]);
const kFontMalayRomanLanguage=$callSDK0(623621558860352,void 0,[]);
const kFontMalayalamLanguage=$callSDK0(0x710cf5dacefae,void 0,[]);
const kFontMalteseLanguage=$callSDK0(0x68561397df66,void 0,[]);
const kFontMarathiLanguage=$callSDK0(0x58b682a0fa7c1,void 0,[]);
const kFontMoldavianLanguage=$callSDK0(0x8b663c4493cb,void 0,[]);
const kFontMongolianCyrLanguage=$callSDK0(829785611996814,void 0,[]);
const kFontMongolianLanguage=$callSDK0(0xa0811b9a8209b,void 0,[]);
const kFontNepaliLanguage=$callSDK0(0xec71f147b2997,void 0,[]);
const kFontNorwegianLanguage=$callSDK0(0xe3234e0848e15,void 0,[]);
const kFontOriyaLanguage=$callSDK0(0xba4605e12fd5d,void 0,[]);
const kFontOromoLanguage=$callSDK0(0x445d3bb251e37,void 0,[]);
const kFontPashtoLanguage=$callSDK0(0x5efb7e102a86a,void 0,[]);
const kFontPersianLanguage=$callSDK0(50274548502177,void 0,[]);
const kFontPolishLanguage=$callSDK0(0xb9414028a97f8,void 0,[]);
const kFontPortugueseLanguage=$callSDK0(0x6a17911511430,void 0,[]);
const kFontPunjabiLanguage=$callSDK0(0x5b00ac4cad6d9,void 0,[]);
const kFontQuechuaLanguage=$callSDK0(0x9e5ecf69a8dc3,void 0,[]);
const kFontRomanianLanguage=$callSDK0(878882545534503,void 0,[]);
const kFontRuandaLanguage=$callSDK0(0xa4c889eb1176a,void 0,[]);
const kFontRundiLanguage=$callSDK0(0x9f9cb54d4a1b5,void 0,[]);
const kFontRussianLanguage=$callSDK0(0x8919fa93426d3,void 0,[]);
const kFontSaamiskLanguage=$callSDK0(0x65314a5c0a00f,void 0,[]);
const kFontSanskritLanguage=$callSDK0(0xdb195f598fd11,void 0,[]);
const kFontSerbianLanguage=$callSDK0(0x4838bf81da007,void 0,[]);
const kFontSimpChineseLanguage=$callSDK0(0xfe6eeb5328a12,void 0,[]);
const kFontSindhiLanguage=$callSDK0(994335277050467,void 0,[]);
const kFontSinhaleseLanguage=$callSDK0(0xfe0be62939285,void 0,[]);
const kFontSlovakLanguage=$callSDK0(415923468265824,void 0,[]);
const kFontSlovenianLanguage=$callSDK0(0x5664e3ca9d4b8,void 0,[]);
const kFontSomaliLanguage=$callSDK0(0xf3286434569de,void 0,[]);
const kFontSpanishLanguage=$callSDK0(0x57732a81841aa,void 0,[]);
const kFontSundaneseRomLanguage=$callSDK0(771995598729748,void 0,[]);
const kFontSwahiliLanguage=$callSDK0(0xdbd4064a2ef99,void 0,[]);
const kFontSwedishLanguage=$callSDK0(747049320790618,void 0,[]);
const kFontTagalogLanguage=$callSDK0(79548684762834,void 0,[]);
const kFontTajikiLanguage=$callSDK0(679042838350443,void 0,[]);
const kFontTamilLanguage=$callSDK0(0x579069c8c6c86,void 0,[]);
const kFontTatarLanguage=$callSDK0(0xc34345545f297,void 0,[]);
const kFontTeluguLanguage=$callSDK0(0xe69eb0204f294,void 0,[]);
const kFontThaiLanguage=$callSDK0(563717315271711,void 0,[]);
const kFontTibetanLanguage=$callSDK0(0xe29d5627bb11d,void 0,[]);
const kFontTigrinyaLanguage=$callSDK0(0xf4a2e9df78ab9,void 0,[]);
const kFontTradChineseLanguage=$callSDK0(0x6d9f1ad762e39,void 0,[]);
const kFontTurkishLanguage=$callSDK0(0xf0b8b3cbbd32d,void 0,[]);
const kFontTurkmenLanguage=$callSDK0(0x49ccc30fd5f6c,void 0,[]);
const kFontUighurLanguage=$callSDK0(0xbeccde24bb201,void 0,[]);
const kFontUkrainianLanguage=$callSDK0(0x87f1e318d2082,void 0,[]);
const kFontUrduLanguage=$callSDK0(0xf0e539eebbedf,void 0,[]);
const kFontUzbekLanguage=$callSDK0(0xce72f1bc07b7e,void 0,[]);
const kFontVietnameseLanguage=$callSDK0(0xc5184d1cb7380,void 0,[]);
const kFontWelshLanguage=$callSDK0(0x951dbdd02f52e,void 0,[]);
const kFontYiddishLanguage=$callSDK0(0x9ce762857535,void 0,[]);
const kFontMicrosoftStandardScript=$callSDK0(0xd621f69ff14c7,void 0,[]);
const kFontMicrosoftSymbolScript=$callSDK0(0x6a45c7919cdc1,void 0,[]);
const kFontMicrosoftUCS4Script=$callSDK0(0xb9192f62e5a9,void 0,[]);
const kFontNoNameCode=$callSDK0(0xe9cc26c80a2c2,void 0,[]);
const kFontNoLanguageCode=$callSDK0(0x859d8e9d86c99,void 0,[]);
const kFontNoPlatformCode=$callSDK0(0xfa04ede34162f,void 0,[]);
const kFontNoScriptCode=$callSDK0(0xe7a2ca3c000db,void 0,[]);
const kFontAmharicScript=$callSDK0(0xa48c4da70ac8d,void 0,[]);
const kFontArabicScript=$callSDK0(0xda664ac449373,void 0,[]);
const kFontArmenianScript=$callSDK0(0x7cd1fbb308d11,void 0,[]);
const kFontBengaliScript=$callSDK0(790732374099673,void 0,[]);
const kFontBurmeseScript=$callSDK0(0xf747d2fe491f,void 0,[]);
const kFontChineseScript=$callSDK0(317086310907791,void 0,[]);
const kFontCyrillicScript=$callSDK0(0xe86254ad6e853,void 0,[]);
const kFontDevanagariScript=$callSDK0(0x3dd9f31c409d6,void 0,[]);
const kFontEastEuropeanRomanScript=$callSDK0(0xed31f3b6f777e,void 0,[]);
const kFontEthiopicScript=$callSDK0(729264260187541,void 0,[]);
const kFontExtendedArabicScript=$callSDK0(435683465443700,void 0,[]);
const kFontGeezScript=$callSDK0(955634170733087,void 0,[]);
const kFontGeorgianScript=$callSDK0(0x872f0a33f665a,void 0,[]);
const kFontGreekScript=$callSDK0(0xf7093c7f4b7c4,void 0,[]);
const kFontGujaratiScript=$callSDK0(0xad10beea36aa8,void 0,[]);
const kFontGurmukhiScript=$callSDK0(0xa00799644a8c5,void 0,[]);
const kFontHebrewScript=$callSDK0(0xb691dbe7ca2d1,void 0,[]);
const kFontJapaneseScript=$callSDK0(0x7135578ab7ac1,void 0,[]);
const kFontKannadaScript=$callSDK0(22453815224097,void 0,[]);
const kFontKhmerScript=$callSDK0(0xbe3ddb230b8d9,void 0,[]);
const kFontKoreanScript=$callSDK0(0xc19e4d8b0d755,void 0,[]);
const kFontLaotianScript=$callSDK0(0xd6abaf1967dac,void 0,[]);
const kFontMalayalamScript=$callSDK0(992098966554498,void 0,[]);
const kFontMongolianScript=$callSDK0(760801473206984,void 0,[]);
const kFontOriyaScript=$callSDK0(0xdc81b63e3b214,void 0,[]);
const kFontRSymbolScript=$callSDK0(0x675d0881f6834,void 0,[]);
const kFontRomanScript=$callSDK0(657215646856926,void 0,[]);
const kFontRussian=$callSDK0(0xebc7fb0ae9b0e,void 0,[]);
const kFontSimpleChineseScript=$callSDK0(304923966746779,void 0,[]);
const kFontSindhiScript=$callSDK0(648375520586528,void 0,[]);
const kFontSinhaleseScript=$callSDK0(0x61d0029637c77,void 0,[]);
const kFontSlavicScript=$callSDK0(0xca9c2a8be7579,void 0,[]);
const kFontTamilScript=$callSDK0(0x605f68df72409,void 0,[]);
const kFontTeluguScript=$callSDK0(0x64c3c49cbfe51,void 0,[]);
const kFontThaiScript=$callSDK0(0x7d2beaa052be7,void 0,[]);
const kFontTibetanScript=$callSDK0(0xea6aaa8689ef1,void 0,[]);
const kFontTraditionalChineseScript=$callSDK0(0xd7b911935234f,void 0,[]);
const kFontUninterpretedScript=$callSDK0(0xb29b3b6b8e59e,void 0,[]);
const kFontVietnameseScript=$callSDK0(0x4f06f5c8c59d1,void 0,[]);
const kFontISO10646_1993Semantics=$callSDK0(0x8df68934be240,void 0,[]);
const kFontUnicodeDefaultSemantics=$callSDK0(0x713ab2b2846ff,void 0,[]);
const kFontUnicodeV1_1Semantics=$callSDK0(0xf0edc6cc8cc5f,void 0,[]);
const kFontUnicodeV2_0BMPOnlySemantics=$callSDK0(0x923431338cf2e,void 0,[]);
const kFontUnicodeV2_0FullCoverageSemantics=$callSDK0(0xb4336cf544220,void 0,[]);
const kFontUnicodeV4_0VariationSequenceSemantics=$callSDK0(0xb9bc330f48b95,void 0,[]);
const kFontUnicode_FullRepertoire=$callSDK0(0xf114220cb68af,void 0,[]);
const kFontCustomPlatform=$callSDK0(0x4af9ebff8e740,void 0,[]);
const kFontMacintoshPlatform=$callSDK0(991059251597947,void 0,[]);
const kFontMicrosoftPlatform=$callSDK0(750476441494490,void 0,[]);
const kFontReservedPlatform=$callSDK0(0xb86b75411a46f,void 0,[]);
const kFontUnicodePlatform=$callSDK0(798387956531533,void 0,[]);
const kFullWidthIdeographsSelector=$callSDK0(0x7afa2a2d799c3,void 0,[]);
const kHalfWidthIdeographsSelector=$callSDK0(0x9c849c150e5f3,void 0,[]);
const kProportionalIdeographsSelector=$callSDK0(0xea94307c0efa4,void 0,[]);
const kFullWidthKanaSelector=$callSDK0(0xde0ce6d45436a,void 0,[]);
const kProportionalKanaSelector=$callSDK0(0x509f348dce43d,void 0,[]);
const kDefaultCJKRomanSelector=$callSDK0(0x72172a491ab1b,void 0,[]);
const kFullWidthCJKRomanSelector=$callSDK0(0xad63caf66e62d,void 0,[]);
const kHalfWidthCJKRomanSelector=$callSDK0(0xf65b7d54c1c85,void 0,[]);
const kProportionalCJKRomanSelector=$callSDK0(0x723f69989f5df,void 0,[]);
const kAsteriskToMultiplyOffSelector=$callSDK0(0x3a1137c04ac76,void 0,[]);
const kAsteriskToMultiplyOnSelector=$callSDK0(0xce8c6857ace03,void 0,[]);
const kExponentsOffSelector=$callSDK0(0xc10b5f0061511,void 0,[]);
const kExponentsOnSelector=$callSDK0(0x8f933fdc3b33d,void 0,[]);
const kHyphenToMinusOffSelector=$callSDK0(0x678269a7316ac,void 0,[]);
const kHyphenToMinusOnSelector=$callSDK0(0x7761a27431036,void 0,[]);
const kInequalityLigaturesOffSelector=$callSDK0(667728841752090,void 0,[]);
const kInequalityLigaturesOnSelector=$callSDK0(0xf75e7c01eb079,void 0,[]);
const kMathematicalGreekOffSelector=$callSDK0(0xde24f5da0ae85,void 0,[]);
const kMathematicalGreekOnSelector=$callSDK0(63537480414478,void 0,[]);
const kSlashToDivideOffSelector=$callSDK0(518744342204469,void 0,[]);
const kSlashToDivideOnSelector=$callSDK0(0xe74faa8f4bd74,void 0,[]);
const kFormInterrobangOffSelector=$callSDK0(0xccdc08dc6cde0,void 0,[]);
const kFormInterrobangOnSelector=$callSDK0(0x78f9d34f4a69b,void 0,[]);
const kHyphenToEnDashOffSelector=$callSDK0(0x52864c138d1b2,void 0,[]);
const kHyphenToEnDashOnSelector=$callSDK0(0x39957a96b0e01,void 0,[]);
const kHyphensToEmDashOffSelector=$callSDK0(0x80ad1d22f1131,void 0,[]);
const kHyphensToEmDashOnSelector=$callSDK0(0x77375d61b6f3e,void 0,[]);
const kPeriodsToEllipsisOffSelector=$callSDK0(522850384637958,void 0,[]);
const kPeriodsToEllipsisOnSelector=$callSDK0(0xecd2aa2d8371c,void 0,[]);
const kSlashedZeroOffSelector=$callSDK0(0x721d3f27ec437,void 0,[]);
const kSlashedZeroOnSelector=$callSDK0(0xd70bae3edcbe8,void 0,[]);
const kSmartQuotesOffSelector=$callSDK0(0xd3a5ee6c00ec2,void 0,[]);
const kSmartQuotesOnSelector=$callSDK0(0xe7b8b135072a7,void 0,[]);
const kJUSTKashidaPriority=$callSDK0(0x403adfe154f52,void 0,[]);
const kJUSTLetterPriority=$callSDK0(0x614bcf142d8ea,void 0,[]);
const kJUSTNullPriority=$callSDK0(0x760d84760eb88,void 0,[]);
const kJUSTPriorityCount=$callSDK0(0x5812ae9459361,void 0,[]);
const kJUSTSpacePriority=$callSDK0(0x9148c9c8bf730,void 0,[]);
const kJUSTOverrideLimits=$callSDK0(0x520a70fc2f2fb,void 0,[]);
const kJUSTOverridePriority=$callSDK0(0xd0e3240581966,void 0,[]);
const kJUSTOverrideUnlimited=$callSDK0(0x3f50b741db232,void 0,[]);
const kJUSTPriorityMask=$callSDK0(0xf0ed5bba9e91,void 0,[]);
const kJUSTUnlimited=$callSDK0(0x60e745c7bb1d4,void 0,[]);
const kJUSTCurrentVersion=$callSDK0(74760462814351,void 0,[]);
const kJUSTStandardFormat=$callSDK0(810074805918378,void 0,[]);
const kJUSTTag=$callSDK0(0x73c40e5aed324,void 0,[]);
const kJUSTnoGlyphcode=$callSDK0(0xc3eb936e144d5,void 0,[]);
const kJUSTpcConditionalAddAction=$callSDK0(0x99ddeb1e2b8e2,void 0,[]);
const kJUSTpcDecompositionAction=$callSDK0(0x7c57efe88175b,void 0,[]);
const kJUSTpcDuctilityAction=$callSDK0(0x833927d1da8f5,void 0,[]);
const kJUSTpcGlyphRepeatAddAction=$callSDK0(0x97da48f7b7ff5,void 0,[]);
const kJUSTpcGlyphStretchAction=$callSDK0(0xe5085e95ff7dc,void 0,[]);
const kJUSTpcUnconditionalAddAction=$callSDK0(853448478776661,void 0,[]);
const kKERNCrossStreamResetNote=$callSDK0(0x9097e4910dbbb,void 0,[]);
const kKERNLineEndKerning=$callSDK0(620583362127733,void 0,[]);
const kKERNLineStart=$callSDK0(0xa4d67bd9a1229,void 0,[]);
const kKERNNoCrossKerning=$callSDK0(0x9f19d9a27117,void 0,[]);
const kKERNNoStakeNote=$callSDK0(671293667756789,void 0,[]);
const kKERNNotApplied=$callSDK0(0x6c12d348c05e7,void 0,[]);
const kKERNNotesRequested=$callSDK0(0x5066b82f55de1,void 0,[]);
const kKERNIndexArray=$callSDK0(0x9ec11f909dfdf,void 0,[]);
const kKERNOrderedList=$callSDK0(0xd6af7181fa277,void 0,[]);
const kKERNSimpleArray=$callSDK0(0xb0d2f94e5acbb,void 0,[]);
const kKERNStateTable=$callSDK0(671471259499862,void 0,[]);
const kKERNCrossStream=$callSDK0(0x6be018e4938e9,void 0,[]);
const kKERNCurrentVersion=$callSDK0(0x8e31e0543e76d,void 0,[]);
const kKERNFormatMask=$callSDK0(0x7070498cfd08e,void 0,[]);
const kKERNResetCrossStream=$callSDK0(0xcee00a26d6dca,void 0,[]);
const kKERNTag=$callSDK0(0x477e045c734a1,void 0,[]);
const kKERNUnusedBits=$callSDK0(0x8df34d188433f,void 0,[]);
const kKERNVariation=$callSDK0(0xc4f03e87ccf9,void 0,[]);
const kKERNVertical=$callSDK0(0xcfd45d79974c1,void 0,[]);
const kKERXActionOffsetMask=$callSDK0(0x619ee5df68c3b,void 0,[]);
const kKERXActionTypeAnchorPoints=$callSDK0(0xbc1f6938b1a95,void 0,[]);
const kKERXActionTypeControlPoints=$callSDK0(0x8ff1742e1d81a,void 0,[]);
const kKERXActionTypeCoordinates=$callSDK0(0x91abce0cd83a5,void 0,[]);
const kKERXActionTypeMask=$callSDK0(0x5f77401c763a3,void 0,[]);
const kKERXUnusedFlags=$callSDK0(0x61fec0af16578,void 0,[]);
const kKERXCrossStreamResetNote=$callSDK0(0xb38e2d13bf72c,void 0,[]);
const kKERXLineEndKerning=$callSDK0(0x42c312123e075,void 0,[]);
const kKERXLineStart=$callSDK0(0x823bd72886ddd,void 0,[]);
const kKERXNoCrossKerning=$callSDK0(0x993826e61465f,void 0,[]);
const kKERXNoStakeNote=$callSDK0(0x50cc57f92308e,void 0,[]);
const kKERXNotApplied=$callSDK0(0xb1985b4d23d9c,void 0,[]);
const kKERXNotesRequested=$callSDK0(0xb893d966eb23e,void 0,[]);
const kKERXControlPoint=$callSDK0(73642513867159,void 0,[]);
const kKERXIndexArray=$callSDK0(0xa32aad33bdfe2,void 0,[]);
const kKERXOrderedList=$callSDK0(510380997641090,void 0,[]);
const kKERXSimpleArray=$callSDK0(0xfb0c1601f3371,void 0,[]);
const kKERXStateTable=$callSDK0(0xa9562f44edff1,void 0,[]);
const kKERXCrossStream=$callSDK0(914652255084170,void 0,[]);
const kKERXCurrentVersion=$callSDK0(0xee55dadd6e0bd,void 0,[]);
const kKERXDescending=$callSDK0(0x873df6f5433d9,void 0,[]);
const kKERXFormatMask=$callSDK0(0x9f41a1121e4a1,void 0,[]);
const kKERXResetCrossStream=$callSDK0(934012778578427,void 0,[]);
const kKERXTag=$callSDK0(0xce6d19d95d3ed,void 0,[]);
const kKERXUnusedBits=$callSDK0(982654801436780,void 0,[]);
const kKERXVariation=$callSDK0(0xe6b5fd4474ac3,void 0,[]);
const kKERXVertical=$callSDK0(0x4575586bf0cb4,void 0,[]);
const kKERXValuesAreLong=$callSDK0(0xeffdfa1da034e,void 0,[]);
const kLCARCtlPointFormat=$callSDK0(748731345260790,void 0,[]);
const kLCARCurrentVersion=$callSDK0(0xbe42605ec0803,void 0,[]);
const kLCARLinearFormat=$callSDK0(0xd0e30a461b2e8,void 0,[]);
const kLCARTag=$callSDK0(0x4bf68badbd50b,void 0,[]);
const kLTAGCurrentVersion=$callSDK0(547274915359348,void 0,[]);
const kLinguisticRearrangementOffSelector=$callSDK0(0xf79a5cebc604d,void 0,[]);
const kLinguisticRearrangementOnSelector=$callSDK0(0x73d354b3c73d0,void 0,[]);
const kLowerCaseNumbersSelector=$callSDK0(0xead32d49005b,void 0,[]);
const kUpperCaseNumbersSelector=$callSDK0(90723928195407,void 0,[]);
const kMORTContextualType=$callSDK0(0x62b775917abe8,void 0,[]);
const kMORTCoverDescending=$callSDK0(0x8c58c261cd416,void 0,[]);
const kMORTCoverIgnoreVertical=$callSDK0(0x3fbf125b55795,void 0,[]);
const kMORTCoverTypeMask=$callSDK0(0xf94d410d6bbfa,void 0,[]);
const kMORTCoverVertical=$callSDK0(0xdae197d56af1e,void 0,[]);
const kMORTCurrInsertBefore=$callSDK0(0xad532d17bdb1,void 0,[]);
const kMORTCurrInsertCountMask=$callSDK0(0x955021a84c374,void 0,[]);
const kMORTCurrInsertCountShift=$callSDK0(0x65740682d7dab,void 0,[]);
const kMORTCurrInsertKashidaLike=$callSDK0(0x4c689e4ad3230,void 0,[]);
const kMORTCurrJustTableCountMask=$callSDK0(0x8d40860b9b6af,void 0,[]);
const kMORTCurrJustTableCountShift=$callSDK0(0xc91ccbd87783e,void 0,[]);
const kMORTCurrentVersion=$callSDK0(951955498393075,void 0,[]);
const kMORTDoInsertionsBefore=$callSDK0(0xbdd353e3468be,void 0,[]);
const kMORTInsertionType=$callSDK0(0xf57b5a9a04be2,void 0,[]);
const kMORTInsertionsCountMask=$callSDK0(0x8782d7f7e09c0,void 0,[]);
const kMORTIsSplitVowelPiece=$callSDK0(0xfbf459b5234c5,void 0,[]);
const kMORTLigFormOffsetMask=$callSDK0(0x4cc5be286f68e,void 0,[]);
const kMORTLigFormOffsetShift=$callSDK0(0xebedfed03fc43,void 0,[]);
const kMORTLigLastAction=$callSDK0(0xa297656b3ee49,void 0,[]);
const kMORTLigStoreLigature=$callSDK0(0x73829c40ab4cd,void 0,[]);
const kMORTLigatureType=$callSDK0(0x7d6b5b98b3af3,void 0,[]);
const kMORTMarkInsertBefore=$callSDK0(0x3cd323097f431,void 0,[]);
const kMORTMarkInsertCountMask=$callSDK0(0x882fe6c613c5d,void 0,[]);
const kMORTMarkInsertCountShift=$callSDK0(0x7f0277d488a62,void 0,[]);
const kMORTMarkInsertKashidaLike=$callSDK0(524786749227041,void 0,[]);
const kMORTMarkJustTableCountMask=$callSDK0(0xa6dd60c828eeb,void 0,[]);
const kMORTMarkJustTableCountShift=$callSDK0(898320232082660,void 0,[]);
const kMORTRearrangementType=$callSDK0(0x451deced22c2c,void 0,[]);
const kMORTSwashType=$callSDK0(0x94fe1011ec04f,void 0,[]);
const kMORTTag=$callSDK0(0xf9fa136a0e82c,void 0,[]);
const kMORTraCDx=$callSDK0(565120754272153,void 0,[]);
const kMORTraCDxA=$callSDK0(0xcf6003fc5f9ea,void 0,[]);
const kMORTraCDxAB=$callSDK0(0xfd950fa72e210,void 0,[]);
const kMORTraCDxBA=$callSDK0(0xe10fd7a5ab92c,void 0,[]);
const kMORTraDCx=$callSDK0(0xf4a5156133325,void 0,[]);
const kMORTraDCxA=$callSDK0(0xe43695ca8f8bd,void 0,[]);
const kMORTraDCxAB=$callSDK0(0x3b6400caf66c9,void 0,[]);
const kMORTraDCxBA=$callSDK0(0x81b799f559e8b,void 0,[]);
const kMORTraDx=$callSDK0(0xad8f4522135ea,void 0,[]);
const kMORTraDxA=$callSDK0(0xc35f72842f509,void 0,[]);
const kMORTraDxAB=$callSDK0(789631535856487,void 0,[]);
const kMORTraDxBA=$callSDK0(0x77d4bf7698039,void 0,[]);
const kMORTraNoAction=$callSDK0(0xf687446d7b289,void 0,[]);
const kMORTraxA=$callSDK0(666649919573537,void 0,[]);
const kMORTraxAB=$callSDK0(0xac7f14da6b45a,void 0,[]);
const kMORTraxBA=$callSDK0(718301610358958,void 0,[]);
const kMORXCoverDescending=$callSDK0(0xd7c4840982789,void 0,[]);
const kMORXCoverIgnoreVertical=$callSDK0(0xea14e82abffb4,void 0,[]);
const kMORXCoverLogicalOrder=$callSDK0(0x854fbf199c440,void 0,[]);
const kMORXCoverTypeMask=$callSDK0(0x45283fa970249,void 0,[]);
const kMORXCoverVertical=$callSDK0(0x9756822e42862,void 0,[]);
const kMORXCurrentVersion=$callSDK0(0x427aef16b2090,void 0,[]);
const kMORXTag=$callSDK0(0xd29c43818a179,void 0,[]);
const kMonospacedNumbersSelector=$callSDK0(469209122108284,void 0,[]);
const kProportionalNumbersSelector=$callSDK0(953854420346643,void 0,[]);
const kQuarterWidthNumbersSelector=$callSDK0(0x401c59d563f35,void 0,[]);
const kThirdWidthNumbersSelector=$callSDK0(0xedc3c1ef4929f,void 0,[]);
const kNoAlternatesSelector=$callSDK0(0x92ca08908dff7,void 0,[]);
const kBoxAnnotationSelector=$callSDK0(457992095154582,void 0,[]);
const kCircleAnnotationSelector=$callSDK0(0x6d2675f122472,void 0,[]);
const kDiamondAnnotationSelector=$callSDK0(956253273709009,void 0,[]);
const kInvertedBoxAnnotationSelector=$callSDK0(967589881063930,void 0,[]);
const kInvertedCircleAnnotationSelector=$callSDK0(0x5bd877ce70fbd,void 0,[]);
const kInvertedRoundedBoxAnnotationSelector=$callSDK0(749712235324432,void 0,[]);
const kNoAnnotationSelector=$callSDK0(0xc3c73e9fc36d9,void 0,[]);
const kParenthesisAnnotationSelector=$callSDK0(661268955355547,void 0,[]);
const kPeriodAnnotationSelector=$callSDK0(595958403913087,void 0,[]);
const kRomanNumeralAnnotationSelector=$callSDK0(96004586798359,void 0,[]);
const kRoundedBoxAnnotationSelector=$callSDK0(0xbcd849e090b3,void 0,[]);
const kCJKItalicRomanOffSelector=$callSDK0(0x5fa36326ef976,void 0,[]);
const kCJKItalicRomanOnSelector=$callSDK0(0xd2d364e8bd915,void 0,[]);
const kCJKItalicRomanSelector=$callSDK0(0xa5e08cd9e3ea2,void 0,[]);
const kNoCJKItalicRomanSelector=$callSDK0(0xd90182a76bca9,void 0,[]);
const kCJKSymbolAltFiveSelector=$callSDK0(0x5345aa4f7dec5,void 0,[]);
const kCJKSymbolAltFourSelector=$callSDK0(0xe514be4e5e9a6,void 0,[]);
const kCJKSymbolAltOneSelector=$callSDK0(0xf5563a546c7e3,void 0,[]);
const kCJKSymbolAltThreeSelector=$callSDK0(0x75d3ff3c26f5c,void 0,[]);
const kCJKSymbolAltTwoSelector=$callSDK0(0xba2b4dba247ff,void 0,[]);
const kNoCJKSymbolAlternativesSelector=$callSDK0(936361357808237,void 0,[]);
const kDiagonalFractionsSelector=$callSDK0(0x53298eccacdd3,void 0,[]);
const kNoFractionsSelector=$callSDK0(0x44dde0e9a4916,void 0,[]);
const kVerticalFractionsSelector=$callSDK0(0xb9847487a9c8b,void 0,[]);
const kIdeographicAltFiveSelector=$callSDK0(0xd1c56c5bb3b20,void 0,[]);
const kIdeographicAltFourSelector=$callSDK0(0x94efcdeaaffdc,void 0,[]);
const kIdeographicAltOneSelector=$callSDK0(488356362913542,void 0,[]);
const kIdeographicAltThreeSelector=$callSDK0(0xce1a417421c8c,void 0,[]);
const kIdeographicAltTwoSelector=$callSDK0(0xd872d3c383173,void 0,[]);
const kNoIdeographicAlternativesSelector=$callSDK0(0xc37f728bc800e,void 0,[]);
const kDecorativeBordersSelector=$callSDK0(0x67d674d393c35,void 0,[]);
const kDingbatsSelector=$callSDK0(0xb19c758cef36b,void 0,[]);
const kFleuronsSelector=$callSDK0(0xdcfcd2ba7ef58,void 0,[]);
const kInternationalSymbolsSelector=$callSDK0(0xa22652a795cdf,void 0,[]);
const kMathSymbolsSelector=$callSDK0(666777605936765,void 0,[]);
const kNoOrnamentsSelector=$callSDK0(0xfcea9c1968f73,void 0,[]);
const kPiCharactersSelector=$callSDK0(0x5cd133ab2b925,void 0,[]);
const kNoRubyKanaSelector=$callSDK0(0xb9a9fa8c11770,void 0,[]);
const kRubyKanaOffSelector=$callSDK0(0x5fb9309c21dcb,void 0,[]);
const kRubyKanaOnSelector=$callSDK0(0xc070d0ddd16b3,void 0,[]);
const kRubyKanaSelector=$callSDK0(0x58c09324dcb5d,void 0,[]);
const kDisplayTextSelector=$callSDK0(0x543dd8a3999be,void 0,[]);
const kEngravedTextSelector=$callSDK0(715791683832285,void 0,[]);
const kIlluminatedCapsSelector=$callSDK0(589921105221164,void 0,[]);
const kNoStyleOptionsSelector=$callSDK0(0xd04f2b6b4e16f,void 0,[]);
const kTallCapsSelector=$callSDK0(0x71e2fe2454b5c,void 0,[]);
const kTitlingCapsSelector=$callSDK0(0x943b6ba9de632,void 0,[]);
const kNoStylisticAlternatesSelector=$callSDK0(0x947bd0ad4770a,void 0,[]);
const kStylisticAltEightOffSelector=$callSDK0(0xc23f257df745,void 0,[]);
const kStylisticAltEightOnSelector=$callSDK0(0x7636885dcbdd1,void 0,[]);
const kStylisticAltEighteenOffSelector=$callSDK0(0x70a62d974c9d1,void 0,[]);
const kStylisticAltEighteenOnSelector=$callSDK0(0x5865a840fc056,void 0,[]);
const kStylisticAltElevenOffSelector=$callSDK0(0xb57825dabd3a5,void 0,[]);
const kStylisticAltElevenOnSelector=$callSDK0(0xe1b4958c98ea8,void 0,[]);
const kStylisticAltFifteenOffSelector=$callSDK0(0x88c451724bf3a,void 0,[]);
const kStylisticAltFifteenOnSelector=$callSDK0(0xd69465118906b,void 0,[]);
const kStylisticAltFiveOffSelector=$callSDK0(0x4d842e774b486,void 0,[]);
const kStylisticAltFiveOnSelector=$callSDK0(0x77051f2a503b7,void 0,[]);
const kStylisticAltFourOffSelector=$callSDK0(968772517278288,void 0,[]);
const kStylisticAltFourOnSelector=$callSDK0(0x5e0735e7082ee,void 0,[]);
const kStylisticAltFourteenOffSelector=$callSDK0(0xe89dc2ffb6fb5,void 0,[]);
const kStylisticAltFourteenOnSelector=$callSDK0(0xeb4e7876e8554,void 0,[]);
const kStylisticAltNineOffSelector=$callSDK0(0x54d6a4700d6bd,void 0,[]);
const kStylisticAltNineOnSelector=$callSDK0(985704850311462,void 0,[]);
const kStylisticAltNineteenOffSelector=$callSDK0(338273666750537,void 0,[]);
const kStylisticAltNineteenOnSelector=$callSDK0(0xa68b72e175774,void 0,[]);
const kStylisticAltOneOffSelector=$callSDK0(0x8fa756d64b8fd,void 0,[]);
const kStylisticAltOneOnSelector=$callSDK0(0xe7cff19744a9a,void 0,[]);
const kStylisticAltSevenOffSelector=$callSDK0(0xebb9485e03e0e,void 0,[]);
const kStylisticAltSevenOnSelector=$callSDK0(0x7af163ce5842b,void 0,[]);
const kStylisticAltSeventeenOffSelector=$callSDK0(0x789d0fe2e076,void 0,[]);
const kStylisticAltSeventeenOnSelector=$callSDK0(0x737a361b94627,void 0,[]);
const kStylisticAltSixOffSelector=$callSDK0(890799653371250,void 0,[]);
const kStylisticAltSixOnSelector=$callSDK0(486488545853979,void 0,[]);
const kStylisticAltSixteenOffSelector=$callSDK0(0xfd379a1df9f18,void 0,[]);
const kStylisticAltSixteenOnSelector=$callSDK0(0x3eda40e9e0f3e,void 0,[]);
const kStylisticAltTenOffSelector=$callSDK0(408810123215071,void 0,[]);
const kStylisticAltTenOnSelector=$callSDK0(0x675a0230dbab2,void 0,[]);
const kStylisticAltThirteenOffSelector=$callSDK0(0xd88c97721d32a,void 0,[]);
const kStylisticAltThirteenOnSelector=$callSDK0(0x6b7dc425fb9e6,void 0,[]);
const kStylisticAltThreeOffSelector=$callSDK0(0x9086365f3309c,void 0,[]);
const kStylisticAltThreeOnSelector=$callSDK0(0xd381af99a216b,void 0,[]);
const kStylisticAltTwelveOffSelector=$callSDK0(0xcb346f42b69d3,void 0,[]);
const kStylisticAltTwelveOnSelector=$callSDK0(0x62d2e39b86a5d,void 0,[]);
const kStylisticAltTwentyOffSelector=$callSDK0(764224598336677,void 0,[]);
const kStylisticAltTwentyOnSelector=$callSDK0(0x4eaf70bc37533,void 0,[]);
const kStylisticAltTwoOffSelector=$callSDK0(0x6047a4a0c4733,void 0,[]);
const kStylisticAltTwoOnSelector=$callSDK0(422441783515100,void 0,[]);
const kHanjaToHangulAltOneSelector=$callSDK0(0xe4216b9cdfb5a,void 0,[]);
const kHanjaToHangulAltThreeSelector=$callSDK0(784581892546672,void 0,[]);
const kHanjaToHangulAltTwoSelector=$callSDK0(0x711c2abd3c20e,void 0,[]);
const kHanjaToHangulSelector=$callSDK0(95816724079709,void 0,[]);
const kHiraganaToKatakanaSelector=$callSDK0(0xcd709fcafbe16,void 0,[]);
const kKanaToRomanizationSelector=$callSDK0(0x897a653824697,void 0,[]);
const kKatakanaToHiraganaSelector=$callSDK0(0x659fbf4cdbd28,void 0,[]);
const kNoTransliterationSelector=$callSDK0(0x67657585dcd6d,void 0,[]);
const kRomanizationToHiraganaSelector=$callSDK0(0xbc7f41f72a471,void 0,[]);
const kRomanizationToKatakanaSelector=$callSDK0(0x642f08ca758a8,void 0,[]);
const kInferiorsSelector=$callSDK0(0xb0c05545cdda,void 0,[]);
const kNormalPositionSelector=$callSDK0(0xb80ff1f4d0efe,void 0,[]);
const kOrdinalsSelector=$callSDK0(0x732e3a0a7eef9,void 0,[]);
const kScientificInferiorsSelector=$callSDK0(0x6d3907e561719,void 0,[]);
const kSuperiorsSelector=$callSDK0(0x8ac8c6ab912ac,void 0,[]);
const kOPBDControlPointFormat=$callSDK0(0x7b269eb457ab6,void 0,[]);
const kOPBDCurrentVersion=$callSDK0(0xc53b8e437e2c6,void 0,[]);
const kOPBDDistanceFormat=$callSDK0(707469931798584,void 0,[]);
const kOPBDTag=$callSDK0(0xb5bf4b3afffee,void 0,[]);
const kPROPALDirectionClass=$callSDK0(0xd4a8a78150f23,void 0,[]);
const kPROPANDirectionClass=$callSDK0(734398203536284,void 0,[]);
const kPROPBNDirectionClass=$callSDK0(0xc7510cdae4e45,void 0,[]);
const kPROPCSDirectionClass=$callSDK0(0xf7ff03896d434,void 0,[]);
const kPROPENDirectionClass=$callSDK0(0xfd81c6a91e99a,void 0,[]);
const kPROPESDirectionClass=$callSDK0(0xade359f92158d,void 0,[]);
const kPROPETDirectionClass=$callSDK0(970801975350639,void 0,[]);
const kPROPLDirectionClass=$callSDK0(0x5f2ae02b9eac,void 0,[]);
const kPROPLREDirectionClass=$callSDK0(0x7edcff2ccca97,void 0,[]);
const kPROPLRODirectionClass=$callSDK0(0xba3c15d8b7961,void 0,[]);
const kPROPNSMDirectionClass=$callSDK0(0x42a05950cb358,void 0,[]);
const kPROPNumDirectionClasses=$callSDK0(374868799481894,void 0,[]);
const kPROPONDirectionClass=$callSDK0(0x97eb4c68d194c,void 0,[]);
const kPROPPDFDirectionClass=$callSDK0(0xe5e90a49d6519,void 0,[]);
const kPROPPSDirectionClass=$callSDK0(0xb14870fd4de2f,void 0,[]);
const kPROPRDirectionClass=$callSDK0(0xec624827ee073,void 0,[]);
const kPROPRLEDirectionClass=$callSDK0(0xdfc16ffb8ae1c,void 0,[]);
const kPROPRLODirectionClass=$callSDK0(0x48fd04eefbe34,void 0,[]);
const kPROPSDirectionClass=$callSDK0(0xd94723d8721e7,void 0,[]);
const kPROPSENDirectionClass=$callSDK0(0xa79d5cd8079d8,void 0,[]);
const kPROPWSDirectionClass=$callSDK0(0xdab971d3c7f46,void 0,[]);
const kPROPCanHangLTMask=$callSDK0(0x53fd09e340489,void 0,[]);
const kPROPCanHangRBMask=$callSDK0(603616534708591,void 0,[]);
const kPROPCurrentVersion=$callSDK0(0x7c215e7af8390,void 0,[]);
const kPROPDirectionMask=$callSDK0(0xb84292d15ff84,void 0,[]);
const kPROPIsFloaterMask=$callSDK0(2213433889741e3,void 0,[]);
const kPROPPairOffsetMask=$callSDK0(0x9e411ca331516,void 0,[]);
const kPROPPairOffsetShift=$callSDK0(0x6df5626ba6736,void 0,[]);
const kPROPPairOffsetSign=$callSDK0(0x4c65e834c2d76,void 0,[]);
const kPROPRightConnectMask=$callSDK0(0xd1e6487f81aa9,void 0,[]);
const kPROPTag=$callSDK0(0x3e0e6398120e9,void 0,[]);
const kPROPUseRLPairMask=$callSDK0(0xe0b3257ac2462,void 0,[]);
const kPROPZeroReserved=$callSDK0(471731032949827,void 0,[]);
const kPreventOverlapOffSelector=$callSDK0(391327170348815,void 0,[]);
const kPreventOverlapOnSelector=$callSDK0(0x44bb717c95ff2,void 0,[]);
const kAltHalfWidthTextSelector=$callSDK0(0x663ed24d8ddfa,void 0,[]);
const kAltProportionalTextSelector=$callSDK0(0xdec4c743d7a73,void 0,[]);
const kHalfWidthTextSelector=$callSDK0(0x57ee2e3ffe064,void 0,[]);
const kMonospacedTextSelector=$callSDK0(0x970febf0b5103,void 0,[]);
const kProportionalTextSelector=$callSDK0(0x5264052ca2d89,void 0,[]);
const kQuarterWidthTextSelector=$callSDK0(687000650189514,void 0,[]);
const kThirdWidthTextSelector=$callSDK0(76482784645158,void 0,[]);
const kAbbrevSquaredLigaturesOffSelector=$callSDK0(0xbee6a60c791fe,void 0,[]);
const kAbbrevSquaredLigaturesOnSelector=$callSDK0(0x4a551e8c1ec47,void 0,[]);
const kCommonLigaturesOffSelector=$callSDK0(0xe8ccd592f9c45,void 0,[]);
const kCommonLigaturesOnSelector=$callSDK0(0xa6040c050ea5d,void 0,[]);
const kContextualLigaturesOffSelector=$callSDK0(0xe041a2d7e3edf,void 0,[]);
const kContextualLigaturesOnSelector=$callSDK0(0x405144f68e0b7,void 0,[]);
const kDiphthongLigaturesOffSelector=$callSDK0(0xb519f7fcb6ab6,void 0,[]);
const kDiphthongLigaturesOnSelector=$callSDK0(0x81fba532c7c13,void 0,[]);
const kHistoricalLigaturesOffSelector=$callSDK0(656424734625950,void 0,[]);
const kHistoricalLigaturesOnSelector=$callSDK0(0xca40877f2d78f,void 0,[]);
const kLogosOffSelector=$callSDK0(0xef8ff58bf9d8c,void 0,[]);
const kLogosOnSelector=$callSDK0(0x9b49bd8ca4e59,void 0,[]);
const kRareLigaturesOffSelector=$callSDK0(0x8e87416947756,void 0,[]);
const kRareLigaturesOnSelector=$callSDK0(0xb37acb4e37dc1,void 0,[]);
const kRebusPicturesOffSelector=$callSDK0(0x3da0e511746bf,void 0,[]);
const kRebusPicturesOnSelector=$callSDK0(419288149417967,void 0,[]);
const kRequiredLigaturesOffSelector=$callSDK0(283423639861664,void 0,[]);
const kRequiredLigaturesOnSelector=$callSDK0(0xaf8f2386b5859,void 0,[]);
const kSquaredLigaturesOffSelector=$callSDK0(0xe477bcbe2a767,void 0,[]);
const kSquaredLigaturesOnSelector=$callSDK0(0xfbc944b1df8d3,void 0,[]);
const kSymbolLigaturesOffSelector=$callSDK0(929938809875203,void 0,[]);
const kSymbolLigaturesOnSelector=$callSDK0(0x7e17f53849257,void 0,[]);
const kSFNTLookupSegmentArray=$callSDK0(0x7b4d8a6fd0f1c,void 0,[]);
const kSFNTLookupSegmentSingle=$callSDK0(0xb843ef24c6762,void 0,[]);
const kSFNTLookupSimpleArray=$callSDK0(0xa504b92503dc8,void 0,[]);
const kSFNTLookupSingleTable=$callSDK0(0x9f5a8c0251881,void 0,[]);
const kSFNTLookupTrimmedArray=$callSDK0(0x48b45fbf29f98,void 0,[]);
const kSFNTLookupVector=$callSDK0(0x67023ff842f09,void 0,[]);
const kSTClassDeletedGlyph=$callSDK0(350314873498963,void 0,[]);
const kSTClassEndOfLine=$callSDK0(0x7ea0e3fe48420,void 0,[]);
const kSTClassEndOfText=$callSDK0(0xce427b912aeb5,void 0,[]);
const kSTClassOutOfBounds=$callSDK0(0xaa80aa2023448,void 0,[]);
const kSTLigActionMask=$callSDK0(0x5b945cce9268c,void 0,[]);
const kSTMarkEnd=$callSDK0(0x9b64c8b64c587,void 0,[]);
const kSTNoAdvance=$callSDK0(553753780107521,void 0,[]);
const kSTRearrVerbMask=$callSDK0(0xfa402364e87d5,void 0,[]);
const kSTSetMark=$callSDK0(593486912941839,void 0,[]);
const kSTKCrossStreamReset=$callSDK0(71423124579944,void 0,[]);
const kSTXHasLigAction=$callSDK0(0x9f1892a19bf98,void 0,[]);
const kDecomposeDiacriticsSelector=$callSDK0(0x3e64cf0903df0,void 0,[]);
const kHideDiacriticsSelector=$callSDK0(0x3eae2a4342c72,void 0,[]);
const kShowDiacriticsSelector=$callSDK0(0x63d5b1aafd29f,void 0,[]);
const kSubstituteVerticalFormsOffSelector=$callSDK0(592627200591058,void 0,[]);
const kSubstituteVerticalFormsOnSelector=$callSDK0(0xaef4f99bd3450,void 0,[]);
const kTRAKCurrentVersion=$callSDK0(0xbb3194223cfc3,void 0,[]);
const kTRAKTag=$callSDK0(0xf33da7e2c9ee9,void 0,[]);
const kTRAKUniformFormat=$callSDK0(430363886265152,void 0,[]);
const kExpertCharactersSelector=$callSDK0(496196513728767,void 0,[]);
const kHojoCharactersSelector=$callSDK0(0x4225a466432c4,void 0,[]);
const kJIS1978CharactersSelector=$callSDK0(883565823270986,void 0,[]);
const kJIS1983CharactersSelector=$callSDK0(0xf11827acd29a7,void 0,[]);
const kJIS1990CharactersSelector=$callSDK0(301366422844602,void 0,[]);
const kJIS2004CharactersSelector=$callSDK0(0x6fdda8aa61e55,void 0,[]);
const kNLCCharactersSelector=$callSDK0(0x5cd2486b3f25,void 0,[]);
const kSimplifiedCharactersSelector=$callSDK0(0xf512fe49ad1d7,void 0,[]);
const kTraditionalAltFiveSelector=$callSDK0(0x392189363fe74,void 0,[]);
const kTraditionalAltFourSelector=$callSDK0(0x3e3bc21322ac3,void 0,[]);
const kTraditionalAltOneSelector=$callSDK0(751629931411197,void 0,[]);
const kTraditionalAltThreeSelector=$callSDK0(0x95c504a94c1e8,void 0,[]);
const kTraditionalAltTwoSelector=$callSDK0(460868932110149,void 0,[]);
const kTraditionalCharactersSelector=$callSDK0(0x76d90700550b6,void 0,[]);
const kTraditionalNamesCharactersSelector=$callSDK0(0xe544d37f9eb28,void 0,[]);
const kCursiveSelector=$callSDK0(0xa38af3e4f3b31,void 0,[]);
const kPartiallyConnectedSelector=$callSDK0(0xcea8cfced9c97,void 0,[]);
const kUnconnectedSelector=$callSDK0(0x69bb40b4a1a01,void 0,[]);
const kAllCapsSelector=$callSDK0(0xb9e1794c84091,void 0,[]);
const kAllLowerCaseSelector=$callSDK0(0xd6e507050c39a,void 0,[]);
const kInitialCapsAndSmallCapsSelector=$callSDK0(0x9e4233fdfaeee,void 0,[]);
const kInitialCapsSelector=$callSDK0(0xfa20d04458da7,void 0,[]);
const kSmallCapsSelector=$callSDK0(0x5635a82051ce8,void 0,[]);
const kUpperAndLowerCaseSelector=$callSDK0(0xd199a0e02f2a7,void 0,[]);
const kLineFinalSwashesOffSelector=$callSDK0(0xf3d1d80ad5cf7,void 0,[]);
const kLineFinalSwashesOnSelector=$callSDK0(601327346048468,void 0,[]);
const kLineInitialSwashesOffSelector=$callSDK0(0xc3811b19e0d2b,void 0,[]);
const kLineInitialSwashesOnSelector=$callSDK0(0xbea45a35a1340,void 0,[]);
const kNonFinalSwashesOffSelector=$callSDK0(0xc9dd174ae4eed,void 0,[]);
const kNonFinalSwashesOnSelector=$callSDK0(497132553465577,void 0,[]);
const kWordFinalSwashesOffSelector=$callSDK0(698880273463037,void 0,[]);
const kWordFinalSwashesOnSelector=$callSDK0(407168763835662,void 0,[]);
const kWordInitialSwashesOffSelector=$callSDK0(540507950667522,void 0,[]);
const kWordInitialSwashesOnSelector=$callSDK0(0xe38bff39b17e6,void 0,[]);
const nameFontTableTag=$callSDK0(0xf29cd72c7ca50,void 0,[]);
const nonGlyphID=$callSDK0(0x8cb8fc93e3672,void 0,[]);
const os2FontTableTag=$callSDK0(0x9dddd159796a1,void 0,[]);
const sizeof_sfntCMapEncoding=$callSDK0(0x8dc36c75d647,void 0,[]);
const sizeof_sfntCMapExtendedSubHeader=$callSDK0(0xafe34e4fa612d,void 0,[]);
const sizeof_sfntCMapHeader=$callSDK0(0x5c2b9a606ffeb,void 0,[]);
const sizeof_sfntCMapSubHeader=$callSDK0(0x7ff9d1069d856,void 0,[]);
const sizeof_sfntDescriptorHeader=$callSDK0(0x4888fc5af4645,void 0,[]);
const sizeof_sfntDirectory=$callSDK0(0x44352fc4f68d7,void 0,[]);
const sizeof_sfntInstance=$callSDK0(0xca36febe8ae8d,void 0,[]);
const sizeof_sfntNameHeader=$callSDK0(0x9d046d31b72a9,void 0,[]);
const sizeof_sfntNameRecord=$callSDK0(0xb30b47a67306f,void 0,[]);
const sizeof_sfntVariationAxis=$callSDK0(0xd61309ddc2ab2,void 0,[]);
const sizeof_sfntVariationHeader=$callSDK0(0xc1b6a3ddadfca,void 0,[]);
const variationFontTableTag=$callSDK0(0x9caff08c0ecba,void 0,[]);
const kCTAdaptiveImageProviderAttributeName=$callSDK0(0xa097b71c3cf55,void 0,[]);
const kCTBackgroundColorAttributeName=$callSDK0(0xbcc934e3e92ff,void 0,[]);
const kCTBaselineClassAttributeName=$callSDK0(0x6debc4d77fb5,void 0,[]);
const kCTBaselineClassHanging=$callSDK0(0xa7041fcbb0aff,void 0,[]);
const kCTBaselineClassIdeographicCentered=$callSDK0(0xab25dbbf52d9c,void 0,[]);
const kCTBaselineClassIdeographicHigh=$callSDK0(0x9f7bd4915f494,void 0,[]);
const kCTBaselineClassIdeographicLow=$callSDK0(0xc5aba0b1fe96d,void 0,[]);
const kCTBaselineClassMath=$callSDK0(0x86a44831c9be7,void 0,[]);
const kCTBaselineClassRoman=$callSDK0(0x70cb8e2c0df0d,void 0,[]);
const kCTBaselineInfoAttributeName=$callSDK0(0xac2c1616b72,void 0,[]);
const kCTBaselineOffsetAttributeName=$callSDK0(0xaa9839c5802d3,void 0,[]);
const kCTBaselineOriginalFont=$callSDK0(365277330666132,void 0,[]);
const kCTBaselineReferenceFont=$callSDK0(0x4e83c7b01ddf4,void 0,[]);
const kCTBaselineReferenceInfoAttributeName=$callSDK0(0x86e945a86c54f,void 0,[]);
const kCTCharacterShapeAttributeName=$callSDK0(0xd9e8bc4cea0b9,void 0,[]);
const kCTFontAttributeName=$callSDK0(0xedb772dbe8fb7,void 0,[]);
const kCTFontBaselineAdjustAttribute=$callSDK0(0x7e8031225b089,void 0,[]);
const kCTFontCascadeListAttribute=$callSDK0(0xee7ba47cf3c86,void 0,[]);
const kCTFontCharacterSetAttribute=$callSDK0(0x3a8dbcea296f6,void 0,[]);
const kCTFontCollectionRemoveDuplicatesOption=$callSDK0(0x855f7591cc4b4,void 0,[]);
const kCTFontCopyrightNameKey=$callSDK0(0x912a94dba1271,void 0,[]);
const kCTFontDescriptionNameKey=$callSDK0(0xc541909e5917d,void 0,[]);
const kCTFontDescriptorLanguageAttribute=$callSDK0(0xa104321726a5b,void 0,[]);
const kCTFontDescriptorMatchingCurrentAssetSize=$callSDK0(24578316055347,void 0,[]);
const kCTFontDescriptorMatchingDescriptors=$callSDK0(0x7c4774553403f,void 0,[]);
const kCTFontDescriptorMatchingError=$callSDK0(0xeebcd9ea105b,void 0,[]);
const kCTFontDescriptorMatchingPercentage=$callSDK0(0x9ad0814ebf2ef,void 0,[]);
const kCTFontDescriptorMatchingResult=$callSDK0(0x8cc6a61005f50,void 0,[]);
const kCTFontDescriptorMatchingSourceDescriptor=$callSDK0(32232774698592,void 0,[]);
const kCTFontDescriptorMatchingTotalAssetSize=$callSDK0(993286845502529,void 0,[]);
const kCTFontDescriptorMatchingTotalDownloadedSize=$callSDK0(0x69a78d853dea8,void 0,[]);
const kCTFontDesignerNameKey=$callSDK0(826862274338694,void 0,[]);
const kCTFontDesignerURLNameKey=$callSDK0(0x96c8cc77c99b3,void 0,[]);
const kCTFontDisplayNameAttribute=$callSDK0(0x9ee7e0e26b3fa,void 0,[]);
const kCTFontDownloadableAttribute=$callSDK0(0x87072882d0e61,void 0,[]);
const kCTFontDownloadedAttribute=$callSDK0(0xe052f86f59e6b,void 0,[]);
const kCTFontEnabledAttribute=$callSDK0(0x397f21d980571,void 0,[]);
const kCTFontFamilyNameAttribute=$callSDK0(0x6518b9d4e8ed6,void 0,[]);
const kCTFontFamilyNameKey=$callSDK0(0xf42effdbd86b8,void 0,[]);
const kCTFontFeatureSampleTextKey=$callSDK0(0xe05860925bd97,void 0,[]);
const kCTFontFeatureSelectorDefaultKey=$callSDK0(0xd5e82a4f86666,void 0,[]);
const kCTFontFeatureSelectorIdentifierKey=$callSDK0(0x58c0188ba98be,void 0,[]);
const kCTFontFeatureSelectorNameKey=$callSDK0(0xeffdcdc75b76a,void 0,[]);
const kCTFontFeatureSelectorSettingKey=$callSDK0(462510188709852,void 0,[]);
const kCTFontFeatureSettingsAttribute=$callSDK0(0x4659479ecf1c6,void 0,[]);
const kCTFontFeatureTooltipTextKey=$callSDK0(0x77033106f23ff,void 0,[]);
const kCTFontFeatureTypeExclusiveKey=$callSDK0(0xc1581131f3eec,void 0,[]);
const kCTFontFeatureTypeIdentifierKey=$callSDK0(914768019246590,void 0,[]);
const kCTFontFeatureTypeNameKey=$callSDK0(0xfd5b558a455ee,void 0,[]);
const kCTFontFeatureTypeSelectorsKey=$callSDK0(0xae9ddec21d967,void 0,[]);
const kCTFontFeaturesAttribute=$callSDK0(0xe5725dd84741d,void 0,[]);
const kCTFontFixedAdvanceAttribute=$callSDK0(0x8c6b677c29657,void 0,[]);
const kCTFontFormatAttribute=$callSDK0(0x976032517ed8e,void 0,[]);
const kCTFontFullNameKey=$callSDK0(0x4223e85b20b72,void 0,[]);
const kCTFontLanguagesAttribute=$callSDK0(0xeb07fe7b8e9fa,void 0,[]);
const kCTFontLicenseNameKey=$callSDK0(0x935c34941e6e1,void 0,[]);
const kCTFontLicenseURLNameKey=$callSDK0(0x3bc8f4e5f7cf7,void 0,[]);
const kCTFontMacintoshEncodingsAttribute=$callSDK0(0x48c228a5f4141,void 0,[]);
const kCTFontManagerErrorDomain=$callSDK0(0xa1c6b2239f13e,void 0,[]);
const kCTFontManagerErrorFontAssetNameKey=$callSDK0(87521986908021,void 0,[]);
const kCTFontManagerErrorFontDescriptorsKey=$callSDK0(0xde488c598486b,void 0,[]);
const kCTFontManagerErrorFontURLsKey=$callSDK0(0x9f89a97280bec,void 0,[]);
const kCTFontManagerRegisteredFontsChangedNotification=$callSDK0(0xc67ce6c7f23c9,void 0,[]);
const kCTFontManufacturerNameKey=$callSDK0(0x9e9778734bfd5,void 0,[]);
const kCTFontMatrixAttribute=$callSDK0(0x4285dfa1212ca,void 0,[]);
const kCTFontOpenTypeFeatureTag=$callSDK0(0x65889b02dd776,void 0,[]);
const kCTFontOpenTypeFeatureValue=$callSDK0(0xbf27d3ab96ada,void 0,[]);
const kCTFontOpticalSizeAttribute=$callSDK0(0xdc683fc6ad9da,void 0,[]);
const kCTFontOrientationAttribute=$callSDK0(0x714cfb2bc0fb0,void 0,[]);
const kCTFontPostScriptCIDNameKey=$callSDK0(0x8ca88483cd215,void 0,[]);
const kCTFontPostScriptNameKey=$callSDK0(0xc86c9255e5516,void 0,[]);
const kCTFontPriorityAttribute=$callSDK0(0x5ad2402f792ca,void 0,[]);
const kCTFontRegistrationScopeAttribute=$callSDK0(817960108220751,void 0,[]);
const kCTFontRegistrationUserInfoAttribute=$callSDK0(0xa94b5217b38eb,void 0,[]);
const kCTFontSampleTextNameKey=$callSDK0(0xfa094312f374d,void 0,[]);
const kCTFontSizeAttribute=$callSDK0(0x5b7515447ca84,void 0,[]);
const kCTFontSlantTrait=$callSDK0(0xe50bc216a22ee,void 0,[]);
const kCTFontStyleNameAttribute=$callSDK0(0xe6a15d57159f,void 0,[]);
const kCTFontStyleNameKey=$callSDK0(497867196792907,void 0,[]);
const kCTFontSubFamilyNameKey=$callSDK0(0xadef5437b845a,void 0,[]);
const kCTFontSymbolicTrait=$callSDK0(0xbc1ce807563ab,void 0,[]);
const kCTFontTrademarkNameKey=$callSDK0(0xfc33d547d2792,void 0,[]);
const kCTFontTraitsAttribute=$callSDK0(0x9bdf16dac4e56,void 0,[]);
const kCTFontURLAttribute=$callSDK0(0xbf94a059115fb,void 0,[]);
const kCTFontUniqueNameKey=$callSDK0(0xaf9cbc9014879,void 0,[]);
const kCTFontVariationAttribute=$callSDK0(873496711655247,void 0,[]);
const kCTFontVariationAxesAttribute=$callSDK0(487627412194058,void 0,[]);
const kCTFontVariationAxisDefaultValueKey=$callSDK0(0xa09699ec3d060,void 0,[]);
const kCTFontVariationAxisHiddenKey=$callSDK0(0xe24f7545b807e,void 0,[]);
const kCTFontVariationAxisIdentifierKey=$callSDK0(360036541661440,void 0,[]);
const kCTFontVariationAxisMaximumValueKey=$callSDK0(344642235290241,void 0,[]);
const kCTFontVariationAxisMinimumValueKey=$callSDK0(0xf94a215ef58fd,void 0,[]);
const kCTFontVariationAxisNameKey=$callSDK0(0xb9733115a5991,void 0,[]);
const kCTFontVendorURLNameKey=$callSDK0(0x39097ae47b163,void 0,[]);
const kCTFontVersionNameKey=$callSDK0(0xe43de59a2e2b0,void 0,[]);
const kCTFontWeightTrait=$callSDK0(0x533ebc8d1ec3a,void 0,[]);
const kCTFontWidthTrait=$callSDK0(0x49b2b349a2ced,void 0,[]);
const kCTForegroundColorAttributeName=$callSDK0(0xdfecb43cbfd0b,void 0,[]);
const kCTForegroundColorFromContextAttributeName=$callSDK0(844995241152813,void 0,[]);
const kCTFrameClippingPathsAttributeName=$callSDK0(0x49e4217c151fd,void 0,[]);
const kCTFramePathClippingPathAttributeName=$callSDK0(844545301563395,void 0,[]);
const kCTFramePathFillRuleAttributeName=$callSDK0(0xdabc002456151,void 0,[]);
const kCTFramePathWidthAttributeName=$callSDK0(0xba133bbf439ae,void 0,[]);
const kCTFrameProgressionAttributeName=$callSDK0(0xc30e61435c4d0,void 0,[]);
const kCTGlyphInfoAttributeName=$callSDK0(0x4d9d06356b228,void 0,[]);
const kCTHorizontalInVerticalFormsAttributeName=$callSDK0(0xcc96522abeb6a,void 0,[]);
const kCTKernAttributeName=$callSDK0(0xdb5448b5a31ab,void 0,[]);
const kCTLanguageAttributeName=$callSDK0(0x3e1a792e545c8,void 0,[]);
const kCTLigatureAttributeName=$callSDK0(0xd33a93778eeaf,void 0,[]);
const kCTParagraphStyleAttributeName=$callSDK0(0x4acead2d0b867,void 0,[]);
const kCTRubyAnnotationAttributeName=$callSDK0(860193608226853,void 0,[]);
const kCTRubyAnnotationScaleToFitAttributeName=$callSDK0(0xff316d1f095c9,void 0,[]);
const kCTRubyAnnotationSizeFactorAttributeName=$callSDK0(0x6a64ef3444822,void 0,[]);
const kCTRunDelegateAttributeName=$callSDK0(0xa312f2a3ddcf1,void 0,[]);
const kCTStrokeColorAttributeName=$callSDK0(0x8d92d8be1fc4,void 0,[]);
const kCTStrokeWidthAttributeName=$callSDK0(0x8ba6f4a9220d9,void 0,[]);
const kCTSuperscriptAttributeName=$callSDK0(0xb03bc1d4fab4,void 0,[]);
const kCTTabColumnTerminatorsAttributeName=$callSDK0(0x47e8a019889bc,void 0,[]);
const kCTTrackingAttributeName=$callSDK0(739235631722546,void 0,[]);
const kCTTypesetterOptionAllowUnboundedLayout=$callSDK0(2147704918283,void 0,[]);
const kCTTypesetterOptionForcedEmbeddingLevel=$callSDK0(0x43367e59e387c,void 0,[]);
const kCTUnderlineColorAttributeName=$callSDK0(0xc9fd0cb45666b,void 0,[]);
const kCTUnderlineStyleAttributeName=$callSDK0(0x412a150945260,void 0,[]);
const kCTVerticalFormsAttributeName=$callSDK0(776892126640134,void 0,[]);
const kCTWritingDirectionAttributeName=$callSDK0(0x68d81998e5011,void 0,[]);
const ATSFONTREF_DEFINED=$callSDK0(569648682577,void 0,[]);
const kCTVersionNumber10_10=$callSDK0(0xf76c42cc5ee3a,void 0,[]);
const kCTVersionNumber10_11=$callSDK0(0x3ba0652e6d9a1,void 0,[]);
const kCTVersionNumber10_12=$callSDK0(0x5e10ce6a36e7a,void 0,[]);
const kCTVersionNumber10_13=$callSDK0(0x8248f3419846a,void 0,[]);
const kCTVersionNumber10_14=$callSDK0(537124088171152,void 0,[]);
const kCTVersionNumber10_15=$callSDK0(0x807b43381746c,void 0,[]);
const kCTVersionNumber10_5=$callSDK0(0x6ea7ef7d17340,void 0,[]);
const kCTVersionNumber10_5_2=$callSDK0(0x5b88da90f7f01,void 0,[]);
const kCTVersionNumber10_5_3=$callSDK0(0xb68ec41e14b1a,void 0,[]);
const kCTVersionNumber10_5_5=$callSDK0(0xe1a54d9d9250d,void 0,[]);
const kCTVersionNumber10_6=$callSDK0(0xd26623395c0cd,void 0,[]);
const kCTVersionNumber10_7=$callSDK0(0xfdbf52ea772fa,void 0,[]);
const kCTVersionNumber10_8=$callSDK0(0xad5ca13c0239,void 0,[]);
const kCTVersionNumber10_9=$callSDK0(338845798198297,void 0,[]);
const kCTVersionNumber11_0=$callSDK0(0xd639bf0fdf055,void 0,[]);
registerSDKClass("CoreText.ALMXGlyphEntry",ALMXGlyphEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.ALMXHeader",ALMXHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AnchorPoint",AnchorPoint,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AnchorPointTable",AnchorPointTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AnkrTable",AnkrTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AttributedString.AdaptiveImageGlyph",AttributedString_AdaptiveImageGlyph,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AttributedString.LineHeight",AttributedString_LineHeight,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AttributeScopes.CoreTextAttributes",AttributeScopes_CoreTextAttributes,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AttributeScopes.CoreTextAttributes.LineHeightAttribute",AttributeScopes_CoreTextAttributes_LineHeightAttribute,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.AttributeScopes.CoreTextAttributes.TextAlignmentAttribute",AttributeScopes_CoreTextAttributes_TextAlignmentAttribute,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnFormat0Part",BslnFormat0Part,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnFormat1Part",BslnFormat1Part,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnFormat2Part",BslnFormat2Part,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnFormat3Part",BslnFormat3Part,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnFormatUnion",BslnFormatUnion,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.BslnTable",BslnTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTFont",CTFont,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTFontCollection",CTFontCollection,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTFrame",CTFrame,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTFramesetter",CTFramesetter,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTGlyphInfo",CTGlyphInfo,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTLine",CTLine,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTMutableFontCollection",CTMutableFontCollection,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTParagraphStyle",CTParagraphStyle,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTParagraphStyleSetting",CTParagraphStyleSetting,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTRubyAnnotation",CTRubyAnnotation,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTRun",CTRun,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTRunDelegate",CTRunDelegate,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTRunDelegateCallbacks",CTRunDelegateCallbacks,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTTextTab",CTTextTab,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.CTTypesetter",CTTypesetter,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.FontVariation",FontVariation,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustDirectionTable",JustDirectionTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCAction",JustPCAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCActionSubrecord",JustPCActionSubrecord,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCConditionalAddAction",JustPCConditionalAddAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCDecompositionAction",JustPCDecompositionAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCDuctilityAction",JustPCDuctilityAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPCGlyphRepeatAddAction",JustPCGlyphRepeatAddAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustPostcompTable",JustPostcompTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustTable",JustTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustWidthDeltaEntry",JustWidthDeltaEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.JustWidthDeltaGroup",JustWidthDeltaGroup,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernFormatSpecificHeader",KernFormatSpecificHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernIndexArrayHeader",KernIndexArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernKerningPair",KernKerningPair,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernOffsetTable",KernOffsetTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernOrderedListEntry",KernOrderedListEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernOrderedListHeader",KernOrderedListHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernSimpleArrayHeader",KernSimpleArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernStateEntry",KernStateEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernStateHeader",KernStateHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernSubtableHeader",KernSubtableHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernTableHeader",KernTableHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernVersion0Header",KernVersion0Header,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KernVersion0SubtableHeader",KernVersion0SubtableHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxAnchorPointAction",KerxAnchorPointAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxControlPointAction",KerxControlPointAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxControlPointEntry",KerxControlPointEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxControlPointHeader",KerxControlPointHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxCoordinateAction",KerxCoordinateAction,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxFormatSpecificHeader",KerxFormatSpecificHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxIndexArrayHeader",KerxIndexArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxKerningPair",KerxKerningPair,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxOrderedListEntry",KerxOrderedListEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxOrderedListHeader",KerxOrderedListHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxSimpleArrayHeader",KerxSimpleArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxStateEntry",KerxStateEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxStateHeader",KerxStateHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxSubtableHeader",KerxSubtableHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.KerxTableHeader",KerxTableHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.LcarCaretClassEntry",LcarCaretClassEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.LcarCaretTable",LcarCaretTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.LtagStringRange",LtagStringRange,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.LtagTable",LtagTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortChain",MortChain,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortContextualSubtable",MortContextualSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortFeatureEntry",MortFeatureEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortInsertionSubtable",MortInsertionSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortLigatureSubtable",MortLigatureSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortRearrangementSubtable",MortRearrangementSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortSpecificSubtable",MortSpecificSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortSubtable",MortSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortSwashSubtable",MortSwashSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MortTable",MortTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxChain",MorxChain,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxContextualSubtable",MorxContextualSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxInsertionSubtable",MorxInsertionSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxLigatureSubtable",MorxLigatureSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxRearrangementSubtable",MorxRearrangementSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxSpecificSubtable",MorxSpecificSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxSubtable",MorxSubtable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.MorxTable",MorxTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.OpbdSideValues",OpbdSideValues,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.OpbdTable",OpbdTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.PropLookupSegment",PropLookupSegment,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.PropLookupSingle",PropLookupSingle,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.PropTable",PropTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.ROTAGlyphEntry",ROTAGlyphEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.ROTAHeader",ROTAHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntCMapEncoding",sfntCMapEncoding,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntCMapExtendedSubHeader",sfntCMapExtendedSubHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntCMapHeader",sfntCMapHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntCMapSubHeader",sfntCMapSubHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntDescriptorHeader",sfntDescriptorHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntDirectory",sfntDirectory,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntDirectoryEntry",sfntDirectoryEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntFeatureHeader",sfntFeatureHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntFeatureName",sfntFeatureName,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntFontDescriptor",sfntFontDescriptor,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntFontFeatureSetting",sfntFontFeatureSetting,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntFontRunFeature",sfntFontRunFeature,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntInstance",sfntInstance,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupArrayHeader",SFNTLookupArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupBinarySearchHeader",SFNTLookupBinarySearchHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupFormatSpecificHeader",SFNTLookupFormatSpecificHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupSegment",SFNTLookupSegment,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupSegmentHeader",SFNTLookupSegmentHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupSingle",SFNTLookupSingle,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupSingleHeader",SFNTLookupSingleHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupTable",SFNTLookupTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupTrimmedArrayHeader",SFNTLookupTrimmedArrayHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.SFNTLookupVectorHeader",SFNTLookupVectorHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntNameHeader",sfntNameHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntNameRecord",sfntNameRecord,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntVariationAxis",sfntVariationAxis,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.sfntVariationHeader",sfntVariationHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STClassTable",STClassTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STEntryOne",STEntryOne,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STEntryTwo",STEntryTwo,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STEntryZero",STEntryZero,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STHeader",STHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STXEntryOne",STXEntryOne,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STXEntryTwo",STXEntryTwo,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STXEntryZero",STXEntryZero,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.STXHeader",STXHeader,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.TrakTable",TrakTable,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.TrakTableData",TrakTableData,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreText.TrakTableEntry",TrakTableEntry,{module:"CoreText_b0e1456fef7e4b05",properties:{}});
export { ALMXGlyphEntry, ALMXHeader, AnchorPoint, AnchorPointTable, AnkrTable, AttributedString_AdaptiveImageGlyph, AttributedString_LineHeight, AttributeScopes_CoreTextAttributes, AttributeScopes_CoreTextAttributes_LineHeightAttribute, AttributeScopes_CoreTextAttributes_TextAlignmentAttribute, BslnFormat0Part, BslnFormat1Part, BslnFormat2Part, BslnFormat3Part, BslnFormatUnion, BslnTable, CTCharacterCollection, CTFont, CTFontCollection, CTFontCollectionCopyOptions, CTFontDescriptorMatchingState, CTFontFormat, CTFontManagerAutoActivationSetting, CTFontManagerScope, CTFontOptions, CTFontOrientation, CTFontStylisticClass, CTFontSymbolicTraits, CTFontTableOptions, CTFontUIFontType, CTFrame, CTFramePathFillRule, CTFrameProgression, CTFramesetter, CTGlyphInfo, CTLine, CTLineBoundsOptions, CTLineBreakMode, CTLineTruncationType, CTMutableFontCollection, CTParagraphStyle, CTParagraphStyleSetting, CTParagraphStyleSpecifier, CTRubyAlignment, CTRubyAnnotation, CTRubyOverhang, CTRubyPosition, CTRun, CTRunDelegate, CTRunDelegateCallbacks, CTRunStatus, CTTextAlignment, CTTextTab, CTTypesetter, CTUnderlineStyle, CTUnderlineStyleModifiers, CTWritingDirection, FontVariation, JustDirectionTable, JustPCAction, JustPCActionSubrecord, JustPCConditionalAddAction, JustPCDecompositionAction, JustPCDuctilityAction, JustPCGlyphRepeatAddAction, JustPostcompTable, JustTable, JustWidthDeltaEntry, JustWidthDeltaGroup, KernFormatSpecificHeader, KernIndexArrayHeader, KernKerningPair, KernOffsetTable, KernOrderedListEntry, KernOrderedListHeader, KernSimpleArrayHeader, KernStateEntry, KernStateHeader, KernSubtableHeader, KernTableHeader, KernVersion0Header, KernVersion0SubtableHeader, KerxAnchorPointAction, KerxControlPointAction, KerxControlPointEntry, KerxControlPointHeader, KerxCoordinateAction, KerxFormatSpecificHeader, KerxIndexArrayHeader, KerxKerningPair, KerxOrderedListEntry, KerxOrderedListHeader, KerxSimpleArrayHeader, KerxStateEntry, KerxStateHeader, KerxSubtableHeader, KerxTableHeader, LcarCaretClassEntry, LcarCaretTable, LtagStringRange, LtagTable, MortChain, MortContextualSubtable, MortFeatureEntry, MortInsertionSubtable, MortLigatureSubtable, MortRearrangementSubtable, MortSpecificSubtable, MortSubtable, MortSwashSubtable, MortTable, MorxChain, MorxContextualSubtable, MorxInsertionSubtable, MorxLigatureSubtable, MorxRearrangementSubtable, MorxSpecificSubtable, MorxSubtable, MorxTable, OpbdSideValues, OpbdTable, PropLookupSegment, PropLookupSingle, PropTable, ROTAGlyphEntry, ROTAHeader, sfntCMapEncoding, sfntCMapExtendedSubHeader, sfntCMapHeader, sfntCMapSubHeader, sfntDescriptorHeader, sfntDirectory, sfntDirectoryEntry, sfntFeatureHeader, sfntFeatureName, sfntFontDescriptor, sfntFontFeatureSetting, sfntFontRunFeature, sfntInstance, SFNTLookupArrayHeader, SFNTLookupBinarySearchHeader, SFNTLookupFormatSpecificHeader, SFNTLookupSegment, SFNTLookupSegmentHeader, SFNTLookupSingle, SFNTLookupSingleHeader, SFNTLookupTable, SFNTLookupTrimmedArrayHeader, SFNTLookupVectorHeader, sfntNameHeader, sfntNameRecord, sfntVariationAxis, sfntVariationHeader, STClassTable, STEntryOne, STEntryTwo, STEntryZero, STHeader, STXEntryOne, STXEntryTwo, STXEntryZero, STXHeader, TrakTable, TrakTableData, TrakTableEntry, CTFontCollectionCopyFontAttribute, CTFontCollectionCopyFontAttributes, CTFontCollectionCreateCopyWithFontDescriptors, CTFontCollectionCreateFromAvailableFonts, CTFontCollectionCreateMatchingFontDescriptors, CTFontCollectionCreateMatchingFontDescriptorsWithOptions, CTFontCollectionCreateWithFontDescriptors, CTFontCollectionGetTypeID, CTFontCopyAttribute, CTFontCopyAvailableTables, CTFontCopyCharacterSet, CTFontCopyDefaultCascadeListForLanguages, CTFontCopyDisplayName, CTFontCopyFamilyName, CTFontCopyFeatureSettings, CTFontCopyFeatures, CTFontCopyFontDescriptor, CTFontCopyFullName, CTFontCopyName, CTFontCopyNameForGlyph, CTFontCopyPostScriptName, CTFontCopySupportedLanguages, CTFontCopyTable, CTFontCopyTraits, CTFontCopyVariation, CTFontCopyVariationAxes, CTFontCreateCopyWithAttributes, CTFontCreateCopyWithFamily, CTFontCreateCopyWithSymbolicTraits, CTFontCreateForString, CTFontCreateForStringWithLanguage, CTFontCreatePathForGlyph, CTFontCreateUIFontForLanguage, CTFontCreateWithFontDescriptor, CTFontCreateWithFontDescriptorAndOptions, CTFontCreateWithGraphicsFont, CTFontCreateWithName, CTFontCreateWithNameAndOptions, CTFontDescriptorCopyAttributes, CTFontDescriptorCreateCopyWithAttributes, CTFontDescriptorCreateCopyWithFamily, CTFontDescriptorCreateCopyWithFeature, CTFontDescriptorCreateCopyWithSymbolicTraits, CTFontDescriptorCreateCopyWithVariation, CTFontDescriptorCreateMatchingFontDescriptor, CTFontDescriptorCreateMatchingFontDescriptors, CTFontDescriptorCreateWithAttributes, CTFontDescriptorCreateWithNameAndSize, CTFontDescriptorGetTypeID, CTFontDrawGlyphs, CTFontDrawImageFromAdaptiveImageProviderAtPoint, CTFontGetAdvancesForGlyphs, CTFontGetAscent, CTFontGetBoundingBox, CTFontGetBoundingRectsForGlyphs, CTFontGetCapHeight, CTFontGetDescent, CTFontGetGlyphCount, CTFontGetGlyphWithName, CTFontGetGlyphsForCharacters, CTFontGetLeading, CTFontGetLigatureCaretPositions, CTFontGetMatrix, CTFontGetOpticalBoundsForGlyphs, CTFontGetSize, CTFontGetSlantAngle, CTFontGetStringEncoding, CTFontGetSymbolicTraits, CTFontGetTypeID, CTFontGetTypographicBoundsForAdaptiveImageProvider, CTFontGetUIFontType, CTFontGetUnderlinePosition, CTFontGetUnderlineThickness, CTFontGetUnitsPerEm, CTFontGetVerticalTranslationsForGlyphs, CTFontGetXHeight, CTFontHasTable, CTFontManagerCopyRegisteredFontDescriptors, CTFontManagerCreateFontDescriptorFromData, CTFontManagerCreateFontDescriptorsFromData, CTFontManagerRegisterGraphicsFont, CTFontManagerRequestFonts, CTFontManagerUnregisterFontsForURL, CTFontManagerUnregisterGraphicsFont, CTFrameDraw, CTFrameGetFrameAttributes, CTFrameGetLineOrigins, CTFrameGetLines, CTFrameGetPath, CTFrameGetStringRange, CTFrameGetTypeID, CTFrameGetVisibleStringRange, CTFramesetterCreateFrame, CTFramesetterCreateWithAttributedString, CTFramesetterCreateWithTypesetter, CTFramesetterGetTypeID, CTFramesetterGetTypesetter, CTFramesetterSuggestFrameSizeWithConstraints, CTGetCoreTextVersion, CTGlyphInfoCreateWithCharacterIdentifier, CTGlyphInfoCreateWithGlyph, CTGlyphInfoCreateWithGlyphName, CTGlyphInfoGetCharacterCollection, CTGlyphInfoGetCharacterIdentifier, CTGlyphInfoGetGlyph, CTGlyphInfoGetGlyphName, CTGlyphInfoGetTypeID, CTLineCreateJustifiedLine, CTLineCreateTruncatedLine, CTLineCreateWithAttributedString, CTLineDraw, CTLineGetBoundsWithOptions, CTLineGetGlyphCount, CTLineGetGlyphRuns, CTLineGetImageBounds, CTLineGetOffsetForStringIndex, CTLineGetPenOffsetForFlush, CTLineGetStringIndexForPosition, CTLineGetStringRange, CTLineGetTrailingWhitespaceWidth, CTLineGetTypeID, CTLineGetTypographicBounds, CTParagraphStyleCreate, CTParagraphStyleCreateCopy, CTParagraphStyleGetTypeID, CTParagraphStyleGetValueForSpecifier, CTRubyAnnotationCreateCopy, CTRubyAnnotationCreateWithAttributes, CTRubyAnnotationGetAlignment, CTRubyAnnotationGetOverhang, CTRubyAnnotationGetSizeFactor, CTRubyAnnotationGetTextForPosition, CTRubyAnnotationGetTypeID, CTRunDelegateCreate, CTRunDelegateGetRefCon, CTRunDelegateGetTypeID, CTRunDraw, CTRunGetAdvances, CTRunGetAdvancesPtr, CTRunGetAttributes, CTRunGetBaseAdvancesAndOrigins, CTRunGetGlyphCount, CTRunGetGlyphs, CTRunGetGlyphsPtr, CTRunGetImageBounds, CTRunGetPositions, CTRunGetPositionsPtr, CTRunGetStatus, CTRunGetStringIndices, CTRunGetStringIndicesPtr, CTRunGetStringRange, CTRunGetTextMatrix, CTRunGetTypeID, CTRunGetTypographicBounds, CTTextTabCreate, CTTextTabGetAlignment, CTTextTabGetLocation, CTTextTabGetOptions, CTTextTabGetTypeID, CTTypesetterCreateLine, CTTypesetterCreateLineWithOffset, CTTypesetterCreateWithAttributedString, CTTypesetterCreateWithAttributedStringAndOptions, CTTypesetterGetTypeID, CTTypesetterSuggestClusterBreak, CTTypesetterSuggestClusterBreakWithOffset, CTTypesetterSuggestLineBreak, CTTypesetterSuggestLineBreakWithOffset, cmapFontTableTag, descriptorFontTableTag, featureFontTableTag, kANKRCurrentVersion, kAllTypeFeaturesOffSelector, kAllTypeFeaturesOnSelector, kAllTypographicFeaturesType, kAlternateKanaType, kAnnotationType, kCJKRomanSpacingType, kCJKSymbolAlternativesType, kCJKVerticalRomanPlacementType, kCaseSensitiveLayoutType, kCharacterAlternativesType, kCharacterShapeType, kContextualAlternatesType, kCursiveConnectionType, kDesignComplexityType, kDiacriticsType, kFractionsType, kIdeographicAlternativesType, kIdeographicSpacingType, kItalicCJKRomanType, kKanaSpacingType, kLanguageTagType, kLastFeatureType, kLetterCaseType, kLigaturesType, kLinguisticRearrangementType, kLowerCaseType, kMathematicalExtrasType, kNumberCaseType, kNumberSpacingType, kOrnamentSetsType, kOverlappingCharactersType, kRubyKanaType, kSmartSwashType, kStyleOptionsType, kStylisticAlternativesType, kTextSpacingType, kTransliterationType, kTypographicExtrasType, kUnicodeDecompositionType, kUpperCaseType, kVerticalPositionType, kVerticalSubstitutionType, kAlternateHorizKanaOffSelector, kAlternateHorizKanaOnSelector, kAlternateVertKanaOffSelector, kAlternateVertKanaOnSelector, kBSLNHangingBaseline, kBSLNIdeographicCenterBaseline, kBSLNIdeographicHighBaseline, kBSLNIdeographicLowBaseline, kBSLNLastBaseline, kBSLNMathBaseline, kBSLNNoBaseline, kBSLNNoBaselineOverride, kBSLNNumBaselineClasses, kBSLNRomanBaseline, kBSLNControlPointFormatNoMap, kBSLNControlPointFormatWithMap, kBSLNCurrentVersion, kBSLNDistanceFormatNoMap, kBSLNDistanceFormatWithMap, kBSLNTag, kCJKVerticalRomanCenteredSelector, kCJKVerticalRomanHBaselineSelector, kCTFontClassMaskShift, kCTFontPriorityComputer, kCTFontPriorityDynamic, kCTFontPriorityNetwork, kCTFontPriorityProcess, kCTFontPrioritySystem, kCTFontPriorityUser, kCTFontTableAcnt, kCTFontTableAnkr, kCTFontTableAvar, kCTFontTableBASE, kCTFontTableBdat, kCTFontTableBhed, kCTFontTableBloc, kCTFontTableBsln, kCTFontTableCBDT, kCTFontTableCBLC, kCTFontTableCFF2, kCTFontTableCFF, kCTFontTableCOLR, kCTFontTableCPAL, kCTFontTableCidg, kCTFontTableCmap, kCTFontTableCvar, kCTFontTableCvt, kCTFontTableDSIG, kCTFontTableEBDT, kCTFontTableEBLC, kCTFontTableEBSC, kCTFontTableFdsc, kCTFontTableFeat, kCTFontTableFmtx, kCTFontTableFond, kCTFontTableFpgm, kCTFontTableFvar, kCTFontTableGDEF, kCTFontTableGPOS, kCTFontTableGSUB, kCTFontTableGasp, kCTFontTableGlyf, kCTFontTableGvar, kCTFontTableHVAR, kCTFontTableHdmx, kCTFontTableHead, kCTFontTableHhea, kCTFontTableHmtx, kCTFontTableHsty, kCTFontTableJSTF, kCTFontTableJust, kCTFontTableKern, kCTFontTableKerx, kCTFontTableLTSH, kCTFontTableLcar, kCTFontTableLoca, kCTFontTableLtag, kCTFontTableMATH, kCTFontTableMERG, kCTFontTableMVAR, kCTFontTableMaxp, kCTFontTableMeta, kCTFontTableMort, kCTFontTableMorx, kCTFontTableName, kCTFontTableOS2, kCTFontTableOpbd, kCTFontTablePCLT, kCTFontTablePost, kCTFontTablePrep, kCTFontTableProp, kCTFontTableSTAT, kCTFontTableSVG, kCTFontTableSbit, kCTFontTableSbix, kCTFontTableTrak, kCTFontTableVDMX, kCTFontTableVORG, kCTFontTableVVAR, kCTFontTableVhea, kCTFontTableVmtx, kCTFontTableXref, kCTFontTableZapf, kCTRunDelegateCurrentVersion, kCTRunDelegateVersion1, kCTWritingDirectionEmbedding, kCTWritingDirectionOverride, kCanonicalCompositionOffSelector, kCanonicalCompositionOnSelector, kCompatibilityCompositionOffSelector, kCompatibilityCompositionOnSelector, kTranscodingCompositionOffSelector, kTranscodingCompositionOnSelector, kCaseSensitiveLayoutOffSelector, kCaseSensitiveLayoutOnSelector, kCaseSensitiveSpacingOffSelector, kCaseSensitiveSpacingOnSelector, kContextualAlternatesOffSelector, kContextualAlternatesOnSelector, kContextualSwashAlternatesOffSelector, kContextualSwashAlternatesOnSelector, kSwashAlternatesOffSelector, kSwashAlternatesOnSelector, kDefaultLowerCaseSelector, kLowerCasePetiteCapsSelector, kLowerCaseSmallCapsSelector, kDefaultUpperCaseSelector, kUpperCasePetiteCapsSelector, kUpperCaseSmallCapsSelector, kDesignLevel1Selector, kDesignLevel2Selector, kDesignLevel3Selector, kDesignLevel4Selector, kDesignLevel5Selector, kFontCopyrightName, kFontDescriptionName, kFontDesignerName, kFontDesignerURLName, kFontFamilyName, kFontFullName, kFontLastReservedName, kFontLicenseDescriptionName, kFontLicenseInfoURLName, kFontMacCompatibleFullName, kFontManufacturerName, kFontPostScriptCIDName, kFontPostscriptName, kFontPreferredFamilyName, kFontPreferredSubfamilyName, kFontSampleTextName, kFontStyleName, kFontTrademarkName, kFontUniqueName, kFontVendorURLName, kFontVersionName, kFontCustom16BitScript, kFontCustom816BitScript, kFontCustom8BitScript, kFontAlbanianLanguage, kFontAmharicLanguage, kFontArabicLanguage, kFontArmenianLanguage, kFontAssameseLanguage, kFontAymaraLanguage, kFontAzerbaijanArLanguage, kFontAzerbaijaniLanguage, kFontBasqueLanguage, kFontBengaliLanguage, kFontBulgarianLanguage, kFontBurmeseLanguage, kFontByelorussianLanguage, kFontCatalanLanguage, kFontChewaLanguage, kFontCroatianLanguage, kFontCzechLanguage, kFontDanishLanguage, kFontDutchLanguage, kFontDzongkhaLanguage, kFontEnglishLanguage, kFontEsperantoLanguage, kFontEstonianLanguage, kFontFaeroeseLanguage, kFontFarsiLanguage, kFontFinnishLanguage, kFontFlemishLanguage, kFontFrenchLanguage, kFontGallaLanguage, kFontGeorgianLanguage, kFontGermanLanguage, kFontGreekLanguage, kFontGuaraniLanguage, kFontGujaratiLanguage, kFontHebrewLanguage, kFontHindiLanguage, kFontHungarianLanguage, kFontIcelandicLanguage, kFontIndonesianLanguage, kFontIrishLanguage, kFontItalianLanguage, kFontJapaneseLanguage, kFontJavaneseRomLanguage, kFontKannadaLanguage, kFontKashmiriLanguage, kFontKazakhLanguage, kFontKhmerLanguage, kFontKirghizLanguage, kFontKoreanLanguage, kFontKurdishLanguage, kFontLaoLanguage, kFontLappishLanguage, kFontLatinLanguage, kFontLatvianLanguage, kFontLettishLanguage, kFontLithuanianLanguage, kFontMacedonianLanguage, kFontMalagasyLanguage, kFontMalayArabicLanguage, kFontMalayRomanLanguage, kFontMalayalamLanguage, kFontMalteseLanguage, kFontMarathiLanguage, kFontMoldavianLanguage, kFontMongolianCyrLanguage, kFontMongolianLanguage, kFontNepaliLanguage, kFontNorwegianLanguage, kFontOriyaLanguage, kFontOromoLanguage, kFontPashtoLanguage, kFontPersianLanguage, kFontPolishLanguage, kFontPortugueseLanguage, kFontPunjabiLanguage, kFontQuechuaLanguage, kFontRomanianLanguage, kFontRuandaLanguage, kFontRundiLanguage, kFontRussianLanguage, kFontSaamiskLanguage, kFontSanskritLanguage, kFontSerbianLanguage, kFontSimpChineseLanguage, kFontSindhiLanguage, kFontSinhaleseLanguage, kFontSlovakLanguage, kFontSlovenianLanguage, kFontSomaliLanguage, kFontSpanishLanguage, kFontSundaneseRomLanguage, kFontSwahiliLanguage, kFontSwedishLanguage, kFontTagalogLanguage, kFontTajikiLanguage, kFontTamilLanguage, kFontTatarLanguage, kFontTeluguLanguage, kFontThaiLanguage, kFontTibetanLanguage, kFontTigrinyaLanguage, kFontTradChineseLanguage, kFontTurkishLanguage, kFontTurkmenLanguage, kFontUighurLanguage, kFontUkrainianLanguage, kFontUrduLanguage, kFontUzbekLanguage, kFontVietnameseLanguage, kFontWelshLanguage, kFontYiddishLanguage, kFontMicrosoftStandardScript, kFontMicrosoftSymbolScript, kFontMicrosoftUCS4Script, kFontNoNameCode, kFontNoLanguageCode, kFontNoPlatformCode, kFontNoScriptCode, kFontAmharicScript, kFontArabicScript, kFontArmenianScript, kFontBengaliScript, kFontBurmeseScript, kFontChineseScript, kFontCyrillicScript, kFontDevanagariScript, kFontEastEuropeanRomanScript, kFontEthiopicScript, kFontExtendedArabicScript, kFontGeezScript, kFontGeorgianScript, kFontGreekScript, kFontGujaratiScript, kFontGurmukhiScript, kFontHebrewScript, kFontJapaneseScript, kFontKannadaScript, kFontKhmerScript, kFontKoreanScript, kFontLaotianScript, kFontMalayalamScript, kFontMongolianScript, kFontOriyaScript, kFontRSymbolScript, kFontRomanScript, kFontRussian, kFontSimpleChineseScript, kFontSindhiScript, kFontSinhaleseScript, kFontSlavicScript, kFontTamilScript, kFontTeluguScript, kFontThaiScript, kFontTibetanScript, kFontTraditionalChineseScript, kFontUninterpretedScript, kFontVietnameseScript, kFontISO10646_1993Semantics, kFontUnicodeDefaultSemantics, kFontUnicodeV1_1Semantics, kFontUnicodeV2_0BMPOnlySemantics, kFontUnicodeV2_0FullCoverageSemantics, kFontUnicodeV4_0VariationSequenceSemantics, kFontUnicode_FullRepertoire, kFontCustomPlatform, kFontMacintoshPlatform, kFontMicrosoftPlatform, kFontReservedPlatform, kFontUnicodePlatform, kFullWidthIdeographsSelector, kHalfWidthIdeographsSelector, kProportionalIdeographsSelector, kFullWidthKanaSelector, kProportionalKanaSelector, kDefaultCJKRomanSelector, kFullWidthCJKRomanSelector, kHalfWidthCJKRomanSelector, kProportionalCJKRomanSelector, kAsteriskToMultiplyOffSelector, kAsteriskToMultiplyOnSelector, kExponentsOffSelector, kExponentsOnSelector, kHyphenToMinusOffSelector, kHyphenToMinusOnSelector, kInequalityLigaturesOffSelector, kInequalityLigaturesOnSelector, kMathematicalGreekOffSelector, kMathematicalGreekOnSelector, kSlashToDivideOffSelector, kSlashToDivideOnSelector, kFormInterrobangOffSelector, kFormInterrobangOnSelector, kHyphenToEnDashOffSelector, kHyphenToEnDashOnSelector, kHyphensToEmDashOffSelector, kHyphensToEmDashOnSelector, kPeriodsToEllipsisOffSelector, kPeriodsToEllipsisOnSelector, kSlashedZeroOffSelector, kSlashedZeroOnSelector, kSmartQuotesOffSelector, kSmartQuotesOnSelector, kJUSTKashidaPriority, kJUSTLetterPriority, kJUSTNullPriority, kJUSTPriorityCount, kJUSTSpacePriority, kJUSTOverrideLimits, kJUSTOverridePriority, kJUSTOverrideUnlimited, kJUSTPriorityMask, kJUSTUnlimited, kJUSTCurrentVersion, kJUSTStandardFormat, kJUSTTag, kJUSTnoGlyphcode, kJUSTpcConditionalAddAction, kJUSTpcDecompositionAction, kJUSTpcDuctilityAction, kJUSTpcGlyphRepeatAddAction, kJUSTpcGlyphStretchAction, kJUSTpcUnconditionalAddAction, kKERNCrossStreamResetNote, kKERNLineEndKerning, kKERNLineStart, kKERNNoCrossKerning, kKERNNoStakeNote, kKERNNotApplied, kKERNNotesRequested, kKERNIndexArray, kKERNOrderedList, kKERNSimpleArray, kKERNStateTable, kKERNCrossStream, kKERNCurrentVersion, kKERNFormatMask, kKERNResetCrossStream, kKERNTag, kKERNUnusedBits, kKERNVariation, kKERNVertical, kKERXActionOffsetMask, kKERXActionTypeAnchorPoints, kKERXActionTypeControlPoints, kKERXActionTypeCoordinates, kKERXActionTypeMask, kKERXUnusedFlags, kKERXCrossStreamResetNote, kKERXLineEndKerning, kKERXLineStart, kKERXNoCrossKerning, kKERXNoStakeNote, kKERXNotApplied, kKERXNotesRequested, kKERXControlPoint, kKERXIndexArray, kKERXOrderedList, kKERXSimpleArray, kKERXStateTable, kKERXCrossStream, kKERXCurrentVersion, kKERXDescending, kKERXFormatMask, kKERXResetCrossStream, kKERXTag, kKERXUnusedBits, kKERXVariation, kKERXVertical, kKERXValuesAreLong, kLCARCtlPointFormat, kLCARCurrentVersion, kLCARLinearFormat, kLCARTag, kLTAGCurrentVersion, kLinguisticRearrangementOffSelector, kLinguisticRearrangementOnSelector, kLowerCaseNumbersSelector, kUpperCaseNumbersSelector, kMORTContextualType, kMORTCoverDescending, kMORTCoverIgnoreVertical, kMORTCoverTypeMask, kMORTCoverVertical, kMORTCurrInsertBefore, kMORTCurrInsertCountMask, kMORTCurrInsertCountShift, kMORTCurrInsertKashidaLike, kMORTCurrJustTableCountMask, kMORTCurrJustTableCountShift, kMORTCurrentVersion, kMORTDoInsertionsBefore, kMORTInsertionType, kMORTInsertionsCountMask, kMORTIsSplitVowelPiece, kMORTLigFormOffsetMask, kMORTLigFormOffsetShift, kMORTLigLastAction, kMORTLigStoreLigature, kMORTLigatureType, kMORTMarkInsertBefore, kMORTMarkInsertCountMask, kMORTMarkInsertCountShift, kMORTMarkInsertKashidaLike, kMORTMarkJustTableCountMask, kMORTMarkJustTableCountShift, kMORTRearrangementType, kMORTSwashType, kMORTTag, kMORTraCDx, kMORTraCDxA, kMORTraCDxAB, kMORTraCDxBA, kMORTraDCx, kMORTraDCxA, kMORTraDCxAB, kMORTraDCxBA, kMORTraDx, kMORTraDxA, kMORTraDxAB, kMORTraDxBA, kMORTraNoAction, kMORTraxA, kMORTraxAB, kMORTraxBA, kMORXCoverDescending, kMORXCoverIgnoreVertical, kMORXCoverLogicalOrder, kMORXCoverTypeMask, kMORXCoverVertical, kMORXCurrentVersion, kMORXTag, kMonospacedNumbersSelector, kProportionalNumbersSelector, kQuarterWidthNumbersSelector, kThirdWidthNumbersSelector, kNoAlternatesSelector, kBoxAnnotationSelector, kCircleAnnotationSelector, kDiamondAnnotationSelector, kInvertedBoxAnnotationSelector, kInvertedCircleAnnotationSelector, kInvertedRoundedBoxAnnotationSelector, kNoAnnotationSelector, kParenthesisAnnotationSelector, kPeriodAnnotationSelector, kRomanNumeralAnnotationSelector, kRoundedBoxAnnotationSelector, kCJKItalicRomanOffSelector, kCJKItalicRomanOnSelector, kCJKItalicRomanSelector, kNoCJKItalicRomanSelector, kCJKSymbolAltFiveSelector, kCJKSymbolAltFourSelector, kCJKSymbolAltOneSelector, kCJKSymbolAltThreeSelector, kCJKSymbolAltTwoSelector, kNoCJKSymbolAlternativesSelector, kDiagonalFractionsSelector, kNoFractionsSelector, kVerticalFractionsSelector, kIdeographicAltFiveSelector, kIdeographicAltFourSelector, kIdeographicAltOneSelector, kIdeographicAltThreeSelector, kIdeographicAltTwoSelector, kNoIdeographicAlternativesSelector, kDecorativeBordersSelector, kDingbatsSelector, kFleuronsSelector, kInternationalSymbolsSelector, kMathSymbolsSelector, kNoOrnamentsSelector, kPiCharactersSelector, kNoRubyKanaSelector, kRubyKanaOffSelector, kRubyKanaOnSelector, kRubyKanaSelector, kDisplayTextSelector, kEngravedTextSelector, kIlluminatedCapsSelector, kNoStyleOptionsSelector, kTallCapsSelector, kTitlingCapsSelector, kNoStylisticAlternatesSelector, kStylisticAltEightOffSelector, kStylisticAltEightOnSelector, kStylisticAltEighteenOffSelector, kStylisticAltEighteenOnSelector, kStylisticAltElevenOffSelector, kStylisticAltElevenOnSelector, kStylisticAltFifteenOffSelector, kStylisticAltFifteenOnSelector, kStylisticAltFiveOffSelector, kStylisticAltFiveOnSelector, kStylisticAltFourOffSelector, kStylisticAltFourOnSelector, kStylisticAltFourteenOffSelector, kStylisticAltFourteenOnSelector, kStylisticAltNineOffSelector, kStylisticAltNineOnSelector, kStylisticAltNineteenOffSelector, kStylisticAltNineteenOnSelector, kStylisticAltOneOffSelector, kStylisticAltOneOnSelector, kStylisticAltSevenOffSelector, kStylisticAltSevenOnSelector, kStylisticAltSeventeenOffSelector, kStylisticAltSeventeenOnSelector, kStylisticAltSixOffSelector, kStylisticAltSixOnSelector, kStylisticAltSixteenOffSelector, kStylisticAltSixteenOnSelector, kStylisticAltTenOffSelector, kStylisticAltTenOnSelector, kStylisticAltThirteenOffSelector, kStylisticAltThirteenOnSelector, kStylisticAltThreeOffSelector, kStylisticAltThreeOnSelector, kStylisticAltTwelveOffSelector, kStylisticAltTwelveOnSelector, kStylisticAltTwentyOffSelector, kStylisticAltTwentyOnSelector, kStylisticAltTwoOffSelector, kStylisticAltTwoOnSelector, kHanjaToHangulAltOneSelector, kHanjaToHangulAltThreeSelector, kHanjaToHangulAltTwoSelector, kHanjaToHangulSelector, kHiraganaToKatakanaSelector, kKanaToRomanizationSelector, kKatakanaToHiraganaSelector, kNoTransliterationSelector, kRomanizationToHiraganaSelector, kRomanizationToKatakanaSelector, kInferiorsSelector, kNormalPositionSelector, kOrdinalsSelector, kScientificInferiorsSelector, kSuperiorsSelector, kOPBDControlPointFormat, kOPBDCurrentVersion, kOPBDDistanceFormat, kOPBDTag, kPROPALDirectionClass, kPROPANDirectionClass, kPROPBNDirectionClass, kPROPCSDirectionClass, kPROPENDirectionClass, kPROPESDirectionClass, kPROPETDirectionClass, kPROPLDirectionClass, kPROPLREDirectionClass, kPROPLRODirectionClass, kPROPNSMDirectionClass, kPROPNumDirectionClasses, kPROPONDirectionClass, kPROPPDFDirectionClass, kPROPPSDirectionClass, kPROPRDirectionClass, kPROPRLEDirectionClass, kPROPRLODirectionClass, kPROPSDirectionClass, kPROPSENDirectionClass, kPROPWSDirectionClass, kPROPCanHangLTMask, kPROPCanHangRBMask, kPROPCurrentVersion, kPROPDirectionMask, kPROPIsFloaterMask, kPROPPairOffsetMask, kPROPPairOffsetShift, kPROPPairOffsetSign, kPROPRightConnectMask, kPROPTag, kPROPUseRLPairMask, kPROPZeroReserved, kPreventOverlapOffSelector, kPreventOverlapOnSelector, kAltHalfWidthTextSelector, kAltProportionalTextSelector, kHalfWidthTextSelector, kMonospacedTextSelector, kProportionalTextSelector, kQuarterWidthTextSelector, kThirdWidthTextSelector, kAbbrevSquaredLigaturesOffSelector, kAbbrevSquaredLigaturesOnSelector, kCommonLigaturesOffSelector, kCommonLigaturesOnSelector, kContextualLigaturesOffSelector, kContextualLigaturesOnSelector, kDiphthongLigaturesOffSelector, kDiphthongLigaturesOnSelector, kHistoricalLigaturesOffSelector, kHistoricalLigaturesOnSelector, kLogosOffSelector, kLogosOnSelector, kRareLigaturesOffSelector, kRareLigaturesOnSelector, kRebusPicturesOffSelector, kRebusPicturesOnSelector, kRequiredLigaturesOffSelector, kRequiredLigaturesOnSelector, kSquaredLigaturesOffSelector, kSquaredLigaturesOnSelector, kSymbolLigaturesOffSelector, kSymbolLigaturesOnSelector, kSFNTLookupSegmentArray, kSFNTLookupSegmentSingle, kSFNTLookupSimpleArray, kSFNTLookupSingleTable, kSFNTLookupTrimmedArray, kSFNTLookupVector, kSTClassDeletedGlyph, kSTClassEndOfLine, kSTClassEndOfText, kSTClassOutOfBounds, kSTLigActionMask, kSTMarkEnd, kSTNoAdvance, kSTRearrVerbMask, kSTSetMark, kSTKCrossStreamReset, kSTXHasLigAction, kDecomposeDiacriticsSelector, kHideDiacriticsSelector, kShowDiacriticsSelector, kSubstituteVerticalFormsOffSelector, kSubstituteVerticalFormsOnSelector, kTRAKCurrentVersion, kTRAKTag, kTRAKUniformFormat, kExpertCharactersSelector, kHojoCharactersSelector, kJIS1978CharactersSelector, kJIS1983CharactersSelector, kJIS1990CharactersSelector, kJIS2004CharactersSelector, kNLCCharactersSelector, kSimplifiedCharactersSelector, kTraditionalAltFiveSelector, kTraditionalAltFourSelector, kTraditionalAltOneSelector, kTraditionalAltThreeSelector, kTraditionalAltTwoSelector, kTraditionalCharactersSelector, kTraditionalNamesCharactersSelector, kCursiveSelector, kPartiallyConnectedSelector, kUnconnectedSelector, kAllCapsSelector, kAllLowerCaseSelector, kInitialCapsAndSmallCapsSelector, kInitialCapsSelector, kSmallCapsSelector, kUpperAndLowerCaseSelector, kLineFinalSwashesOffSelector, kLineFinalSwashesOnSelector, kLineInitialSwashesOffSelector, kLineInitialSwashesOnSelector, kNonFinalSwashesOffSelector, kNonFinalSwashesOnSelector, kWordFinalSwashesOffSelector, kWordFinalSwashesOnSelector, kWordInitialSwashesOffSelector, kWordInitialSwashesOnSelector, nameFontTableTag, nonGlyphID, os2FontTableTag, sizeof_sfntCMapEncoding, sizeof_sfntCMapExtendedSubHeader, sizeof_sfntCMapHeader, sizeof_sfntCMapSubHeader, sizeof_sfntDescriptorHeader, sizeof_sfntDirectory, sizeof_sfntInstance, sizeof_sfntNameHeader, sizeof_sfntNameRecord, sizeof_sfntVariationAxis, sizeof_sfntVariationHeader, variationFontTableTag, kCTAdaptiveImageProviderAttributeName, kCTBackgroundColorAttributeName, kCTBaselineClassAttributeName, kCTBaselineClassHanging, kCTBaselineClassIdeographicCentered, kCTBaselineClassIdeographicHigh, kCTBaselineClassIdeographicLow, kCTBaselineClassMath, kCTBaselineClassRoman, kCTBaselineInfoAttributeName, kCTBaselineOffsetAttributeName, kCTBaselineOriginalFont, kCTBaselineReferenceFont, kCTBaselineReferenceInfoAttributeName, kCTCharacterShapeAttributeName, kCTFontAttributeName, kCTFontBaselineAdjustAttribute, kCTFontCascadeListAttribute, kCTFontCharacterSetAttribute, kCTFontCollectionRemoveDuplicatesOption, kCTFontCopyrightNameKey, kCTFontDescriptionNameKey, kCTFontDescriptorLanguageAttribute, kCTFontDescriptorMatchingCurrentAssetSize, kCTFontDescriptorMatchingDescriptors, kCTFontDescriptorMatchingError, kCTFontDescriptorMatchingPercentage, kCTFontDescriptorMatchingResult, kCTFontDescriptorMatchingSourceDescriptor, kCTFontDescriptorMatchingTotalAssetSize, kCTFontDescriptorMatchingTotalDownloadedSize, kCTFontDesignerNameKey, kCTFontDesignerURLNameKey, kCTFontDisplayNameAttribute, kCTFontDownloadableAttribute, kCTFontDownloadedAttribute, kCTFontEnabledAttribute, kCTFontFamilyNameAttribute, kCTFontFamilyNameKey, kCTFontFeatureSampleTextKey, kCTFontFeatureSelectorDefaultKey, kCTFontFeatureSelectorIdentifierKey, kCTFontFeatureSelectorNameKey, kCTFontFeatureSelectorSettingKey, kCTFontFeatureSettingsAttribute, kCTFontFeatureTooltipTextKey, kCTFontFeatureTypeExclusiveKey, kCTFontFeatureTypeIdentifierKey, kCTFontFeatureTypeNameKey, kCTFontFeatureTypeSelectorsKey, kCTFontFeaturesAttribute, kCTFontFixedAdvanceAttribute, kCTFontFormatAttribute, kCTFontFullNameKey, kCTFontLanguagesAttribute, kCTFontLicenseNameKey, kCTFontLicenseURLNameKey, kCTFontMacintoshEncodingsAttribute, kCTFontManagerErrorDomain, kCTFontManagerErrorFontAssetNameKey, kCTFontManagerErrorFontDescriptorsKey, kCTFontManagerErrorFontURLsKey, kCTFontManagerRegisteredFontsChangedNotification, kCTFontManufacturerNameKey, kCTFontMatrixAttribute, kCTFontOpenTypeFeatureTag, kCTFontOpenTypeFeatureValue, kCTFontOpticalSizeAttribute, kCTFontOrientationAttribute, kCTFontPostScriptCIDNameKey, kCTFontPostScriptNameKey, kCTFontPriorityAttribute, kCTFontRegistrationScopeAttribute, kCTFontRegistrationUserInfoAttribute, kCTFontSampleTextNameKey, kCTFontSizeAttribute, kCTFontSlantTrait, kCTFontStyleNameAttribute, kCTFontStyleNameKey, kCTFontSubFamilyNameKey, kCTFontSymbolicTrait, kCTFontTrademarkNameKey, kCTFontTraitsAttribute, kCTFontURLAttribute, kCTFontUniqueNameKey, kCTFontVariationAttribute, kCTFontVariationAxesAttribute, kCTFontVariationAxisDefaultValueKey, kCTFontVariationAxisHiddenKey, kCTFontVariationAxisIdentifierKey, kCTFontVariationAxisMaximumValueKey, kCTFontVariationAxisMinimumValueKey, kCTFontVariationAxisNameKey, kCTFontVendorURLNameKey, kCTFontVersionNameKey, kCTFontWeightTrait, kCTFontWidthTrait, kCTForegroundColorAttributeName, kCTForegroundColorFromContextAttributeName, kCTFrameClippingPathsAttributeName, kCTFramePathClippingPathAttributeName, kCTFramePathFillRuleAttributeName, kCTFramePathWidthAttributeName, kCTFrameProgressionAttributeName, kCTGlyphInfoAttributeName, kCTHorizontalInVerticalFormsAttributeName, kCTKernAttributeName, kCTLanguageAttributeName, kCTLigatureAttributeName, kCTParagraphStyleAttributeName, kCTRubyAnnotationAttributeName, kCTRubyAnnotationScaleToFitAttributeName, kCTRubyAnnotationSizeFactorAttributeName, kCTRunDelegateAttributeName, kCTStrokeColorAttributeName, kCTStrokeWidthAttributeName, kCTSuperscriptAttributeName, kCTTabColumnTerminatorsAttributeName, kCTTrackingAttributeName, kCTTypesetterOptionAllowUnboundedLayout, kCTTypesetterOptionForcedEmbeddingLevel, kCTUnderlineColorAttributeName, kCTUnderlineStyleAttributeName, kCTVerticalFormsAttributeName, kCTWritingDirectionAttributeName, ATSFONTREF_DEFINED, kCTVersionNumber10_10, kCTVersionNumber10_11, kCTVersionNumber10_12, kCTVersionNumber10_13, kCTVersionNumber10_14, kCTVersionNumber10_15, kCTVersionNumber10_5, kCTVersionNumber10_5_2, kCTVersionNumber10_5_3, kCTVersionNumber10_5_5, kCTVersionNumber10_6, kCTVersionNumber10_7, kCTVersionNumber10_8, kCTVersionNumber10_9, kCTVersionNumber11_0 };
