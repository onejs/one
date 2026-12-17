import{SDKHandle,callSDK,callSDKAsync,registerSDKClass,registerSDKProtocol}from"one/ios-runtime";
import "./_protocols.mjs";
import { URLResponse } from "./URLResponse.mjs";
import { $callSDK0 } from "./_calls.mjs";
class HTTPURLResponse extends URLResponse{static localizedString(statusCode){return $callSDK0(0x65b1139e0e0dc,void 0,[statusCode])}static init(url,statusCode,HTTPVersion,headerFields){return $callSDK0(0x3c5e12fb0f9af,void 0,[url,statusCode,HTTPVersion,headerFields])}value(field){return $callSDK0(447242745974237,this,[field])}get allHeaderFields(){return $callSDK0(0x8e5bdbb032a64,this,[])}get statusCode(){return $callSDK0(0xdd679b0738fbb,this,[])}}
registerSDKClass("NSHTTPURLResponse",HTTPURLResponse,{module:"Foundation_b0e1456fef7e4b05",properties:{"allHeaderFields":0x8e5bdbb032a64,"statusCode":0xdd679b0738fbb},methods:{"value":{"id":447242745974237}}});
export { HTTPURLResponse };
