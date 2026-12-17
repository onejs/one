import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { Unit } from "./Unit.mjs";
import { $callSDK0 } from "./_calls.mjs";
class Dimension extends Unit{static baseUnit(){return $callSDK0(0xdb2ba7647b4e3,void 0,[])}static initSymbolConverter(symbol,converter){return $callSDK0(0x65d0605396cba,void 0,[symbol,converter])}get converter(){return $callSDK0(0x58ad57ec94c0c,this,[])}static initForLocale(forLocale){return $callSDK0(0x823780fdc2ea7,void 0,[forLocale])}}
registerSDKClass("NSDimension",Dimension,{module:"Foundation_b0e1456fef7e4b05",properties:{"converter":0x58ad57ec94c0c}});
export { Dimension };
