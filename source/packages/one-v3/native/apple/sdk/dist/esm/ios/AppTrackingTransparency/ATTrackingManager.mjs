import { $callSDKAsync0 } from "./_calls.mjs";
import{SDKHandle,callSDK,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class ATTrackingManager extends SDKHandle{static requestTrackingAuthorization(){return $callSDKAsync0(0xa5280e84cafcf,void 0,[])}static get trackingAuthorizationStatus(){return $callSDK0(483006477113776,void 0,[])}}
const ATTrackingManager_AuthorizationStatus={init(rawValue){return $callSDK0(0x506d67ddc9317,void 0,[rawValue])}};
registerSDKClass("ATTrackingManager",ATTrackingManager,{module:"AppTrackingTransparency_b0e1456fef7e4b05",properties:{}});
export { ATTrackingManager, ATTrackingManager_AuthorizationStatus };
