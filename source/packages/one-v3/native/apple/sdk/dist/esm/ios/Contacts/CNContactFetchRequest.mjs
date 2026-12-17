import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { CNFetchRequest } from "./CNFetchRequest.mjs";
import { $callSDK0 } from "./_calls.mjs";
class CNContactFetchRequest extends CNFetchRequest{static init(keysToFetch){return $callSDK0(0x8d0fd988e37b8,void 0,[keysToFetch])}get keysToFetch(){return $callSDK0(0x65de92893e55a,this,[])}set keysToFetch(value){$callSDK0(718083516301473,this,[value])}get mutableObjects(){return $callSDK0(0x729fdc20e3bca,this,[])}set mutableObjects(value){$callSDK0(0x8612200fc513e,this,[value])}get predicate(){return $callSDK0(0x8087942f01674,this,[])}set predicate(value){$callSDK0(814836395263996,this,[value])}get sortOrder(){return $callSDK0(0x942e83ec43b29,this,[])}set sortOrder(value){$callSDK0(0x9551b6a895475,this,[value])}get unifyResults(){return $callSDK0(0xd4e465812237,this,[])}set unifyResults(value){$callSDK0(0xf6b9835bea307,this,[value])}}
registerSDKClass("CNContactFetchRequest",CNContactFetchRequest,{module:"Contacts_b0e1456fef7e4b05",properties:{"keysToFetch":0x65de92893e55a,"mutableObjects":0x729fdc20e3bca,"predicate":0x8087942f01674,"sortOrder":0x942e83ec43b29,"unifyResults":0xd4e465812237}});
export { CNContactFetchRequest };
