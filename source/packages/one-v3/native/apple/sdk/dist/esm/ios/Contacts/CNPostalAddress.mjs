import{SDKHandle,callSDK,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class CNPostalAddress extends SDKHandle{static localizedString(key){return $callSDK0(337986754181863,void 0,[key])}static init(){return $callSDK0(0x9d1c62d0c15e5,void 0,[])}get isoCountryCode(){return $callSDK0(0x8e3df411cabb0,this,[])}get city(){return $callSDK0(0xa33311dfd286b,this,[])}get country(){return $callSDK0(0x6ce392f69373e,this,[])}get postalCode(){return $callSDK0(0xcbe136df98cca,this,[])}get state(){return $callSDK0(0x4e6e6ad77d7ae,this,[])}get street(){return $callSDK0(0xd6b5068a01b4a,this,[])}get subAdministrativeArea(){return $callSDK0(0x3a674ff9b8f0d,this,[])}get subLocality(){return $callSDK0(0x75fd249a143a8,this,[])}}
registerSDKClass("CNPostalAddress",CNPostalAddress,{module:"Contacts_b0e1456fef7e4b05",properties:{"isoCountryCode":0x8e3df411cabb0,"city":0xa33311dfd286b,"country":0x6ce392f69373e,"postalCode":0xcbe136df98cca,"state":0x4e6e6ad77d7ae,"street":0xd6b5068a01b4a,"subAdministrativeArea":0x3a674ff9b8f0d,"subLocality":0x75fd249a143a8}});
export { CNPostalAddress };
