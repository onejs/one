import{SDKHandle,callSDK,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class DCError extends SDKHandle{static get invalidKey(){return $callSDK0(0x9001e5e2a5af0,void 0,[])}static get errorDomain(){return $callSDK0(660500621844744,void 0,[])}static get invalidInput(){return $callSDK0(570332011431793,void 0,[])}static get serverUnavailable(){return $callSDK0(408653999363268,void 0,[])}static get featureUnsupported(){return $callSDK0(0x8bd7e13dea415,void 0,[])}static get unknownSystemFailure(){return $callSDK0(0x8fe57119d2006,void 0,[])}}
const DCError_Code={init(rawValue){return $callSDK0(0x81e1d135ef29,void 0,[rawValue])}};
const DCErrorDomain=$callSDK0(0x4095e3357c587,void 0,[]);
registerSDKClass("DeviceCheck.DCError",DCError,{module:"DeviceCheck_b0e1456fef7e4b05",properties:{}});
export { DCError, DCError_Code, DCErrorDomain };
