import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class CNLabeledValue extends SDKHandle{static localizedString(label){return $callSDK0(688940643911740,void 0,[label])}static init(label,value){return $callSDK0(0x651078a2bd1b9,void 0,[label,value])}settingLabel(label){return $callSDK0(0x7bf23a03492ae,this,[label])}get identifier(){return $callSDK0(0x8b18af9149e58,this,[])}get label(){return $callSDK0(0xf326806bb03a,this,[])}get value(){return $callSDK0(0x677a52f8f961c,this,[])}}
registerSDKClass("CNLabeledValue",CNLabeledValue,{module:"Contacts_b0e1456fef7e4b05",properties:{},methods:{"settingLabel":{"id":0x7bf23a03492ae}}});
export { CNLabeledValue };
