import { $callSDKAsync0 } from "./_calls.mjs";
import{SDKHandle,callSDK,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class DCAppAttestService extends SDKHandle{static get shared(){return $callSDK0(0x7d40a70c2234a,void 0,[])}attestKey(keyId,clientDataHash){return $callSDKAsync0(0xe4e24ccfaadca,this,[keyId,clientDataHash])}generateAssertion(keyId,clientDataHash){return $callSDKAsync0(0xf58f10de2cb34,this,[keyId,clientDataHash])}generateKey(){return $callSDKAsync0(335443639889291,this,[])}static init(){return $callSDK0(0x5d7a35b2eaaa8,void 0,[])}get isSupported(){return $callSDK0(0xb161e545cc5cd,this,[])}}
registerSDKClass("DCAppAttestService",DCAppAttestService,{module:"DeviceCheck_b0e1456fef7e4b05",properties:{"isSupported":0xb161e545cc5cd},methods:{attestKey:{id:0xe4e24ccfaadca},generateAssertion:{id:0xf58f10de2cb34},generateKey:{id:335443639889291}}});
export { DCAppAttestService };
