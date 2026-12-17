import{SDKHandle,callSDK,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class CFAllocator extends SDKHandle{}
class CFAllocatorContext extends SDKHandle{get allocate(){return $callSDK0(0x4f5ad0044e933,this,[])}get copyDescription(){return $callSDK0(736321702717631,this,[])}get deallocate(){return $callSDK0(0x4efa188883095,this,[])}get info(){return $callSDK0(0x413994286273f,this,[])}set info(value){$callSDK0(0xcd1cae35f4eea,this,[value])}get preferredSize(){return $callSDK0(0x8ed1b44a26a26,this,[])}get reallocate(){return $callSDK0(69631508987187,this,[])}get release(){return $callSDK0(0xd770885b5dfb3,this,[])}get retain(){return $callSDK0(0xab59690bd4d71,this,[])}get version(){return $callSDK0(0x5eb8a0286f0ca,this,[])}set version(value){$callSDK0(0xc9ec9b16c0737,this,[value])}static init(){return $callSDK0(0xb6fb9b5fbde3a,void 0,[])}}
class CFArray extends SDKHandle{}
class CFArrayCallBacks extends SDKHandle{get copyDescription(){return $callSDK0(0xfa68018c7e93c,this,[])}get equal(){return $callSDK0(0xc6167e10167f7,this,[])}get release(){return $callSDK0(0xa536ac88810f3,this,[])}get retain(){return $callSDK0(0x4b3d1fb5d6d2f,this,[])}get version(){return $callSDK0(0xe6023697deeff,this,[])}set version(value){$callSDK0(0xd09410af5f6b2,this,[value])}static init(){return $callSDK0(0xbbb5e09b9811,void 0,[])}}
class CFAttributedString extends SDKHandle{}
class CFBag extends SDKHandle{}
class CFBagCallBacks extends SDKHandle{get copyDescription(){return $callSDK0(0x66614ee1ae3e1,this,[])}get equal(){return $callSDK0(0x50cc322076a8f,this,[])}get hash(){return $callSDK0(0x4c6feaa4a3704,this,[])}get release(){return $callSDK0(0xf21b072ab7c06,this,[])}get retain(){return $callSDK0(0xd66b87ba9881,this,[])}get version(){return $callSDK0(0xbefd07bce6e48,this,[])}set version(value){$callSDK0(0x5bd9f568ba8b9,this,[value])}static init(){return $callSDK0(0xe822c7f053168,void 0,[])}}
class CFBinaryHeap extends SDKHandle{}
class CFBinaryHeapCallBacks extends SDKHandle{get compare(){return $callSDK0(0x6e21931c918cd,this,[])}get copyDescription(){return $callSDK0(0x676ae3eb5d91b,this,[])}get release(){return $callSDK0(0x60e2815def0b9,this,[])}get retain(){return $callSDK0(0x84cf51f3736fa,this,[])}get version(){return $callSDK0(660925415647877,this,[])}set version(value){$callSDK0(0xd77baa5e2b555,this,[value])}static init(){return $callSDK0(0xc5f8a3809f448,void 0,[])}}
class CFBinaryHeapCompareContext extends SDKHandle{get copyDescription(){return $callSDK0(749514638539270,this,[])}get info(){return $callSDK0(0xae5504647880d,this,[])}set info(value){$callSDK0(0x54cc0d1785bf4,this,[value])}get release(){return $callSDK0(0xb49683fd327b9,this,[])}get retain(){return $callSDK0(0x5e8b417fe00cc,this,[])}get version(){return $callSDK0(0xf4ac363824d94,this,[])}set version(value){$callSDK0(558114719497051,this,[value])}static init(){return $callSDK0(0x42935ae6bc810,void 0,[])}}
class CFBitVector extends SDKHandle{}
class CFBoolean extends SDKHandle{}
class CFBundle extends SDKHandle{}
class CFCalendar extends SDKHandle{}
const CFCalendarIdentifier={get banglaCalendar(){return $callSDK0(0xd89f227d97af7,void 0,[])},get buddhistCalendar(){return $callSDK0(0xbe5988013739,void 0,[])},get chineseCalendar(){return $callSDK0(0xe45fe276b6a87,void 0,[])},get dangiCalendar(){return $callSDK0(0xc18e7e1327180,void 0,[])},get gregorianCalendar(){return $callSDK0(0xb6cadf3707405,void 0,[])},get gujaratiCalendar(){return $callSDK0(0x7bb1d77864091,void 0,[])},get hebrewCalendar(){return $callSDK0(0x4cbec7dbb114e,void 0,[])},get cfiso8601Calendar(){return $callSDK0(0xb6d622678c79f,void 0,[])},get indianCalendar(){return $callSDK0(0x95bbda3cc7181,void 0,[])},get islamicCalendar(){return $callSDK0(0x6678710843e5d,void 0,[])},get islamicCivilCalendar(){return $callSDK0(0x68757555ec0df,void 0,[])},get islamicTabularCalendar(){return $callSDK0(0xc50d0c72594cb,void 0,[])},get islamicUmmAlQuraCalendar(){return $callSDK0(0xcf38ab7ef3617,void 0,[])},get japaneseCalendar(){return $callSDK0(0xfb1e346b96ae7,void 0,[])},get kannadaCalendar(){return $callSDK0(0x67970768aaf9d,void 0,[])},get malayalamCalendar(){return $callSDK0(0x792efc5825320,void 0,[])},get marathiCalendar(){return $callSDK0(0xfc9824af15f69,void 0,[])},get odiaCalendar(){return $callSDK0(0x44f4ec654c406,void 0,[])},get persianCalendar(){return $callSDK0(0xa5254e34d5ff0,void 0,[])},get republicOfChinaCalendar(){return $callSDK0(0xc23e01f9e9121,void 0,[])},get tamilCalendar(){return $callSDK0(0x83c5c1af320e9,void 0,[])},get teluguCalendar(){return $callSDK0(0xf029421b4b903,void 0,[])},get vietnameseCalendar(){return $callSDK0(71686529869679,void 0,[])},get vikramCalendar(){return $callSDK0(0xa0e61c8506270,void 0,[])},init(rawValue){return $callSDK0(701423101311495,void 0,[rawValue])}};
const CFCalendarUnit={get day(){return $callSDK0(0xeed955701fb52,void 0,[])},get dayOfYear(){return $callSDK0(0x3c194853156dc,void 0,[])},get era(){return $callSDK0(0xdc7b2c2e59635,void 0,[])},get hour(){return $callSDK0(0xbabc9f49f6790,void 0,[])},get minute(){return $callSDK0(0x490f5fff6d897,void 0,[])},get month(){return $callSDK0(0xf171280456532,void 0,[])},get quarter(){return $callSDK0(830256283485537,void 0,[])},get second(){return $callSDK0(0xfd018f7301137,void 0,[])},get week(){return $callSDK0(0x69fd60c8f8093,void 0,[])},get weekOfMonth(){return $callSDK0(0x796564913d858,void 0,[])},get weekOfYear(){return $callSDK0(39767564887104,void 0,[])},get weekday(){return $callSDK0(0x4e3a622ca3d52,void 0,[])},get weekdayOrdinal(){return $callSDK0(0xcc30cc2c7ff7d,void 0,[])},get year(){return $callSDK0(0xbb6c329c316f4,void 0,[])},get yearForWeekOfYear(){return $callSDK0(0xe3813e76b08aa,void 0,[])},init(rawValue){return $callSDK0(0x8ed35b85d844b,void 0,[rawValue])}};
class CFCharacterSet extends SDKHandle{}
const CFCharacterSetPredefinedSet={init(rawValue){return $callSDK0(0x5ca4f714f14c1,void 0,[rawValue])}};
const CFComparisonResult={init(rawValue){return $callSDK0(0x743aa4822bc0a,void 0,[rawValue])}};
class CFData extends SDKHandle{}
const CFDataSearchFlags={get anchored(){return $callSDK0(0xb5efc90ff101b,void 0,[])},get backwards(){return $callSDK0(452277627435003,void 0,[])},init(rawValue){return $callSDK0(0x768c5626f2d2a,void 0,[rawValue])}};
class CFDate extends SDKHandle{}
class CFDateFormatter extends SDKHandle{}
const CFDateFormatterKey={get amSymbol(){return $callSDK0(0x80a2cec12d585,void 0,[])},get calendar(){return $callSDK0(0x5c8667e96d1e1,void 0,[])},get calendarName(){return $callSDK0(0xcbefad74d1e2e,void 0,[])},get defaultDate(){return $callSDK0(0x9357a401ff370,void 0,[])},get defaultFormat(){return $callSDK0(315982045099827,void 0,[])},get doesRelativeDateFormattingKey(){return $callSDK0(0x7d52aa312208d,void 0,[])},get eraSymbols(){return $callSDK0(71412426396892,void 0,[])},get gregorianStartDate(){return $callSDK0(0xa30aa99ce6d7,void 0,[])},get isLenient(){return $callSDK0(628919291423012,void 0,[])},get longEraSymbols(){return $callSDK0(0xafb7f30b694fe,void 0,[])},get monthSymbols(){return $callSDK0(0x9975575942ba3,void 0,[])},get pmSymbol(){return $callSDK0(0x99f1f5d7e133,void 0,[])},get quarterSymbols(){return $callSDK0(0xd26ce250dc3fc,void 0,[])},get shortMonthSymbols(){return $callSDK0(0xea179801d043a,void 0,[])},get shortQuarterSymbols(){return $callSDK0(0x675780f0c67d3,void 0,[])},get shortStandaloneMonthSymbols(){return $callSDK0(0xe29e5c4b8fa20,void 0,[])},get shortStandaloneQuarterSymbols(){return $callSDK0(0x71fed12a56a1,void 0,[])},get shortStandaloneWeekdaySymbols(){return $callSDK0(0xfd1a6866a4ead,void 0,[])},get shortWeekdaySymbols(){return $callSDK0(0x694c4457b2606,void 0,[])},get standaloneMonthSymbols(){return $callSDK0(453878721988633,void 0,[])},get standaloneQuarterSymbols(){return $callSDK0(0x71fa5a48f5ff9,void 0,[])},get standaloneWeekdaySymbols(){return $callSDK0(0xcec9c5fa557fd,void 0,[])},get timeZone(){return $callSDK0(0xc8c50b793071a,void 0,[])},get twoDigitStartDate(){return $callSDK0(0xab788fd1bea12,void 0,[])},get veryShortMonthSymbols(){return $callSDK0(0x86eb75a18cef2,void 0,[])},get veryShortStandaloneMonthSymbols(){return $callSDK0(0xc9e6e5816c1ef,void 0,[])},get veryShortStandaloneWeekdaySymbols(){return $callSDK0(427250132343512,void 0,[])},get veryShortWeekdaySymbols(){return $callSDK0(0x563c8e8b633f9,void 0,[])},get weekdaySymbols(){return $callSDK0(373664695273515,void 0,[])},init(rawValue){return $callSDK0(0x918847a8b7cdd,void 0,[rawValue])}};
const CFDateFormatterStyle={init(rawValue){return $callSDK0(0x53382dd5982bc,void 0,[rawValue])}};
class CFDictionary extends SDKHandle{}
class CFDictionaryKeyCallBacks extends SDKHandle{get copyDescription(){return $callSDK0(0xf733dd94a76b,this,[])}get equal(){return $callSDK0(0xb3fb246ea270c,this,[])}get hash(){return $callSDK0(0xca70393a606e8,this,[])}get release(){return $callSDK0(0x90edb69b997e0,this,[])}get retain(){return $callSDK0(0x3ff2e6d19c55f,this,[])}get version(){return $callSDK0(0xbd00894cbed3e,this,[])}set version(value){$callSDK0(965197986147393,this,[value])}static init(){return $callSDK0(917962341775339,void 0,[])}}
class CFDictionaryValueCallBacks extends SDKHandle{get copyDescription(){return $callSDK0(0x57477ee35466a,this,[])}get equal(){return $callSDK0(0xcc7d043ef5665,this,[])}get release(){return $callSDK0(0xee30f9a746c5,this,[])}get retain(){return $callSDK0(0x8baf025f3a025,this,[])}get version(){return $callSDK0(0xf249aca0cdb26,this,[])}set version(value){$callSDK0(0xb10e9ea8cb030,this,[value])}static init(){return $callSDK0(0xc996b2aec892d,void 0,[])}}
class CFError extends SDKHandle{}
class CFFileDescriptor extends SDKHandle{}
class CFFileDescriptorContext extends SDKHandle{get copyDescription(){return $callSDK0(889208168930828,this,[])}get info(){return $callSDK0(0x5796c418bad01,this,[])}set info(value){$callSDK0(948844110111381,this,[value])}get release(){return $callSDK0(0x925a835e07748,this,[])}get retain(){return $callSDK0(0x4ea1ee654f5d5,this,[])}get version(){return $callSDK0(81837857385461,this,[])}set version(value){$callSDK0(806298347719510,this,[value])}static init(){return $callSDK0(0xc331b24e6d118,void 0,[])}}
class CFFileSecurity extends SDKHandle{}
const CFFileSecurityClearOptions={get accessControlList(){return $callSDK0(0xd73fab9c11822,void 0,[])},get group(){return $callSDK0(448290750266436,void 0,[])},get groupUUID(){return $callSDK0(0x61246b8418235,void 0,[])},get mode(){return $callSDK0(29749553638749,void 0,[])},get owner(){return $callSDK0(0xf789a63fa5166,void 0,[])},get ownerUUID(){return $callSDK0(0xc2fb106ed28f7,void 0,[])},init(rawValue){return $callSDK0(0x55df50f672a5f,void 0,[rawValue])}};
class CFGregorianDate extends SDKHandle{get day(){return $callSDK0(0x6d1d17e8592d8,this,[])}set day(value){$callSDK0(5065894675826,this,[value])}get hour(){return $callSDK0(0x9d3b338500569,this,[])}set hour(value){$callSDK0(0x7890a3b3ca85f,this,[value])}get minute(){return $callSDK0(844369552861602,this,[])}set minute(value){$callSDK0(0x832696a267853,this,[value])}get month(){return $callSDK0(0x90ea55ad822fd,this,[])}set month(value){$callSDK0(0x3e3e148556fd3,this,[value])}get second(){return $callSDK0(862000693572740,this,[])}set second(value){$callSDK0(0xbf1cc1e62640e,this,[value])}get year(){return $callSDK0(0x4bc5abf690931,this,[])}set year(value){$callSDK0(0xceeac70a7873,this,[value])}static initYearMonthDayHourMinuteSecond(year,month,day,hour,minute,second){return $callSDK0(0x7705c01158928,void 0,[year,month,day,hour,minute,second])}static init(){return $callSDK0(0xe860be8d05c55,void 0,[])}}
const CFGregorianUnitFlags={get allUnits(){return $callSDK0(0x628a5df98804b,void 0,[])},get unitsDays(){return $callSDK0(0xe8ef6d2b1eacf,void 0,[])},get unitsHours(){return $callSDK0(0x9c8f504fdb666,void 0,[])},get unitsMinutes(){return $callSDK0(0x49ebcda22e691,void 0,[])},get unitsMonths(){return $callSDK0(0x80c192171d4ca,void 0,[])},get unitsSeconds(){return $callSDK0(0x80a4f4ff52241,void 0,[])},get unitsYears(){return $callSDK0(0xdbc0d780c770,void 0,[])},init(rawValue){return $callSDK0(975528327776031,void 0,[rawValue])}};
class CFGregorianUnits extends SDKHandle{get days(){return $callSDK0(908017277737956,this,[])}set days(value){$callSDK0(0x7157bf0607de9,this,[value])}get hours(){return $callSDK0(685010679596406,this,[])}set hours(value){$callSDK0(0x44402674266ec,this,[value])}get minutes(){return $callSDK0(611601683872028,this,[])}set minutes(value){$callSDK0(0x73dc036a10200,this,[value])}get months(){return $callSDK0(920616551395217,this,[])}set months(value){$callSDK0(0xe595698611c70,this,[value])}get seconds(){return $callSDK0(0x8ddb6987ea00c,this,[])}set seconds(value){$callSDK0(0x6539b28474f63,this,[value])}get years(){return $callSDK0(0xd6f59e70c264f,this,[])}set years(value){$callSDK0(0x458b11b5b6966,this,[value])}static initYearsMonthsDaysHoursMinutesSeconds(years,months,days,hours,minutes,seconds){return $callSDK0(957071432017520,void 0,[years,months,days,hours,minutes,seconds])}static init(){return $callSDK0(0x6e8c5df3dc478,void 0,[])}}
const CFISO8601DateFormatOptions={get withColonSeparatorInTime(){return $callSDK0(854318462198909,void 0,[])},get withColonSeparatorInTimeZone(){return $callSDK0(332670105778214,void 0,[])},get withDashSeparatorInDate(){return $callSDK0(0x3dd6a0f940344,void 0,[])},get withDay(){return $callSDK0(0x613be66d653e,void 0,[])},get withFractionalSeconds(){return $callSDK0(0xf6edee75a048f,void 0,[])},get withFullDate(){return $callSDK0(0x9572a6b88aac2,void 0,[])},get withFullTime(){return $callSDK0(802775869372541,void 0,[])},get withInternetDateTime(){return $callSDK0(0xc660d43d80a30,void 0,[])},get withMonth(){return $callSDK0(0xd96e9d815bc63,void 0,[])},get withSpaceBetweenDateAndTime(){return $callSDK0(0x4ae11aed2ed5e,void 0,[])},get withTime(){return $callSDK0(0xb4e25fbfc7130,void 0,[])},get withTimeZone(){return $callSDK0(0x429813f9a63db,void 0,[])},get withWeekOfYear(){return $callSDK0(629401561080102,void 0,[])},get withYear(){return $callSDK0(0xe218d6f802814,void 0,[])},init(rawValue){return $callSDK0(0x6571c92ecc4b5,void 0,[rawValue])}};
class CFLocale extends SDKHandle{}
const CFLocaleIdentifier={initRawValue(rawValue){return $callSDK0(0xbe72e6988f3bb,void 0,[rawValue])},init(rawValue){return $callSDK0(0x4ba5be96ef432,void 0,[rawValue])}};
const CFLocaleKey={get alternateQuotationBeginDelimiterKey(){return $callSDK0(0x98afac86d9056,void 0,[])},get alternateQuotationEndDelimiterKey(){return $callSDK0(0x57247793d2109,void 0,[])},get calendar(){return $callSDK0(0xaa3edf7701774,void 0,[])},get calendarIdentifier(){return $callSDK0(0xbd1ee4e9ae6fa,void 0,[])},get collationIdentifier(){return $callSDK0(0xadad743d15f,void 0,[])},get collatorIdentifier(){return $callSDK0(602342224170228,void 0,[])},get countryCode(){return $callSDK0(0xa9ff1277be796,void 0,[])},get currencyCode(){return $callSDK0(0xd35aaa8d84fb,void 0,[])},get currencySymbol(){return $callSDK0(0x832cd6129887a,void 0,[])},get decimalSeparator(){return $callSDK0(0x3b1170a2863b0,void 0,[])},get exemplarCharacterSet(){return $callSDK0(0xef23535093d01,void 0,[])},get groupingSeparator(){return $callSDK0(0x9eca3566d694e,void 0,[])},get identifier(){return $callSDK0(0xf01d4b76766e5,void 0,[])},get languageCode(){return $callSDK0(0x8f45647cc547,void 0,[])},get measurementSystem(){return $callSDK0(0xe016e46a7f021,void 0,[])},get quotationBeginDelimiterKey(){return $callSDK0(0xe73acadb1bc5d,void 0,[])},get quotationEndDelimiterKey(){return $callSDK0(416520646767334,void 0,[])},get scriptCode(){return $callSDK0(952221360716841,void 0,[])},get usesMetricSystem(){return $callSDK0(0xa1b0e6032bc3d,void 0,[])},get variantCode(){return $callSDK0(0xfebc860ecc502,void 0,[])},init(rawValue){return $callSDK0(0x7cb00b2b7522d,void 0,[rawValue])}};
const CFLocaleLanguageDirection={init(rawValue){return $callSDK0(0x7b65a1c4f2576,void 0,[rawValue])}};
class CFMachPort extends SDKHandle{}
class CFMachPortContext extends SDKHandle{get copyDescription(){return $callSDK0(0xd98956130d92f,this,[])}get info(){return $callSDK0(867484679231972,this,[])}set info(value){$callSDK0(648057843414205,this,[value])}get release(){return $callSDK0(0x9e70d4eba5dfd,this,[])}get retain(){return $callSDK0(0xca9085453ed0,this,[])}get version(){return $callSDK0(0xbd2e36295e7e2,this,[])}set version(value){$callSDK0(0xe8f5951cd4fe4,this,[value])}static init(){return $callSDK0(711205133151264,void 0,[])}}
class CFMessagePort extends SDKHandle{}
class CFMessagePortContext extends SDKHandle{get copyDescription(){return $callSDK0(509408136787310,this,[])}get info(){return $callSDK0(0x442a1dc65019e,this,[])}set info(value){$callSDK0(0xfe91b0d8106eb,this,[value])}get release(){return $callSDK0(0x5659b908e3282,this,[])}get retain(){return $callSDK0(0x47f3208b4da3d,this,[])}get version(){return $callSDK0(487063617436479,this,[])}set version(value){$callSDK0(0xca1d1f2ac4aa9,this,[value])}static init(){return $callSDK0(0x4291094b80580,void 0,[])}}
class CFMutableArray extends CFArray{}
class CFMutableAttributedString extends CFAttributedString{}
class CFMutableBag extends CFBag{}
class CFMutableBitVector extends CFBitVector{}
class CFMutableCharacterSet extends CFCharacterSet{}
class CFMutableData extends CFData{}
class CFMutableDictionary extends CFDictionary{}
class CFSet extends SDKHandle{}
class CFMutableSet extends CFSet{}
class CFString extends SDKHandle{}
class CFMutableString extends CFString{}
class CFNotificationCenter extends SDKHandle{}
const CFNotificationName={get cfLocaleCurrentLocaleDidChange(){return $callSDK0(0x6220fc4e90163,void 0,[])},get cfTimeZoneSystemTimeZoneDidChange(){return $callSDK0(0xf195756c4a9f1,void 0,[])},initRawValue(rawValue){return $callSDK0(893934030841809,void 0,[rawValue])},init(rawValue){return $callSDK0(989607539941607,void 0,[rawValue])}};
const CFNotificationSuspensionBehavior={init(rawValue){return $callSDK0(0x4912528c49e51,void 0,[rawValue])}};
class CFNull extends SDKHandle{}
class CFNumber extends SDKHandle{}
class CFNumberFormatter extends SDKHandle{}
const CFNumberFormatterKey={get alwaysShowDecimalSeparator(){return $callSDK0(0x6ffb2ec77e656,void 0,[])},get currencyCode(){return $callSDK0(0x5b263ad6be9d6,void 0,[])},get currencyDecimalSeparator(){return $callSDK0(0xc05985bc1ea57,void 0,[])},get currencyGroupingSeparator(){return $callSDK0(0xe1da8cbc39c43,void 0,[])},get currencySymbol(){return $callSDK0(0xbb96f44cce918,void 0,[])},get decimalSeparator(){return $callSDK0(438080701051066,void 0,[])},get defaultFormat(){return $callSDK0(0xcf9cd88616b61,void 0,[])},get exponentSymbol(){return $callSDK0(0x7bdc28c5d0ae1,void 0,[])},get formatWidth(){return $callSDK0(0x790b04ae38ed2,void 0,[])},get groupingSeparator(){return $callSDK0(0x6e19cea6a8a6c,void 0,[])},get groupingSize(){return $callSDK0(0x9575a1d1547bd,void 0,[])},get infinitySymbol(){return $callSDK0(35966057283639,void 0,[])},get internationalCurrencySymbol(){return $callSDK0(0x8a9318a1c35ac,void 0,[])},get isLenient(){return $callSDK0(0x601b2e9eed494,void 0,[])},get maxFractionDigits(){return $callSDK0(0x4a00f5948cb14,void 0,[])},get maxIntegerDigits(){return $callSDK0(0xb6100d32fc30d,void 0,[])},get maxSignificantDigits(){return $callSDK0(0xce68a3eda53eb,void 0,[])},get minFractionDigits(){return $callSDK0(606865056994724,void 0,[])},get minGroupingDigits(){return $callSDK0(488440848218249,void 0,[])},get minIntegerDigits(){return $callSDK0(0x8c01dab7eca19,void 0,[])},get minSignificantDigits(){return $callSDK0(771894483142341,void 0,[])},get minusSign(){return $callSDK0(0x4712fb97b9bea,void 0,[])},get multiplier(){return $callSDK0(0x574ba251ca003,void 0,[])},get naNSymbol(){return $callSDK0(0x9615de55bc45b,void 0,[])},get negativePrefix(){return $callSDK0(0xcd88fef0cac11,void 0,[])},get negativeSuffix(){return $callSDK0(0x3cc92c5d378d4,void 0,[])},get paddingCharacter(){return $callSDK0(0x62d987d7ea31d,void 0,[])},get paddingPosition(){return $callSDK0(0x881b944cc5e2d,void 0,[])},get perMillSymbol(){return $callSDK0(0xfd08e3be56258,void 0,[])},get percentSymbol(){return $callSDK0(0xd2c4b9296aa01,void 0,[])},get plusSign(){return $callSDK0(0xbbe62b98e7a28,void 0,[])},get positivePrefix(){return $callSDK0(593584735285241,void 0,[])},get positiveSuffix(){return $callSDK0(0xe76d270cf3a7b,void 0,[])},get roundingIncrement(){return $callSDK0(0xa84c78ab28e84,void 0,[])},get roundingMode(){return $callSDK0(0xf8525a7aac888,void 0,[])},get secondaryGroupingSize(){return $callSDK0(0xc53bdb243f604,void 0,[])},get useGroupingSeparator(){return $callSDK0(0xc4cc460e4cd8f,void 0,[])},get useSignificantDigits(){return $callSDK0(0x6dfe621da406c,void 0,[])},get zeroSymbol(){return $callSDK0(0x956ab92d7611c,void 0,[])},init(rawValue){return $callSDK0(0xf0abf2ef7929d,void 0,[rawValue])}};
const CFNumberFormatterOptionFlags={get parseIntegersOnly(){return $callSDK0(0x44dbd44acf828,void 0,[])},init(rawValue){return $callSDK0(0x5ea12d3338b9c,void 0,[rawValue])}};
const CFNumberFormatterPadPosition={init(rawValue){return $callSDK0(0xfdcc024f01177,void 0,[rawValue])}};
const CFNumberFormatterRoundingMode={init(rawValue){return $callSDK0(0xdcc776ba41f41,void 0,[rawValue])}};
const CFNumberFormatterStyle={init(rawValue){return $callSDK0(0xe692675e36331,void 0,[rawValue])}};
const CFNumberType={get maxType(){return $callSDK0(0x61ee8e3cd4685,void 0,[])},init(rawValue){return $callSDK0(0xce7fce72bdc09,void 0,[rawValue])}};
class CFPlugIn extends SDKHandle{}
class CFPlugInInstance extends SDKHandle{}
const CFPropertyListFormat={init(rawValue){return $callSDK0(798467638618373,void 0,[rawValue])}};
const CFPropertyListMutabilityOptions={get mutableContainers(){return $callSDK0(0x38e2ee10b417e,void 0,[])},get mutableContainersAndLeaves(){return $callSDK0(0xc80e8567c7c7e,void 0,[])},init(rawValue){return $callSDK0(0x650ce49111fdd,void 0,[rawValue])}};
class CFRange extends SDKHandle{get length(){return $callSDK0(837440922993509,this,[])}set length(value){$callSDK0(0x4ce96f0bbef6f,this,[value])}get location(){return $callSDK0(0x9b5cb2d7988dd,this,[])}set location(value){$callSDK0(0x9f7f0055d7bf3,this,[value])}static initLocationLength(location,length){return $callSDK0(0x97f03ced3a53c,void 0,[location,length])}static init(){return $callSDK0(0x5d34ea68819a4,void 0,[])}}
class CFReadStream extends SDKHandle{}
class CFRunLoop extends SDKHandle{}
const CFRunLoopActivity={get afterWaiting(){return $callSDK0(0x6b17254e2c40d,void 0,[])},get allActivities(){return $callSDK0(708202128754272,void 0,[])},get beforeSources(){return $callSDK0(0xf9626f1928d9c,void 0,[])},get beforeTimers(){return $callSDK0(0xd5bca724cdb06,void 0,[])},get beforeWaiting(){return $callSDK0(865458106773472,void 0,[])},get entry(){return $callSDK0(0xfe0e6ebe84c83,void 0,[])},get exit(){return $callSDK0(0xa1515fa8977ee,void 0,[])},init(rawValue){return $callSDK0(0x7d5e6f0d56be1,void 0,[rawValue])}};
const CFRunLoopMode={get commonModes(){return $callSDK0(0xc5ddffbd8a2df,void 0,[])},get defaultMode(){return $callSDK0(0x92e4306cc2c1c,void 0,[])},initRawValue(rawValue){return $callSDK0(0x71500e586079b,void 0,[rawValue])},init(rawValue){return $callSDK0(0x896ff07ce706b,void 0,[rawValue])}};
class CFRunLoopObserver extends SDKHandle{}
class CFRunLoopObserverContext extends SDKHandle{get copyDescription(){return $callSDK0(896841334033856,this,[])}get info(){return $callSDK0(0xb6d062de1e75d,this,[])}set info(value){$callSDK0(0x74305fa3c0f6c,this,[value])}get release(){return $callSDK0(524671711888950,this,[])}get retain(){return $callSDK0(843814760989423,this,[])}get version(){return $callSDK0(0x64048c1e006e,this,[])}set version(value){$callSDK0(0x4dbcaa06384f8,this,[value])}static init(){return $callSDK0(0x6c0a9e33c200a,void 0,[])}}
const CFRunLoopRunResult={init(rawValue){return $callSDK0(0x9e5bce5912e36,void 0,[rawValue])}};
class CFRunLoopSource extends SDKHandle{}
class CFRunLoopSourceContext extends SDKHandle{get cancel(){return $callSDK0(0x5a26f120bd898,this,[])}get copyDescription(){return $callSDK0(0x8242e75f48151,this,[])}get equal(){return $callSDK0(0xa28b0d56f5df5,this,[])}get hash(){return $callSDK0(0xb9a9a792606b3,this,[])}get info(){return $callSDK0(0x9bb7f40f885cc,this,[])}set info(value){$callSDK0(0x5e6cd653a7c24,this,[value])}get perform(){return $callSDK0(0x7eb2085ed027e,this,[])}get release(){return $callSDK0(0xca78ddfeb50fd,this,[])}get retain(){return $callSDK0(399642368842746,this,[])}get schedule(){return $callSDK0(0xe3d24ce44ab85,this,[])}get version(){return $callSDK0(0xe0d3f035c93bf,this,[])}set version(value){$callSDK0(995152619416238,this,[value])}static init(){return $callSDK0(0x717e7ae6baa6a,void 0,[])}}
class CFRunLoopSourceContext1 extends SDKHandle{get copyDescription(){return $callSDK0(0x82dc2a57c95d3,this,[])}get equal(){return $callSDK0(0xeafa23f3366c2,this,[])}get getPort(){return $callSDK0(0xacfc89028d698,this,[])}get hash(){return $callSDK0(0xf918f99420494,this,[])}get info(){return $callSDK0(579859562119484,this,[])}set info(value){$callSDK0(0xf529302209f4,this,[value])}get perform(){return $callSDK0(0x3ff4ff38b985b,this,[])}get release(){return $callSDK0(0x912b98c7d51e5,this,[])}get retain(){return $callSDK0(59366685033348,this,[])}get version(){return $callSDK0(591714453441204,this,[])}set version(value){$callSDK0(0xeacdcd5e26044,this,[value])}static init(){return $callSDK0(0xddbfd8ec642ce,void 0,[])}}
class CFRunLoopTimer extends SDKHandle{}
class CFRunLoopTimerContext extends SDKHandle{get copyDescription(){return $callSDK0(734978531429232,this,[])}get info(){return $callSDK0(0x6b74380290819,this,[])}set info(value){$callSDK0(0x7bce2f9c4f8ae,this,[value])}get release(){return $callSDK0(0xe10b7e0cb9067,this,[])}get retain(){return $callSDK0(0xd44e739aef19d,this,[])}get version(){return $callSDK0(0xbe9d30095286f,this,[])}set version(value){$callSDK0(0x5bf94b3e83815,this,[value])}static init(){return $callSDK0(76860756606758,void 0,[])}}
class CFSetCallBacks extends SDKHandle{get copyDescription(){return $callSDK0(0x8dfca5544525c,this,[])}get equal(){return $callSDK0(0x89f03e4c80dd5,this,[])}get hash(){return $callSDK0(0x701d4048a3cbc,this,[])}get release(){return $callSDK0(0x4962f65573824,this,[])}get retain(){return $callSDK0(0x3dff15053e46d,this,[])}get version(){return $callSDK0(0x992d429f689e9,this,[])}set version(value){$callSDK0(0xdcf0217487b0c,this,[value])}static init(){return $callSDK0(0x9abd4b6071180,void 0,[])}}
class CFSocket extends SDKHandle{}
const CFSocketCallBackType={get acceptCallBack(){return $callSDK0(371819258307787,void 0,[])},get connectCallBack(){return $callSDK0(75618334489486,void 0,[])},get dataCallBack(){return $callSDK0(0xfaa3c1899e642,void 0,[])},get readCallBack(){return $callSDK0(0xd941488619d98,void 0,[])},get writeCallBack(){return $callSDK0(0xa98fa2a169bda,void 0,[])},init(rawValue){return $callSDK0(288021513996895,void 0,[rawValue])}};
class CFSocketContext extends SDKHandle{get copyDescription(){return $callSDK0(0xb00446257dabe,this,[])}get info(){return $callSDK0(0x71d498a2fe8ca,this,[])}set info(value){$callSDK0(754647209708631,this,[value])}get release(){return $callSDK0(0xe45fd0f275bfe,this,[])}get retain(){return $callSDK0(0xc87c4066ad42f,this,[])}get version(){return $callSDK0(0x893fd8e1c31b7,this,[])}set version(value){$callSDK0(0xd4439add7742a,this,[value])}static init(){return $callSDK0(0x88771429bcd0b,void 0,[])}}
const CFSocketError={init(rawValue){return $callSDK0(0x88d074c6cbdef,void 0,[rawValue])}};
class CFSocketSignature extends SDKHandle{get address(){return $callSDK0(978994049208976,this,[])}set address(value){$callSDK0(0xa8fec37339320,this,[value])}get protocol(){return $callSDK0(0xea0aaaa904eb9,this,[])}set protocol(value){$callSDK0(0xb7e013bb25870,this,[value])}get protocolFamily(){return $callSDK0(0x89d59a65a8219,this,[])}set protocolFamily(value){$callSDK0(0x4d623a9c0d364,this,[value])}get socketType(){return $callSDK0(0x3fabf948cb74a,this,[])}set socketType(value){$callSDK0(0x995e671603a36,this,[value])}static initProtocolFamilySocketTypeProtocolAddress(protocolFamily,socketType,protocol,address){return $callSDK0(0x77846d216de56,void 0,[protocolFamily,socketType,protocol,address])}static init(){return $callSDK0(0x8ee88015f207c,void 0,[])}}
class CFStreamClientContext extends SDKHandle{get copyDescription(){return $callSDK0(0x85c8314cdb2ad,this,[])}get info(){return $callSDK0(450880359924362,this,[])}set info(value){$callSDK0(0xa099312ab6b8e,this,[value])}get release(){return $callSDK0(0x7b1e721a492b8,this,[])}get retain(){return $callSDK0(0xa62f11bd8382d,this,[])}get version(){return $callSDK0(0x4f2844bb5d2fa,this,[])}set version(value){$callSDK0(895591258636689,this,[value])}static init(){return $callSDK0(0xa43f47714cb20,void 0,[])}}
class CFStreamError extends SDKHandle{get domain(){return $callSDK0(0x3ffcd0e2647c7,this,[])}set domain(value){$callSDK0(80336722089888,this,[value])}get error(){return $callSDK0(0xcded14b68d648,this,[])}set error(value){$callSDK0(0xbf2ae88672c48,this,[value])}static initDomainError(domain,error){return $callSDK0(0xcca4fed0c592f,void 0,[domain,error])}static init(){return $callSDK0(0xc859d66296862,void 0,[])}}
const CFStreamErrorDomain={init(rawValue){return $callSDK0(0x763bac2518e42,void 0,[rawValue])}};
const CFStreamEventType={get canAcceptBytes(){return $callSDK0(0xe81870507d38,void 0,[])},get endEncountered(){return $callSDK0(0xd7f0486ccdb98,void 0,[])},get errorOccurred(){return $callSDK0(0xb465a20b1da2d,void 0,[])},get hasBytesAvailable(){return $callSDK0(0xd2c0801b0eed7,void 0,[])},get openCompleted(){return $callSDK0(0x6f68b55d46de0,void 0,[])},init(rawValue){return $callSDK0(482577691841303,void 0,[rawValue])}};
const CFStreamPropertyKey={get appendToFile(){return $callSDK0(0xf0b9307988956,void 0,[])},get dataWritten(){return $callSDK0(0x6be3336e573b,void 0,[])},get fileCurrentOffset(){return $callSDK0(0xae76577d11a17,void 0,[])},get socketNativeHandle(){return $callSDK0(0xabf776b96527,void 0,[])},get socketRemoteHostName(){return $callSDK0(0xd5b64fcddafcc,void 0,[])},get socketRemotePortNumber(){return $callSDK0(482044524282969,void 0,[])},initRawValue(rawValue){return $callSDK0(0xc592bab8c5786,void 0,[rawValue])},init(rawValue){return $callSDK0(0x78b6dd39fa846,void 0,[rawValue])}};
const CFStreamStatus={init(rawValue){return $callSDK0(0x5801e0990a95f,void 0,[rawValue])}};
const CFStringBuiltInEncodings={get UTF16(){return $callSDK0(0xb0d4d15abc616,void 0,[])},init(rawValue){return $callSDK0(0xcf67b54313be5,void 0,[rawValue])}};
const CFStringCompareFlags={get compareAnchored(){return $callSDK0(0xab40c9b433674,void 0,[])},get compareBackwards(){return $callSDK0(0xf94f6c8aa5f34,void 0,[])},get compareCaseInsensitive(){return $callSDK0(0x924ea21b65dec,void 0,[])},get compareDiacriticInsensitive(){return $callSDK0(359801193418482,void 0,[])},get compareForcedOrdering(){return $callSDK0(293255401579253,void 0,[])},get compareLocalized(){return $callSDK0(0x8cae6a447b1b6,void 0,[])},get compareNonliteral(){return $callSDK0(0xded1fff1877d9,void 0,[])},get compareNumerically(){return $callSDK0(0xe13bf201ee7af,void 0,[])},get compareWidthInsensitive(){return $callSDK0(0xc5a1c44d76ed5,void 0,[])},init(rawValue){return $callSDK0(0xea1a251107123,void 0,[rawValue])}};
const CFStringEncodings={get shiftJIS_X0213_00(){return $callSDK0(0x49268b6209998,void 0,[])},init(rawValue){return $callSDK0(791382745128958,void 0,[rawValue])}};
class CFStringInlineBuffer extends SDKHandle{get buffer(){return $callSDK0(0x8c4b1bb1d6f2d,this,[])}set buffer(value){$callSDK0(0xe74a8f26d0f59,this,[value])}get bufferedRangeEnd(){return $callSDK0(0x52c5b9338859c,this,[])}set bufferedRangeEnd(value){$callSDK0(0x5a8dcb4b18d58,this,[value])}get bufferedRangeStart(){return $callSDK0(957476127285335,this,[])}set bufferedRangeStart(value){$callSDK0(0x63b314124d23,this,[value])}get directCStringBuffer(){return $callSDK0(0x811a2019e65c8,this,[])}set directCStringBuffer(value){$callSDK0(0x9a98aff0f67f6,this,[value])}get directUniCharBuffer(){return $callSDK0(0xc79df5e5c81ba,this,[])}set directUniCharBuffer(value){$callSDK0(0x646babfacd1ab,this,[value])}get rangeToBuffer(){return $callSDK0(0xcc2cdd40e7997,this,[])}set rangeToBuffer(value){$callSDK0(0xf0a22f906d251,this,[value])}get theString(){return $callSDK0(0x5bafc2be486fb,this,[])}set theString(value){$callSDK0(0x73d4268a1a9d8,this,[value])}static initBufferTheStringDirectUniCharBufferDirectCStringBufferRangeToBufferBufferedRangeStartBufferedRangeEnd(buffer,theString,directUniCharBuffer,directCStringBuffer,rangeToBuffer,bufferedRangeStart,bufferedRangeEnd){return $callSDK0(295882051325524,void 0,[buffer,theString,directUniCharBuffer,directCStringBuffer,rangeToBuffer,bufferedRangeStart,bufferedRangeEnd])}static init(){return $callSDK0(0x9e8871aa1407,void 0,[])}}
const CFStringNormalizationForm={init(rawValue){return $callSDK0(0x83fa48eae4825,void 0,[rawValue])}};
class CFStringTokenizer extends SDKHandle{}
const CFStringTokenizerTokenType={get hasDerivedSubTokensMask(){return $callSDK0(0x473d1e65f1089,void 0,[])},get hasHasNumbersMask(){return $callSDK0(0x66484ef19ef57,void 0,[])},get hasNonLettersMask(){return $callSDK0(0xdf4c374d36df,void 0,[])},get hasSubTokensMask(){return $callSDK0(0x7a88329638bff,void 0,[])},get isCJWordMask(){return $callSDK0(0xe4059f9a78c93,void 0,[])},get normal(){return $callSDK0(0x6197b03688445,void 0,[])},init(rawValue){return $callSDK0(0x9258696bf29fe,void 0,[rawValue])}};
class CFSwappedFloat32 extends SDKHandle{get v(){return $callSDK0(0xfa5b7599494e6,this,[])}set v(value){$callSDK0(0x42f68f3caa6f2,this,[value])}static initV(v){return $callSDK0(0xfa32ddae0ba9f,void 0,[v])}static init(){return $callSDK0(0xc829d371b09cc,void 0,[])}}
class CFSwappedFloat64 extends SDKHandle{get v(){return $callSDK0(0x80ed34770dbe,this,[])}set v(value){$callSDK0(0xdbecefc2db63b,this,[value])}static initV(v){return $callSDK0(0x7cbfce8210d5c,void 0,[v])}static init(){return $callSDK0(797132200592073,void 0,[])}}
class CFTimeZone extends SDKHandle{}
const CFTimeZoneNameStyle={init(rawValue){return $callSDK0(0x4897acdc13a59,void 0,[rawValue])}};
class CFTree extends SDKHandle{}
class CFTreeContext extends SDKHandle{get copyDescription(){return $callSDK0(0xafcb81192bc2d,this,[])}get info(){return $callSDK0(813070002548091,this,[])}set info(value){$callSDK0(0xb368b9e765d16,this,[value])}get release(){return $callSDK0(417388565987285,this,[])}get retain(){return $callSDK0(0x46544ba11eeb7,this,[])}get version(){return $callSDK0(0xbeb9a2979aca0,this,[])}set version(value){$callSDK0(0xd940ef67bef94,this,[value])}static init(){return $callSDK0(0x694143da324f,void 0,[])}}
const CFURLBookmarkCreationOptions={get minimalBookmarkMask(){return $callSDK0(0xf4c42c856c9f4,void 0,[])},get suitableForBookmarkFile(){return $callSDK0(0x88c58ea65db7b,void 0,[])},get withoutImplicitSecurityScope(){return $callSDK0(0x4678c12c29539,void 0,[])},init(rawValue){return $callSDK0(0xa79c4075e1ed7,void 0,[rawValue])}};
const CFURLBookmarkResolutionOptions={get cfBookmarkResolutionWithoutMountingMask(){return $callSDK0(0x3e68696d826d4,void 0,[])},get cfBookmarkResolutionWithoutUIMask(){return $callSDK0(0x7883157d6e669,void 0,[])},get cfurlBookmarkResolutionWithoutImplicitStartAccessing(){return $callSDK0(0xaccd74c4a3882,void 0,[])},get cfurlBookmarkResolutionWithoutMountingMask(){return $callSDK0(0x7dcfe77ea72a3,void 0,[])},get cfurlBookmarkResolutionWithoutUIMask(){return $callSDK0(710959549805498,void 0,[])},init(rawValue){return $callSDK0(0x39e76de08959f,void 0,[rawValue])}};
const CFURLComponentType={init(rawValue){return $callSDK0(0xcaae22456a4c2,void 0,[rawValue])}};
class CFURLEnumerator extends SDKHandle{}
const CFURLEnumeratorOptions={get descendRecursively(){return $callSDK0(0xbc96c78af6876,void 0,[])},get generateFileReferenceURLs(){return $callSDK0(0xe51f15a10fb6,void 0,[])},get generateRelativePathURLs(){return $callSDK0(0x966723c21a376,void 0,[])},get includeDirectoriesPostOrder(){return $callSDK0(0x8f704fcc1026f,void 0,[])},get includeDirectoriesPreOrder(){return $callSDK0(438515006572202,void 0,[])},get skipInvisibles(){return $callSDK0(0x50d75a18af2eb,void 0,[])},get skipPackageContents(){return $callSDK0(0xd90f4fa03a7e1,void 0,[])},init(rawValue){return $callSDK0(0xf9f97c314683,void 0,[rawValue])}};
const CFURLEnumeratorResult={init(rawValue){return $callSDK0(953791961913808,void 0,[rawValue])}};
const CFURLPathStyle={init(rawValue){return $callSDK0(0xec13b71f4db95,void 0,[rawValue])}};
class CFUserNotification extends SDKHandle{}
class CFUUID extends SDKHandle{}
class CFUUIDBytes extends SDKHandle{get byte0(){return $callSDK0(0xf620cf7986ee,this,[])}set byte0(value){$callSDK0(0x9d3a4a06aa1b,this,[value])}get byte10(){return $callSDK0(0x4a76b5127ee56,this,[])}set byte10(value){$callSDK0(0x8ab3092818711,this,[value])}get byte11(){return $callSDK0(0x76be4f8cbb51c,this,[])}set byte11(value){$callSDK0(0xe5a6ee895ac77,this,[value])}get byte12(){return $callSDK0(0x4ee92f853af0a,this,[])}set byte12(value){$callSDK0(0x424e20174d458,this,[value])}get byte13(){return $callSDK0(0x9380e5b1cf04c,this,[])}set byte13(value){$callSDK0(0xd75f6840fd061,this,[value])}get byte14(){return $callSDK0(0xd299549fc8e2c,this,[])}set byte14(value){$callSDK0(0x9dfca5fcb5d6a,this,[value])}get byte15(){return $callSDK0(0xbf01d43117ddd,this,[])}set byte15(value){$callSDK0(0xf445774cc43a9,this,[value])}get byte1(){return $callSDK0(0x5a538b56d9966,this,[])}set byte1(value){$callSDK0(0x920b76d518c65,this,[value])}get byte2(){return $callSDK0(0xd8d0968cb4797,this,[])}set byte2(value){$callSDK0(361004325728573,this,[value])}get byte3(){return $callSDK0(693867330595215,this,[])}set byte3(value){$callSDK0(0xafa0ad672ad93,this,[value])}get byte4(){return $callSDK0(0xfd99779549860,this,[])}set byte4(value){$callSDK0(0xb64c9def58bbd,this,[value])}get byte5(){return $callSDK0(0xccf9f6802fd32,this,[])}set byte5(value){$callSDK0(35833845343266,this,[value])}get byte6(){return $callSDK0(637671881803428,this,[])}set byte6(value){$callSDK0(0xe87d7fae6206b,this,[value])}get byte7(){return $callSDK0(50784213238962,this,[])}set byte7(value){$callSDK0(0xeaa5f84a2c291,this,[value])}get byte8(){return $callSDK0(0x52ee42087d586,this,[])}set byte8(value){$callSDK0(0xff932ef928138,this,[value])}get byte9(){return $callSDK0(0x6bf381d932157,this,[])}set byte9(value){$callSDK0(0x590343b39ac4d,this,[value])}static initByte0Byte1Byte2Byte3Byte4Byte5Byte6Byte7Byte8Byte9Byte10Byte11Byte12Byte13Byte14Byte15(byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15){return $callSDK0(0xff1f3e1922268,void 0,[byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15])}static init(){return $callSDK0(0x6f0b854d6825d,void 0,[])}}
class CFWriteStream extends SDKHandle{}
class CGAffineTransform extends SDKHandle{get a(){return $callSDK0(0x6ce669f2bcb6,this,[])}set a(value){$callSDK0(0xdb48fde1516f7,this,[value])}get b(){return $callSDK0(0xb6331ff0ca072,this,[])}set b(value){$callSDK0(0xb8d1114b42a28,this,[value])}get c(){return $callSDK0(0xb41e963a72a21,this,[])}set c(value){$callSDK0(0x449628c10c3cf,this,[value])}get d(){return $callSDK0(0x3a4fb9af5ec1d,this,[])}set d(value){$callSDK0(0xd94b4732c6354,this,[value])}get tx(){return $callSDK0(0x92fe1a01f4116,this,[])}set tx(value){$callSDK0(0x4ed80205fdd53,this,[value])}get ty(){return $callSDK0(0xc8c60d6010c3,this,[])}set ty(value){$callSDK0(0xb74cc0f1fe2a4,this,[value])}static initABCDTxTy(a,b,c,d,tx,ty){return $callSDK0(0xea9128aa0d59e,void 0,[a,b,c,d,tx,ty])}static init(){return $callSDK0(0xa7a05bb1a1fe2,void 0,[])}}
class CGAffineTransformComponents extends SDKHandle{get horizontalShear(){return $callSDK0(0xf8285c9350127,this,[])}set horizontalShear(value){$callSDK0(0xd17bc48c789bb,this,[value])}get rotation(){return $callSDK0(0x6d4174054425c,this,[])}set rotation(value){$callSDK0(0xdee71ad6cb949,this,[value])}get scale(){return $callSDK0(0xd7b36aec0aebe,this,[])}set scale(value){$callSDK0(0x97b74b7709242,this,[value])}get translation(){return $callSDK0(0xa38634c51e375,this,[])}set translation(value){$callSDK0(0x5b67659dfcf2b,this,[value])}static initScaleHorizontalShearRotationTranslation(scale,horizontalShear,rotation,translation){return $callSDK0(0x84d8482a15bd1,void 0,[scale,horizontalShear,rotation,translation])}static init(){return $callSDK0(0xad92db21edd7e,void 0,[])}}
class CGFloat extends SDKHandle{addProduct(lhs,rhs){return $callSDK0(0x7cb1d1d9bb8fb,this,[lhs,rhs])}static initBitPattern(bitPattern){return $callSDK0(0x576ae65ddddbf,void 0,[bitPattern])}get bitPattern(){return $callSDK0(0x8f60faf16d638,this,[])}get isInfinite(){return $callSDK0(0x8b256ba328223,this,[])}get description(){return $callSDK0(0xa06574593ead2,this,[])}get isCanonical(){return $callSDK0(0x51c5f9e7d36bc,this,[])}get isSubnormal(){return $callSDK0(0x9f16389af42db,this,[])}get significand(){return $callSDK0(0x895b1ff477fa8,this,[])}get customMirror(){return $callSDK0(0x54d5f326a9884,this,[])}static initFloatLiteral(value){return $callSDK0(467402958682170,void 0,[value])}static get signalingNaN(){return $callSDK0(0x3be703458d57f,void 0,[])}formRemainder(other){return $callSDK0(0xa3c139d1fbbf5,this,[other])}formSquareRoot(){return $callSDK0(468974488764870,this,[])}static initIntegerLiteral(value){return $callSDK0(0xb043847823496,void 0,[value])}get isSignalingNaN(){return $callSDK0(0x39778e1da3240,this,[])}static get exponentBitCount(){return $callSDK0(0xbb95714957377,void 0,[])}get significandWidth(){return $callSDK0(0x464fe590a6591,this,[])}get exponentBitPattern(){return $callSDK0(0x744e1043e3a82,this,[])}get floatingPointClass(){return $callSDK0(0x47a625b1af0e7,this,[])}isLessThanOrEqualTo(other){return $callSDK0(0xcb28721577431,this,[other])}static get significandBitCount(){return $callSDK0(474967215485460,void 0,[])}static get leastNormalMagnitude(){return $callSDK0(0xf7d64563789a3,void 0,[])}static get leastNonzeroMagnitude(){return $callSDK0(0xc066bb62d01d9,void 0,[])}get significandBitPattern(){return $callSDK0(0x5f9a952911cea,this,[])}formTruncatingRemainder(other){return $callSDK0(722183600441678,this,[other])}static get greatestFiniteMagnitude(){return $callSDK0(0xfe571e88f26ca,void 0,[])}static get pi(){return $callSDK0(0xf7b40f7b471d1,void 0,[])}static initNanSignaling(payload,signaling){return $callSDK0(654472554192080,void 0,[payload,signaling])}static get nan(){return $callSDK0(0x808eba02b8858,void 0,[])}get ulp(){return $callSDK0(0x918a89625257d,this,[])}static initSignExponentBitPatternSignificandBitPattern(sign,exponentBitPattern,significandBitPattern){return $callSDK0(0xaa493044efa66,void 0,[sign,exponentBitPattern,significandBitPattern])}static initSignExponentSignificand(sign,exponent,significand){return $callSDK0(0x6355cfd3962ac,void 0,[sign,exponent,significand])}get sign(){return $callSDK0(0x39ec05095a6f6,this,[])}get isNaN(){return $callSDK0(613984212114282,this,[])}round(rule){return $callSDK0(0xaf87dfafe823e,this,[rule])}get binade(){return $callSDK0(379949174669497,this,[])}isLess(other){return $callSDK0(0x7c2725e6dc3b1,this,[other])}get isZero(){return $callSDK0(0xb54fa01b00c7e,this,[])}get native(){return $callSDK0(528385860113014,this,[])}set native(value){$callSDK0(0xd38973afec6dd,this,[value])}negate(){return $callSDK0(0xe4b5ce6e1911d,this,[])}get nextUp(){return $callSDK0(0xa2665a20ba17c,this,[])}static initExactly(source){return $callSDK0(784771594625961,void 0,[source])}isEqual(other){return $callSDK0(0x7aaa6cb0df820,this,[other])}advanced(amount){return $callSDK0(0x4d1bee7edb6b8,this,[amount])}distance(other){return $callSDK0(0x43ee6de50a861,this,[other])}get exponent(){return $callSDK0(0x5ae04ba79c30e,this,[])}static get infinity(){return $callSDK0(817315613489999,void 0,[])}get isFinite(){return $callSDK0(0xdfd9fa2de78b7,this,[])}get isNormal(){return $callSDK0(0x6338a7599ebd1,this,[])}get magnitude(){return $callSDK0(380827837732870,this,[])}static init(){return $callSDK0(0x4dc51788baf09,void 0,[])}static init71315(value){return $callSDK0(0x6052671157cae,void 0,[value])}static init93076(value){return $callSDK0(0xb62ed71944e0b,void 0,[value])}static init57126(value){return $callSDK0(0x8b4d479eb7153,void 0,[value])}static init91565(source){return $callSDK0(0x98c047845cdc3,void 0,[source])}}
class CGPoint extends SDKHandle{get x(){return $callSDK0(523403288757969,this,[])}set x(value){$callSDK0(0x8df6ea521edb3,this,[value])}get y(){return $callSDK0(0xc15a464996858,this,[])}set y(value){$callSDK0(0x40929ac891197,this,[value])}static initXY(x,y){return $callSDK0(778391637223642,void 0,[x,y])}static init(){return $callSDK0(0xfdc184e0335c6,void 0,[])}}
class CGRect extends SDKHandle{get origin(){return $callSDK0(0xdb581649d49c,this,[])}set origin(value){$callSDK0(0xcbe26e3965f08,this,[value])}get size(){return $callSDK0(0x4ecd4e5798664,this,[])}set size(value){$callSDK0(745835623665991,this,[value])}static initOriginSize(origin,size){return $callSDK0(0xd93f46e3dd27f,void 0,[origin,size])}static init(){return $callSDK0(0x6585e2fb2db99,void 0,[])}}
const CGRectEdge={init(rawValue){return $callSDK0(0xf5ec6bb381b44,void 0,[rawValue])}};
class CGSize extends SDKHandle{get height(){return $callSDK0(0x7b30a5bc826c5,this,[])}set height(value){$callSDK0(0x5970e8c3511c8,this,[value])}get width(){return $callSDK0(0xbd861bffa43b5,this,[])}set width(value){$callSDK0(0x5e59d8a557117,this,[value])}static initWidthHeight(width,height){return $callSDK0(0xea7b7024e0f7d,void 0,[width,height])}static init(){return $callSDK0(0x83b5bbef6fef3,void 0,[])}}
class CGVector extends SDKHandle{get dx(){return $callSDK0(0x96cc0c283dc6,this,[])}set dx(value){$callSDK0(0xe1ad0a014d82e,this,[value])}get dy(){return $callSDK0(0xaf69d231e7646,this,[])}set dy(value){$callSDK0(0x71e7109f7794b,this,[value])}static initDxDy(dx,dy){return $callSDK0(0xc36f0a4daa995,void 0,[dx,dy])}static init(){return $callSDK0(0x5a8d19594e38c,void 0,[])}}
function CFAbsoluteTimeAddGregorianUnits(at,tz,units){return $callSDK0(0xd9464d4540c24,void 0,[at,tz,units])}
function CFAbsoluteTimeGetCurrent(){return $callSDK0(0x6dc921fe6a4ce,void 0,[])}
function CFAbsoluteTimeGetDayOfWeek(at,tz){return $callSDK0(0xee760d776d1e3,void 0,[at,tz])}
function CFAbsoluteTimeGetDayOfYear(at,tz){return $callSDK0(0xdd52d4e6399ca,void 0,[at,tz])}
function CFAbsoluteTimeGetDifferenceAsGregorianUnits(at1,at2,tz,unitFlags){return $callSDK0(871867061536727,void 0,[at1,at2,tz,unitFlags])}
function CFAbsoluteTimeGetGregorianDate(at,tz){return $callSDK0(0x49f4831e65ee1,void 0,[at,tz])}
function CFAbsoluteTimeGetWeekOfYear(at,tz){return $callSDK0(668964129341563,void 0,[at,tz])}
function CFAllocatorAllocate(allocator,size,hint){return $callSDK0(50933916699388,void 0,[allocator,size,hint])}
function CFAllocatorAllocateBytes(allocator,size,hint){return $callSDK0(4135266287615e3,void 0,[allocator,size,hint])}
function CFAllocatorAllocateTyped(allocator,size,descriptor,hint){return $callSDK0(0xa53e5047208eb,void 0,[allocator,size,descriptor,hint])}
function CFAllocatorCreate(allocator,context){return $callSDK0(449157371701947,void 0,[allocator,context])}
function CFAllocatorDeallocate(allocator,ptr){return $callSDK0(0xe1114c1165a08,void 0,[allocator,ptr])}
function CFAllocatorGetContext(allocator,context){return $callSDK0(0xaf76138f29197,void 0,[allocator,context])}
function CFAllocatorGetDefault(){return $callSDK0(0xa957eb497f5f9,void 0,[])}
function CFAllocatorGetPreferredSizeForSize(allocator,size,hint){return $callSDK0(0x8dc88dc336037,void 0,[allocator,size,hint])}
function CFAllocatorGetTypeID(){return $callSDK0(0x8b5a331a58b7a,void 0,[])}
function CFAllocatorReallocate(allocator,ptr,newsize,hint){return $callSDK0(0x857c7f1548220,void 0,[allocator,ptr,newsize,hint])}
function CFAllocatorReallocateBytes(allocator,ptr,newsize,hint){return $callSDK0(0xc8ccab1e08034,void 0,[allocator,ptr,newsize,hint])}
function CFAllocatorReallocateTyped(allocator,ptr,newsize,descriptor,hint){return $callSDK0(0x615fdef093d1c,void 0,[allocator,ptr,newsize,descriptor,hint])}
function CFAllocatorSetDefault(allocator){return $callSDK0(0x6a52ab515253,void 0,[allocator])}
function CFArrayAppendArray(theArray,otherArray,otherRange){return $callSDK0(0x48cda1374df34,void 0,[theArray,otherArray,otherRange])}
function CFArrayAppendValue(theArray,value){return $callSDK0(0xc60aaf2fa408a,void 0,[theArray,value])}
function CFArrayContainsValue(theArray,range,value){return $callSDK0(0xff79c512c8d62,void 0,[theArray,range,value])}
function CFArrayCreate(allocator,numValues,callBacks){return $callSDK0(523250348308838,void 0,[allocator,null,numValues,callBacks])}
function CFArrayCreateCopy(allocator,theArray){return $callSDK0(0xe5dc592963865,void 0,[allocator,theArray])}
function CFArrayCreateMutable(allocator,capacity,callBacks){return $callSDK0(0xc685ef9e1652f,void 0,[allocator,capacity,callBacks])}
function CFArrayCreateMutableCopy(allocator,capacity,theArray){return $callSDK0(0x6971bbc71ff7d,void 0,[allocator,capacity,theArray])}
function CFArrayExchangeValuesAtIndices(theArray,idx1,idx2){return $callSDK0(0xdfe1a274475e,void 0,[theArray,idx1,idx2])}
function CFArrayGetCount(theArray){return $callSDK0(0xac88e600695b4,void 0,[theArray])}
function CFArrayGetCountOfValue(theArray,range,value){return $callSDK0(0xb42d7ec7122e5,void 0,[theArray,range,value])}
function CFArrayGetFirstIndexOfValue(theArray,range,value){return $callSDK0(0x88ad336e65750,void 0,[theArray,range,value])}
function CFArrayGetLastIndexOfValue(theArray,range,value){return $callSDK0(0xdd8ac74afa754,void 0,[theArray,range,value])}
function CFArrayGetTypeID(){return $callSDK0(0xcfcbcbbcc4958,void 0,[])}
function CFArrayGetValueAtIndex(theArray,idx){return $callSDK0(0x6c7b107ca709b,void 0,[theArray,idx])}
function CFArrayGetValues(theArray,range){return $callSDK0(0xa850efd527f1d,void 0,[theArray,range,null])}
function CFArrayInsertValueAtIndex(theArray,idx,value){return $callSDK0(0xeb58097700dd,void 0,[theArray,idx,value])}
function CFArrayRemoveAllValues(theArray){return $callSDK0(0x4e97b2a20e5b8,void 0,[theArray])}
function CFArrayRemoveValueAtIndex(theArray,idx){return $callSDK0(0x44d91ca023555,void 0,[theArray,idx])}
function CFArrayReplaceValues(theArray,range,newCount){return $callSDK0(0x49dfc46ee8bea,void 0,[theArray,range,null,newCount])}
function CFArraySetValueAtIndex(theArray,idx,value){return $callSDK0(0x4c92185de677f,void 0,[theArray,idx,value])}
function CFAttributedStringBeginEditing(aStr){return $callSDK0(0x3a6190d5171be,void 0,[aStr])}
function CFAttributedStringCreate(alloc,str,attributes){return $callSDK0(0xb5f0a4569c60a,void 0,[alloc,str,attributes])}
function CFAttributedStringCreateCopy(alloc,aStr){return $callSDK0(0xc12ce63ab07e,void 0,[alloc,aStr])}
function CFAttributedStringCreateMutable(alloc,maxLength){return $callSDK0(926377480669059,void 0,[alloc,maxLength])}
function CFAttributedStringCreateMutableCopy(alloc,maxLength,aStr){return $callSDK0(0x63c71f10a84b4,void 0,[alloc,maxLength,aStr])}
function CFAttributedStringCreateWithSubstring(alloc,aStr,range){return $callSDK0(0x678ca51f538b3,void 0,[alloc,aStr,range])}
function CFAttributedStringEndEditing(aStr){return $callSDK0(0x3c4e23e05a469,void 0,[aStr])}
function CFAttributedStringGetAttribute(aStr,loc,attrName,effectiveRange){return $callSDK0(0xeade28ea5e5d4,void 0,[aStr,loc,attrName,effectiveRange])}
function CFAttributedStringGetAttributeAndLongestEffectiveRange(aStr,loc,attrName,inRange,longestEffectiveRange){return $callSDK0(0x6fdfbe3c4b59a,void 0,[aStr,loc,attrName,inRange,longestEffectiveRange])}
function CFAttributedStringGetAttributes(aStr,loc,effectiveRange){return $callSDK0(0x8423638109716,void 0,[aStr,loc,effectiveRange])}
function CFAttributedStringGetAttributesAndLongestEffectiveRange(aStr,loc,inRange,longestEffectiveRange){return $callSDK0(0xde33f4d921bf4,void 0,[aStr,loc,inRange,longestEffectiveRange])}
function CFAttributedStringGetBidiLevelsAndResolvedDirections(attributedString,range,baseDirection,bidiLevels,baseDirections){return $callSDK0(0x7bb4901b4a8d5,void 0,[attributedString,range,baseDirection,bidiLevels,baseDirections])}
function CFAttributedStringGetLength(aStr){return $callSDK0(0x55d579b215826,void 0,[aStr])}
function CFAttributedStringGetMutableString(aStr){return $callSDK0(0xbd1284da6661,void 0,[aStr])}
function CFAttributedStringGetStatisticalWritingDirections(attributedString,range,baseDirection,bidiLevels,baseDirections){return $callSDK0(0xd479c27331d99,void 0,[attributedString,range,baseDirection,bidiLevels,baseDirections])}
function CFAttributedStringGetString(aStr){return $callSDK0(637808949107114,void 0,[aStr])}
function CFAttributedStringGetTypeID(){return $callSDK0(0xb88fba44c8e5a,void 0,[])}
function CFAttributedStringRemoveAttribute(aStr,range,attrName){return $callSDK0(0xdca0feb23309,void 0,[aStr,range,attrName])}
function CFAttributedStringReplaceAttributedString(aStr,range,replacement){return $callSDK0(0x617f2cb6f0e8,void 0,[aStr,range,replacement])}
function CFAttributedStringReplaceString(aStr,range,replacement){return $callSDK0(0x4139da3798e1d,void 0,[aStr,range,replacement])}
function CFAttributedStringSetAttribute(aStr,range,attrName,value){return $callSDK0(0x6ecde63a49a8a,void 0,[aStr,range,attrName,value])}
function CFAttributedStringSetAttributes(aStr,range,replacement,clearOtherAttributes){return $callSDK0(0x5c4a85f9ff35d,void 0,[aStr,range,replacement,clearOtherAttributes])}
function CFBagAddValue(theBag,value){return $callSDK0(0x5cb4d4992fea1,void 0,[theBag,value])}
function CFBagContainsValue(theBag,value){return $callSDK0(0xe6103819037f0,void 0,[theBag,value])}
function CFBagCreate(allocator,numValues,callBacks){return $callSDK0(0xcd40f54ddcfd6,void 0,[allocator,null,numValues,callBacks])}
function CFBagCreateCopy(allocator,theBag){return $callSDK0(0x69fd09be4ea49,void 0,[allocator,theBag])}
function CFBagCreateMutable(allocator,capacity,callBacks){return $callSDK0(0xbe7a0d6202ac4,void 0,[allocator,capacity,callBacks])}
function CFBagCreateMutableCopy(allocator,capacity,theBag){return $callSDK0(0xbcd7a2c1ae4a4,void 0,[allocator,capacity,theBag])}
function CFBagGetCount(theBag){return $callSDK0(0xf220e51590693,void 0,[theBag])}
function CFBagGetCountOfValue(theBag,value){return $callSDK0(0x9282b09a1f97,void 0,[theBag,value])}
function CFBagGetTypeID(){return $callSDK0(0xfb1cc79ecd82c,void 0,[])}
function CFBagGetValue(theBag,value){return $callSDK0(0x925997fe9a07d,void 0,[theBag,value])}
function CFBagGetValueIfPresent(theBag,candidate){return $callSDK0(0xe2c08de62d4bb,void 0,[theBag,candidate,null])}
function CFBagGetValues(theBag){return $callSDK0(0x69098bbf502c6,void 0,[theBag,null])}
function CFBagRemoveAllValues(theBag){return $callSDK0(0x6c68e50c378fb,void 0,[theBag])}
function CFBagRemoveValue(theBag,value){return $callSDK0(782116368123712,void 0,[theBag,value])}
function CFBagReplaceValue(theBag,value){return $callSDK0(0xf8cbe9b39d558,void 0,[theBag,value])}
function CFBagSetValue(theBag,value){return $callSDK0(0x8134d32b5ea7,void 0,[theBag,value])}
function CFBinaryHeapAddValue(heap,value){return $callSDK0(0xc4807bf8f5c49,void 0,[heap,value])}
function CFBinaryHeapContainsValue(heap,value){return $callSDK0(0x4e1ace379a5c1,void 0,[heap,value])}
function CFBinaryHeapCreate(allocator,capacity,callBacks,compareContext){return $callSDK0(0x7996f441d356f,void 0,[allocator,capacity,callBacks,compareContext])}
function CFBinaryHeapCreateCopy(allocator,capacity,heap){return $callSDK0(0xcff8d9c6ae249,void 0,[allocator,capacity,heap])}
function CFBinaryHeapGetCount(heap){return $callSDK0(0x7c40cc3772d88,void 0,[heap])}
function CFBinaryHeapGetCountOfValue(heap,value){return $callSDK0(0xb68f327ae08b3,void 0,[heap,value])}
function CFBinaryHeapGetMinimum(heap){return $callSDK0(0xbdabbee833ea1,void 0,[heap])}
function CFBinaryHeapGetMinimumIfPresent(heap){return $callSDK0(0x9099fe88cc79a,void 0,[heap,null])}
function CFBinaryHeapGetTypeID(){return $callSDK0(0xf11839f42530d,void 0,[])}
function CFBinaryHeapGetValues(heap){return $callSDK0(0xea644b9c82644,void 0,[heap,null])}
function CFBinaryHeapRemoveAllValues(heap){return $callSDK0(739470324834060,void 0,[heap])}
function CFBinaryHeapRemoveMinimumValue(heap){return $callSDK0(313564315547591,void 0,[heap])}
function CFBitVectorContainsBit(bv,range,value){return $callSDK0(0xc155708252a49,void 0,[bv,range,value])}
function CFBitVectorCreate(allocator,bytes,numBits){return $callSDK0(0xc931e85fd00a8,void 0,[allocator,bytes,numBits])}
function CFBitVectorCreateCopy(allocator,bv){return $callSDK0(0x93de111f0a140,void 0,[allocator,bv])}
function CFBitVectorCreateMutable(allocator,capacity){return $callSDK0(0x9216e15c27a68,void 0,[allocator,capacity])}
function CFBitVectorCreateMutableCopy(allocator,capacity,bv){return $callSDK0(0x5fca6b2050671,void 0,[allocator,capacity,bv])}
function CFBitVectorFlipBitAtIndex(bv,idx){return $callSDK0(0xba2fd3299b218,void 0,[bv,idx])}
function CFBitVectorFlipBits(bv,range){return $callSDK0(0xfed114a385863,void 0,[bv,range])}
function CFBitVectorGetBitAtIndex(bv,idx){return $callSDK0(0xe867bcc030784,void 0,[bv,idx])}
function CFBitVectorGetBits(bv,range,bytes){return $callSDK0(67697654253966,void 0,[bv,range,bytes])}
function CFBitVectorGetCount(bv){return $callSDK0(330521203911280,void 0,[bv])}
function CFBitVectorGetCountOfBit(bv,range,value){return $callSDK0(0x7dcff24777d16,void 0,[bv,range,value])}
function CFBitVectorGetFirstIndexOfBit(bv,range,value){return $callSDK0(69812022927461,void 0,[bv,range,value])}
function CFBitVectorGetLastIndexOfBit(bv,range,value){return $callSDK0(721577344770302,void 0,[bv,range,value])}
function CFBitVectorGetTypeID(){return $callSDK0(526577391080947,void 0,[])}
function CFBitVectorSetAllBits(bv,value){return $callSDK0(0xe1a31b43cd71b,void 0,[bv,value])}
function CFBitVectorSetBitAtIndex(bv,idx,value){return $callSDK0(474801995907299,void 0,[bv,idx,value])}
function CFBitVectorSetBits(bv,range,value){return $callSDK0(0xf28d77567834f,void 0,[bv,range,value])}
function CFBitVectorSetCount(bv,count){return $callSDK0(0xa75d6fc2f9b62,void 0,[bv,count])}
function CFBooleanGetTypeID(){return $callSDK0(0xfbeb49f68db4,void 0,[])}
function CFBooleanGetValue(boolean){return $callSDK0(0xacec2bf5a4ac,void 0,[boolean])}
function CFBundleCopyAuxiliaryExecutableURL(bundle,executableName){return $callSDK0(0x49d45af559625,void 0,[bundle,executableName])}
function CFBundleCopyBuiltInPlugInsURL(bundle){return $callSDK0(0x4845c1f9b76f3,void 0,[bundle])}
function CFBundleCopyBundleLocalizations(bundle){return $callSDK0(0x50b8cd9fd8cf7,void 0,[bundle])}
function CFBundleCopyBundleURL(bundle){return $callSDK0(0x6716d4b4a87ac,void 0,[bundle])}
function CFBundleCopyExecutableArchitectures(bundle){return $callSDK0(0x89654fa4220e9,void 0,[bundle])}
function CFBundleCopyExecutableArchitecturesForURL(url){return $callSDK0(0xfd4da598c1332,void 0,[url])}
function CFBundleCopyExecutableURL(bundle){return $callSDK0(723902517116430,void 0,[bundle])}
function CFBundleCopyInfoDictionaryForURL(url){return $callSDK0(0xb27f694442f7f,void 0,[url])}
function CFBundleCopyInfoDictionaryInDirectory(bundleURL){return $callSDK0(0xc93972802cf39,void 0,[bundleURL])}
function CFBundleCopyLocalizationsForPreferences(locArray,prefArray){return $callSDK0(0x9a948c6f96fd8,void 0,[locArray,prefArray])}
function CFBundleCopyLocalizationsForURL(url){return $callSDK0(0xf65272f1080f3,void 0,[url])}
function CFBundleCopyLocalizedString(bundle,key,value,tableName){return $callSDK0(0xc00c448d4af30,void 0,[bundle,key,value,tableName])}
function CFBundleCopyLocalizedStringForLocalizations(bundle,key,value,tableName,localizations){return $callSDK0(0x5c8860b84f073,void 0,[bundle,key,value,tableName,localizations])}
function CFBundleCopyPreferredLocalizationsFromArray(locArray){return $callSDK0(0x41349200b62dd,void 0,[locArray])}
function CFBundleCopyPrivateFrameworksURL(bundle){return $callSDK0(0x3f0f23fed55cd,void 0,[bundle])}
function CFBundleCopyResourceURL(bundle,resourceName,resourceType,subDirName){return $callSDK0(0x79fc2ba9f69de,void 0,[bundle,resourceName,resourceType,subDirName])}
function CFBundleCopyResourceURLForLocalization(bundle,resourceName,resourceType,subDirName,localizationName){return $callSDK0(300535682546084,void 0,[bundle,resourceName,resourceType,subDirName,localizationName])}
function CFBundleCopyResourceURLInDirectory(bundleURL,resourceName,resourceType,subDirName){return $callSDK0(0xbc4818ed46266,void 0,[bundleURL,resourceName,resourceType,subDirName])}
function CFBundleCopyResourceURLsOfType(bundle,resourceType,subDirName){return $callSDK0(0x8c14623ee277d,void 0,[bundle,resourceType,subDirName])}
function CFBundleCopyResourceURLsOfTypeForLocalization(bundle,resourceType,subDirName,localizationName){return $callSDK0(0x637e79e40e7a7,void 0,[bundle,resourceType,subDirName,localizationName])}
function CFBundleCopyResourceURLsOfTypeInDirectory(bundleURL,resourceType,subDirName){return $callSDK0(0xbce06ddd0dd65,void 0,[bundleURL,resourceType,subDirName])}
function CFBundleCopyResourcesDirectoryURL(bundle){return $callSDK0(0xfcdfc29444a7e,void 0,[bundle])}
function CFBundleCopySharedFrameworksURL(bundle){return $callSDK0(0xf869ed8c6f376,void 0,[bundle])}
function CFBundleCopySharedSupportURL(bundle){return $callSDK0(783229970554173,void 0,[bundle])}
function CFBundleCopySupportFilesDirectoryURL(bundle){return $callSDK0(0x6d8af4637d8aa,void 0,[bundle])}
function CFBundleCreate(allocator,bundleURL){return $callSDK0(0xd920e1f17421,void 0,[allocator,bundleURL])}
function CFBundleCreateBundlesFromDirectory(allocator,directoryURL,bundleType){return $callSDK0(0x92dc4641e0b45,void 0,[allocator,directoryURL,bundleType])}
function CFBundleGetAllBundles(){return $callSDK0(0x76ffd5a8c9d46,void 0,[])}
function CFBundleGetBundleWithIdentifier(bundleID){return $callSDK0(0xeeeb18abdcaa5,void 0,[bundleID])}
function CFBundleGetDataPointerForName(bundle,symbolName){return $callSDK0(0x50ba237c562a1,void 0,[bundle,symbolName])}
function CFBundleGetDataPointersForNames(bundle,symbolNames){return $callSDK0(0x8888ef6147105,void 0,[bundle,symbolNames,null])}
function CFBundleGetDevelopmentRegion(bundle){return $callSDK0(0x6b6f3621b988f,void 0,[bundle])}
function CFBundleGetFunctionPointerForName(bundle,functionName){return $callSDK0(0x53fd5388b743a,void 0,[bundle,functionName])}
function CFBundleGetFunctionPointersForNames(bundle,functionNames){return $callSDK0(0xb26fdf4dfe8dd,void 0,[bundle,functionNames,null])}
function CFBundleGetIdentifier(bundle){return $callSDK0(0xc0340bc9442c3,void 0,[bundle])}
function CFBundleGetInfoDictionary(bundle){return $callSDK0(0xec673ef80bd61,void 0,[bundle])}
function CFBundleGetLocalInfoDictionary(bundle){return $callSDK0(0xa293d4507f5fb,void 0,[bundle])}
function CFBundleGetMainBundle(){return $callSDK0(0x8e4dab02db4a5,void 0,[])}
function CFBundleGetPackageInfo(bundle,packageType,packageCreator){return $callSDK0(0x887b4bdd04ec6,void 0,[bundle,packageType,packageCreator])}
function CFBundleGetPackageInfoInDirectory(url,packageType,packageCreator){return $callSDK0(0x66b90741b5dd7,void 0,[url,packageType,packageCreator])}
function CFBundleGetPlugIn(bundle){return $callSDK0(655625675584113,void 0,[bundle])}
function CFBundleGetTypeID(){return $callSDK0(0xda5f27d336d2e,void 0,[])}
function CFBundleGetValueForInfoDictionaryKey(bundle,key){return $callSDK0(0xdd7a52df7e026,void 0,[bundle,key])}
function CFBundleGetVersionNumber(bundle){return $callSDK0(0xcaddd92eff53c,void 0,[bundle])}
function CFBundleIsExecutableLoaded(bundle){return $callSDK0(0x5af058a8625cc,void 0,[bundle])}
function CFBundleLoadExecutable(bundle){return $callSDK0(384950246232919,void 0,[bundle])}
function CFBundleLoadExecutableAndReturnError(bundle){return $callSDK0(0xf347f9ce6076e,void 0,[bundle,null])}
function CFBundlePreflightExecutable(bundle){return $callSDK0(0xe2c2a7ca8b63e,void 0,[bundle,null])}
function CFBundleUnloadExecutable(bundle){return $callSDK0(0xfa4216f6dbd29,void 0,[bundle])}
function CFByteOrderGetCurrent(){return $callSDK0(0x8620e623498d9,void 0,[])}
function CFCalendarCopyCurrent(){return $callSDK0(0xd43253ea5171d,void 0,[])}
function CFCalendarCopyLocale(calendar){return $callSDK0(0xd47bc64699d29,void 0,[calendar])}
function CFCalendarCopyTimeZone(calendar){return $callSDK0(0x8688214812121,void 0,[calendar])}
function CFCalendarCreateWithIdentifier(allocator,identifier){return $callSDK0(302507303182213,void 0,[allocator,identifier])}
function CFCalendarGetFirstWeekday(calendar){return $callSDK0(0xf62fe4e356254,void 0,[calendar])}
function CFCalendarGetIdentifier(calendar){return $callSDK0(0xdcf9315d389cf,void 0,[calendar])}
function CFCalendarGetMaximumRangeOfUnit(calendar,unit){return $callSDK0(0xf71e2d6e38670,void 0,[calendar,unit])}
function CFCalendarGetMinimumDaysInFirstWeek(calendar){return $callSDK0(0xc1cad6cab591b,void 0,[calendar])}
function CFCalendarGetMinimumRangeOfUnit(calendar,unit){return $callSDK0(0xe8cfe8da61484,void 0,[calendar,unit])}
function CFCalendarGetOrdinalityOfUnit(calendar,smallerUnit,biggerUnit,at){return $callSDK0(0xda5fdd87e1157,void 0,[calendar,smallerUnit,biggerUnit,at])}
function CFCalendarGetRangeOfUnit(calendar,smallerUnit,biggerUnit,at){return $callSDK0(0xe8fb5780c3e74,void 0,[calendar,smallerUnit,biggerUnit,at])}
function CFCalendarGetTimeRangeOfUnit(calendar,unit,at,startp,tip){return $callSDK0(0x431e5880a4c90,void 0,[calendar,unit,at,startp,tip])}
function CFCalendarGetTypeID(){return $callSDK0(0xdcf6eca382b39,void 0,[])}
function CFCalendarSetFirstWeekday(calendar,wkdy){return $callSDK0(0x7c105ebb8800d,void 0,[calendar,wkdy])}
function CFCalendarSetLocale(calendar,locale){return $callSDK0(559577639869859,void 0,[calendar,locale])}
function CFCalendarSetMinimumDaysInFirstWeek(calendar,mwd){return $callSDK0(0x6b99b9f1c76a,void 0,[calendar,mwd])}
function CFCalendarSetTimeZone(calendar,tz){return $callSDK0(0xf3cf613916054,void 0,[calendar,tz])}
function CFCharacterSetAddCharactersInRange(theSet,theRange){return $callSDK0(0xdc3cdf447d162,void 0,[theSet,theRange])}
function CFCharacterSetAddCharactersInString(theSet,theString){return $callSDK0(24270261494518,void 0,[theSet,theString])}
function CFCharacterSetCreateBitmapRepresentation(alloc,theSet){return $callSDK0(812980227075726,void 0,[alloc,theSet])}
function CFCharacterSetCreateCopy(alloc,theSet){return $callSDK0(482446632855470,void 0,[alloc,theSet])}
function CFCharacterSetCreateInvertedSet(alloc,theSet){return $callSDK0(0x5c98fb79c851a,void 0,[alloc,theSet])}
function CFCharacterSetCreateMutable(alloc){return $callSDK0(574467377257242,void 0,[alloc])}
function CFCharacterSetCreateMutableCopy(alloc,theSet){return $callSDK0(0xcb52cbcd23282,void 0,[alloc,theSet])}
function CFCharacterSetCreateWithBitmapRepresentation(alloc,theData){return $callSDK0(0x81568e134d5b8,void 0,[alloc,theData])}
function CFCharacterSetCreateWithCharactersInRange(alloc,theRange){return $callSDK0(886867644428439,void 0,[alloc,theRange])}
function CFCharacterSetCreateWithCharactersInString(alloc,theString){return $callSDK0(0xca95d6cbc1e84,void 0,[alloc,theString])}
function CFCharacterSetGetPredefined(theSetIdentifier){return $callSDK0(2031362585654e3,void 0,[theSetIdentifier])}
function CFCharacterSetGetTypeID(){return $callSDK0(0xb73cff3a59391,void 0,[])}
function CFCharacterSetHasMemberInPlane(theSet,thePlane){return $callSDK0(0xd66ca20bd19,void 0,[theSet,thePlane])}
function CFCharacterSetIntersect(theSet,theOtherSet){return $callSDK0(0x93412d367638,void 0,[theSet,theOtherSet])}
function CFCharacterSetInvert(theSet){return $callSDK0(357142432724397,void 0,[theSet])}
function CFCharacterSetIsCharacterMember(theSet,theChar){return $callSDK0(939675031088011,void 0,[theSet,theChar])}
function CFCharacterSetIsLongCharacterMember(theSet,theChar){return $callSDK0(0xf171025011328,void 0,[theSet,theChar])}
function CFCharacterSetIsSupersetOfSet(theSet,theOtherset){return $callSDK0(0xce568e2ac7a80,void 0,[theSet,theOtherset])}
function CFCharacterSetRemoveCharactersInRange(theSet,theRange){return $callSDK0(0x6c9cc8cfbbfe4,void 0,[theSet,theRange])}
function CFCharacterSetRemoveCharactersInString(theSet,theString){return $callSDK0(0xb4b30f2319eca,void 0,[theSet,theString])}
function CFCharacterSetUnion(theSet,theOtherSet){return $callSDK0(554999451703888,void 0,[theSet,theOtherSet])}
function CFConvertDoubleHostToSwapped(arg){return $callSDK0(0x668bdc4d5d590,void 0,[arg])}
function CFConvertDoubleSwappedToHost(arg){return $callSDK0(712876187518976,void 0,[arg])}
function CFConvertFloat32HostToSwapped(arg){return $callSDK0(0x6cc2393e070ed,void 0,[arg])}
function CFConvertFloat32SwappedToHost(arg){return $callSDK0(0x6d0683117d664,void 0,[arg])}
function CFConvertFloat64HostToSwapped(arg){return $callSDK0(0x6e45b45bd079e,void 0,[arg])}
function CFConvertFloat64SwappedToHost(arg){return $callSDK0(909399168696318,void 0,[arg])}
function CFConvertFloatHostToSwapped(arg){return $callSDK0(0xe1aa081cc744f,void 0,[arg])}
function CFConvertFloatSwappedToHost(arg){return $callSDK0(0x77c89b2165f35,void 0,[arg])}
function CFCopyDescription(cf){return $callSDK0(0x52becaee9a746,void 0,[cf])}
function CFCopyHomeDirectoryURL(){return $callSDK0(41899870514591,void 0,[])}
function CFCopyTypeIDDescription(type_id){return $callSDK0(0xf0f9b34702a70,void 0,[type_id])}
function CFDataAppendBytes(theData,bytes,length){return $callSDK0(0xeb96c50b39396,void 0,[theData,bytes,length])}
function CFDataCreate(allocator,bytes,length){return $callSDK0(0xcacdc724c47c5,void 0,[allocator,bytes,length])}
function CFDataCreateCopy(allocator,theData){return $callSDK0(0xc0ed767a900c4,void 0,[allocator,theData])}
function CFDataCreateMutable(allocator,capacity){return $callSDK0(902462065843655,void 0,[allocator,capacity])}
function CFDataCreateMutableCopy(allocator,capacity,theData){return $callSDK0(0xa5f72449f181a,void 0,[allocator,capacity,theData])}
function CFDataCreateWithBytesNoCopy(allocator,bytes,length,bytesDeallocator){return $callSDK0(0x731e17d455b6,void 0,[allocator,bytes,length,bytesDeallocator])}
function CFDataDeleteBytes(theData,range){return $callSDK0(570599809404748,void 0,[theData,range])}
function CFDataFind(theData,dataToFind,searchRange,compareOptions){return $callSDK0(0x55342230fdf6a,void 0,[theData,dataToFind,searchRange,compareOptions])}
function CFDataGetBytePtr(theData){return $callSDK0(0xe6be7b1ea770d,void 0,[theData])}
function CFDataGetBytes(theData,range,buffer){return $callSDK0(0x42f978adc6556,void 0,[theData,range,buffer])}
function CFDataGetLength(theData){return $callSDK0(0xf2cfddf30d2f3,void 0,[theData])}
function CFDataGetMutableBytePtr(theData){return $callSDK0(0xd618aafce6c2a,void 0,[theData])}
function CFDataGetTypeID(){return $callSDK0(0xd72067837fa,void 0,[])}
function CFDataIncreaseLength(theData,extraLength){return $callSDK0(0x57c58bb53bb02,void 0,[theData,extraLength])}
function CFDataReplaceBytes(theData,range,newBytes,newLength){return $callSDK0(0xce5432108ef73,void 0,[theData,range,newBytes,newLength])}
function CFDataSetLength(theData,length){return $callSDK0(316796661918711,void 0,[theData,length])}
function CFDateCompare(theDate,otherDate,context){return $callSDK0(0xcce24dcb35223,void 0,[theDate,otherDate,context])}
function CFDateCreate(allocator,at){return $callSDK0(0xba28d2587cab7,void 0,[allocator,at])}
function CFDateFormatterCopyProperty(formatter,key){return $callSDK0(0xe4a82301b06ea,void 0,[formatter,key])}
function CFDateFormatterCreate(allocator,locale,dateStyle,timeStyle){return $callSDK0(938388597065343,void 0,[allocator,locale,dateStyle,timeStyle])}
function CFDateFormatterCreateDateFormatFromTemplate(allocator,tmplate,options,locale){return $callSDK0(0x80c4303b4c59e,void 0,[allocator,tmplate,options,locale])}
function CFDateFormatterCreateDateFromString(allocator,formatter,string,rangep){return $callSDK0(0x3a22144493c40,void 0,[allocator,formatter,string,rangep])}
function CFDateFormatterCreateISO8601Formatter(allocator,formatOptions){return $callSDK0(0xe7b9498cd2584,void 0,[allocator,formatOptions])}
function CFDateFormatterCreateStringWithAbsoluteTime(allocator,formatter,at){return $callSDK0(314522080353522,void 0,[allocator,formatter,at])}
function CFDateFormatterCreateStringWithDate(allocator,formatter,date){return $callSDK0(0xdab9cb7df005a,void 0,[allocator,formatter,date])}
function CFDateFormatterGetAbsoluteTimeFromString(formatter,string,rangep,atp){return $callSDK0(0xdf7d0a0736ca,void 0,[formatter,string,rangep,atp])}
function CFDateFormatterGetDateStyle(formatter){return $callSDK0(0xfa7e6f4ad3c91,void 0,[formatter])}
function CFDateFormatterGetFormat(formatter){return $callSDK0(0x7944a21dcde94,void 0,[formatter])}
function CFDateFormatterGetLocale(formatter){return $callSDK0(414406632378711,void 0,[formatter])}
function CFDateFormatterGetTimeStyle(formatter){return $callSDK0(482308870500212,void 0,[formatter])}
function CFDateFormatterGetTypeID(){return $callSDK0(0x7bd20ef7efaff,void 0,[])}
function CFDateFormatterSetFormat(formatter,formatString){return $callSDK0(783673187771685,void 0,[formatter,formatString])}
function CFDateFormatterSetProperty(formatter,key,value){return $callSDK0(0xe4cab0fe35947,void 0,[formatter,key,value])}
function CFDateGetAbsoluteTime(theDate){return $callSDK0(0xd0d69ec1c3738,void 0,[theDate])}
function CFDateGetTimeIntervalSinceDate(theDate,otherDate){return $callSDK0(918529089217597,void 0,[theDate,otherDate])}
function CFDateGetTypeID(){return $callSDK0(0xfda613db53294,void 0,[])}
function CFDictionaryAddValue(theDict,key,value){return $callSDK0(0x3dd8c44a7af8d,void 0,[theDict,key,value])}
function CFDictionaryContainsKey(theDict,key){return $callSDK0(0x3f8d1526ddf13,void 0,[theDict,key])}
function CFDictionaryContainsValue(theDict,value){return $callSDK0(0x4982ceea66722,void 0,[theDict,value])}
function CFDictionaryCreate(allocator,numValues,keyCallBacks,valueCallBacks){return $callSDK0(0x9e6a6088a3e53,void 0,[allocator,null,null,numValues,keyCallBacks,valueCallBacks])}
function CFDictionaryCreateCopy(allocator,theDict){return $callSDK0(0xd1d2a8312b76b,void 0,[allocator,theDict])}
function CFDictionaryCreateMutable(allocator,capacity,keyCallBacks,valueCallBacks){return $callSDK0(0xd006657a58b5e,void 0,[allocator,capacity,keyCallBacks,valueCallBacks])}
function CFDictionaryCreateMutableCopy(allocator,capacity,theDict){return $callSDK0(0x3abf349543fa4,void 0,[allocator,capacity,theDict])}
function CFDictionaryGetCount(theDict){return $callSDK0(0xe517892c030fe,void 0,[theDict])}
function CFDictionaryGetCountOfKey(theDict,key){return $callSDK0(0xb7965b0ef00f,void 0,[theDict,key])}
function CFDictionaryGetCountOfValue(theDict,value){return $callSDK0(0xe4cf7a57dec8e,void 0,[theDict,value])}
function CFDictionaryGetKeysAndValues(theDict){return $callSDK0(0x4221ca801bc84,void 0,[theDict,null,null])}
function CFDictionaryGetTypeID(){return $callSDK0(0x4c327dad1828a,void 0,[])}
function CFDictionaryGetValue(theDict,key){return $callSDK0(0xefb1f3d7796bd,void 0,[theDict,key])}
function CFDictionaryGetValueIfPresent(theDict,key){return $callSDK0(0x512fd80eac550,void 0,[theDict,key,null])}
function CFDictionaryRemoveAllValues(theDict){return $callSDK0(0xb60e320bc13a9,void 0,[theDict])}
function CFDictionaryRemoveValue(theDict,key){return $callSDK0(0x4a91292e84c98,void 0,[theDict,key])}
function CFDictionaryReplaceValue(theDict,key,value){return $callSDK0(0xf4efae3813379,void 0,[theDict,key,value])}
function CFDictionarySetValue(theDict,key,value){return $callSDK0(0x629aed636790f,void 0,[theDict,key,value])}
function CFEqual(cf1,cf2){return $callSDK0(0xb4d676990c2ad,void 0,[cf1,cf2])}
function CFErrorCopyDescription(err){return $callSDK0(0x8d90571e69a4,void 0,[err])}
function CFErrorCopyFailureReason(err){return $callSDK0(0xd5d8e11a3bc21,void 0,[err])}
function CFErrorCopyRecoverySuggestion(err){return $callSDK0(0xc7985dfa81e47,void 0,[err])}
function CFErrorCopyUserInfo(err){return $callSDK0(0x6419db4b33963,void 0,[err])}
function CFErrorCreate(allocator,domain,code,userInfo){return $callSDK0(890053852649347,void 0,[allocator,domain,code,userInfo])}
function CFErrorGetDomain(err){return $callSDK0(0xb9826045d89e4,void 0,[err])}
function CFErrorGetTypeID(){return $callSDK0(0xab02aa06c7571,void 0,[])}
function CFFileDescriptorCreateRunLoopSource(allocator,f,order){return $callSDK0(0x64e57b9763c25,void 0,[allocator,f,order])}
function CFFileDescriptorDisableCallBacks(f,callBackTypes){return $callSDK0(0xdff0a4e26479a,void 0,[f,callBackTypes])}
function CFFileDescriptorEnableCallBacks(f,callBackTypes){return $callSDK0(799244261404102,void 0,[f,callBackTypes])}
function CFFileDescriptorGetContext(f,context){return $callSDK0(545903335933117,void 0,[f,context])}
function CFFileDescriptorGetNativeDescriptor(f){return $callSDK0(0xb6dbf55d0024d,void 0,[f])}
function CFFileDescriptorGetTypeID(){return $callSDK0(0x830450ec447e2,void 0,[])}
function CFFileDescriptorInvalidate(f){return $callSDK0(0x3f6c96c22c1bd,void 0,[f])}
function CFFileDescriptorIsValid(f){return $callSDK0(0x9ffb53c34adcf,void 0,[f])}
function CFFileSecurityClearProperties(fileSec,clearPropertyMask){return $callSDK0(648029532072915,void 0,[fileSec,clearPropertyMask])}
function CFFileSecurityCopyAccessControlList(fileSec){return $callSDK0(0x484af6cb7b3ca,void 0,[fileSec,null])}
function CFFileSecurityCreate(allocator){return $callSDK0(0xaa5b0569f6210,void 0,[allocator])}
function CFFileSecurityCreateCopy(allocator,fileSec){return $callSDK0(0x581bd35c30b2e,void 0,[allocator,fileSec])}
function CFFileSecurityGetGroup(fileSec,group){return $callSDK0(0xe1daacc161597,void 0,[fileSec,group])}
function CFFileSecurityGetMode(fileSec,mode){return $callSDK0(0xa986cace4ccd7,void 0,[fileSec,mode])}
function CFFileSecurityGetOwner(fileSec,owner){return $callSDK0(0xe059bf1fea8c6,void 0,[fileSec,owner])}
function CFFileSecurityGetTypeID(){return $callSDK0(963242384575329,void 0,[])}
function CFFileSecuritySetAccessControlList(fileSec,accessControlList){return $callSDK0(0x441e744ba5053,void 0,[fileSec,accessControlList])}
function CFFileSecuritySetGroup(fileSec,group){return $callSDK0(843702098480469,void 0,[fileSec,group])}
function CFFileSecuritySetGroupUUID(fileSec,groupUUID){return $callSDK0(0x728e7d3550d69,void 0,[fileSec,groupUUID])}
function CFFileSecuritySetMode(fileSec,mode){return $callSDK0(0xf60f0b21a61a9,void 0,[fileSec,mode])}
function CFFileSecuritySetOwner(fileSec,owner){return $callSDK0(0x631fb126fc7aa,void 0,[fileSec,owner])}
function CFFileSecuritySetOwnerUUID(fileSec,ownerUUID){return $callSDK0(0xcbac0f857b6bc,void 0,[fileSec,ownerUUID])}
function CFGetAllocator(cf){return $callSDK0(0xbc59db5d65f7b,void 0,[cf])}
function CFGetRetainCount(cf){return $callSDK0(0x8c029d6482fa1,void 0,[cf])}
function CFGetTypeID(cf){return $callSDK0(0xac956cb68faaa,void 0,[cf])}
function CFGregorianDateGetAbsoluteTime(gdate,tz){return $callSDK0(0x3d1ed5e53d53e,void 0,[gdate,tz])}
function CFGregorianDateIsValid(gdate,unitFlags){return $callSDK0(0x40b98ab75d14a,void 0,[gdate,unitFlags])}
function CFHash(cf){return $callSDK0(0x969b2a4f0106d,void 0,[cf])}
function CFLocaleCopyAvailableLocaleIdentifiers(){return $callSDK0(526759785979005,void 0,[])}
function CFLocaleCopyCommonISOCurrencyCodes(){return $callSDK0(0xfbb8fdb217008,void 0,[])}
function CFLocaleCopyCurrent(){return $callSDK0(0x6f3a50c13714d,void 0,[])}
function CFLocaleCopyDisplayNameForPropertyValue(displayLocale,key,value){return $callSDK0(0x47f883113eb7b,void 0,[displayLocale,key,value])}
function CFLocaleCopyISOCountryCodes(){return $callSDK0(35692843474875,void 0,[])}
function CFLocaleCopyISOCurrencyCodes(){return $callSDK0(0x3f0537fcf5c5b,void 0,[])}
function CFLocaleCopyISOLanguageCodes(){return $callSDK0(509122400325973,void 0,[])}
function CFLocaleCopyPreferredLanguages(){return $callSDK0(0xa40b77d0c0973,void 0,[])}
function CFLocaleCreate(allocator,localeIdentifier){return $callSDK0(0x508f96635b477,void 0,[allocator,localeIdentifier])}
function CFLocaleCreateCanonicalLanguageIdentifierFromString(allocator,localeIdentifier){return $callSDK0(0x75df67d86ec66,void 0,[allocator,localeIdentifier])}
function CFLocaleCreateCanonicalLocaleIdentifierFromString(allocator,localeIdentifier){return $callSDK0(683840658758343,void 0,[allocator,localeIdentifier])}
function CFLocaleCreateComponentsFromLocaleIdentifier(allocator,localeID){return $callSDK0(0xb72d482b613e6,void 0,[allocator,localeID])}
function CFLocaleCreateCopy(allocator,locale){return $callSDK0(0xf79ba828a7966,void 0,[allocator,locale])}
function CFLocaleCreateLocaleIdentifierFromComponents(allocator,dictionary){return $callSDK0(0xaa71ed61d5fea,void 0,[allocator,dictionary])}
function CFLocaleCreateLocaleIdentifierFromWindowsLocaleCode(allocator,lcid){return $callSDK0(705277373164447,void 0,[allocator,lcid])}
function CFLocaleGetIdentifier(locale){return $callSDK0(0x6a87fd214a72f,void 0,[locale])}
function CFLocaleGetLanguageCharacterDirection(isoLangCode){return $callSDK0(0x3e99844a856c0,void 0,[isoLangCode])}
function CFLocaleGetLanguageLineDirection(isoLangCode){return $callSDK0(0x8815ce13436ac,void 0,[isoLangCode])}
function CFLocaleGetSystem(){return $callSDK0(0x71854b5976a7,void 0,[])}
function CFLocaleGetTypeID(){return $callSDK0(0x809f6bd617426,void 0,[])}
function CFLocaleGetValue(locale,key){return $callSDK0(0x71e13bc78fdf2,void 0,[locale,key])}
function CFLocaleGetWindowsLocaleCodeFromLocaleIdentifier(localeIdentifier){return $callSDK0(0x68ff1926d0a19,void 0,[localeIdentifier])}
function CFMachPortCreateRunLoopSource(allocator,port,order){return $callSDK0(0xdd52bf6ddcfa9,void 0,[allocator,port,order])}
function CFMachPortGetContext(port,context){return $callSDK0(0x95978d0bc02d8,void 0,[port,context])}
function CFMachPortGetInvalidationCallBack(port){return $callSDK0(0x937a8e614d571,void 0,[port])}
function CFMachPortGetPort(port){return $callSDK0(0xe22c782a32637,void 0,[port])}
function CFMachPortGetTypeID(){return $callSDK0(367510062196110,void 0,[])}
function CFMachPortInvalidate(port){return $callSDK0(0x89132b124e77f,void 0,[port])}
function CFMachPortIsValid(port){return $callSDK0(0xbddb58e065dfa,void 0,[port])}
function CFMessagePortCreateRemote(allocator,name){return $callSDK0(0xa35a2b59e96ec,void 0,[allocator,name])}
function CFMessagePortCreateRunLoopSource(allocator,local,order){return $callSDK0(0x95d095583db24,void 0,[allocator,local,order])}
function CFMessagePortGetContext(ms,context){return $callSDK0(0xb6a771598d3e2,void 0,[ms,context])}
function CFMessagePortGetInvalidationCallBack(ms){return $callSDK0(0x52115b05b0c5f,void 0,[ms])}
function CFMessagePortGetName(ms){return $callSDK0(0xd4b4f944215ee,void 0,[ms])}
function CFMessagePortGetTypeID(){return $callSDK0(0xec2acf24cece4,void 0,[])}
function CFMessagePortInvalidate(ms){return $callSDK0(0xd8e1c0247eaba,void 0,[ms])}
function CFMessagePortIsRemote(ms){return $callSDK0(0xf2799e9347845,void 0,[ms])}
function CFMessagePortIsValid(ms){return $callSDK0(0xb7546e2712576,void 0,[ms])}
function CFMessagePortSetDispatchQueue(ms,queue){return $callSDK0(0x5bfb569f82ed9,void 0,[ms,queue])}
function CFMessagePortSetName(ms,newName){return $callSDK0(900241750665641,void 0,[ms,newName])}
function CFNotificationCenterGetDarwinNotifyCenter(){return $callSDK0(0x3a9c34096a345,void 0,[])}
function CFNotificationCenterGetLocalCenter(){return $callSDK0(0x75cdd128c63ca,void 0,[])}
function CFNotificationCenterGetTypeID(){return $callSDK0(0x8b3f7b8ea62ea,void 0,[])}
function CFNotificationCenterPostNotification(center,name,object,userInfo,deliverImmediately){return $callSDK0(741421616355313,void 0,[center,name,object,userInfo,deliverImmediately])}
function CFNotificationCenterPostNotificationWithOptions(center,name,object,userInfo,options){return $callSDK0(68656039935330,void 0,[center,name,object,userInfo,options])}
function CFNotificationCenterRemoveEveryObserver(center,observer){return $callSDK0(0x61aa46b5b8ee,void 0,[center,observer])}
function CFNotificationCenterRemoveObserver(center,observer,name,object){return $callSDK0(0x703920007b63b,void 0,[center,observer,name,object])}
function CFNullGetTypeID(){return $callSDK0(0x865948fbbbfe6,void 0,[])}
function CFNumberCompare(number,otherNumber,context){return $callSDK0(0x9b0b82bb2869,void 0,[number,otherNumber,context])}
function CFNumberCreate(allocator,theType,valuePtr){return $callSDK0(0xaeab02b703fbf,void 0,[allocator,theType,valuePtr])}
function CFNumberFormatterCopyProperty(formatter,key){return $callSDK0(0x6a59bd4ceb3fc,void 0,[formatter,key])}
function CFNumberFormatterCreate(allocator,locale,style){return $callSDK0(818027372311698,void 0,[allocator,locale,style])}
function CFNumberFormatterCreateNumberFromString(allocator,formatter,string,rangep,options){return $callSDK0(0xe79544630b4e1,void 0,[allocator,formatter,string,rangep,options])}
function CFNumberFormatterCreateStringWithNumber(allocator,formatter,number){return $callSDK0(0x6c74c0b44e099,void 0,[allocator,formatter,number])}
function CFNumberFormatterCreateStringWithValue(allocator,formatter,numberType,valuePtr){return $callSDK0(0x74af7d824c954,void 0,[allocator,formatter,numberType,valuePtr])}
function CFNumberFormatterGetDecimalInfoForCurrencyCode(currencyCode,defaultFractionDigits,roundingIncrement){return $callSDK0(0x5ca03c040b57,void 0,[currencyCode,defaultFractionDigits,roundingIncrement])}
function CFNumberFormatterGetFormat(formatter){return $callSDK0(0xe2fa14fdb8c83,void 0,[formatter])}
function CFNumberFormatterGetLocale(formatter){return $callSDK0(0xf3ceb895a9c56,void 0,[formatter])}
function CFNumberFormatterGetStyle(formatter){return $callSDK0(0xf12b34f613a,void 0,[formatter])}
function CFNumberFormatterGetTypeID(){return $callSDK0(704382567365303,void 0,[])}
function CFNumberFormatterGetValueFromString(formatter,string,rangep,numberType,valuePtr){return $callSDK0(887406867037159,void 0,[formatter,string,rangep,numberType,valuePtr])}
function CFNumberFormatterSetFormat(formatter,formatString){return $callSDK0(0xd9ddd13d22dde,void 0,[formatter,formatString])}
function CFNumberFormatterSetProperty(formatter,key,value){return $callSDK0(0xd99aea75fa1a,void 0,[formatter,key,value])}
function CFNumberGetByteSize(number){return $callSDK0(97882974681062,void 0,[number])}
function CFNumberGetType(number){return $callSDK0(0x5c105e75eace6,void 0,[number])}
function CFNumberGetTypeID(){return $callSDK0(0xd5da72d57b17,void 0,[])}
function CFNumberGetValue(number,theType,valuePtr){return $callSDK0(0xf5aee67470236,void 0,[number,theType,valuePtr])}
function CFNumberIsFloatType(number){return $callSDK0(0x6f911cec4fcb8,void 0,[number])}
function CFPlugInAddInstanceForFactory(factoryID){return $callSDK0(0xa0b1369463639,void 0,[factoryID])}
function CFPlugInCreate(allocator,plugInURL){return $callSDK0(0x5fd21f43e0383,void 0,[allocator,plugInURL])}
function CFPlugInFindFactoriesForPlugInType(typeUUID){return $callSDK0(0x4a19ffed2584d,void 0,[typeUUID])}
function CFPlugInFindFactoriesForPlugInTypeInPlugIn(typeUUID,plugIn){return $callSDK0(283380158054395,void 0,[typeUUID,plugIn])}
function CFPlugInGetBundle(plugIn){return $callSDK0(0xb767516c8e32a,void 0,[plugIn])}
function CFPlugInGetTypeID(){return $callSDK0(0x99b4e9c9d68b8,void 0,[])}
function CFPlugInInstanceCreate(allocator,factoryUUID,typeUUID){return $callSDK0(0xb60ad6989c473,void 0,[allocator,factoryUUID,typeUUID])}
function CFPlugInInstanceGetFactoryName(instance){return $callSDK0(867069659080492,void 0,[instance])}
function CFPlugInInstanceGetInstanceData(instance){return $callSDK0(0xf1b69a56188ec,void 0,[instance])}
function CFPlugInInstanceGetInterfaceFunctionTable(instance,interfaceName){return $callSDK0(0x7e6d1e42c41ab,void 0,[instance,interfaceName,null])}
function CFPlugInInstanceGetTypeID(){return $callSDK0(0xe075803ccc671,void 0,[])}
function CFPlugInIsLoadOnDemand(plugIn){return $callSDK0(0x62e200b1b84ad,void 0,[plugIn])}
function CFPlugInRegisterFactoryFunctionByName(factoryUUID,plugIn,functionName){return $callSDK0(947871902669994,void 0,[factoryUUID,plugIn,functionName])}
function CFPlugInRegisterPlugInType(factoryUUID,typeUUID){return $callSDK0(0xb136305fecc80,void 0,[factoryUUID,typeUUID])}
function CFPlugInRemoveInstanceForFactory(factoryID){return $callSDK0(74538156299133,void 0,[factoryID])}
function CFPlugInSetLoadOnDemand(plugIn,flag){return $callSDK0(0xc5b0841552ab1,void 0,[plugIn,flag])}
function CFPlugInUnregisterFactory(factoryUUID){return $callSDK0(921224103715371,void 0,[factoryUUID])}
function CFPlugInUnregisterPlugInType(factoryUUID,typeUUID){return $callSDK0(0xadcf9909c5af5,void 0,[factoryUUID,typeUUID])}
function CFPreferencesAddSuitePreferencesToApp(applicationID,suiteID){return $callSDK0(0x7e29a4fafe7d0,void 0,[applicationID,suiteID])}
function CFPreferencesAppSynchronize(applicationID){return $callSDK0(0xf374d44c751ed,void 0,[applicationID])}
function CFPreferencesAppValueIsForced(key,applicationID){return $callSDK0(0xb154ab38a0264,void 0,[key,applicationID])}
function CFPreferencesCopyAppValue(key,applicationID){return $callSDK0(0xd3fc44bf540f,void 0,[key,applicationID])}
function CFPreferencesCopyKeyList(applicationID,userName,hostName){return $callSDK0(0x8478d61ea00e0,void 0,[applicationID,userName,hostName])}
function CFPreferencesCopyMultiple(keysToFetch,applicationID,userName,hostName){return $callSDK0(545296348993559,void 0,[keysToFetch,applicationID,userName,hostName])}
function CFPreferencesCopyValue(key,applicationID,userName,hostName){return $callSDK0(0x651928ab063f9,void 0,[key,applicationID,userName,hostName])}
function CFPreferencesGetAppBooleanValue(key,applicationID){return $callSDK0(0x913f0b944fe24,void 0,[key,applicationID,null])}
function CFPreferencesGetAppIntegerValue(key,applicationID){return $callSDK0(0x9e2a7593a42b3,void 0,[key,applicationID,null])}
function CFPreferencesRemoveSuitePreferencesFromApp(applicationID,suiteID){return $callSDK0(0x3c0efb55f7468,void 0,[applicationID,suiteID])}
function CFPreferencesSetAppValue(key,value,applicationID){return $callSDK0(0xf072362137e6a,void 0,[key,value,applicationID])}
function CFPreferencesSetMultiple(keysToSet,keysToRemove,applicationID,userName,hostName){return $callSDK0(0x53509c99ec75d,void 0,[keysToSet,keysToRemove,applicationID,userName,hostName])}
function CFPreferencesSetValue(key,value,applicationID,userName,hostName){return $callSDK0(0x8c855b259d88a,void 0,[key,value,applicationID,userName,hostName])}
function CFPreferencesSynchronize(applicationID,userName,hostName){return $callSDK0(0x6510874d66ee,void 0,[applicationID,userName,hostName])}
function CFPropertyListCreateData(allocator,propertyList,format,options){return $callSDK0(0xa473f765f57d2,void 0,[allocator,propertyList,format,options,null])}
function CFPropertyListCreateDeepCopy(allocator,propertyList,mutabilityOption){return $callSDK0(0x768f5fd21a70b,void 0,[allocator,propertyList,mutabilityOption])}
function CFPropertyListCreateWithData(allocator,data,options,format){return $callSDK0(0x7fc1d99a662f1,void 0,[allocator,data,options,format,null])}
function CFPropertyListCreateWithStream(allocator,stream,streamLength,options,format){return $callSDK0(0xd4441084cdcf0,void 0,[allocator,stream,streamLength,options,format,null])}
function CFPropertyListCreateXMLData(allocator,propertyList){return $callSDK0(0x962b46dc2ec4,void 0,[allocator,propertyList])}
function CFPropertyListIsValid(plist,format){return $callSDK0(0x58701f0d5281d,void 0,[plist,format])}
function CFPropertyListWrite(propertyList,stream,format,options){return $callSDK0(0xd417c4098767,void 0,[propertyList,stream,format,options,null])}
function CFRangeMake(loc,len){return $callSDK0(0xd3cb4cb2e9f0,void 0,[loc,len])}
function CFReadStreamClose(stream){return $callSDK0(0x53085a67005c2,void 0,[stream])}
function CFReadStreamCopyDispatchQueue(stream){return $callSDK0(0xf363627a56dff,void 0,[stream])}
function CFReadStreamCopyError(stream){return $callSDK0(953461408130625,void 0,[stream])}
function CFReadStreamCopyProperty(stream,propertyName){return $callSDK0(480605244554616,void 0,[stream,propertyName])}
function CFReadStreamCreateWithBytesNoCopy(alloc,bytes,length,bytesDeallocator){return $callSDK0(0x5a70f86fd9b2a,void 0,[alloc,bytes,length,bytesDeallocator])}
function CFReadStreamCreateWithFile(alloc,fileURL){return $callSDK0(0x719893067f91e,void 0,[alloc,fileURL])}
function CFReadStreamGetBuffer(stream,maxBytesToRead,numBytesRead){return $callSDK0(0x8c393bfb356e8,void 0,[stream,maxBytesToRead,numBytesRead])}
function CFReadStreamGetError(stream){return $callSDK0(0xb87148ef668ad,void 0,[stream])}
function CFReadStreamGetStatus(stream){return $callSDK0(0xcf45a7a4a1b93,void 0,[stream])}
function CFReadStreamGetTypeID(){return $callSDK0(0xc469d2c3e44a2,void 0,[])}
function CFReadStreamHasBytesAvailable(stream){return $callSDK0(0x9a21be74ab1a2,void 0,[stream])}
function CFReadStreamOpen(stream){return $callSDK0(346083870956021,void 0,[stream])}
function CFReadStreamRead(stream,buffer,bufferLength){return $callSDK0(0x465e7e1a0a4d0,void 0,[stream,buffer,bufferLength])}
function CFReadStreamScheduleWithRunLoop(stream,runLoop,runLoopMode){return $callSDK0(0xb89e5ac628517,void 0,[stream,runLoop,runLoopMode])}
function CFReadStreamSetDispatchQueue(stream,q){return $callSDK0(0xefafbb07bd9c8,void 0,[stream,q])}
function CFReadStreamSetProperty(stream,propertyName,propertyValue){return $callSDK0(0xc45b64d357ce1,void 0,[stream,propertyName,propertyValue])}
function CFReadStreamUnscheduleFromRunLoop(stream,runLoop,runLoopMode){return $callSDK0(0xfece173f4d252,void 0,[stream,runLoop,runLoopMode])}
function CFRunLoopAddCommonMode(rl,mode){return $callSDK0(0xcd9157ab15eb5,void 0,[rl,mode])}
function CFRunLoopAddObserver(rl,observer,mode){return $callSDK0(0xb5ebac2051ce1,void 0,[rl,observer,mode])}
function CFRunLoopAddSource(rl,source,mode){return $callSDK0(764543036898763,void 0,[rl,source,mode])}
function CFRunLoopAddTimer(rl,timer,mode){return $callSDK0(0x8f50f844fc079,void 0,[rl,timer,mode])}
function CFRunLoopContainsObserver(rl,observer,mode){return $callSDK0(0xc68412344bddf,void 0,[rl,observer,mode])}
function CFRunLoopContainsSource(rl,source,mode){return $callSDK0(0xea2366f0fe3a6,void 0,[rl,source,mode])}
function CFRunLoopContainsTimer(rl,timer,mode){return $callSDK0(0x9c1ba8bae72c4,void 0,[rl,timer,mode])}
function CFRunLoopCopyAllModes(rl){return $callSDK0(717004470128304,void 0,[rl])}
function CFRunLoopCopyCurrentMode(rl){return $callSDK0(0xe500a64e0cbb8,void 0,[rl])}
function CFRunLoopGetCurrent(){return $callSDK0(0xacf2680c940f8,void 0,[])}
function CFRunLoopGetMain(){return $callSDK0(0x4508d39c71bdf,void 0,[])}
function CFRunLoopGetNextTimerFireDate(rl,mode){return $callSDK0(0x58e543fd9c0af,void 0,[rl,mode])}
function CFRunLoopGetTypeID(){return $callSDK0(0xc2e143eade53d,void 0,[])}
function CFRunLoopIsWaiting(rl){return $callSDK0(0xdeb0cfbe8b8e6,void 0,[rl])}
function CFRunLoopObserverDoesRepeat(observer){return $callSDK0(0x7c2d431e00415,void 0,[observer])}
function CFRunLoopObserverGetActivities(observer){return $callSDK0(0xb8b5ae9634d3d,void 0,[observer])}
function CFRunLoopObserverGetContext(observer,context){return $callSDK0(373330766000726,void 0,[observer,context])}
function CFRunLoopObserverGetOrder(observer){return $callSDK0(0xf5995c8e97799,void 0,[observer])}
function CFRunLoopObserverGetTypeID(){return $callSDK0(0x9b722155d9b1e,void 0,[])}
function CFRunLoopObserverInvalidate(observer){return $callSDK0(0x4cdd4929fec10,void 0,[observer])}
function CFRunLoopObserverIsValid(observer){return $callSDK0(0xb3abebf136e4a,void 0,[observer])}
function CFRunLoopPerformBlock(rl,mode,block){return $callSDK0(0x73f0a14f25606,void 0,[rl,mode,block],[null,null,{"callback":{"out":[]}}])}
function CFRunLoopRemoveObserver(rl,observer,mode){return $callSDK0(0xa3da2e80d7b5,void 0,[rl,observer,mode])}
function CFRunLoopRemoveSource(rl,source,mode){return $callSDK0(1540528239957,void 0,[rl,source,mode])}
function CFRunLoopRemoveTimer(rl,timer,mode){return $callSDK0(682162898980890,void 0,[rl,timer,mode])}
function CFRunLoopRun(){return $callSDK0(0x9ad9ce999d9c1,void 0,[])}
function CFRunLoopRunInMode(mode,seconds,returnAfterSourceHandled){return $callSDK0(644275195382668,void 0,[mode,seconds,returnAfterSourceHandled])}
function CFRunLoopSourceCreate(allocator,order,context){return $callSDK0(0x83d67c3abee64,void 0,[allocator,order,context])}
function CFRunLoopSourceGetContext(source,context){return $callSDK0(0xe04e92f17768d,void 0,[source,context])}
function CFRunLoopSourceGetOrder(source){return $callSDK0(0xb12e57db7dd9,void 0,[source])}
function CFRunLoopSourceGetTypeID(){return $callSDK0(355921955404022,void 0,[])}
function CFRunLoopSourceInvalidate(source){return $callSDK0(0xf1c74e4637d28,void 0,[source])}
function CFRunLoopSourceIsValid(source){return $callSDK0(0x59924065f8860,void 0,[source])}
function CFRunLoopSourceSignal(source){return $callSDK0(0x985039154a323,void 0,[source])}
function CFRunLoopStop(rl){return $callSDK0(0xb6cb22c7c434e,void 0,[rl])}
function CFRunLoopTimerCreateWithHandler(allocator,fireDate,interval,flags,order,block){return $callSDK0(0xdeb45e4a2b145,void 0,[allocator,fireDate,interval,flags,order,block],[null,null,null,null,null,{"callback":{"out":[]}}])}
function CFRunLoopTimerDoesRepeat(timer){return $callSDK0(0xa6815fb8545e7,void 0,[timer])}
function CFRunLoopTimerGetContext(timer,context){return $callSDK0(543854540811965,void 0,[timer,context])}
function CFRunLoopTimerGetInterval(timer){return $callSDK0(0xf70abd1db73e3,void 0,[timer])}
function CFRunLoopTimerGetNextFireDate(timer){return $callSDK0(610088080434047,void 0,[timer])}
function CFRunLoopTimerGetOrder(timer){return $callSDK0(0x403d3d60d45f7,void 0,[timer])}
function CFRunLoopTimerGetTolerance(timer){return $callSDK0(0xfac5e95a9b6e8,void 0,[timer])}
function CFRunLoopTimerGetTypeID(){return $callSDK0(430398701292854,void 0,[])}
function CFRunLoopTimerInvalidate(timer){return $callSDK0(0x9c2eca0c76fe0,void 0,[timer])}
function CFRunLoopTimerIsValid(timer){return $callSDK0(0x51ff9509805cf,void 0,[timer])}
function CFRunLoopTimerSetNextFireDate(timer,fireDate){return $callSDK0(0xa73a8311f1335,void 0,[timer,fireDate])}
function CFRunLoopTimerSetTolerance(timer,tolerance){return $callSDK0(0x8732c3626548,void 0,[timer,tolerance])}
function CFRunLoopWakeUp(rl){return $callSDK0(0x3cee96bcafcec,void 0,[rl])}
function CFSetAddValue(theSet,value){return $callSDK0(0x47a655803bbaa,void 0,[theSet,value])}
function CFSetContainsValue(theSet,value){return $callSDK0(732552610168981,void 0,[theSet,value])}
function CFSetCreate(allocator,numValues,callBacks){return $callSDK0(54892714176732,void 0,[allocator,null,numValues,callBacks])}
function CFSetCreateCopy(allocator,theSet){return $callSDK0(0x84d77da80126c,void 0,[allocator,theSet])}
function CFSetCreateMutable(allocator,capacity,callBacks){return $callSDK0(0x6ed6bac96b110,void 0,[allocator,capacity,callBacks])}
function CFSetCreateMutableCopy(allocator,capacity,theSet){return $callSDK0(0x8f824ea4e90b1,void 0,[allocator,capacity,theSet])}
function CFSetGetCount(theSet){return $callSDK0(0x44e5e75718dea,void 0,[theSet])}
function CFSetGetCountOfValue(theSet,value){return $callSDK0(0xbfaa10fc22c0a,void 0,[theSet,value])}
function CFSetGetTypeID(){return $callSDK0(0xc865477f81a18,void 0,[])}
function CFSetGetValue(theSet,value){return $callSDK0(961205018596658,void 0,[theSet,value])}
function CFSetGetValueIfPresent(theSet,candidate){return $callSDK0(0x3a155c390aa59,void 0,[theSet,candidate,null])}
function CFSetGetValues(theSet){return $callSDK0(0x46aaf530d392c,void 0,[theSet,null])}
function CFSetRemoveAllValues(theSet){return $callSDK0(582198096735400,void 0,[theSet])}
function CFSetRemoveValue(theSet,value){return $callSDK0(0x40248b8eb9792,void 0,[theSet,value])}
function CFSetReplaceValue(theSet,value){return $callSDK0(0xe5680e78fd729,void 0,[theSet,value])}
function CFSetSetValue(theSet,value){return $callSDK0(0xbfe97c53edca8,void 0,[theSet,value])}
function CFShow(obj){return $callSDK0(0x7d1783fcd71c3,void 0,[obj])}
function CFShowStr(str){return $callSDK0(0xa59b1153529ab,void 0,[str])}
function CFSocketConnectToAddress(s,address,timeout){return $callSDK0(0xcd142fa4356d2,void 0,[s,address,timeout])}
function CFSocketCopyAddress(s){return $callSDK0(0x850f9edf8cf06,void 0,[s])}
function CFSocketCopyPeerAddress(s){return $callSDK0(0xb8ae44f82f7bb,void 0,[s])}
function CFSocketCreateRunLoopSource(allocator,s,order){return $callSDK0(0xa33337e124d89,void 0,[allocator,s,order])}
function CFSocketDisableCallBacks(s,callBackTypes){return $callSDK0(0x90bac903aecff,void 0,[s,callBackTypes])}
function CFSocketEnableCallBacks(s,callBackTypes){return $callSDK0(0x69d2d2226fbf2,void 0,[s,callBackTypes])}
function CFSocketGetContext(s,context){return $callSDK0(0x46f6ed37996cc,void 0,[s,context])}
function CFSocketGetDefaultNameRegistryPortNumber(){return $callSDK0(0x6a4d4dacc4909,void 0,[])}
function CFSocketGetNative(s){return $callSDK0(0xf78eaef51b4f9,void 0,[s])}
function CFSocketGetSocketFlags(s){return $callSDK0(0x74d960572e431,void 0,[s])}
function CFSocketGetTypeID(){return $callSDK0(0xf4ce44f320579,void 0,[])}
function CFSocketInvalidate(s){return $callSDK0(0x82d9a079a65d7,void 0,[s])}
function CFSocketIsValid(s){return $callSDK0(0x94d2137762f55,void 0,[s])}
function CFSocketRegisterSocketSignature(nameServerSignature,timeout,name,signature){return $callSDK0(0xf8cf153d4d53c,void 0,[nameServerSignature,timeout,name,signature])}
function CFSocketRegisterValue(nameServerSignature,timeout,name,value){return $callSDK0(0xc02cd0c4f5beb,void 0,[nameServerSignature,timeout,name,value])}
function CFSocketSendData(s,address,data,timeout){return $callSDK0(0x829c70260356,void 0,[s,address,data,timeout])}
function CFSocketSetAddress(s,address){return $callSDK0(0xee73a5a8cdbfa,void 0,[s,address])}
function CFSocketSetDefaultNameRegistryPortNumber(port){return $callSDK0(0x9224eea8bbd27,void 0,[port])}
function CFSocketSetSocketFlags(s,flags){return $callSDK0(0x72c05ba5fc88d,void 0,[s,flags])}
function CFSocketUnregister(nameServerSignature,timeout,name){return $callSDK0(636237161857917,void 0,[nameServerSignature,timeout,name])}
function CFStringAppend(theString,appendedString){return $callSDK0(0x57b2aed77e315,void 0,[theString,appendedString])}
function CFStringAppendCString(theString,cStr,encoding){return $callSDK0(0x480178710841c,void 0,[theString,cStr,encoding])}
function CFStringAppendCharacters(theString,chars,numChars){return $callSDK0(0x9915434327281,void 0,[theString,chars,numChars])}
function CFStringCapitalize(theString,locale){return $callSDK0(0xed98202c22c04,void 0,[theString,locale])}
function CFStringCompare(theString1,theString2,compareOptions){return $callSDK0(0xa0bc355eb6324,void 0,[theString1,theString2,compareOptions])}
function CFStringCompareWithOptions(theString1,theString2,rangeToCompare,compareOptions){return $callSDK0(0x4126ebcd25ae2,void 0,[theString1,theString2,rangeToCompare,compareOptions])}
function CFStringCompareWithOptionsAndLocale(theString1,theString2,rangeToCompare,compareOptions,locale){return $callSDK0(962547832892448,void 0,[theString1,theString2,rangeToCompare,compareOptions,locale])}
function CFStringConvertEncodingToIANACharSetName(encoding){return $callSDK0(0x6c6abf8462a23,void 0,[encoding])}
function CFStringConvertEncodingToNSStringEncoding(encoding){return $callSDK0(0x8987a74a126c1,void 0,[encoding])}
function CFStringConvertEncodingToWindowsCodepage(encoding){return $callSDK0(323455469498444,void 0,[encoding])}
function CFStringConvertIANACharSetNameToEncoding(theString){return $callSDK0(0xe71ba288293bd,void 0,[theString])}
function CFStringConvertNSStringEncodingToEncoding(encoding){return $callSDK0(68580158626639,void 0,[encoding])}
function CFStringConvertWindowsCodepageToEncoding(codepage){return $callSDK0(681864766427901,void 0,[codepage])}
function CFStringCreateArrayBySeparatingStrings(alloc,theString,separatorString){return $callSDK0(0x3a24736944292,void 0,[alloc,theString,separatorString])}
function CFStringCreateArrayWithFindResults(alloc,theString,stringToFind,rangeToSearch,compareOptions){return $callSDK0(0xdd7e822d0faeb,void 0,[alloc,theString,stringToFind,rangeToSearch,compareOptions])}
function CFStringCreateByCombiningStrings(alloc,theArray,separatorString){return $callSDK0(0xbbe9da56868d,void 0,[alloc,theArray,separatorString])}
function CFStringCreateCopy(alloc,theString){return $callSDK0(0x7f6002d0b152c,void 0,[alloc,theString])}
function CFStringCreateExternalRepresentation(alloc,theString,encoding,lossByte){return $callSDK0(0xcd59ef16250ce,void 0,[alloc,theString,encoding,lossByte])}
function CFStringCreateFromExternalRepresentation(alloc,data,encoding){return $callSDK0(0xe97ec96f32761,void 0,[alloc,data,encoding])}
function CFStringCreateMutable(alloc,maxLength){return $callSDK0(0x45f84a34a2429,void 0,[alloc,maxLength])}
function CFStringCreateMutableCopy(alloc,maxLength,theString){return $callSDK0(0x5e5a375713f74,void 0,[alloc,maxLength,theString])}
function CFStringCreateMutableWithExternalCharactersNoCopy(alloc,chars,numChars,capacity,externalCharactersAllocator){return $callSDK0(0xd17b0017565c9,void 0,[alloc,chars,numChars,capacity,externalCharactersAllocator])}
function CFStringCreateWithBytes(alloc,bytes,numBytes,encoding,isExternalRepresentation){return $callSDK0(0xaeddaf1d70c,void 0,[alloc,bytes,numBytes,encoding,isExternalRepresentation])}
function CFStringCreateWithBytesNoCopy(alloc,bytes,numBytes,encoding,isExternalRepresentation,contentsDeallocator){return $callSDK0(0xcf30fdf345f67,void 0,[alloc,bytes,numBytes,encoding,isExternalRepresentation,contentsDeallocator])}
function CFStringCreateWithCString(alloc,cStr,encoding){return $callSDK0(0x5d053d5607858,void 0,[alloc,cStr,encoding])}
function CFStringCreateWithCStringNoCopy(alloc,cStr,encoding,contentsDeallocator){return $callSDK0(0x82f434d3db816,void 0,[alloc,cStr,encoding,contentsDeallocator])}
function CFStringCreateWithCharacters(alloc,chars,numChars){return $callSDK0(599208329123607,void 0,[alloc,chars,numChars])}
function CFStringCreateWithCharactersNoCopy(alloc,chars,numChars,contentsDeallocator){return $callSDK0(0x54372b247c9c8,void 0,[alloc,chars,numChars,contentsDeallocator])}
function CFStringCreateWithFileSystemRepresentation(alloc,buffer){return $callSDK0(0xf2c25ecdc9719,void 0,[alloc,buffer])}
function CFStringCreateWithSubstring(alloc,str,range){return $callSDK0(0x9349fb536fb2d,void 0,[alloc,str,range])}
function CFStringDelete(theString,range){return $callSDK0(0xb42f9e923d65,void 0,[theString,range])}
function CFStringFind(theString,stringToFind,compareOptions){return $callSDK0(0x9e3c8c7e608e6,void 0,[theString,stringToFind,compareOptions])}
function CFStringFindAndReplace(theString,stringToFind,replacementString,rangeToSearch,compareOptions){return $callSDK0(0xdd3ffe503d76a,void 0,[theString,stringToFind,replacementString,rangeToSearch,compareOptions])}
function CFStringFindCharacterFromSet(theString,theSet,rangeToSearch,searchOptions,result){return $callSDK0(472455214464053,void 0,[theString,theSet,rangeToSearch,searchOptions,result])}
function CFStringFindWithOptions(theString,stringToFind,rangeToSearch,searchOptions,result){return $callSDK0(0xe386903938dc6,void 0,[theString,stringToFind,rangeToSearch,searchOptions,result])}
function CFStringFindWithOptionsAndLocale(theString,stringToFind,rangeToSearch,searchOptions,locale,result){return $callSDK0(0xc15707c136ca8,void 0,[theString,stringToFind,rangeToSearch,searchOptions,locale,result])}
function CFStringFold(theString,theFlags,theLocale){return $callSDK0(405202484489728,void 0,[theString,theFlags,theLocale])}
function CFStringGetBytes(theString,range,encoding,lossByte,isExternalRepresentation,buffer,maxBufLen,usedBufLen){return $callSDK0(804090801810092,void 0,[theString,range,encoding,lossByte,isExternalRepresentation,buffer,maxBufLen,usedBufLen])}
function CFStringGetCString(theString,buffer,bufferSize,encoding){return $callSDK0(550202040727737,void 0,[theString,buffer,bufferSize,encoding])}
function CFStringGetCStringPtr(theString,encoding){return $callSDK0(0x48a5ccf2f086e,void 0,[theString,encoding])}
function CFStringGetCharacterAtIndex(theString,idx){return $callSDK0(506418911110140,void 0,[theString,idx])}
function CFStringGetCharacterFromInlineBuffer(buf,idx){return $callSDK0(0xc447077284249,void 0,[buf,idx])}
function CFStringGetCharacters(theString,range,buffer){return $callSDK0(0x9fd2b6687e350,void 0,[theString,range,buffer])}
function CFStringGetCharactersPtr(theString){return $callSDK0(0x7e72458b4b0b7,void 0,[theString])}
function CFStringGetDoubleValue(str){return $callSDK0(0xaaaae6edc437f,void 0,[str])}
function CFStringGetFastestEncoding(theString){return $callSDK0(0x56cda55d13cfb,void 0,[theString])}
function CFStringGetFileSystemRepresentation(string,buffer,maxBufLen){return $callSDK0(0x39b5570baf47e,void 0,[string,buffer,maxBufLen])}
function CFStringGetHyphenationLocationBeforeIndex(string,location,limitRange,options,locale,character){return $callSDK0(0x890b8dbe7d6bd,void 0,[string,location,limitRange,options,locale,character])}
function CFStringGetIntValue(str){return $callSDK0(0xcdbaa69d9064f,void 0,[str])}
function CFStringGetLength(theString){return $callSDK0(0x968f8341445cf,void 0,[theString])}
function CFStringGetLineBounds(theString,range,lineBeginIndex,lineEndIndex,contentsEndIndex){return $callSDK0(0xa0e5d97ccc6bc,void 0,[theString,range,lineBeginIndex,lineEndIndex,contentsEndIndex])}
function CFStringGetListOfAvailableEncodings(){return $callSDK0(0x96f0b0a27dc38,void 0,[])}
function CFStringGetLongCharacterForSurrogatePair(surrogateHigh,surrogateLow){return $callSDK0(0x8a0b11af959d7,void 0,[surrogateHigh,surrogateLow])}
function CFStringGetMaximumSizeForEncoding(length,encoding){return $callSDK0(0x790db61023e21,void 0,[length,encoding])}
function CFStringGetMaximumSizeOfFileSystemRepresentation(string){return $callSDK0(0xe5ca9010d3190,void 0,[string])}
function CFStringGetMostCompatibleMacStringEncoding(encoding){return $callSDK0(96918801224542,void 0,[encoding])}
function CFStringGetNameOfEncoding(encoding){return $callSDK0(480978347832043,void 0,[encoding])}
function CFStringGetParagraphBounds(string,range,parBeginIndex,parEndIndex,contentsEndIndex){return $callSDK0(551359674854075,void 0,[string,range,parBeginIndex,parEndIndex,contentsEndIndex])}
function CFStringGetPascalStringPtr(theString,encoding){return $callSDK0(2553334111242e3,void 0,[theString,encoding])}
function CFStringGetRangeOfComposedCharactersAtIndex(theString,theIndex){return $callSDK0(498160394330679,void 0,[theString,theIndex])}
function CFStringGetSmallestEncoding(theString){return $callSDK0(0x5e66a370786e1,void 0,[theString])}
function CFStringGetSurrogatePairForLongCharacter(character,surrogates){return $callSDK0(0xf57e0d99e4a1e,void 0,[character,surrogates])}
function CFStringGetSystemEncoding(){return $callSDK0(0x522331b65e1ac,void 0,[])}
function CFStringGetTypeID(){return $callSDK0(0x8e6df6a6b40b1,void 0,[])}
function CFStringHasPrefix(theString,prefix){return $callSDK0(0xab41f46c9b759,void 0,[theString,prefix])}
function CFStringHasSuffix(theString,suffix){return $callSDK0(0x58d6e14da8d45,void 0,[theString,suffix])}
function CFStringInitInlineBuffer(str,buf,range){return $callSDK0(0xcc1cd1e9ace9f,void 0,[str,buf,range])}
function CFStringInsert(str,idx,insertedStr){return $callSDK0(351974865882166,void 0,[str,idx,insertedStr])}
function CFStringIsEncodingAvailable(encoding){return $callSDK0(810271352172156,void 0,[encoding])}
function CFStringIsHyphenationAvailableForLocale(locale){return $callSDK0(638417577305535,void 0,[locale])}
function CFStringIsSurrogateHighCharacter(character){return $callSDK0(537255404691207,void 0,[character])}
function CFStringIsSurrogateLowCharacter(character){return $callSDK0(0x9bea505b172a6,void 0,[character])}
function CFStringLowercase(theString,locale){return $callSDK0(0x939c7b02573fe,void 0,[theString,locale])}
function CFStringNormalize(theString,theForm){return $callSDK0(762416424234212,void 0,[theString,theForm])}
function CFStringPad(theString,padString,length,indexIntoPad){return $callSDK0(854083807304394,void 0,[theString,padString,length,indexIntoPad])}
function CFStringReplace(theString,range,replacement){return $callSDK0(0xfdfb64399b66b,void 0,[theString,range,replacement])}
function CFStringReplaceAll(theString,replacement){return $callSDK0(0xc96a1657d7c14,void 0,[theString,replacement])}
function CFStringSetExternalCharactersNoCopy(theString,chars,length,capacity){return $callSDK0(0x8b9bc6ff82ec0,void 0,[theString,chars,length,capacity])}
function CFStringTokenizerAdvanceToNextToken(tokenizer){return $callSDK0(503639181770822,void 0,[tokenizer])}
function CFStringTokenizerCopyBestStringLanguage(string,range){return $callSDK0(0xbf8334c9d5df9,void 0,[string,range])}
function CFStringTokenizerCopyCurrentTokenAttribute(tokenizer,attribute){return $callSDK0(0x9b4a0f933c1c,void 0,[tokenizer,attribute])}
function CFStringTokenizerCreate(alloc,string,range,options,locale){return $callSDK0(0x91ebbee01b059,void 0,[alloc,string,range,options,locale])}
function CFStringTokenizerGetCurrentSubTokens(tokenizer,ranges,maxRangeLength,derivedSubTokens){return $callSDK0(0x9f2c1d3cf8e38,void 0,[tokenizer,ranges,maxRangeLength,derivedSubTokens])}
function CFStringTokenizerGetCurrentTokenRange(tokenizer){return $callSDK0(0x5a2546acf6357,void 0,[tokenizer])}
function CFStringTokenizerGetTypeID(){return $callSDK0(390951032876257,void 0,[])}
function CFStringTokenizerGoToTokenAtIndex(tokenizer,index){return $callSDK0(0x6da5a2e578032,void 0,[tokenizer,index])}
function CFStringTokenizerSetString(tokenizer,string,range){return $callSDK0(0x5e28113c79719,void 0,[tokenizer,string,range])}
function CFStringTransform(string,range,transform,reverse){return $callSDK0(0xe5f65600e4f54,void 0,[string,range,transform,reverse])}
function CFStringTrim(theString,trimString){return $callSDK0(0x5e448ad37d330,void 0,[theString,trimString])}
function CFStringTrimWhitespace(theString){return $callSDK0(0xb71a97be585ec,void 0,[theString])}
function CFStringUppercase(theString,locale){return $callSDK0(0x58155869c7621,void 0,[theString,locale])}
function CFSwapInt16(arg){return $callSDK0(0x4b9157a640c6b,void 0,[arg])}
function CFSwapInt16BigToHost(arg){return $callSDK0(0x3951b89b8e62b,void 0,[arg])}
function CFSwapInt16HostToBig(arg){return $callSDK0(0x926ab6638ee8,void 0,[arg])}
function CFSwapInt16HostToLittle(arg){return $callSDK0(938697361629437,void 0,[arg])}
function CFSwapInt16LittleToHost(arg){return $callSDK0(0x43157f2ede31c,void 0,[arg])}
function CFSwapInt32(arg){return $callSDK0(0xc569c1108e6cf,void 0,[arg])}
function CFSwapInt32BigToHost(arg){return $callSDK0(0xfa3876a08399a,void 0,[arg])}
function CFSwapInt32HostToBig(arg){return $callSDK0(0x57f2ca4eae372,void 0,[arg])}
function CFSwapInt32HostToLittle(arg){return $callSDK0(0x7fa45b8a92356,void 0,[arg])}
function CFSwapInt32LittleToHost(arg){return $callSDK0(0x925f762152c76,void 0,[arg])}
function CFSwapInt64(arg){return $callSDK0(0x9fd8a35554b34,void 0,[arg])}
function CFSwapInt64BigToHost(arg){return $callSDK0(0x672dcfa35dde8,void 0,[arg])}
function CFSwapInt64HostToBig(arg){return $callSDK0(0x59d9af1dd0fad,void 0,[arg])}
function CFSwapInt64HostToLittle(arg){return $callSDK0(646888692685736,void 0,[arg])}
function CFSwapInt64LittleToHost(arg){return $callSDK0(0x8ddc76b7fd645,void 0,[arg])}
function CFTimeZoneCopyAbbreviation(tz,at){return $callSDK0(0x5d837340f3646,void 0,[tz,at])}
function CFTimeZoneCopyAbbreviationDictionary(){return $callSDK0(0xaef64826e0fb7,void 0,[])}
function CFTimeZoneCopyDefault(){return $callSDK0(0xc315accd15a28,void 0,[])}
function CFTimeZoneCopyKnownNames(){return $callSDK0(0xdf22d37714c03,void 0,[])}
function CFTimeZoneCopyLocalizedName(tz,style,locale){return $callSDK0(0xb4224e7f0e7ea,void 0,[tz,style,locale])}
function CFTimeZoneCopySystem(){return $callSDK0(770786787082532,void 0,[])}
function CFTimeZoneCreate(allocator,name,data){return $callSDK0(0xee4cbb102611a,void 0,[allocator,name,data])}
function CFTimeZoneCreateWithName(allocator,name,tryAbbrev){return $callSDK0(0x54e5c01e4868d,void 0,[allocator,name,tryAbbrev])}
function CFTimeZoneCreateWithTimeIntervalFromGMT(allocator,ti){return $callSDK0(0xeeb5ac39494d1,void 0,[allocator,ti])}
function CFTimeZoneGetData(tz){return $callSDK0(0x43c733179d681,void 0,[tz])}
function CFTimeZoneGetDaylightSavingTimeOffset(tz,at){return $callSDK0(0x7755f4d447b27,void 0,[tz,at])}
function CFTimeZoneGetName(tz){return $callSDK0(0xf2d7a4b3336da,void 0,[tz])}
function CFTimeZoneGetNextDaylightSavingTimeTransition(tz,at){return $callSDK0(0x45dc0fd7729a1,void 0,[tz,at])}
function CFTimeZoneGetSecondsFromGMT(tz,at){return $callSDK0(0xbf82efd85e0ff,void 0,[tz,at])}
function CFTimeZoneGetTypeID(){return $callSDK0(0xff69aa85f8da7,void 0,[])}
function CFTimeZoneIsDaylightSavingTime(tz,at){return $callSDK0(477629288417505,void 0,[tz,at])}
function CFTimeZoneResetSystem(){return $callSDK0(0x6bf8037026ee7,void 0,[])}
function CFTimeZoneSetAbbreviationDictionary(dict){return $callSDK0(0x6c1561c752c0b,void 0,[dict])}
function CFTimeZoneSetDefault(tz){return $callSDK0(41049004673581,void 0,[tz])}
function CFTreeAppendChild(tree,newChild){return $callSDK0(0xc94a78292d706,void 0,[tree,newChild])}
function CFTreeCreate(allocator,context){return $callSDK0(0x42ad86ea07c7d,void 0,[allocator,context])}
function CFTreeFindRoot(tree){return $callSDK0(0x56dd3508aef09,void 0,[tree])}
function CFTreeGetChildAtIndex(tree,idx){return $callSDK0(0x666bacac6faa,void 0,[tree,idx])}
function CFTreeGetChildCount(tree){return $callSDK0(0xdb791d61aa4bd,void 0,[tree])}
function CFTreeGetContext(tree,context){return $callSDK0(831384802750757,void 0,[tree,context])}
function CFTreeGetFirstChild(tree){return $callSDK0(0xb4be85181e209,void 0,[tree])}
function CFTreeGetNextSibling(tree){return $callSDK0(0xc7905bd7365db,void 0,[tree])}
function CFTreeGetParent(tree){return $callSDK0(0x8e6d4036dd60a,void 0,[tree])}
function CFTreeGetTypeID(){return $callSDK0(0xfca987f9c886d,void 0,[])}
function CFTreeInsertSibling(tree,newSibling){return $callSDK0(0x7698565f8f390,void 0,[tree,newSibling])}
function CFTreePrependChild(tree,newChild){return $callSDK0(0x85c9d4995056e,void 0,[tree,newChild])}
function CFTreeRemove(tree){return $callSDK0(0xeb33804c7726d,void 0,[tree])}
function CFTreeRemoveAllChildren(tree){return $callSDK0(0x81395166f8c9e,void 0,[tree])}
function CFTreeSetContext(tree,context){return $callSDK0(0x503844429dafe,void 0,[tree,context])}
function CFURLCanBeDecomposed(anURL){return $callSDK0(0xdfe85a3fc163c,void 0,[anURL])}
function CFURLClearResourcePropertyCache(url){return $callSDK0(0x665f0f2cae5cb,void 0,[url])}
function CFURLClearResourcePropertyCacheForKey(url,key){return $callSDK0(0xe3b38dc09d28e,void 0,[url,key])}
function CFURLCopyAbsoluteURL(relativeURL){return $callSDK0(0xaebc6e7b274a5,void 0,[relativeURL])}
function CFURLCopyFileSystemPath(anURL,pathStyle){return $callSDK0(379342186818427,void 0,[anURL,pathStyle])}
function CFURLCopyFragment(anURL,charactersToLeaveEscaped){return $callSDK0(0xe6a505683dfe8,void 0,[anURL,charactersToLeaveEscaped])}
function CFURLCopyHostName(anURL){return $callSDK0(0xb34b2a15ba682,void 0,[anURL])}
function CFURLCopyLastPathComponent(url){return $callSDK0(0xbb3256d64ac6b,void 0,[url])}
function CFURLCopyNetLocation(anURL){return $callSDK0(0x5fe3679bc6bef,void 0,[anURL])}
function CFURLCopyParameterString(anURL,charactersToLeaveEscaped){return $callSDK0(0x756c28ef656af,void 0,[anURL,charactersToLeaveEscaped])}
function CFURLCopyPassword(anURL){return $callSDK0(0xebdbc361aed04,void 0,[anURL])}
function CFURLCopyPath(anURL){return $callSDK0(50438927469459,void 0,[anURL])}
function CFURLCopyPathExtension(url){return $callSDK0(0xe51e81b92c439,void 0,[url])}
function CFURLCopyQueryString(anURL,charactersToLeaveEscaped){return $callSDK0(0xd0ac03858cda5,void 0,[anURL,charactersToLeaveEscaped])}
function CFURLCopyResourcePropertiesForKeys(url,keys){return $callSDK0(0xb3351da8cd46c,void 0,[url,keys,null])}
function CFURLCopyResourcePropertyForKey(url,key,propertyValueTypeRefPtr){return $callSDK0(0xac111bc85ac01,void 0,[url,key,propertyValueTypeRefPtr,null])}
function CFURLCopyResourceSpecifier(anURL){return $callSDK0(0xbbaa7999a0801,void 0,[anURL])}
function CFURLCopyScheme(anURL){return $callSDK0(0xdb04149d5a417,void 0,[anURL])}
function CFURLCopyStrictPath(anURL){return $callSDK0(0x936e8cd02e871,void 0,[anURL,null])}
function CFURLCopyUserName(anURL){return $callSDK0(557235801449089,void 0,[anURL])}
function CFURLCreateAbsoluteURLWithBytes(alloc,relativeURLBytes,length,encoding,baseURL,useCompatibilityMode){return $callSDK0(0x7d2bac41d9f89,void 0,[alloc,relativeURLBytes,length,encoding,baseURL,useCompatibilityMode])}
function CFURLCreateBookmarkData(allocator,url,options,resourcePropertiesToInclude,relativeToURL){return $callSDK0(910138594890901,void 0,[allocator,url,options,resourcePropertiesToInclude,relativeToURL,null])}
function CFURLCreateBookmarkDataFromFile(allocator,fileURL){return $callSDK0(0x61df94d95637f,void 0,[allocator,fileURL,null])}
function CFURLCreateByResolvingBookmarkData(allocator,bookmark,options,relativeToURL,resourcePropertiesToInclude){return $callSDK0(0xfba006dbad8d2,void 0,[allocator,bookmark,options,relativeToURL,resourcePropertiesToInclude,null,null])}
function CFURLCreateCopyAppendingPathComponent(allocator,url,pathComponent,isDirectory){return $callSDK0(643340806706062,void 0,[allocator,url,pathComponent,isDirectory])}
function CFURLCreateCopyAppendingPathExtension(allocator,url,extension){return $callSDK0(0xb553e88fd35d7,void 0,[allocator,url,extension])}
function CFURLCreateCopyDeletingLastPathComponent(allocator,url){return $callSDK0(0xe8e6cd78a65ab,void 0,[allocator,url])}
function CFURLCreateCopyDeletingPathExtension(allocator,url){return $callSDK0(0x4805ec6443a4e,void 0,[allocator,url])}
function CFURLCreateData(allocator,url,encoding,escapeWhitespace){return $callSDK0(285860137961970,void 0,[allocator,url,encoding,escapeWhitespace])}
function CFURLCreateFilePathURL(allocator,url){return $callSDK0(0x68b5223d94f89,void 0,[allocator,url,null])}
function CFURLCreateFileReferenceURL(allocator,url){return $callSDK0(471280910759921,void 0,[allocator,url,null])}
function CFURLCreateFromFileSystemRepresentation(allocator,buffer,bufLen,isDirectory){return $callSDK0(698741201388304,void 0,[allocator,buffer,bufLen,isDirectory])}
function CFURLCreateFromFileSystemRepresentationRelativeToBase(allocator,buffer,bufLen,isDirectory,baseURL){return $callSDK0(350829456427846,void 0,[allocator,buffer,bufLen,isDirectory,baseURL])}
function CFURLCreateResourcePropertiesForKeysFromBookmarkData(allocator,resourcePropertiesToReturn,bookmark){return $callSDK0(0x72b44441dc3d3,void 0,[allocator,resourcePropertiesToReturn,bookmark])}
function CFURLCreateResourcePropertyForKeyFromBookmarkData(allocator,resourcePropertyKey,bookmark){return $callSDK0(0xe70db49c6131c,void 0,[allocator,resourcePropertyKey,bookmark])}
function CFURLCreateStringByAddingPercentEscapes(allocator,originalString,charactersToLeaveUnescaped,legalURLCharactersToBeEscaped,encoding){return $callSDK0(0x883817bc83f2b,void 0,[allocator,originalString,charactersToLeaveUnescaped,legalURLCharactersToBeEscaped,encoding])}
function CFURLCreateStringByReplacingPercentEscapes(allocator,originalString,charactersToLeaveEscaped){return $callSDK0(727382610040990,void 0,[allocator,originalString,charactersToLeaveEscaped])}
function CFURLCreateStringByReplacingPercentEscapesUsingEncoding(allocator,origString,charsToLeaveEscaped,encoding){return $callSDK0(0x94e03e292611f,void 0,[allocator,origString,charsToLeaveEscaped,encoding])}
function CFURLCreateWithBytes(allocator,URLBytes,length,encoding,baseURL){return $callSDK0(562526003715684,void 0,[allocator,URLBytes,length,encoding,baseURL])}
function CFURLCreateWithFileSystemPath(allocator,filePath,pathStyle,isDirectory){return $callSDK0(0x6cce3363fca0e,void 0,[allocator,filePath,pathStyle,isDirectory])}
function CFURLCreateWithFileSystemPathRelativeToBase(allocator,filePath,pathStyle,isDirectory,baseURL){return $callSDK0(300303293147748,void 0,[allocator,filePath,pathStyle,isDirectory,baseURL])}
function CFURLCreateWithString(allocator,URLString,baseURL){return $callSDK0(0xaee9c79a8fcbd,void 0,[allocator,URLString,baseURL])}
function CFURLEnumeratorCreateForDirectoryURL(alloc,directoryURL,option,propertyKeys){return $callSDK0(0xd6275f01137c,void 0,[alloc,directoryURL,option,propertyKeys])}
function CFURLEnumeratorCreateForMountedVolumes(alloc,option,propertyKeys){return $callSDK0(0x4b1bb3408ca21,void 0,[alloc,option,propertyKeys])}
function CFURLEnumeratorGetDescendentLevel(enumerator){return $callSDK0(0x8cc1cf0902e7f,void 0,[enumerator])}
function CFURLEnumeratorGetTypeID(){return $callSDK0(0xe762c27a927d7,void 0,[])}
function CFURLEnumeratorSkipDescendents(enumerator){return $callSDK0(0xc01b94e71b2cd,void 0,[enumerator])}
function CFURLGetBaseURL(anURL){return $callSDK0(0x57b30ab25ea23,void 0,[anURL])}
function CFURLGetByteRangeForComponent(url,component,rangeIncludingSeparators){return $callSDK0(547993259276772,void 0,[url,component,rangeIncludingSeparators])}
function CFURLGetBytes(url,buffer,bufferLength){return $callSDK0(0xf859a88fce570,void 0,[url,buffer,bufferLength])}
function CFURLGetFileSystemRepresentation(url,resolveAgainstBase,buffer,maxBufLen){return $callSDK0(0xe7f3c80d1e3ba,void 0,[url,resolveAgainstBase,buffer,maxBufLen])}
function CFURLGetPortNumber(anURL){return $callSDK0(0xf35c4b4ee3fa5,void 0,[anURL])}
function CFURLGetString(anURL){return $callSDK0(0xaddf0da01d714,void 0,[anURL])}
function CFURLGetTypeID(){return $callSDK0(0xe5e55c31be476,void 0,[])}
function CFURLHasDirectoryPath(anURL){return $callSDK0(0xd216dd473eb2d,void 0,[anURL])}
function CFURLIsFileReferenceURL(url){return $callSDK0(0xee5242646d50e,void 0,[url])}
function CFURLResourceIsReachable(url){return $callSDK0(0xcd27f75fbb80a,void 0,[url,null])}
function CFURLSetResourcePropertiesForKeys(url,keyedPropertyValues){return $callSDK0(0xfcf8c360cc3,void 0,[url,keyedPropertyValues,null])}
function CFURLSetResourcePropertyForKey(url,key,propertyValue){return $callSDK0(0xef1c3715447e4,void 0,[url,key,propertyValue,null])}
function CFURLSetTemporaryResourcePropertyForKey(url,key,propertyValue){return $callSDK0(0xcda27a005e971,void 0,[url,key,propertyValue])}
function CFURLStartAccessingSecurityScopedResource(url){return $callSDK0(0x44bd4731c6b10,void 0,[url])}
function CFURLStopAccessingSecurityScopedResource(url){return $callSDK0(0x92bd613d39bd8,void 0,[url])}
function CFURLWriteBookmarkDataToFile(bookmarkRef,fileURL,options){return $callSDK0(722227991660779,void 0,[bookmarkRef,fileURL,options,null])}
function CFUUIDCreate(alloc){return $callSDK0(0xcb1e15389ec1e,void 0,[alloc])}
function CFUUIDCreateFromString(alloc,uuidStr){return $callSDK0(0x7abb685ef145d,void 0,[alloc,uuidStr])}
function CFUUIDCreateFromUUIDBytes(alloc,bytes){return $callSDK0(0x77a11d933a67a,void 0,[alloc,bytes])}
function CFUUIDCreateString(alloc,uuid){return $callSDK0(0xa0ced29e9b92e,void 0,[alloc,uuid])}
function CFUUIDCreateWithBytes(alloc,byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15){return $callSDK0(0x9a50ee8009f80,void 0,[alloc,byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15])}
function CFUUIDGetConstantUUIDWithBytes(alloc,byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15){return $callSDK0(0x944de98eac169,void 0,[alloc,byte0,byte1,byte2,byte3,byte4,byte5,byte6,byte7,byte8,byte9,byte10,byte11,byte12,byte13,byte14,byte15])}
function CFUUIDGetTypeID(){return $callSDK0(0x3ef6a94801763,void 0,[])}
function CFUUIDGetUUIDBytes(uuid){return $callSDK0(0xfb1b0a1401242,void 0,[uuid])}
function CFWriteStreamCanAcceptBytes(stream){return $callSDK0(0xa25bbb911f0cb,void 0,[stream])}
function CFWriteStreamClose(stream){return $callSDK0(0xdebfa739a7059,void 0,[stream])}
function CFWriteStreamCopyDispatchQueue(stream){return $callSDK0(0xfa897739308c6,void 0,[stream])}
function CFWriteStreamCopyError(stream){return $callSDK0(0xdb3cef801a1db,void 0,[stream])}
function CFWriteStreamCopyProperty(stream,propertyName){return $callSDK0(0xdffdb06e4e3be,void 0,[stream,propertyName])}
function CFWriteStreamCreateWithAllocatedBuffers(alloc,bufferAllocator){return $callSDK0(0xf4ea3482f24e1,void 0,[alloc,bufferAllocator])}
function CFWriteStreamCreateWithBuffer(alloc,buffer,bufferCapacity){return $callSDK0(0x735bc0a320ddb,void 0,[alloc,buffer,bufferCapacity])}
function CFWriteStreamCreateWithFile(alloc,fileURL){return $callSDK0(0xcae1a992319f2,void 0,[alloc,fileURL])}
function CFWriteStreamGetError(stream){return $callSDK0(0xbc3dfc4c9d7d0,void 0,[stream])}
function CFWriteStreamGetStatus(stream){return $callSDK0(0x71f83031d416d,void 0,[stream])}
function CFWriteStreamGetTypeID(){return $callSDK0(0xce4db73790778,void 0,[])}
function CFWriteStreamOpen(stream){return $callSDK0(0xde0331e74c90,void 0,[stream])}
function CFWriteStreamScheduleWithRunLoop(stream,runLoop,runLoopMode){return $callSDK0(0x67d9cac6d71ab,void 0,[stream,runLoop,runLoopMode])}
function CFWriteStreamSetDispatchQueue(stream,q){return $callSDK0(0xdd9f1e80c2820,void 0,[stream,q])}
function CFWriteStreamSetProperty(stream,propertyName,propertyValue){return $callSDK0(0xdef622806b952,void 0,[stream,propertyName,propertyValue])}
function CFWriteStreamUnscheduleFromRunLoop(stream,runLoop,runLoopMode){return $callSDK0(0xdaf9d6333d511,void 0,[stream,runLoop,runLoopMode])}
function CFWriteStreamWrite(stream,buffer,bufferLength){return $callSDK0(0x446df8495ae6c,void 0,[stream,buffer,bufferLength])}
const CFByteOrderBigEndian=$callSDK0(0x939ebba8c15e8,void 0,[]);
const CFByteOrderLittleEndian=$callSDK0(0x45907bd64b7d5,void 0,[]);
const CFByteOrderUnknown=$callSDK0(551589210204814,void 0,[]);
const kCFBundleExecutableArchitectureARM64=$callSDK0(0x5fbccc0f7406e,void 0,[]);
const kCFBundleExecutableArchitectureI386=$callSDK0(0x919c7aad40fad,void 0,[]);
const kCFBundleExecutableArchitecturePPC64=$callSDK0(0x909edbaa0e91,void 0,[]);
const kCFBundleExecutableArchitecturePPC=$callSDK0(0xeaee3863b92e9,void 0,[]);
const kCFBundleExecutableArchitectureX86_64=$callSDK0(0xad0193599ca1d,void 0,[]);
const kCFCalendarComponentsWrap=$callSDK0(0xf1d233727a031,void 0,[]);
const kCFFileDescriptorReadCallBack=$callSDK0(0x90fcfd3c1ef6d,void 0,[]);
const kCFFileDescriptorWriteCallBack=$callSDK0(560482868573236,void 0,[]);
const kCFMessagePortBecameInvalidError=$callSDK0(22430355454185,void 0,[]);
const kCFMessagePortIsInvalid=$callSDK0(0xc448c85cec83a,void 0,[]);
const kCFMessagePortReceiveTimeout=$callSDK0(0x6d8cc72511f1e,void 0,[]);
const kCFMessagePortSendTimeout=$callSDK0(908245431236220,void 0,[]);
const kCFMessagePortSuccess=$callSDK0(989708723739853,void 0,[]);
const kCFMessagePortTransportError=$callSDK0(0x941a463bedd5c,void 0,[]);
const kCFNotificationDeliverImmediately=$callSDK0(0x5528b322ce881,void 0,[]);
const kCFNotificationPostToAllSessions=$callSDK0(0xe716b7faff36a,void 0,[]);
const kCFPropertyListReadCorruptError=$callSDK0(0x919852f7497a2,void 0,[]);
const kCFPropertyListReadStreamError=$callSDK0(0x7ad0902e7e25c,void 0,[]);
const kCFPropertyListReadUnknownVersionError=$callSDK0(310151540889878,void 0,[]);
const kCFPropertyListWriteStreamError=$callSDK0(0x89342cd8f3018,void 0,[]);
const kCFSocketAutomaticallyReenableAcceptCallBack=$callSDK0(0xe8669e9f672a1,void 0,[]);
const kCFSocketAutomaticallyReenableDataCallBack=$callSDK0(0x74d77e122cb85,void 0,[]);
const kCFSocketAutomaticallyReenableReadCallBack=$callSDK0(523813159602619,void 0,[]);
const kCFSocketAutomaticallyReenableWriteCallBack=$callSDK0(0x5b52c869e2893,void 0,[]);
const kCFSocketCloseOnInvalidate=$callSDK0(0x6c26dcfbba29f,void 0,[]);
const kCFSocketLeaveErrors=$callSDK0(0xc041b106bc8f8,void 0,[]);
const kCFStringTokenizerAttributeLanguage=$callSDK0(0xecea44d683b1b,void 0,[]);
const kCFStringTokenizerAttributeLatinTranscription=$callSDK0(0x7ffb92129ad0a,void 0,[]);
const kCFStringTokenizerUnitLineBreak=$callSDK0(0x8587889a029d6,void 0,[]);
const kCFStringTokenizerUnitParagraph=$callSDK0(0xa6d7872d63102,void 0,[]);
const kCFStringTokenizerUnitSentence=$callSDK0(0x8d6ea1961f46e,void 0,[]);
const kCFStringTokenizerUnitWord=$callSDK0(0xcf2663110df4f,void 0,[]);
const kCFStringTokenizerUnitWordBoundary=$callSDK0(0x59ebb30a86e26,void 0,[]);
const kCFAbsoluteTimeIntervalSince1904=$callSDK0(0x9475f98c41885,void 0,[]);
const kCFAbsoluteTimeIntervalSince1970=$callSDK0(0xc5d7c36c5bd3a,void 0,[]);
const kCFAllocatorDefault=$callSDK0(0x591311ac984aa,void 0,[]);
const kCFAllocatorMalloc=$callSDK0(497537852600637,void 0,[]);
const kCFAllocatorMallocZone=$callSDK0(0xe6a80635d3d60,void 0,[]);
const kCFAllocatorNull=$callSDK0(0x484873f97eab8,void 0,[]);
const kCFAllocatorSystemDefault=$callSDK0(843349453820737,void 0,[]);
const kCFBooleanFalse=$callSDK0(0x428a58a7917a7,void 0,[]);
const kCFBooleanTrue=$callSDK0(0xec086bf1fab49,void 0,[]);
const kCFBundleDevelopmentRegionKey=$callSDK0(0x851e3072db980,void 0,[]);
const kCFBundleExecutableKey=$callSDK0(0x58ba61cdc7f62,void 0,[]);
const kCFBundleIdentifierKey=$callSDK0(0x689b0e7fbe562,void 0,[]);
const kCFBundleInfoDictionaryVersionKey=$callSDK0(0x8300c272db532,void 0,[]);
const kCFBundleLocalizationsKey=$callSDK0(0x7072260ce1d95,void 0,[]);
const kCFBundleNameKey=$callSDK0(0xddcfa2fd73021,void 0,[]);
const kCFBundleVersionKey=$callSDK0(0xdcf4e0ef917f6,void 0,[]);
const kCFCopyStringBagCallBacks=$callSDK0(0xa5ec10418f2fb,void 0,[]);
const kCFCopyStringDictionaryKeyCallBacks=$callSDK0(0x8fa6e3d56c26c,void 0,[]);
const kCFCopyStringSetCallBacks=$callSDK0(0x904002700386a,void 0,[]);
const kCFCoreFoundationVersionNumber=$callSDK0(0xd4151de71cb95,void 0,[]);
const kCFErrorDescriptionKey=$callSDK0(0xc43c015a8cf3d,void 0,[]);
const kCFErrorDomainCocoa=$callSDK0(0x9d532bcfcb969,void 0,[]);
const kCFErrorDomainMach=$callSDK0(0x9e4f53556c9fb,void 0,[]);
const kCFErrorDomainOSStatus=$callSDK0(0x5a1f881f8a95b,void 0,[]);
const kCFErrorDomainPOSIX=$callSDK0(0xfd7c7f45c79a6,void 0,[]);
const kCFErrorFilePathKey=$callSDK0(0xc807dd874e20e,void 0,[]);
const kCFErrorLocalizedDescriptionKey=$callSDK0(0x8889de740b7c,void 0,[]);
const kCFErrorLocalizedFailureKey=$callSDK0(0x95399fa9011bf,void 0,[]);
const kCFErrorLocalizedFailureReasonKey=$callSDK0(0x50e7ea3f61fd3,void 0,[]);
const kCFErrorLocalizedRecoverySuggestionKey=$callSDK0(0xe83a4fed2381e,void 0,[]);
const kCFErrorURLKey=$callSDK0(609519641618368,void 0,[]);
const kCFErrorUnderlyingErrorKey=$callSDK0(0x402842c2b7897,void 0,[]);
const kCFNotFound=$callSDK0(0x48f74f13dd726,void 0,[]);
const kCFNull=$callSDK0(0x602d5cf914dce,void 0,[]);
const kCFNumberNaN=$callSDK0(916661094223457,void 0,[]);
const kCFNumberNegativeInfinity=$callSDK0(0x8a5d630fa3e9c,void 0,[]);
const kCFNumberPositiveInfinity=$callSDK0(887431431664754,void 0,[]);
const kCFPlugInDynamicRegisterFunctionKey=$callSDK0(0xfc138557f306a,void 0,[]);
const kCFPlugInDynamicRegistrationKey=$callSDK0(0xd8f8fbf9849c0,void 0,[]);
const kCFPlugInFactoriesKey=$callSDK0(0x7fc93405e8374,void 0,[]);
const kCFPlugInTypesKey=$callSDK0(0xa2eefef923bdc,void 0,[]);
const kCFPlugInUnloadFunctionKey=$callSDK0(664870734756004,void 0,[]);
const kCFPreferencesAnyApplication=$callSDK0(0x9378f82d13611,void 0,[]);
const kCFPreferencesAnyHost=$callSDK0(0x49354f35f576f,void 0,[]);
const kCFPreferencesAnyUser=$callSDK0(908234476211765,void 0,[]);
const kCFPreferencesCurrentApplication=$callSDK0(0xd95b36f64b289,void 0,[]);
const kCFPreferencesCurrentHost=$callSDK0(0x4b9fd8c4a8947,void 0,[]);
const kCFPreferencesCurrentUser=$callSDK0(0xb83ff21372ae0,void 0,[]);
const kCFSocketCommandKey=$callSDK0(0xc4ea8f66e7bcf,void 0,[]);
const kCFSocketErrorKey=$callSDK0(0xd6f17d7dbc84d,void 0,[]);
const kCFSocketNameKey=$callSDK0(0xcae26e050cde8,void 0,[]);
const kCFSocketRegisterCommand=$callSDK0(0xc563994dfb7b6,void 0,[]);
const kCFSocketResultKey=$callSDK0(0x8fbddd61d9cc8,void 0,[]);
const kCFSocketRetrieveCommand=$callSDK0(0xc95e9208fa875,void 0,[]);
const kCFSocketValueKey=$callSDK0(0x9d36173f32e56,void 0,[]);
const kCFStreamErrorDomainSOCKS=$callSDK0(0x9534c7c021fa,void 0,[]);
const kCFStreamErrorDomainSSL=$callSDK0(0xac3cd070b891,void 0,[]);
const kCFStreamPropertySOCKSPassword=$callSDK0(0xace8364ea1a54,void 0,[]);
const kCFStreamPropertySOCKSProxy=$callSDK0(0xf8d887c803233,void 0,[]);
const kCFStreamPropertySOCKSProxyHost=$callSDK0(0x6ddeddec240e3,void 0,[]);
const kCFStreamPropertySOCKSProxyPort=$callSDK0(584161524161281,void 0,[]);
const kCFStreamPropertySOCKSUser=$callSDK0(373832041124744,void 0,[]);
const kCFStreamPropertySOCKSVersion=$callSDK0(685474348384296,void 0,[]);
const kCFStreamPropertyShouldCloseNativeSocket=$callSDK0(0xee920452ef6a,void 0,[]);
const kCFStreamPropertySocketSecurityLevel=$callSDK0(0xc3a61f9043c49,void 0,[]);
const kCFStreamSocketSOCKSVersion4=$callSDK0(0xcad0e8f925a49,void 0,[]);
const kCFStreamSocketSOCKSVersion5=$callSDK0(0xe970511ae7a86,void 0,[]);
const kCFStreamSocketSecurityLevelNegotiatedSSL=$callSDK0(4678757306038,void 0,[]);
const kCFStreamSocketSecurityLevelNone=$callSDK0(0x7a22a3386fd40,void 0,[]);
const kCFStreamSocketSecurityLevelSSLv2=$callSDK0(0x8543bc33bc067,void 0,[]);
const kCFStreamSocketSecurityLevelSSLv3=$callSDK0(0x88232476553d2,void 0,[]);
const kCFStreamSocketSecurityLevelTLSv1=$callSDK0(0x784e8b3a6b7c1,void 0,[]);
const kCFStringBinaryHeapCallBacks=$callSDK0(683425385988754,void 0,[]);
const kCFStringTransformFullwidthHalfwidth=$callSDK0(0xd96d4962adac7,void 0,[]);
const kCFStringTransformHiraganaKatakana=$callSDK0(0xb0496750b1ce5,void 0,[]);
const kCFStringTransformLatinArabic=$callSDK0(0xe397dd779c13b,void 0,[]);
const kCFStringTransformLatinCyrillic=$callSDK0(0x81ae79271891b,void 0,[]);
const kCFStringTransformLatinGreek=$callSDK0(0x5552d18553ecc,void 0,[]);
const kCFStringTransformLatinHangul=$callSDK0(0x5e9b656cc63c4,void 0,[]);
const kCFStringTransformLatinHebrew=$callSDK0(0x9f56feeadc5aa,void 0,[]);
const kCFStringTransformLatinHiragana=$callSDK0(0x77b885c745ae3,void 0,[]);
const kCFStringTransformLatinKatakana=$callSDK0(0xe693413bd14f2,void 0,[]);
const kCFStringTransformLatinThai=$callSDK0(0xa8c6eac8c7433,void 0,[]);
const kCFStringTransformMandarinLatin=$callSDK0(0x6cbb20a73eb55,void 0,[]);
const kCFStringTransformStripCombiningMarks=$callSDK0(0x7647e5516023a,void 0,[]);
const kCFStringTransformStripDiacritics=$callSDK0(0xfc14808d95384,void 0,[]);
const kCFStringTransformToLatin=$callSDK0(0x7ef20da71c78f,void 0,[]);
const kCFStringTransformToUnicodeName=$callSDK0(0xbf701b63be36d,void 0,[]);
const kCFStringTransformToXMLHex=$callSDK0(337736020474186,void 0,[]);
const kCFTypeArrayCallBacks=$callSDK0(0xa54d285ee7b8d,void 0,[]);
const kCFTypeBagCallBacks=$callSDK0(0x8d36775441cf9,void 0,[]);
const kCFTypeDictionaryKeyCallBacks=$callSDK0(0x43679612e2c01,void 0,[]);
const kCFTypeDictionaryValueCallBacks=$callSDK0(811653049431203,void 0,[]);
const kCFTypeSetCallBacks=$callSDK0(0x666d6b77fc4c4,void 0,[]);
const kCFURLAddedToDirectoryDateKey=$callSDK0(0x84362899be86c,void 0,[]);
const kCFURLAttributeModificationDateKey=$callSDK0(0xe20a4b4301c92,void 0,[]);
const kCFURLCanonicalPathKey=$callSDK0(0xc3527f762b833,void 0,[]);
const kCFURLContentAccessDateKey=$callSDK0(0x6f6874d2e87f6,void 0,[]);
const kCFURLContentModificationDateKey=$callSDK0(0x6ebfeb0d89c9f,void 0,[]);
const kCFURLCreationDateKey=$callSDK0(0x3d0d3cea581eb,void 0,[]);
const kCFURLCustomIconKey=$callSDK0(0xbe2050ee17af6,void 0,[]);
const kCFURLDirectoryEntryCountKey=$callSDK0(0x9663f5c22924d,void 0,[]);
const kCFURLDocumentIdentifierKey=$callSDK0(0xa5e70d26bf47b,void 0,[]);
const kCFURLEffectiveIconKey=$callSDK0(0x570aa052e677f,void 0,[]);
const kCFURLFileAllocatedSizeKey=$callSDK0(0xdefe4d910e8f4,void 0,[]);
const kCFURLFileContentIdentifierKey=$callSDK0(0x8ec025261edf5,void 0,[]);
const kCFURLFileIdentifierKey=$callSDK0(0x819b5e5e93fa7,void 0,[]);
const kCFURLFileProtectionComplete=$callSDK0(0xbadcd883cde56,void 0,[]);
const kCFURLFileProtectionCompleteUnlessOpen=$callSDK0(0x819dad5ad3878,void 0,[]);
const kCFURLFileProtectionCompleteUntilFirstUserAuthentication=$callSDK0(0xfbd0920bac95e,void 0,[]);
const kCFURLFileProtectionCompleteWhenUserInactive=$callSDK0(0x8b665bcbf0593,void 0,[]);
const kCFURLFileProtectionKey=$callSDK0(0x985262d40ee4c,void 0,[]);
const kCFURLFileProtectionNone=$callSDK0(738049315804002,void 0,[]);
const kCFURLFileResourceIdentifierKey=$callSDK0(0x7ed14b2c771e0,void 0,[]);
const kCFURLFileResourceTypeBlockSpecial=$callSDK0(0x3b218ffd06e73,void 0,[]);
const kCFURLFileResourceTypeCharacterSpecial=$callSDK0(0xc90b9cf3f9999,void 0,[]);
const kCFURLFileResourceTypeDirectory=$callSDK0(0xa4e0b9ed3916f,void 0,[]);
const kCFURLFileResourceTypeKey=$callSDK0(681870798094572,void 0,[]);
const kCFURLFileResourceTypeNamedPipe=$callSDK0(0xb478beefdc7e3,void 0,[]);
const kCFURLFileResourceTypeRegular=$callSDK0(0x88341808138a0,void 0,[]);
const kCFURLFileResourceTypeSocket=$callSDK0(0x5387c06f1be7e,void 0,[]);
const kCFURLFileResourceTypeSymbolicLink=$callSDK0(0xb383c24318feb,void 0,[]);
const kCFURLFileResourceTypeUnknown=$callSDK0(0xe65855c26b287,void 0,[]);
const kCFURLFileSecurityKey=$callSDK0(0xd76049337d9d2,void 0,[]);
const kCFURLFileSizeKey=$callSDK0(0xb849add0383a9,void 0,[]);
const kCFURLGenerationIdentifierKey=$callSDK0(0xca0217e368e2,void 0,[]);
const kCFURLHasHiddenExtensionKey=$callSDK0(0xb8982d5e42a12,void 0,[]);
const kCFURLIsAliasFileKey=$callSDK0(0x812f7d4facc18,void 0,[]);
const kCFURLIsApplicationKey=$callSDK0(0xceef226da170,void 0,[]);
const kCFURLIsDirectoryKey=$callSDK0(837805398276403,void 0,[]);
const kCFURLIsExcludedFromBackupKey=$callSDK0(0xc8695cb7f48c3,void 0,[]);
const kCFURLIsExecutableKey=$callSDK0(652409794206959,void 0,[]);
const kCFURLIsHiddenKey=$callSDK0(0x468a12f627170,void 0,[]);
const kCFURLIsMountTriggerKey=$callSDK0(0x9525e6e122ff9,void 0,[]);
const kCFURLIsPackageKey=$callSDK0(0x510f04120b273,void 0,[]);
const kCFURLIsPurgeableKey=$callSDK0(813577957487445,void 0,[]);
const kCFURLIsReadableKey=$callSDK0(0x3b0aec2a50577,void 0,[]);
const kCFURLIsRegularFileKey=$callSDK0(0xd7daf86f46a8,void 0,[]);
const kCFURLIsSparseKey=$callSDK0(0xc2a36f29587c6,void 0,[]);
const kCFURLIsSymbolicLinkKey=$callSDK0(0xbe11beb293db9,void 0,[]);
const kCFURLIsSystemImmutableKey=$callSDK0(0x8475101e6d672,void 0,[]);
const kCFURLIsUbiquitousItemKey=$callSDK0(0x78850f7d360b4,void 0,[]);
const kCFURLIsUserImmutableKey=$callSDK0(0xf8962d94e4cdb,void 0,[]);
const kCFURLIsVolumeKey=$callSDK0(0x82bf3788e13fb,void 0,[]);
const kCFURLIsWritableKey=$callSDK0(0x3cea087fe6093,void 0,[]);
const kCFURLKeysOfUnsetValuesKey=$callSDK0(995602961046690,void 0,[]);
const kCFURLLabelColorKey=$callSDK0(0xd2dd2b6f3472d,void 0,[]);
const kCFURLLabelNumberKey=$callSDK0(0x5b5d65c3ce211,void 0,[]);
const kCFURLLinkCountKey=$callSDK0(0xe2b365cb794d4,void 0,[]);
const kCFURLLocalizedLabelKey=$callSDK0(0xb687ecb592719,void 0,[]);
const kCFURLLocalizedNameKey=$callSDK0(0x7de77de426acb,void 0,[]);
const kCFURLLocalizedTypeDescriptionKey=$callSDK0(0x9368300b888b4,void 0,[]);
const kCFURLMayHaveExtendedAttributesKey=$callSDK0(0x44eafcf70bb74,void 0,[]);
const kCFURLMayShareFileContentKey=$callSDK0(0xec08b81a595f8,void 0,[]);
const kCFURLNameKey=$callSDK0(0x537a70887a0a0,void 0,[]);
const kCFURLParentDirectoryURLKey=$callSDK0(0xcb44e89abf192,void 0,[]);
const kCFURLPathKey=$callSDK0(0x62f3961408cb5,void 0,[]);
const kCFURLPreferredIOBlockSizeKey=$callSDK0(0xe1f07b9f00b91,void 0,[]);
const kCFURLTotalFileAllocatedSizeKey=$callSDK0(0xe6ef4895550ec,void 0,[]);
const kCFURLTotalFileSizeKey=$callSDK0(0xc2de6be0b5efd,void 0,[]);
const kCFURLTypeIdentifierKey=$callSDK0(331317528897893,void 0,[]);
const kCFURLUbiquitousItemDownloadingErrorKey=$callSDK0(0xbc1031101c61f,void 0,[]);
const kCFURLUbiquitousItemDownloadingStatusCurrent=$callSDK0(0x5576f0323dde3,void 0,[]);
const kCFURLUbiquitousItemDownloadingStatusDownloaded=$callSDK0(0x5a6bd05ba5fac,void 0,[]);
const kCFURLUbiquitousItemDownloadingStatusKey=$callSDK0(0xddfdaeb6e29e8,void 0,[]);
const kCFURLUbiquitousItemDownloadingStatusNotDownloaded=$callSDK0(0xe20ee0b0b3db,void 0,[]);
const kCFURLUbiquitousItemHasUnresolvedConflictsKey=$callSDK0(0x75120b14c5865,void 0,[]);
const kCFURLUbiquitousItemIsDownloadingKey=$callSDK0(0x7a800babc9929,void 0,[]);
const kCFURLUbiquitousItemIsExcludedFromSyncKey=$callSDK0(0x9717cd3d08341,void 0,[]);
const kCFURLUbiquitousItemIsSyncPausedKey=$callSDK0(0x7c1633652f602,void 0,[]);
const kCFURLUbiquitousItemIsUploadedKey=$callSDK0(0xdc538d2981ce7,void 0,[]);
const kCFURLUbiquitousItemIsUploadingKey=$callSDK0(780311428227141,void 0,[]);
const kCFURLUbiquitousItemSupportedSyncControlsKey=$callSDK0(0xdc0aed70e32c8,void 0,[]);
const kCFURLUbiquitousItemUploadingErrorKey=$callSDK0(0xa1c39cb079977,void 0,[]);
const kCFURLVolumeAvailableCapacityForImportantUsageKey=$callSDK0(949465798128816,void 0,[]);
const kCFURLVolumeAvailableCapacityForOpportunisticUsageKey=$callSDK0(0x62f79d6da7505,void 0,[]);
const kCFURLVolumeAvailableCapacityKey=$callSDK0(0x7f0324ff85510,void 0,[]);
const kCFURLVolumeCreationDateKey=$callSDK0(0xc5d144400e74a,void 0,[]);
const kCFURLVolumeIdentifierKey=$callSDK0(71871373435191,void 0,[]);
const kCFURLVolumeIsAutomountedKey=$callSDK0(465504176616244,void 0,[]);
const kCFURLVolumeIsBrowsableKey=$callSDK0(0x64a4e2dfa8d0e,void 0,[]);
const kCFURLVolumeIsEjectableKey=$callSDK0(0xf77900ca15dff,void 0,[]);
const kCFURLVolumeIsEncryptedKey=$callSDK0(0xdb6e589239bfc,void 0,[]);
const kCFURLVolumeIsInternalKey=$callSDK0(0xe4704cebba596,void 0,[]);
const kCFURLVolumeIsJournalingKey=$callSDK0(386084063535580,void 0,[]);
const kCFURLVolumeIsLocalKey=$callSDK0(0x78e884503e4b9,void 0,[]);
const kCFURLVolumeIsReadOnlyKey=$callSDK0(0xfe3cebf4fcb36,void 0,[]);
const kCFURLVolumeIsRemovableKey=$callSDK0(0x8eec284a79218,void 0,[]);
const kCFURLVolumeIsRootFileSystemKey=$callSDK0(0x846996a155d5b,void 0,[]);
const kCFURLVolumeLocalizedFormatDescriptionKey=$callSDK0(0x93f6b2bc90dd8,void 0,[]);
const kCFURLVolumeLocalizedNameKey=$callSDK0(0x6429c611fe3e5,void 0,[]);
const kCFURLVolumeMaximumFileSizeKey=$callSDK0(0xfa179339a5a81,void 0,[]);
const kCFURLVolumeMountFromLocationKey=$callSDK0(0xa6d0f40e2a0c3,void 0,[]);
const kCFURLVolumeNameKey=$callSDK0(0x552ea6782f160,void 0,[]);
const kCFURLVolumeResourceCountKey=$callSDK0(0xc828abe0fe5bb,void 0,[]);
const kCFURLVolumeSubtypeKey=$callSDK0(0xf03eedf5d21cf,void 0,[]);
const kCFURLVolumeSupportsAccessPermissionsKey=$callSDK0(0x6d0eac3e58106,void 0,[]);
const kCFURLVolumeSupportsAdvisoryFileLockingKey=$callSDK0(0x6161ccb00e267,void 0,[]);
const kCFURLVolumeSupportsCasePreservedNamesKey=$callSDK0(0x7272091674f79,void 0,[]);
const kCFURLVolumeSupportsCaseSensitiveNamesKey=$callSDK0(0xb2bc20ab0e6ed,void 0,[]);
const kCFURLVolumeSupportsCompressionKey=$callSDK0(0xa184faa90d687,void 0,[]);
const kCFURLVolumeSupportsExclusiveRenamingKey=$callSDK0(65105053573391,void 0,[]);
const kCFURLVolumeSupportsExtendedSecurityKey=$callSDK0(0xd95913e67cbd8,void 0,[]);
const kCFURLVolumeSupportsFileCloningKey=$callSDK0(0xbe178aa8a281c,void 0,[]);
const kCFURLVolumeSupportsFileProtectionKey=$callSDK0(0x97e5bacd596d4,void 0,[]);
const kCFURLVolumeSupportsHardLinksKey=$callSDK0(0xa2c9000d141fc,void 0,[]);
const kCFURLVolumeSupportsImmutableFilesKey=$callSDK0(56853693233078,void 0,[]);
const kCFURLVolumeSupportsJournalingKey=$callSDK0(0x77aff0991498a,void 0,[]);
const kCFURLVolumeSupportsPersistentIDsKey=$callSDK0(0xcf38a32bfdaaf,void 0,[]);
const kCFURLVolumeSupportsRenamingKey=$callSDK0(0x97444df6b20ed,void 0,[]);
const kCFURLVolumeSupportsRootDirectoryDatesKey=$callSDK0(0x5bcc077d71f43,void 0,[]);
const kCFURLVolumeSupportsSparseFilesKey=$callSDK0(783494538671217,void 0,[]);
const kCFURLVolumeSupportsSwapRenamingKey=$callSDK0(0x556b432f21fc0,void 0,[]);
const kCFURLVolumeSupportsSymbolicLinksKey=$callSDK0(0xbfdd51159428c,void 0,[]);
const kCFURLVolumeSupportsVolumeSizesKey=$callSDK0(0xc1aaa9029007c,void 0,[]);
const kCFURLVolumeSupportsZeroRunsKey=$callSDK0(347749648174685,void 0,[]);
const kCFURLVolumeTotalCapacityKey=$callSDK0(0xe2155dab3ef12,void 0,[]);
const kCFURLVolumeTypeNameKey=$callSDK0(0xaf02a128ce5da,void 0,[]);
const kCFURLVolumeURLForRemountingKey=$callSDK0(0x58ca6cdd79b69,void 0,[]);
const kCFURLVolumeURLKey=$callSDK0(0xcfd95e8794368,void 0,[]);
const kCFURLVolumeUUIDStringKey=$callSDK0(787541128395851,void 0,[]);
const CF_HAS_TYPED_ALLOCATOR=$callSDK0(0x99887593f48ca,void 0,[]);
const CGFLOAT_DEFINED=$callSDK0(0xc50564ee019c1,void 0,[]);
const CGFLOAT_EPSILON=$callSDK0(0x91b6b6ee6b49f,void 0,[]);
const CGFLOAT_IS_DOUBLE=$callSDK0(0xeb32289667f01,void 0,[]);
const CGFLOAT_MAX=$callSDK0(546822151786905,void 0,[]);
const CGFLOAT_MIN=$callSDK0(0x8f1471b09bc27,void 0,[]);
const COREFOUNDATION_CFPLUGINCOM_SEPARATE=$callSDK0(0xac59033e76d9a,void 0,[]);
const ISA_PTRAUTH_DISCRIMINATOR=$callSDK0(0xdb08490c696c4,void 0,[]);
const kCFCoreFoundationVersionNumber10_0=$callSDK0(0x5b17a0e28c7be,void 0,[]);
const kCFCoreFoundationVersionNumber10_0_3=$callSDK0(0x4dc298533fc1b,void 0,[]);
const kCFCoreFoundationVersionNumber10_10=$callSDK0(494800665839347,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_1=$callSDK0(0x474367e009d5c,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_2=$callSDK0(0xd3c2fd4da71d9,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_3=$callSDK0(486151954034205,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_4=$callSDK0(0x81b80834078da,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_5=$callSDK0(0x6ddfaff457a6a,void 0,[]);
const kCFCoreFoundationVersionNumber10_10_Max=$callSDK0(0xc9479ac01935b,void 0,[]);
const kCFCoreFoundationVersionNumber10_11=$callSDK0(0x9e57ef1d83fce,void 0,[]);
const kCFCoreFoundationVersionNumber10_11_1=$callSDK0(764941047999561,void 0,[]);
const kCFCoreFoundationVersionNumber10_11_2=$callSDK0(987450602790742,void 0,[]);
const kCFCoreFoundationVersionNumber10_11_3=$callSDK0(0x6b07521a2fe84,void 0,[]);
const kCFCoreFoundationVersionNumber10_11_4=$callSDK0(322617220278509,void 0,[]);
const kCFCoreFoundationVersionNumber10_11_Max=$callSDK0(0xa2ecdb9ecdc88,void 0,[]);
const kCFCoreFoundationVersionNumber10_1=$callSDK0(0xebe13d7d4dc17,void 0,[]);
const kCFCoreFoundationVersionNumber10_1_1=$callSDK0(0xb822a49ee12a0,void 0,[]);
const kCFCoreFoundationVersionNumber10_1_2=$callSDK0(0x3d03fe56d9e7a,void 0,[]);
const kCFCoreFoundationVersionNumber10_1_3=$callSDK0(0x9701631a97eb7,void 0,[]);
const kCFCoreFoundationVersionNumber10_1_4=$callSDK0(0xd6f1d576aa82f,void 0,[]);
const kCFCoreFoundationVersionNumber10_2=$callSDK0(0x60fafe87b9e63,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_1=$callSDK0(0xd264a914dab56,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_2=$callSDK0(0xe8c599686b018,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_3=$callSDK0(0x6f8cc5fab82d4,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_4=$callSDK0(0xbce0767bdf203,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_5=$callSDK0(0xb7303770acc77,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_6=$callSDK0(0xedf271da49d64,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_7=$callSDK0(741343239389905,void 0,[]);
const kCFCoreFoundationVersionNumber10_2_8=$callSDK0(0xae7789ff33200,void 0,[]);
const kCFCoreFoundationVersionNumber10_3=$callSDK0(0x84e2dc47bb389,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_1=$callSDK0(0x50cca04e08bb4,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_2=$callSDK0(0x46eab4cf4d26d,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_3=$callSDK0(0xa044390aa5fe6,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_4=$callSDK0(21065519892302,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_5=$callSDK0(0xae526f2ea2773,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_6=$callSDK0(0xdf9c644d195cc,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_7=$callSDK0(857686868693760,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_8=$callSDK0(0x638cfced15a14,void 0,[]);
const kCFCoreFoundationVersionNumber10_3_9=$callSDK0(0xa56f95cef9baa,void 0,[]);
const kCFCoreFoundationVersionNumber10_4=$callSDK0(0xa9cfa88172146,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_10=$callSDK0(0xba487f8a9d61c,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_11=$callSDK0(0xbc6f5e8049fbe,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_1=$callSDK0(0xac3945e5d070,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_2=$callSDK0(0xc530ca3745f5d,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_3=$callSDK0(0x66f80ab9a0e13,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_4_Intel=$callSDK0(0xc5564379a8e69,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_4_PowerPC=$callSDK0(0x7443bcddf2388,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_5_Intel=$callSDK0(505319699193798,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_5_PowerPC=$callSDK0(0xbe1f12c45c3e8,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_6_Intel=$callSDK0(0x5f8f7d1ffea04,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_6_PowerPC=$callSDK0(0xb3d5f263cdffd,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_7=$callSDK0(0x613c281f93f4b,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_8=$callSDK0(0xc5bc19a59a71b,void 0,[]);
const kCFCoreFoundationVersionNumber10_4_9=$callSDK0(637247558288568,void 0,[]);
const kCFCoreFoundationVersionNumber10_5=$callSDK0(0x8bf951c2f6b51,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_1=$callSDK0(0x8a7b1538ca17a,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_2=$callSDK0(0x91c9b78c729ec,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_3=$callSDK0(0xb0536b907071d,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_4=$callSDK0(290334148554709,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_5=$callSDK0(633467258425400,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_6=$callSDK0(0x819a80694dbfb,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_7=$callSDK0(0xa16dd93aa7561,void 0,[]);
const kCFCoreFoundationVersionNumber10_5_8=$callSDK0(0x3c0a050363329,void 0,[]);
const kCFCoreFoundationVersionNumber10_6=$callSDK0(0x40edba521dce1,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_1=$callSDK0(0xc617ee24204ec,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_2=$callSDK0(599243135708818,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_3=$callSDK0(0xa19e768981fef,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_4=$callSDK0(0xd0efc73f97a2f,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_5=$callSDK0(960373470858481,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_6=$callSDK0(0x4d07a6a4ac426,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_7=$callSDK0(0x52a5f10c7c55d,void 0,[]);
const kCFCoreFoundationVersionNumber10_6_8=$callSDK0(0x4f9b1cb85b168,void 0,[]);
const kCFCoreFoundationVersionNumber10_7=$callSDK0(0xb629c2b1d98e5,void 0,[]);
const kCFCoreFoundationVersionNumber10_7_1=$callSDK0(0xda2647fc36a4a,void 0,[]);
const kCFCoreFoundationVersionNumber10_7_2=$callSDK0(0x755645cf7d761,void 0,[]);
const kCFCoreFoundationVersionNumber10_7_3=$callSDK0(0x9b598609d7f38,void 0,[]);
const kCFCoreFoundationVersionNumber10_7_4=$callSDK0(432373852191875,void 0,[]);
const kCFCoreFoundationVersionNumber10_7_5=$callSDK0(421460603964613,void 0,[]);
const kCFCoreFoundationVersionNumber10_8=$callSDK0(0xb84348b0e910b,void 0,[]);
const kCFCoreFoundationVersionNumber10_8_1=$callSDK0(28190295804094,void 0,[]);
const kCFCoreFoundationVersionNumber10_8_2=$callSDK0(0xf7dafe587184c,void 0,[]);
const kCFCoreFoundationVersionNumber10_8_3=$callSDK0(0x4384f296ca740,void 0,[]);
const kCFCoreFoundationVersionNumber10_8_4=$callSDK0(0x60328c93c451e,void 0,[]);
const kCFCoreFoundationVersionNumber10_9=$callSDK0(0xe334064b64fbd,void 0,[]);
const kCFCoreFoundationVersionNumber10_9_1=$callSDK0(0xc78185dbd445a,void 0,[]);
const kCFCoreFoundationVersionNumber10_9_2=$callSDK0(0x6e06d564abf3f,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_4_0=$callSDK0(0xc4632498568f,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_4_1=$callSDK0(0x86cf59e97dc84,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_4_2=$callSDK0(0xc80b6f674d44c,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_4_3=$callSDK0(0xf3bd891ada7be,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_5_0=$callSDK0(0x6ca2c37a6ccef,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_5_1=$callSDK0(0xb3ba4faf9b466,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_6_0=$callSDK0(58722888928554,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_6_1=$callSDK0(0xa26a192fd7c59,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_7_0=$callSDK0(0x784d0b6fac552,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_7_1=$callSDK0(0x4962ddf1f2e26,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_0=$callSDK0(0xe73f7083c82ee,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_1=$callSDK0(0x9132c06f8c61a,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_2=$callSDK0(725882659312210,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_3=$callSDK0(868853624201169,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_4=$callSDK0(0x6b7c90915e131,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_8_x_Max=$callSDK0(0x635e79aa6cb18,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_0=$callSDK0(0x3b2fce7df1123,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_1=$callSDK0(0x9e86217480939,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_2=$callSDK0(0x6ff5860aab9c8,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_3=$callSDK0(385469031080186,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_4=$callSDK0(491142330688529,void 0,[]);
const kCFCoreFoundationVersionNumber_iOS_9_x_Max=$callSDK0(0x465441fe444f3,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_2_0=$callSDK0(0xa2dac55c2a9f9,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_2_1=$callSDK0(0xec4759dcbacf2,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_2_2=$callSDK0(0x8ed597e62fed8,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_3_0=$callSDK0(0xa2e5e1975e345,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_3_1=$callSDK0(0x63657707afeed,void 0,[]);
const kCFCoreFoundationVersionNumber_iPhoneOS_3_2=$callSDK0(0xeebe2de991aeb,void 0,[]);
const kCFStringEncodingInvalidId=$callSDK0(0xbf03a74f458d6,void 0,[]);
registerSDKClass("CoreFoundation.CFAllocator",CFAllocator,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFAllocatorContext",CFAllocatorContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFArray",CFArray,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFArrayCallBacks",CFArrayCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFAttributedString",CFAttributedString,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBag",CFBag,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBagCallBacks",CFBagCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBinaryHeap",CFBinaryHeap,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBinaryHeapCallBacks",CFBinaryHeapCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBinaryHeapCompareContext",CFBinaryHeapCompareContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBitVector",CFBitVector,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBoolean",CFBoolean,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFBundle",CFBundle,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFCalendar",CFCalendar,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFCharacterSet",CFCharacterSet,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFData",CFData,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFDate",CFDate,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFDateFormatter",CFDateFormatter,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFDictionary",CFDictionary,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFDictionaryKeyCallBacks",CFDictionaryKeyCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFDictionaryValueCallBacks",CFDictionaryValueCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFError",CFError,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFFileDescriptor",CFFileDescriptor,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFFileDescriptorContext",CFFileDescriptorContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFFileSecurity",CFFileSecurity,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFGregorianDate",CFGregorianDate,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFGregorianUnits",CFGregorianUnits,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFLocale",CFLocale,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMachPort",CFMachPort,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMachPortContext",CFMachPortContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMessagePort",CFMessagePort,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMessagePortContext",CFMessagePortContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableArray",CFMutableArray,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableAttributedString",CFMutableAttributedString,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableBag",CFMutableBag,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableBitVector",CFMutableBitVector,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableCharacterSet",CFMutableCharacterSet,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableData",CFMutableData,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableDictionary",CFMutableDictionary,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSet",CFSet,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableSet",CFMutableSet,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFString",CFString,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFMutableString",CFMutableString,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFNotificationCenter",CFNotificationCenter,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFNull",CFNull,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFNumber",CFNumber,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFNumberFormatter",CFNumberFormatter,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFPlugIn",CFPlugIn,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFPlugInInstance",CFPlugInInstance,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRange",CFRange,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFReadStream",CFReadStream,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoop",CFRunLoop,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopObserver",CFRunLoopObserver,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopObserverContext",CFRunLoopObserverContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopSource",CFRunLoopSource,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopSourceContext",CFRunLoopSourceContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopSourceContext1",CFRunLoopSourceContext1,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopTimer",CFRunLoopTimer,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFRunLoopTimerContext",CFRunLoopTimerContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSetCallBacks",CFSetCallBacks,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSocket",CFSocket,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSocketContext",CFSocketContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSocketSignature",CFSocketSignature,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFStreamClientContext",CFStreamClientContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFStreamError",CFStreamError,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFStringInlineBuffer",CFStringInlineBuffer,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFStringTokenizer",CFStringTokenizer,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSwappedFloat32",CFSwappedFloat32,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFSwappedFloat64",CFSwappedFloat64,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFTimeZone",CFTimeZone,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFTree",CFTree,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFTreeContext",CFTreeContext,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFURLEnumerator",CFURLEnumerator,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFUserNotification",CFUserNotification,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFUUID",CFUUID,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFUUIDBytes",CFUUIDBytes,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CFWriteStream",CFWriteStream,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGAffineTransform",CGAffineTransform,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGAffineTransformComponents",CGAffineTransformComponents,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGFloat",CGFloat,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{},methods:{"addProduct":{"id":0x7cb1d1d9bb8fb},"formRemainder":{"id":0xa3c139d1fbbf5},"formSquareRoot":{"id":468974488764870},"isLessThanOrEqualTo":{"id":0xcb28721577431},"formTruncatingRemainder":{"id":722183600441678},"round":{"id":0xaf87dfafe823e},"isLess":{"id":0x7c2725e6dc3b1},"negate":{"id":0xe4b5ce6e1911d},"isEqual":{"id":0x7aaa6cb0df820},"advanced":{"id":0x4d1bee7edb6b8},"distance":{"id":0x43ee6de50a861}}});
registerSDKClass("CoreFoundation.CGPoint",CGPoint,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGRect",CGRect,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGSize",CGSize,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
registerSDKClass("CoreFoundation.CGVector",CGVector,{module:"CoreFoundation_b0e1456fef7e4b05",properties:{}});
export { CFAllocator, CFAllocatorContext, CFArray, CFArrayCallBacks, CFAttributedString, CFBag, CFBagCallBacks, CFBinaryHeap, CFBinaryHeapCallBacks, CFBinaryHeapCompareContext, CFBitVector, CFBoolean, CFBundle, CFCalendar, CFCalendarIdentifier, CFCalendarUnit, CFCharacterSet, CFCharacterSetPredefinedSet, CFComparisonResult, CFData, CFDataSearchFlags, CFDate, CFDateFormatter, CFDateFormatterKey, CFDateFormatterStyle, CFDictionary, CFDictionaryKeyCallBacks, CFDictionaryValueCallBacks, CFError, CFFileDescriptor, CFFileDescriptorContext, CFFileSecurity, CFFileSecurityClearOptions, CFGregorianDate, CFGregorianUnitFlags, CFGregorianUnits, CFISO8601DateFormatOptions, CFLocale, CFLocaleIdentifier, CFLocaleKey, CFLocaleLanguageDirection, CFMachPort, CFMachPortContext, CFMessagePort, CFMessagePortContext, CFMutableArray, CFMutableAttributedString, CFMutableBag, CFMutableBitVector, CFMutableCharacterSet, CFMutableData, CFMutableDictionary, CFSet, CFMutableSet, CFString, CFMutableString, CFNotificationCenter, CFNotificationName, CFNotificationSuspensionBehavior, CFNull, CFNumber, CFNumberFormatter, CFNumberFormatterKey, CFNumberFormatterOptionFlags, CFNumberFormatterPadPosition, CFNumberFormatterRoundingMode, CFNumberFormatterStyle, CFNumberType, CFPlugIn, CFPlugInInstance, CFPropertyListFormat, CFPropertyListMutabilityOptions, CFRange, CFReadStream, CFRunLoop, CFRunLoopActivity, CFRunLoopMode, CFRunLoopObserver, CFRunLoopObserverContext, CFRunLoopRunResult, CFRunLoopSource, CFRunLoopSourceContext, CFRunLoopSourceContext1, CFRunLoopTimer, CFRunLoopTimerContext, CFSetCallBacks, CFSocket, CFSocketCallBackType, CFSocketContext, CFSocketError, CFSocketSignature, CFStreamClientContext, CFStreamError, CFStreamErrorDomain, CFStreamEventType, CFStreamPropertyKey, CFStreamStatus, CFStringBuiltInEncodings, CFStringCompareFlags, CFStringEncodings, CFStringInlineBuffer, CFStringNormalizationForm, CFStringTokenizer, CFStringTokenizerTokenType, CFSwappedFloat32, CFSwappedFloat64, CFTimeZone, CFTimeZoneNameStyle, CFTree, CFTreeContext, CFURLBookmarkCreationOptions, CFURLBookmarkResolutionOptions, CFURLComponentType, CFURLEnumerator, CFURLEnumeratorOptions, CFURLEnumeratorResult, CFURLPathStyle, CFUserNotification, CFUUID, CFUUIDBytes, CFWriteStream, CGAffineTransform, CGAffineTransformComponents, CGFloat, CGPoint, CGRect, CGRectEdge, CGSize, CGVector, CFAbsoluteTimeAddGregorianUnits, CFAbsoluteTimeGetCurrent, CFAbsoluteTimeGetDayOfWeek, CFAbsoluteTimeGetDayOfYear, CFAbsoluteTimeGetDifferenceAsGregorianUnits, CFAbsoluteTimeGetGregorianDate, CFAbsoluteTimeGetWeekOfYear, CFAllocatorAllocate, CFAllocatorAllocateBytes, CFAllocatorAllocateTyped, CFAllocatorCreate, CFAllocatorDeallocate, CFAllocatorGetContext, CFAllocatorGetDefault, CFAllocatorGetPreferredSizeForSize, CFAllocatorGetTypeID, CFAllocatorReallocate, CFAllocatorReallocateBytes, CFAllocatorReallocateTyped, CFAllocatorSetDefault, CFArrayAppendArray, CFArrayAppendValue, CFArrayContainsValue, CFArrayCreate, CFArrayCreateCopy, CFArrayCreateMutable, CFArrayCreateMutableCopy, CFArrayExchangeValuesAtIndices, CFArrayGetCount, CFArrayGetCountOfValue, CFArrayGetFirstIndexOfValue, CFArrayGetLastIndexOfValue, CFArrayGetTypeID, CFArrayGetValueAtIndex, CFArrayGetValues, CFArrayInsertValueAtIndex, CFArrayRemoveAllValues, CFArrayRemoveValueAtIndex, CFArrayReplaceValues, CFArraySetValueAtIndex, CFAttributedStringBeginEditing, CFAttributedStringCreate, CFAttributedStringCreateCopy, CFAttributedStringCreateMutable, CFAttributedStringCreateMutableCopy, CFAttributedStringCreateWithSubstring, CFAttributedStringEndEditing, CFAttributedStringGetAttribute, CFAttributedStringGetAttributeAndLongestEffectiveRange, CFAttributedStringGetAttributes, CFAttributedStringGetAttributesAndLongestEffectiveRange, CFAttributedStringGetBidiLevelsAndResolvedDirections, CFAttributedStringGetLength, CFAttributedStringGetMutableString, CFAttributedStringGetStatisticalWritingDirections, CFAttributedStringGetString, CFAttributedStringGetTypeID, CFAttributedStringRemoveAttribute, CFAttributedStringReplaceAttributedString, CFAttributedStringReplaceString, CFAttributedStringSetAttribute, CFAttributedStringSetAttributes, CFBagAddValue, CFBagContainsValue, CFBagCreate, CFBagCreateCopy, CFBagCreateMutable, CFBagCreateMutableCopy, CFBagGetCount, CFBagGetCountOfValue, CFBagGetTypeID, CFBagGetValue, CFBagGetValueIfPresent, CFBagGetValues, CFBagRemoveAllValues, CFBagRemoveValue, CFBagReplaceValue, CFBagSetValue, CFBinaryHeapAddValue, CFBinaryHeapContainsValue, CFBinaryHeapCreate, CFBinaryHeapCreateCopy, CFBinaryHeapGetCount, CFBinaryHeapGetCountOfValue, CFBinaryHeapGetMinimum, CFBinaryHeapGetMinimumIfPresent, CFBinaryHeapGetTypeID, CFBinaryHeapGetValues, CFBinaryHeapRemoveAllValues, CFBinaryHeapRemoveMinimumValue, CFBitVectorContainsBit, CFBitVectorCreate, CFBitVectorCreateCopy, CFBitVectorCreateMutable, CFBitVectorCreateMutableCopy, CFBitVectorFlipBitAtIndex, CFBitVectorFlipBits, CFBitVectorGetBitAtIndex, CFBitVectorGetBits, CFBitVectorGetCount, CFBitVectorGetCountOfBit, CFBitVectorGetFirstIndexOfBit, CFBitVectorGetLastIndexOfBit, CFBitVectorGetTypeID, CFBitVectorSetAllBits, CFBitVectorSetBitAtIndex, CFBitVectorSetBits, CFBitVectorSetCount, CFBooleanGetTypeID, CFBooleanGetValue, CFBundleCopyAuxiliaryExecutableURL, CFBundleCopyBuiltInPlugInsURL, CFBundleCopyBundleLocalizations, CFBundleCopyBundleURL, CFBundleCopyExecutableArchitectures, CFBundleCopyExecutableArchitecturesForURL, CFBundleCopyExecutableURL, CFBundleCopyInfoDictionaryForURL, CFBundleCopyInfoDictionaryInDirectory, CFBundleCopyLocalizationsForPreferences, CFBundleCopyLocalizationsForURL, CFBundleCopyLocalizedString, CFBundleCopyLocalizedStringForLocalizations, CFBundleCopyPreferredLocalizationsFromArray, CFBundleCopyPrivateFrameworksURL, CFBundleCopyResourceURL, CFBundleCopyResourceURLForLocalization, CFBundleCopyResourceURLInDirectory, CFBundleCopyResourceURLsOfType, CFBundleCopyResourceURLsOfTypeForLocalization, CFBundleCopyResourceURLsOfTypeInDirectory, CFBundleCopyResourcesDirectoryURL, CFBundleCopySharedFrameworksURL, CFBundleCopySharedSupportURL, CFBundleCopySupportFilesDirectoryURL, CFBundleCreate, CFBundleCreateBundlesFromDirectory, CFBundleGetAllBundles, CFBundleGetBundleWithIdentifier, CFBundleGetDataPointerForName, CFBundleGetDataPointersForNames, CFBundleGetDevelopmentRegion, CFBundleGetFunctionPointerForName, CFBundleGetFunctionPointersForNames, CFBundleGetIdentifier, CFBundleGetInfoDictionary, CFBundleGetLocalInfoDictionary, CFBundleGetMainBundle, CFBundleGetPackageInfo, CFBundleGetPackageInfoInDirectory, CFBundleGetPlugIn, CFBundleGetTypeID, CFBundleGetValueForInfoDictionaryKey, CFBundleGetVersionNumber, CFBundleIsExecutableLoaded, CFBundleLoadExecutable, CFBundleLoadExecutableAndReturnError, CFBundlePreflightExecutable, CFBundleUnloadExecutable, CFByteOrderGetCurrent, CFCalendarCopyCurrent, CFCalendarCopyLocale, CFCalendarCopyTimeZone, CFCalendarCreateWithIdentifier, CFCalendarGetFirstWeekday, CFCalendarGetIdentifier, CFCalendarGetMaximumRangeOfUnit, CFCalendarGetMinimumDaysInFirstWeek, CFCalendarGetMinimumRangeOfUnit, CFCalendarGetOrdinalityOfUnit, CFCalendarGetRangeOfUnit, CFCalendarGetTimeRangeOfUnit, CFCalendarGetTypeID, CFCalendarSetFirstWeekday, CFCalendarSetLocale, CFCalendarSetMinimumDaysInFirstWeek, CFCalendarSetTimeZone, CFCharacterSetAddCharactersInRange, CFCharacterSetAddCharactersInString, CFCharacterSetCreateBitmapRepresentation, CFCharacterSetCreateCopy, CFCharacterSetCreateInvertedSet, CFCharacterSetCreateMutable, CFCharacterSetCreateMutableCopy, CFCharacterSetCreateWithBitmapRepresentation, CFCharacterSetCreateWithCharactersInRange, CFCharacterSetCreateWithCharactersInString, CFCharacterSetGetPredefined, CFCharacterSetGetTypeID, CFCharacterSetHasMemberInPlane, CFCharacterSetIntersect, CFCharacterSetInvert, CFCharacterSetIsCharacterMember, CFCharacterSetIsLongCharacterMember, CFCharacterSetIsSupersetOfSet, CFCharacterSetRemoveCharactersInRange, CFCharacterSetRemoveCharactersInString, CFCharacterSetUnion, CFConvertDoubleHostToSwapped, CFConvertDoubleSwappedToHost, CFConvertFloat32HostToSwapped, CFConvertFloat32SwappedToHost, CFConvertFloat64HostToSwapped, CFConvertFloat64SwappedToHost, CFConvertFloatHostToSwapped, CFConvertFloatSwappedToHost, CFCopyDescription, CFCopyHomeDirectoryURL, CFCopyTypeIDDescription, CFDataAppendBytes, CFDataCreate, CFDataCreateCopy, CFDataCreateMutable, CFDataCreateMutableCopy, CFDataCreateWithBytesNoCopy, CFDataDeleteBytes, CFDataFind, CFDataGetBytePtr, CFDataGetBytes, CFDataGetLength, CFDataGetMutableBytePtr, CFDataGetTypeID, CFDataIncreaseLength, CFDataReplaceBytes, CFDataSetLength, CFDateCompare, CFDateCreate, CFDateFormatterCopyProperty, CFDateFormatterCreate, CFDateFormatterCreateDateFormatFromTemplate, CFDateFormatterCreateDateFromString, CFDateFormatterCreateISO8601Formatter, CFDateFormatterCreateStringWithAbsoluteTime, CFDateFormatterCreateStringWithDate, CFDateFormatterGetAbsoluteTimeFromString, CFDateFormatterGetDateStyle, CFDateFormatterGetFormat, CFDateFormatterGetLocale, CFDateFormatterGetTimeStyle, CFDateFormatterGetTypeID, CFDateFormatterSetFormat, CFDateFormatterSetProperty, CFDateGetAbsoluteTime, CFDateGetTimeIntervalSinceDate, CFDateGetTypeID, CFDictionaryAddValue, CFDictionaryContainsKey, CFDictionaryContainsValue, CFDictionaryCreate, CFDictionaryCreateCopy, CFDictionaryCreateMutable, CFDictionaryCreateMutableCopy, CFDictionaryGetCount, CFDictionaryGetCountOfKey, CFDictionaryGetCountOfValue, CFDictionaryGetKeysAndValues, CFDictionaryGetTypeID, CFDictionaryGetValue, CFDictionaryGetValueIfPresent, CFDictionaryRemoveAllValues, CFDictionaryRemoveValue, CFDictionaryReplaceValue, CFDictionarySetValue, CFEqual, CFErrorCopyDescription, CFErrorCopyFailureReason, CFErrorCopyRecoverySuggestion, CFErrorCopyUserInfo, CFErrorCreate, CFErrorGetDomain, CFErrorGetTypeID, CFFileDescriptorCreateRunLoopSource, CFFileDescriptorDisableCallBacks, CFFileDescriptorEnableCallBacks, CFFileDescriptorGetContext, CFFileDescriptorGetNativeDescriptor, CFFileDescriptorGetTypeID, CFFileDescriptorInvalidate, CFFileDescriptorIsValid, CFFileSecurityClearProperties, CFFileSecurityCopyAccessControlList, CFFileSecurityCreate, CFFileSecurityCreateCopy, CFFileSecurityGetGroup, CFFileSecurityGetMode, CFFileSecurityGetOwner, CFFileSecurityGetTypeID, CFFileSecuritySetAccessControlList, CFFileSecuritySetGroup, CFFileSecuritySetGroupUUID, CFFileSecuritySetMode, CFFileSecuritySetOwner, CFFileSecuritySetOwnerUUID, CFGetAllocator, CFGetRetainCount, CFGetTypeID, CFGregorianDateGetAbsoluteTime, CFGregorianDateIsValid, CFHash, CFLocaleCopyAvailableLocaleIdentifiers, CFLocaleCopyCommonISOCurrencyCodes, CFLocaleCopyCurrent, CFLocaleCopyDisplayNameForPropertyValue, CFLocaleCopyISOCountryCodes, CFLocaleCopyISOCurrencyCodes, CFLocaleCopyISOLanguageCodes, CFLocaleCopyPreferredLanguages, CFLocaleCreate, CFLocaleCreateCanonicalLanguageIdentifierFromString, CFLocaleCreateCanonicalLocaleIdentifierFromString, CFLocaleCreateComponentsFromLocaleIdentifier, CFLocaleCreateCopy, CFLocaleCreateLocaleIdentifierFromComponents, CFLocaleCreateLocaleIdentifierFromWindowsLocaleCode, CFLocaleGetIdentifier, CFLocaleGetLanguageCharacterDirection, CFLocaleGetLanguageLineDirection, CFLocaleGetSystem, CFLocaleGetTypeID, CFLocaleGetValue, CFLocaleGetWindowsLocaleCodeFromLocaleIdentifier, CFMachPortCreateRunLoopSource, CFMachPortGetContext, CFMachPortGetInvalidationCallBack, CFMachPortGetPort, CFMachPortGetTypeID, CFMachPortInvalidate, CFMachPortIsValid, CFMessagePortCreateRemote, CFMessagePortCreateRunLoopSource, CFMessagePortGetContext, CFMessagePortGetInvalidationCallBack, CFMessagePortGetName, CFMessagePortGetTypeID, CFMessagePortInvalidate, CFMessagePortIsRemote, CFMessagePortIsValid, CFMessagePortSetDispatchQueue, CFMessagePortSetName, CFNotificationCenterGetDarwinNotifyCenter, CFNotificationCenterGetLocalCenter, CFNotificationCenterGetTypeID, CFNotificationCenterPostNotification, CFNotificationCenterPostNotificationWithOptions, CFNotificationCenterRemoveEveryObserver, CFNotificationCenterRemoveObserver, CFNullGetTypeID, CFNumberCompare, CFNumberCreate, CFNumberFormatterCopyProperty, CFNumberFormatterCreate, CFNumberFormatterCreateNumberFromString, CFNumberFormatterCreateStringWithNumber, CFNumberFormatterCreateStringWithValue, CFNumberFormatterGetDecimalInfoForCurrencyCode, CFNumberFormatterGetFormat, CFNumberFormatterGetLocale, CFNumberFormatterGetStyle, CFNumberFormatterGetTypeID, CFNumberFormatterGetValueFromString, CFNumberFormatterSetFormat, CFNumberFormatterSetProperty, CFNumberGetByteSize, CFNumberGetType, CFNumberGetTypeID, CFNumberGetValue, CFNumberIsFloatType, CFPlugInAddInstanceForFactory, CFPlugInCreate, CFPlugInFindFactoriesForPlugInType, CFPlugInFindFactoriesForPlugInTypeInPlugIn, CFPlugInGetBundle, CFPlugInGetTypeID, CFPlugInInstanceCreate, CFPlugInInstanceGetFactoryName, CFPlugInInstanceGetInstanceData, CFPlugInInstanceGetInterfaceFunctionTable, CFPlugInInstanceGetTypeID, CFPlugInIsLoadOnDemand, CFPlugInRegisterFactoryFunctionByName, CFPlugInRegisterPlugInType, CFPlugInRemoveInstanceForFactory, CFPlugInSetLoadOnDemand, CFPlugInUnregisterFactory, CFPlugInUnregisterPlugInType, CFPreferencesAddSuitePreferencesToApp, CFPreferencesAppSynchronize, CFPreferencesAppValueIsForced, CFPreferencesCopyAppValue, CFPreferencesCopyKeyList, CFPreferencesCopyMultiple, CFPreferencesCopyValue, CFPreferencesGetAppBooleanValue, CFPreferencesGetAppIntegerValue, CFPreferencesRemoveSuitePreferencesFromApp, CFPreferencesSetAppValue, CFPreferencesSetMultiple, CFPreferencesSetValue, CFPreferencesSynchronize, CFPropertyListCreateData, CFPropertyListCreateDeepCopy, CFPropertyListCreateWithData, CFPropertyListCreateWithStream, CFPropertyListCreateXMLData, CFPropertyListIsValid, CFPropertyListWrite, CFRangeMake, CFReadStreamClose, CFReadStreamCopyDispatchQueue, CFReadStreamCopyError, CFReadStreamCopyProperty, CFReadStreamCreateWithBytesNoCopy, CFReadStreamCreateWithFile, CFReadStreamGetBuffer, CFReadStreamGetError, CFReadStreamGetStatus, CFReadStreamGetTypeID, CFReadStreamHasBytesAvailable, CFReadStreamOpen, CFReadStreamRead, CFReadStreamScheduleWithRunLoop, CFReadStreamSetDispatchQueue, CFReadStreamSetProperty, CFReadStreamUnscheduleFromRunLoop, CFRunLoopAddCommonMode, CFRunLoopAddObserver, CFRunLoopAddSource, CFRunLoopAddTimer, CFRunLoopContainsObserver, CFRunLoopContainsSource, CFRunLoopContainsTimer, CFRunLoopCopyAllModes, CFRunLoopCopyCurrentMode, CFRunLoopGetCurrent, CFRunLoopGetMain, CFRunLoopGetNextTimerFireDate, CFRunLoopGetTypeID, CFRunLoopIsWaiting, CFRunLoopObserverDoesRepeat, CFRunLoopObserverGetActivities, CFRunLoopObserverGetContext, CFRunLoopObserverGetOrder, CFRunLoopObserverGetTypeID, CFRunLoopObserverInvalidate, CFRunLoopObserverIsValid, CFRunLoopPerformBlock, CFRunLoopRemoveObserver, CFRunLoopRemoveSource, CFRunLoopRemoveTimer, CFRunLoopRun, CFRunLoopRunInMode, CFRunLoopSourceCreate, CFRunLoopSourceGetContext, CFRunLoopSourceGetOrder, CFRunLoopSourceGetTypeID, CFRunLoopSourceInvalidate, CFRunLoopSourceIsValid, CFRunLoopSourceSignal, CFRunLoopStop, CFRunLoopTimerCreateWithHandler, CFRunLoopTimerDoesRepeat, CFRunLoopTimerGetContext, CFRunLoopTimerGetInterval, CFRunLoopTimerGetNextFireDate, CFRunLoopTimerGetOrder, CFRunLoopTimerGetTolerance, CFRunLoopTimerGetTypeID, CFRunLoopTimerInvalidate, CFRunLoopTimerIsValid, CFRunLoopTimerSetNextFireDate, CFRunLoopTimerSetTolerance, CFRunLoopWakeUp, CFSetAddValue, CFSetContainsValue, CFSetCreate, CFSetCreateCopy, CFSetCreateMutable, CFSetCreateMutableCopy, CFSetGetCount, CFSetGetCountOfValue, CFSetGetTypeID, CFSetGetValue, CFSetGetValueIfPresent, CFSetGetValues, CFSetRemoveAllValues, CFSetRemoveValue, CFSetReplaceValue, CFSetSetValue, CFShow, CFShowStr, CFSocketConnectToAddress, CFSocketCopyAddress, CFSocketCopyPeerAddress, CFSocketCreateRunLoopSource, CFSocketDisableCallBacks, CFSocketEnableCallBacks, CFSocketGetContext, CFSocketGetDefaultNameRegistryPortNumber, CFSocketGetNative, CFSocketGetSocketFlags, CFSocketGetTypeID, CFSocketInvalidate, CFSocketIsValid, CFSocketRegisterSocketSignature, CFSocketRegisterValue, CFSocketSendData, CFSocketSetAddress, CFSocketSetDefaultNameRegistryPortNumber, CFSocketSetSocketFlags, CFSocketUnregister, CFStringAppend, CFStringAppendCString, CFStringAppendCharacters, CFStringCapitalize, CFStringCompare, CFStringCompareWithOptions, CFStringCompareWithOptionsAndLocale, CFStringConvertEncodingToIANACharSetName, CFStringConvertEncodingToNSStringEncoding, CFStringConvertEncodingToWindowsCodepage, CFStringConvertIANACharSetNameToEncoding, CFStringConvertNSStringEncodingToEncoding, CFStringConvertWindowsCodepageToEncoding, CFStringCreateArrayBySeparatingStrings, CFStringCreateArrayWithFindResults, CFStringCreateByCombiningStrings, CFStringCreateCopy, CFStringCreateExternalRepresentation, CFStringCreateFromExternalRepresentation, CFStringCreateMutable, CFStringCreateMutableCopy, CFStringCreateMutableWithExternalCharactersNoCopy, CFStringCreateWithBytes, CFStringCreateWithBytesNoCopy, CFStringCreateWithCString, CFStringCreateWithCStringNoCopy, CFStringCreateWithCharacters, CFStringCreateWithCharactersNoCopy, CFStringCreateWithFileSystemRepresentation, CFStringCreateWithSubstring, CFStringDelete, CFStringFind, CFStringFindAndReplace, CFStringFindCharacterFromSet, CFStringFindWithOptions, CFStringFindWithOptionsAndLocale, CFStringFold, CFStringGetBytes, CFStringGetCString, CFStringGetCStringPtr, CFStringGetCharacterAtIndex, CFStringGetCharacterFromInlineBuffer, CFStringGetCharacters, CFStringGetCharactersPtr, CFStringGetDoubleValue, CFStringGetFastestEncoding, CFStringGetFileSystemRepresentation, CFStringGetHyphenationLocationBeforeIndex, CFStringGetIntValue, CFStringGetLength, CFStringGetLineBounds, CFStringGetListOfAvailableEncodings, CFStringGetLongCharacterForSurrogatePair, CFStringGetMaximumSizeForEncoding, CFStringGetMaximumSizeOfFileSystemRepresentation, CFStringGetMostCompatibleMacStringEncoding, CFStringGetNameOfEncoding, CFStringGetParagraphBounds, CFStringGetPascalStringPtr, CFStringGetRangeOfComposedCharactersAtIndex, CFStringGetSmallestEncoding, CFStringGetSurrogatePairForLongCharacter, CFStringGetSystemEncoding, CFStringGetTypeID, CFStringHasPrefix, CFStringHasSuffix, CFStringInitInlineBuffer, CFStringInsert, CFStringIsEncodingAvailable, CFStringIsHyphenationAvailableForLocale, CFStringIsSurrogateHighCharacter, CFStringIsSurrogateLowCharacter, CFStringLowercase, CFStringNormalize, CFStringPad, CFStringReplace, CFStringReplaceAll, CFStringSetExternalCharactersNoCopy, CFStringTokenizerAdvanceToNextToken, CFStringTokenizerCopyBestStringLanguage, CFStringTokenizerCopyCurrentTokenAttribute, CFStringTokenizerCreate, CFStringTokenizerGetCurrentSubTokens, CFStringTokenizerGetCurrentTokenRange, CFStringTokenizerGetTypeID, CFStringTokenizerGoToTokenAtIndex, CFStringTokenizerSetString, CFStringTransform, CFStringTrim, CFStringTrimWhitespace, CFStringUppercase, CFSwapInt16, CFSwapInt16BigToHost, CFSwapInt16HostToBig, CFSwapInt16HostToLittle, CFSwapInt16LittleToHost, CFSwapInt32, CFSwapInt32BigToHost, CFSwapInt32HostToBig, CFSwapInt32HostToLittle, CFSwapInt32LittleToHost, CFSwapInt64, CFSwapInt64BigToHost, CFSwapInt64HostToBig, CFSwapInt64HostToLittle, CFSwapInt64LittleToHost, CFTimeZoneCopyAbbreviation, CFTimeZoneCopyAbbreviationDictionary, CFTimeZoneCopyDefault, CFTimeZoneCopyKnownNames, CFTimeZoneCopyLocalizedName, CFTimeZoneCopySystem, CFTimeZoneCreate, CFTimeZoneCreateWithName, CFTimeZoneCreateWithTimeIntervalFromGMT, CFTimeZoneGetData, CFTimeZoneGetDaylightSavingTimeOffset, CFTimeZoneGetName, CFTimeZoneGetNextDaylightSavingTimeTransition, CFTimeZoneGetSecondsFromGMT, CFTimeZoneGetTypeID, CFTimeZoneIsDaylightSavingTime, CFTimeZoneResetSystem, CFTimeZoneSetAbbreviationDictionary, CFTimeZoneSetDefault, CFTreeAppendChild, CFTreeCreate, CFTreeFindRoot, CFTreeGetChildAtIndex, CFTreeGetChildCount, CFTreeGetContext, CFTreeGetFirstChild, CFTreeGetNextSibling, CFTreeGetParent, CFTreeGetTypeID, CFTreeInsertSibling, CFTreePrependChild, CFTreeRemove, CFTreeRemoveAllChildren, CFTreeSetContext, CFURLCanBeDecomposed, CFURLClearResourcePropertyCache, CFURLClearResourcePropertyCacheForKey, CFURLCopyAbsoluteURL, CFURLCopyFileSystemPath, CFURLCopyFragment, CFURLCopyHostName, CFURLCopyLastPathComponent, CFURLCopyNetLocation, CFURLCopyParameterString, CFURLCopyPassword, CFURLCopyPath, CFURLCopyPathExtension, CFURLCopyQueryString, CFURLCopyResourcePropertiesForKeys, CFURLCopyResourcePropertyForKey, CFURLCopyResourceSpecifier, CFURLCopyScheme, CFURLCopyStrictPath, CFURLCopyUserName, CFURLCreateAbsoluteURLWithBytes, CFURLCreateBookmarkData, CFURLCreateBookmarkDataFromFile, CFURLCreateByResolvingBookmarkData, CFURLCreateCopyAppendingPathComponent, CFURLCreateCopyAppendingPathExtension, CFURLCreateCopyDeletingLastPathComponent, CFURLCreateCopyDeletingPathExtension, CFURLCreateData, CFURLCreateFilePathURL, CFURLCreateFileReferenceURL, CFURLCreateFromFileSystemRepresentation, CFURLCreateFromFileSystemRepresentationRelativeToBase, CFURLCreateResourcePropertiesForKeysFromBookmarkData, CFURLCreateResourcePropertyForKeyFromBookmarkData, CFURLCreateStringByAddingPercentEscapes, CFURLCreateStringByReplacingPercentEscapes, CFURLCreateStringByReplacingPercentEscapesUsingEncoding, CFURLCreateWithBytes, CFURLCreateWithFileSystemPath, CFURLCreateWithFileSystemPathRelativeToBase, CFURLCreateWithString, CFURLEnumeratorCreateForDirectoryURL, CFURLEnumeratorCreateForMountedVolumes, CFURLEnumeratorGetDescendentLevel, CFURLEnumeratorGetTypeID, CFURLEnumeratorSkipDescendents, CFURLGetBaseURL, CFURLGetByteRangeForComponent, CFURLGetBytes, CFURLGetFileSystemRepresentation, CFURLGetPortNumber, CFURLGetString, CFURLGetTypeID, CFURLHasDirectoryPath, CFURLIsFileReferenceURL, CFURLResourceIsReachable, CFURLSetResourcePropertiesForKeys, CFURLSetResourcePropertyForKey, CFURLSetTemporaryResourcePropertyForKey, CFURLStartAccessingSecurityScopedResource, CFURLStopAccessingSecurityScopedResource, CFURLWriteBookmarkDataToFile, CFUUIDCreate, CFUUIDCreateFromString, CFUUIDCreateFromUUIDBytes, CFUUIDCreateString, CFUUIDCreateWithBytes, CFUUIDGetConstantUUIDWithBytes, CFUUIDGetTypeID, CFUUIDGetUUIDBytes, CFWriteStreamCanAcceptBytes, CFWriteStreamClose, CFWriteStreamCopyDispatchQueue, CFWriteStreamCopyError, CFWriteStreamCopyProperty, CFWriteStreamCreateWithAllocatedBuffers, CFWriteStreamCreateWithBuffer, CFWriteStreamCreateWithFile, CFWriteStreamGetError, CFWriteStreamGetStatus, CFWriteStreamGetTypeID, CFWriteStreamOpen, CFWriteStreamScheduleWithRunLoop, CFWriteStreamSetDispatchQueue, CFWriteStreamSetProperty, CFWriteStreamUnscheduleFromRunLoop, CFWriteStreamWrite, CFByteOrderBigEndian, CFByteOrderLittleEndian, CFByteOrderUnknown, kCFBundleExecutableArchitectureARM64, kCFBundleExecutableArchitectureI386, kCFBundleExecutableArchitecturePPC64, kCFBundleExecutableArchitecturePPC, kCFBundleExecutableArchitectureX86_64, kCFCalendarComponentsWrap, kCFFileDescriptorReadCallBack, kCFFileDescriptorWriteCallBack, kCFMessagePortBecameInvalidError, kCFMessagePortIsInvalid, kCFMessagePortReceiveTimeout, kCFMessagePortSendTimeout, kCFMessagePortSuccess, kCFMessagePortTransportError, kCFNotificationDeliverImmediately, kCFNotificationPostToAllSessions, kCFPropertyListReadCorruptError, kCFPropertyListReadStreamError, kCFPropertyListReadUnknownVersionError, kCFPropertyListWriteStreamError, kCFSocketAutomaticallyReenableAcceptCallBack, kCFSocketAutomaticallyReenableDataCallBack, kCFSocketAutomaticallyReenableReadCallBack, kCFSocketAutomaticallyReenableWriteCallBack, kCFSocketCloseOnInvalidate, kCFSocketLeaveErrors, kCFStringTokenizerAttributeLanguage, kCFStringTokenizerAttributeLatinTranscription, kCFStringTokenizerUnitLineBreak, kCFStringTokenizerUnitParagraph, kCFStringTokenizerUnitSentence, kCFStringTokenizerUnitWord, kCFStringTokenizerUnitWordBoundary, kCFAbsoluteTimeIntervalSince1904, kCFAbsoluteTimeIntervalSince1970, kCFAllocatorDefault, kCFAllocatorMalloc, kCFAllocatorMallocZone, kCFAllocatorNull, kCFAllocatorSystemDefault, kCFBooleanFalse, kCFBooleanTrue, kCFBundleDevelopmentRegionKey, kCFBundleExecutableKey, kCFBundleIdentifierKey, kCFBundleInfoDictionaryVersionKey, kCFBundleLocalizationsKey, kCFBundleNameKey, kCFBundleVersionKey, kCFCopyStringBagCallBacks, kCFCopyStringDictionaryKeyCallBacks, kCFCopyStringSetCallBacks, kCFCoreFoundationVersionNumber, kCFErrorDescriptionKey, kCFErrorDomainCocoa, kCFErrorDomainMach, kCFErrorDomainOSStatus, kCFErrorDomainPOSIX, kCFErrorFilePathKey, kCFErrorLocalizedDescriptionKey, kCFErrorLocalizedFailureKey, kCFErrorLocalizedFailureReasonKey, kCFErrorLocalizedRecoverySuggestionKey, kCFErrorURLKey, kCFErrorUnderlyingErrorKey, kCFNotFound, kCFNull, kCFNumberNaN, kCFNumberNegativeInfinity, kCFNumberPositiveInfinity, kCFPlugInDynamicRegisterFunctionKey, kCFPlugInDynamicRegistrationKey, kCFPlugInFactoriesKey, kCFPlugInTypesKey, kCFPlugInUnloadFunctionKey, kCFPreferencesAnyApplication, kCFPreferencesAnyHost, kCFPreferencesAnyUser, kCFPreferencesCurrentApplication, kCFPreferencesCurrentHost, kCFPreferencesCurrentUser, kCFSocketCommandKey, kCFSocketErrorKey, kCFSocketNameKey, kCFSocketRegisterCommand, kCFSocketResultKey, kCFSocketRetrieveCommand, kCFSocketValueKey, kCFStreamErrorDomainSOCKS, kCFStreamErrorDomainSSL, kCFStreamPropertySOCKSPassword, kCFStreamPropertySOCKSProxy, kCFStreamPropertySOCKSProxyHost, kCFStreamPropertySOCKSProxyPort, kCFStreamPropertySOCKSUser, kCFStreamPropertySOCKSVersion, kCFStreamPropertyShouldCloseNativeSocket, kCFStreamPropertySocketSecurityLevel, kCFStreamSocketSOCKSVersion4, kCFStreamSocketSOCKSVersion5, kCFStreamSocketSecurityLevelNegotiatedSSL, kCFStreamSocketSecurityLevelNone, kCFStreamSocketSecurityLevelSSLv2, kCFStreamSocketSecurityLevelSSLv3, kCFStreamSocketSecurityLevelTLSv1, kCFStringBinaryHeapCallBacks, kCFStringTransformFullwidthHalfwidth, kCFStringTransformHiraganaKatakana, kCFStringTransformLatinArabic, kCFStringTransformLatinCyrillic, kCFStringTransformLatinGreek, kCFStringTransformLatinHangul, kCFStringTransformLatinHebrew, kCFStringTransformLatinHiragana, kCFStringTransformLatinKatakana, kCFStringTransformLatinThai, kCFStringTransformMandarinLatin, kCFStringTransformStripCombiningMarks, kCFStringTransformStripDiacritics, kCFStringTransformToLatin, kCFStringTransformToUnicodeName, kCFStringTransformToXMLHex, kCFTypeArrayCallBacks, kCFTypeBagCallBacks, kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks, kCFTypeSetCallBacks, kCFURLAddedToDirectoryDateKey, kCFURLAttributeModificationDateKey, kCFURLCanonicalPathKey, kCFURLContentAccessDateKey, kCFURLContentModificationDateKey, kCFURLCreationDateKey, kCFURLCustomIconKey, kCFURLDirectoryEntryCountKey, kCFURLDocumentIdentifierKey, kCFURLEffectiveIconKey, kCFURLFileAllocatedSizeKey, kCFURLFileContentIdentifierKey, kCFURLFileIdentifierKey, kCFURLFileProtectionComplete, kCFURLFileProtectionCompleteUnlessOpen, kCFURLFileProtectionCompleteUntilFirstUserAuthentication, kCFURLFileProtectionCompleteWhenUserInactive, kCFURLFileProtectionKey, kCFURLFileProtectionNone, kCFURLFileResourceIdentifierKey, kCFURLFileResourceTypeBlockSpecial, kCFURLFileResourceTypeCharacterSpecial, kCFURLFileResourceTypeDirectory, kCFURLFileResourceTypeKey, kCFURLFileResourceTypeNamedPipe, kCFURLFileResourceTypeRegular, kCFURLFileResourceTypeSocket, kCFURLFileResourceTypeSymbolicLink, kCFURLFileResourceTypeUnknown, kCFURLFileSecurityKey, kCFURLFileSizeKey, kCFURLGenerationIdentifierKey, kCFURLHasHiddenExtensionKey, kCFURLIsAliasFileKey, kCFURLIsApplicationKey, kCFURLIsDirectoryKey, kCFURLIsExcludedFromBackupKey, kCFURLIsExecutableKey, kCFURLIsHiddenKey, kCFURLIsMountTriggerKey, kCFURLIsPackageKey, kCFURLIsPurgeableKey, kCFURLIsReadableKey, kCFURLIsRegularFileKey, kCFURLIsSparseKey, kCFURLIsSymbolicLinkKey, kCFURLIsSystemImmutableKey, kCFURLIsUbiquitousItemKey, kCFURLIsUserImmutableKey, kCFURLIsVolumeKey, kCFURLIsWritableKey, kCFURLKeysOfUnsetValuesKey, kCFURLLabelColorKey, kCFURLLabelNumberKey, kCFURLLinkCountKey, kCFURLLocalizedLabelKey, kCFURLLocalizedNameKey, kCFURLLocalizedTypeDescriptionKey, kCFURLMayHaveExtendedAttributesKey, kCFURLMayShareFileContentKey, kCFURLNameKey, kCFURLParentDirectoryURLKey, kCFURLPathKey, kCFURLPreferredIOBlockSizeKey, kCFURLTotalFileAllocatedSizeKey, kCFURLTotalFileSizeKey, kCFURLTypeIdentifierKey, kCFURLUbiquitousItemDownloadingErrorKey, kCFURLUbiquitousItemDownloadingStatusCurrent, kCFURLUbiquitousItemDownloadingStatusDownloaded, kCFURLUbiquitousItemDownloadingStatusKey, kCFURLUbiquitousItemDownloadingStatusNotDownloaded, kCFURLUbiquitousItemHasUnresolvedConflictsKey, kCFURLUbiquitousItemIsDownloadingKey, kCFURLUbiquitousItemIsExcludedFromSyncKey, kCFURLUbiquitousItemIsSyncPausedKey, kCFURLUbiquitousItemIsUploadedKey, kCFURLUbiquitousItemIsUploadingKey, kCFURLUbiquitousItemSupportedSyncControlsKey, kCFURLUbiquitousItemUploadingErrorKey, kCFURLVolumeAvailableCapacityForImportantUsageKey, kCFURLVolumeAvailableCapacityForOpportunisticUsageKey, kCFURLVolumeAvailableCapacityKey, kCFURLVolumeCreationDateKey, kCFURLVolumeIdentifierKey, kCFURLVolumeIsAutomountedKey, kCFURLVolumeIsBrowsableKey, kCFURLVolumeIsEjectableKey, kCFURLVolumeIsEncryptedKey, kCFURLVolumeIsInternalKey, kCFURLVolumeIsJournalingKey, kCFURLVolumeIsLocalKey, kCFURLVolumeIsReadOnlyKey, kCFURLVolumeIsRemovableKey, kCFURLVolumeIsRootFileSystemKey, kCFURLVolumeLocalizedFormatDescriptionKey, kCFURLVolumeLocalizedNameKey, kCFURLVolumeMaximumFileSizeKey, kCFURLVolumeMountFromLocationKey, kCFURLVolumeNameKey, kCFURLVolumeResourceCountKey, kCFURLVolumeSubtypeKey, kCFURLVolumeSupportsAccessPermissionsKey, kCFURLVolumeSupportsAdvisoryFileLockingKey, kCFURLVolumeSupportsCasePreservedNamesKey, kCFURLVolumeSupportsCaseSensitiveNamesKey, kCFURLVolumeSupportsCompressionKey, kCFURLVolumeSupportsExclusiveRenamingKey, kCFURLVolumeSupportsExtendedSecurityKey, kCFURLVolumeSupportsFileCloningKey, kCFURLVolumeSupportsFileProtectionKey, kCFURLVolumeSupportsHardLinksKey, kCFURLVolumeSupportsImmutableFilesKey, kCFURLVolumeSupportsJournalingKey, kCFURLVolumeSupportsPersistentIDsKey, kCFURLVolumeSupportsRenamingKey, kCFURLVolumeSupportsRootDirectoryDatesKey, kCFURLVolumeSupportsSparseFilesKey, kCFURLVolumeSupportsSwapRenamingKey, kCFURLVolumeSupportsSymbolicLinksKey, kCFURLVolumeSupportsVolumeSizesKey, kCFURLVolumeSupportsZeroRunsKey, kCFURLVolumeTotalCapacityKey, kCFURLVolumeTypeNameKey, kCFURLVolumeURLForRemountingKey, kCFURLVolumeURLKey, kCFURLVolumeUUIDStringKey, CF_HAS_TYPED_ALLOCATOR, CGFLOAT_DEFINED, CGFLOAT_EPSILON, CGFLOAT_IS_DOUBLE, CGFLOAT_MAX, CGFLOAT_MIN, COREFOUNDATION_CFPLUGINCOM_SEPARATE, ISA_PTRAUTH_DISCRIMINATOR, kCFCoreFoundationVersionNumber10_0, kCFCoreFoundationVersionNumber10_0_3, kCFCoreFoundationVersionNumber10_10, kCFCoreFoundationVersionNumber10_10_1, kCFCoreFoundationVersionNumber10_10_2, kCFCoreFoundationVersionNumber10_10_3, kCFCoreFoundationVersionNumber10_10_4, kCFCoreFoundationVersionNumber10_10_5, kCFCoreFoundationVersionNumber10_10_Max, kCFCoreFoundationVersionNumber10_11, kCFCoreFoundationVersionNumber10_11_1, kCFCoreFoundationVersionNumber10_11_2, kCFCoreFoundationVersionNumber10_11_3, kCFCoreFoundationVersionNumber10_11_4, kCFCoreFoundationVersionNumber10_11_Max, kCFCoreFoundationVersionNumber10_1, kCFCoreFoundationVersionNumber10_1_1, kCFCoreFoundationVersionNumber10_1_2, kCFCoreFoundationVersionNumber10_1_3, kCFCoreFoundationVersionNumber10_1_4, kCFCoreFoundationVersionNumber10_2, kCFCoreFoundationVersionNumber10_2_1, kCFCoreFoundationVersionNumber10_2_2, kCFCoreFoundationVersionNumber10_2_3, kCFCoreFoundationVersionNumber10_2_4, kCFCoreFoundationVersionNumber10_2_5, kCFCoreFoundationVersionNumber10_2_6, kCFCoreFoundationVersionNumber10_2_7, kCFCoreFoundationVersionNumber10_2_8, kCFCoreFoundationVersionNumber10_3, kCFCoreFoundationVersionNumber10_3_1, kCFCoreFoundationVersionNumber10_3_2, kCFCoreFoundationVersionNumber10_3_3, kCFCoreFoundationVersionNumber10_3_4, kCFCoreFoundationVersionNumber10_3_5, kCFCoreFoundationVersionNumber10_3_6, kCFCoreFoundationVersionNumber10_3_7, kCFCoreFoundationVersionNumber10_3_8, kCFCoreFoundationVersionNumber10_3_9, kCFCoreFoundationVersionNumber10_4, kCFCoreFoundationVersionNumber10_4_10, kCFCoreFoundationVersionNumber10_4_11, kCFCoreFoundationVersionNumber10_4_1, kCFCoreFoundationVersionNumber10_4_2, kCFCoreFoundationVersionNumber10_4_3, kCFCoreFoundationVersionNumber10_4_4_Intel, kCFCoreFoundationVersionNumber10_4_4_PowerPC, kCFCoreFoundationVersionNumber10_4_5_Intel, kCFCoreFoundationVersionNumber10_4_5_PowerPC, kCFCoreFoundationVersionNumber10_4_6_Intel, kCFCoreFoundationVersionNumber10_4_6_PowerPC, kCFCoreFoundationVersionNumber10_4_7, kCFCoreFoundationVersionNumber10_4_8, kCFCoreFoundationVersionNumber10_4_9, kCFCoreFoundationVersionNumber10_5, kCFCoreFoundationVersionNumber10_5_1, kCFCoreFoundationVersionNumber10_5_2, kCFCoreFoundationVersionNumber10_5_3, kCFCoreFoundationVersionNumber10_5_4, kCFCoreFoundationVersionNumber10_5_5, kCFCoreFoundationVersionNumber10_5_6, kCFCoreFoundationVersionNumber10_5_7, kCFCoreFoundationVersionNumber10_5_8, kCFCoreFoundationVersionNumber10_6, kCFCoreFoundationVersionNumber10_6_1, kCFCoreFoundationVersionNumber10_6_2, kCFCoreFoundationVersionNumber10_6_3, kCFCoreFoundationVersionNumber10_6_4, kCFCoreFoundationVersionNumber10_6_5, kCFCoreFoundationVersionNumber10_6_6, kCFCoreFoundationVersionNumber10_6_7, kCFCoreFoundationVersionNumber10_6_8, kCFCoreFoundationVersionNumber10_7, kCFCoreFoundationVersionNumber10_7_1, kCFCoreFoundationVersionNumber10_7_2, kCFCoreFoundationVersionNumber10_7_3, kCFCoreFoundationVersionNumber10_7_4, kCFCoreFoundationVersionNumber10_7_5, kCFCoreFoundationVersionNumber10_8, kCFCoreFoundationVersionNumber10_8_1, kCFCoreFoundationVersionNumber10_8_2, kCFCoreFoundationVersionNumber10_8_3, kCFCoreFoundationVersionNumber10_8_4, kCFCoreFoundationVersionNumber10_9, kCFCoreFoundationVersionNumber10_9_1, kCFCoreFoundationVersionNumber10_9_2, kCFCoreFoundationVersionNumber_iOS_4_0, kCFCoreFoundationVersionNumber_iOS_4_1, kCFCoreFoundationVersionNumber_iOS_4_2, kCFCoreFoundationVersionNumber_iOS_4_3, kCFCoreFoundationVersionNumber_iOS_5_0, kCFCoreFoundationVersionNumber_iOS_5_1, kCFCoreFoundationVersionNumber_iOS_6_0, kCFCoreFoundationVersionNumber_iOS_6_1, kCFCoreFoundationVersionNumber_iOS_7_0, kCFCoreFoundationVersionNumber_iOS_7_1, kCFCoreFoundationVersionNumber_iOS_8_0, kCFCoreFoundationVersionNumber_iOS_8_1, kCFCoreFoundationVersionNumber_iOS_8_2, kCFCoreFoundationVersionNumber_iOS_8_3, kCFCoreFoundationVersionNumber_iOS_8_4, kCFCoreFoundationVersionNumber_iOS_8_x_Max, kCFCoreFoundationVersionNumber_iOS_9_0, kCFCoreFoundationVersionNumber_iOS_9_1, kCFCoreFoundationVersionNumber_iOS_9_2, kCFCoreFoundationVersionNumber_iOS_9_3, kCFCoreFoundationVersionNumber_iOS_9_4, kCFCoreFoundationVersionNumber_iOS_9_x_Max, kCFCoreFoundationVersionNumber_iPhoneOS_2_0, kCFCoreFoundationVersionNumber_iPhoneOS_2_1, kCFCoreFoundationVersionNumber_iPhoneOS_2_2, kCFCoreFoundationVersionNumber_iPhoneOS_3_0, kCFCoreFoundationVersionNumber_iPhoneOS_3_1, kCFCoreFoundationVersionNumber_iPhoneOS_3_2, kCFStringEncodingInvalidId };
