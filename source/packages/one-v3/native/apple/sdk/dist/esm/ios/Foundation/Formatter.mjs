import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class Formatter extends SDKHandle{attributedString(obj,attrs){return $callSDK0(0xb554c6137aae,this,[obj,attrs])}editingString(obj){return $callSDK0(0x6452d56a955eb,this,[obj])}getObjectValue(string){return $callSDK0(328491165811895,this,[null,string,null])}static init(){return $callSDK0(0xd88eb0ba5e5b,void 0,[])}isPartialStringValid(partialString){return $callSDK0(847098656018642,this,[partialString,null,null])}string(obj){return $callSDK0(555954462713091,this,[obj])}}
const Formatter_Context={init(rawValue){return $callSDK0(323820485739888,void 0,[rawValue])}};
const Formatter_UnitStyle={init(rawValue){return $callSDK0(0x63d620476cc42,void 0,[rawValue])}};
registerSDKClass("NSFormatter",Formatter,{module:"Foundation_b0e1456fef7e4b05",properties:{},methods:{"attributedString":{"id":0xb554c6137aae},"editingString":{"id":0x6452d56a955eb},"getObjectValue":{"id":328491165811895,"args":[null,0,null]},"isPartialStringValid":{"id":847098656018642,"args":[0,null,null]},"string":{"id":555954462713091}}});
export { Formatter, Formatter_Context, Formatter_UnitStyle };
