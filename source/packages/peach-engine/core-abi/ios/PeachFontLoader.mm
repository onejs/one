// expo-font's native half (expo-font/ios/FontLoaderModule.swift, FontUtils.swift,
// FontFamilyAliasManager.swift, UIFont+FontFamilyAlias.swift) for hosts without
// ExpoModulesCore, so expo-font's JavaScript runs unchanged. A family that
// finishes loading posts PeachFontFamilyLoaded before its promise settles.
#import "PeachText.h"
#import "PeachContainer.h"
#import <CoreText/CoreText.h>
#if !PEACH_PLAIN_IOS
#import <React/RCTBridgeModule.h>
#endif
#import <objc/runtime.h>
#include <cmath>
#include <mutex>
#include <tuple>
#include <utility>
#include <vector>

NSNotificationName const PeachFontFamilyLoaded = @"PeachFontFamilyLoaded";

namespace {
struct Face {
  NSURL* url;
  NSArray<NSString*>* names;
};

std::mutex aliasLock;
std::vector<std::pair<NSString*, std::vector<Face>>>& aliases() {
  static std::vector<std::pair<NSString*, std::vector<Face>>> entries;
  return entries;
}
std::vector<Face>* facesFor(NSString* alias) {
  for (auto& [name, faces] : aliases())
    if ([name isEqualToString:alias]) return &faces;
  return nullptr;
}

BOOL hasAlias(NSString* alias) {
  std::lock_guard lock(aliasLock);
  auto faces = facesFor(alias);
  return faces && !faces->empty();
}

BOOL hasRegisteredUrlForAlias(NSURL* url, NSString* alias) {
  std::lock_guard lock(aliasLock);
  auto faces = facesFor(alias);
  if (!faces) return NO;
  for (auto& face : *faces)
    if ([face.url isEqual:url]) return YES;
  return NO;
}

BOOL hasRegisteredUrl(NSURL* url) {
  std::lock_guard lock(aliasLock);
  for (auto& [name, faces] : aliases())
    for (auto& face : faces)
      if ([face.url isEqual:url]) return YES;
  return NO;
}

NSArray<NSURL*>* registeredUrls(NSString* alias) {
  std::lock_guard lock(aliasLock);
  NSMutableArray* urls = [NSMutableArray array];
  if (auto faces = facesFor(alias))
    for (auto& face : *faces) [urls addObject:face.url];
  return urls;
}

NSArray<NSString*>* postScriptNamesForAlias(NSString* alias) {
  std::lock_guard lock(aliasLock);
  NSMutableArray* names = [NSMutableArray array];
  if (auto faces = facesFor(alias))
    for (auto& face : *faces) [names addObjectsFromArray:face.names];
  return names;
}

BOOL hasSingleFace(NSString* alias) {
  std::lock_guard lock(aliasLock);
  auto faces = facesFor(alias);
  return faces && faces->size() == 1;
}

void swizzleFontNames();

void setFaces(std::vector<Face> faces, NSString* alias) {
  swizzleFontNames();
  {
    std::lock_guard lock(aliasLock);
    if (auto existing = facesFor(alias)) *existing = std::move(faces);
    else aliases().emplace_back(alias, std::move(faces));
  }
  PeachClearBarFontCache();
}
}  // namespace

@implementation UIFont (PeachFontFamilyAlias)
+ (NSArray<NSString*>*)peach_fontNamesForFamilyName:(NSString*)familyName {
  NSArray<NSString*>* fontNames = [UIFont peach_fontNamesForFamilyName:familyName];
  if (fontNames.count) return fontNames;
  NSArray<NSString*>* aliased = postScriptNamesForAlias(familyName);
  const BOOL canExpandAsFamily = hasSingleFace(familyName);
  NSMutableArray<NSString*>* result = [NSMutableArray array];
  for (NSString* name in aliased) {
    NSArray<NSString*>* expanded = canExpandAsFamily ? [UIFont peach_fontNamesForFamilyName:name] : @[];
    for (NSString* expandedName in expanded.count ? expanded : @[name])
      if (![result containsObject:expandedName]) [result addObject:expandedName];
  }
  return result;
}
@end

namespace {
void swizzleFontNames() {
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    Method original = class_getClassMethod(UIFont.class, @selector(fontNamesForFamilyName:));
    Method replacement = class_getClassMethod(UIFont.class, @selector(peach_fontNamesForFamilyName:));
    if (original && replacement) method_exchangeImplementations(original, replacement);
    else NSLog(@"expo-font is unable to swizzle `UIFont.fontNames(forFamilyName:)`");
  });
}

NSError* fontError(NSString* code, NSString* reason) {
  return [NSError errorWithDomain:@"ExpoFontLoader" code:0 userInfo:@{NSLocalizedDescriptionKey: reason, @"code": code}];
}

NSArray<NSDictionary*>* descriptorsAt(NSURL* url) {
  NSArray* descriptors = CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)url));
  return descriptors;
}

NSString* attribute(id descriptor, CFStringRef key) {
  id value = CFBridgingRelease(CTFontDescriptorCopyAttribute((__bridge CTFontDescriptorRef)descriptor, key));
  return [value isKindOfClass:NSString.class] ? value : nil;
}

NSArray<NSString*>* queryCustomNativeFonts() {
  NSArray* fontFilePaths = [NSBundle.mainBundle objectForInfoDictionaryKey:@"UIAppFonts"];
  if (![fontFilePaths isKindOfClass:NSArray.class]) return @[];
  NSMutableArray<NSString*>* families = [NSMutableArray array];
  for (NSString* path in fontFilePaths) {
    NSURL* url = [NSBundle.mainBundle URLForResource:path withExtension:nil];
    if (!url) continue;
    for (id descriptor in descriptorsAt(url)) {
      NSString* family = attribute(descriptor, kCTFontFamilyNameAttribute);
      if (family && ![families containsObject:family]) [families addObject:family];
    }
  }
  NSMutableArray<NSString*>* names = [NSMutableArray array];
  for (NSString* family in families) [names addObjectsFromArray:[UIFont fontNamesForFamilyName:family]];
  return names;
}

NSString* defaultInstancePostScriptName(NSURL* url) {
  CGDataProviderRef provider = CGDataProviderCreateWithURL((__bridge CFURLRef)url);
  if (!provider) return nil;
  CGFontRef font = CGFontCreateWithDataProvider(provider);
  CGDataProviderRelease(provider);
  if (!font) return nil;
  NSString* name = CFBridgingRelease(CGFontCopyPostScriptName(font));
  CGFontRelease(font);
  return name;
}

NSArray<NSString*>* postScriptNames(NSURL* url, NSString* alias, NSError** error) {
  NSArray* descriptors = descriptorsAt(url);
  if (!descriptors) {
    *error = fontError(@"ERR_FONT_CREATION_FAILED",
      [NSString stringWithFormat:@"Could not create font from loaded data for '%@'", alias]);
    return nil;
  }
  NSMutableArray<NSString*>* names = [NSMutableArray array];
  BOOL hasVariationAxes = NO;
  for (id descriptor in descriptors) {
    if (NSString* name = attribute(descriptor, kCTFontNameAttribute)) [names addObject:name];
    NSArray* axes = CFBridgingRelease(CTFontDescriptorCopyAttribute((__bridge CTFontDescriptorRef)descriptor,
      kCTFontVariationAxesAttribute));
    if ([axes isKindOfClass:NSArray.class] && axes.count) hasVariationAxes = YES;
  }
  if (!names.count) {
    *error = fontError(@"ERR_FONT_NO_POST_SCRIPT", [NSString stringWithFormat:
      @"Could not create font '%@' from loaded data because it is missing the PostScript name", alias]);
    return nil;
  }
  NSString* defaultName = defaultInstancePostScriptName(url);
  if (hasVariationAxes && names.count > 1) {
    const NSUInteger index = defaultName ? [names indexOfObject:defaultName] : NSNotFound;
    if (index != NSNotFound) {
      [names removeObjectAtIndex:index];
      [names insertObject:defaultName atIndex:0];
    } else {
      NSLog(@"expo-font could not find the default instance of font file '%@' among its %lu named instances. "
             "`fontWeight` may pick the wrong face for '%@'.", url.lastPathComponent, (unsigned long)names.count, alias);
    }
    return names;
  }
  return @[defaultName ?: names[0]];
}

// kCTFontWeightTrait is 0 for regular, negative for lighter, positive for bolder
BOOL fontTraits(NSURL* url, BOOL* isItalic, CGFloat* weightTrait) {
  NSArray* descriptors = descriptorsAt(url);
  if (!descriptors.count) return NO;
  NSString* defaultName = defaultInstancePostScriptName(url);
  id chosen = nil;
  if (defaultName)
    for (id descriptor in descriptors)
      if ([attribute(descriptor, kCTFontNameAttribute) isEqualToString:defaultName]) {
        chosen = descriptor;
        break;
      }
  if (!chosen && descriptors.count > 1)
    NSLog(@"expo-font could not find the default instance of font file '%@' among its %lu descriptors. "
           "`fontWeight` may pick the wrong face for this family.", url.lastPathComponent, (unsigned long)descriptors.count);
  NSDictionary* traits = CFBridgingRelease(CTFontDescriptorCopyAttribute(
    (__bridge CTFontDescriptorRef)(chosen ?: descriptors[0]), kCTFontTraitsAttribute));
  if (![traits isKindOfClass:NSDictionary.class]) return NO;
  const uint32_t symbolic = [traits[(__bridge NSString*)kCTFontSymbolicTrait] unsignedIntValue];
  *isItalic = (symbolic & kCTFontTraitItalic) != 0;
  *weightTrait = [traits[(__bridge NSString*)kCTFontWeightTrait] doubleValue];
  return YES;
}

// whether this url owns a registration rather than a duplicate name at another url
BOOL registerFont(NSURL* url, NSString* alias, NSError** error) {
  CFErrorRef failure = nullptr;
  if (CTFontManagerRegisterFontsForURL((__bridge CFURLRef)url, kCTFontManagerScopeProcess, &failure) || !failure)
    return YES;
  NSError* cause = CFBridgingRelease(failure);
  if (cause.code == kCTFontManagerErrorAlreadyRegistered) return YES;
  if (cause.code == kCTFontManagerErrorDuplicatedName) return NO;
  *error = fontError(@"ERR_FONT_REGISTRATION_FAILED", [NSString stringWithFormat:
    @"Registering '%@' font failed with message: '%@'. CTFontManagerError code: %ld", alias,
    cause.localizedDescription, (long)cause.code]);
  return NO;
}

// whether the font is unregistered once this returns
BOOL unregisterFont(NSURL* url, NSError** error) {
  CFErrorRef failure = nullptr;
  if (CTFontManagerUnregisterFontsForURL((__bridge CFURLRef)url, kCTFontManagerScopeProcess, &failure) || !failure)
    return YES;
  NSError* cause = CFBridgingRelease(failure);
  if (cause.code == kCTFontManagerErrorSystemRequired || cause.code == kCTFontManagerErrorInUse) return NO;
  if (cause.code == kCTFontManagerErrorNotRegistered) return YES;
  *error = fontError(@"ERR_UNREGISTERING_FONT_FAILED",
    [NSString stringWithFormat:@"Unregistering font failed with message: '%@'", cause.localizedDescription]);
  return NO;
}

// ExpoModulesCore's URL conversion: a string without a scheme is a file path
NSURL* convertURL(id value) {
  if (![value isKindOfClass:NSString.class]) return nil;
  NSString* string = value;
  NSURL* url = [NSURL URLWithString:string];
  if (!url) url = [NSURL URLWithString:[string stringByAddingPercentEncodingWithAllowedCharacters:
    NSCharacterSet.URLFragmentAllowedCharacterSet]];
  if (!url.scheme) url = [NSURL fileURLWithPath:string];
  return url;
}

struct FaceInfo {
  NSURL* url;
  NSUInteger index;
  BOOL readable;
  BOOL isItalic;
  CGFloat weightTrait;
  NSInteger jsWeight;
  BOOL jsIsItalic;
};

// ranks by file traits only when every face's traits are readable
const FaceInfo* defaultFace(const std::vector<FaceInfo>& faces) {
  if (faces.empty()) return nullptr;
  BOOL allReadable = YES;
  for (auto& face : faces) allReadable = allReadable && face.readable;
  const FaceInfo* best = &faces[0];
  for (auto& face : faces) {
    if (allReadable) {
      auto key = [](const FaceInfo& f) { return std::make_tuple(std::fabs(f.weightTrait), f.isItalic ? 1 : 0, f.index); };
      if (key(face) < key(*best)) best = &face;
    } else {
      const NSInteger distance = labs(face.jsWeight - 400), bestDistance = labs(best->jsWeight - 400);
      if (distance != bestDistance ? distance < bestDistance
          : face.jsIsItalic != best->jsIsItalic ? !face.jsIsItalic : face.index < best->index)
        best = &face;
    }
  }
  return best;
}
}  // namespace

#if !PEACH_PLAIN_IOS
@interface PeachFontLoader : NSObject <RCTBridgeModule>
@end

@implementation PeachFontLoader {
  NSArray<NSString*>* _registeredFonts;
}
RCT_EXPORT_MODULE(ExpoFontLoader)

- (NSArray<NSString*>*)registeredFonts {
  if (!_registeredFonts) _registeredFonts = queryCustomNativeFonts();
  return _registeredFonts;
}

- (void)addRegisteredFont:(NSString*)alias {
  NSMutableOrderedSet* fonts = [NSMutableOrderedSet orderedSetWithArray:self.registeredFonts];
  [fonts addObject:alias];
  _registeredFonts = fonts.array;
}

// text that measured with a fallback re-measures before the promise settles
- (void)loaded:(NSString*)alias resolve:(RCTPromiseResolveBlock)resolve {
  dispatch_async(dispatch_get_main_queue(), ^{
    PeachClearBarFontCache();
    [NSNotificationCenter.defaultCenter postNotificationName:PeachFontFamilyLoaded object:alias];
    resolve(nil);
  });
}

RCT_EXPORT_BLOCKING_SYNCHRONOUS_METHOD(getLoadedFonts) { return self.registeredFonts; }

RCT_EXPORT_METHOD(loadAsync:(NSString*)alias localUri:(NSString*)localUri
                  resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  NSURL* url = convertURL(localUri);
  NSError* error = nil;
  if (hasAlias(alias)) {
    const BOOL unregistered = unregisterFont(url, &error);
    if (error) return reject(error.userInfo[@"code"], error.localizedDescription, error);
    if (!unregistered) return resolve(nil);
  }
  const BOOL registered = registerFont(url, alias, &error);
  if (error) return reject(error.userInfo[@"code"], error.localizedDescription, error);
  NSArray<NSString*>* names = postScriptNames(url, alias, &error);
  if (error) return reject(error.userInfo[@"code"], error.localizedDescription, error);
  NSArray<NSURL*>* previousUrls = registeredUrls(alias);
  setFaces({{url, names}}, alias);
  if (registered)
    for (NSURL* stale in previousUrls)
      if (!hasRegisteredUrl(stale)) unregisterFont(stale, &error), error = nil;
  [self addRegisteredFont:alias];
  [self loaded:alias resolve:resolve];
}

RCT_EXPORT_METHOD(loadFontFamilyAsync:(NSString*)alias faces:(NSArray*)records
                  resolve:(RCTPromiseResolveBlock)resolve reject:(RCTPromiseRejectBlock)reject) {
  if (!records.count)
    return reject(@"ERR_FONT_FAMILY_EMPTY_FACES", [NSString stringWithFormat:
      @"Could not load font family '%@' because no faces were provided. "
       "Pass at least one font face with a 'localUri' to 'loadFontFamilyAsync'", alias], nil);
  NSArray<NSURL*>* previousUrls = registeredUrls(alias);
  std::vector<Face> entries;
  std::vector<FaceInfo> infos;
  NSMutableSet<NSURL*>* seen = [NSMutableSet set];
  BOOL registeredAll = YES;
  NSError* error = nil;
  for (NSUInteger index = 0; index < records.count; ++index) {
    NSDictionary* face = [records[index] isKindOfClass:NSDictionary.class] ? records[index] : @{};
    NSURL* url = convertURL(face[@"localUri"]);
    if (!url)
      return reject(@"ERR_FONT_FACE_MISSING_URI", [NSString stringWithFormat:
        @"Could not load font family '%@' because one of its faces has no 'localUri'. "
         "Make sure every face passed to 'loadFontFamilyAsync' includes a font file URI", alias], nil);
    if ([seen containsObject:url]) continue;
    [seen addObject:url];
    if (hasRegisteredUrlForAlias(url, alias)) unregisterFont(url, &error), error = nil;
    if (!registerFont(url, alias, &error)) {
      if (error) return reject(error.userInfo[@"code"], error.localizedDescription, error);
      registeredAll = NO;
    }
    NSArray<NSString*>* names = postScriptNames(url, alias, &error);
    if (error) return reject(error.userInfo[@"code"], error.localizedDescription, error);
    entries.push_back({url, names});
    FaceInfo info{url, index};
    info.readable = fontTraits(url, &info.isItalic, &info.weightTrait);
    id weight = face[@"weight"];
    info.jsWeight = [weight isKindOfClass:NSNumber.class] ? [weight integerValue] : 400;
    info.jsIsItalic = [face[@"style"] isEqual:@"italic"];
    infos.push_back(info);
  }
  const FaceInfo* chosen = defaultFace(infos);
  if (!chosen)
    return reject(@"ERR_FONT_FAMILY_EMPTY_FACES", [NSString stringWithFormat:
      @"Could not load font family '%@' because no faces were provided. "
       "Pass at least one font face with a 'localUri' to 'loadFontFamilyAsync'", alias], nil);
  for (size_t index = 1; index < entries.size(); ++index)
    if ([entries[index].url isEqual:chosen->url]) {
      Face entry = entries[index];
      entries.erase(entries.begin() + index);
      entries.insert(entries.begin(), entry);
      break;
    }
  setFaces(std::move(entries), alias);
  if (registeredAll)
    for (NSURL* stale in previousUrls)
      if (!hasRegisteredUrl(stale)) unregisterFont(stale, &error), error = nil;
  [self addRegisteredFont:alias];
  [self loaded:alias resolve:resolve];
}
@end
#endif
