import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class DispatchObject extends SDKHandle{activate(){return $callSDK0(0xc3a8a73bb9c32,this,[])}resume(){return $callSDK0(397151588878836,this,[])}setTarget(queue){return $callSDK0(907260521044404,this,[queue])}suspend(){return $callSDK0(0xbced72b8467b7,this,[])}}
registerSDKClass("OS_dispatch_object",DispatchObject,{module:"Dispatch_b0e1456fef7e4b05",properties:{},methods:{"activate":{"id":0xc3a8a73bb9c32},"resume":{"id":397151588878836},"setTarget":{"id":907260521044404},"suspend":{"id":0xbced72b8467b7}}});
export { DispatchObject };
