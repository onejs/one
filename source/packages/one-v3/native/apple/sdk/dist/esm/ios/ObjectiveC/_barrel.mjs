import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class NSZone extends SDKHandle{}
const objc_AssociationPolicy={init(rawValue){return $callSDK0(0x859b335d05fa4,void 0,[rawValue])}};
class objc_method_description extends SDKHandle{get types(){return $callSDK0(0xc4547ee7c238f,this,[])}set types(value){$callSDK0(462659256795717,this,[value])}static init(){return $callSDK0(0x6423d9c77df76,void 0,[])}}
class objc_object extends SDKHandle{get isa(){return $callSDK0(0x6649c03bf262c,this,[])}set isa(value){$callSDK0(0x72d113d64a70e,this,[value])}static init(isa){return $callSDK0(0x5025df0d64e53,void 0,[isa])}}
class objc_property_attribute_t extends SDKHandle{get name(){return $callSDK0(0xfdfee852170f4,this,[])}set name(value){$callSDK0(0xb4158f9ef5f0a,this,[value])}get value(){return $callSDK0(386370784531015,this,[])}set value(value){$callSDK0(289254837464074,this,[value])}static init(name,value){return $callSDK0(38284584817915,void 0,[name,value])}}
class objc_super extends SDKHandle{get receiver(){return $callSDK0(0x73c6f27fa0c8d,this,[])}set receiver(value){$callSDK0(0xe59fdda3b0a93,this,[value])}get super_class(){return $callSDK0(0x5f4ddcd88027e,this,[])}set super_class(value){$callSDK0(325642937527190,this,[value])}static init(receiver,super_class){return $callSDK0(0xc54b5580b81ca,void 0,[receiver,super_class])}}
class ObjCBool extends SDKHandle{get description(){return $callSDK0(0xba6c4d9237982,this,[])}get customMirror(){return $callSDK0(0xd7d284c24b1de,this,[])}static initBooleanLiteral(value){return $callSDK0(0x554fb94491b90,void 0,[value])}get boolValue(){return $callSDK0(0x476a718dd7ded,this,[])}static init(value){return $callSDK0(0x9c3ac5859bf85,void 0,[value])}}
class ObjCClassList extends SDKHandle{makeIterator(){return $callSDK0(0x58b9a76188167,this,[])}}
class ObjCClassList_Iterator extends SDKHandle{next(){return $callSDK0(0x834a621ac378e,this,[])}}
class ObjCEnumerationImage extends SDKHandle{}
class Protocol extends SDKHandle{}
class Selector extends SDKHandle{get description(){return $callSDK0(0x8e9c8603b46d4,this,[])}get customMirror(){return $callSDK0(0x6c2d7df286a70,this,[])}static initStringLiteral(value){return $callSDK0(0x422df18324e11,void 0,[value])}static init(str){return $callSDK0(0xf993f2b7e4348,void 0,[str])}}
function class_addIvar(cls,name,size,alignment,types){return $callSDK0(0xc2d20cffbf415,void 0,[cls,name,size,alignment,types])}
function class_addProperty(cls,name,attributes,attributeCount){return $callSDK0(620637014934385,void 0,[cls,name,attributes,attributeCount])}
function class_addProtocol(cls,protocol){return $callSDK0(0x7326e9dacd8ff,void 0,[cls,protocol])}
function class_conformsToProtocol(cls,protocol){return $callSDK0(828033252107408,void 0,[cls,protocol])}
function class_copyIvarList(cls,outCount){return $callSDK0(0x5c030c96da6e,void 0,[cls,outCount])}
function class_copyMethodList(cls,outCount){return $callSDK0(0xa31ae7baa0298,void 0,[cls,outCount])}
function class_copyPropertyList(cls,outCount){return $callSDK0(0xe2b4d72d4b967,void 0,[cls,outCount])}
function class_createInstance(cls,extraBytes){return $callSDK0(53625269681866,void 0,[cls,extraBytes])}
function class_getClassVariable(cls,name){return $callSDK0(0xe2f15b0fe9ff6,void 0,[cls,name])}
function class_getImageName(cls){return $callSDK0(801635590532819,void 0,[cls])}
function class_getInstanceSize(cls){return $callSDK0(0x72bff55f7ac9d,void 0,[cls])}
function class_getInstanceVariable(cls,name){return $callSDK0(0x84b0de96d0775,void 0,[cls,name])}
function class_getIvarLayout(cls){return $callSDK0(0x4e62ec105b63a,void 0,[cls])}
function class_getName(cls){return $callSDK0(0x811965b2d17c,void 0,[cls])}
function class_getProperty(cls,name){return $callSDK0(0xbd8806c6b6c67,void 0,[cls,name])}
function class_getSuperclass(cls){return $callSDK0(0xb7fa80303e0a8,void 0,[cls])}
function class_getVersion(cls){return $callSDK0(0xfb473d69286f0,void 0,[cls])}
function class_getWeakIvarLayout(cls){return $callSDK0(0xd4fb158b31d00,void 0,[cls])}
function class_isMetaClass(cls){return $callSDK0(0xa198af324435d,void 0,[cls])}
function class_replaceProperty(cls,name,attributes,attributeCount){return $callSDK0(0xcf8ceb17cd197,void 0,[cls,name,attributes,attributeCount])}
function class_setIvarLayout(cls,layout){return $callSDK0(0xafbd9827f35dc,void 0,[cls,layout])}
function class_setVersion(cls,version){return $callSDK0(0xe2ab28b8df73f,void 0,[cls,version])}
function class_setWeakIvarLayout(cls,layout){return $callSDK0(742482082889854,void 0,[cls,layout])}
function imp_getBlock(anImp){return $callSDK0(0xfc5129328d6fc,void 0,[anImp])}
function imp_implementationWithBlock(block){return $callSDK0(0xf921d58cc6e42,void 0,[block])}
function imp_removeBlock(anImp){return $callSDK0(0x453b73a081bd9,void 0,[anImp])}
function ivar_getName(v){return $callSDK0(916062702432255,void 0,[v])}
function ivar_getOffset(v){return $callSDK0(0x5c7da797f4db2,void 0,[v])}
function ivar_getTypeEncoding(v){return $callSDK0(0xdaada3b1205a5,void 0,[v])}
function method_copyArgumentType(m,index){return $callSDK0(0xbc172d34d00b0,void 0,[m,index])}
function method_copyReturnType(m){return $callSDK0(415508294346645,void 0,[m])}
function method_exchangeImplementations(m1,m2){return $callSDK0(0xd16ac81667d6b,void 0,[m1,m2])}
function method_getArgumentType(m,index,dst,dst_len){return $callSDK0(0x6c19c55f97c2a,void 0,[m,index,dst,dst_len])}
function method_getDescription(m){return $callSDK0(0x6b24bd6896789,void 0,[m])}
function method_getImplementation(m){return $callSDK0(0xd4e0aa596713b,void 0,[m])}
function method_getNumberOfArguments(m){return $callSDK0(0xa285368d44995,void 0,[m])}
function method_getReturnType(m,dst,dst_len){return $callSDK0(0xe64a8c0c1fe14,void 0,[m,dst,dst_len])}
function method_getTypeEncoding(m){return $callSDK0(739676073547643,void 0,[m])}
function method_setImplementation(m,imp){return $callSDK0(0xb5c81513a859,void 0,[m,imp])}
function objc_allocateClassPair(superclass,name,extraBytes){return $callSDK0(0x69b675a9d694,void 0,[superclass,name,extraBytes])}
function objc_allocateProtocol(name){return $callSDK0(0x8f5b41dd558dd,void 0,[name])}
function objc_assertRegisteredThreadWithCollector(){return $callSDK0(987111497841595,void 0,[])}
function objc_begin_catch(exc_buf){return $callSDK0(0x60c06ccd9f12c,void 0,[exc_buf])}
function objc_clear_stack(options){return $callSDK0(0x59b0553ea6854,void 0,[options])}
function objc_collect(options){return $callSDK0(451357064472862,void 0,[options])}
function objc_collectingEnabled(){return $callSDK0(0x7e7fd4a9f895c,void 0,[])}
function objc_collecting_enabled(){return $callSDK0(871036067824081,void 0,[])}
function objc_disposeClassPair(cls){return $callSDK0(0xdb8b59bac4805,void 0,[cls])}
function objc_duplicateClass(original,name,extraBytes){return $callSDK0(19271895162071,void 0,[original,name,extraBytes])}
function objc_end_catch(){return $callSDK0(0x7e8204c46f473,void 0,[])}
function objc_enumerationMutation(obj){return $callSDK0(639773943623930,void 0,[obj])}
function objc_exception_rethrow(){return $callSDK0(0xc0f44411c443b,void 0,[])}
function objc_exception_throw(exception){return $callSDK0(67881485392579,void 0,[exception])}
function objc_finalizeOnMainThread(cls){return $callSDK0(0x988a5512fd812,void 0,[cls])}
function objc_getAssociatedObject(object,key){return $callSDK0(0xb5b7a795998a,void 0,[object,key])}
function objc_getClass(name){return $callSDK0(0x50cd5dae6fe12,void 0,[name])}
function objc_getMetaClass(name){return $callSDK0(0x6932b5aa777c8,void 0,[name])}
function objc_getProtocol(name){return $callSDK0(0xd1419c79fcd7,void 0,[name])}
function objc_getRequiredClass(name){return $callSDK0(0xbf6ab066a5ed4,void 0,[name])}
function objc_is_finalized(ptr){return $callSDK0(0xd818122120a52,void 0,[ptr])}
function objc_loadWeak(){return $callSDK0(0xe715c8ead5f75,void 0,[null])}
function objc_lookUpClass(name){return $callSDK0(0x78929fa24e2e2,void 0,[name])}
function objc_memmove_collectable(dst,src,size){return $callSDK0(349250738478208,void 0,[dst,src,size])}
function objc_registerClassPair(cls){return $callSDK0(0x9cb34d35660f7,void 0,[cls])}
function objc_registerProtocol(proto){return $callSDK0(828545917560713,void 0,[proto])}
function objc_registerThreadWithCollector(){return $callSDK0(0xafa82aaf37ce8,void 0,[])}
function objc_removeAssociatedObjects(object){return $callSDK0(0x9adc2a7be3f5b,void 0,[object])}
function objc_setAssociatedObject(object,key,value,policy){return $callSDK0(0xdc5cf3692aabf,void 0,[object,key,value,policy])}
function objc_setCollectionRatio(ratio){return $callSDK0(398886129745514,void 0,[ratio])}
function objc_setCollectionThreshold(threshold){return $callSDK0(0xd43ae68b2c34a,void 0,[threshold])}
function objc_setForwardHandler(fwd,fwd_stret){return $callSDK0(0x9dd51857f189c,void 0,[fwd,fwd_stret])}
function objc_set_collection_ratio(ratio){return $callSDK0(0x5960dd0fc4603,void 0,[ratio])}
function objc_set_collection_threshold(threshold){return $callSDK0(0xd540805184fd,void 0,[threshold])}
function objc_startCollectorThread(){return $callSDK0(353549031159991,void 0,[])}
function objc_start_collector_thread(){return $callSDK0(743680284631851,void 0,[])}
function objc_storeWeak(obj){return $callSDK0(0xe6d2c26a2ede6,void 0,[null,obj])}
function objc_terminate(){return $callSDK0(0x5147c996688fd,void 0,[])}
function objc_unregisterThreadWithCollector(){return $callSDK0(0x95966f3295d56,void 0,[])}
function object_getClass(obj){return $callSDK0(0xb1878aadf2f35,void 0,[obj])}
function object_getClassName(obj){return $callSDK0(541059608278798,void 0,[obj])}
function object_getIndexedIvars(obj){return $callSDK0(0x6e164de2818c0,void 0,[obj])}
function object_getIvar(obj,ivar){return $callSDK0(0x9b996cbe15aba,void 0,[obj,ivar])}
function object_isClass(obj){return $callSDK0(0x99dfb7dca2c4e,void 0,[obj])}
function object_setClass(obj,cls){return $callSDK0(0x9d25374190c4e,void 0,[obj,cls])}
function object_setIvar(obj,ivar,value){return $callSDK0(31612927978839,void 0,[obj,ivar,value])}
function object_setIvarWithStrongDefault(obj,ivar,value){return $callSDK0(0xd63c48212006c,void 0,[obj,ivar,value])}
function property_copyAttributeList(property,outCount){return $callSDK0(0x7500ee486f9df,void 0,[property,outCount])}
function property_copyAttributeValue(property,attributeName){return $callSDK0(0xc2b7ce35d49a9,void 0,[property,attributeName])}
function property_getAttributes(property){return $callSDK0(0x4fd47feee7c57,void 0,[property])}
function property_getName(property){return $callSDK0(0x831d7349f3796,void 0,[property])}
function protocol_addProperty(proto,name,attributes,attributeCount,isRequiredProperty,isInstanceProperty){return $callSDK0(0x73d6a0f9e2031,void 0,[proto,name,attributes,attributeCount,isRequiredProperty,isInstanceProperty])}
function protocol_addProtocol(proto,addition){return $callSDK0(413031412216197,void 0,[proto,addition])}
function protocol_conformsToProtocol(proto,other){return $callSDK0(0xae7d45eecf39f,void 0,[proto,other])}
function protocol_copyMethodDescriptionList(proto,isRequiredMethod,isInstanceMethod,outCount){return $callSDK0(0xbc81dcc680e92,void 0,[proto,isRequiredMethod,isInstanceMethod,outCount])}
function protocol_copyPropertyList(proto,outCount){return $callSDK0(639964326209097,void 0,[proto,outCount])}
function protocol_copyPropertyList2(proto,outCount,isRequiredProperty,isInstanceProperty){return $callSDK0(749659055412299,void 0,[proto,outCount,isRequiredProperty,isInstanceProperty])}
function protocol_getName(proto){return $callSDK0(0x779a8d6fcc328,void 0,[proto])}
function protocol_getProperty(proto,name,isRequiredProperty,isInstanceProperty){return $callSDK0(605449388401978,void 0,[proto,name,isRequiredProperty,isInstanceProperty])}
function protocol_isEqual(proto,other){return $callSDK0(804465199981960,void 0,[proto,other])}
function autoreleasepool(body){return $callSDK0(0x9bdf65ad023e1,void 0,[body],[{"callback":{"out":[]}}],true)}
function objc_enumerateClasses(fromImage,matchingNamePrefix,conformingTo,subclassing){return $callSDK0(0x4eb7cdce1af59,void 0,[fromImage,matchingNamePrefix,conformingTo,subclassing])}
const OBJC_CLEAR_RESIDENT_STACK=$callSDK0(0x4abb68ba33459,void 0,[]);
const OBJC_COLLECT_IF_NEEDED=$callSDK0(0xa42721a62cec5,void 0,[]);
const OBJC_EXHAUSTIVE_COLLECTION=$callSDK0(893692784619489,void 0,[]);
const OBJC_FULL_COLLECTION=$callSDK0(0x90d38c01bc0f8,void 0,[]);
const OBJC_GENERATIONAL_COLLECTION=$callSDK0(0xd93b3590ecb07,void 0,[]);
const OBJC_RATIO_COLLECTION=$callSDK0(802720438430311,void 0,[]);
const OBJC_WAIT_UNTIL_DONE=$callSDK0(0x749871d0a13ae,void 0,[]);
const OBJC_SYNC_NOT_OWNING_THREAD_ERROR=$callSDK0(561505937166990,void 0,[]);
const OBJC_SYNC_SUCCESS=$callSDK0(673942859103579,void 0,[]);
const NSIntegerMax=$callSDK0(0x3ea6f74d7a72a,void 0,[]);
const NS_ENFORCE_NSOBJECT_DESIGNATED_INITIALIZER=$callSDK0(0xaf0c85c6dcb37,void 0,[]);
const OBJC_ADDLOADIMAGEFUNC_DEFINED=$callSDK0(0xabe1c3108143c,void 0,[]);
const OBJC_API_VERSION=$callSDK0(0xc46dcfc8320f,void 0,[]);
const OBJC_BOOL_IS_BOOL=$callSDK0(0xf6be6d891ce49,void 0,[]);
const OBJC_GETCLASSHOOK_DEFINED=$callSDK0(3816229529399e3,void 0,[]);
const OBJC_NO_GC=$callSDK0(0xa56c41ec3e0b8,void 0,[]);
const OBJC_NO_GC_API=$callSDK0(0xd5ee142a62e6c,void 0,[]);
const OBJC_OLD_DISPATCH_PROTOTYPES=$callSDK0(552262588437291,void 0,[]);
const OBJC_REALIZECLASSFROMSWIFT_DEFINED=$callSDK0(0xcf5e2dbeed5f7,void 0,[]);
const OBJC_SETHOOK_LAZYCLASSNAMER_DEFINED=$callSDK0(0x8323a8c43326b,void 0,[]);
registerSDKClass("ObjectiveC.NSZone",NSZone,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.objc_method_description",objc_method_description,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.objc_object",objc_object,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.objc_property_attribute_t",objc_property_attribute_t,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.objc_super",objc_super,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.ObjCBool",ObjCBool,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.ObjCClassList",ObjCClassList,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{},methods:{"makeIterator":{"id":0x58b9a76188167}}});
registerSDKClass("ObjectiveC.ObjCClassList.Iterator",ObjCClassList_Iterator,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{},methods:{"next":{"id":0x834a621ac378e}}});
registerSDKClass("ObjectiveC.ObjCEnumerationImage",ObjCEnumerationImage,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("Protocol",Protocol,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
registerSDKClass("ObjectiveC.Selector",Selector,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{}});
export { NSZone, objc_AssociationPolicy, objc_method_description, objc_object, objc_property_attribute_t, objc_super, ObjCBool, ObjCClassList, ObjCClassList_Iterator, ObjCEnumerationImage, Protocol, Selector, class_addIvar, class_addProperty, class_addProtocol, class_conformsToProtocol, class_copyIvarList, class_copyMethodList, class_copyPropertyList, class_createInstance, class_getClassVariable, class_getImageName, class_getInstanceSize, class_getInstanceVariable, class_getIvarLayout, class_getName, class_getProperty, class_getSuperclass, class_getVersion, class_getWeakIvarLayout, class_isMetaClass, class_replaceProperty, class_setIvarLayout, class_setVersion, class_setWeakIvarLayout, imp_getBlock, imp_implementationWithBlock, imp_removeBlock, ivar_getName, ivar_getOffset, ivar_getTypeEncoding, method_copyArgumentType, method_copyReturnType, method_exchangeImplementations, method_getArgumentType, method_getDescription, method_getImplementation, method_getNumberOfArguments, method_getReturnType, method_getTypeEncoding, method_setImplementation, objc_allocateClassPair, objc_allocateProtocol, objc_assertRegisteredThreadWithCollector, objc_begin_catch, objc_clear_stack, objc_collect, objc_collectingEnabled, objc_collecting_enabled, objc_disposeClassPair, objc_duplicateClass, objc_end_catch, objc_enumerationMutation, objc_exception_rethrow, objc_exception_throw, objc_finalizeOnMainThread, objc_getAssociatedObject, objc_getClass, objc_getMetaClass, objc_getProtocol, objc_getRequiredClass, objc_is_finalized, objc_loadWeak, objc_lookUpClass, objc_memmove_collectable, objc_registerClassPair, objc_registerProtocol, objc_registerThreadWithCollector, objc_removeAssociatedObjects, objc_setAssociatedObject, objc_setCollectionRatio, objc_setCollectionThreshold, objc_setForwardHandler, objc_set_collection_ratio, objc_set_collection_threshold, objc_startCollectorThread, objc_start_collector_thread, objc_storeWeak, objc_terminate, objc_unregisterThreadWithCollector, object_getClass, object_getClassName, object_getIndexedIvars, object_getIvar, object_isClass, object_setClass, object_setIvar, object_setIvarWithStrongDefault, property_copyAttributeList, property_copyAttributeValue, property_getAttributes, property_getName, protocol_addProperty, protocol_addProtocol, protocol_conformsToProtocol, protocol_copyMethodDescriptionList, protocol_copyPropertyList, protocol_copyPropertyList2, protocol_getName, protocol_getProperty, protocol_isEqual, autoreleasepool, objc_enumerateClasses, OBJC_CLEAR_RESIDENT_STACK, OBJC_COLLECT_IF_NEEDED, OBJC_EXHAUSTIVE_COLLECTION, OBJC_FULL_COLLECTION, OBJC_GENERATIONAL_COLLECTION, OBJC_RATIO_COLLECTION, OBJC_WAIT_UNTIL_DONE, OBJC_SYNC_NOT_OWNING_THREAD_ERROR, OBJC_SYNC_SUCCESS, NSIntegerMax, NS_ENFORCE_NSOBJECT_DESIGNATED_INITIALIZER, OBJC_ADDLOADIMAGEFUNC_DEFINED, OBJC_API_VERSION, OBJC_BOOL_IS_BOOL, OBJC_GETCLASSHOOK_DEFINED, OBJC_NO_GC, OBJC_NO_GC_API, OBJC_OLD_DISPATCH_PROTOTYPES, OBJC_REALIZECLASSFROMSWIFT_DEFINED, OBJC_SETHOOK_LAZYCLASSNAMER_DEFINED };
