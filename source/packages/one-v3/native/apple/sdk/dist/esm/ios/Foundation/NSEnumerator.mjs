import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class NSEnumerator extends SDKHandle{static init(){return $callSDK0(0xec06ae99d5d12,void 0,[])}nextObject(){return $callSDK0(0xaf17176a5073d,this,[])}get allObjects(){return $callSDK0(0x90e846e81807d,this,[])}makeIterator(){return $callSDK0(747281610566822,this,[])}}
registerSDKClass("NSEnumerator",NSEnumerator,{module:"Foundation_b0e1456fef7e4b05",properties:{"allObjects":0x90e846e81807d},methods:{"nextObject":{"id":0xaf17176a5073d},"makeIterator":{"id":747281610566822}}});
export { NSEnumerator };
