import{SDKHandle,callSDK,callSDKAsync,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class EKObject extends SDKHandle{static init(){return $callSDK0(0x5596033d1e249,void 0,[])}refresh(){return $callSDK0(0xe9cf30037fa67,this,[])}reset(){return $callSDK0(0x94d350a634f43,this,[])}rollback(){return $callSDK0(0xea406b929c93f,this,[])}get hasChanges(){return $callSDK0(0xcb5cf021550d1,this,[])}}
registerSDKClass("EKObject",EKObject,{module:"EventKit_b0e1456fef7e4b05",properties:{"hasChanges":0xcb5cf021550d1},methods:{"refresh":{"id":0xe9cf30037fa67},"reset":{"id":0x94d350a634f43},"rollback":{"id":0xea406b929c93f}}});
export { EKObject };
