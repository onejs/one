import { $callSDKAsync0 } from "./_calls.mjs";
import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
const LAAccessControlOperation={init(rawValue){return $callSDK0(0xba48834202d4f,void 0,[rawValue])}};
class LAAuthenticationRequirement extends SDKHandle{static biometryFallback(fallback){return $callSDK0(0x4095e0b89c45d,void 0,[fallback])}static get biometryCurrentSet(){return $callSDK0(0x95fba78ffff07,void 0,[])}static get biometry(){return $callSDK0(0xb63625a27006a,void 0,[])}static get default(){return $callSDK0(0x97348f148820b,void 0,[])}static init(){return $callSDK0(0xdb540c793105,void 0,[])}}
class LABiometryFallbackRequirement extends SDKHandle{static get default(){return $callSDK0(0xeea0b187ed2c9,void 0,[])}static get devicePasscode(){return $callSDK0(0x438bb25ee5bcf,void 0,[])}static init(){return $callSDK0(965626775475389,void 0,[])}}
const LABiometryType={get LABiometryNone(){return $callSDK0(0x4c8d4f4504694,void 0,[])},init(rawValue){return $callSDK0(0x7f49bb6f2385c,void 0,[rawValue])}};
const LACompanionType={init(rawValue){return $callSDK0(0xf05877df4adf5,void 0,[rawValue])}};
const LACredentialType={init(rawValue){return $callSDK0(0x8988f293e389f,void 0,[rawValue])}};
class LADomainState extends SDKHandle{get biometry(){return $callSDK0(0xcd1028ff0247c,this,[])}get companion(){return $callSDK0(0x39c46bedcf26d,this,[])}get stateHash(){return $callSDK0(0x6bd19b4e9fa89,this,[])}}
class LADomainStateBiometry extends SDKHandle{get biometryType(){return $callSDK0(0xf0060b16eaad0,this,[])}get stateHash(){return $callSDK0(0xf62dc9be71b49,this,[])}}
class LADomainStateCompanion extends SDKHandle{stateHashFor(companionType){return $callSDK0(87204542867547,this,[companionType])}get stateHash(){return $callSDK0(0x6211057bd3d44,this,[])}get availableCompanionTypes(){return $callSDK0(0x8d25cc0921166,this,[])}}
class LAEnvironment extends SDKHandle{static get currentUser(){return $callSDK0(640906896790839,void 0,[])}addObserver(observer){return $callSDK0(0x94fc81ff412d7,this,[observer],[{"protocol":"c:objc(pl)LAEnvironmentObserver"}])}removeObserver(observer){return $callSDK0(0xad0519af63a22,this,[observer],[{"protocol":"c:objc(pl)LAEnvironmentObserver"}])}get state(){return $callSDK0(0x5477aa403b261,this,[])}}
class LAEnvironment_Mechanism extends SDKHandle{get iconSystemName(){return $callSDK0(0xfe12def2281bb,this,[])}get isUsable(){return $callSDK0(0xf8b573f77bed8,this,[])}get localizedName(){return $callSDK0(592100925891635,this,[])}}
class LAEnvironment_MechanismBiometry extends LAEnvironment_Mechanism{get biometryType(){return $callSDK0(0x426fb90e550cf,this,[])}get builtInSensorInaccessible(){return $callSDK0(0xdae7e6e4b572a,this,[])}get isEnrolled(){return $callSDK0(0xb534fe02bf2df,this,[])}get isLockedOut(){return $callSDK0(0xbad289c7c0b19,this,[])}get stateHash(){return $callSDK0(839228316896119,this,[])}}
class LAEnvironment_MechanismCompanion extends LAEnvironment_Mechanism{get stateHash(){return $callSDK0(0xf8d6816d6f262,this,[])}get type(){return $callSDK0(0xe47a3086ee299,this,[])}}
class LAEnvironment_MechanismUserPassword extends LAEnvironment_Mechanism{get isSet(){return $callSDK0(0x9ce5c2781a9f3,this,[])}}
class LAEnvironment_State extends SDKHandle{get allMechanisms(){return $callSDK0(601805260001717,this,[])}get biometry(){return $callSDK0(0x9543d0722a7e9,this,[])}get companions(){return $callSDK0(0xf4e6737c9affd,this,[])}get userPassword(){return $callSDK0(504952144872648,this,[])}}
class LARight extends SDKHandle{authorize(localizedReason){return $callSDKAsync0(0xa713481b7ad0e,this,[localizedReason])}checkCanAuthorize(){return $callSDKAsync0(0x3cb4c67970c6e,this,[])}deauthorize(){return $callSDKAsync0(750629216377345,this,[])}static init(){return $callSDK0(0xfd0de45724f85,void 0,[])}static initRequirement(requirement){return $callSDK0(0x8279b89103380,void 0,[requirement])}get state(){return $callSDK0(0xd90005cdc888,this,[])}get tag(){return $callSDK0(0xa218299cdf4ff,this,[])}set tag(value){$callSDK0(612403530179739,this,[value])}}
class LAPersistedRight extends LARight{get key(){return $callSDK0(0xff4aa3aa8661d,this,[])}get secret(){return $callSDK0(784427923055906,this,[])}}
const LAPolicy={init(rawValue){return $callSDK0(0x3cd2d98267ec5,void 0,[rawValue])}};
class LAPrivateKey extends SDKHandle{canDecrypt(algorithm){return $callSDK0(0x9825be24b5308,this,[algorithm])}canExchangeKeys(algorithm){return $callSDK0(0x9ab85c3e8d2ee,this,[algorithm])}canSign(algorithm){return $callSDK0(0xc57b664dfcb80,this,[algorithm])}decrypt(data,algorithm){return $callSDKAsync0(0x4261547368af3,this,[data,algorithm])}exchangeKeys(publicKey,algorithm,parameters){return $callSDKAsync0(0xe3ad0ae91197a,this,[publicKey,algorithm,parameters])}sign(data,algorithm){return $callSDKAsync0(0x3e3394471a239,this,[data,algorithm])}get publicKey(){return $callSDK0(0x76537ab1b4c97,this,[])}}
class LAPublicKey extends SDKHandle{canEncrypt(algorithm){return $callSDK0(0xb8d3fc033d2b6,this,[algorithm])}canVerify(algorithm){return $callSDK0(0xe4be12f16ef88,this,[algorithm])}encrypt(data,algorithm){return $callSDKAsync0(0x7d2d7f60a38c5,this,[data,algorithm])}exportBytes(handler){return $callSDK0(0xe6411e73e5205,this,[handler],[{"callback":{"out":[]}}])}verify(signedData,signature,algorithm){return $callSDKAsync0(0xdc4235e47b3c1,this,[signedData,signature,algorithm])}}
const LARight_State={init(rawValue){return $callSDK0(0x96ff685dd2574,void 0,[rawValue])}};
class LARightStore extends SDKHandle{static get shared(){return $callSDK0(0xc98c73266bcbc,void 0,[])}removeAllRights(){return $callSDKAsync0(0xcb65a7471d276,this,[])}removeRight(right){return $callSDKAsync0(0x652b70b23a0aa,this,[right])}removeRightForIdentifier(identifier){return $callSDKAsync0(0xe5bf65c619878,this,[identifier])}right(identifier){return $callSDKAsync0(0xf94beade80e7,this,[identifier])}saveRightIdentifier(right,identifier){return $callSDKAsync0(0x8501e9b10ff2f,this,[right,identifier])}saveRightIdentifierSecret(right,identifier,secret){return $callSDKAsync0(755138354873110,this,[right,identifier,secret])}}
class LASecret extends SDKHandle{loadData(handler){return $callSDK0(0xf0000ba927a30,this,[handler],[{"callback":{"out":[]}}])}}
const LAErrorDomain=$callSDK0(0xaa940d4e912f0,void 0,[]);
const LATouchIDAuthenticationMaximumAllowableReuseDuration=$callSDK0(0xf4e7294a3c19a,void 0,[]);
const kLAAccessControlOperationCreateItem=$callSDK0(0x8644384e51076,void 0,[]);
const kLAAccessControlOperationCreateKey=$callSDK0(0xf0b66d15ec26c,void 0,[]);
const kLAAccessControlOperationUseItem=$callSDK0(697951333994656,void 0,[]);
const kLAAccessControlOperationUseKeyDecrypt=$callSDK0(0xf793909915f6a,void 0,[]);
const kLAAccessControlOperationUseKeyKeyExchange=$callSDK0(0x40f535e49d835,void 0,[]);
const kLAAccessControlOperationUseKeySign=$callSDK0(0xf8157229a33,void 0,[]);
const kLABiometryTypeFaceID=$callSDK0(0xa345e723b914d,void 0,[]);
const kLABiometryTypeNone=$callSDK0(0x9b7158960a5ae,void 0,[]);
const kLABiometryTypeOpticID=$callSDK0(0x414195e380118,void 0,[]);
const kLABiometryTypeTouchID=$callSDK0(0xc80fa7cd91506,void 0,[]);
const kLACompanionTypeMac=$callSDK0(0x5f82f34e8316b,void 0,[]);
const kLACompanionTypeNone=$callSDK0(0x6c650cf18898a,void 0,[]);
const kLACompanionTypeVision=$callSDK0(0x7022d28b3fafa,void 0,[]);
const kLACompanionTypeWatch=$callSDK0(0x4f3a9c46df9ba,void 0,[]);
const kLACredentialSmartCardPIN=$callSDK0(0xd91086a88af2e,void 0,[]);
const kLACredentialTypeApplicationPassword=$callSDK0(684667131871606,void 0,[]);
const kLAErrorAuthenticationFailed=$callSDK0(0xd0b1b110ba36b,void 0,[]);
const kLAErrorBiometryDisconnected=$callSDK0(0xe0475e2c34b48,void 0,[]);
const kLAErrorBiometryNotAvailable=$callSDK0(777656892963318,void 0,[]);
const kLAErrorBiometryNotPaired=$callSDK0(0x6027cc7d9cb1a,void 0,[]);
const kLAErrorCompanionNotAvailable=$callSDK0(338270534632370,void 0,[]);
const kLAErrorDomain=$callSDK0(0xde7710357e006,void 0,[]);
const kLAErrorInvalidContext=$callSDK0(0x71c9e84254988,void 0,[]);
const kLAErrorInvalidDimensions=$callSDK0(0x83377a3d63c47,void 0,[]);
const kLAErrorNotInteractive=$callSDK0(0xcc3f7f3a333cd,void 0,[]);
const kLAErrorTouchIDLockout=$callSDK0(0xca683269f1bad,void 0,[]);
const kLAErrorTouchIDNotAvailable=$callSDK0(0xd648a8652896,void 0,[]);
const kLAErrorTouchIDNotEnrolled=$callSDK0(708502949832118,void 0,[]);
const kLAErrorWatchNotAvailable=$callSDK0(0xf652b2a6f2c72,void 0,[]);
const kLAPolicyDeviceOwnerAuthentication=$callSDK0(0x872ae9ab888dd,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithBiometrics=$callSDK0(0x76c5018984ec2,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithBiometricsOrCompanion=$callSDK0(0xcb49fe53e45fb,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithBiometricsOrWatch=$callSDK0(0xffe52dac75724,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithCompanion=$callSDK0(0x4a7d426485b93,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithWatch=$callSDK0(0x45588e8cd1c6f,void 0,[]);
const kLAPolicyDeviceOwnerAuthenticationWithWristDetection=$callSDK0(4892380107826,void 0,[]);
registerSDKClass("LAAuthenticationRequirement",LAAuthenticationRequirement,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{}});
registerSDKClass("LABiometryFallbackRequirement",LABiometryFallbackRequirement,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{}});
registerSDKClass("LADomainState",LADomainState,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"biometry":0xcd1028ff0247c,"companion":0x39c46bedcf26d,"stateHash":0x6bd19b4e9fa89}});
registerSDKClass("LADomainStateBiometry",LADomainStateBiometry,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"biometryType":0xf0060b16eaad0,"stateHash":0xf62dc9be71b49}});
registerSDKClass("LADomainStateCompanion",LADomainStateCompanion,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"stateHash":0x6211057bd3d44},methods:{"stateHashFor":{"id":87204542867547}}});
registerSDKClass("LAEnvironment",LAEnvironment,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"state":0x5477aa403b261},methods:{"addObserver":{"id":0x94fc81ff412d7,"hints":[{"protocol":"c:objc(pl)LAEnvironmentObserver"}]},"removeObserver":{"id":0xad0519af63a22,"hints":[{"protocol":"c:objc(pl)LAEnvironmentObserver"}]}}});
registerSDKClass("LAEnvironmentMechanism",LAEnvironment_Mechanism,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"iconSystemName":0xfe12def2281bb,"isUsable":0xf8b573f77bed8,"localizedName":592100925891635}});
registerSDKClass("LAEnvironmentMechanismBiometry",LAEnvironment_MechanismBiometry,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"biometryType":0x426fb90e550cf,"builtInSensorInaccessible":0xdae7e6e4b572a,"isEnrolled":0xb534fe02bf2df,"isLockedOut":0xbad289c7c0b19,"stateHash":839228316896119}});
registerSDKClass("LAEnvironmentMechanismCompanion",LAEnvironment_MechanismCompanion,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"stateHash":0xf8d6816d6f262,"type":0xe47a3086ee299}});
registerSDKClass("LAEnvironmentMechanismUserPassword",LAEnvironment_MechanismUserPassword,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"isSet":0x9ce5c2781a9f3}});
registerSDKClass("LAEnvironmentState",LAEnvironment_State,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"allMechanisms":601805260001717,"biometry":0x9543d0722a7e9,"companions":0xf4e6737c9affd,"userPassword":504952144872648}});
registerSDKClass("LARight",LARight,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"state":0xd90005cdc888,"tag":0xa218299cdf4ff},methods:{authorize:{id:0xa713481b7ad0e},checkCanAuthorize:{id:0x3cb4c67970c6e},deauthorize:{id:750629216377345}}});
registerSDKClass("LAPersistedRight",LAPersistedRight,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"key":0xff4aa3aa8661d,"secret":784427923055906}});
registerSDKClass("LAPrivateKey",LAPrivateKey,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{"publicKey":0x76537ab1b4c97},methods:{"canDecrypt":{"id":0x9825be24b5308},"canExchangeKeys":{"id":0x9ab85c3e8d2ee},"canSign":{"id":0xc57b664dfcb80},decrypt:{id:0x4261547368af3},exchangeKeys:{id:0xe3ad0ae91197a},sign:{id:0x3e3394471a239}}});
registerSDKClass("LAPublicKey",LAPublicKey,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{},methods:{"canEncrypt":{"id":0xb8d3fc033d2b6},"canVerify":{"id":0xe4be12f16ef88},encrypt:{id:0x7d2d7f60a38c5},"exportBytes":{"id":0xe6411e73e5205,"hints":[{"callback":{"out":[]}}]},verify:{id:0xdc4235e47b3c1}}});
registerSDKClass("LARightStore",LARightStore,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{},methods:{removeAllRights:{id:0xcb65a7471d276},removeRight:{id:0x652b70b23a0aa},removeRightForIdentifier:{id:0xe5bf65c619878},right:{id:0xf94beade80e7},saveRightIdentifier:{id:0x8501e9b10ff2f},saveRightIdentifierSecret:{id:755138354873110}}});
registerSDKClass("LASecret",LASecret,{module:"LocalAuthentication_b0e1456fef7e4b05",properties:{},methods:{"loadData":{"id":0xf0000ba927a30,"hints":[{"callback":{"out":[]}}]}}});
export { LAAccessControlOperation, LAAuthenticationRequirement, LABiometryFallbackRequirement, LABiometryType, LACompanionType, LACredentialType, LADomainState, LADomainStateBiometry, LADomainStateCompanion, LAEnvironment, LAEnvironment_Mechanism, LAEnvironment_MechanismBiometry, LAEnvironment_MechanismCompanion, LAEnvironment_MechanismUserPassword, LAEnvironment_State, LARight, LAPersistedRight, LAPolicy, LAPrivateKey, LAPublicKey, LARight_State, LARightStore, LASecret, LAErrorDomain, LATouchIDAuthenticationMaximumAllowableReuseDuration, kLAAccessControlOperationCreateItem, kLAAccessControlOperationCreateKey, kLAAccessControlOperationUseItem, kLAAccessControlOperationUseKeyDecrypt, kLAAccessControlOperationUseKeyKeyExchange, kLAAccessControlOperationUseKeySign, kLABiometryTypeFaceID, kLABiometryTypeNone, kLABiometryTypeOpticID, kLABiometryTypeTouchID, kLACompanionTypeMac, kLACompanionTypeNone, kLACompanionTypeVision, kLACompanionTypeWatch, kLACredentialSmartCardPIN, kLACredentialTypeApplicationPassword, kLAErrorAuthenticationFailed, kLAErrorBiometryDisconnected, kLAErrorBiometryNotAvailable, kLAErrorBiometryNotPaired, kLAErrorCompanionNotAvailable, kLAErrorDomain, kLAErrorInvalidContext, kLAErrorInvalidDimensions, kLAErrorNotInteractive, kLAErrorTouchIDLockout, kLAErrorTouchIDNotAvailable, kLAErrorTouchIDNotEnrolled, kLAErrorWatchNotAvailable, kLAPolicyDeviceOwnerAuthentication, kLAPolicyDeviceOwnerAuthenticationWithBiometrics, kLAPolicyDeviceOwnerAuthenticationWithBiometricsOrCompanion, kLAPolicyDeviceOwnerAuthenticationWithBiometricsOrWatch, kLAPolicyDeviceOwnerAuthenticationWithCompanion, kLAPolicyDeviceOwnerAuthenticationWithWatch, kLAPolicyDeviceOwnerAuthenticationWithWristDetection };
