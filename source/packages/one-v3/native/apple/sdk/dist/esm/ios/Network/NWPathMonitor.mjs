import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
import { $callSDKAsync0 } from "./_calls.mjs";
class NWPathMonitor extends SDKHandle{get currentPath(){return $callSDK0(0x963476465034f,this,[])}set currentPath(value){$callSDK0(0x96f38b4fff34a,this,[value])}get debugDescription(){return $callSDK0(918863580245489,this,[])}makeAsyncIterator(){return $callSDK0(973193946699906,this,[])}get pathUpdateHandler(){return $callSDK0(0xf1454e88795e2,this,[])}set pathUpdateHandler(value){$callSDK0(0x7aed90ebec478,this,[value],[{"callback":{"out":[]}}])}static initRequiredInterfaceType(requiredInterfaceType){return $callSDK0(0x6051258f266d1,void 0,[requiredInterfaceType])}static initProhibitedInterfaceTypes(prohibitedInterfaceTypes){return $callSDK0(0x6be2e91c8de4c,void 0,[prohibitedInterfaceTypes])}get queue(){return $callSDK0(0x60ecb456509e,this,[])}start(queue){return $callSDK0(0xc4b254bc57125,this,[queue])}cancel(){return $callSDK0(0x534fa8570d5ef,this,[])}static init(){return $callSDK0(0x7c5e7a1cc1f2,void 0,[])}}
class NWPathMonitor_Iterator extends SDKHandle{next(){return $callSDKAsync0(0x3feed35580d2a,this,[])}}
registerSDKClass("Network.NWPathMonitor",NWPathMonitor,{module:"Network_b0e1456fef7e4b05",properties:{},methods:{"makeAsyncIterator":{"id":973193946699906},"start":{"id":0xc4b254bc57125},"cancel":{"id":0x534fa8570d5ef}}});
registerSDKClass("Network.NWPathMonitor.Iterator",NWPathMonitor_Iterator,{module:"Network_b0e1456fef7e4b05",properties:{},methods:{"next":{"id":0x3feed35580d2a}}});
export { NWPathMonitor, NWPathMonitor_Iterator };
