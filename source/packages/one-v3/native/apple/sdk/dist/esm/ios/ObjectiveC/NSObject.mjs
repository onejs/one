import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class NSObject extends SDKHandle{static conforms(protocol){return $callSDK0(0x636e956d63b51,void 0,[protocol])}static debugDescription(){return $callSDK0(0x668bea50a71cd,void 0,[])}static description(){return $callSDK0(0xb5530888f62ea,void 0,[])}static hash(){return $callSDK0(0xb22fb38c46bd3,void 0,[])}static initialize(){return $callSDK0(0xda2cf41cd8ee7,void 0,[])}static isSubclass(aClass){return $callSDK0(0xd09d1af8a85fc,void 0,[aClass])}static load(){return $callSDK0(0x83c7957f67d2b,void 0,[])}static superclass(){return $callSDK0(0xba3c7bacf0a8d,void 0,[])}copy(){return $callSDK0(0x735c50949e02d,this,[])}finalize(){return $callSDK0(0xfaaafd845a4ba,this,[])}static init(){return $callSDK0(505793175226334,void 0,[])}mutableCopy(){return $callSDK0(0x81bb63fffee4b,this,[])}}
registerSDKClass("NSObject",NSObject,{module:"ObjectiveC_b0e1456fef7e4b05",properties:{},methods:{"copy":{"id":0x735c50949e02d},"finalize":{"id":0xfaaafd845a4ba},"mutableCopy":{"id":0x81bb63fffee4b}}});
export { NSObject };
