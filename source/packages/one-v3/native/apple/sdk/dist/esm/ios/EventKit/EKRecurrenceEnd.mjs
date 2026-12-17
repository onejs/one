import{SDKHandle,callSDK,callSDKAsync,registerSDKClass}from"one/ios-runtime";
import { $callSDK0 } from "./_calls.mjs";
class EKRecurrenceEnd extends SDKHandle{static initEnd(endDate){return $callSDK0(0x98412b71e860f,void 0,[endDate])}static initOccurrenceCount(occurrenceCount){return $callSDK0(314862593628166,void 0,[occurrenceCount])}get endDate(){return $callSDK0(0x9f1256b78c27f,this,[])}get occurrenceCount(){return $callSDK0(0xd23fada5bf9df,this,[])}}
registerSDKClass("EKRecurrenceEnd",EKRecurrenceEnd,{module:"EventKit_b0e1456fef7e4b05",properties:{"endDate":0x9f1256b78c27f,"occurrenceCount":0xd23fada5bf9df}});
export { EKRecurrenceEnd };
