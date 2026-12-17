import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class NSUUID extends SDKHandle{compare(otherUUID){return $callSDK0(0xa1708ffae53e0,this,[otherUUID])}getBytes(uuid){return $callSDK0(0xea8ac78bbc850,this,[uuid])}static init(){return $callSDK0(0x6826af1034031,void 0,[])}static initUuidBytes(bytes){return $callSDK0(0xed8d5542dadfd,void 0,[bytes])}static initUuidString(string){return $callSDK0(0x527786dfd46a0,void 0,[string])}get uuidString(){return $callSDK0(732598958169292,this,[])}}
registerSDKClass("NSUUID",NSUUID,{module:"Foundation_b0e1456fef7e4b05",properties:{"uuidString":732598958169292},methods:{"compare":{"id":0xa1708ffae53e0},"getBytes":{"id":0xea8ac78bbc850}}});
export { NSUUID };
