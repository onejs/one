import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class Unit extends SDKHandle{static init(symbol){return $callSDK0(0xfc8018944c926,void 0,[symbol])}get symbol(){return $callSDK0(830421038828658,this,[])}}
registerSDKClass("NSUnit",Unit,{module:"Foundation_b0e1456fef7e4b05",properties:{"symbol":830421038828658}});
export { Unit };
