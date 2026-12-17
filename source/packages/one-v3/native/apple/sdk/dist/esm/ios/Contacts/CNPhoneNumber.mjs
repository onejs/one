import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class CNPhoneNumber extends SDKHandle{static new(){return $callSDK0(0xb77106a1e5d45,void 0,[])}static init(){return $callSDK0(0x872906ca1dda2,void 0,[])}static initStringValue(string){return $callSDK0(0xfc452bbb2fa76,void 0,[string])}get stringValue(){return $callSDK0(0xb8226f337d149,this,[])}}
registerSDKClass("CNPhoneNumber",CNPhoneNumber,{module:"Contacts_b0e1456fef7e4b05",properties:{"stringValue":0xb8226f337d149}});
export { CNPhoneNumber };
