import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { $callSDK0 } from "./_calls.mjs";
class URLResponse extends SDKHandle{static init(URL2,MIMEType,length,name){return $callSDK0(0xea504208f0e90,void 0,[URL2,MIMEType,length,name])}get mimeType(){return $callSDK0(720991314803731,this,[])}get url(){return $callSDK0(0x4ef2f27545928,this,[])}get expectedContentLength(){return $callSDK0(0xde667c0afddc7,this,[])}get suggestedFilename(){return $callSDK0(0x6c357ea2ca1e1,this,[])}get textEncodingName(){return $callSDK0(0x6edde4dc2848,this,[])}}
registerSDKClass("NSURLResponse",URLResponse,{module:"Foundation_b0e1456fef7e4b05",properties:{"mimeType":720991314803731,"url":0x4ef2f27545928,"expectedContentLength":0xde667c0afddc7,"suggestedFilename":0x6c357ea2ca1e1,"textEncodingName":0x6edde4dc2848}});
export { URLResponse };
