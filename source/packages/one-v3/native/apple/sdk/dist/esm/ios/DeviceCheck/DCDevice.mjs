import { $callSDKAsync0 } from "./_calls.mjs";
import{SDKHandle,callSDK,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class DCDevice extends SDKHandle{static get current(){return $callSDK0(0x90fdba7e2d032,void 0,[])}generateToken(){return $callSDKAsync0(0x56aa23578be98,this,[])}static init(){return $callSDK0(0xd7541cb93d330,void 0,[])}get isSupported(){return $callSDK0(318524824658403,this,[])}}
registerSDKClass("DCDevice",DCDevice,{module:"DeviceCheck_b0e1456fef7e4b05",properties:{"isSupported":318524824658403},methods:{generateToken:{id:0x56aa23578be98}}});
export { DCDevice };
