import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { Dimension } from "./Dimension.mjs";
import { $callSDK0 } from "./_calls.mjs";
class UnitTemperature extends Dimension{static get celsius(){return $callSDK0(0xa266635e18802,void 0,[])}static get fahrenheit(){return $callSDK0(0xcf424e2e3369e,void 0,[])}static get kelvin(){return $callSDK0(0xa2db966668c60,void 0,[])}static init(forLocale,usage){return $callSDK0(0xc2e6e25c5fd39,void 0,[forLocale,usage])}}
registerSDKClass("NSUnitTemperature",UnitTemperature,{module:"Foundation_b0e1456fef7e4b05",properties:{}});
export { UnitTemperature };
